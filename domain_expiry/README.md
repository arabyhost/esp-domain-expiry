# domain_expiry

[![Component Registry](https://components.espressif.com/components/arabyhost/domain_expiry/badge.svg)](https://components.espressif.com/components/arabyhost/domain_expiry)
[![Tests](https://github.com/arabyhost/esp-domain-expiry/actions/workflows/tests.yml/badge.svg)](https://github.com/arabyhost/esp-domain-expiry/actions/workflows/tests.yml)

An ESP-IDF component that asks the registry when a domain name expires. Show the days that are
left on a small screen, or turn on a light before a domain is lost.

```c
domain_expiry_t date;
esp_err_t err = domain_expiry_get("example.com", NULL, &date);
if (err == ESP_OK) {
    ESP_LOGI(TAG, "%s, %d days left", date.day, (int)domain_expiry_days_left(&date, time(NULL)));
} else {
    ESP_LOGE(TAG, "%s", domain_expiry_err_to_str(err));
}
```

The date comes from the registry itself over [RDAP](https://about.rdap.org/), the successor of
WHOIS. There is no account and no key, and no other service stands between the chip and the
registry.

## Install

```
idf.py add-dependency "arabyhost/domain_expiry^1.0.0"
```

ESP-IDF 5.3 or later. Or start from the example:

```
idf.py create-project-from-example "arabyhost/domain_expiry:days_left"
```

## What the call needs

- **A network that is up**, over Wi-Fi or Ethernet.
- **8 KB of stack** in the task that calls, because TLS runs on it. For `app_main` set
  `CONFIG_ESP_MAIN_TASK_STACK_SIZE=8192`. On the emulated ESP32 a check
uses 4.6 KB of it, and 49 KB of heap until the answer is there.
- **The certificate bundle** of ESP-IDF, `CONFIG_MBEDTLS_CERTIFICATE_BUNDLE`, which is on unless
  you turned it off.
- **The clock**, but only for the count of days. `date.expires` and `date.day` are right without it.

The call waits for the network, a second or two as a rule, so do not make it from a task that
draws a screen.

## What it returns

| Result | Meaning |
|---|---|
| `ESP_OK` | there is a date in `out` |
| `ESP_ERR_INVALID_ARG` | not a domain name in ASCII letters; write `xn--…` for a name in another script |
| `DOMAIN_EXPIRY_ERR_NO_SERVER` | the registry has no RDAP server in [IANA's list](https://data.iana.org/rdap/dns.json), such as `.de` |
| `DOMAIN_EXPIRY_ERR_NOT_REGISTERED` | the registry does not know the name |
| `DOMAIN_EXPIRY_ERR_NO_DATE` | the registry answers without the date, such as `.nl` |
| `DOMAIN_EXPIRY_ERR_BUSY` | the registry asks to come back later |
| `DOMAIN_EXPIRY_ERR_BAD_ANSWER` | the answer was not one of RDAP |
| `ESP_ERR_HTTP_…` | no connection, or a certificate that was not accepted |

`domain_expiry_err_to_str` says the same in a few English words. Ask for the domain as it was
registered, `example.com` and not `www.example.com`.

The second argument is optional. It sets another RDAP server or a shorter wait:

```c
const domain_expiry_config_t config = {.server = "https://rdap.example/", .timeout_ms = 5000};
```

## Good manners

A date changes once a year, so one or two checks a day are enough. Registries refuse those who
ask in a loop. Keep the last answer, and try again after some minutes when a check fails.

## How it stays small

An answer of a registry can be larger than the free memory of a small chip, and IANA's list has
more than 70 KB. Both are read one character at a time, and only the last string is kept. The
nine extensions that people ask about most, such as `.com` and `.org`, need no list at all.

## Tests

For every change the component is compiled for the ESP32, S3, C3 and C6 with ESP-IDF 5.3, 5.5
and 6.1. An emulated ESP32 then asks real registries, and the dates are compared with those that
Python reads. The same code also runs on a computer, against answers that are cut into pieces,
broken, or stopped in the middle. It has not been measured on every real chip: if something is
wrong on yours, please [open an issue](https://github.com/arabyhost/esp-domain-expiry/issues).

## More

- [Domain expiry monitoring](https://arabyhost.com/en/guides/domain-expiry-monitoring/): which
  registries publish the date, what happens after it, and tools for servers and websites.
- For the Arduino IDE there is the library [DomainExpiry](https://github.com/arabyhost/DomainExpiry).
- Made by [ArabyHost](https://arabyhost.com/en/), a web host and domain seller in Cairo. It works
  for any domain, wherever it was registered. The code was written with the help of Claude and
  is tested as described above.

MIT licence.
