// SPDX-License-Identifier: MIT
// geowho - show who is logged on and where they are connecting from
// unit.cpp: unit tests
//
// Copyright (c) 2026 José Medeiros de Almeida <josemedeirosdealmeida@gmail.com>
// Source code and bug reports: https://github.com/zectorpt/geowho

#include "../src/lookup.hpp"
#include "../src/net.hpp"
#include <cstdio>
#include <sstream>

using namespace geowho;
static int failures;
#define CHECK(x) \
    do { if (!(x)) { ++failures; std::printf("%s:%d: failed: %s\n", __FILE__, __LINE__, #x); } } while (0)

static std::string config_error(const std::string &text)
{
    Config c;
    std::istringstream in(text);
    try { parse_config(in, "t", c); } catch (const std::runtime_error &e) { return e.what(); }
    return "";
}

int main()
{
    CHECK(normalize_ip("::ffff:8.8.8.8") == "8.8.8.8");
    CHECK(normalize_ip("fe80::1%eth0") == "fe80::1");
    CHECK(normalize_ip("[2001:4860:4860::8888]") == "2001:4860:4860::8888");
    CHECK(!normalize_ip("8.8.8.8/../x"));
    CHECK(!normalize_ip("") && !normalize_ip(":0") && !normalize_ip("host.example"));

    for (const char *ip : {"10.1.2.3", "127.0.0.1", "172.16.0.1", "172.31.255.255", "192.168.1.1",
                           "100.64.0.1", "169.254.1.1", "0.0.0.0", "224.0.0.1", "255.255.255.255",
                           "203.0.113.9", "::1", "::", "fe80::1", "fd00::1", "ff02::1", "2001:db8::1"})
        if (is_public_ip(ip)) { ++failures; std::printf("should be private: %s\n", ip); }
    for (const char *ip : {"8.8.8.8", "172.15.0.1", "172.32.0.1", "100.63.0.1", "100.128.0.1",
                           "192.169.0.1", "223.255.255.255", "2001:4860:4860::8888"})
        if (!is_public_ip(ip)) { ++failures; std::printf("should be public: %s\n", ip); }

#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    std::istringstream t4(
        "  sl  local_address rem_address   st tx_queue\n"
        "   0: 0100000A:0016 08080808:C001 01 00000000:00000000\n"  // match
        "   1: 0100000A:0016 08080808:C002 01 00000000:00000000\n"  // same peer
        "   2: 0100000A:0016 04040808:C003 06 00000000:00000000\n"  // TIME_WAIT
        "   3: 0100000A:C000 04040808:0016 01 00000000:00000000\n"  // outgoing ssh
        "   4: 00000000:0016 00000000:0000 0A 00000000:00000000\n"  // LISTEN
        "garbage\n");
    std::istringstream t6(
        "header\n"
        "   0: 0000000000000000FFFF00000100000A:0016 0000000000000000FFFF000008080808:C004 01 0\n"
        "   1: 00000000000000000000000001000000:0016 60480120604801200000000088880000:C005 01 0\n");
    std::vector<Peer> v;
    parse_proc_tcp(t4, false, {22}, v);
    parse_proc_tcp(t6, true, {22}, v);
    CHECK(v.size() == 2 && v[0].ip == "8.8.8.8" && v[0].count == 3);
    CHECK(v.size() == 2 && v[1].ip == "2001:4860:2001:4860::8888");
#endif

    const auto j = nlohmann::json::parse(R"({"a":{"b":[{"c":"x"},7]},"t":true,"n":null})");
    CHECK(json_path(j, "a.b.0.c") == "x");
    CHECK(json_path(j, "a.b.1") == "7");
    CHECK(json_path(j, "t") == "true");
    CHECK(json_path(j, "a.b.2").empty() && json_path(j, "a.x").empty() && json_path(j, "n").empty());
    CHECK(json_path(j, "a").empty());
    CHECK(sanitize("a\x1b[31m\n\xc2\x9b" "b\xc3\xa9") == "a[31mb\xc3\xa9");

    Provider p;
    p.name = "x";
    p.fields = {{"country", "cc"}, {"asn", "as"}};
    p.success_path = "ok";
    p.success_value = "true";
    CHECK(map_response(p, R"({"ok":true,"cc":"PT","as":64500})").text() == "PT - AS64500");
    CHECK(map_response(p, R"({"ok":true,"as":"AS1 Foo"})").asn == "AS1");
    for (const char *bad : {R"({"ok":false,"message":"no"})", "<html>", "{}", R"({"ok":true})"}) {
        bool threw = false;
        try { map_response(p, bad); } catch (const std::runtime_error &) { threw = true; }
        CHECK(threw);
    }
    p.success_path.clear();
    p.fields = {{"country", "country.iso_code | cc"}, {"isp", "none|"}};
    CHECK(map_response(p, R"({"country":{"iso_code":"PT"},"cc":"ES"})").country == "PT");
    CHECK(map_response(p, R"({"country":"Portugal","cc":"ES"})").country == "ES");

    CHECK((Location{"PT", "Lisboa", "Lisboa", "ISP", "AS1", ""}.text() == "PT, Lisboa - ISP (AS1)"));

    CHECK(config_error("[provider a]\nurl = https://x/{ip}\ncity = c\n").empty());
    CHECK(config_error("[provider a]\nurl = https://x/\ncity = c\n").find("{ip}") != std::string::npos);
    CHECK(config_error("[provider a]\nurl = file:///{ip}\n").rfind("t:2:", 0) == 0);
    CHECK(config_error("[provider a]\nurl = https://x/{ip}\n").find("maps no field") != std::string::npos);
    CHECK(config_error("\nbogus = 1\n").rfind("t:2: unknown key", 0) == 0);
    CHECK(config_error("ssh_ports = 22,70000\n").rfind("t:1:", 0) == 0);
    CHECK(config_error("[nope]\n").rfind("t:1:", 0) == 0);
    CHECK(config_error("database = city.mmdb\n").find("not an absolute path") != std::string::npos);
    CHECK(config_error("[provider a]\ncity = c\n").find("needs a url or a database") != std::string::npos);
    CHECK(config_error("[provider a]\nurl = https://x/{ip}\ndatabase = /a\ncity = c\n").find("both") !=
          std::string::npos);

    Config c;
    choose_provider(c);
    CHECK(c.providers == std::vector<std::string>{"ipwhois"});
    c = Config();
    std::istringstream db("database = /a.mmdb, /b.mmdb\n");
    parse_config(db, "t", c);
    choose_provider(c);
    CHECK(c.providers == std::vector<std::string>{"local"});
    CHECK(c.available["local"].databases.size() == 2);
    c.providers = {"x"};
    choose_provider(c);
    CHECK(c.providers == std::vector<std::string>{"x"});

    std::printf(failures ? "unit: %d FAILED\n" : "unit: all passed\n", failures);
    return failures != 0;
}
