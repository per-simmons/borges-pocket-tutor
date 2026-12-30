// The touchscreen: right side is louder, left side is quieter, the middle pauses. Also the mic mute button.
#include "controls.h"
#include "sdkconfig.h"
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "codec_init.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_codec_dev.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "face.h"
#include "nvs.h"

static const char *TAG = "controls";
static volatile int level;
static volatile int64_t shown_at = -10000000;
static i2c_master_dev_handle_t touch;
static volatile bool paused;
static volatile int mic_peak, ref_peak;        // loudest sample since the last report
static bool tt21100;                         // some BOX-3 units have this chip, the rest a GT911

int volume_showing(void) { return esp_timer_get_time() - shown_at < 1500000 ? level : -1; }

bool controls_paused(void) { return paused; }

// The linker routes every speaker write and mic read through these two (see CMakeLists.txt).
int __real_esp_codec_dev_write(esp_codec_dev_handle_t dev, void *data, int len);
int __wrap_esp_codec_dev_write(esp_codec_dev_handle_t dev, void *data, int len)
{
    if (paused) memset(data, 0, len);
    const int16_t *s = data;
    int peak = 0;
    for (int i = 0; i < len / 2; i += 4) {
        int v = abs(s[i]);
        if (v > peak) peak = v;
    }
    face_speaker(peak);
    return __real_esp_codec_dev_write(dev, data, len);
}

int __real_esp_codec_dev_read(esp_codec_dev_handle_t dev, void *data, int len);
int __wrap_esp_codec_dev_read(esp_codec_dev_handle_t dev, void *data, int len)
{
    int ret = __real_esp_codec_dev_read(dev, data, len);
    const int16_t *s = data;                 // mic and speaker copy, interleaved
    for (int i = 0; i + 1 < len / 2; i += 2) {
        if (abs(s[i]) > mic_peak) mic_peak = abs(s[i]);
        if (abs(s[i + 1]) > ref_peak) ref_peak = abs(s[i + 1]);
    }
    if (paused) memset(data, 0, len);
    return ret;
}

static void apply(void)
{
    // Half a decibel per point, so each step is an audible 2.5 dB. Zero is silent.
    esp_codec_dev_set_out_vol(get_playback_handle(), level ? 50 + level * 5 : 0);
}

static void save(void)
{
    nvs_handle_t nvs;
    if (nvs_open("borges", NVS_READWRITE, &nvs) != ESP_OK) return;
    nvs_set_u8(nvs, "level", level);
    nvs_commit(nvs);
    nvs_close(nvs);
}

static bool touch_init(void)
{
    static const uint8_t ADDR[] = {0x5D, 0x14, 0x24};
    i2c_master_bus_handle_t bus;
    if (i2c_master_get_bus_handle(0, &bus) != ESP_OK) return false;
    for (int i = 0; i < 30; i++) {
        uint8_t addr = ADDR[i % 3];
        if (i2c_master_probe(bus, addr, 50) == ESP_OK) {
            i2c_device_config_t cfg = {.dev_addr_length = I2C_ADDR_BIT_LEN_7, .device_address = addr,
                                       .scl_speed_hz = 400000};
            tt21100 = addr == 0x24;
            ESP_LOGI(TAG, "Touch found at 0x%02X", addr);
            return i2c_master_bus_add_device(bus, &cfg, &touch) == ESP_OK;
        }
        if (i % 3 == 2) vTaskDelay(pdMS_TO_TICKS(100));
    }
    return false;
}

// Returns the finger's x position (0..319), -1 for no finger, -2 for no news since the last read.
static int touch_x(void)
{
    if (tt21100) {
        uint8_t r[64];
        if (i2c_master_receive(touch, r, 2, 50) != ESP_OK) return -2;
        int len = r[0] | r[1] << 8;
        if (len <= 2 || len > (int)sizeof r) return -2;
        if (i2c_master_receive(touch, r, len, 50) != ESP_OK || r[2] != 1) return -2;
        return len >= 17 ? 319 - (r[9] | r[10] << 8) : -1;
    }
    uint8_t reg[] = {0x81, 0x4E}, status, p[2];
    if (i2c_master_transmit_receive(touch, reg, 2, &status, 1, 50) != ESP_OK || !(status & 0x80)) return -2;
    int x = -1;
    if (status & 0x0F) {
        uint8_t at[] = {0x81, 0x50};
        if (i2c_master_transmit_receive(touch, at, 2, p, 2, 50) == ESP_OK) x = p[0] | p[1] << 8;
    }
    uint8_t clear[] = {0x81, 0x4E, 0};
    i2c_master_transmit(touch, clear, 3, 50);
    return x;
}

static void touch_task(void *arg)
{
    if (!touch_init()) {
        ESP_LOGE(TAG, "No touchscreen found. The volume stays at %d", level);
        vTaskDelete(NULL);
        return;
    }
    bool down = false, dirty = false, muted = false;
    int unmuted_reads = 0;
    int64_t stepped = 0, reported = 0;
    while (true) {
        vTaskDelay(pdMS_TO_TICKS(40));
        int64_t now = esp_timer_get_time();
        // Mute button: the pin is low while the mic is off. The mic chip stays silent after it comes
        // back on until it is set up again, so start fresh.
        if (!gpio_get_level(GPIO_NUM_1)) {
            if (!muted) ESP_LOGW(TAG, "Mic is off. Press the mute button on top to turn it on");
            muted = true;
            unmuted_reads = 0;
        } else if (muted && ++unmuted_reads > 5) {
            ESP_LOGI(TAG, "Mic is back on. Restarting");
            esp_restart();
        }
        if (now - reported > 3000000) {
            ESP_LOGI(TAG, "mic %d, speaker copy %d, mute pin %d", mic_peak, ref_peak, gpio_get_level(GPIO_NUM_1));
            mic_peak = ref_peak = 0;
            reported = now;
        }
        int x = touch_x();
        if (x == -1) down = false;
        if (x >= 0 && !down && session_over()) {   // nobody on the line: any tap calls Borges again
            ESP_LOGI(TAG, "Starting a new conversation");
            esp_restart();
        }
        if (x >= 107 && x < 213) {               // middle: one switch per tap, however long it lasts
            if (!down) {
                paused = !paused;
                ESP_LOGI(TAG, "%s", paused ? "Paused" : "Listening again");
            }
            down = true;
            continue;
        }
        // One step per tap, then more while the finger stays down
        if (x >= 0 && (!down || now - stepped > 350000)) {
            down = true;
            stepped = now;
            int want = level + (x >= 160 ? 1 : -1);
            if (want < 0) want = 0;
            if (want > VOLUME_STEPS) want = VOLUME_STEPS;
            if (want != level) {
                level = want;
                apply();
                dirty = true;
            }
            shown_at = now;
            ESP_LOGI(TAG, "Volume %d of %d (x=%d)", level, VOLUME_STEPS, x);
        }
        if (dirty && now - stepped > 2000000) {
            save();
            dirty = false;
        }
    }
}

void controls_start(void)
{
    gpio_config_t mute = {.pin_bit_mask = 1ULL << GPIO_NUM_1, .mode = GPIO_MODE_INPUT};
    gpio_config(&mute);
    uint8_t saved;
    nvs_handle_t nvs;
    level = (CONFIG_LK_EXAMPLE_SPEAKER_VOLUME - 50) / 5;
    if (level < 0) level = 0;
    if (nvs_open("borges", NVS_READONLY, &nvs) == ESP_OK) {
        if (nvs_get_u8(nvs, "level", &saved) == ESP_OK && saved <= VOLUME_STEPS) level = saved;
        nvs_close(nvs);
    }
    apply();
    ESP_LOGI(TAG, "Volume %d of %d", level, VOLUME_STEPS);
    xTaskCreatePinnedToCore(touch_task, "touch", 4096, NULL, 2, NULL, 1);
}
