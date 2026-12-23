/*
 * SPDX-License-Identifier: MIT
 */
#include "domain_expiry.h"

#include <stdio.h>
#include <string.h>

#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "rdap.h"

#define LIST "https://data.iana.org/rdap/dns.json"
#define TIMEOUT_MS 15000
#define MOST_REDIRECTS 3
#define LARGEST_ANSWER (512 * 1024)

/* What to do with the body: one of the two readers of rdap.h. */
typedef rdap_state_t (*feed_t)(void *reader, char c);

static rdap_state_t feed_events(void *reader, char c)
{
    return rdap_events_feed(reader, c);
}

static rdap_state_t feed_list(void *reader, char c)
{
    return rdap_list_feed(reader, c);
}

static esp_err_t read_body(esp_http_client_handle_t client, feed_t feed, void *reader)
{
    char piece[128];
    for (int all = 0; all < LARGEST_ANSWER;) {
        const int got = esp_http_client_read(client, piece, sizeof(piece));
        if (got <= 0) {
            break; /* it stopped in the middle */
        }
        all += got;
        for (int i = 0; i < got; ++i) {
            switch (feed(reader, piece[i])) {
            case RDAP_MORE:
                break;
            case RDAP_FOUND:
                return ESP_OK;
            case RDAP_MISSING:
                return ESP_ERR_NOT_FOUND;
            case RDAP_BAD:
                return DOMAIN_EXPIRY_ERR_BAD_ANSWER;
            }
        }
    }
    return DOMAIN_EXPIRY_ERR_BAD_ANSWER;
}

/* ESP_ERR_NOT_FOUND means that the document is fine and what was asked for is not in it. */
static esp_err_t fetch(const char *url, int timeout_ms, feed_t feed, void *reader)
{
    const esp_http_client_config_t config = {
        .url = url,
        .user_agent = "domain_expiry/1.0 (ESP-IDF)",
        .timeout_ms = timeout_ms,
        .crt_bundle_attach = esp_crt_bundle_attach,
    };
    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (client == NULL) {
        return ESP_ERR_NO_MEM;
    }
    esp_err_t err = esp_http_client_set_header(client, "Accept", "application/rdap+json, application/json");
    for (int redirects = 0; err == ESP_OK; ++redirects) {
        err = esp_http_client_open(client, 0);
        if (err != ESP_OK) {
            break;
        }
        if (esp_http_client_fetch_headers(client) < 0) {
            err = ESP_ERR_HTTP_FETCH_HEADER;
            break;
        }
        const int status = esp_http_client_get_status_code(client);
        if (status == 200) {
            err = read_body(client, feed, reader);
            break;
        }
        if (status == 404) {
            err = DOMAIN_EXPIRY_ERR_NOT_REGISTERED;
            break;
        }
        if (status == 429 || status == 503) {
            err = DOMAIN_EXPIRY_ERR_BUSY;
            break;
        }
        char next[300];
        if (status < 301 || status > 308 || redirects == MOST_REDIRECTS || esp_http_client_set_redirection(client) != ESP_OK
            || esp_http_client_get_url(client, next, sizeof(next)) != ESP_OK || strncmp(next, "https://", 8) != 0) {
            err = DOMAIN_EXPIRY_ERR_BAD_ANSWER;
            break;
        }
        esp_http_client_close(client);
    }
    esp_http_client_cleanup(client);
    return err;
}

/* Writes the server of an extension with a slash at its end. */
static esp_err_t find_server(const char *extension, const domain_expiry_config_t *config, int timeout_ms, char *out, size_t size)
{
    const char *server = config != NULL && config->server != NULL ? config->server : rdap_known_server(extension);
    rdap_list_t list = {.extension = extension};
    if (server == NULL) {
        const esp_err_t err = fetch(LIST, timeout_ms, feed_list, &list);
        if (err == ESP_ERR_NOT_FOUND) {
            return DOMAIN_EXPIRY_ERR_NO_SERVER;
        }
        if (err != ESP_OK) {
            return err == DOMAIN_EXPIRY_ERR_NOT_REGISTERED ? DOMAIN_EXPIRY_ERR_BAD_ANSWER : err;
        }
        server = list.server;
    }
    const size_t length = strlen(server);
    if (strncmp(server, "https://", 8) != 0 || length + 2 > size) {
        return DOMAIN_EXPIRY_ERR_NO_SERVER;
    }
    snprintf(out, size, "%s%s", server, server[length - 1] == '/' ? "" : "/");
    return ESP_OK;
}

esp_err_t domain_expiry_get(const char *domain, const domain_expiry_config_t *config, domain_expiry_t *out)
{
    char name[101];
    if (out == NULL || !rdap_clean_name(domain, name, sizeof(name))) {
        return ESP_ERR_INVALID_ARG;
    }
    const int timeout_ms = config != NULL && config->timeout_ms > 0 ? config->timeout_ms : TIMEOUT_MS;

    char server[130];
    esp_err_t err = find_server(strrchr(name, '.') + 1, config, timeout_ms, server, sizeof(server));
    if (err != ESP_OK) {
        return err;
    }
    char url[sizeof(server) + sizeof("domain/") + sizeof(name)];
    snprintf(url, sizeof(url), "%sdomain/%s", server, name);

    rdap_events_t events = {0};
    err = fetch(url, timeout_ms, feed_events, &events);
    if (err == ESP_ERR_NOT_FOUND) {
        return DOMAIN_EXPIRY_ERR_NO_DATE;
    }
    if (err != ESP_OK) {
        return err;
    }
    domain_expiry_t date;
    if (!rdap_read_date(events.when, &date.expires, date.day)) {
        return DOMAIN_EXPIRY_ERR_NO_DATE;
    }
    *out = date;
    return ESP_OK;
}

int32_t domain_expiry_days_left(const domain_expiry_t *date, int64_t now)
{
    const int64_t seconds = date->expires - now;
    int64_t days = seconds / 86400;
    if (seconds % 86400 < 0) {
        --days;
    }
    return (int32_t)days;
}

const char *domain_expiry_err_to_str(esp_err_t err)
{
    switch (err) {
    case ESP_OK:
        return "found";
    case ESP_ERR_INVALID_ARG:
        return "this is not a domain name in ASCII letters";
    case DOMAIN_EXPIRY_ERR_NO_SERVER:
        return "this extension has no RDAP server";
    case DOMAIN_EXPIRY_ERR_NOT_REGISTERED:
        return "the domain is not registered";
    case DOMAIN_EXPIRY_ERR_NO_DATE:
        return "the registry does not publish the date";
    case DOMAIN_EXPIRY_ERR_BUSY:
        return "the registry is busy, ask again later";
    case DOMAIN_EXPIRY_ERR_BAD_ANSWER:
        return "the answer could not be read";
    default:
        return esp_err_to_name(err);
    }
}
