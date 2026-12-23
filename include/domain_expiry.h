/*
 * Asks the registry when a domain name expires, over RDAP, the successor of WHOIS.
 *
 *   domain_expiry_t date;
 *   esp_err_t err = domain_expiry_get("example.com", NULL, &date);
 *   if (err == ESP_OK) {
 *       ESP_LOGI(TAG, "%s, %d days left", date.day, (int)domain_expiry_days_left(&date, time(NULL)));
 *   } else {
 *       ESP_LOGE(TAG, "%s", domain_expiry_err_to_str(err));
 *   }
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define DOMAIN_EXPIRY_ERR_BASE 0x7d00
/** The registry of this extension has no RDAP server in IANA's list. */
#define DOMAIN_EXPIRY_ERR_NO_SERVER (DOMAIN_EXPIRY_ERR_BASE + 1)
/** The registry does not know the name. */
#define DOMAIN_EXPIRY_ERR_NOT_REGISTERED (DOMAIN_EXPIRY_ERR_BASE + 2)
/** The registry answered and does not publish the date. */
#define DOMAIN_EXPIRY_ERR_NO_DATE (DOMAIN_EXPIRY_ERR_BASE + 3)
/** The registry asks to come back later. */
#define DOMAIN_EXPIRY_ERR_BUSY (DOMAIN_EXPIRY_ERR_BASE + 4)
/** The answer was not one of RDAP, or it stopped in the middle. */
#define DOMAIN_EXPIRY_ERR_BAD_ANSWER (DOMAIN_EXPIRY_ERR_BASE + 5)

/** When a domain name expires. */
typedef struct {
    int64_t expires; /**< Unix time */
    char day[11];    /**< the same moment as YYYY-MM-DD, in UTC */
} domain_expiry_t;

/** Everything here is optional: a zeroed structure means the same as no structure. */
typedef struct {
    const char *server; /**< an RDAP server to ask instead of the one in IANA's list, such as "https://rdap.example/rdap/" */
    int timeout_ms;     /**< the longest wait for the network at each step; 0 is 15 seconds */
} domain_expiry_config_t;

/**
 * Asks the registry of a domain name when it expires.
 *
 * This waits for the network, a second or two as a rule. The date changes once a year, so ask
 * once or twice a day and keep it. TLS runs on the stack of the task that calls: give it 8 KB.
 *
 * @param domain  the name in ASCII letters, such as "example.com"; an Arabic or another
 *                non-Latin name goes in its xn-- form
 * @param config  may be NULL
 * @param out     the date; it is written only when the result is ESP_OK
 *
 * @return ESP_OK, ESP_ERR_INVALID_ARG when this is not a domain name, ESP_ERR_NO_MEM, one of
 *         DOMAIN_EXPIRY_ERR_..., or the error of esp_http_client when there was no connection
 */
esp_err_t domain_expiry_get(const char *domain, const domain_expiry_config_t *config, domain_expiry_t *out);

/** Whole days until the domain expires; below zero after that. `now` is Unix time. */
int32_t domain_expiry_days_left(const domain_expiry_t *date, int64_t now);

/** The result in a few English words, for the log. */
const char *domain_expiry_err_to_str(esp_err_t err);

#ifdef __cplusplus
}
#endif
