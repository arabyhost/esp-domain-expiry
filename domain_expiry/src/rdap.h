/*
 * The part that needs no network and no ESP-IDF: names, dates and the two JSON documents of
 * RDAP. A registry's answer is often larger than the free memory of a small chip, so it is read
 * one character at a time and nothing but the last string is kept.
 *
 * SPDX-License-Identifier: MIT
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    RDAP_JSON_NOTHING, /* in the middle of something */
    RDAP_JSON_KEY,     /* text holds the name of the value that follows */
    RDAP_JSON_STRING,  /* text holds a string value */
    RDAP_JSON_OPEN,    /* a { or [ was opened; depth counts it */
    RDAP_JSON_CLOSE,   /* a } or ] was closed; depth no longer counts it */
    RDAP_JSON_BAD,     /* this is not JSON */
} rdap_json_event_t;

typedef struct {
    char text[96]; /* the last key or string; longer ones are cut */
    uint8_t length;
    bool cut;
    uint8_t depth;    /* how many { and [ are open */
    uint32_t objects; /* one bit for each open level: 1 is an object, 0 an array */
    bool key_next;
    bool in_string;
    bool escaped;
    uint8_t hex_left;
    uint16_t hex;
} rdap_json_t;

rdap_json_event_t rdap_json_feed(rdap_json_t *json, char c);

typedef enum {
    RDAP_MORE,    /* give the next character */
    RDAP_FOUND,   /* done */
    RDAP_MISSING, /* the document is complete and what was asked for is not in it */
    RDAP_BAD,     /* this is not the document that was expected */
} rdap_state_t;

/* {"events":[{"eventAction":"expiration","eventDate":"..."}]} of a domain. Start from zeroes. */
typedef struct {
    rdap_json_t json;
    bool events;
    bool expiration;
    char next; /* which of the two values comes next: 'a' or 'd' */
    char when[40];
} rdap_events_t;

rdap_state_t rdap_events_feed(rdap_events_t *reader, char c);

/* {"services":[[["com","net"],["https://.../"]],...]} of IANA. Start from zeroes and set extension. */
typedef struct {
    rdap_json_t json;
    const char *extension;
    bool services;
    bool mine;
    uint8_t part; /* inside one service: 1 is the extensions, 2 the servers */
    char server[96];
} rdap_list_t;

rdap_state_t rdap_list_feed(rdap_list_t *reader, char c);

/* Lower case, without spaces around it or a dot at its end. False when it is no domain name. */
bool rdap_clean_name(const char *domain, char *out, size_t size);

/* A date of RFC 3339, such as 2027-11-25T14:08:46Z or 2027-11-25T14:08:46.5+02:00, as Unix time
 * and as its day in UTC (11 bytes). */
bool rdap_read_date(const char *text, int64_t *expires, char *day);

/* The server of an extension that people ask about often, or NULL. */
const char *rdap_known_server(const char *extension);
