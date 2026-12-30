// Borges's face: plays pre-drawn frames on the BOX-3 screen and moves the mouth with the speaker audio.
// Screen setup follows Espressif's esp-bsp for the ESP-BOX-3 (Apache-2.0).
#include "face.h"
#include "sdkconfig.h"
#if CONFIG_BORGES_CHARACTER
#include <stdlib.h>
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "driver/spi_master.h"
#include "esp_check.h"
#include "esp_codec_dev.h"
#include "esp_heap_caps.h"
#include "esp_lcd_ili9341.h"
#include "esp_lcd_panel_io.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_st7789.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "controls.h"

#define W 320
#define H 240
#define ROWS 12
static const char *TAG = "face";
#if CONFIG_BORGES_FACE
extern const uint8_t frames_bin[] asm("_binary_frames_face_bin_start");
#define BAR 96                               // the volume bar sits inside the eye window
#else
extern const uint8_t frames_bin[] asm("_binary_frames_bin_start");
#define BAR 204
#endif

// Same order as character/export.html
enum { SLEEP, IDLE, LISTEN, THINK, TALK, OOPS };
static const struct { uint16_t first, count, fps; } ANIM[] = {
    {0, 24, 8}, {24, 40, 10}, {64, 20, 10}, {84, 24, 10}, {108, 12, 12}, {156, 10, 12},
};
static volatile bool live, thinking;
static volatile int64_t oops_at = -10000000, heard_at, loud_at = -10000000;
static volatile int level;                   // recent speaker peak, 0..32767
static esp_lcd_panel_handle_t panel;
static SemaphoreHandle_t sent;

static const ili9341_lcd_init_cmd_t INIT[] = {
    {0xC8, (uint8_t[]){0xFF, 0x93, 0x42}, 3, 0},
    {0xC0, (uint8_t[]){0x0E, 0x0E}, 2, 0},
    {0xC5, (uint8_t[]){0xD0}, 1, 0},
    {0xC1, (uint8_t[]){0x02}, 1, 0},
    {0xB4, (uint8_t[]){0x02}, 1, 0},
    {0xE0, (uint8_t[]){0x00, 0x03, 0x08, 0x06, 0x13, 0x09, 0x39, 0x39, 0x48, 0x02, 0x0a, 0x08, 0x17, 0x17, 0x0F}, 15, 0},
    {0xE1, (uint8_t[]){0x00, 0x28, 0x29, 0x01, 0x0d, 0x03, 0x3f, 0x33, 0x52, 0x04, 0x0f, 0x0e, 0x37, 0x38, 0x0F}, 15, 0},
    {0xB1, (uint8_t[]){0x00, 0x1B}, 2, 0},
    {0x36, (uint8_t[]){0x08}, 1, 0},
    {0x3A, (uint8_t[]){0x55}, 1, 0},
    {0xB7, (uint8_t[]){0x06}, 1, 0},
    {0x11, (uint8_t[]){0}, 0, 120},
    {0x29, (uint8_t[]){0}, 0, 20},
};

void face_speaker(int peak)
{
    level = peak;
    if (peak > 900) {
        loud_at = esp_timer_get_time();
        thinking = false;
    }
}

void face_live(bool on) { live = on; thinking = false; heard_at = esp_timer_get_time(); }
void face_heard_user(void) { thinking = true; heard_at = esp_timer_get_time(); }
void face_interrupted(void) { thinking = false; oops_at = heard_at = esp_timer_get_time(); }

static bool on_sent(esp_lcd_panel_io_handle_t io, esp_lcd_panel_io_event_data_t *e, void *ctx)
{
    BaseType_t woke = pdFALSE;
    xSemaphoreGiveFromISR(sent, &woke);
    return woke == pdTRUE;
}

static esp_err_t screen_init(void)
{
    gpio_config_t bl = {.pin_bit_mask = 1ULL << GPIO_NUM_47, .mode = GPIO_MODE_OUTPUT};
    ESP_RETURN_ON_ERROR(gpio_config(&bl), TAG, "backlight");
    gpio_set_level(GPIO_NUM_47, 0);
    spi_bus_config_t bus = {.sclk_io_num = 7, .mosi_io_num = 6, .miso_io_num = -1, .quadwp_io_num = -1,
                            .quadhd_io_num = -1, .max_transfer_sz = W * ROWS * 2};
    ESP_RETURN_ON_ERROR(spi_bus_initialize(SPI3_HOST, &bus, SPI_DMA_CH_AUTO), TAG, "spi");
    esp_lcd_panel_io_handle_t io;
    esp_lcd_panel_io_spi_config_t io_cfg = {.dc_gpio_num = 4, .cs_gpio_num = 5, .pclk_hz = 40 * 1000 * 1000,
                                            .lcd_cmd_bits = 8, .lcd_param_bits = 8, .trans_queue_depth = 4,
                                            .on_color_trans_done = on_sent};
    ESP_RETURN_ON_ERROR(esp_lcd_new_panel_io_spi((esp_lcd_spi_bus_handle_t)SPI3_HOST, &io_cfg, &io), TAG, "io");
    ili9341_vendor_config_t vendor = {.init_cmds = INIT, .init_cmds_size = sizeof(INIT) / sizeof(INIT[0])};
    esp_lcd_panel_dev_config_t dev = {.reset_gpio_num = 48, .flags.reset_active_high = 1,
                                      .rgb_ele_order = LCD_RGB_ELEMENT_ORDER_BGR, .bits_per_pixel = 16};
    // Some BOX-3 units have a TT21100 touch chip and an ST7789 screen.
    i2c_master_bus_handle_t i2c = NULL;
    if (i2c_master_get_bus_handle(0, &i2c) == ESP_OK && i2c_master_probe(i2c, 0x24, 50) == ESP_OK) {
        ESP_RETURN_ON_ERROR(esp_lcd_new_panel_st7789(io, &dev, &panel), TAG, "st7789");
    } else {
        dev.vendor_config = &vendor;
        ESP_RETURN_ON_ERROR(esp_lcd_new_panel_ili9341(io, &dev, &panel), TAG, "ili9341");
    }
    ESP_RETURN_ON_ERROR(esp_lcd_panel_reset(panel), TAG, "reset");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_init(panel), TAG, "init");
    ESP_RETURN_ON_ERROR(esp_lcd_panel_mirror(panel, true, true), TAG, "mirror");
    return esp_lcd_panel_disp_on_off(panel, true);
}

// Ten blocks near the bottom of the screen, drawn over the character after a volume tap.
static void draw_volume(uint16_t *strip, int top, int vol)
{
    for (int y = top; y < top + ROWS; y++) {
        if (y < BAR || y >= BAR + 28) continue;
        uint16_t *row = strip + (y - top) * W;
        for (int x = 32; x < 288; x++) row[x] = 0x4108;           // dark panel
        if (y < BAR + 7 || y >= BAR + 21) continue;
        for (int i = 0; i < VOLUME_STEPS; i++) {
            uint16_t c = i < vol ? 0x9EF7 : 0xCB5A;                // lit or unlit, high byte first
            for (int x = 0; x < 20; x++) row[42 + i * 24 + x] = c;
        }
    }
}

static void show(int frame, int vol, uint16_t *buf[2])
{
    const uint32_t *head = (const uint32_t *)frames_bin;
    const uint8_t *p = frames_bin + (2 + head[0]) * 4 + head[1 + frame];
    int run = 0;
    uint16_t color = 0;
    for (int y = 0, b = 0; y < H; y += ROWS, b ^= 1) {
        xSemaphoreTake(sent, portMAX_DELAY);     // two buffers, so at most two strips in flight
        uint16_t *out = buf[b];
        for (int left = W * ROWS; left > 0;) {
            if (!run) {
                run = p[0];
                color = (uint16_t)(p[1] << 8 | p[2]); // the screen wants the high byte first
                p += 3;
            }
            int n = run < left ? run : left;
            for (int i = 0; i < n; i++) *out++ = color;
            run -= n;
            left -= n;
        }
        if (vol >= 0) draw_volume(buf[b], y, vol);
        esp_lcd_panel_draw_bitmap(panel, 0, y, W, y + ROWS, buf[b]);
    }
}

static void face_task(void *arg)
{
    uint16_t *buf[2];
    for (int i = 0; i < 2; i++) buf[i] = heap_caps_malloc(W * ROWS * 2, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    sent = xSemaphoreCreateCounting(2, 2);
    if (!buf[0] || !buf[1] || !sent || screen_init() != ESP_OK) {
        ESP_LOGE(TAG, "Screen did not start. The voice still works");
        vTaskDelete(NULL);
        return;
    }
    int state = -1, last = -1, last_vol = -1;
    int64_t since = 0;
    while (true) {
        int64_t now = esp_timer_get_time();
        int next = !live || controls_paused() ? SLEEP
                 : now - oops_at < 900000 ? OOPS
                 : now - loud_at < 450000 ? TALK
                 : thinking && now - heard_at < 8000000 ? THINK
                 : now - (loud_at > heard_at ? loud_at : heard_at) < 9000000 ? LISTEN : IDLE;
        if (next != state) {
            state = next;
            since = now;
        }
        int f = (int)((now - since) * ANIM[state].fps / 1000000) % ANIM[state].count;
        if (state == TALK) {
            int m = level < 1500 ? 0 : level < 5000 ? 1 : level < 11000 ? 2 : 3;
            f += m * ANIM[TALK].count;
        }
        f += ANIM[state].first;
        int vol = volume_showing();
        if (f != last || vol != last_vol) {
            show(f, vol, buf);
            last_vol = vol;
            if (last < 0) gpio_set_level(GPIO_NUM_47, 1);
            last = f;
        }
        vTaskDelay(pdMS_TO_TICKS(25));
    }
}

void face_start(void) { xTaskCreatePinnedToCore(face_task, "face", 4096, NULL, 2, NULL, 1); }
#else
void face_start(void) {}
void face_live(bool on) {}
void face_heard_user(void) {}
void face_interrupted(void) {}
void face_speaker(int peak) {}
#endif
