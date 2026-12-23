/*
 * Asks real registries from an emulated ESP32 and prints what they said, one line each, for
 * check.py to compare.
 *
 * SPDX-License-Identifier: MIT
 */
#include <inttypes.h>
#include <stdio.h>

#include "domain_expiry.h"
#include "esp_event.h"
#include "esp_http_client.h"
#include "esp_netif.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "nvs_flash.h"
#include "protocol_examples_common.h"

static void ask(const char *domain, const domain_expiry_config_t *config)
{
    domain_expiry_t date = {.expires = 0, .day = ""};
    esp_err_t err = ESP_FAIL;
    /* A registry may be busy and a runner may lose a packet. */
    for (int i = 0; i < 3; ++i) {
        err = domain_expiry_get(domain, config, &date);
        if (err != ESP_ERR_HTTP_CONNECT && err != ESP_ERR_HTTP_FETCH_HEADER && err != DOMAIN_EXPIRY_ERR_BUSY) {
            break;
        }
        vTaskDelay(pdMS_TO_TICKS(3000));
    }
    printf("\nRESULT|%s|%s|%s|%" PRId64 "\n", domain, domain_expiry_err_to_str(err), date.day, date.expires);
}

void app_main(void)
{
    ESP_ERROR_CHECK(nvs_flash_init());
    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    ESP_ERROR_CHECK(example_connect());
    const uint32_t before = esp_get_free_heap_size();

    ask("example.com", NULL);
    ask("wikipedia.org", NULL);
    ask("wikipedia.info", NULL);
    ask("web.dev", NULL);
    ask("afnic.fr", NULL);
    ask("sidn.nl", NULL);
    ask("denic.de", NULL);
    ask("this-name-is-free-7351982.com", NULL);
    ask("not a name.com", NULL);
    const domain_expiry_config_t wrong_certificate = {.server = "https://wrong.host.badssl.com/"};
    ask("example.net", &wrong_certificate);

    vTaskDelay(pdMS_TO_TICKS(2000));
    printf("\nMEMORY|stack %u of %u used|heap %" PRIu32 " at most, %" PRId32 " kept\n",
           (unsigned)(CONFIG_ESP_MAIN_TASK_STACK_SIZE - uxTaskGetStackHighWaterMark(NULL)), (unsigned)CONFIG_ESP_MAIN_TASK_STACK_SIZE,
           before - esp_get_minimum_free_heap_size(), (int32_t)(before - esp_get_free_heap_size()));
    printf("\nEND\n");
}
