#pragma once
#include <Arduino.h>

/**
 * Waveshare ESP32-S3 4.2-inch RLCD Hardware Pinout
 */

// Display: 4.2" Reflective LCD (ST7305 SPI Controller)
#define PIN_RLCD_SCK       11  // SPI Clock
#define PIN_RLCD_MOSI      12  // SPI MOSI / Data
#define PIN_RLCD_DC         5  // Data / Command select
#define PIN_RLCD_CS        40  // Chip Select (active LOW)
#define PIN_RLCD_RST       41  // Hardware Reset (active LOW)

#define RLCD_WIDTH        400  // Display Width in Pixels
#define RLCD_HEIGHT       300  // Display Height in Pixels

// I2C Bus (SHTC3 Climate Sensor)
#define PIN_I2C_SDA        13
#define PIN_I2C_SCL        14

// Audio Power Amplifier (Keep LOW to mute and save power)
#define PIN_PA_ENABLE      46

// Buttons & Battery ADC
#define PIN_BTN_BOOT        0  // BOOT button
#define PIN_BTN_KEY        18  // KEY button (Long-press > 1.5s -> Return to Launcher)
#define PIN_BATTERY_ADC     4  // ADC1_CH3
