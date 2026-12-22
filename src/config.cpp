// SPDX-License-Identifier: MIT
// geowho - show who is logged on and where they are connecting from
// config.cpp: configuration files and built-in providers
//
// Copyright (c) 2026 José Medeiros de Almeida <josemedeirosdealmeida@gmail.com>
// Source code and bug reports: https://github.com/zectorpt/geowho

#include "config.hpp"

#include <pwd.h>
#include <unistd.h>
#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <stdexcept>

#ifndef SYSCONFDIR
#define SYSCONFDIR "/etc"
#endif

namespace fs = std::filesystem;

namespace geowho {

namespace {

// Written in the same syntax as user files, so every feature a built-in
// provider uses is available to custom ones.
const char builtin[] = R"(
[geowho]
ssh_ports = 22

# MaxMind DB files (see 'database'). Understands the layout of GeoLite2 and
# GeoIP2, DB-IP and IPinfo.
[provider local]
country = country.iso_code | country_code | country | registered_country.iso_code
region  = subdivisions.0.names.en | region
city    = city.names.en | city
isp     = autonomous_system_organization | as_name | isp
asn     = autonomous_system_number | asn

# HTTPS, no key
[provider ipwhois]
url     = https://ipwho.is/{ip}
country = country_code
region  = region
city    = city
isp     = connection.isp
asn     = connection.asn
success = success=true

# Plain HTTP, no key, non-commercial use only
[provider ip-api]
url     = http://ip-api.com/json/{ip}?fields=status,message,countryCode,regionName,city,isp,as
country = countryCode
region  = regionName
city    = city
isp     = isp
asn     = as
success = status=success

# HTTPS, free token required, country and AS only
[provider ipinfo-lite]
url     = https://api.ipinfo.io/lite/{ip}
header  = Authorization: Bearer {key}
key_env = IPINFO_TOKEN
country = country_code
isp     = as_name
asn     = asn
)";

std::string trim(const std::string &s)
{
    const auto b = s.find_first_not_of(" \t\r");
    return b == std::string::npos ? "" : s.substr(b, s.find_last_not_of(" \t\r") - b + 1);
}

// "~/" is allowed; anything else must be absolute, since the current directory
// has nothing to do with where the configuration is.
std::string absolute_path(const std::string &v)
{
    const std::string p = v.rfind("~/", 0) == 0 ? home_dir() + v.substr(1) : v;
    if (p.empty() || p[0] != '/')
        throw std::invalid_argument("'" + v + "' is not an absolute path");
    return p;
}

std::vector<std::string> absolute_paths(const std::string &v)
{
    auto list = split_list(v);
    for (auto &p : list)
        p = absolute_path(p);
    return list;
}

void load_file(const fs::path &p, Config &cfg, bool required)
{
    std::error_code ec;
    if (!required && !fs::exists(p, ec))
        return;
    std::ifstream in(p);
    if (!in || fs::is_directory(p, ec))
        throw std::runtime_error(p.string() + ": cannot read file");
    parse_config(in, p.string(), cfg);
}

void load_dir(const fs::path &base, Config &cfg)
{
    load_file(base / "geowho.conf", cfg, false);
    std::vector<fs::path> files;
    std::error_code ec;
    for (fs::directory_iterator it(base / "providers.d", ec), end; !ec && it != end; it.increment(ec))
        if (it->path().extension() == ".conf")
            files.push_back(it->path());
    std::sort(files.begin(), files.end());
    for (const auto &f : files)
        load_file(f, cfg, true);
}

} // namespace

std::string home_dir()
{
    const char *h = std::getenv("HOME");
    if (geteuid() != 0 && h && *h)
        return h;
    const passwd *pw = getpwuid(geteuid());
    return pw && pw->pw_dir ? pw->pw_dir : "";
}

std::string xdg_dir(const char *variable, const char *fallback)
{
    const char *v = geteuid() != 0 ? std::getenv(variable) : nullptr;
    if (v && *v == '/')
        return std::string(v) + "/geowho";
    const std::string home = home_dir();
    return home.empty() ? "" : home + "/" + fallback + "/geowho";
}

std::vector<std::string> split_list(const std::string &s, char separator)
{
    std::vector<std::string> out;
    std::string item;
    for (std::istringstream in(s); std::getline(in, item, separator);)
        if (!(item = trim(item)).empty())
            out.push_back(item);
    return out;
}

long parse_number(const std::string &s, long min, long max)
{
    char *end = nullptr;
    const long v = std::strtol(s.c_str(), &end, 10);
    if (s.empty() || *end || v < min || v > max)
        throw std::invalid_argument("invalid number '" + s + "'");
    return v;
}

std::set<uint16_t> parse_ports(const std::string &s)
{
    std::set<uint16_t> out;
    for (const auto &p : split_list(s))
        out.insert(static_cast<uint16_t>(parse_number(p, 1, 65535)));
    if (out.empty())
        throw std::invalid_argument("empty port list");
    return out;
}

void parse_config(std::istream &in, const std::string &name, Config &cfg)
{
    static const std::set<std::string> field_names = {"country", "region", "city", "isp", "asn"};
    std::string line;
    int number = 0;
    bool global = true;
    Provider *prov = nullptr;
    std::map<std::string, int> seen; // providers opened here -> line

    const auto check = [&] {
        for (const auto &[n, l] : seen) {
            Provider &p = cfg.available[n];
            const std::string where = name + ":" + std::to_string(l) + ": provider '" + n + "' ";
            if (!p.url.empty() && !p.databases.empty())
                throw std::runtime_error(where + "has both a url and a database");
            if (p.url.empty() && p.databases.empty() && n != "local")
                throw std::runtime_error(where + "needs a url or a database");
            if (!p.url.empty() && p.url.find("{ip}") == std::string::npos)
                throw std::runtime_error(where + "needs a url containing {ip}");
            if (p.fields.empty() && !p.databases.empty())
                p.fields = cfg.available["local"].fields;
            if (p.fields.empty())
                throw std::runtime_error(where + "maps no field (country, region, city, isp, asn)");
        }
    };

    while (std::getline(in, line)) {
        ++number;
        try {
            line = trim(line);
            if (line.empty() || line[0] == '#' || line[0] == ';')
                continue;
            if (line[0] == '[') {
                if (line.back() != ']')
                    throw std::invalid_argument("missing ']'");
                std::istringstream ss(line.substr(1, line.size() - 2));
                std::string kind, id, extra;
                ss >> kind >> id >> extra;
                global = kind == "geowho" && id.empty();
                prov = nullptr;
                if (global)
                    continue;
                if (kind != "provider" || id.empty() || !extra.empty())
                    throw std::invalid_argument("expected [geowho] or [provider NAME]");
                if (id.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"
                                         "0123456789._-") != std::string::npos)
                    throw std::invalid_argument("invalid provider name '" + id + "'");
                // Reopening a known provider overrides only the keys given.
                prov = &cfg.available[id];
                prov->name = id;
                prov->origin = name;
                seen.emplace(id, number);
                continue;
            }
            const auto eq = line.find('=');
            if (eq == std::string::npos)
                throw std::invalid_argument("expected 'key = value'");
            const std::string k = trim(line.substr(0, eq)), v = trim(line.substr(eq + 1));
            if (global) {
                if (k == "provider")
                    cfg.providers = split_list(v);
                else if (k == "database") {
                    cfg.available["local"].databases = absolute_paths(v);
                    cfg.available["local"].origin = name;
                } else if (k == "ssh_ports")
                    cfg.ssh_ports = parse_ports(v);
                else if (k == "timeout")
                    cfg.timeout = parse_number(v, 1, 300);
                else if (k == "cache_ttl")
                    cfg.cache_ttl = parse_number(v, 0, 315360000);
                else
                    throw std::invalid_argument("unknown key '" + k + "'");
            } else if (k == "url") {
                if (v.rfind("https://", 0) != 0 && v.rfind("http://", 0) != 0)
                    throw std::invalid_argument("url must start with https:// or http://");
                prov->url = v;
            } else if (k == "database") {
                prov->databases = absolute_paths(v);
            } else if (k == "header") {
                if (v.find(':') == std::string::npos)
                    throw std::invalid_argument("header must be 'Name: value'");
                prov->headers.push_back(v);
            } else if (k == "key") {
                prov->key = v;
            } else if (k == "key_env") {
                prov->key_env = v;
            } else if (k == "key_file") {
                prov->key_file = absolute_path(v);
            } else if (k == "success") {
                const auto e = v.find('=');
                if (e == std::string::npos)
                    throw std::invalid_argument("success must be 'path=value'");
                prov->success_path = trim(v.substr(0, e));
                prov->success_value = trim(v.substr(e + 1));
            } else if (field_names.count(k)) {
                if (v.empty())
                    prov->fields.erase(k);
                else
                    prov->fields[k] = v;
            } else {
                throw std::invalid_argument("unknown key '" + k + "'");
            }
        } catch (const std::invalid_argument &e) {
            throw std::runtime_error(name + ":" + std::to_string(number) + ": " + e.what());
        }
    }
    check();
}

void choose_provider(Config &cfg)
{
    if (cfg.providers.empty())
        cfg.providers = {cfg.available["local"].databases.empty() ? "ipwhois" : "local"};
}

Config load_config(const std::string &extra)
{
    Config cfg;
    std::istringstream b(builtin);
    parse_config(b, "built-in", cfg);
    load_dir(SYSCONFDIR "/geowho", cfg);
    const std::string user = xdg_dir("XDG_CONFIG_HOME", ".config");
    if (!user.empty())
        load_dir(user, cfg);
    if (!extra.empty())
        load_file(extra, cfg, true);
    return cfg;
}

} // namespace geowho
