#include <Arduino.h>
#include <DS1302.h>
#include <LiquidCrystal.h>
#include <U8g2lib.h>
#include "Config.h"

// ==================== 编译开关 ====================
#define USE_OLED_CLOCK       // 启用OLED模拟时钟
#define USE_KALMAN_FILTER    // 启用卡尔曼滤波
#define USE_MUSIC            // 启用音乐功能
#define USE_HOURLY_CHIME     // 启用整点报时
#define USE_TEMP_ALARM       // 启用温度报警
// #define USE_GAME           // 启用游戏功能(如果需要)

// ==================== 全局对象 ====================
LiquidCrystal lcd(LCD_RS_PIN, LCD_EN_PIN, LCD_D4_PIN, LCD_D5_PIN, LCD_D6_PIN, LCD_D7_PIN);
DS1302 rtc(DS1302_CE_PIN, DS1302_IO_PIN, DS1302_SCLK_PIN);

#ifdef USE_OLED_CLOCK
U8G2_SSD1306_128X64_NONAME_1_SW_I2C u8g2(U8G2_R0, SW_I2C_PIN_SCL, SW_I2C_PIN_SDA, OLED_PIN_RST);
#endif

// ==================== 数据结构 ====================
struct DateTime {
    int year, month, day, hour, minute, second, dayOfWeek;
};

struct ClockState {
    DateTime currentTime;
    float temperature;
    float temperatureFiltered;
    float kalmanX, kalmanP;
    unsigned long lastDisplayUpdate = 0;
    unsigned long lastSecondUpdate = 0;
    int lastSecondDisplayed = -1;
};

// ==================== 全局变量 ====================
ClockState state;

int alarmHour = 7;
int alarmMinute = 30;
float alarmTempThreshold = DEFAULT_ALARM_TEMP;
bool alarmActive = false;
unsigned long alarmStartTime = 0;
unsigned long hourlyChimeLastHour = 25;
unsigned long tempAlarmLastTime = 0;

bool stopwatchRunning = false;
unsigned long stopwatchStartTime = 0;
unsigned long stopwatchPausedTime = 0;

bool countdownRunning = false;
int countdownHours = 0, countdownMinutes = 0, countdownSeconds = 0;
unsigned long countdownTargetTime = 0;
unsigned long countdownBeepStartTime = 0;
bool countdownBeeping = false;

// ==================== 系统模式 ====================
enum class SystemMode {
    NORMAL, SET_TIME, SET_ALARM,
    STOPWATCH, COUNTDOWN_SET, COUNTDOWN_RUNNING,
    TEMP_DISPLAY
};
SystemMode currentMode = SystemMode::NORMAL;
int settingStep = 0;
unsigned long settingEntryTime = 0;
DateTime tempDateTime;

// ==================== 按键状态 ====================
unsigned long btnChooseTime = 0, btnAddTime = 0, btnMinusTime = 0;
bool btnAddLongPressed = false, btnMinusLongPressed = false;
unsigned long btnAddStartTime = 0, btnMinusStartTime = 0;

// ==================== OLED时钟参数 ====================
#ifdef USE_OLED_CLOCK
const int OLED_CENTER_X = 64;
const int OLED_CENTER_Y = 32;
const int OLED_RADIUS = 28;
const int HOUR_HAND_LEN = 15;
const int MINUTE_HAND_LEN = 20;
const int SECOND_HAND_LEN = 24;
#endif

// ==================== 音乐数据 (小星星) ====================
#ifdef USE_MUSIC
const int melody[] PROGMEM = {
    NOTE_C4, NOTE_C4, NOTE_G4, NOTE_G4, NOTE_A4, NOTE_A4, NOTE_G4,
    NOTE_F4, NOTE_F4, NOTE_E4, NOTE_E4, NOTE_D4, NOTE_D4, NOTE_C4,
    NOTE_G4, NOTE_G4, NOTE_F4, NOTE_F4, NOTE_E4, NOTE_E4, NOTE_D4,
    NOTE_G4, NOTE_G4, NOTE_F4, NOTE_F4, NOTE_E4, NOTE_E4, NOTE_D4,
    NOTE_C4, NOTE_C4, NOTE_G4, NOTE_G4, NOTE_A4, NOTE_A4, NOTE_G4,
    NOTE_F4, NOTE_F4, NOTE_E4, NOTE_E4, NOTE_D4, NOTE_D4, NOTE_C4
};
const int durations[] PROGMEM = {
    500, 500, 500, 500, 500, 500, 1000,
    500, 500, 500, 500, 500, 500, 1000,
    500, 500, 500, 500, 500, 500, 1000,
    500, 500, 500, 500, 500, 500, 1000,
    500, 500, 500, 500, 500, 500, 1000,
    500, 500, 500, 500, 500, 500, 1000
};
const int songLength = sizeof(melody) / sizeof(int);
volatile bool musicShouldStop = false;
#endif

// ==================== 函数声明 ====================
void readTime();
void readTemperature();
void calculateDayOfWeek(DateTime& dt);
String getWeekdayString(int dow);
int daysInMonth(int year, int month);

void displayLCDNormal();
void displayLCDSetTime();
void displayLCDStopwatch(unsigned long elapsed);
void displayLCDCountdown(unsigned long remaining, bool isBeeping);
void displayLCDSetAlarm();

#ifdef USE_OLED_CLOCK
void initOLED();
void displayOLEDClock(int h, int m, int s);
#endif

void enterTimeSetting();
void enterAlarmSetting();
void enterStopwatch();
void enterCountdownSet();
void exitSettings(bool save);

void handleTimeSetting();
void handleAlarmSetting();
void handleStopwatch();
void handleCountdownSet();
void handleCountdownRunning();

void checkHourlyChime();
void checkAlarmTrigger();
void handleActiveAlarm();
void checkTemperatureAlarm();

bool checkButtonPress(int pin, unsigned long& lastTime, unsigned long debounce);
bool checkButtonHold(int pin, unsigned long& lastTime, unsigned long interval);
bool checkLongPress(int pin, bool& state, unsigned long& startTime, unsigned long threshold);
bool checkMultiPress(int pin1, int pin2, unsigned long& lastTime, unsigned long debounce);

#ifdef USE_MUSIC
void playMusic();
void stopMusic();
#endif

#ifdef USE_KALMAN_FILTER
float kalmanFilter(float measurement);
#endif

// ==================== 设置 ====================
void setup() {
    // LCD引脚
    pinMode(LCD_RS_PIN, OUTPUT);
    pinMode(LCD_EN_PIN, OUTPUT);
    pinMode(LCD_D4_PIN, OUTPUT);
    pinMode(LCD_D5_PIN, OUTPUT);
    pinMode(LCD_D6_PIN, OUTPUT);
    pinMode(LCD_D7_PIN, OUTPUT);

    // 按键引脚 (上拉模式)
    pinMode(BUTTON_CHOOSE_PIN, INPUT_PULLUP);
    pinMode(BUTTON_ADD_PIN, INPUT_PULLUP);
    pinMode(BUTTON_MINUS_PIN, INPUT_PULLUP);

    // 蜂鸣器引脚
    pinMode(BUZZER_TONE_PIN, OUTPUT);

    // 初始化LCD
    lcd.begin(16, 2);
    lcd.clear();

    // 初始化DS1302
    rtc.writeProtect(false);
    rtc.halt(false);

    // 检查RTC是否有效
    Time t = rtc.getTime();
    if (t.mon < 1 || t.mon > 12 || t.date < 1 || t.date > 31) {
        rtc.setTime(12, 0, 0);
        rtc.setDate(1, 1, 2025);
    }

    // 初始化温度
    int initADC = analogRead(TEMP_SENSOR_PIN);
    state.temperatureFiltered = (500.0 * initADC) / 1023.0;
    state.kalmanX = state.temperatureFiltered;
    state.kalmanP = 1.0;

    hourlyChimeLastHour = 25;

#ifdef USE_OLED_CLOCK
    initOLED();
#endif

    lcd.setCursor(0, 0);
    lcd.print("Digital Clock");
    lcd.setCursor(0, 1);
    lcd.print("System Ready!");
    delay(1500);
    lcd.clear();
}

// ==================== 主循环 ====================
void loop() {
    unsigned long now = millis();

    switch (currentMode) {
        case SystemMode::NORMAL:
            readTime();
            readTemperature();
            displayLCDNormal();

            checkHourlyChime();
            checkAlarmTrigger();
            checkTemperatureAlarm();

            // 按键处理
            if (checkButtonPress(BUTTON_CHOOSE_PIN, btnChooseTime, BUTTON_DEBOUNCE_DELAY)) {
                enterTimeSetting();
            } else if (checkLongPress(BUTTON_ADD_PIN, btnAddLongPressed, btnAddStartTime, BUTTON_DEBOUNCE_DELAY * BUTTON_LONGTIME_MULTIPLE)) {
                enterStopwatch();
            } else if (checkLongPress(BUTTON_MINUS_PIN, btnMinusLongPressed, btnMinusStartTime, BUTTON_DEBOUNCE_DELAY * BUTTON_LONGTIME_MULTIPLE)) {
                enterCountdownSet();
            } else if (checkMultiPress(BUTTON_ADD_PIN, BUTTON_MINUS_PIN, btnAddTime, BUTTON_DEBOUNCE_DELAY)) {
                enterAlarmSetting();
            }
            break;

        case SystemMode::SET_TIME:
            handleTimeSetting();
            break;

        case SystemMode::SET_ALARM:
            handleAlarmSetting();
            break;

        case SystemMode::STOPWATCH:
            handleStopwatch();
            break;

        case SystemMode::COUNTDOWN_SET:
            handleCountdownSet();
            break;

        case SystemMode::COUNTDOWN_RUNNING:
            handleCountdownRunning();
            break;

        case SystemMode::TEMP_DISPLAY:
            // 温度显示模式
            break;
    }

    // 处理闹钟
    if (alarmActive) {
        handleActiveAlarm();
    }

    // OLED时钟显示 (每秒更新)
#ifdef USE_OLED_CLOCK
    static unsigned long lastOLEDUpdate = 0;
    if (now - lastOLEDUpdate >= 1000 && currentMode == SystemMode::NORMAL) {
        lastOLEDUpdate = now;
        displayOLEDClock(state.currentTime.hour, state.currentTime.minute, state.currentTime.second);
    }
#endif

    delay(50);
}

// ==================== 时间读取 ====================
void readTime() {
    Time t = rtc.getTime();
    state.currentTime.year = t.year;
    state.currentTime.month = t.mon;
    state.currentTime.day = t.date;
    state.currentTime.hour = t.hour;
    state.currentTime.minute = t.min;
    state.currentTime.second = t.sec;
    calculateDayOfWeek(state.currentTime);
}

// ==================== 温度读取 ====================
void readTemperature() {
    int adcValue = analogRead(TEMP_SENSOR_PIN);
    float rawTemp = (500.0 * adcValue) / 1023.0;

#ifdef USE_KALMAN_FILTER
    state.temperatureFiltered = kalmanFilter(rawTemp);
#else
    state.temperatureFiltered = rawTemp;
#endif
}

// ==================== 卡尔曼滤波 ====================
#ifdef USE_KALMAN_FILTER
float kalmanFilter(float measurement) {
    float Q = 0.001;  // 过程噪声
    float R = 0.09;   // 测量噪声

    float P_minus = state.kalmanP + Q;
    float K = P_minus / (P_minus + R);
    state.kalmanX = state.kalmanX + K * (measurement - state.kalmanX);
    state.kalmanP = (1 - K) * P_minus;
    return state.kalmanX;
}
#endif

// ==================== 星期计算 ====================
void calculateDayOfWeek(DateTime& dt) {
    int d = dt.day, m = dt.month, y = dt.year;
    if (m <= 2) { m += 12; y--; }
    dt.dayOfWeek = (d + 2*m + 3*(m+1)/5 + y + y/4 - y/100 + y/400) % 7 + 1;
}

String getWeekdayString(int dow) {
    switch (dow) {
        case 1: return "Mon"; case 2: return "Tue"; case 3: return "Wed";
        case 4: return "Thu"; case 5: return "Fri"; case 6: return "Sat"; case 7: return "Sun";
        default: return "Err";
    }
}

int daysInMonth(int year, int month) {
    if (month == 2) return ((year%4==0 && year%100!=0) || (year%400==0)) ? 29 : 28;
    if (month==4 || month==6 || month==9 || month==11) return 30;
    return 31;
}

// ==================== LCD显示函数 ====================
void formatNum(int col, int row, int num, int digits) {
    lcd.setCursor(col, row);
    char buf[12];
    itoa(num, buf, 10);
    int len = strlen(buf);
    for (int i = 0; i < digits - len; i++) lcd.print('0');
    lcd.print(buf);
}

void displayLCDNormal() {
    unsigned long now = millis();

    if (state.currentTime.second != state.lastSecondDisplayed || now - state.lastDisplayUpdate > 1000) {
        state.lastDisplayUpdate = now;
        state.lastSecondDisplayed = state.currentTime.second;

        // 第一行: 日期和星期
        formatNum(0, 0, state.currentTime.year, 4); lcd.print("-");
        formatNum(5, 0, state.currentTime.month, 2); lcd.print("-");
        formatNum(8, 0, state.currentTime.day, 2);
        lcd.setCursor(11, 0);
        lcd.print(getWeekdayString(state.currentTime.dayOfWeek));

        // 第二行: 时间和温度
        formatNum(0, 1, state.currentTime.hour, 2); lcd.print(":");
        formatNum(3, 1, state.currentTime.minute, 2); lcd.print(":");
        formatNum(6, 1, state.currentTime.second, 2);
        lcd.print(" ");
        lcd.print(state.temperatureFiltered, 1);
        lcd.print((char)223); lcd.print("C");
    }

    // 闹钟提示
    if (alarmActive) {
        lcd.setCursor(0, 0);
        lcd.print("ALARM! Press Any");
        lcd.setCursor(0, 1);
        lcd.print("Key to Stop    ");
    }
}

void displayLCDSetTime() {
    lcd.clear();
    lcd.setCursor(0, 0);
    if (settingStep == 5) lcd.print(">"); else lcd.print(" ");
    formatNum(1, 0, tempDateTime.year, 4);
    lcd.print("-");
    if (settingStep == 4) lcd.print(">"); else lcd.print(" ");
    formatNum(6, 0, tempDateTime.month, 2);
    lcd.print("-");
    if (settingStep == 3) lcd.print(">"); else lcd.print(" ");
    formatNum(9, 0, tempDateTime.day, 2);

    lcd.setCursor(13, 0); lcd.print("Set");

    lcd.setCursor(0, 1);
    if (settingStep == 0) lcd.print(">"); else lcd.print(" ");
    formatNum(1, 1, tempDateTime.hour, 2); lcd.print(":");
    if (settingStep == 1) lcd.print(">"); else lcd.print(" ");
    formatNum(5, 1, tempDateTime.minute, 2); lcd.print(":");
    if (settingStep == 2) lcd.print(">"); else lcd.print(" ");
    formatNum(9, 1, tempDateTime.second, 2);
    lcd.print(" ");
    lcd.print(getWeekdayString(tempDateTime.dayOfWeek));
}

void displayLCDStopwatch(unsigned long elapsed) {
    unsigned long totalSec = elapsed / 1000;
    unsigned long hours = totalSec / 3600;
    unsigned long minutes = (totalSec % 3600) / 60;
    unsigned long seconds = totalSec % 60;
    unsigned long tenths = (elapsed % 1000) / 10;

    lcd.setCursor(0, 0);
    if (stopwatchRunning) lcd.print("Stopwatch: RUN  ");
    else if (elapsed > 0) lcd.print("Stopwatch: PAUSE");
    else lcd.print("Stopwatch: READY");

    lcd.setCursor(0, 1);
    if (hours > 0) {
        formatNum(0, 1, hours, 2); lcd.print(":");
        formatNum(3, 1, minutes, 2); lcd.print(":");
        formatNum(6, 1, seconds, 2);
    } else {
        formatNum(0, 1, minutes, 2); lcd.print(":");
        formatNum(3, 1, seconds, 2); lcd.print(".");
        formatNum(6, 1, tenths, 2);
    }
}

void displayLCDCountdown(unsigned long remaining, bool isBeeping) {
    unsigned long hours = remaining / 3600;
    unsigned long minutes = (remaining % 3600) / 60;
    unsigned long seconds = remaining % 60;

    lcd.setCursor(0, 0);
    if (isBeeping) lcd.print("Countdown: END! ");
    else if (countdownRunning) lcd.print("Countdown: RUN  ");
    else lcd.print("Countdown: PAUSE");

    lcd.setCursor(0, 1);
    formatNum(0, 1, hours, 2); lcd.print("H ");
    formatNum(4, 1, minutes, 2); lcd.print("M ");
    formatNum(8, 1, seconds, 2); lcd.print("S");
}

void displayLCDSetAlarm() {
    lcd.clear();
    lcd.setCursor(0, 0); lcd.print("Set Alarm:");

    lcd.setCursor(0, 1);
    if (settingStep == 0) lcd.print(">"); else lcd.print(" ");
    formatNum(1, 1, alarmHour, 2); lcd.print(":");
    if (settingStep == 1) lcd.print(">"); else lcd.print(" ");
    formatNum(5, 1, alarmMinute, 2);

    lcd.setCursor(10, 1);
    if (settingStep == 2) lcd.print(">"); else lcd.print(" ");
    lcd.print(alarmTempThreshold, 0); lcd.print((char)223); lcd.print("C");
}

// ==================== OLED时钟显示 ====================
#ifdef USE_OLED_CLOCK
void initOLED() {
    u8g2.begin();
    u8g2.setDrawColor(1);
    // 清除屏幕
    u8g2.firstPage();
    do {} while (u8g2.nextPage());
}

void drawClockFace() {
    // 画外圈
    u8g2.drawCircle(OLED_CENTER_X, OLED_CENTER_Y, OLED_RADIUS);
    u8g2.drawCircle(OLED_CENTER_X, OLED_CENTER_Y, OLED_RADIUS - 1);

    // 画刻度和数字
    u8g2.setFont(u8g2_font_u8glib_4_tf);

    for (int i = 1; i <= 12; i++) {
        float angle = (i * 30.0 - 90.0) * DEG_TO_RAD;
        int x1 = OLED_CENTER_X + (OLED_RADIUS - 3) * cos(angle);
        int y1 = OLED_CENTER_Y + (OLED_RADIUS - 3) * sin(angle);
        int x2 = OLED_CENTER_X + (OLED_RADIUS - 1) * cos(angle);
        int y2 = OLED_CENTER_Y + (OLED_RADIUS - 1) * sin(angle);
        u8g2.drawLine(x1, y1, x2, y2);

        char buf[4];
        sprintf(buf, "%d", i);
        int numX = OLED_CENTER_X + (OLED_RADIUS - 10) * cos(angle) - u8g2.getStrWidth(buf)/2;
        int numY = OLED_CENTER_Y + (OLED_RADIUS - 10) * sin(angle) + 3;
        u8g2.drawStr(numX, numY, buf);
    }

    // 中心点
    u8g2.drawDisc(OLED_CENTER_X, OLED_CENTER_Y, 2);
}

void drawClockHands(int h, int m, int s) {
    h = h % 12;
    if (h == 0) h = 12;

    // 秒针 (红色)
    float secAngle = (s * 6.0 - 90.0) * DEG_TO_RAD;
    int secX = OLED_CENTER_X + SECOND_HAND_LEN * cos(secAngle);
    int secY = OLED_CENTER_Y + SECOND_HAND_LEN * sin(secAngle);
    u8g2.drawLine(OLED_CENTER_X, OLED_CENTER_Y, secX, secY);

    // 分针
    float minAngle = ((m + s/60.0) * 6.0 - 90.0) * DEG_TO_RAD;
    int minX = OLED_CENTER_X + MINUTE_HAND_LEN * cos(minAngle);
    int minY = OLED_CENTER_Y + MINUTE_HAND_LEN * sin(minAngle);
    u8g2.drawLine(OLED_CENTER_X, OLED_CENTER_Y, minX, minY);

    // 时针
    float hourAngle = ((h + m/60.0) * 30.0 - 90.0) * DEG_TO_RAD;
    int hourX = OLED_CENTER_X + HOUR_HAND_LEN * cos(hourAngle);
    int hourY = OLED_CENTER_Y + HOUR_HAND_LEN * sin(hourAngle);
    u8g2.drawLine(OLED_CENTER_X, OLED_CENTER_Y, hourX, hourY);
}

void displayOLEDClock(int h, int m, int s) {
    u8g2.firstPage();
    do {
        drawClockFace();
        drawClockHands(h, m, s);
    } while (u8g2.nextPage());
}
#endif

// ==================== 模式切换函数 ====================
void enterTimeSetting() {
    currentMode = SystemMode::SET_TIME;
    settingStep = 0;
    tempDateTime = state.currentTime;
    settingEntryTime = millis();
    lcd.clear();
    displayLCDSetTime();
}

void enterAlarmSetting() {
    currentMode = SystemMode::SET_ALARM;
    settingStep = 0;
    settingEntryTime = millis();
    lcd.clear();
    displayLCDSetAlarm();
}

void enterStopwatch() {
    currentMode = SystemMode::STOPWATCH;
    stopwatchRunning = false;
    stopwatchStartTime = 0;
    stopwatchPausedTime = 0;
    settingEntryTime = millis();
    lcd.clear();
    displayLCDStopwatch(0);
}

void enterCountdownSet() {
    currentMode = SystemMode::COUNTDOWN_SET;
    countdownHours = 0; countdownMinutes = 0; countdownSeconds = 0;
    countdownRunning = false; countdownBeeping = false;
    settingEntryTime = millis();
    lcd.clear();
}

void exitSettings(bool save) {
    if (save && currentMode == SystemMode::SET_TIME) {
        rtc.setTime(tempDateTime.hour, tempDateTime.minute, tempDateTime.second);
        rtc.setDate(tempDateTime.day, tempDateTime.month, tempDateTime.year);
    }
    currentMode = SystemMode::NORMAL;
    alarmActive = false;
    noTone(BUZZER_TONE_PIN);
    lcd.clear();
}

// ==================== 闹钟与报时 ====================
void checkHourlyChime() {
#ifdef USE_HOURLY_CHIME
    if (state.currentTime.minute == 0 && state.currentTime.second == 0) {
        if (state.currentTime.hour != (int)hourlyChimeLastHour) {
            tone(BUZZER_TONE_PIN, HOURLY_CHIME_FREQ, HOURLY_CHIME_DURATION);
            hourlyChimeLastHour = state.currentTime.hour;
        }
    }
#endif
}

void checkAlarmTrigger() {
    if (state.currentTime.hour == alarmHour &&
        state.currentTime.minute == alarmMinute &&
        state.currentTime.second == 0) {
        alarmActive = true;
        alarmStartTime = millis();
    }
}

void handleActiveAlarm() {
    unsigned long now = millis();

#ifdef USE_MUSIC
    // 播放音乐模式
    lcd.setCursor(0, 0);
    lcd.print("ALARM!        ");
    playMusic();
    alarmActive = false;
#else
    if (now - alarmStartTime > ALARM_DURATION) {
        alarmActive = false;
        noTone(BUZZER_TONE_PIN);
        return;
    }

    // 停止按钮
    if (digitalRead(BUTTON_CHOOSE_PIN)==LOW || digitalRead(BUTTON_ADD_PIN)==LOW || digitalRead(BUTTON_MINUS_PIN)==LOW) {
        alarmActive = false;
        noTone(BUZZER_TONE_PIN);
        delay(BUTTON_DEBOUNCE_DELAY);
        return;
    }

    // 间歇蜂鸣
    static unsigned long lastBeep = 0;
    unsigned long interval = 500;
    if (now - lastBeep > interval) {
        lastBeep = now;
        if ((now - alarmStartTime) / interval % 2 == 0) {
            tone(BUZZER_TONE_PIN, ALARM_SOUND_FREQ, interval - 50);
        } else {
            noTone(BUZZER_TONE_PIN);
        }
    }
#endif
}

void checkTemperatureAlarm() {
#ifdef USE_TEMP_ALARM
    if (alarmActive) return;

    if (state.temperatureFiltered >= alarmTempThreshold) {
        unsigned long now = millis();
        if (now - tempAlarmLastTime > TEMP_ALARM_DURATION * 2) {
            tone(BUZZER_TONE_PIN, ALARM_SOUND_FREQ, TEMP_ALARM_DURATION);
            tempAlarmLastTime = now;
        }
    }
#endif
}

// ==================== 各模式处理函数 ====================
void handleTimeSetting() {
    if (millis() - settingEntryTime > 30000) {
        lcd.clear(); lcd.print("Timeout!");
        delay(1000);
        exitSettings(false);
        return;
    }

    if (checkMultiPress(BUTTON_ADD_PIN, BUTTON_MINUS_PIN, btnAddTime, BUTTON_DEBOUNCE_DELAY)) {
        lcd.clear(); lcd.print("Quit!");
        delay(500);
        exitSettings(false);
        return;
    }

    if (checkButtonPress(BUTTON_CHOOSE_PIN, btnChooseTime, BUTTON_DEBOUNCE_DELAY)) {
        settingEntryTime = millis();
        settingStep++;
        if (settingStep > 5) {
            exitSettings(true);
            return;
        }
    }

    if (checkButtonHold(BUTTON_ADD_PIN, btnAddTime, BUTTON_DEBOUNCE_DELAY)) {
        settingEntryTime = millis();
        switch (settingStep) {
            case 0: tempDateTime.hour = (tempDateTime.hour + 1) % 24; break;
            case 1: tempDateTime.minute = (tempDateTime.minute + 1) % 60; break;
            case 2: tempDateTime.second = (tempDateTime.second + 1) % 60; break;
            case 3:
                tempDateTime.day++;
                if (tempDateTime.day > daysInMonth(tempDateTime.year, tempDateTime.month)) tempDateTime.day = 1;
                break;
            case 4:
                tempDateTime.month++;
                if (tempDateTime.month > 12) tempDateTime.month = 1;
                break;
            case 5: tempDateTime.year++; break;
        }
        calculateDayOfWeek(tempDateTime);
    }

    if (checkButtonHold(BUTTON_MINUS_PIN, btnMinusTime, BUTTON_DEBOUNCE_DELAY)) {
        settingEntryTime = millis();
        switch (settingStep) {
            case 0: tempDateTime.hour = (tempDateTime.hour + 23) % 24; break;
            case 1: tempDateTime.minute = (tempDateTime.minute + 59) % 60; break;
            case 2: tempDateTime.second = (tempDateTime.second + 59) % 60; break;
            case 3:
                tempDateTime.day--;
                if (tempDateTime.day < 1) tempDateTime.day = daysInMonth(tempDateTime.year, tempDateTime.month);
                break;
            case 4:
                tempDateTime.month--;
                if (tempDateTime.month < 1) tempDateTime.month = 12;
                break;
            case 5: tempDateTime.year--; break;
        }
        calculateDayOfWeek(tempDateTime);
    }

    displayLCDSetTime();
}

void handleAlarmSetting() {
    if (millis() - settingEntryTime > 30000) {
        exitSettings(false);
        return;
    }

    if (checkMultiPress(BUTTON_ADD_PIN, BUTTON_MINUS_PIN, btnAddTime, BUTTON_DEBOUNCE_DELAY)) {
        exitSettings(false);
        return;
    }

    if (checkButtonPress(BUTTON_CHOOSE_PIN, btnChooseTime, BUTTON_DEBOUNCE_DELAY)) {
        settingEntryTime = millis();
        settingStep++;
        if (settingStep > 2) {
            exitSettings(true);
            return;
        }
    }

    if (checkButtonHold(BUTTON_ADD_PIN, btnAddTime, BUTTON_DEBOUNCE_DELAY)) {
        settingEntryTime = millis();
        switch (settingStep) {
            case 0: alarmHour = (alarmHour + 1) % 24; break;
            case 1: alarmMinute = (alarmMinute + 1) % 60; break;
            case 2: alarmTempThreshold++; if (alarmTempThreshold > 99) alarmTempThreshold = 99; break;
        }
    }

    if (checkButtonHold(BUTTON_MINUS_PIN, btnMinusTime, BUTTON_DEBOUNCE_DELAY)) {
        settingEntryTime = millis();
        switch (settingStep) {
            case 0: alarmHour = (alarmHour + 23) % 24; break;
            case 1: alarmMinute = (alarmMinute + 59) % 60; break;
            case 2: alarmTempThreshold--; if (alarmTempThreshold < 0) alarmTempThreshold = 0; break;
        }
    }

    displayLCDSetAlarm();
}

void handleStopwatch() {
    unsigned long now = millis();

    if (checkMultiPress(BUTTON_ADD_PIN, BUTTON_MINUS_PIN, btnAddTime, BUTTON_DEBOUNCE_DELAY)) {
        exitSettings(false);
        return;
    }

    // CHOOSE: 开始/暂停
    if (checkButtonPress(BUTTON_CHOOSE_PIN, btnChooseTime, BUTTON_DEBOUNCE_DELAY)) {
        if (stopwatchRunning) {
            stopwatchPausedTime += now - stopwatchStartTime;
            stopwatchRunning = false;
        } else {
            stopwatchStartTime = now;
            stopwatchRunning = true;
        }
    }

    // ADD: 重置
    if (!stopwatchRunning && checkButtonPress(BUTTON_ADD_PIN, btnAddTime, BUTTON_DEBOUNCE_DELAY)) {
        stopwatchPausedTime = 0;
        stopwatchStartTime = 0;
    }

    unsigned long elapsed = stopwatchRunning ?
        (stopwatchPausedTime + now - stopwatchStartTime) :
        stopwatchPausedTime;

    displayLCDStopwatch(elapsed);
}

void handleCountdownSet() {
    if (millis() - settingEntryTime > 30000) {
        exitSettings(false);
        return;
    }

    if (checkMultiPress(BUTTON_ADD_PIN, BUTTON_MINUS_PIN, btnAddTime, BUTTON_DEBOUNCE_DELAY)) {
        exitSettings(false);
        return;
    }

    if (checkButtonPress(BUTTON_CHOOSE_PIN, btnChooseTime, BUTTON_DEBOUNCE_DELAY)) {
        settingEntryTime = millis();
        settingStep++;
        if (settingStep > 2) {
            unsigned long total = (unsigned long)countdownHours*3600 + countdownMinutes*60 + countdownSeconds;
            if (total > 0) {
                currentMode = SystemMode::COUNTDOWN_RUNNING;
                countdownTargetTime = millis() + total * 1000UL;
                countdownRunning = true;
                countdownBeeping = false;
                lcd.clear();
            } else {
                settingStep = 0;
            }
            return;
        }
    }

    if (checkButtonHold(BUTTON_ADD_PIN, btnAddTime, BUTTON_DEBOUNCE_DELAY)) {
        settingEntryTime = millis();
        switch (settingStep) {
            case 0: countdownHours = (countdownHours + 1) % 24; break;
            case 1: countdownMinutes = (countdownMinutes + 1) % 60; break;
            case 2: countdownSeconds = (countdownSeconds + 1) % 60; break;
        }
    }

    if (checkButtonHold(BUTTON_MINUS_PIN, btnMinusTime, BUTTON_DEBOUNCE_DELAY)) {
        settingEntryTime = millis();
        switch (settingStep) {
            case 0: countdownHours = (countdownHours + 23) % 24; break;
            case 1: countdownMinutes = (countdownMinutes + 59) % 60; break;
            case 2: countdownSeconds = (countdownSeconds + 59) % 60; break;
        }
    }

    lcd.setCursor(0, 0); lcd.print("Set Timer:");
    lcd.setCursor(0, 1);
    if (settingStep == 0) lcd.print(">"); else lcd.print(" ");
    formatNum(1, 1, countdownHours, 2); lcd.print("H ");
    if (settingStep == 1) lcd.print(">"); else lcd.print(" ");
    formatNum(6, 1, countdownMinutes, 2); lcd.print("M ");
    if (settingStep == 2) lcd.print(">"); else lcd.print(" ");
    formatNum(11, 1, countdownSeconds, 2); lcd.print("S");
}

void handleCountdownRunning() {
    unsigned long now = millis();

    // 结束处理
    if (countdownBeeping) {
        unsigned long beepDur = 3000;
        unsigned long beepInt = 400;
        if (now - countdownBeepStartTime > beepDur) {
            countdownBeeping = false;
            noTone(BUZZER_TONE_PIN);
            exitSettings(false);
            return;
        }
        if ((now - countdownBeepStartTime) / (beepInt/2) % 2 == 0) {
            tone(BUZZER_TONE_PIN, ALARM_SOUND_FREQ, beepInt/2 - 20);
        } else {
            noTone(BUZZER_TONE_PIN);
        }
    } else if (countdownRunning) {
        if (now >= countdownTargetTime) {
            countdownRunning = false;
            countdownBeeping = true;
            countdownBeepStartTime = now;
            tone(BUZZER_TONE_PIN, ALARM_SOUND_FREQ, 100);
        }
    }

    // 按键: CHOOSE暂停/继续, MINUS停止
    if (checkButtonPress(BUTTON_CHOOSE_PIN, btnChooseTime, BUTTON_DEBOUNCE_DELAY)) {
        if (countdownBeeping) {
            countdownBeeping = false;
            noTone(BUZZER_TONE_PIN);
            exitSettings(false);
        } else if (countdownRunning) {
            countdownRunning = false;
        } else if (now < countdownTargetTime) {
            countdownRunning = true;
        }
    }

    if (checkButtonPress(BUTTON_MINUS_PIN, btnMinusTime, BUTTON_DEBOUNCE_DELAY)) {
        countdownRunning = false;
        countdownBeeping = false;
        noTone(BUZZER_TONE_PIN);
        exitSettings(false);
    }

    unsigned long remaining = countdownBeeping ? 0 :
        ((countdownRunning || now < countdownTargetTime) ?
         (countdownTargetTime - now + 999) / 1000 : 0);

    displayLCDCountdown(remaining, countdownBeeping);
}

// ==================== 按键检测函数 ====================
bool checkButtonPress(int pin, unsigned long& lastTime, unsigned long debounce) {
    if (digitalRead(pin) == LOW) {
        if (millis() - lastTime > debounce) {
            lastTime = millis();
            return true;
        }
    }
    return false;
}

bool checkButtonHold(int pin, unsigned long& lastTime, unsigned long interval) {
    if (digitalRead(pin) == LOW) {
        if (millis() - lastTime > interval) {
            lastTime = millis();
            return true;
        }
    }
    return false;
}

bool checkLongPress(int pin, bool& state, unsigned long& startTime, unsigned long threshold) {
    if (digitalRead(pin) == LOW) {
        if (!state) {
            state = true;
            startTime = millis();
        } else {
            if (millis() - startTime >= threshold) {
                state = false;
                return true;
            }
        }
    } else {
        state = false;
    }
    return false;
}

bool checkMultiPress(int pin1, int pin2, unsigned long& lastTime, unsigned long debounce) {
    if (digitalRead(pin1) == LOW && digitalRead(pin2) == LOW) {
        if (millis() - lastTime > debounce) {
            lastTime = millis();
            return true;
        }
    }
    return false;
}

// ==================== 音乐播放 ====================
#ifdef USE_MUSIC
void playMusic() {
    for (int i = 0; i < songLength; i++) {
        if (digitalRead(BUTTON_CHOOSE_PIN)==LOW || digitalRead(BUTTON_ADD_PIN)==LOW || digitalRead(BUTTON_MINUS_PIN)==LOW) {
            noTone(BUZZER_TONE_PIN);
            return;
        }

        int freq = pgm_read_word_near(melody + i);
        int dur = pgm_read_word_near(durations + i);

        if (freq != NOTE_REST) {
            tone(BUZZER_TONE_PIN, freq, dur * 0.9);
        } else {
            noTone(BUZZER_TONE_PIN);
        }

        delay(dur);
    }
    noTone(BUZZER_TONE_PIN);
}
#endif
