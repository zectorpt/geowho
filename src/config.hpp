// SPDX-License-Identifier: MIT
// geowho - show who is logged on and where they are connecting from
// config.hpp: configuration files and built-in providers
//
// Copyright (c) 2026 José Medeiros de Almeida <josemedeirosdealmeida@gmail.com>
// Source code and bug reports: https://github.com/zectorpt/geowho

#pragma once
#include <cstdint>
#include <istream>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace geowho {

struct Provider {
    std::string name, origin;
    std::string url;                    // a web service, or else...
    std::vector<std::string> databases; // ...MaxMind DB files on this machine
    std::string key, key_env, key_file;
    std::vector<std::string> headers;
    // Where each value is: "connection.isp", or "city.names.en | city" to use the
    // first that exists. Absent = not provided.
    std::map<std::string, std::string> fields;
    std::string success_path, success_value;
};

struct Config {
    std::vector<std::string> providers; // tried in this order; empty = not chosen
    std::set<uint16_t> ssh_ports;
    long timeout = 5;       // seconds
    long cache_ttl = 86400; // seconds, 0 disables
    std::map<std::string, Provider> available;
};

// Home of the effective user. For root this ignores $HOME, so that sudo never
// makes root obey configuration owned by somebody else.
std::string home_dir();
std::string xdg_dir(const char *variable, const char *fallback);

std::vector<std::string> split_list(const std::string &s, char separator = ',');
std::set<uint16_t> parse_ports(const std::string &s); // throws std::invalid_argument
long parse_number(const std::string &s, long min, long max);

// Throws std::runtime_error("file:line: message").
void parse_config(std::istream &in, const std::string &name, Config &cfg);

// With no explicit choice, use the local database if there is one: configuring it
// is enough to stop sending addresses to anybody.
void choose_provider(Config &cfg);

// Built-in providers, then system files, then the user's, then `extra`.
Config load_config(const std::string &extra);

} // namespace geowho
