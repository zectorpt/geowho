// SPDX-License-Identifier: MIT
// geowho - show who is logged on and where they are connecting from
// net.hpp: IP addresses and established SSH connections
//
// Copyright (c) 2026 José Medeiros de Almeida <josemedeirosdealmeida@gmail.com>
// Source code and bug reports: https://github.com/zectorpt/geowho

#pragma once
#include <cstdint>
#include <istream>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace geowho {

// Canonical textual form of an IPv4/IPv6 address. IPv4-mapped IPv6 addresses
// become plain IPv4 and zone identifiers (%eth0) are dropped. Empty optional
// if the text is not an address: nothing unvalidated ever reaches a URL.
std::optional<std::string> normalize_ip(const std::string &text);

// Globally routable? (private, loopback, link-local, CGNAT, documentation,
// multicast and reserved ranges are not, and are never sent to an API.)
bool is_public_ip(const std::string &ip);

struct Peer {
    std::string ip;
    unsigned count = 0;
};

// Parse /proc/net/tcp or tcp6 and add the remote address of each ESTABLISHED
// connection whose local port is in `ports`.
void parse_proc_tcp(std::istream &in, bool v6, const std::set<uint16_t> &ports,
                    std::vector<Peer> &out);

// Both tables of the current network namespace. Throws if neither is readable.
std::vector<Peer> ssh_peers(const std::set<uint16_t> &ports);

} // namespace geowho
