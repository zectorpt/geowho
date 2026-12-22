// SPDX-License-Identifier: MIT
// geowho - show who is logged on and where they are connecting from
// net.cpp: IP addresses and established SSH connections
//
// Copyright (c) 2026 José Medeiros de Almeida <josemedeirosdealmeida@gmail.com>
// Source code and bug reports: https://github.com/zectorpt/geowho

#include "net.hpp"

#include <arpa/inet.h>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace geowho {

namespace {

std::string from_bytes(int family, const void *bytes)
{
    char buf[INET6_ADDRSTRLEN];
    if (family == AF_INET6) {
        const auto *b = static_cast<const unsigned char *>(bytes);
        static const unsigned char mapped[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};
        if (std::memcmp(b, mapped, sizeof mapped) == 0)
            return from_bytes(AF_INET, b + 12);
    }
    return inet_ntop(family, bytes, buf, sizeof buf) ? buf : "";
}

bool in4(uint32_t a, uint32_t net, int bits)
{
    return (a >> (32 - bits)) == (net >> (32 - bits));
}

} // namespace

std::optional<std::string> normalize_ip(const std::string &text)
{
    std::string s = text.substr(0, text.find('%'));
    if (s.size() > 2 && s.front() == '[' && s.back() == ']')
        s = s.substr(1, s.size() - 2);
    unsigned char buf[16];
    if (inet_pton(AF_INET, s.c_str(), buf) == 1)
        return from_bytes(AF_INET, buf);
    if (inet_pton(AF_INET6, s.c_str(), buf) == 1)
        return from_bytes(AF_INET6, buf);
    return std::nullopt;
}

bool is_public_ip(const std::string &ip)
{
    in_addr v4;
    if (inet_pton(AF_INET, ip.c_str(), &v4) == 1) {
        const uint32_t a = ntohl(v4.s_addr);
        static const struct { uint32_t net; int bits; } special[] = {
            {0x00000000, 8},  {0x0a000000, 8},  {0x64400000, 10}, {0x7f000000, 8},
            {0xa9fe0000, 16}, {0xac100000, 12}, {0xc0000000, 24}, {0xc0000200, 24},
            {0xc0a80000, 16}, {0xc6120000, 15}, {0xc6336400, 24}, {0xcb007100, 24},
            {0xe0000000, 3},  // multicast + reserved
        };
        return std::none_of(std::begin(special), std::end(special),
                            [a](const auto &r) { return in4(a, r.net, r.bits); });
    }
    in6_addr v6;
    if (inet_pton(AF_INET6, ip.c_str(), &v6) == 1) {
        const unsigned char *b = v6.s6_addr;
        if ((b[0] & 0xe0) != 0x20) // only 2000::/3 is global unicast
            return false;
        return !(b[0] == 0x20 && b[1] == 0x01 && b[2] == 0x0d && b[3] == 0xb8);
    }
    return false;
}

void parse_proc_tcp(std::istream &in, bool v6, const std::set<uint16_t> &ports,
                    std::vector<Peer> &out)
{
    std::string line;
    std::getline(in, line); // header
    while (std::getline(in, line)) {
        std::istringstream ls(line);
        std::string slot, local, remote, state;
        if (!(ls >> slot >> local >> remote >> state) || state != "01") // ESTABLISHED
            continue;
        const auto lc = local.find(':');
        const size_t digits = v6 ? 32 : 8;
        if (lc != digits || remote.find(':') != digits)
            continue;
        unsigned port = 0;
        if (std::sscanf(local.c_str() + lc + 1, "%4x", &port) != 1 ||
            !ports.count(static_cast<uint16_t>(port)))
            continue;
        // The kernel prints each 32-bit word in host byte order.
        uint32_t words[4] = {};
        bool ok = true;
        for (size_t i = 0; i < digits / 8; ++i) {
            unsigned w = 0;
            ok = ok && std::sscanf(remote.c_str() + i * 8, "%8x", &w) == 1;
            words[i] = w;
        }
        if (!ok)
            continue;
        const std::string ip = from_bytes(v6 ? AF_INET6 : AF_INET, words);
        auto it = std::find_if(out.begin(), out.end(), [&](const Peer &p) { return p.ip == ip; });
        if (it == out.end())
            out.push_back({ip, 1});
        else
            ++it->count;
    }
}

std::vector<Peer> ssh_peers(const std::set<uint16_t> &ports)
{
    std::vector<Peer> peers;
    std::ifstream t4("/proc/net/tcp"), t6("/proc/net/tcp6");
    if (!t4 && !t6)
        throw std::runtime_error("cannot read /proc/net/tcp");
    if (t4)
        parse_proc_tcp(t4, false, ports, peers);
    if (t6)
        parse_proc_tcp(t6, true, ports, peers);
    std::sort(peers.begin(), peers.end(), [](const Peer &a, const Peer &b) {
        return a.count != b.count ? a.count > b.count : a.ip < b.ip;
    });
    return peers;
}

} // namespace geowho
