// SPDX-License-Identifier: MIT
// geowho - show who is logged on and where they are connecting from
// lookup.cpp: location lookup, web services and cache
//
// Copyright (c) 2026 José Medeiros de Almeida <josemedeirosdealmeida@gmail.com>
// Source code and bug reports: https://github.com/zectorpt/geowho

#include "lookup.hpp"

#include <curl/curl.h>
#include <unistd.h>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>

using nlohmann::json;
namespace fs = std::filesystem;

namespace geowho {

namespace {

constexpr size_t max_body = 1 << 20;

// The provider itself is unusable (network, quota, credentials), as opposed to
// having no answer for one address.
struct ProviderDown : std::runtime_error {
    using std::runtime_error::runtime_error;
};

size_t on_data(char *data, size_t size, size_t n, void *user)
{
    auto &body = *static_cast<std::string *>(user);
    if (body.size() + size * n > max_body)
        return 0; // aborts the transfer
    body.append(data, size * n);
    return size * n;
}

// Single pass: substituted text is never expanded again.
std::string expand(const std::string &tpl, const std::string &ip, const std::string &key)
{
    std::string out;
    for (size_t i = 0; i < tpl.size();) {
        if (tpl.compare(i, 4, "{ip}") == 0) {
            out += ip;
            i += 4;
        } else if (tpl.compare(i, 5, "{key}") == 0) {
            out += key;
            i += 5;
        } else {
            out += tpl[i++];
        }
    }
    return out;
}

bool wants_key(const Provider &p)
{
    bool w = p.url.find("{key}") != std::string::npos;
    for (const auto &h : p.headers)
        w = w || h.find("{key}") != std::string::npos;
    return w;
}

// Changing a provider's definition invalidates what it cached.
std::string cache_key(const Provider &p, const std::string &ip)
{
    std::string def = p.url + '\n' + p.success_path + '\n' + p.success_value;
    for (const auto &[k, v] : p.fields)
        def += '\n' + k + '=' + v;
    uint64_t h = 14695981039346656037ULL; // FNV-1a
    for (unsigned char c : def)
        h = (h ^ c) * 1099511628211ULL;
    return p.name + '/' + std::to_string(h) + '/' + ip;
}

} // namespace

std::string sanitize(const std::string &s)
{
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        const auto c = static_cast<unsigned char>(s[i]);
        if (c < 0x20 || c == 0x7f)
            continue;
        // C1 controls encoded in UTF-8 (U+0080..U+009F)
        if (c == 0xc2 && i + 1 < s.size() && static_cast<unsigned char>(s[i + 1]) < 0xa0) {
            ++i;
            continue;
        }
        out += s[i];
    }
    return out;
}

std::string json_path(const json &root, const std::string &path)
{
    const json *j = &root;
    for (size_t pos = 0; pos <= path.size();) {
        const size_t dot = std::min(path.find('.', pos), path.size());
        const std::string part = path.substr(pos, dot - pos);
        pos = dot + 1;
        if (j->is_object() && j->contains(part)) {
            j = &(*j)[part];
        } else if (j->is_array() && !part.empty() && part.size() < 6 &&
                   part.find_first_not_of("0123456789") == std::string::npos &&
                   std::stoul(part) < j->size()) {
            j = &(*j)[std::stoul(part)];
        } else {
            return "";
        }
    }
    if (j->is_string())
        return sanitize(j->get<std::string>());
    if (j->is_number() || j->is_boolean())
        return j->dump();
    return "";
}

std::string Location::text() const
{
    std::string place, net = isp;
    for (const auto *s : {&country, &region, &city})
        if (!s->empty() && !(s == &city && city == region))
            place += (place.empty() ? "" : ", ") + *s;
    if (!asn.empty())
        net += net.empty() ? asn : " (" + asn + ")";
    if (place.empty())
        return net.empty() ? "unknown" : net;
    return net.empty() ? place : place + " - " + net;
}

Location map_fields(const Provider &p, const LocalDatabase::Reader &read)
{
    const auto get = [&](const char *field) {
        const auto it = p.fields.find(field);
        if (it != p.fields.end())
            for (const auto &path : split_list(it->second, '|'))
                if (std::string v = sanitize(read(path)); !v.empty())
                    return v;
        return std::string();
    };
    Location l{get("country"), get("region"), get("city"), get("isp"), get("asn"), p.name};
    // Accept 15169, "AS15169" and "AS15169 Google LLC" alike.
    l.asn = l.asn.substr(0, l.asn.find(' '));
    if (!l.asn.empty() && l.asn.find_first_not_of("0123456789") == std::string::npos)
        l.asn = "AS" + l.asn;
    if ((l.country + l.region + l.city + l.isp + l.asn).empty())
        throw std::runtime_error("none of the mapped fields has a value");
    return l;
}

Location map_response(const Provider &p, const std::string &body)
{
    const json j = json::parse(body, nullptr, false);
    if (j.is_discarded())
        throw std::runtime_error("response is not valid JSON");
    if (!p.success_path.empty() && json_path(j, p.success_path) != p.success_value) {
        const std::string msg = json_path(j, "message");
        throw std::runtime_error(msg.empty() ? "API reported failure" : "API: " + msg);
    }
    return map_fields(p, [&](const std::string &path) { return json_path(j, path); });
}

Resolver::Resolver(const Config &cfg, bool verbose) : cfg_(cfg), verbose_(verbose)
{
    const std::string dir = xdg_dir("XDG_CACHE_HOME", ".cache");
    if (cfg.cache_ttl > 0 && !dir.empty()) {
        cache_file_ = dir + "/cache.json";
        load_cache();
    }
}

Resolver::~Resolver()
{
    try {
        if (dirty_)
            save_cache();
    } catch (...) { // the cache is only an optimisation
    }
    if (curl_ready_)
        curl_global_cleanup();
}

void Resolver::load_cache()
{
    std::ifstream in(cache_file_);
    json j = in ? json::parse(in, nullptr, false) : json();
    if (!j.is_object())
        return;
    const long long now = std::time(nullptr);
    for (auto &[k, v] : j.items()) {
        if (!v.is_object() || !v.contains("time") || !v["time"].is_number_integer())
            continue;
        const long long age = now - v["time"].get<long long>();
        if (age >= 0 && age < cfg_.cache_ttl)
            cache_[k] = v;
    }
}

void Resolver::save_cache() const
{
    const fs::path file(cache_file_);
    std::error_code ec;
    if (!fs::exists(file.parent_path(), ec)) {
        fs::create_directories(file.parent_path(), ec);
        fs::permissions(file.parent_path(), fs::perms::owner_all, ec);
    }
    std::string tmp = cache_file_ + ".XXXXXX";
    const int fd = mkstemp(tmp.data()); // mode 0600
    if (fd < 0)
        return;
    const std::string data = cache_.dump(-1, ' ', false, json::error_handler_t::replace);
    const bool ok = write(fd, data.data(), data.size()) == static_cast<ssize_t>(data.size());
    if (close(fd) != 0 || !ok || std::rename(tmp.c_str(), cache_file_.c_str()) != 0)
        unlink(tmp.c_str());
}

std::string Resolver::provider_key(const Provider &p) const
{
    std::string key;
    const char *env = p.key_env.empty() ? nullptr : std::getenv(p.key_env.c_str());
    if (env && *env) {
        key = env;
    } else if (!p.key_file.empty()) {
        std::ifstream in(p.key_file);
        if (!std::getline(in, key))
            throw ProviderDown("cannot read key file " + p.key_file);
    } else {
        key = p.key;
    }
    while (!key.empty() && (key.back() == '\r' || key.back() == ' '))
        key.pop_back();
    if (key.empty() && wants_key(p))
        throw ProviderDown("needs an API key" +
                           (p.key_env.empty() ? std::string() : " (set " + p.key_env + ")"));
    return key;
}

Location Resolver::query(const Provider &p, const std::string &ip)
{
    if (p.databases.empty())
        return map_response(p, fetch(p, ip));
    auto &db = open_[p.name];
    try {
        if (!db)
            db = std::make_unique<LocalDatabase>(p.databases, verbose_);
    } catch (const std::runtime_error &e) {
        throw ProviderDown(e.what());
    }
    const auto read = db->find(ip);
    if (!read)
        throw std::runtime_error("not in the database");
    return map_fields(p, read);
}

std::string Resolver::fetch(const Provider &p, const std::string &ip)
{
    if (!curl_ready_) { // never needed with local databases
        curl_global_init(CURL_GLOBAL_DEFAULT);
        curl_ready_ = true;
    }
    const std::string key = provider_key(p);
    std::unique_ptr<CURL, void (*)(CURL *)> c(curl_easy_init(), curl_easy_cleanup);
    if (!c)
        throw ProviderDown("cannot initialise libcurl");

    std::string escaped;
    if (char *e = curl_easy_escape(c.get(), key.c_str(), static_cast<int>(key.size()))) {
        escaped = e;
        curl_free(e);
    }
    const std::string url = expand(p.url, ip, escaped);
    curl_slist *raw = curl_slist_append(nullptr, "Accept: application/json");
    for (const auto &h : p.headers)
        raw = curl_slist_append(raw, expand(h, ip, key).c_str());
    std::unique_ptr<curl_slist, void (*)(curl_slist *)> headers(raw, curl_slist_free_all);

    std::string body;
    char err[CURL_ERROR_SIZE] = "";
    curl_easy_setopt(c.get(), CURLOPT_URL, url.c_str());
    curl_easy_setopt(c.get(), CURLOPT_HTTPHEADER, headers.get());
    curl_easy_setopt(c.get(), CURLOPT_USERAGENT, "geowho/" GEOWHO_VERSION);
    curl_easy_setopt(c.get(), CURLOPT_TIMEOUT, cfg_.timeout);
    curl_easy_setopt(c.get(), CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(c.get(), CURLOPT_ERRORBUFFER, err);
    curl_easy_setopt(c.get(), CURLOPT_WRITEFUNCTION, on_data);
    curl_easy_setopt(c.get(), CURLOPT_WRITEDATA, &body);
#if LIBCURL_VERSION_NUM >= 0x075500
    curl_easy_setopt(c.get(), CURLOPT_PROTOCOLS_STR, "http,https");
#else
    curl_easy_setopt(c.get(), CURLOPT_PROTOCOLS, (long)(CURLPROTO_HTTP | CURLPROTO_HTTPS));
#endif
    // Redirects stay off (libcurl's default): they could leak the key.

    if (verbose_) // the template, not the expanded URL, so the key is not shown
        std::fprintf(stderr, "geowho: %s: GET %s\n", p.name.c_str(),
                     expand(p.url, ip, "***").c_str());
    if (const CURLcode rc = curl_easy_perform(c.get()); rc != CURLE_OK)
        throw ProviderDown(*err ? err : curl_easy_strerror(rc));
    long status = 0;
    curl_easy_getinfo(c.get(), CURLINFO_RESPONSE_CODE, &status);
    if (verbose_)
        std::fprintf(stderr, "geowho: %s: HTTP %ld: %s\n", p.name.c_str(), status,
                     sanitize(body).c_str());
    if (status == 429)
        throw ProviderDown("rate limit exceeded (HTTP 429)");
    if (status == 401 || status == 403 || status >= 500)
        throw ProviderDown("HTTP " + std::to_string(status));
    if (status != 200)
        throw std::runtime_error("HTTP " + std::to_string(status));
    return body;
}

std::optional<Location> Resolver::lookup(const std::string &ip)
{
    if (const auto it = done_.find(ip); it != done_.end())
        return it->second;
    for (const auto &name : cfg_.providers) {
        if (down_.count(name))
            continue;
        const Provider &p = cfg_.available.at(name);
        const bool cacheable = !cache_file_.empty() && p.databases.empty();
        const std::string ck = cache_key(p, ip);
        if (const auto it = cache_.find(ck); cacheable && it != cache_.end()) {
            const auto get = [&](const char *f) { return json_path(*it, f); };
            return done_[ip] = Location{get("country"), get("region"), get("city"),
                                        get("isp"),     get("asn"),    p.name};
        }
        try {
            const Location l = query(p, ip);
            if (cacheable) {
                cache_[ck] = {{"time", static_cast<long long>(std::time(nullptr))},
                              {"country", l.country}, {"region", l.region}, {"city", l.city},
                              {"isp", l.isp}, {"asn", l.asn}};
                dirty_ = true;
            }
            return done_[ip] = l;
        } catch (const ProviderDown &e) {
            down_.insert(name);
            std::fprintf(stderr, "geowho: %s: %s\n", name.c_str(), e.what());
        } catch (const std::runtime_error &e) {
            std::fprintf(stderr, "geowho: %s: %s: %s\n", name.c_str(), ip.c_str(), e.what());
        }
    }
    failed_ = true;
    return done_[ip] = std::nullopt;
}

} // namespace geowho
