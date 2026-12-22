// SPDX-License-Identifier: MIT
// geowho - show who is logged on and where they are connecting from
// lookup.hpp: location lookup, web services and cache
//
// Copyright (c) 2026 José Medeiros de Almeida <josemedeirosdealmeida@gmail.com>
// Source code and bug reports: https://github.com/zectorpt/geowho

#pragma once
#include "config.hpp"
#include "mmdb.hpp"

#include <map>
#include <memory>
#include <nlohmann/json.hpp>
#include <optional>
#include <set>
#include <string>

namespace geowho {

struct Location {
    std::string country, region, city, isp, asn, provider;
    std::string text() const; // "PT, Lisbon, Oeiras - Example ISP (AS64500)"
};

// Value at a dotted path as text; numbers and booleans are converted.
std::string json_path(const nlohmann::json &j, const std::string &path);
// Strip control characters: API data must not be able to drive the terminal.
std::string sanitize(const std::string &s);
// Apply a provider's field mapping to whatever `read` gives for each path.
// Throws std::runtime_error if nothing was found.
Location map_fields(const Provider &p, const LocalDatabase::Reader &read);
// The same for the JSON answer of a web service. Also throws on API errors.
Location map_response(const Provider &p, const std::string &body);

class Resolver {
public:
    Resolver(const Config &cfg, bool verbose);
    ~Resolver();
    Resolver(const Resolver &) = delete;
    Resolver &operator=(const Resolver &) = delete;

    // `ip` must be normalized and public. Empty if every provider failed.
    std::optional<Location> lookup(const std::string &ip);
    bool failed() const { return failed_; }

private:
    Location query(const Provider &p, const std::string &ip);
    std::string fetch(const Provider &p, const std::string &ip);
    std::string provider_key(const Provider &p) const;
    void load_cache();
    void save_cache() const;

    const Config &cfg_;
    bool verbose_, failed_ = false, dirty_ = false, curl_ready_ = false;
    std::string cache_file_;
    nlohmann::json cache_ = nlohmann::json::object();
    std::map<std::string, std::optional<Location>> done_;
    std::set<std::string> down_; // unusable for the rest of this run
    std::map<std::string, std::unique_ptr<LocalDatabase>> open_;
};

} // namespace geowho
