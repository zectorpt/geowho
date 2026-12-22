// SPDX-License-Identifier: MIT
// geowho - show who is logged on and where they are connecting from
// sessions.cpp: login sessions from utmp or systemd-logind
//
// Copyright (c) 2026 José Medeiros de Almeida <josemedeirosdealmeida@gmail.com>
// Source code and bug reports: https://github.com/zectorpt/geowho

#include "sessions.hpp"
#include "net.hpp"

#include <arpa/inet.h>
#include <pwd.h>
#include <utmpx.h>
#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <stdexcept>
#include <unistd.h>

#ifdef HAVE_SYSTEMD
#include <systemd/sd-daemon.h>
#include <systemd/sd-login.h>
#endif

namespace fs = std::filesystem;

namespace geowho {

namespace {

// utmp fields are not necessarily NUL-terminated.
template <size_t N> std::string field(const char (&f)[N]) { return {f, strnlen(f, N)}; }

// "192.0.2.1 via mosh [42]" -> "192.0.2.1"
std::string host_ip(const std::string &host)
{
    return normalize_ip(host.substr(0, host.find(' '))).value_or("");
}

// False if nothing maintains the file: at the very least, every boot is recorded.
bool from_utmp(const std::string &file, std::vector<Session> &out)
{
    if (!file.empty()) {
        if (access(file.c_str(), R_OK) != 0)
            throw std::runtime_error(file + ": " + std::strerror(errno));
        utmpxname(file.c_str());
    }
    bool any = false;
    setutxent();
    while (const utmpx *u = getutxent()) {
        any = any || u->ut_type != EMPTY;
        if (u->ut_type != USER_PROCESS)
            continue;
        // Like who(1), skip records left behind by processes that are gone.
        if (file.empty() && u->ut_pid > 0 && kill(u->ut_pid, 0) != 0 && errno == ESRCH)
            continue;
        Session s;
        s.user = field(u->ut_user);
        s.tty = field(u->ut_line);
        s.host = field(u->ut_host);
        s.since = u->ut_tv.tv_sec;
        s.ip = host_ip(s.host);
        // sshd with UseDNS stores a name in ut_host but still the address here.
        const auto *a = u->ut_addr_v6;
        if (s.ip.empty() && !s.host.empty() && (a[0] || a[1] || a[2] || a[3])) {
            char buf[INET6_ADDRSTRLEN];
            const bool v4 = !(a[1] || a[2] || a[3]);
            if (inet_ntop(v4 ? AF_INET : AF_INET6, a, buf, sizeof buf))
                s.ip = normalize_ip(buf).value_or("");
        }
        out.push_back(std::move(s));
    }
    endutxent();
    return any;
}

#ifdef HAVE_SYSTEMD
std::string take(char *p)
{
    std::string s = p ? p : "";
    std::free(p);
    return s;
}

template <typename F> std::string query(F f, const char *id)
{
    char *p = nullptr;
    return f(id, &p) >= 0 ? take(p) : std::string();
}

// sshd opens its session before allocating a terminal, so logind may not know
// it. Take the pseudo-terminal of the oldest process of each session.
std::map<std::string, std::string> session_ptys()
{
    std::map<std::string, std::pair<unsigned long long, std::string>> oldest;
    std::error_code ec;
    for (fs::directory_iterator it("/proc", ec), end; !ec && it != end; it.increment(ec)) {
        const pid_t pid = std::atoi(it->path().filename().c_str());
        if (pid <= 0)
            continue;
        std::ifstream in(it->path() / "stat");
        const std::string stat((std::istreambuf_iterator<char>(in)), {});
        const auto paren = stat.rfind(')'); // the command name may contain anything
        int tty = 0;
        unsigned long long start = 0;
        if (paren == std::string::npos ||
            std::sscanf(stat.c_str() + paren + 1,
                        " %*c %*d %*d %*d %d %*d %*u %*u %*u %*u %*u %*u %*u %*d %*d %*d %*d %*d"
                        " %*d %llu", &tty, &start) != 2 ||
            ((tty >> 8) & 0xfff) != 136) // major number of Unix 98 pseudo-terminals
            continue;
        char *id = nullptr;
        if (sd_pid_get_session(pid, &id) < 0)
            continue;
        const auto [entry, added] = oldest.try_emplace(take(id));
        if (added || start < entry->second.first)
            entry->second = {start, "pts/" + std::to_string((tty & 0xff) | ((tty >> 12) & 0xfff00))};
    }
    std::map<std::string, std::string> out;
    for (const auto &[id, v] : oldest)
        out[id] = v.second;
    return out;
}

std::vector<Session> from_logind()
{
    std::vector<Session> out;
    char **ids = nullptr;
    if (sd_booted() <= 0 || sd_get_sessions(&ids) < 0)
        return out;
    const auto ptys = session_ptys();
    for (char **p = ids; p && *p; ++p) {
        const std::string id = take(*p);
        // Skip service managers, greeters, lock screens and dying sessions.
        if (query(sd_session_get_class, id.c_str()).rfind("user", 0) != 0 ||
            query(sd_session_get_state, id.c_str()) == "closing")
            continue;
        Session s;
        uid_t uid;
        if (sd_session_get_uid(id.c_str(), &uid) >= 0) {
            const passwd *pw = getpwuid(uid);
            s.user = pw ? pw->pw_name : std::to_string(uid);
        }
        s.tty = query(sd_session_get_tty, id.c_str());
        if (const auto pty = ptys.find(id); s.tty.empty() && pty != ptys.end())
            s.tty = pty->second;
        if (s.tty.empty()) // no terminal at all, such as scp
            s.tty = query(sd_session_get_service, id.c_str());
        s.host = query(sd_session_get_remote_host, id.c_str());
        s.ip = host_ip(s.host);
#if LIBSYSTEMD_VERSION >= 254
        uint64_t usec;
        if (sd_session_get_start_time(id.c_str(), &usec) >= 0)
            s.since = static_cast<std::time_t>(usec / 1000000);
#endif
        out.push_back(std::move(s));
    }
    std::free(ids);
    return out;
}
#endif

} // namespace

bool have_logind_support()
{
#ifdef HAVE_SYSTEMD
    return true;
#else
    return false;
#endif
}

std::vector<Session> login_sessions(const std::string &utmp_file)
{
    std::vector<Session> v;
    const bool maintained = from_utmp(utmp_file, v);
#ifdef HAVE_SYSTEMD
    if (!maintained && utmp_file.empty())
        v = from_logind();
#else
    (void)maintained;
#endif
    std::stable_sort(v.begin(), v.end(),
                     [](const Session &a, const Session &b) { return a.since < b.since; });
    return v;
}

} // namespace geowho
