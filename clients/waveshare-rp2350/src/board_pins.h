#pragma once
#include "pico/stdlib.h"

// Waveshare RP2350-ePaper-1.54 pin map
#define EPD_WIDTH 200
#define EPD_HEIGHT 200
#define EPD_BUF_SIZE 5000

// Shared I2C (PCF85063 RTC 0x51, SHTC3 0x70)
#define PIN_I2C_SDA 6
#define PIN_I2C_SCL 7
#define I2C_INST i2c1
#define PCF85063_ADDR 0x51
#define SHTC3_ADDR 0x70

// e-Paper SPI1? Use SPI1 per original board map: CS=9, SCK=10, MOSI=11, DC=12, RST=14, BUSY=15, PWR=13
#define EPD_SPI spi1
#define PIN_EPD_CS 9
#define PIN_EPD_SCK 10
#define PIN_EPD_MOSI 11
#define PIN_EPD_DC 12
#define PIN_EPD_PWR 13
#define PIN_EPD_RST 14
#define PIN_EPD_BUSY 15

// SD card SPI0: CLK=18, MOSI=19, MISO=20, CS=23
#define SD_SPI spi0
#define PIN_SD_CLK 18
#define PIN_SD_MOSI 19
#define PIN_SD_MISO 20
#define PIN_SD_CS 23

// Power/buttons
#define PIN_PWR_KEY 24
#define PIN_LED 25
#define PIN_BAT_CONTROL 28
#define PIN_AUDIO_PA 0
