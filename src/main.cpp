#include <Arduino.h>
#include <DS1302.h>
#include <EEPROM.h>
#include <LiquidCrystal.h>
#include <U8g2lib.h>
#include "Config.h"

// Hardware objects
LiquidCrystal lcd(LCD_RS_PIN, LCD_EN_PIN, LCD_D4_PIN, LCD_D5_PIN, LCD_D6_PIN, LCD_D7_PIN);
DS1302 rtc(DS1302_CE_PIN, DS1302_IO_PIN, DS1302_SCLK_PIN);
U8G2_SSD1306_128X64_NONAME_1_SW_I2C u8g2(U8G2_R0, SW_I2C_PIN_SCL, SW_I2C_PIN_SDA, OLED_PIN_RST);

struct DateTime {
    int year;
    byte month;
    byte day;
    byte hour;
    byte minute;
    byte second;
    byte dayOfWeek; // 1 Mon ... 7 Sun
};

struct AlarmConfig {
    byte enabled;
    byte hour;
    byte minute;
    byte weekdaysMask; // bit0 Mon ... bit6 Sun
    byte melody;
};

struct DailyStats {
    byte day;
    byte focusSessions;
    unsigned int focusMinutes;
    byte snoozeCount;
    byte quickStops;
    byte gamesPlayed;
    byte habitMask;
};

struct PersistData {
    byte magic;
    byte version;
    AlarmConfig alarms[MAX_ALARMS];
    byte birthdayMonth;
    byte birthdayDay;
    float tempThreshold;
};

struct ButtonEvent {
    bool choosePress;
    bool addPress;
    bool minusPress;
    bool chooseLong;
    bool addLong;
    bool minusLong;
    bool addMinusCombo;
};

enum SystemMode : byte {
    MODE_NORMAL,
    MODE_MENU,
    MODE_SET_TIME,
    MODE_SET_ALARM,
    MODE_ALARM_RINGING,
    MODE_STOPWATCH,
    MODE_COUNTDOWN_SET,
    MODE_COUNTDOWN_RUN,
    MODE_POMODORO,
    MODE_HABITS,
    MODE_GAME,
    MODE_SPECIAL_DAY,
    MODE_DAILY_SUMMARY
};

enum MenuItem : byte {
    MENU_SET_TIME,
    MENU_ALARMS,
    MENU_POMODORO,
    MENU_HABITS,
    MENU_STOPWATCH,
    MENU_COUNTDOWN,
    MENU_GAME,
    MENU_SUMMARY,
    MENU_COUNT
};

enum PomodoroState : byte {
    POMO_IDLE,
    POMO_FOCUS,
    POMO_BREAK,
    POMO_DONE
};

struct FallingStar {
    int x;
    int y;
    byte speed;
};

DateTime nowTime;
PersistData cfg;
DailyStats stats;
SystemMode mode = MODE_NORMAL;
MenuItem menuIndex = MENU_SET_TIME;

float temperatureFiltered = 0.0f;
float kalmanX = 0.0f;
float kalmanP = 1.0f;
unsigned long lastLCDUpdate = 0;
unsigned long lastOLEDUpdate = 0;
unsigned long lastTempAlarm = 0;
int lastSecondDisplayed = -1;
byte lastSummaryDay = 0;
byte lastSpecialDay = 0;
int lastAlarmMinute[MAX_ALARMS] = {-1, -1, -1};
byte lastChimeHour = 255;

ButtonEvent buttons;
bool rawPrev[3] = {HIGH, HIGH, HIGH};
bool stableState[3] = {HIGH, HIGH, HIGH};
unsigned long lastDebounce[3] = {0, 0, 0};
unsigned long pressStart[3] = {0, 0, 0};
bool longFired[3] = {false, false, false};
unsigned long lastComboTime = 0;

DateTime editTime;
byte settingStep = 0;
byte editingAlarm = 0;

byte activeAlarm = 0;
byte ringAttempt = 0;
byte melodyIndex = 0;
byte melodyNote = 0;
bool melodyPlaying = false;
unsigned long melodyNextTime = 0;
unsigned long alarmRingStart = 0;
unsigned long snoozeUntil = 0;
bool alarmSnoozing = false;

unsigned long stopwatchStart = 0;
unsigned long stopwatchElapsed = 0;
bool stopwatchRunning = false;
unsigned long lapTimes[MAX_LAPS] = {0, 0, 0};
byte lapCount = 0;

byte countdownH = 0;
byte countdownM = 0;
byte countdownS = 0;
unsigned long countdownRemaining = 0;
unsigned long countdownLastTick = 0;
bool countdownRunning = false;
bool countdownFinished = false;
unsigned long countdownBeepStart = 0;

PomodoroState pomoState = POMO_IDLE;
unsigned long pomoRemaining = POMODORO_FOCUS_MIN * 60UL;
unsigned long pomoLastTick = 0;

FallingStar star = {20, 0, 2};
int basketX = 56;
byte gameScore = 0;
byte gameLives = 3;
bool gameRunning = false;
unsigned long lastGameTick = 0;

const char weekdayNames[] PROGMEM = "MonTueWedThuFriSatSun";
const char menuText[][13] PROGMEM = {
    "Set Time",
    "Alarms",
    "Pomodoro",
    "Habits",
    "Stopwatch",
    "Countdown",
    "Star Game",
    "Summary"
};

const char habitText[][9] PROGMEM = {
    "Study",
    "Exercise",
    "Read"
};

const int melodyBright[] PROGMEM = {
    NOTE_C4, NOTE_C4, NOTE_G4, NOTE_G4, NOTE_A4, NOTE_A4, NOTE_G4,
    NOTE_F4, NOTE_F4, NOTE_E4, NOTE_E4, NOTE_D4, NOTE_D4, NOTE_C4
};
const int durBright[] PROGMEM = {
    220, 220, 220, 220, 220, 220, 420,
    220, 220, 220, 220, 220, 220, 420
};
const int melodyRise[] PROGMEM = {
    NOTE_C4, NOTE_D4, NOTE_E4, NOTE_F4, NOTE_G4, NOTE_A4, NOTE_C5, NOTE_REST
};
const int durRise[] PROGMEM = {
    150, 150, 150, 150, 150, 150, 280, 120
};
const int melodyUrgent[] PROGMEM = {
    NOTE_C5, NOTE_REST, NOTE_C5, NOTE_REST, NOTE_G4, NOTE_REST, NOTE_G4, NOTE_REST
};
const int durUrgent[] PROGMEM = {
    120, 80, 120, 80, 120, 80, 120, 260
};

const byte iconCake[] PROGMEM = {
    0x18,0x18,0x00,0x24,0x24,0x7E,0x5A,0x7E,
    0x42,0x7E,0x81,0xFF,0x81,0xFF,0x00,0x00
};
const byte iconGift[] PROGMEM = {
    0x24,0x5A,0x24,0xFF,0x99,0x99,0xFF,0x99,
    0x99,0x99,0xFF,0x99,0x99,0xFF,0x00,0x00
};
const byte iconSmile[] PROGMEM = {
    0x3C,0x42,0xA5,0x81,0xA5,0x99,0x42,0x3C
};

void readTime();
void readTemperature();
void calculateDayOfWeek(DateTime& dt);
byte daysInMonth(int year, byte month);
void weekdayToBuffer(byte dow, char* out);
void lcdPrintPadded(const char* text);
void print2(byte value);
void print4(int value);
void formatDuration(unsigned long seconds, char* out);
void loadConfig();
void saveConfig();
void resetDailyIfNeeded();
void readButtons();
void clearButtonEvents();
void enterMode(SystemMode next);
void exitToNormal();
void drawOLEDClock();
void drawSpecialOLED(byte type);
void drawSummaryOLED();
void drawGameOLED();
void showMenu();
void handleNormal();
void handleMenu();
void handleSetTime();
void handleSetAlarm();
void handleAlarmScheduler();
void checkHourlyChime();
void checkTemperatureAlarm();
void enterAlarm(byte alarmIndex);
void handleAlarmRinging();
void updateMelody();
void startMelody(byte idx);
void stopMelody();
void handleStopwatch();
void handleCountdownSet();
void handleCountdownRun();
void handlePomodoro();
void handleHabits();
void handleGame();
void showSpecialDay(byte type);
void handleSpecialDay();
void showDailySummary(bool markShown);
void handleDailySummary();
void checkSpecialDay();
void checkDailySummary();
float kalmanFilter(float measurement);
void drawCentered(const char* text, byte y);
void drawFireworks();
void resetGame();

void setup() {
    pinMode(BUTTON_CHOOSE_PIN, INPUT_PULLUP);
    pinMode(BUTTON_ADD_PIN, INPUT_PULLUP);
    pinMode(BUTTON_MINUS_PIN, INPUT_PULLUP);
    pinMode(BUZZER_TONE_PIN, OUTPUT);

    lcd.begin(16, 2);
    lcd.clear();
    u8g2.begin();

    rtc.writeProtect(false);
    rtc.halt(false);
    Time t = rtc.getTime();
    if (t.mon < 1 || t.mon > 12 || t.date < 1 || t.date > 31) {
        rtc.setTime(12, 0, 0);
        rtc.setDate(1, 1, 2026);
    }

    loadConfig();
    readTime();
    stats.day = nowTime.day;
    int initADC = analogRead(TEMP_SENSOR_PIN);
    temperatureFiltered = (500.0f * initADC) / 1023.0f;
    kalmanX = temperatureFiltered;
    kalmanP = 1.0f;

    lcd.setCursor(0, 0);
    lcd.print(F("Fancy Clock"));
    lcd.setCursor(0, 1);
    lcd.print(F("Ready"));
    u8g2.firstPage();
    do {
        u8g2.setFont(u8g2_font_6x12_tf);
        drawCentered("Fancy Clock", 30);
    } while (u8g2.nextPage());
    delay(1000);
    lcd.clear();
}

void loop() {
    readButtons();
    readTime();
    readTemperature();
    resetDailyIfNeeded();
    handleAlarmScheduler();
    checkHourlyChime();
    checkTemperatureAlarm();

    switch (mode) {
        case MODE_NORMAL: handleNormal(); break;
        case MODE_MENU: handleMenu(); break;
        case MODE_SET_TIME: handleSetTime(); break;
        case MODE_SET_ALARM: handleSetAlarm(); break;
        case MODE_ALARM_RINGING: handleAlarmRinging(); break;
        case MODE_STOPWATCH: handleStopwatch(); break;
        case MODE_COUNTDOWN_SET: handleCountdownSet(); break;
        case MODE_COUNTDOWN_RUN: handleCountdownRun(); break;
        case MODE_POMODORO: handlePomodoro(); break;
        case MODE_HABITS: handleHabits(); break;
        case MODE_GAME: handleGame(); break;
        case MODE_SPECIAL_DAY: handleSpecialDay(); break;
        case MODE_DAILY_SUMMARY: handleDailySummary(); break;
    }

    updateMelody();
    clearButtonEvents();
    delay(20);
}

void readTime() {
    Time t = rtc.getTime();
    nowTime.year = t.year;
    nowTime.month = t.mon;
    nowTime.day = t.date;
    nowTime.hour = t.hour;
    nowTime.minute = t.min;
    nowTime.second = t.sec;
    calculateDayOfWeek(nowTime);
}

void readTemperature() {
    static unsigned long lastRead = 0;
    if (millis() - lastRead < 500) return;
    lastRead = millis();
    int adcValue = analogRead(TEMP_SENSOR_PIN);
    float rawTemp = (500.0f * adcValue) / 1023.0f;
    temperatureFiltered = kalmanFilter(rawTemp);
}

float kalmanFilter(float measurement) {
    const float q = 0.001f;
    const float r = 0.09f;
    float pMinus = kalmanP + q;
    float k = pMinus / (pMinus + r);
    kalmanX = kalmanX + k * (measurement - kalmanX);
    kalmanP = (1.0f - k) * pMinus;
    return kalmanX;
}

void calculateDayOfWeek(DateTime& dt) {
    int d = dt.day;
    int m = dt.month;
    int y = dt.year;
    if (m <= 2) {
        m += 12;
        y--;
    }
    dt.dayOfWeek = (d + 2 * m + 3 * (m + 1) / 5 + y + y / 4 - y / 100 + y / 400) % 7 + 1;
}

byte daysInMonth(int year, byte month) {
    if (month == 2) return ((year % 4 == 0 && year % 100 != 0) || (year % 400 == 0)) ? 29 : 28;
    if (month == 4 || month == 6 || month == 9 || month == 11) return 30;
    return 31;
}

void weekdayToBuffer(byte dow, char* out) {
    byte idx = (dow < 1 || dow > 7) ? 0 : (dow - 1) * 3;
    for (byte i = 0; i < 3; i++) out[i] = pgm_read_byte(weekdayNames + idx + i);
    out[3] = '\0';
}

void lcdPrintPadded(const char* text) {
    byte count = 0;
    while (*text && count < 16) {
        lcd.print(*text++);
        count++;
    }
    while (count++ < 16) lcd.print(' ');
}

void print2(byte value) {
    if (value < 10) lcd.print('0');
    lcd.print(value);
}

void print4(int value) {
    if (value < 1000) lcd.print('0');
    if (value < 100) lcd.print('0');
    if (value < 10) lcd.print('0');
    lcd.print(value);
}

void formatDuration(unsigned long seconds, char* out) {
    byte h = seconds / 3600UL;
    byte m = (seconds % 3600UL) / 60UL;
    byte s = seconds % 60UL;
    snprintf(out, 10, "%02u:%02u:%02u", h, m, s);
}

void loadConfig() {
    EEPROM.get(0, cfg);
    if (cfg.magic == EEPROM_MAGIC && cfg.version == EEPROM_VERSION) return;

    cfg.magic = EEPROM_MAGIC;
    cfg.version = EEPROM_VERSION;
    cfg.alarms[0] = {1, 7, 30, 0b00011111, 0};
    cfg.alarms[1] = {0, 12, 30, 0b11111111, 1};
    cfg.alarms[2] = {0, 21, 30, 0b11111111, 2};
    cfg.birthdayMonth = DEFAULT_BIRTHDAY_MONTH;
    cfg.birthdayDay = DEFAULT_BIRTHDAY_DAY;
    cfg.tempThreshold = DEFAULT_ALARM_TEMP;
    saveConfig();
}

void saveConfig() {
    EEPROM.put(0, cfg);
}

void resetDailyIfNeeded() {
    if (stats.day == nowTime.day) return;
    stats.day = nowTime.day;
    stats.focusSessions = 0;
    stats.focusMinutes = 0;
    stats.snoozeCount = 0;
    stats.quickStops = 0;
    stats.gamesPlayed = 0;
    stats.habitMask = 0;
    lastSummaryDay = 0;
    lastSpecialDay = 0;
    for (byte i = 0; i < MAX_ALARMS; i++) lastAlarmMinute[i] = -1;
}

void readButtons() {
    buttons = {false, false, false, false, false, false, false};
    const byte pins[3] = {BUTTON_CHOOSE_PIN, BUTTON_ADD_PIN, BUTTON_MINUS_PIN};
    bool* pressEvents[3] = {&buttons.choosePress, &buttons.addPress, &buttons.minusPress};
    bool* longEvents[3] = {&buttons.chooseLong, &buttons.addLong, &buttons.minusLong};
    unsigned long ms = millis();

    for (byte i = 0; i < 3; i++) {
        bool raw = digitalRead(pins[i]);
        if (raw != rawPrev[i]) {
            rawPrev[i] = raw;
            lastDebounce[i] = ms;
        }
        if (ms - lastDebounce[i] > BUTTON_DEBOUNCE_DELAY && raw != stableState[i]) {
            stableState[i] = raw;
            if (stableState[i] == LOW) {
                pressStart[i] = ms;
                longFired[i] = false;
                *pressEvents[i] = true;
            }
        }
        if (stableState[i] == LOW && !longFired[i] && ms - pressStart[i] > BUTTON_LONG_PRESS_MS) {
            longFired[i] = true;
            *longEvents[i] = true;
        }
    }

    if (stableState[1] == LOW && stableState[2] == LOW && ms - lastComboTime > BUTTON_COMBO_DELAY) {
        buttons.addMinusCombo = true;
        lastComboTime = ms;
    }
}

void clearButtonEvents() {
    buttons = {false, false, false, false, false, false, false};
}

void enterMode(SystemMode next) {
    mode = next;
    settingStep = 0;
    lastLCDUpdate = 0;
    lcd.clear();
}

void exitToNormal() {
    stopMelody();
    mode = MODE_NORMAL;
    lastSecondDisplayed = -1;
    lastLCDUpdate = 0;
    lcd.clear();
}

void handleNormal() {
    if (buttons.choosePress) {
        enterMode(MODE_MENU);
        return;
    }
    if (buttons.addLong) {
        stopwatchRunning = false;
        stopwatchElapsed = 0;
        lapCount = 0;
        enterMode(MODE_STOPWATCH);
        return;
    }
    if (buttons.minusLong) {
        countdownH = countdownM = countdownS = 0;
        enterMode(MODE_COUNTDOWN_SET);
        return;
    }

    checkSpecialDay();
    checkDailySummary();

    if (nowTime.second != lastSecondDisplayed || millis() - lastLCDUpdate > 1000) {
        lastLCDUpdate = millis();
        lastSecondDisplayed = nowTime.second;
        char wd[4];
        weekdayToBuffer(nowTime.dayOfWeek, wd);

        lcd.setCursor(0, 0);
        print4(nowTime.year); lcd.print('-'); print2(nowTime.month); lcd.print('-'); print2(nowTime.day);
        lcd.print(' '); lcd.print(wd);
        lcd.setCursor(0, 1);
        print2(nowTime.hour); lcd.print(':'); print2(nowTime.minute); lcd.print(':'); print2(nowTime.second);
        lcd.print(' ');
        lcd.print(temperatureFiltered, 1);
        lcd.print((char)223);
        lcd.print('C');
        lcd.print("  ");
    }

    if (millis() - lastOLEDUpdate > 1000) {
        lastOLEDUpdate = millis();
        drawOLEDClock();
    }
}

void showMenu() {
    char label[13];
    strcpy_P(label, menuText[menuIndex]);
    lcd.setCursor(0, 0);
    lcd.print(F("Menu "));
    lcd.print((byte)menuIndex + 1);
    lcd.print('/');
    lcd.print((byte)MENU_COUNT);
    lcd.print("        ");
    lcd.setCursor(0, 1);
    lcdPrintPadded(label);

    u8g2.firstPage();
    do {
        u8g2.setFont(u8g2_font_6x12_tf);
        u8g2.drawStr(0, 12, "Menu");
        u8g2.drawFrame(0, 18, 128, 10);
        u8g2.drawBox(1, 19, ((byte)menuIndex + 1) * 126 / MENU_COUNT, 8);
        drawCentered(label, 48);
    } while (u8g2.nextPage());
}

void handleMenu() {
    if (buttons.addPress) {
        menuIndex = (MenuItem)((menuIndex + 1) % MENU_COUNT);
        showMenu();
    } else if (buttons.minusPress) {
        menuIndex = (MenuItem)((menuIndex + MENU_COUNT - 1) % MENU_COUNT);
        showMenu();
    } else if (buttons.addMinusCombo || buttons.chooseLong) {
        exitToNormal();
    } else if (buttons.choosePress) {
        switch (menuIndex) {
            case MENU_SET_TIME:
                editTime = nowTime;
                enterMode(MODE_SET_TIME);
                break;
            case MENU_ALARMS:
                editingAlarm = 0;
                enterMode(MODE_SET_ALARM);
                break;
            case MENU_POMODORO:
                pomoState = POMO_IDLE;
                pomoRemaining = POMODORO_FOCUS_MIN * 60UL;
                enterMode(MODE_POMODORO);
                break;
            case MENU_HABITS:
                enterMode(MODE_HABITS);
                break;
            case MENU_STOPWATCH:
                stopwatchRunning = false;
                stopwatchElapsed = 0;
                lapCount = 0;
                enterMode(MODE_STOPWATCH);
                break;
            case MENU_COUNTDOWN:
                countdownH = countdownM = countdownS = 0;
                enterMode(MODE_COUNTDOWN_SET);
                break;
            case MENU_GAME:
                resetGame();
                enterMode(MODE_GAME);
                break;
            case MENU_SUMMARY:
                showDailySummary(false);
                break;
            default:
                menuIndex = MENU_SET_TIME;
                showMenu();
                break;
        }
    } else if (lastLCDUpdate == 0) {
        lastLCDUpdate = millis();
        showMenu();
    }
}

void handleSetTime() {
    if (buttons.addMinusCombo || buttons.chooseLong) {
        exitToNormal();
        return;
    }
    if (buttons.choosePress) {
        settingStep++;
        if (settingStep > 5) {
            rtc.setTime(editTime.hour, editTime.minute, editTime.second);
            rtc.setDate(editTime.day, editTime.month, editTime.year);
            lcd.clear();
            lcd.print(F("Time Saved"));
            delay(500);
            exitToNormal();
            return;
        }
    }

    int delta = buttons.addPress ? 1 : (buttons.minusPress ? -1 : 0);
    if (delta != 0) {
        switch (settingStep) {
            case 0: editTime.hour = (editTime.hour + 24 + delta) % 24; break;
            case 1: editTime.minute = (editTime.minute + 60 + delta) % 60; break;
            case 2: editTime.second = (editTime.second + 60 + delta) % 60; break;
            case 3:
                editTime.day += delta;
                if (editTime.day < 1) editTime.day = daysInMonth(editTime.year, editTime.month);
                if (editTime.day > daysInMonth(editTime.year, editTime.month)) editTime.day = 1;
                break;
            case 4:
                editTime.month += delta;
                if (editTime.month < 1) editTime.month = 12;
                if (editTime.month > 12) editTime.month = 1;
                if (editTime.day > daysInMonth(editTime.year, editTime.month)) editTime.day = daysInMonth(editTime.year, editTime.month);
                break;
            case 5: editTime.year += delta; break;
        }
        calculateDayOfWeek(editTime);
    }

    lcd.setCursor(0, 0);
    lcd.print(settingStep == 5 ? '>' : ' '); print4(editTime.year); lcd.print('-');
    lcd.print(settingStep == 4 ? '>' : ' '); print2(editTime.month); lcd.print('-');
    lcd.print(settingStep == 3 ? '>' : ' '); print2(editTime.day); lcd.print(" ");
    lcd.setCursor(0, 1);
    lcd.print(settingStep == 0 ? '>' : ' '); print2(editTime.hour); lcd.print(':');
    lcd.print(settingStep == 1 ? '>' : ' '); print2(editTime.minute); lcd.print(':');
    lcd.print(settingStep == 2 ? '>' : ' '); print2(editTime.second); lcd.print("      ");
}

void handleSetAlarm() {
    AlarmConfig& a = cfg.alarms[editingAlarm];
    if (buttons.addMinusCombo || buttons.chooseLong) {
        saveConfig();
        exitToNormal();
        return;
    }
    if (buttons.choosePress) {
        settingStep++;
        if (settingStep > 11) {
            saveConfig();
            lcd.clear();
            lcd.print(F("Alarm Saved"));
            delay(500);
            exitToNormal();
            return;
        }
    }

    int delta = buttons.addPress ? 1 : (buttons.minusPress ? -1 : 0);
    if (delta != 0) {
        if (settingStep == 0) {
            editingAlarm = (editingAlarm + MAX_ALARMS + delta) % MAX_ALARMS;
        } else if (settingStep == 1) {
            a.enabled = !a.enabled;
        } else if (settingStep == 2) {
            a.hour = (a.hour + 24 + delta) % 24;
        } else if (settingStep == 3) {
            a.minute = (a.minute + 60 + delta) % 60;
        } else if (settingStep >= 4 && settingStep <= 10) {
            byte bit = settingStep - 4;
            a.weekdaysMask ^= (1 << bit);
        } else if (settingStep == 11) {
            a.melody = (a.melody + MELODY_COUNT + delta) % MELODY_COUNT;
        }
    }

    char wd[4];
    lcd.setCursor(0, 0);
    lcd.print(settingStep == 0 ? '>' : ' ');
    lcd.print(F("A")); lcd.print(editingAlarm + 1);
    lcd.print(a.enabled ? F(" ON ") : F(" OFF"));
    lcd.print(settingStep == 2 ? '>' : ' '); print2(a.hour); lcd.print(':');
    lcd.print(settingStep == 3 ? '>' : ' '); print2(a.minute);
    lcd.print("  ");

    lcd.setCursor(0, 1);
    if (settingStep >= 4 && settingStep <= 10) {
        byte dow = settingStep - 3;
        weekdayToBuffer(dow, wd);
        lcd.print('>'); lcd.print(wd); lcd.print(' ');
        lcd.print((a.weekdaysMask & (1 << (dow - 1))) ? F("YES ") : F("NO  "));
        lcd.print(F("Mel")); lcd.print(a.melody + 1); lcd.print("   ");
    } else {
        lcd.print(settingStep == 11 ? '>' : ' ');
        lcd.print(F("Melody "));
        lcd.print(a.melody + 1);
        lcd.print(F(" Days "));
        byte dayCount = 0;
        for (byte i = 0; i < 7; i++) if (a.weekdaysMask & (1 << i)) dayCount++;
        lcd.print(dayCount);
        lcd.print(" ");
    }
}

void handleAlarmScheduler() {
    if (mode == MODE_ALARM_RINGING) return;

    if (alarmSnoozing && millis() >= snoozeUntil) {
        alarmSnoozing = false;
        enterAlarm(activeAlarm);
        return;
    }

    for (byte i = 0; i < MAX_ALARMS; i++) {
        AlarmConfig& a = cfg.alarms[i];
        if (!a.enabled) continue;
        if (!(a.weekdaysMask & (1 << (nowTime.dayOfWeek - 1)))) continue;
        int minuteOfDay = nowTime.hour * 60 + nowTime.minute;
        if (a.hour == nowTime.hour && a.minute == nowTime.minute && nowTime.second == 0 && lastAlarmMinute[i] != minuteOfDay) {
            lastAlarmMinute[i] = minuteOfDay;
            activeAlarm = i;
            ringAttempt = 1;
            enterAlarm(i);
            return;
        }
    }
}

void checkHourlyChime() {
    if (mode == MODE_ALARM_RINGING || melodyPlaying) return;
    if (nowTime.minute == 0 && nowTime.second == 0 && lastChimeHour != nowTime.hour) {
        lastChimeHour = nowTime.hour;
        tone(BUZZER_TONE_PIN, HOURLY_CHIME_FREQ, HOURLY_CHIME_DURATION);
    }
}

void checkTemperatureAlarm() {
    if (mode == MODE_ALARM_RINGING || melodyPlaying) return;
    unsigned long ms = millis();
    if (temperatureFiltered >= cfg.tempThreshold && ms - lastTempAlarm > TEMP_ALARM_DURATION * 4UL) {
        lastTempAlarm = ms;
        tone(BUZZER_TONE_PIN, ALARM_SOUND_FREQ, TEMP_ALARM_DURATION);
    }
}

void enterAlarm(byte alarmIndex) {
    activeAlarm = alarmIndex;
    mode = MODE_ALARM_RINGING;
    alarmRingStart = millis();
    melodyIndex = cfg.alarms[alarmIndex].melody;
    startMelody(melodyIndex);
    lcd.clear();
}

void handleAlarmRinging() {
    unsigned long ms = millis();
    lcd.setCursor(0, 0);
    lcd.print(F("Alarm "));
    lcd.print(activeAlarm + 1);
    lcd.print(F(" Ring "));
    lcd.print(ringAttempt);
    lcd.print('/'); lcd.print(MAX_SNOOZE_COUNT);
    lcd.print(" ");
    lcd.setCursor(0, 1);
    lcd.print(F("CH=Stop ADD=Zz"));

    u8g2.firstPage();
    do {
        u8g2.setFont(u8g2_font_6x12_tf);
        drawCentered("ALARM", 16);
        u8g2.drawBitmap(56, 24, 1, 8, iconSmile);
        drawCentered("CH Stop  ADD Snooze", 58);
    } while (u8g2.nextPage());

    if (buttons.choosePress || buttons.minusPress) {
        if (ms - alarmRingStart < QUICK_STOP_WINDOW_MS) stats.quickStops++;
        stopMelody();
        alarmSnoozing = false;
        exitToNormal();
        return;
    }

    if (buttons.addPress || ms - alarmRingStart > ALARM_RING_MS) {
        stopMelody();
        stats.snoozeCount++;
        if (ringAttempt >= MAX_SNOOZE_COUNT) {
            alarmSnoozing = false;
            exitToNormal();
        } else {
            ringAttempt++;
            snoozeUntil = ms + SNOOZE_MINUTES * 60UL * 1000UL;
            alarmSnoozing = true;
            lcd.clear();
            lcd.print(F("Snooze 10 min"));
            delay(500);
            exitToNormal();
        }
    }
}

void startMelody(byte idx) {
    melodyIndex = idx % MELODY_COUNT;
    melodyNote = 0;
    melodyPlaying = true;
    melodyNextTime = 0;
}

void stopMelody() {
    melodyPlaying = false;
    noTone(BUZZER_TONE_PIN);
}

void updateMelody() {
    if (!melodyPlaying) return;
    unsigned long ms = millis();
    if (ms < melodyNextTime) return;

    const int* notes = melodyBright;
    const int* durs = durBright;
    byte len = sizeof(melodyBright) / sizeof(melodyBright[0]);
    if (melodyIndex == 1) {
        notes = melodyRise;
        durs = durRise;
        len = sizeof(melodyRise) / sizeof(melodyRise[0]);
    } else if (melodyIndex == 2) {
        notes = melodyUrgent;
        durs = durUrgent;
        len = sizeof(melodyUrgent) / sizeof(melodyUrgent[0]);
    }

    int freq = pgm_read_word_near(notes + melodyNote);
    int dur = pgm_read_word_near(durs + melodyNote);
    if (freq == NOTE_REST) noTone(BUZZER_TONE_PIN);
    else tone(BUZZER_TONE_PIN, freq, dur - 15);
    melodyNextTime = ms + dur;
    melodyNote++;
    if (melodyNote >= len) melodyNote = 0;
}

void handleStopwatch() {
    if (buttons.addMinusCombo || buttons.chooseLong) {
        exitToNormal();
        return;
    }
    unsigned long ms = millis();
    if (buttons.choosePress) {
        if (stopwatchRunning) {
            stopwatchElapsed += ms - stopwatchStart;
            stopwatchRunning = false;
        } else {
            stopwatchStart = ms;
            stopwatchRunning = true;
        }
    }
    if (buttons.addPress && stopwatchRunning && lapCount < MAX_LAPS) {
        lapTimes[lapCount++] = stopwatchElapsed + ms - stopwatchStart;
    }
    if (buttons.minusPress && !stopwatchRunning) {
        stopwatchElapsed = 0;
        lapCount = 0;
    }
    unsigned long elapsed = stopwatchRunning ? stopwatchElapsed + ms - stopwatchStart : stopwatchElapsed;
    char buf[10];
    formatDuration(elapsed / 1000UL, buf);
    lcd.setCursor(0, 0);
    lcd.print(stopwatchRunning ? F("Stopwatch RUN  ") : F("Stopwatch PAUSE"));
    lcd.setCursor(0, 1);
    lcd.print(buf);
    lcd.print(F(" L"));
    lcd.print(lapCount);
    lcd.print("      ");
}

void handleCountdownSet() {
    if (buttons.addMinusCombo || buttons.chooseLong) {
        exitToNormal();
        return;
    }
    if (buttons.choosePress) {
        settingStep++;
        if (settingStep > 2) {
            countdownRemaining = countdownH * 3600UL + countdownM * 60UL + countdownS;
            if (countdownRemaining > 0) {
                countdownRunning = true;
                countdownFinished = false;
                countdownLastTick = millis();
                enterMode(MODE_COUNTDOWN_RUN);
            } else {
                settingStep = 0;
            }
            return;
        }
    }
    int delta = buttons.addPress ? 1 : (buttons.minusPress ? -1 : 0);
    if (delta != 0) {
        if (settingStep == 0) countdownH = (countdownH + 24 + delta) % 24;
        if (settingStep == 1) countdownM = (countdownM + 60 + delta) % 60;
        if (settingStep == 2) countdownS = (countdownS + 60 + delta) % 60;
    }
    lcd.setCursor(0, 0);
    lcd.print(F("Set Timer       "));
    lcd.setCursor(0, 1);
    lcd.print(settingStep == 0 ? '>' : ' '); print2(countdownH); lcd.print('H');
    lcd.print(settingStep == 1 ? '>' : ' '); print2(countdownM); lcd.print('M');
    lcd.print(settingStep == 2 ? '>' : ' '); print2(countdownS); lcd.print('S');
    lcd.print("     ");
}

void handleCountdownRun() {
    if (buttons.addMinusCombo || buttons.minusPress) {
        stopMelody();
        exitToNormal();
        return;
    }
    unsigned long ms = millis();
    if (buttons.choosePress && !countdownFinished) {
        countdownRunning = !countdownRunning;
        countdownLastTick = ms;
    }
    if (countdownRunning && ms - countdownLastTick >= 1000) {
        unsigned long ticks = (ms - countdownLastTick) / 1000;
        countdownLastTick += ticks * 1000;
        if (countdownRemaining > ticks) countdownRemaining -= ticks;
        else {
            countdownRemaining = 0;
            countdownRunning = false;
            countdownFinished = true;
            countdownBeepStart = ms;
            startMelody(2);
        }
    }
    if (countdownFinished && ms - countdownBeepStart > 3000) {
        stopMelody();
        exitToNormal();
        return;
    }
    char buf[10];
    formatDuration(countdownRemaining, buf);
    lcd.setCursor(0, 0);
    lcd.print(countdownFinished ? F("Timer Done!     ") : (countdownRunning ? F("Countdown RUN   ") : F("Countdown PAUSE ")));
    lcd.setCursor(0, 1);
    lcd.print(buf);
    lcd.print("        ");
}

void handlePomodoro() {
    if (buttons.addMinusCombo || buttons.chooseLong) {
        exitToNormal();
        return;
    }
    unsigned long ms = millis();
    if (buttons.choosePress) {
        if (pomoState == POMO_IDLE || pomoState == POMO_DONE) {
            pomoState = POMO_FOCUS;
            pomoRemaining = POMODORO_FOCUS_MIN * 60UL;
            pomoLastTick = ms;
        } else {
            pomoState = (pomoState == POMO_FOCUS) ? POMO_BREAK : POMO_FOCUS;
            pomoRemaining = (pomoState == POMO_FOCUS ? POMODORO_FOCUS_MIN : POMODORO_BREAK_MIN) * 60UL;
            pomoLastTick = ms;
        }
    }
    if (buttons.minusPress) {
        pomoState = POMO_IDLE;
        pomoRemaining = POMODORO_FOCUS_MIN * 60UL;
    }
    if ((pomoState == POMO_FOCUS || pomoState == POMO_BREAK) && ms - pomoLastTick >= 1000) {
        unsigned long ticks = (ms - pomoLastTick) / 1000;
        pomoLastTick += ticks * 1000;
        if (pomoRemaining > ticks) pomoRemaining -= ticks;
        else {
            if (pomoState == POMO_FOCUS) {
                stats.focusSessions++;
                stats.focusMinutes += POMODORO_FOCUS_MIN;
                pomoState = POMO_BREAK;
                pomoRemaining = POMODORO_BREAK_MIN * 60UL;
                startMelody(1);
            } else {
                pomoState = POMO_DONE;
                pomoRemaining = 0;
                stopMelody();
            }
        }
    }
    char buf[10];
    formatDuration(pomoRemaining, buf);
    lcd.setCursor(0, 0);
    if (pomoState == POMO_FOCUS) lcd.print(F("Focus Time      "));
    else if (pomoState == POMO_BREAK) lcd.print(F("Break Time      "));
    else if (pomoState == POMO_DONE) lcd.print(F("Pomodoro Done   "));
    else lcd.print(F("Pomodoro Ready  "));
    lcd.setCursor(0, 1);
    lcd.print(buf);
    lcd.print(F(" S"));
    lcd.print(stats.focusSessions);
    lcd.print("     ");

    u8g2.firstPage();
    do {
        u8g2.setFont(u8g2_font_6x12_tf);
        drawCentered(pomoState == POMO_FOCUS ? "FOCUS" : (pomoState == POMO_BREAK ? "BREAK" : "POMODORO"), 12);
        byte total = (pomoState == POMO_BREAK) ? POMODORO_BREAK_MIN : POMODORO_FOCUS_MIN;
        unsigned int full = total * 60U;
        byte done = full > 0 ? (full - min((unsigned long)full, pomoRemaining)) * 120UL / full : 0;
        u8g2.drawFrame(4, 28, 120, 12);
        u8g2.drawBox(5, 29, done, 10);
        drawCentered(buf, 55);
    } while (u8g2.nextPage());
}

void handleHabits() {
    if (buttons.addMinusCombo || buttons.chooseLong) {
        exitToNormal();
        return;
    }
    if (buttons.addPress) settingStep = (settingStep + 1) % HABIT_COUNT;
    if (buttons.minusPress) settingStep = (settingStep + HABIT_COUNT - 1) % HABIT_COUNT;
    if (buttons.choosePress) stats.habitMask ^= (1 << settingStep);

    char label[9];
    strcpy_P(label, habitText[settingStep]);
    lcd.setCursor(0, 0);
    lcd.print(F("Habit "));
    lcd.print(settingStep + 1);
    lcd.print('/');
    lcd.print(HABIT_COUNT);
    lcd.print("        ");
    lcd.setCursor(0, 1);
    lcd.print((stats.habitMask & (1 << settingStep)) ? F("[OK] ") : F("[  ] "));
    lcd.print(label);
    byte used = 5 + strlen(label);
    while (used++ < 16) lcd.print(' ');

    u8g2.firstPage();
    do {
        u8g2.setFont(u8g2_font_6x12_tf);
        drawCentered("HABITS", 12);
        drawCentered(label, 34);
        drawCentered((stats.habitMask & (1 << settingStep)) ? "DONE" : "TODO", 54);
    } while (u8g2.nextPage());
}

void resetGame() {
    basketX = 56;
    gameScore = 0;
    gameLives = 3;
    gameRunning = false;
    star.x = random(0, 120);
    star.y = 0;
    star.speed = 2;
}

void handleGame() {
    if (buttons.addMinusCombo || buttons.chooseLong) {
        exitToNormal();
        return;
    }
    if (buttons.choosePress) {
        if (gameLives == 0) resetGame();
        gameRunning = !gameRunning;
        if (gameRunning && stats.gamesPlayed < 255) stats.gamesPlayed++;
    }
    if (buttons.addPress && basketX < 108) basketX += 6;
    if (buttons.minusPress && basketX > 0) basketX -= 6;

    if (gameRunning && millis() - lastGameTick > 90) {
        lastGameTick = millis();
        star.y += star.speed;
        if (star.y >= 55) {
            if (star.x + 4 >= basketX && star.x <= basketX + 20) {
                gameScore++;
                tone(BUZZER_TONE_PIN, NOTE_C5, 50);
            } else if (gameLives > 0) {
                gameLives--;
                tone(BUZZER_TONE_PIN, NOTE_D4, 80);
            }
            star.x = random(0, 120);
            star.y = 0;
            star.speed = 2 + min((byte)3, (byte)(gameScore / 5));
            if (gameLives == 0) gameRunning = false;
        }
    }
    lcd.setCursor(0, 0);
    lcd.print(gameLives == 0 ? F("Game Over       ") : (gameRunning ? F("Catch Stars RUN ") : F("Catch Stars PAU ")));
    lcd.setCursor(0, 1);
    lcd.print(F("Score "));
    lcd.print(gameScore);
    lcd.print(F(" Life "));
    lcd.print(gameLives);
    lcd.print("   ");
    drawGameOLED();
}

void drawGameOLED() {
    u8g2.firstPage();
    do {
        u8g2.setFont(u8g2_font_5x8_tf);
        u8g2.setCursor(0, 8);
        u8g2.print("S:");
        u8g2.print(gameScore);
        u8g2.setCursor(96, 8);
        u8g2.print("L:");
        u8g2.print(gameLives);
        u8g2.drawLine(0, 10, 127, 10);
        u8g2.drawStr(star.x, star.y + 16, "*");
        u8g2.drawBox(basketX, 58, 22, 4);
        u8g2.drawFrame(basketX + 2, 54, 18, 4);
        if (!gameRunning) drawCentered(gameLives == 0 ? "GAME OVER" : "PRESS CHOOSE", 36);
    } while (u8g2.nextPage());
}

void checkSpecialDay() {
    if (lastSpecialDay == nowTime.day) return;
    byte type = 0;
    if (nowTime.month == 1 && nowTime.day == 1) type = 1;
    else if (nowTime.month == 5 && nowTime.day == 1) type = 2;
    else if (nowTime.month == cfg.birthdayMonth && nowTime.day == cfg.birthdayDay) type = 3;
    if (type != 0 && nowTime.hour >= 8) showSpecialDay(type);
}

void showSpecialDay(byte type) {
    lastSpecialDay = nowTime.day;
    mode = MODE_SPECIAL_DAY;
    settingStep = type;
    lastLCDUpdate = millis();
    lcd.clear();
    startMelody(type == 3 ? 0 : 1);
}

void handleSpecialDay() {
    if (buttons.choosePress || buttons.addMinusCombo || millis() - lastLCDUpdate > SPECIAL_SHOW_MS) {
        stopMelody();
        exitToNormal();
        return;
    }
    if (lastLCDUpdate == 0) lastLCDUpdate = millis();
    lcd.setCursor(0, 0);
    if (settingStep == 1) lcdPrintPadded("Happy New Year");
    else if (settingStep == 2) lcdPrintPadded("Happy May Day");
    else lcdPrintPadded("Happy Birthday");
    lcd.setCursor(0, 1);
    lcdPrintPadded("Best wishes!");
    drawSpecialOLED(settingStep);
}

void checkDailySummary() {
    if (lastSummaryDay == nowTime.day) return;
    if (nowTime.hour == DAILY_SUMMARY_HOUR && nowTime.minute == 0 && nowTime.second == 0) {
        showDailySummary(true);
    }
}

void showDailySummary(bool markShown) {
    if (markShown) lastSummaryDay = nowTime.day;
    mode = MODE_DAILY_SUMMARY;
    lastLCDUpdate = millis();
    lcd.clear();
}

void handleDailySummary() {
    if (buttons.choosePress || buttons.addMinusCombo || millis() - lastLCDUpdate > SUMMARY_SHOW_MS) {
        exitToNormal();
        return;
    }
    if (lastLCDUpdate == 0) lastLCDUpdate = millis();
    lcd.setCursor(0, 0);
    if (stats.focusMinutes >= 50) lcdPrintPadded("Great Focus!");
    else if (stats.quickStops > 0 && stats.snoozeCount == 0) lcdPrintPadded("Good Control!");
    else lcdPrintPadded("Keep Going :)");
    lcd.setCursor(0, 1);
    lcd.print(F("F"));
    lcd.print(stats.focusMinutes);
    lcd.print(F(" Zz"));
    lcd.print(stats.snoozeCount);
    lcd.print(F(" G"));
    lcd.print(stats.gamesPlayed);
    lcd.print(F(" H"));
    byte habitDone = 0;
    for (byte i = 0; i < HABIT_COUNT; i++) if (stats.habitMask & (1 << i)) habitDone++;
    lcd.print(habitDone);
    lcd.print("   ");
    drawSummaryOLED();
}

void drawOLEDClock() {
    float secAngle = (nowTime.second * 6.0f - 90.0f) * DEG_TO_RAD;
    float minAngle = ((nowTime.minute + nowTime.second / 60.0f) * 6.0f - 90.0f) * DEG_TO_RAD;
    float hourAngle = (((nowTime.hour % 12) + nowTime.minute / 60.0f) * 30.0f - 90.0f) * DEG_TO_RAD;

    u8g2.firstPage();
    do {
        u8g2.drawCircle(64, 32, 28);
        u8g2.drawCircle(64, 32, 27);
        for (byte i = 0; i < 12; i++) {
            float a = (i * 30.0f - 90.0f) * DEG_TO_RAD;
            int x1 = 64 + 24 * cos(a);
            int y1 = 32 + 24 * sin(a);
            int x2 = 64 + 27 * cos(a);
            int y2 = 32 + 27 * sin(a);
            u8g2.drawLine(x1, y1, x2, y2);
        }
        u8g2.drawLine(64, 32, 64 + 15 * cos(hourAngle), 32 + 15 * sin(hourAngle));
        u8g2.drawLine(64, 32, 64 + 21 * cos(minAngle), 32 + 21 * sin(minAngle));
        u8g2.drawLine(64, 32, 64 + 25 * cos(secAngle), 32 + 25 * sin(secAngle));
        u8g2.drawDisc(64, 32, 2);
    } while (u8g2.nextPage());
}

void drawSpecialOLED(byte type) {
    u8g2.firstPage();
    do {
        u8g2.setFont(u8g2_font_6x12_tf);
        if (type == 1) {
            drawCentered("NEW YEAR", 12);
            drawFireworks();
        } else if (type == 2) {
            drawCentered("MAY DAY", 12);
            u8g2.drawBitmap(60, 24, 1, 16, iconGift);
        } else {
            drawCentered("BIRTHDAY", 12);
            u8g2.drawBitmap(60, 24, 1, 16, iconCake);
        }
        drawCentered("Best Wishes", 60);
    } while (u8g2.nextPage());
}

void drawFireworks() {
    byte phase = (millis() / 200) % 4;
    for (byte c = 0; c < 3; c++) {
        byte cx = 28 + c * 34;
        byte cy = 30 + (c % 2) * 8;
        for (byte i = 0; i < 8; i++) {
            float a = i * 45.0f * DEG_TO_RAD;
            byte r = 3 + phase * 3;
            u8g2.drawLine(cx, cy, cx + r * cos(a), cy + r * sin(a));
        }
    }
}

void drawSummaryOLED() {
    u8g2.firstPage();
    do {
        u8g2.setFont(u8g2_font_6x12_tf);
        drawCentered("TODAY", 12);
        u8g2.drawBitmap(60, 20, 1, 8, iconSmile);
        u8g2.setCursor(10, 46);
        u8g2.print("Focus ");
        u8g2.print(stats.focusMinutes);
        u8g2.print(" min");
        u8g2.setCursor(10, 60);
        byte habitDone = 0;
        for (byte i = 0; i < HABIT_COUNT; i++) if (stats.habitMask & (1 << i)) habitDone++;
        u8g2.print("Zz ");
        u8g2.print(stats.snoozeCount);
        u8g2.print(" Habit ");
        u8g2.print(habitDone);
    } while (u8g2.nextPage());
}

void drawCentered(const char* text, byte y) {
    int w = u8g2.getStrWidth(text);
    u8g2.drawStr((128 - w) / 2, y, text);
}
