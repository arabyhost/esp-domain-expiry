// Runs the component on a computer against answers that are written here.
#include <domain_expiry.h>
#include <esp_crt_bundle.h>
#include <esp_http_client.h>

#include <algorithm>
#include <cstring>
#include <iostream>
#include <map>
#include <string>
#include <vector>

static int failures = 0;
#define CHECK(condition)                                                      \
  do {                                                                        \
    if (!(condition)) {                                                       \
      ++failures;                                                             \
      std::cout << __FILE__ << ":" << __LINE__ << ": " << #condition << "\n"; \
    }                                                                         \
  } while (0)

struct Page {
  int status = 404;  // 0: the connection is refused, -1: no answer comes
  std::string body;
  std::string location;
};

static std::map<std::string, Page> pages;  // by address
static std::vector<std::string> asked;
static size_t piece = 1000000;
static int clients = 0, timeout = 0;

struct fake_client {
  std::string url;
  Page page;
  size_t at = 0;
  bool open = false;
};

extern "C" {
const char* esp_err_to_name(esp_err_t) { return "ESP_ERR_SOMETHING"; }
esp_err_t esp_crt_bundle_attach(void*) { return ESP_OK; }

esp_http_client_handle_t esp_http_client_init(const esp_http_client_config_t* config) {
  CHECK(config->crt_bundle_attach == esp_crt_bundle_attach);
  CHECK(config->user_agent != nullptr);
  timeout = config->timeout_ms;
  ++clients;
  fake_client* client = new fake_client;
  client->url = config->url;
  return client;
}
esp_err_t esp_http_client_set_header(esp_http_client_handle_t, const char*, const char*) { return ESP_OK; }
esp_err_t esp_http_client_open(esp_http_client_handle_t client, int write_len) {
  CHECK(write_len == 0 && !client->open);
  asked.push_back(client->url);
  const auto page = pages.find(client->url);
  client->page = page == pages.end() ? Page() : page->second;
  client->at = 0;
  client->open = client->page.status != 0;
  return client->open ? ESP_OK : ESP_ERR_HTTP_CONNECT;
}
int64_t esp_http_client_fetch_headers(esp_http_client_handle_t client) { return client->page.status < 0 ? ESP_FAIL : 0; }
int esp_http_client_get_status_code(esp_http_client_handle_t client) { return client->page.status; }
int esp_http_client_read(esp_http_client_handle_t client, char* buffer, int len) {
  const size_t size = std::min({piece, static_cast<size_t>(len), client->page.body.size() - client->at});
  memcpy(buffer, client->page.body.data() + client->at, size);
  client->at += size;
  return static_cast<int>(size);
}
// Like ESP-IDF 5: a path alone keeps the host, and any scheme is taken.
esp_err_t esp_http_client_set_redirection(esp_http_client_handle_t client) {
  if (client->page.location.empty()) return ESP_ERR_INVALID_ARG;
  const std::string to = client->page.location;
  client->url = to[0] == '/' ? client->url.substr(0, client->url.find('/', 8)) + to : to;
  return ESP_OK;
}
esp_err_t esp_http_client_get_url(esp_http_client_handle_t client, char* url, const int len) {
  snprintf(url, static_cast<size_t>(len), "%s", client->url.c_str());
  return ESP_OK;
}
esp_err_t esp_http_client_close(esp_http_client_handle_t client) {
  client->open = false;
  return ESP_OK;
}
esp_err_t esp_http_client_cleanup(esp_http_client_handle_t client) {
  --clients;
  delete client;
  return ESP_OK;
}
}

static Page ok(const std::string& body) { return {200, body, ""}; }

// Shaped after a real answer: the registrar has events of its own, before those of the domain.
static std::string domainJson(const std::string& date) {
  return "{\"objectClassName\":\"domain\",\"ldhName\":\"EXAMPLE.COM\",\"notices\":[{\"title\":\"events\",\"description\":[\"a \\\"quoted\\\" \\u0645 {[\"]}],"
         "\"entities\":[{\"roles\":[\"registrar\"],\"events\":[{\"eventAction\":\"expiration\",\"eventDate\":\"1999-01-01T00:00:00Z\"}]}],"
         "\"events\":[{\"eventAction\":\"registration\",\"eventDate\":\"2026-11-25T14:08:46Z\"},"
         "{\"eventDate\":\"" + date + "\",\"links\":[{\"eventAction\":\"no\"}],\"eventAction\":\"expiration\"},"
         "{\"eventAction\":\"last changed\",\"eventDate\":\"2026-11-25T14:08:47Z\"}],\"secureDNS\":{\"delegationSigned\":false,\"maxSigLife\":-1.5e3,\"x\":null}}";
}

static const char* const kUrl = "https://rdap.verisign.com/com/v1/domain/example.com";

static esp_err_t get(const char* domain, const domain_expiry_config_t* config = nullptr) {
  domain_expiry_t date;
  memset(&date, 0x55, sizeof(date));
  const domain_expiry_t before = date;
  const esp_err_t err = domain_expiry_get(domain, config, &date);
  if (err != ESP_OK) CHECK(memcmp(&before, &date, sizeof(date)) == 0);  // nothing is written for an error
  CHECK(clients == 0);
  return err;
}

int main() {
  for (size_t size : std::vector<size_t>{1, 2, 7, 127, 128, 100000}) {
    piece = size;
    pages[kUrl] = ok(domainJson("2027-11-25T14:08:46Z"));
    domain_expiry_t date;
    CHECK(domain_expiry_get("example.com", nullptr, &date) == ESP_OK);
    CHECK(date.expires == 1827151726);
    CHECK(std::string(date.day) == "2027-11-25");
    CHECK(domain_expiry_days_left(&date, 1827151726) == 0);
    CHECK(domain_expiry_days_left(&date, 1827151726 - 86400) == 1);
    CHECK(domain_expiry_days_left(&date, 1827151726 - 86399) == 0);
    CHECK(domain_expiry_days_left(&date, 1827151726 + 1) == -1);
  }

  const std::vector<std::pair<std::string, std::pair<std::string, int64_t>>> dates = {
      {"2028-02-29T23:59:59Z", {"2028-02-29", 1835481599}},
      {"2028-02-29T23:59:59.123456Z", {"2028-02-29", 1835481599}},
      {"2028-03-01T01:30:00+02:00", {"2028-02-29", 1835479800}},
      {"2027-12-31T22:00:00-03:00", {"2028-01-01", 1830301200}},
      {"2038-01-19T03:14:08Z", {"2038-01-19", 2147483648}},
      {"2099-12-31", {"2099-12-31", 4102358400}},
      {"1970-01-01T00:00:00Z", {"1970-01-01", 0}},
      {"1969-12-31T23:59:59Z", {"1969-12-31", -1}},
  };
  for (const auto& one : dates) {
    pages[kUrl] = ok(domainJson(one.first));
    domain_expiry_t date;
    CHECK(domain_expiry_get("example.com", nullptr, &date) == ESP_OK);
    CHECK(date.day == one.second.first);
    CHECK(date.expires == one.second.second);
  }
  for (const char* wrong : {"", "soon", "2027-13-01T00:00:00Z", "2027-1-1", "2027-11-25T25:00:00Z", "2027-11-25T10"}) {
    pages[kUrl] = ok(domainJson(wrong));
    CHECK(get("example.com") == DOMAIN_EXPIRY_ERR_NO_DATE);
  }

  {  // names
    pages[kUrl] = ok(domainJson("2027-11-25T14:08:46Z"));
    for (const char* good : {"example.com", "EXAMPLE.Com", " example.com ", "example.com."}) CHECK(get(good) == ESP_OK);
    asked.clear();
    const std::string label(64, 'a'), all(100, 'a');
    for (const std::string& bad :
         {std::string(""), std::string("example"), std::string(".com"), std::string("a..com"), std::string("-a.com"), std::string("a-.com"),
          std::string("a.com-"), std::string("a b.com"), std::string("a.com/x"), std::string("a.com\r\nX: y"), std::string("\xd9\x85.com"),
          label + ".com", all + ".com"}) {
      CHECK(get(bad.c_str()) == ESP_ERR_INVALID_ARG);
    }
    CHECK(get(nullptr) == ESP_ERR_INVALID_ARG);
    CHECK(domain_expiry_get("example.com", nullptr, nullptr) == ESP_ERR_INVALID_ARG);
    CHECK(asked.empty());  // nothing was sent for a wrong name
    const std::string longest = std::string(63, 'a') + "." + std::string(32, 'b') + ".com";
    CHECK(longest.size() == 100);
    pages["https://rdap.verisign.com/com/v1/domain/" + longest] = ok(domainJson("2027-11-25T14:08:46Z"));
    CHECK(get(longest.c_str()) == ESP_OK);
  }

  {  // what the registry may say
    pages.erase(kUrl);
    CHECK(get("example.com") == DOMAIN_EXPIRY_ERR_NOT_REGISTERED);
    for (const auto& one : std::vector<std::pair<int, esp_err_t>>{{429, DOMAIN_EXPIRY_ERR_BUSY}, {503, DOMAIN_EXPIRY_ERR_BUSY}, {500, DOMAIN_EXPIRY_ERR_BAD_ANSWER},
                                                                  {204, DOMAIN_EXPIRY_ERR_BAD_ANSWER}, {302, DOMAIN_EXPIRY_ERR_BAD_ANSWER},
                                                                  {0, ESP_ERR_HTTP_CONNECT}, {-1, ESP_ERR_HTTP_FETCH_HEADER}}) {
      pages[kUrl] = {one.first, "", ""};
      CHECK(get("example.com") == one.second);
    }
    for (const std::string& bad : {std::string("<html>hello</html>"), std::string("{\"events\":[{\"eventAction\":\"expiration\",\"eventDate\":\"2027-"),
                                   std::string("{\"a\":[}"), std::string(40, '['), std::string(""), std::string("{\"a\":\"\\uZZZZ\"}"), std::string(","),
                                   "{\"a\":\"" + std::string(600 * 1024, 'x')}) {
      pages[kUrl] = ok(bad);
      CHECK(get("example.com") == DOMAIN_EXPIRY_ERR_BAD_ANSWER);
    }
    for (const char* none : {"{\"events\":[]}", "{}", "{\"events\":[{\"eventAction\":\"registration\",\"eventDate\":\"2027-11-25T14:08:46Z\"}]}"}) {
      pages[kUrl] = ok(none);
      CHECK(get("example.com") == DOMAIN_EXPIRY_ERR_NO_DATE);
    }
  }

  {  // redirects
    pages[kUrl] = {302, "", "https://rdap.other.example/a"};
    pages["https://rdap.other.example/a"] = {307, "", "/b"};
    pages["https://rdap.other.example/b"] = ok(domainJson("2027-11-25T14:08:46Z"));
    CHECK(get("example.com") == ESP_OK);
    pages["https://rdap.other.example/b"] = {301, "", "/b"};
    asked.clear();
    CHECK(get("example.com") == DOMAIN_EXPIRY_ERR_BAD_ANSWER);
    CHECK(asked.size() == 4);  // it does not go round for ever
    pages[kUrl] = {302, "", "http://plain.example/domain/example.com"};
    asked.clear();
    CHECK(get("example.com") == DOMAIN_EXPIRY_ERR_BAD_ANSWER);
    CHECK(asked.size() == 1);  // and it does not leave HTTPS
  }

  {  // IANA's list
    pages["https://data.iana.org/rdap/dns.json"] =
        ok("{\n \"description\": \"RDAP com net\",\n \"services\": [\n  [ [\"kg\"], [\"http://rdap.kg/\"] ],\n"
           "  [ [\"https://trap/\", \"fr\", \"re\"], [\"http://plain.example/\", \"https://rdap.nic.fr\"] ],\n  [ [\"nl\"], [\"https://rdap.sidn.nl/\"] ] ],\n \"version\": \"1.0\"}\n");
    for (const char* url : {"https://rdap.nic.fr/domain/example.fr", "https://rdap.sidn.nl/domain/example.nl", "https://rdap.example/x/domain/example.kg"}) {
      pages[url] = ok(domainJson("2027-11-25T14:08:46Z"));
    }
    CHECK(get("example.fr") == ESP_OK);
    CHECK(get("example.nl") == ESP_OK);
    CHECK(get("example.kg") == DOMAIN_EXPIRY_ERR_NO_SERVER);  // plain HTTP only
    CHECK(get("example.zz") == DOMAIN_EXPIRY_ERR_NO_SERVER);
    domain_expiry_config_t config = {};
    config.server = "https://rdap.example/x";
    config.timeout_ms = 4000;
    CHECK(get("example.kg", &config) == ESP_OK);
    CHECK(timeout == 4000);
    config.server = "http://rdap.example/x";
    CHECK(get("example.kg", &config) == DOMAIN_EXPIRY_ERR_NO_SERVER);
    const std::string large = "https://" + std::string(130, 'a') + "/";
    config.server = large.c_str();
    CHECK(get("example.kg", &config) == DOMAIN_EXPIRY_ERR_NO_SERVER);
    pages.erase("https://data.iana.org/rdap/dns.json");
    CHECK(get("example.fr") == DOMAIN_EXPIRY_ERR_BAD_ANSWER);  // the list is missing, not the domain
    pages["https://data.iana.org/rdap/dns.json"] = {0, "", ""};
    CHECK(get("example.fr") == ESP_ERR_HTTP_CONNECT);
  }

  for (esp_err_t err : {ESP_OK, ESP_ERR_INVALID_ARG, DOMAIN_EXPIRY_ERR_NO_SERVER, DOMAIN_EXPIRY_ERR_NOT_REGISTERED, DOMAIN_EXPIRY_ERR_NO_DATE,
                        DOMAIN_EXPIRY_ERR_BUSY, DOMAIN_EXPIRY_ERR_BAD_ANSWER, ESP_ERR_HTTP_CONNECT}) {
    CHECK(strlen(domain_expiry_err_to_str(err)) > 3);
  }

  std::cout << (failures ? "failed\n" : "all passed\n");
  return failures ? 1 : 0;
}
