#ifndef CONFIG_H
#define CONFIG_H

// ==================== LCD1602 引脚定义 ====================
// LCD RS pin to digital pin 12
// LCD Enable pin to digital pin 11
// LCD D4 pin to digital pin 5
// LCD D5 pin to digital pin 4
// LCD D6 pin to digital pin 3
// LCD D7 pin to digital pin 2
// LCD R/W pin to ground
// LCD VSS pin to ground
// LCD VCC pin to 5V
#define LCD_RS_PIN 12
#define LCD_EN_PIN 11
#define LCD_D4_PIN 5
#define LCD_D5_PIN 4
#define LCD_D6_PIN 3
#define LCD_D7_PIN 2

// ==================== 按键引脚定义 ====================
#define BUTTON_CHOOSE_PIN A0  // 选择键
#define BUTTON_ADD_PIN A1     // 加键
#define BUTTON_MINUS_PIN A2   // 减键

// ==================== 蜂鸣器引脚定义 ====================
#define BUZZER_TONE_PIN 13

// ==================== DS1302 RTC 引脚定义 ====================
#define DS1302_CE_PIN 8    // RST
#define DS1302_IO_PIN 9    // DAT
#define DS1302_SCLK_PIN 10 // CLK

// ==================== 温度传感器引脚定义 ====================
#define TEMP_SENSOR_PIN A3

// ==================== OLED 引脚定义 (软件I2C) ====================
#define SW_I2C_PIN_SCL 6   // OLED SCL
#define SW_I2C_PIN_SDA 7   // OLED SDA
#define OLED_PIN_RST U8X8_PIN_NONE // 不使用RST

// ==================== 常量定义 ====================
#define BUTTON_DEBOUNCE_DELAY 200      // 按键消抖延时(ms)
#define BUTTON_LONGTIME_MULTIPLE 7      // 长按倍数
#define BUTTON_LONG_PRESS_MS 1200       // 长按阈值(ms)
#define BUTTON_COMBO_DELAY 600          // 组合键间隔(ms)
#define DEFAULT_ALARM_TEMP 40.0f       // 默认温度报警阈值(°C)
#define HOURLY_CHIME_FREQ 2093          // 整点报时频率(Hz)
#define ALARM_SOUND_FREQ 2093           // 闹钟报警频率(Hz)
#define ALARM_DURATION 5000             // 闹钟持续时间(ms)
#define HOURLY_CHIME_DURATION 500       // 整点报时持续时间(ms)
#define TEMP_ALARM_DURATION 500         // 温度报警持续时间(ms)

// ==================== Fancy 功能参数 ====================
#define EEPROM_MAGIC 0x43
#define EEPROM_VERSION 1
#define MAX_ALARMS 3
#define MELODY_COUNT 3
#define MAX_SNOOZE_COUNT 3
#define SNOOZE_MINUTES 10
#define ALARM_RING_MS 30000UL
#define QUICK_STOP_WINDOW_MS 8000UL
#define MAX_LAPS 3
#define HABIT_COUNT 3
#define POMODORO_FOCUS_MIN 25
#define POMODORO_BREAK_MIN 5
#define DAILY_SUMMARY_HOUR 23
#define SPECIAL_SHOW_MS 12000UL
#define SUMMARY_SHOW_MS 12000UL
#define DEFAULT_BIRTHDAY_MONTH 9
#define DEFAULT_BIRTHDAY_DAY 1

// ==================== 音符频率定义 ====================
#define NOTE_C4  262
#define NOTE_D4  294
#define NOTE_E4  330
#define NOTE_F4  349
#define NOTE_G4  392
#define NOTE_A4  440
#define NOTE_B4  494
#define NOTE_C5  523
#define NOTE_REST 0

#endif // CONFIG_H
