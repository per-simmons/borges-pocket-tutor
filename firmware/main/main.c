// Borges: connects the ESP32-S3-BOX-3 to an ElevenLabs agent over LiveKit.
// No API key lives on the board. Press BOOT to start a new conversation.
#include <stdlib.h>
#include <string.h>
#include "board.h"
#include "controls.h"
#include "face.h"
#include "cJSON.h"
#include "driver/gpio.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "esp_netif_sntp.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "livekit.h"
#include "media.h"

void wifi_connect_blocking(void);

static const char *TAG = "borges";
static const char *SERVER = "wss://livekit.rtc.elevenlabs.io";
static livekit_room_handle_t room;
static QueueHandle_t outbox;                 // heap strings to send to the agent
static volatile bool connected, agent_here;

// Returns a heap-allocated token, or NULL.
static char *fetch_token(void)
{
    enum { CAP = 8192 };
    char *body = calloc(1, CAP), *token = NULL;
    if (!body) return NULL;
    esp_http_client_config_t cfg = {
        .url = "https://api.elevenlabs.io/v1/convai/conversation/token?agent_id=" CONFIG_BORGES_AGENT_ID,
        .timeout_ms = 10000,
        .buffer_size = 2048,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    // If the agent only accepts calls from your website, the board has to say that's where it's calling from.
    if (c && sizeof(CONFIG_BORGES_SITE) > 1) esp_http_client_set_header(c, "Origin", CONFIG_BORGES_SITE);
    if (c && esp_http_client_open(c, 0) == ESP_OK) {
        esp_http_client_fetch_headers(c);
        int n = esp_http_client_read_response(c, body, CAP - 1);
        int status = esp_http_client_get_status_code(c);
        cJSON *json = n > 0 ? cJSON_Parse(body) : NULL;
        const char *t = cJSON_GetStringValue(cJSON_GetObjectItem(json, "token"));
        if (status == 200 && t) token = strdup(t);
        else ESP_LOGE(TAG, "ElevenLabs refused the token request (HTTP %d)", status);
        cJSON_Delete(json);
    } else {
        ESP_LOGE(TAG, "Could not reach ElevenLabs");
    }
    if (c) esp_http_client_cleanup(c);
    free(body);
    return token;
}

static volatile bool over;     // the conversation ended or never started

// True when a tap should start a new conversation instead of pausing this one.
bool session_over(void) { return over || (!agent_here && esp_timer_get_time() > 30000000); }

static void enqueue(const char *msg)
{
    char *copy = strdup(msg);
    if (copy && xQueueSend(outbox, &copy, 0) != pdTRUE) free(copy);
}

static void on_state(livekit_connection_state_t state, void *ctx)
{
    ESP_LOGI(TAG, "Room: %s", livekit_connection_state_str(state));
    connected = state == LIVEKIT_CONNECTION_STATE_CONNECTED;
    if (connected) over = false;
    livekit_failure_reason_t why = livekit_room_get_failure_reason(room);
    if (why != LIVEKIT_FAILURE_REASON_NONE) {
        ESP_LOGE(TAG, "Connection problem: %s", livekit_failure_reason_str(why));
    }
    if (state == LIVEKIT_CONNECTION_STATE_DISCONNECTED || state == LIVEKIT_CONNECTION_STATE_FAILED) {
        over = true;
        face_live(false);
        ESP_LOGW(TAG, "Conversation over. Tap the screen to start again");
    }
}

static void on_participant(const livekit_participant_info_t *info, void *ctx)
{
    ESP_LOGI(TAG, "Participant %s kind=%d state=%d", info->identity ? info->identity : "?", info->kind, info->state);
    // The board's own identity is "user_agent_...", so skip anything starting with "user_".
    const char *who = info->identity ? info->identity : "";
    bool is_agent = info->kind == LIVEKIT_PARTICIPANT_KIND_AGENT ||
                    (strncmp(who, "user_", 5) != 0 && strstr(who, "agent"));
    if (!is_agent) return;
    if (info->state != LIVEKIT_PARTICIPANT_STATE_DISCONNECTED) agent_here = true;
    else over = true;
}

static const char *nested(cJSON *json, const char *obj, const char *key)
{
    const char *s = cJSON_GetStringValue(cJSON_GetObjectItem(cJSON_GetObjectItem(json, obj), key));
    return s ? s : "";
}

static void on_data(const livekit_data_received_t *d, void *ctx)
{
    if (!d->payload.bytes || !d->payload.size) return;
    cJSON *json = cJSON_ParseWithLength((const char *)d->payload.bytes, d->payload.size);
    const char *type = cJSON_GetStringValue(cJSON_GetObjectItem(json, "type"));
    if (!type) {
        cJSON_Delete(json);
        return;
    }
    if (!strcmp(type, "user_transcript")) {
        ESP_LOGI(TAG, "YOU:    %s", nested(json, "user_transcription_event", "user_transcript"));
        face_heard_user();
    } else if (!strcmp(type, "agent_response")) {
        ESP_LOGI(TAG, "BORGES: %s", nested(json, "agent_response_event", "agent_response"));
    } else if (!strcmp(type, "interruption")) {
        ESP_LOGW(TAG, "*** INTERRUPTED ***");
        face_interrupted();
    } else if (!strcmp(type, "ping")) {
        cJSON *id = cJSON_GetObjectItem(cJSON_GetObjectItem(json, "ping_event"), "event_id");
        if (cJSON_IsNumber(id)) {
            char pong[64];
            snprintf(pong, sizeof pong, "{\"type\":\"pong\",\"event_id\":%d}", id->valueint);
            enqueue(pong);
        }
    } else if (!strcmp(type, "conversation_initiation_metadata")) {
        ESP_LOGI(TAG, "Conversation started. Start talking");
        face_live(true);
    } else if (strcmp(type, "audio")) {
        ESP_LOGD(TAG, "event %s", type);
    }
    cJSON_Delete(json);
}

static void sender_task(void *arg)
{
    while (!connected || !agent_here) vTaskDelay(pdMS_TO_TICKS(50));
    enqueue("{\"type\":\"conversation_initiation_client_data\"}");
    char *msg;
    while (true) {
        if (xQueueReceive(outbox, &msg, pdMS_TO_TICKS(1000)) != pdTRUE) {
            // While paused, tell the agent someone is here so it doesn't ask "are you still there?"
            if (!controls_paused() || !connected) continue;
            msg = strdup("{\"type\":\"user_activity\"}");
            if (!msg) continue;
        }
        livekit_data_payload_t p = {.bytes = (uint8_t *)msg, .size = strlen(msg)};
        livekit_data_publish_options_t o = {.payload = &p};
        livekit_err_t err = livekit_room_publish_data(room, &o);
        if (err != LIVEKIT_ERR_NONE) ESP_LOGE(TAG, "Could not send message (%d)", err);
        free(msg);
    }
}

// BOOT restarts the board, which starts a fresh conversation.
static void button_task(void *arg)
{
    gpio_config_t io = {.pin_bit_mask = 1ULL << GPIO_NUM_0, .mode = GPIO_MODE_INPUT, .pull_up_en = 1};
    gpio_config(&io);
    while (gpio_get_level(GPIO_NUM_0) == 0) vTaskDelay(pdMS_TO_TICKS(20));
    while (true) {
        vTaskDelay(pdMS_TO_TICKS(30));
        if (gpio_get_level(GPIO_NUM_0)) continue;
        while (gpio_get_level(GPIO_NUM_0) == 0) vTaskDelay(pdMS_TO_TICKS(20)); // held low at reset = flash mode
        esp_restart();
    }
}

void app_main(void)
{
    esp_log_level_set("*", ESP_LOG_INFO);
    outbox = xQueueCreate(16, sizeof(char *));
    xTaskCreate(button_task, "button", 3072, NULL, 3, NULL);
    livekit_system_init();
    board_init();
    media_init();
    face_start();
    wifi_connect_blocking();
    controls_start();

    // Nice to have, but nothing here depends on the clock, so never hold up the start for long.
    esp_sntp_config_t sntp = ESP_NETIF_SNTP_DEFAULT_CONFIG_MULTIPLE(2,
        ESP_SNTP_SERVER_LIST("time.google.com", "pool.ntp.org"));
    esp_netif_sntp_init(&sntp);
    if (esp_netif_sntp_sync_wait(pdMS_TO_TICKS(2500)) != ESP_OK) ESP_LOGW(TAG, "Clock not set yet");

    char *token = NULL;
    for (int i = 0; i < 5 && !token; i++) {
        token = fetch_token();
        if (!token) vTaskDelay(pdMS_TO_TICKS(2000));
    }
    if (!token) {
        over = true;
        ESP_LOGE(TAG, "No token. Tap the screen to try again");
        return;
    }
    livekit_room_options_t opts = {
        .publish = {
            .kind = LIVEKIT_MEDIA_TYPE_AUDIO,
            .audio_encode = {.codec = LIVEKIT_AUDIO_CODEC_OPUS, .sample_rate = 16000, .channel_count = 1},
            .capturer = media_get_capturer(),
        },
        .subscribe = {.kind = LIVEKIT_MEDIA_TYPE_AUDIO, .renderer = media_get_renderer()},
        .on_state_changed = on_state,
        .on_participant_info = on_participant,
        .on_data_received = on_data,
    };
    if (livekit_room_create(&room, &opts) != LIVEKIT_ERR_NONE) {
        ESP_LOGE(TAG, "Could not create the room");
        return;
    }
    xTaskCreate(sender_task, "sender", 6144, NULL, 5, NULL);
    if (livekit_room_connect(room, SERVER, token) != LIVEKIT_ERR_NONE) ESP_LOGE(TAG, "Could not connect");
    free(token);
}
