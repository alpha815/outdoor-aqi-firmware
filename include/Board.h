#pragma once
// LOLIN D32 pin map.

// SHT4x (I2C)
#define BOARD_I2C_SDA 21
#define BOARD_I2C_SCL 22
#define BOARD_I2C_HZ 100000

// PMS5003 (UART2). PMS TX -> ESP RX.
#define BOARD_PMS_RX 16
#define BOARD_PMS_TX 17
#define BOARD_PMS_SET 18 // HIGH = run, LOW = sleep

// Battery: VBAT -> 100k/100k divider -> GPIO35 (ADC1, works with Wi-Fi on)
#define BOARD_VBAT_PIN 35
#define BOARD_VBAT_DIVIDER 2.0f

// Activity status LED (on-board LED of the LOLIN D32)
#define BOARD_LED_STATUS 5
#define BOARD_LED_ACTIVE_LOW 1 // 1: LED lights when the pin is LOW
