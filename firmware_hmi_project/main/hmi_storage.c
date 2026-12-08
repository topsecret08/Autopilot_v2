#include "hmi_storage.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "driver/gpio.h"
#include "driver/sdmmc_host.h"
#include "driver/sdspi_host.h"
#include "driver/spi_common.h"
#include "esp_log.h"
#include "esp_rom_sys.h"
#include "esp_vfs_fat.h"
#include "sdmmc_cmd.h"

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "waveshare_rgb_lcd_port.h"

static const char *TAG = "hmi_storage";

static bool s_sd_ready = false;
static sdmmc_card_t *s_card = NULL;
static bool s_spi_bus_init = false;

static esp_err_t ensure_dir(const char *path)
{
    struct stat st;
    if (stat(path, &st) == 0) {
        return S_ISDIR(st.st_mode) ? ESP_OK : ESP_ERR_INVALID_STATE;
    }
    if (mkdir(path, 0775) == 0) {
        return ESP_OK;
    }
    if (errno == EEXIST) {
        return ESP_OK;
    }
    ESP_LOGW(TAG, "mkdir failed: %s errno=%d", path, errno);
    return ESP_FAIL;
}

esp_err_t hmi_storage_ensure_dirs(void)
{
    if (!s_sd_ready) return ESP_ERR_INVALID_STATE;
    const char *dirs[] = {
        HMI_SD_MOUNT_POINT "/help",
        HMI_SD_MOUNT_POINT "/lessons",
        HMI_SD_MOUNT_POINT "/tests",
        HMI_SD_MOUNT_POINT "/recipes",
        HMI_SD_MOUNT_POINT "/schemes",
        HMI_SD_MOUNT_POINT "/calc",
        HMI_SD_MOUNT_POINT "/images",
        HMI_SD_MOUNT_POINT "/lang",
        HMI_SD_MOUNT_POINT "/logs",
        HMI_SD_MOUNT_POINT "/logs/events",
        HMI_SD_MOUNT_POINT "/logs/process",
        HMI_SD_MOUNT_POINT "/verify",
        HMI_SD_MOUNT_POINT "/history",
        HMI_SD_MOUNT_POINT "/history/backups",
        HMI_SD_MOUNT_POINT "/history/imports",
    };
    for (size_t i = 0; i < sizeof(dirs) / sizeof(dirs[0]); ++i) {
        esp_err_t err = ensure_dir(dirs[i]);
        if (err != ESP_OK) return err;
    }
    return ESP_OK;
}

/* Bit-banged CMD0 probe: tells us whether the card answers at all, separately
 * from the driver. Returns the first non-0xFF response byte (0xFF = no card). */
#if CONFIG_HMI_SD_DEBUG
static int s_probe_delay_us = 1;

static uint8_t sd_probe_xfer(uint8_t out)
{
    uint8_t in = 0;
    for (int b = 0; b < 8; ++b) {
        gpio_set_level(HMI_SD_PIN_MOSI, (out & 0x80) ? 1 : 0);
        out = (uint8_t)(out << 1);
        esp_rom_delay_us(s_probe_delay_us);
        gpio_set_level(HMI_SD_PIN_CLK, 1);
        esp_rom_delay_us(s_probe_delay_us);
        in = (uint8_t)((in << 1) | (gpio_get_level(HMI_SD_PIN_MISO) ? 1 : 0));
        gpio_set_level(HMI_SD_PIN_CLK, 0);
        esp_rom_delay_us(s_probe_delay_us);
    }
    return in;
}

static uint8_t sd_probe_cmd0(bool cs_low)
{
    gpio_reset_pin(HMI_SD_PIN_CLK);
    gpio_reset_pin(HMI_SD_PIN_MOSI);
    gpio_reset_pin(HMI_SD_PIN_MISO);
    gpio_set_direction(HMI_SD_PIN_CLK, GPIO_MODE_OUTPUT);
    gpio_set_direction(HMI_SD_PIN_MOSI, GPIO_MODE_OUTPUT);
    gpio_set_direction(HMI_SD_PIN_MISO, GPIO_MODE_INPUT);
    gpio_set_pull_mode(HMI_SD_PIN_MISO, GPIO_PULLUP_ONLY);
    gpio_set_level(HMI_SD_PIN_CLK, 0);
    gpio_set_level(HMI_SD_PIN_MOSI, 1);

    /* ≥74 clocks with CS deasserted so the card can enter its native state;
     * some cards need more, so give them 256. */
    waveshare_rgb_lcd_exio_set_bits(WAVESHARE_EXIO_TF_CS, true);
    for (int i = 0; i < 32; ++i) (void)sd_probe_xfer(0xFF);

    waveshare_rgb_lcd_exio_set_bits(WAVESHARE_EXIO_TF_CS, !cs_low);
    esp_rom_delay_us(1000);

    (void)sd_probe_xfer(0x40);   /* CMD0 */
    (void)sd_probe_xfer(0x00);
    (void)sd_probe_xfer(0x00);
    (void)sd_probe_xfer(0x00);
    (void)sd_probe_xfer(0x00);
    (void)sd_probe_xfer(0x95);   /* CRC for CMD0 */

    uint8_t r = 0xFF;
    for (int i = 0; i < 64; ++i) {
        r = sd_probe_xfer(0xFF);
        if (r != 0xFF) break;
    }
    waveshare_rgb_lcd_exio_set_bits(WAVESHARE_EXIO_TF_CS, true);
    return r;
}

static void sd_probe_log(void)
{
    uint8_t r_low = sd_probe_cmd0(true);
    uint8_t r_high = sd_probe_cmd0(false);
    s_probe_delay_us = 5;   /* ~100 kHz, slow cards */
    uint8_t r_slow = sd_probe_cmd0(true);
    s_probe_delay_us = 1;
    ESP_LOGI(TAG, "SD CMD0 probe: CS low=0x%02x CS high=0x%02x slow=0x%02x (0xFF = no card)",
             r_low, r_high, r_slow);
}

/* Native (SD) mode CMD0: the answer arrives on the CMD line, not on D0/MISO.
 * This separates "card is dead/unpowered" from "MISO/D0 wire is broken". */
static uint8_t sd_probe_cmd0_native(void)
{
    gpio_reset_pin(HMI_SD_PIN_CLK);
    gpio_reset_pin(HMI_SD_PIN_MOSI);
    gpio_reset_pin(HMI_SD_PIN_MISO);
    gpio_set_direction(HMI_SD_PIN_CLK, GPIO_MODE_OUTPUT);
    gpio_set_direction(HMI_SD_PIN_MOSI, GPIO_MODE_OUTPUT);   /* CMD */
    gpio_set_direction(HMI_SD_PIN_MISO, GPIO_MODE_INPUT);    /* D0 */
    gpio_set_level(HMI_SD_PIN_CLK, 0);
    gpio_set_level(HMI_SD_PIN_MOSI, 1);

    /* Native mode: D3/CS must be high, CMD idles high. */
    waveshare_rgb_lcd_exio_set_bits(WAVESHARE_EXIO_TF_CS, true);
    for (int i = 0; i < 10; ++i) (void)sd_probe_xfer(0xFF);

    (void)sd_probe_xfer(0x40);
    (void)sd_probe_xfer(0x00);
    (void)sd_probe_xfer(0x00);
    (void)sd_probe_xfer(0x00);
    (void)sd_probe_xfer(0x00);
    (void)sd_probe_xfer(0x95);

    /* Release CMD (open drain) and read the R1 response from it. */
    gpio_set_direction(HMI_SD_PIN_MOSI, GPIO_MODE_INPUT);
    gpio_set_pull_mode(HMI_SD_PIN_MOSI, GPIO_PULLUP_ONLY);
    esp_rom_delay_us(50);

    uint8_t r = 0xFF;
    for (int i = 0; i < 16; ++i) {
        uint8_t v = 0;
        for (int b = 0; b < 8; ++b) {
            gpio_set_level(HMI_SD_PIN_CLK, 1);
            esp_rom_delay_us(1);
            v = (uint8_t)((v << 1) | (gpio_get_level(HMI_SD_PIN_MOSI) ? 1 : 0));
            gpio_set_level(HMI_SD_PIN_CLK, 0);
            esp_rom_delay_us(1);
        }
        if (v != 0xFF) { r = v; break; }
    }
    return r;
}

/* D0/MISO line sanity: with an internal pull-down and pull-up the level should
 * follow the pull when nothing drives the line. */
static void sd_probe_line(void)
{
    gpio_reset_pin(HMI_SD_PIN_MISO);
    gpio_set_direction(HMI_SD_PIN_MISO, GPIO_MODE_INPUT);
    gpio_set_pull_mode(HMI_SD_PIN_MISO, GPIO_PULLDOWN_ONLY);
    esp_rom_delay_us(50);
    int pd = gpio_get_level(HMI_SD_PIN_MISO);
    gpio_set_pull_mode(HMI_SD_PIN_MISO, GPIO_PULLUP_ONLY);
    esp_rom_delay_us(50);
    int pu = gpio_get_level(HMI_SD_PIN_MISO);
    ESP_LOGI(TAG, "SD D0 line: pulldown=%d pullup=%d", pd, pu);

    /* The card has internal pull-ups on CMD and D0; CLK has none. A high level
     * with the internal pull-down enabled proves the card is present/wired. */
    gpio_reset_pin(HMI_SD_PIN_MOSI);
    gpio_set_direction(HMI_SD_PIN_MOSI, GPIO_MODE_INPUT);
    gpio_set_pull_mode(HMI_SD_PIN_MOSI, GPIO_PULLDOWN_ONLY);
    esp_rom_delay_us(50);
    int cmd_pd = gpio_get_level(HMI_SD_PIN_MOSI);
    gpio_set_pull_mode(HMI_SD_PIN_MOSI, GPIO_PULLUP_ONLY);
    esp_rom_delay_us(50);
    int cmd_pu = gpio_get_level(HMI_SD_PIN_MOSI);
    ESP_LOGI(TAG, "SD CMD line: pulldown=%d pullup=%d", cmd_pd, cmd_pu);

    /* Drive/read self-test (2 = reads high, 1 = reads low; expect 2 for each).
     * 0 means the line is stuck low (short/ESD), 3 means stuck high. */
    const int pins[3] = { HMI_SD_PIN_CLK, HMI_SD_PIN_MOSI, HMI_SD_PIN_MISO };
    char st[8];
    for (int i = 0; i < 3; ++i) {
        gpio_reset_pin(pins[i]);
        gpio_set_direction(pins[i], GPIO_MODE_INPUT_OUTPUT);
        gpio_set_pull_mode(pins[i], GPIO_FLOATING);
        gpio_set_level(pins[i], 1);
        esp_rom_delay_us(50);
        int hi = gpio_get_level(pins[i]);
        gpio_set_level(pins[i], 0);
        esp_rom_delay_us(50);
        int lo = gpio_get_level(pins[i]);
        gpio_reset_pin(pins[i]);
        st[i] = (char)('0' + ((hi << 1) | lo));
    }
    st[3] = 0;
    ESP_LOGI(TAG, "SD pin self-test CLK/CMD/D0=%s (2 = ok)", st);

    uint8_t native = sd_probe_cmd0_native();
    ESP_LOGI(TAG, "SD native CMD0 response: 0x%02x (0xFF = card silent)", native);
}
#endif /* CONFIG_HMI_SD_DEBUG */

static esp_err_t sd_mount_attempt(sdmmc_host_t *host,
                                  sdspi_device_config_t *slot,
                                  esp_vfs_fat_mount_config_t *mc,
                                  bool cs_low, int freq_khz,
                                  const char *what)
{
    host->max_freq_khz = freq_khz;
    /* Deselect, then drive the requested final level (low when cs_low). */
    waveshare_rgb_lcd_exio_set_bits(WAVESHARE_EXIO_TF_CS, true);
    vTaskDelay(pdMS_TO_TICKS(5));
    waveshare_rgb_lcd_exio_set_bits(WAVESHARE_EXIO_TF_CS, !cs_low);
    vTaskDelay(pdMS_TO_TICKS(5));
#if CONFIG_HMI_SD_DEBUG
    uint8_t exio = waveshare_rgb_lcd_exio_read();
    ESP_LOGI(TAG, "%s: EXIO readback=0x%02x (TF CS bit=%u)", what, exio,
             (unsigned)((exio & WAVESHARE_EXIO_TF_CS) ? 1 : 0));
#endif
    esp_err_t ret = esp_vfs_fat_sdspi_mount(HMI_SD_MOUNT_POINT, host, slot, mc,
                                            &s_card);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "SD %s failed: %s", what, esp_err_to_name(ret));
        s_card = NULL;
        return ret;
    }
    ESP_LOGI(TAG, "SD mounted (%s)", what);
    return ESP_OK;
}

static esp_err_t sdmmc_mount_attempt(esp_vfs_fat_mount_config_t *mc,
                                     int freq_khz, const char *what)
{
    /* SD-режим (1-bit) не использует CS: EXIO4/D3 держим высоким. */
    waveshare_rgb_lcd_exio_set_bits(WAVESHARE_EXIO_TF_CS, true);
    vTaskDelay(pdMS_TO_TICKS(5));

    sdmmc_host_t host = SDMMC_HOST_DEFAULT();
    host.slot = SDMMC_HOST_SLOT_1;
    host.max_freq_khz = freq_khz;

    sdmmc_slot_config_t slot = SDMMC_SLOT_CONFIG_DEFAULT();
    slot.clk = HMI_SD_PIN_CLK;
    slot.cmd = HMI_SD_PIN_MOSI;
    slot.d0 = HMI_SD_PIN_MISO;
    slot.width = 1;
    slot.flags |= SDMMC_SLOT_FLAG_INTERNAL_PULLUP;

    esp_err_t ret = esp_vfs_fat_sdmmc_mount(HMI_SD_MOUNT_POINT, &host, &slot,
                                            mc, &s_card);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "SD %s failed: %s", what, esp_err_to_name(ret));
        s_card = NULL;
        return ret;
    }
    ESP_LOGI(TAG, "SD mounted (%s)", what);
    return ESP_OK;
}

esp_err_t hmi_storage_init(void)
{
    if (s_sd_ready) return ESP_OK;

    /* TF card CS is CH422G EXIO4 (active low). Give the card a high→low
     * select edge, then hold it selected before mount. SDSPI will not toggle
     * EXIO4; using GPIO_NUM_NC means "no GPIO CS". */
    esp_err_t exio_err = waveshare_rgb_lcd_exio_set_bits(WAVESHARE_EXIO_TF_CS, true);
    if (exio_err == ESP_OK) {
        vTaskDelay(pdMS_TO_TICKS(5));
        exio_err = waveshare_rgb_lcd_exio_set_bits(WAVESHARE_EXIO_TF_CS, false);
    }
    if (exio_err != ESP_OK) {
        ESP_LOGW(TAG, "CH422G EXIO4 CS assert failed: %s", esp_err_to_name(exio_err));
        /* Continue: card may still be accessible if CS is already low. */
    } else {
        ESP_LOGI(TAG, "CH422G EXIO4 CS asserted (TF selected)");
    }

    /* Raw CMD0 probe first: it answers "does the card reply at all" without
     * involving the sdspi driver. Pins are returned to GPIO defaults after. */
#if CONFIG_HMI_SD_DEBUG
    sd_probe_log();
    sd_probe_line();
    gpio_reset_pin(HMI_SD_PIN_CLK);
    gpio_reset_pin(HMI_SD_PIN_MOSI);
    gpio_reset_pin(HMI_SD_PIN_MISO);
#endif

    sdmmc_host_t host = SDSPI_HOST_DEFAULT();
    host.slot = SPI2_HOST;
    host.max_freq_khz = SDMMC_FREQ_DEFAULT;

    spi_bus_config_t bus_cfg = {
        .mosi_io_num = HMI_SD_PIN_MOSI,
        .miso_io_num = HMI_SD_PIN_MISO,
        .sclk_io_num = HMI_SD_PIN_CLK,
        .quadwp_io_num = -1,
        .quadhd_io_num = -1,
        .max_transfer_sz = 4096,
    };

    if (!s_spi_bus_init) {
        esp_err_t ret = spi_bus_initialize((spi_host_device_t)host.slot, &bus_cfg, SDSPI_DEFAULT_DMA);
        if (ret == ESP_OK || ret == ESP_ERR_INVALID_STATE) {
            s_spi_bus_init = true;
        } else {
            ESP_LOGW(TAG, "SPI bus init failed: %s", esp_err_to_name(ret));
            waveshare_rgb_lcd_exio_set_bits(WAVESHARE_EXIO_TF_CS, true);
            return ret;
        }
    }

    sdspi_device_config_t slot_config = SDSPI_DEVICE_CONFIG_DEFAULT();
    slot_config.gpio_cs = GPIO_NUM_NC;
    slot_config.host_id = (spi_host_device_t)host.slot;

    esp_vfs_fat_mount_config_t mount_config = {
        .format_if_mount_failed = false,
        .max_files = 8,
        .allocation_unit_size = 16 * 1024,
    };

    /* 1) SPI mode (vendor wiring: EXIO4 = CS, held low by the expander). */
    esp_err_t ret = ESP_FAIL;
    for (int attempt = 1; attempt <= 3 && ret != ESP_OK; ++attempt) {
        ret = sd_mount_attempt(&host, &slot_config, &mount_config, true,
                               SDMMC_FREQ_DEFAULT, "SPI CS low 20MHz");
        if (ret != ESP_OK) vTaskDelay(pdMS_TO_TICKS(250));
    }
#if CONFIG_HMI_SD_DEBUG
    if (ret != ESP_OK)
        ret = sd_mount_attempt(&host, &slot_config, &mount_config, true,
                               1000, "SPI CS low 1MHz");
    if (ret != ESP_OK)
        ret = sd_mount_attempt(&host, &slot_config, &mount_config, false,
                               SDMMC_FREQ_DEFAULT, "SPI CS high 20MHz");
#endif

    /* 2) SD 1-bit mode fallback. It does not need CS at all (D3 is held high),
     *    so it also works if the expander cannot drive EXIO4 low. */
    if (ret != ESP_OK) {
        spi_bus_free((spi_host_device_t)host.slot);
        s_spi_bus_init = false;
        ret = sdmmc_mount_attempt(&mount_config, SDMMC_FREQ_DEFAULT,
                                  "SD 1-bit 20MHz");
#if CONFIG_HMI_SD_DEBUG
        if (ret != ESP_OK)
            ret = sdmmc_mount_attempt(&mount_config, 1000, "SD 1-bit 1MHz");
#endif
    }

    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "SD mount failed: %s (continuing without SD)", esp_err_to_name(ret));
        s_card = NULL;
        waveshare_rgb_lcd_exio_set_bits(WAVESHARE_EXIO_TF_CS, true);
        return ret;
    }

    s_sd_ready = true;
    sdmmc_card_print_info(stdout, s_card);
    ESP_LOGI(TAG, "SD mounted at %s", HMI_SD_MOUNT_POINT);
    hmi_storage_ensure_dirs();
    return ESP_OK;
}

bool hmi_storage_sd_ready(void)
{
    return s_sd_ready;
}

esp_err_t hmi_storage_rotate_file(const char *path, size_t max_bytes, int keep)
{
    if (!s_sd_ready || !path || keep < 1) return ESP_ERR_INVALID_ARG;
    struct stat st;
    if (stat(path, &st) != 0) return ESP_OK;
    if ((size_t)st.st_size < max_bytes) return ESP_OK;

    char oldp[192];
    char newp[192];
    for (int i = keep - 1; i >= 1; --i) {
        snprintf(oldp, sizeof(oldp), "%s.%d", path, i);
        snprintf(newp, sizeof(newp), "%s.%d", path, i + 1);
        rename(oldp, newp);
    }
    snprintf(newp, sizeof(newp), "%s.1", path);
    if (rename(path, newp) != 0) {
        ESP_LOGW(TAG, "rotate failed: %s errno=%d", path, errno);
        return ESP_FAIL;
    }
    ESP_LOGI(TAG, "rotated %s", path);
    return ESP_OK;
}

bool hmi_storage_append_line(const char *path, const char *line)
{
    if (!s_sd_ready || !path || !line) return false;
    FILE *f = fopen(path, "a");
    if (!f) {
        ESP_LOGW(TAG, "append open failed: %s errno=%d", path, errno);
        return false;
    }
    bool ok = true;
    if (fputs(line, f) == EOF) ok = false;
    if (ok && line[0] && line[strlen(line) - 1] != '\n') {
        if (fputc('\n', f) == EOF) ok = false;
    }
    if (fflush(f) != 0) ok = false;
    if (fclose(f) != 0) ok = false;
    if (!ok) ESP_LOGW(TAG, "append write failed: %s", path);
    return ok;
}

size_t hmi_storage_read_file(const char *path, char *buf, size_t max_len)
{
    if (!s_sd_ready || !path || !buf || max_len == 0) return 0;
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    size_t n = fread(buf, 1, max_len - 1, f);
    buf[n] = '\0';
    fclose(f);
    return n;
}

bool hmi_storage_write_file(const char *path, const void *data, size_t len)
{
    if (!s_sd_ready || !path || (!data && len > 0)) return false;
    FILE *f = fopen(path, "w");
    if (!f) {
        ESP_LOGW(TAG, "write open failed: %s errno=%d", path, errno);
        return false;
    }
    size_t n = fwrite(data, 1, len, f);
    fclose(f);
    return n == len;
}

int hmi_storage_list_dir(const char *dir, char names[][64], int max)
{
    if (!s_sd_ready || !dir || !names || max <= 0) return 0;
    DIR *d = opendir(dir);
    if (!d) return 0;
    struct dirent *e;
    int n = 0;
    while ((e = readdir(d)) != NULL && n < max) {
        if (e->d_name[0] == '.') continue;
        strncpy(names[n], e->d_name, 63);
        names[n][63] = '\0';
        n++;
    }
    closedir(d);
    return n;
}
