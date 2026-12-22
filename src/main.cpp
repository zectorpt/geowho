// SPDX-License-Identifier: MIT
// geowho - show who is logged on and where they are connecting from
// main.cpp: command line and output
//
// Copyright (c) 2026 José Medeiros de Almeida <josemedeirosdealmeida@gmail.com>
// Source code and bug reports: https://github.com/zectorpt/geowho

#include "config.hpp"
#include "lookup.hpp"
#include "net.hpp"
#include "sessions.hpp"

#include <getopt.h>
#include <algorithm>
#include <cstdio>
#include <ctime>
#include <iostream>
#include <memory>

using namespace geowho;
using nlohmann::json;

namespace {

const char usage[] =
    "Usage: geowho [OPTION]... [IP]...\n"
    "Show who is logged on and where they are connecting from.\n"
    "With IP arguments, only locate those addresses.\n\n"
    "  -s, --sessions         show login sessions only\n"
    "  -S, --ssh              show established SSH connections only\n"
    "  -d, --database=FILES   use only these MaxMind DB files, without any web service\n"
    "  -p, --provider=LIST    geolocation providers, tried in order\n"
    "  -P, --port=LIST        local SSH ports (default: 22)\n"
    "  -n, --no-lookup        do not contact any provider\n"
    "  -j, --json             JSON output\n"
    "  -f, --file=FILE        read sessions from this utmp file\n"
    "  -c, --config=FILE      read an additional configuration file\n"
    "  -t, --timeout=SECONDS  time limit for each request (default: 5)\n"
    "      --no-cache         neither read nor write the cache\n"
    "  -l, --list-providers   list the configured providers\n"
    "  -v, --verbose          show requests and raw responses on stderr\n"
    "  -h, --help             display this help\n"
    "  -V, --version          display version information\n\n"
    "Exit status: 0 if OK, 1 if a lookup failed, 2 on any other error.\n"
    "See geowho(1), and geowho.conf(5) to add your own providers.\n\n"
    "Report bugs at <https://github.com/zectorpt/geowho/issues>\n"
    "or to <josemedeirosdealmeida@gmail.com>.\n";

std::string when(std::time_t t)
{
    std::tm tm{};
    char buf[32];
    if (!t || !localtime_r(&t, &tm) || !std::strftime(buf, sizeof buf, "%Y-%m-%d %H:%M", &tm))
        return "-";
    return buf;
}

// What the FROM column shows.
std::string origin(const Session &s)
{
    return !s.ip.empty() ? s.ip : s.host.empty() ? "-" : sanitize(s.host);
}

class Locator {
public:
    explicit Locator(Resolver *r) : r_(r) {}

    std::string text(const std::string &ip) const
    {
        if (ip.empty())
            return "local";
        if (!is_public_ip(ip))
            return "private";
        if (!r_)
            return "-";
        const auto l = r_->lookup(ip);
        return l ? l->text() : "?";
    }

    json object(const std::string &ip) const
    {
        const bool pub = !ip.empty() && is_public_ip(ip);
        const auto l = pub && r_ ? r_->lookup(ip) : std::nullopt;
        json j = {{"ip", ip.empty() ? json() : json(ip)}, {"public", pub}, {"location", nullptr}};
        if (l)
            j["location"] = {{"country", l->country}, {"region", l->region}, {"city", l->city},
                             {"isp", l->isp}, {"asn", l->asn}, {"provider", l->provider}};
        return j;
    }

private:
    Resolver *r_;
};

void list_providers(const Config &cfg)
{
    for (const auto &[name, p] : cfg.available) {
        const bool active =
            std::find(cfg.providers.begin(), cfg.providers.end(), name) != cfg.providers.end();
        std::string what = p.url;
        for (const auto &file : p.databases)
            what += (what.empty() ? "" : ", ") + file;
        std::printf("%c %-14s %s  [%s]\n", active ? '*' : ' ', name.c_str(),
                    what.empty() ? "(no database configured)" : what.c_str(), p.origin.c_str());
    }
}

int run(int argc, char **argv)
{
    enum { NO_CACHE = 256 };
    static const option longopts[] = {
        {"sessions", no_argument, nullptr, 's'},   {"ssh", no_argument, nullptr, 'S'},
        {"database", required_argument, nullptr, 'd'},
        {"provider", required_argument, nullptr, 'p'}, {"port", required_argument, nullptr, 'P'},
        {"no-lookup", no_argument, nullptr, 'n'},  {"json", no_argument, nullptr, 'j'},
        {"file", required_argument, nullptr, 'f'}, {"config", required_argument, nullptr, 'c'},
        {"timeout", required_argument, nullptr, 't'}, {"no-cache", no_argument, nullptr, NO_CACHE},
        {"list-providers", no_argument, nullptr, 'l'}, {"verbose", no_argument, nullptr, 'v'},
        {"help", no_argument, nullptr, 'h'},       {"version", no_argument, nullptr, 'V'},
        {nullptr, 0, nullptr, 0}};
    bool sessions = false, ssh = false, lookup = true, as_json = false, cache = true;
    bool list = false, verbose = false;
    std::string databases, providers, ports, file, config, timeout;
    for (int c; (c = getopt_long(argc, argv, "sSd:p:P:njf:c:t:lvhV", longopts, nullptr)) != -1;) {
        switch (c) {
        case 's': sessions = true; break;
        case 'S': ssh = true; break;
        case 'd': databases = optarg; break;
        case 'p': providers = optarg; break;
        case 'P': ports = optarg; break;
        case 'n': lookup = false; break;
        case 'j': as_json = true; break;
        case 'f': file = optarg; break;
        case 'c': config = optarg; break;
        case 't': timeout = optarg; break;
        case NO_CACHE: cache = false; break;
        case 'l': list = true; break;
        case 'v': verbose = true; break;
        case 'h': std::fputs(usage, stdout); return 0;
        case 'V':
            std::printf("geowho %s (local databases: %s, systemd-logind: %s)\n", GEOWHO_VERSION,
                        have_mmdb_support() ? "yes" : "no", have_logind_support() ? "yes" : "no");
            return 0;
        default: std::fputs("Try 'geowho --help'.\n", stderr); return 2;
        }
    }
    if (!sessions && !ssh)
        sessions = ssh = true;

    Config cfg = load_config(config);
    Provider &local = cfg.available["local"];
    if (!databases.empty()) {
        local.databases = split_list(databases);
        local.origin = "command line";
        cfg.providers = {"local"};
    }
    if (!providers.empty())
        cfg.providers = split_list(providers);
    choose_provider(cfg);
    if (providers.empty() && !local.databases.empty() &&
        std::find(cfg.providers.begin(), cfg.providers.end(), "local") == cfg.providers.end())
        std::fputs("geowho: warning: the configured database is not used, because 'provider' "
                   "does not include 'local'\n", stderr);
    if (!ports.empty())
        cfg.ssh_ports = parse_ports(ports);
    if (!timeout.empty())
        cfg.timeout = parse_number(timeout, 1, 300);
    if (!cache)
        cfg.cache_ttl = 0;
    for (const auto &p : cfg.providers) {
        const auto it = cfg.available.find(p);
        if (it == cfg.available.end())
            throw std::runtime_error("unknown provider '" + p + "' (see --list-providers)");
        if (it->second.url.empty() && it->second.databases.empty())
            throw std::runtime_error("provider '" + p + "' needs a database (see --database)");
    }
    if (list) {
        list_providers(cfg);
        return 0;
    }

    std::vector<std::string> ips;
    for (int i = optind; i < argc; ++i) {
        const auto ip = normalize_ip(argv[i]);
        if (!ip)
            throw std::runtime_error(std::string("not an IP address: '") + argv[i] + "'");
        ips.push_back(*ip);
    }

    std::unique_ptr<Resolver> resolver;
    if (lookup)
        resolver = std::make_unique<Resolver>(cfg, verbose);
    const Locator where(resolver.get());
    json out = json::object();

    if (!ips.empty()) {
        int width = 15;
        for (const auto &ip : ips)
            width = std::max(width, static_cast<int>(ip.size()));
        for (const auto &ip : ips) {
            if (as_json)
                out["addresses"].push_back(where.object(ip));
            else
                std::printf("%-*s  %s\n", width, ip.c_str(), where.text(ip).c_str());
        }
        sessions = ssh = false;
    }
    if (sessions) {
        const auto list_ = login_sessions(file);
        if (as_json) {
            out["sessions"] = json::array();
            for (const auto &s : list_) {
                json j = where.object(s.ip);
                j["user"] = sanitize(s.user);
                j["tty"] = sanitize(s.tty);
                j["host"] = sanitize(s.host);
                j["login"] = s.since ? json(static_cast<long long>(s.since)) : json();
                out["sessions"].push_back(j);
            }
        } else {
            int user = 8, tty = 8, from = 15; // wide enough for any IPv4 address
            for (const auto &s : list_) {
                user = std::max(user, static_cast<int>(sanitize(s.user).size()));
                tty = std::max(tty, static_cast<int>(sanitize(s.tty).size()));
                from = std::max(from, static_cast<int>(origin(s).size()));
            }
            std::printf("%-*s  %-*s  %-16s  %-*s  %s\n", user, "USER", tty, "TTY", "LOGIN", from,
                        "FROM", "LOCATION");
            for (const auto &s : list_) {
                // A remote host name without an address cannot be located.
                const bool name_only = s.ip.empty() && !s.host.empty() && s.host[0] != ':' &&
                                       s.host.find('.') != std::string::npos &&
                                       s.host.find('(') == std::string::npos;
                std::printf("%-*s  %-*s  %-16s  %-*s  %s\n", user, sanitize(s.user).c_str(), tty,
                            sanitize(s.tty).c_str(), when(s.since).c_str(), from,
                            origin(s).c_str(), name_only ? "?" : where.text(s.ip).c_str());
            }
        }
    }
    if (ssh) {
        const auto peers = ssh_peers(cfg.ssh_ports);
        if (as_json) {
            out["ssh"] = json::array();
            for (const auto &p : peers) {
                json j = where.object(p.ip);
                j["connections"] = p.count;
                out["ssh"].push_back(j);
            }
        } else {
            int width = 15;
            for (const auto &p : peers)
                width = std::max(width, static_cast<int>(p.ip.size()));
            std::printf("%s%-5s  %-*s  %s\n", sessions ? "\n" : "", "CONNS", width, "SSH PEER",
                        "LOCATION");
            for (const auto &p : peers)
                std::printf("%5u  %-*s  %s\n", p.count, width, p.ip.c_str(),
                            where.text(p.ip).c_str());
        }
    }
    if (as_json)
        std::cout << out.dump(2, ' ', false, json::error_handler_t::replace) << '\n';
    std::cout.flush();
    if (std::fflush(stdout) != 0 || std::ferror(stdout) || !std::cout)
        throw std::runtime_error("write error");
    return resolver && resolver->failed() ? 1 : 0;
}

} // namespace

int main(int argc, char **argv)
{
    try {
        return run(argc, argv);
    } catch (const std::exception &e) {
        std::fflush(stdout);
        std::fprintf(stderr, "geowho: %s\n", e.what());
        return 2;
    }
}
