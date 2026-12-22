// SPDX-License-Identifier: MIT
// geowho - show who is logged on and where they are connecting from
// mmdb.hpp: local MaxMind DB files
//
// Copyright (c) 2026 José Medeiros de Almeida <josemedeirosdealmeida@gmail.com>
// Source code and bug reports: https://github.com/zectorpt/geowho

#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace geowho {

bool have_mmdb_support();

// One or more MaxMind DB files that complement each other, such as a city and
// an ASN database. Nothing here uses the network.
class LocalDatabase {
public:
    // Throws std::runtime_error if a file cannot be opened. `verbose` reports the
    // type and date of each one on stderr.
    LocalDatabase(const std::vector<std::string> &files, bool verbose);
    ~LocalDatabase();
    LocalDatabase(const LocalDatabase &) = delete;
    LocalDatabase &operator=(const LocalDatabase &) = delete;

    using Reader = std::function<std::string(const std::string &path)>;
    // Reads the values stored for an address by dotted path ("city.names.en").
    // Empty if no file has the address.
    Reader find(const std::string &ip) const;

private:
    struct File;
    std::vector<std::unique_ptr<File>> files_;
};

} // namespace geowho
