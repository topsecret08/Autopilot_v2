#ifndef _RGB_LCD_H_
#define _RGB_LCD_H_

#include <stdint.h>

#include "driver/gpio.h"
#include "driver/i2c.h"
#include "esp_err.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_rgb.h"
#include "esp_lcd_touch.h"

#define CONFIG_EXAMPLE_LCD_TOUCH_CONTROLLER_GT911 1

#define I2C_MASTER_SCL_IO           9
#define I2C_MASTER_SDA_IO           8
#define I2C_MASTER_NUM              0
#define I2C_MASTER_FREQ_HZ          400000
#define I2C_MASTER_TX_BUF_DISABLE   0
#define I2C_MASTER_RX_BUF_DISABLE   0
#define I2C_MASTER_TIMEOUT_MS       1000

#define GPIO_INPUT_IO_4    4
#define GPIO_INPUT_PIN_SEL  1ULL<<GPIO_INPUT_IO_4

#define EXAMPLE_LCD_H_RES               (800)
#define EXAMPLE_LCD_V_RES               (480)
#define EXAMPLE_LCD_PIXEL_CLOCK_HZ      (16 * 1000 * 1000)
#define EXAMPLE_RGB_BIT_PER_PIXEL       (16)
#define EXAMPLE_RGB_DATA_WIDTH          (16)
/* Bounce buffer lives in internal DMA RAM (bounce_lines * 800 * 2 bytes).
 * 10 lines = 16000 B, the value used by the official Waveshare example; the
 * size must satisfy size * N = width * height with N even (8000 * 48).
 * main.c passes fewer lines only if the LVGL task stack had to fall back to
 * internal RAM and that block is no longer free. */
#define EXAMPLE_RGB_BOUNCE_LINES        (10)
#define EXAMPLE_RGB_BOUNCE_BUFFER_SIZE  (EXAMPLE_LCD_H_RES * EXAMPLE_RGB_BOUNCE_LINES)
#define EXAMPLE_LCD_IO_RGB_DISP         (-1)
#define EXAMPLE_LCD_IO_RGB_VSYNC        (GPIO_NUM_3)
#define EXAMPLE_LCD_IO_RGB_HSYNC        (GPIO_NUM_46)
#define EXAMPLE_LCD_IO_RGB_DE           (GPIO_NUM_5)
#define EXAMPLE_LCD_IO_RGB_PCLK         (GPIO_NUM_7)
#define EXAMPLE_LCD_IO_RGB_DATA0        (GPIO_NUM_14)
#define EXAMPLE_LCD_IO_RGB_DATA1        (GPIO_NUM_38)
#define EXAMPLE_LCD_IO_RGB_DATA2        (GPIO_NUM_18)
#define EXAMPLE_LCD_IO_RGB_DATA3        (GPIO_NUM_17)
#define EXAMPLE_LCD_IO_RGB_DATA4        (GPIO_NUM_10)
#define EXAMPLE_LCD_IO_RGB_DATA5        (GPIO_NUM_39)
#define EXAMPLE_LCD_IO_RGB_DATA6        (GPIO_NUM_0)
#define EXAMPLE_LCD_IO_RGB_DATA7        (GPIO_NUM_45)
#define EXAMPLE_LCD_IO_RGB_DATA8        (GPIO_NUM_48)
#define EXAMPLE_LCD_IO_RGB_DATA9        (GPIO_NUM_47)
#define EXAMPLE_LCD_IO_RGB_DATA10       (GPIO_NUM_21)
#define EXAMPLE_LCD_IO_RGB_DATA11       (GPIO_NUM_1)
#define EXAMPLE_LCD_IO_RGB_DATA12       (GPIO_NUM_2)
#define EXAMPLE_LCD_IO_RGB_DATA13       (GPIO_NUM_42)
#define EXAMPLE_LCD_IO_RGB_DATA14       (GPIO_NUM_41)
#define EXAMPLE_LCD_IO_RGB_DATA15       (GPIO_NUM_40)

#define EXAMPLE_LCD_IO_RST              (-1)
#define EXAMPLE_PIN_NUM_BK_LIGHT        (-1)
#define EXAMPLE_LCD_BK_LIGHT_ON_LEVEL   (1)
#define EXAMPLE_LCD_BK_LIGHT_OFF_LEVEL  !EXAMPLE_LCD_BK_LIGHT_ON_LEVEL

#define EXAMPLE_TOUCH_RESET_GPIO        (GPIO_NUM_4)
#define EXAMPLE_PIN_NUM_TOUCH_RST       (-1)
#define EXAMPLE_PIN_NUM_TOUCH_INT       (-1)

esp_err_t waveshare_esp32_s3_rgb_lcd_init(uint8_t num_fbs,
                                          uint8_t bounce_lines,
                                          esp_lcd_panel_handle_t *panel_handle,
                                          esp_lcd_touch_handle_t *touch_handle);

esp_err_t waveshare_rgb_lcd_backlight_on(void);

/* CH422G EXIO output bit control (mask bits set/cleared in EXIO register 0x38).
 * Waveshare ESP32-S3-Touch-LCD-7 extended IO map (official example):
 *   EXIO0 (0x01) = spare
 *   EXIO1 (0x02) = GT911 reset
 *   EXIO2 (0x04) = LCD backlight
 *   EXIO3 (0x08) = LCD reset
 *   EXIO4 (0x10) = TF card CS, active low
 *   EXIO5 (0x20) = USB select
 */
#define WAVESHARE_EXIO_TF_CS   0x10u
#define WAVESHARE_EXIO_TP_RST  0x02u
#define WAVESHARE_EXIO_LCD_BL  0x04u
#define WAVESHARE_EXIO_LCD_RST 0x08u
#define WAVESHARE_EXIO_USB_SEL 0x20u
esp_err_t waveshare_rgb_lcd_exio_set_bits(uint8_t mask, bool set);
/* Read the EXIO pin levels (RD-IO). Returns 0xFF if the read fails. */
uint8_t waveshare_rgb_lcd_exio_read(void);

#endif
