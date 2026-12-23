/*
 * SPDX-License-Identifier: MIT
 */
#include "rdap.h"

#include <string.h>

#define DEEPEST 32

static void keep(rdap_json_t *json, char c)
{
    if (json->length + 1u < sizeof(json->text)) {
        json->text[json->length++] = c;
        json->text[json->length] = 0;
    } else {
        json->cut = true;
    }
}

static bool in_object(const rdap_json_t *json)
{
    return json->depth > 0 && ((json->objects >> (json->depth - 1)) & 1u) != 0;
}

static rdap_json_event_t feed_string(rdap_json_t *json, char c)
{
    if (json->hex_left > 0) {
        int digit;
        if (c >= '0' && c <= '9') {
            digit = c - '0';
        } else if (c >= 'a' && c <= 'f') {
            digit = c - 'a' + 10;
        } else if (c >= 'A' && c <= 'F') {
            digit = c - 'A' + 10;
        } else {
            return RDAP_JSON_BAD;
        }
        json->hex = (uint16_t)(json->hex << 4 | digit);
        if (--json->hex_left == 0) {
            keep(json, json->hex < 0x80 ? (char)json->hex : '?');
        }
        return RDAP_JSON_NOTHING;
    }
    if (json->escaped) {
        json->escaped = false;
        if (c == 'u') {
            json->hex_left = 4;
            json->hex = 0;
        } else {
            keep(json, strchr("nrtbf", c) != NULL && c != 0 ? ' ' : c);
        }
        return RDAP_JSON_NOTHING;
    }
    if (c == '\\') {
        json->escaped = true;
        return RDAP_JSON_NOTHING;
    }
    if (c != '"') {
        keep(json, c);
        return RDAP_JSON_NOTHING;
    }
    json->in_string = false;
    if (json->key_next) {
        json->key_next = false;
        return RDAP_JSON_KEY;
    }
    return RDAP_JSON_STRING;
}

rdap_json_event_t rdap_json_feed(rdap_json_t *json, char c)
{
    if (json->in_string) {
        return feed_string(json, c);
    }
    switch (c) {
    case '"':
        json->in_string = true;
        json->length = 0;
        json->text[0] = 0;
        json->cut = false;
        return RDAP_JSON_NOTHING;
    case '{':
    case '[':
        if (json->depth == DEEPEST) {
            return RDAP_JSON_BAD;
        }
        if (c == '{') {
            json->objects |= (uint32_t)1 << json->depth;
        } else {
            json->objects &= ~((uint32_t)1 << json->depth);
        }
        ++json->depth;
        json->key_next = c == '{';
        return RDAP_JSON_OPEN;
    case '}':
    case ']':
        if (json->depth == 0 || in_object(json) != (c == '}')) {
            return RDAP_JSON_BAD;
        }
        --json->depth;
        json->key_next = false;
        return RDAP_JSON_CLOSE;
    case ',':
        if (json->depth == 0) {
            return RDAP_JSON_BAD;
        }
        json->key_next = in_object(json);
        return RDAP_JSON_NOTHING;
    default:
        /* Numbers, true, false, null, colons and white space pass. An answer that is a web page
         * is seen at once, because nothing may stand before the first bracket. */
        if (json->depth == 0 && c != ' ' && c != '\n' && c != '\r' && c != '\t') {
            return RDAP_JSON_BAD;
        }
        return RDAP_JSON_NOTHING;
    }
}

/* The registrar and the contacts inside the answer have events too, deeper down. */
rdap_state_t rdap_events_feed(rdap_events_t *reader, char c)
{
    const rdap_json_t *json = &reader->json;
    switch (rdap_json_feed(&reader->json, c)) {
    case RDAP_JSON_BAD:
        return RDAP_BAD;
    case RDAP_JSON_KEY:
        if (json->depth == 1) {
            reader->events = strcmp(json->text, "events") == 0;
        } else if (json->depth == 3 && reader->events) {
            reader->next = strcmp(json->text, "eventAction") == 0 ? 'a' : strcmp(json->text, "eventDate") == 0 ? 'd' : 0;
        }
        break;
    case RDAP_JSON_OPEN:
        if (json->depth == 3) {
            reader->expiration = false;
            reader->when[0] = 0;
            reader->next = 0;
        }
        break;
    case RDAP_JSON_STRING:
        if (json->depth == 3 && reader->events) {
            if (reader->next == 'a') {
                reader->expiration = strcmp(json->text, "expiration") == 0;
            } else if (reader->next == 'd' && strlen(json->text) < sizeof(reader->when)) {
                strcpy(reader->when, json->text);
            }
            reader->next = 0;
        }
        break;
    case RDAP_JSON_CLOSE:
        if (json->depth == 2 && reader->events && reader->expiration) {
            return RDAP_FOUND;
        }
        if (json->depth == 0) {
            return RDAP_MISSING;
        }
        break;
    case RDAP_JSON_NOTHING:
        break;
    }
    return RDAP_MORE;
}

rdap_state_t rdap_list_feed(rdap_list_t *reader, char c)
{
    const rdap_json_t *json = &reader->json;
    switch (rdap_json_feed(&reader->json, c)) {
    case RDAP_JSON_BAD:
        return RDAP_BAD;
    case RDAP_JSON_KEY:
        if (json->depth == 1) {
            reader->services = strcmp(json->text, "services") == 0;
        }
        break;
    case RDAP_JSON_OPEN:
        if (json->depth == 3) {
            reader->part = 0;
            reader->mine = false;
        } else if (json->depth == 4) {
            ++reader->part;
        }
        break;
    case RDAP_JSON_STRING:
        if (!reader->services || json->depth != 4) {
            break;
        }
        if (reader->part == 1 && strcmp(json->text, reader->extension) == 0) {
            reader->mine = true;
        }
        if (reader->part == 2 && reader->mine && !json->cut && strncmp(json->text, "https://", 8) == 0) {
            strcpy(reader->server, json->text);
            return RDAP_FOUND;
        }
        break;
    case RDAP_JSON_CLOSE:
        if (json->depth == 0) {
            return RDAP_MISSING;
        }
        break;
    case RDAP_JSON_NOTHING:
        break;
    }
    return RDAP_MORE;
}

bool rdap_clean_name(const char *domain, char *out, size_t size)
{
    if (domain == NULL) {
        return false;
    }
    while (*domain == ' ') {
        ++domain;
    }
    size_t length = strlen(domain);
    while (length > 0 && domain[length - 1] == ' ') {
        --length;
    }
    if (length > 0 && domain[length - 1] == '.') {
        --length;
    }
    if (length == 0 || length >= size) {
        return false;
    }
    size_t label = 0;
    bool dot = false;
    for (size_t i = 0; i < length; ++i) {
        char c = domain[i];
        if (c >= 'A' && c <= 'Z') {
            c = (char)(c + 32);
        }
        if (c == '.') {
            if (label == 0 || out[i - 1] == '-') {
                return false;
            }
            label = 0;
            dot = true;
        } else {
            const bool letter = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
            if ((!letter && (c != '-' || label == 0)) || ++label > 63) {
                return false;
            }
        }
        out[i] = c;
    }
    out[length] = 0;
    return dot && label > 0 && out[length - 1] != '-';
}

/* Days from 1970-01-01, after Howard Hinnant's days_from_civil. */
static int32_t days_from_civil(int32_t year, int32_t month, int32_t day)
{
    year -= month <= 2;
    const int32_t era = (year >= 0 ? year : year - 399) / 400;
    const uint32_t year_of_era = (uint32_t)(year - era * 400);
    const uint32_t day_of_year = (uint32_t)((153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1);
    const uint32_t day_of_era = year_of_era * 365 + year_of_era / 4 - year_of_era / 100 + day_of_year;
    return era * 146097 + (int32_t)day_of_era - 719468;
}

static void civil_from_days(int32_t days, int32_t *year, uint32_t *month, uint32_t *day)
{
    days += 719468;
    const int32_t era = (days >= 0 ? days : days - 146096) / 146097;
    const uint32_t day_of_era = (uint32_t)(days - era * 146097);
    const uint32_t year_of_era = (day_of_era - day_of_era / 1460 + day_of_era / 36524 - day_of_era / 146096) / 365;
    const uint32_t day_of_year = day_of_era - (365 * year_of_era + year_of_era / 4 - year_of_era / 100);
    const uint32_t shifted = (5 * day_of_year + 2) / 153;
    *day = day_of_year - (153 * shifted + 2) / 5 + 1;
    *month = shifted < 10 ? shifted + 3 : shifted - 9;
    *year = (int32_t)year_of_era + era * 400 + (*month <= 2);
}

/* Reads exactly `count` digits and moves on. */
static bool digits(const char **text, int count, int32_t *value)
{
    *value = 0;
    while (count-- > 0) {
        if (**text < '0' || **text > '9') {
            return false;
        }
        *value = *value * 10 + (*(*text)++ - '0');
    }
    return true;
}

static bool skip(const char **text, char c)
{
    if (**text != c) {
        return false;
    }
    ++*text;
    return true;
}

bool rdap_read_date(const char *text, int64_t *expires, char *out)
{
    int32_t year, month, day, hour = 0, minute = 0, second = 0, offset = 0;
    if (!digits(&text, 4, &year) || !skip(&text, '-') || !digits(&text, 2, &month) || !skip(&text, '-') || !digits(&text, 2, &day)) {
        return false;
    }
    if (month < 1 || month > 12 || day < 1 || day > 31) {
        return false;
    }
    if (*text == 'T' || *text == 't' || *text == ' ') {
        ++text;
        if (!digits(&text, 2, &hour) || !skip(&text, ':') || !digits(&text, 2, &minute)) {
            return false;
        }
        if (skip(&text, ':') && !digits(&text, 2, &second)) {
            return false;
        }
        if (*text == '.') {
            do {
                ++text;
            } while (*text >= '0' && *text <= '9');
        }
        if (*text == '+' || *text == '-') {
            const int32_t sign = *text++ == '-' ? -1 : 1;
            int32_t offset_hours, offset_minutes = 0;
            if (!digits(&text, 2, &offset_hours)) {
                return false;
            }
            skip(&text, ':');
            if (*text != 0 && !digits(&text, 2, &offset_minutes)) {
                return false;
            }
            offset = sign * (offset_hours * 3600 + offset_minutes * 60);
        }
        if (hour > 24 || minute > 59 || second > 60) {
            return false;
        }
    }
    const int64_t moment = (int64_t)days_from_civil(year, month, day) * 86400 + hour * 3600 + minute * 60 + second - offset;

    /* Write the day again from the moment, so that it is the day in UTC whatever the offset was. */
    int64_t days = moment / 86400;
    if (moment % 86400 < 0) {
        --days;
    }
    uint32_t utc_month, utc_day;
    civil_from_days((int32_t)days, &year, &utc_month, &utc_day);
    if (year < 0 || year > 9999) {
        return false;
    }
    for (int32_t unit = 1000; unit > 0; unit /= 10) {
        *out++ = (char)('0' + year / unit % 10);
    }
    *out++ = '-';
    *out++ = (char)('0' + utc_month / 10);
    *out++ = (char)('0' + utc_month % 10);
    *out++ = '-';
    *out++ = (char)('0' + utc_day / 10);
    *out++ = (char)('0' + utc_day % 10);
    *out = 0;
    *expires = moment;
    return true;
}

const char *rdap_known_server(const char *extension)
{
    static const struct {
        const char *extension;
        const char *server;
    } known[] = {
        {"com", "https://rdap.verisign.com/com/v1/"},
        {"net", "https://rdap.verisign.com/net/v1/"},
        {"org", "https://rdap.publicinterestregistry.org/rdap/"},
        {"info", "https://rdap.identitydigital.services/rdap/"},
        {"app", "https://pubapi.registry.google/rdap/"},
        {"dev", "https://pubapi.registry.google/rdap/"},
        {"site", "https://rdap.radix.host/rdap/"},
        {"online", "https://rdap.radix.host/rdap/"},
        {"store", "https://rdap.radix.host/rdap/"},
    };
    for (size_t i = 0; i < sizeof(known) / sizeof(known[0]); ++i) {
        if (strcmp(known[i].extension, extension) == 0) {
            return known[i].server;
        }
    }
    return NULL;
}
