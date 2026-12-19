#include "phone_control.h"

#include <string.h>

#include "button.h"
#include "config_manager.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "sip_client.h"

static const char *TAG = "PHONE";

#define AUTO_ANSWER_POLL_MS 100

static bool s_initialised;
static int64_t s_ring_started_us;

/* Auto-answer policy: when phone.auto_answer is enabled, answer a ringing
 * incoming call after phone.auto_answer_delay_ms. Runs in its own task so the
 * SIP answer (which builds SDP) does not run on the button task or the SIP
 * receive loop. */
static void auto_answer_task(void *arg)
{
    (void)arg;
    bool was_ringing = false;

    for (;;) {
        sip_call_state_t state = sip_client_get_call_state();

        if (state == SIP_CALL_RINGING_INCOMING) {
            if (!was_ringing) {
                was_ringing = true;
                s_ring_started_us = esp_timer_get_time();
            }

            const phone_config_t *cfg = config_manager_get();
            if (cfg->phone.auto_answer) {
                int64_t elapsed_ms = (esp_timer_get_time() - s_ring_started_us) / 1000;
                if (elapsed_ms >= (int64_t)cfg->phone.auto_answer_delay_ms) {
                    ESP_LOGI(TAG, "[PHONE] Auto-answer after %d ms", (int)elapsed_ms);
                    esp_err_t err = sip_client_answer();
                    if (err != ESP_OK) {
                        ESP_LOGW(TAG, "[PHONE] Auto-answer failed: %s", esp_err_to_name(err));
                    }
                    was_ringing = false;
                }
            }
        } else {
            was_ringing = false;
        }

        vTaskDelay(pdMS_TO_TICKS(AUTO_ANSWER_POLL_MS));
    }
}

static void on_button(button_id_t id, button_event_t event)
{
    if (event == BUTTON_EVENT_RELEASED) {
        return;
    }

    if (id == BUTTON_ANSWER) {
        sip_call_state_t state = sip_client_get_call_state();

        if (state == SIP_CALL_RINGING_INCOMING) {
            ESP_LOGI(TAG, "[BUTTON] ANSWER pressed");
            esp_err_t err = sip_client_answer();
            if (err != ESP_OK) {
                ESP_LOGW(TAG, "[PHONE] Answer failed: %s", esp_err_to_name(err));
            }
            return;
        }

        if (state == SIP_CALL_IDLE) {
            const phone_config_t *cfg = config_manager_get();
            const char *number = cfg->phone.default_number;
            if (number[0] == '\0') {
                ESP_LOGW(TAG, "[PHONE] ANSWER pressed but no default number is configured");
                return;
            }
            ESP_LOGI(TAG, "[BUTTON] ANSWER pressed, dialling %s", number);
            esp_err_t err = sip_client_dial(number);
            if (err != ESP_OK) {
                ESP_LOGW(TAG, "[PHONE] Dial failed: %s", esp_err_to_name(err));
            }
            return;
        }

        ESP_LOGD(TAG, "[PHONE] ANSWER ignored in state %d", (int)state);
        return;
    }

    /* HANGUP: rejects a ringing call, cancels dialling, or ends the call. */
    ESP_LOGI(TAG, "[BUTTON] HANGUP pressed");
    esp_err_t err = sip_client_hangup();
    if (err != ESP_OK) {
        ESP_LOGD(TAG, "[PHONE] Nothing to hang up (%s)", esp_err_to_name(err));
    }
}

esp_err_t phone_control_init(void)
{
    if (s_initialised) {
        return ESP_OK;
    }

    esp_err_t err = button_init(on_button);
    if (err != ESP_OK) {
        return err;
    }

    /* sip_client_answer builds SDP and SIP messages in ~2 KB of locals. */
    if (xTaskCreate(auto_answer_task, "auto_answer", 8192, NULL, 3, NULL) != pdPASS) {
        ESP_LOGE(TAG, "[PHONE] Failed to create auto-answer task");
        return ESP_ERR_NO_MEM;
    }

    s_initialised = true;
    ESP_LOGI(TAG, "[PHONE] Ready");
    return ESP_OK;
}

esp_err_t phone_control_dial(const char *number)
{
    if (number == NULL || number[0] == '\0') {
        return ESP_ERR_INVALID_ARG;
    }
    return sip_client_dial(number);
}

esp_err_t phone_control_answer(void)
{
    return sip_client_answer();
}

esp_err_t phone_control_hangup(void)
{
    return sip_client_hangup();
}

esp_err_t phone_control_reject(void)
{
    return sip_client_hangup();
}

esp_err_t phone_control_apply_settings(void)
{
    const phone_config_t *cfg = config_manager_get();
    ESP_LOGI(TAG, "[PHONE] Auto-answer %s (delay %u ms)",
             cfg->phone.auto_answer ? "enabled" : "disabled",
             (unsigned)cfg->phone.auto_answer_delay_ms);
    return ESP_OK;
}

bool phone_control_is_in_call(void)
{
    return sip_client_get_call_state() == SIP_CALL_ESTABLISHED;
}
