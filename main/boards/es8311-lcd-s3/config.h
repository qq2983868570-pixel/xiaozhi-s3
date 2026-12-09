#ifndef _BOARD_CONFIG_H_
#define _BOARD_CONFIG_H_

#include <driver/gpio.h>

// ===== 音频：ES8311 codec =====
#define AUDIO_INPUT_SAMPLE_RATE  24000
#define AUDIO_OUTPUT_SAMPLE_RATE 24000

#define AUDIO_I2S_GPIO_MCLK  GPIO_NUM_10
#define AUDIO_I2S_GPIO_WS   GPIO_NUM_4
#define AUDIO_I2S_GPIO_BCLK GPIO_NUM_5
#define AUDIO_I2S_GPIO_DIN  GPIO_NUM_7
#define AUDIO_I2S_GPIO_DOUT GPIO_NUM_6

#define AUDIO_CODEC_PA_PIN       GPIO_NUM_NC
#define AUDIO_CODEC_I2C_SDA_PIN  GPIO_NUM_18
#define AUDIO_CODEC_I2C_SCL_PIN  GPIO_NUM_8
#define AUDIO_CODEC_ES8311_ADDR  ES8311_CODEC_DEFAULT_ADDR

// ===== 按键 / LED =====
#define BUILTIN_LED_GPIO        GPIO_NUM_48
#define BOOT_BUTTON_GPIO        GPIO_NUM_0
#define TOUCH_BUTTON_GPIO       GPIO_NUM_NC
#define VOLUME_UP_BUTTON_GPIO   GPIO_NUM_NC
#define VOLUME_DOWN_BUTTON_GPIO GPIO_NUM_NC

// ===== 编码器 EC11 =====
#define KNOB_A_PIN              GPIO_NUM_13
#define KNOB_B_PIN              GPIO_NUM_12
#define KNOB_SW_PIN             GPIO_NUM_11

// ===== 显示屏 ST7789 240x240 =====
#define DISPLAY_BACKLIGHT_PIN GPIO_NUM_42
#define DISPLAY_MOSI_PIN      GPIO_NUM_47
#define DISPLAY_CLK_PIN       GPIO_NUM_21
#define DISPLAY_DC_PIN        GPIO_NUM_40
#define DISPLAY_RST_PIN       GPIO_NUM_45
#define DISPLAY_CS_PIN        GPIO_NUM_41

#define DISPLAY_WIDTH   240
#define DISPLAY_HEIGHT  240
#define DISPLAY_MIRROR_X     false
#define DISPLAY_MIRROR_Y     false
#define DISPLAY_SWAP_XY      false
#define DISPLAY_INVERT_COLOR true
#define DISPLAY_RGB_ORDER    LCD_RGB_ELEMENT_ORDER_RGB
#define DISPLAY_OFFSET_X     0
#define DISPLAY_OFFSET_Y     0
#define DISPLAY_BACKLIGHT_OUTPUT_INVERT false
#define DISPLAY_SPI_MODE     0

// ===== 音量限制：最低 0，最高 80，默认 5 =====
#define VOLUME_MIN  0
#define VOLUME_MAX  80
#define VOLUME_DEFAULT 5
#define VOLUME_FINE_BELOW 5   // 音量 ≤ 此值时按 1% 细调，其余按 5%
#define VOLUME_STEP_NORMAL 5
#define VOLUME_STEP_FINE   1

// ===== 天气：柳州城中（Open-Meteo，免 Key）=====
#define WEATHER_CITY         "柳州城中"
#define WEATHER_LAT          24.327f
#define WEATHER_LON          109.413f
#define WEATHER_REFRESH_SEC  1800

#endif // _BOARD_CONFIG_H_

// config.h v2.3 2026-12-09
