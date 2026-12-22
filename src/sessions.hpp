// SPDX-License-Identifier: MIT
// geowho - show who is logged on and where they are connecting from
// sessions.hpp: login sessions from utmp or systemd-logind
//
// Copyright (c) 2026 José Medeiros de Almeida <josemedeirosdealmeida@gmail.com>
// Source code and bug reports: https://github.com/zectorpt/geowho

#pragma once
#include <ctime>
#include <string>
#include <vector>

namespace geowho {

struct Session {
    std::string user, tty, host;
    std::string ip; // empty when the session has no usable remote address
    std::time_t since = 0;
};

// From `utmp_file` if given. Otherwise from utmp where the system still has one,
// as who(1) does, and from systemd-logind where it does not. Sorted by login time.
std::vector<Session> login_sessions(const std::string &utmp_file);

bool have_logind_support();

} // namespace geowho
