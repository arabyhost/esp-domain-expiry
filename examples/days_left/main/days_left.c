/*
 * Prints how many days are left for a few domain names, twice a day.
 *
 * SPDX-License-Identifier: MIT
 */
#include <inttypes.h>
#include <stdbool.h>
#include <time.h>

#include "domain_expiry.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_netif_sntp.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "protocol_examples_common.h"

#define WARN_DAYS 30
#define TWELVE_HOURS (12 * 60 * 60)
#define TEN_MINUTES (10 * 60)

static const char *TAG = "days_left";

static const char *const domains[] = {"example.com", "wikipedia.org"};

/* False when at least one registry has to be asked again soon. */
static bool check_all(void)
{
    bool all = true;
    for (size_t i = 0; i < sizeof(domains) / sizeof(domains[0]); ++i) {
        domain_expiry_t date;
        const esp_err_t err = domain_expiry_get(domains[i], NULL, &date);
        if (err != ESP_OK) {
            ESP_LOGE(TAG, "%s: %s", domains[i], domain_expiry_err_to_str(err));
            all = false;
            continue;
        }
        const int32_t left = domain_expiry_days_left(&date, time(NULL));
        if (left < WARN_DAYS) {
            ESP_LOGW(TAG, "%s: %s, only %" PRId32 " days left", domains[i], date.day, left);
        } else {
            ESP_LOGI(TAG, "%s: %s, %" PRId32 " days left", domains[i], date.day, left);
        }
    }
    return all;
}

void app_main(void)
{
    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    ESP_ERROR_CHECK(example_connect());

    /* The count of days needs the clock. */
    const esp_sntp_config_t sntp = ESP_NETIF_SNTP_DEFAULT_CONFIG("pool.ntp.org");
    ESP_ERROR_CHECK(esp_netif_sntp_init(&sntp));
    while (esp_netif_sntp_sync_wait(pdMS_TO_TICKS(10000)) != ESP_OK) {
        ESP_LOGW(TAG, "waiting for the clock");
    }

    while (true) {
        const uint32_t seconds = check_all() ? TWELVE_HOURS : TEN_MINUTES;
        for (uint32_t i = 0; i < seconds; ++i) {
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }
}
