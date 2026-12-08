#pragma once

// LILYGO T-Encoder-Pro (ESP32-S3R8, 16MB Flash, 8MB OPI PSRAM)
// Official pin mapping from Xinyuan-LilyGO/T-Encoder-Pro

// Physical round 1.2" 390x390 AMOLED QSPI Display (CO5300 or SH8601)
#define SCREEN_WIDTH   390
#define SCREEN_HEIGHT  390
#define SCREEN_CENTER  195
#define SCREEN_RADIUS  195

// Logical pixel-art render canvas (195x195 in fast internal SRAM, crisp 2x DMA-upscaled to 390x390)
#define CANVAS_W       195
#define CANVAS_H       195
#define CANVAS_CX      97
#define CANVAS_CY      97
#define CANVAS_R       97

#define SCREEN_SDIO0   11
#define SCREEN_SDIO1   13
#define SCREEN_SDIO2   7
#define SCREEN_SDIO3   14
#define SCREEN_SCLK    12
#define SCREEN_CS      10
#define SCREEN_RST     4
#define SCREEN_EN      3

// Capacitive Touch I2C (CST816D @ 0x15 or CHSC5816 @ 0x2E)
#define IIC_SDA        5
#define IIC_SCL        6
#define TOUCH_RST      8
#define TOUCH_INT      9
#define CST816_ADDR    0x15
#define CHSC5816_ADDR  0x2E

// Rotary Encoder & Push Switch
#define KNOB_DATA_A    1
#define KNOB_DATA_B    2
#define KNOB_KEY       0

// Onboard Buzzer
#define BUZZER_DATA    17
