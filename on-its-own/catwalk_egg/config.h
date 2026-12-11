// config.h
// Pins and switches for the CatWalk egg's standalone firmware (no app, no radio).
#pragma once

// This firmware's own version, apart from the app-paired egg's.
#define FIRMWARE_VERSION "1.0.10"

// Pins for board revision V2.1 (the model number is printed on the PCB), from the schematic.
// Older boards use SYS_EN 35, SYS_OUT 36, buzzer 33 and RTC INT 41 instead.
constexpr int PIN_SYS_EN  = 41;  // power latch: drive HIGH at once, or the board switches off on battery
constexpr int PIN_SYS_OUT = 40;  // PWR button, reads LOW while pressed
constexpr int PIN_BOOT    = 0;   // BOOT button, reads LOW while pressed
constexpr int PIN_LCD_BL  = 15;  // backlight transistor, PWM
constexpr int PIN_BAT_ADC = 1;   // battery through a 200k/100k divider (reads one third)
constexpr int PIN_BUZZER  = 42;  // passive buzzer
constexpr int PIN_I2C_SDA = 11;  // shared by the touch controller, QMI8658 and PCF85063
constexpr int PIN_I2C_SCL = 10;
constexpr int PIN_IMU_INT1 = 38;
constexpr int PIN_RTC_INT  = 39;
constexpr int PIN_LCD_DC   = 4;   // ST7789 screen on SPI
constexpr int PIN_LCD_CS   = 5;
constexpr int PIN_LCD_SCK  = 6;
constexpr int PIN_LCD_MOSI = 7;
constexpr int PIN_LCD_RST  = 8;
constexpr int PIN_TP_RST   = 13;  // CST816T touch chip, on the I2C bus above
constexpr int PIN_TP_INT   = 14;

constexpr int BACKLIGHT_DUTY = 128;  // of 255
// SPI clock for the screen: a full frame takes about 20 ms to send at 40 MHz.
constexpr int LCD_SPI_HZ = 40000000;

// Light sleep between step-count reads whenever the screen is dark. Never while a computer's USB
// host is there (USB serial drops while the chip sleeps); 0 turns it off on battery and chargers too.
#ifndef SLEEP_WHEN_DARK
#define SLEEP_WHEN_DARK 1
#endif
