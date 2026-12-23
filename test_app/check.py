"""Compares what the emulated board printed with what Python reads from the same registries."""
import json
import sys
import urllib.request

SERVERS = {
    "example.com": "https://rdap.verisign.com/com/v1/",
    "wikipedia.org": "https://rdap.publicinterestregistry.org/rdap/",
    "wikipedia.info": "https://rdap.identitydigital.services/rdap/",
    "web.dev": "https://pubapi.registry.google/rdap/",
    "afnic.fr": "https://rdap.nic.fr/",
}
WITHOUT_DATE = {
    "sidn.nl": "the registry does not publish the date",
    "denic.de": "this extension has no RDAP server",
    "this-name-is-free-7351982.com": "the domain is not registered",
    "not a name.com": "this is not a domain name in ASCII letters",
}


def day_of(domain):
    request = urllib.request.Request(SERVERS[domain] + "domain/" + domain, headers={"User-Agent": "domain_expiry tests"})
    with urllib.request.urlopen(request, timeout=30) as answer:
        events = json.load(answer)["events"]
    return next(e["eventDate"] for e in events if e["eventAction"] == "expiration")[:10]


said = {}
for line in open(sys.argv[1], encoding="utf-8", errors="replace"):
    part = line.strip().split("|")
    if part[0] == "RESULT":
        said[part[1]] = part[2:]
    if part[0] in ("RESULT", "MEMORY"):
        print(line.strip())
    if part[0] == "MEMORY":
        print("::notice::" + ", ".join(part[1:]))

wrong = 0
for domain in SERVERS:
    day = day_of(domain)
    if said.get(domain, ["", ""])[:2] != ["found", day]:
        print(f"{domain}: Python reads {day}, the board said {said.get(domain)}")
        wrong += 1
for domain, reason in WITHOUT_DATE.items():
    if said.get(domain, [""])[0] != reason:
        print(f"{domain}: expected «{reason}», the board said {said.get(domain)}")
        wrong += 1
if not said.get("example.net", ["found"])[0].startswith("ESP_ERR_HTTP"):
    print(f"a wrong certificate was accepted: {said.get('example.net')}")
    wrong += 1
print("failed" if wrong else "the board and Python agree")
sys.exit(1 if wrong else 0)
