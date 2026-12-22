// SPDX-License-Identifier: MIT
// geowho - show who is logged on and where they are connecting from
// mmdb.cpp: local MaxMind DB files
//
// Copyright (c) 2026 José Medeiros de Almeida <josemedeirosdealmeida@gmail.com>
// Source code and bug reports: https://github.com/zectorpt/geowho

#include "mmdb.hpp"
#include "config.hpp"
#include "lookup.hpp"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <stdexcept>
#include <unistd.h>

#ifdef HAVE_MMDB
#include <maxminddb.h>
#include <netdb.h>
#endif

namespace geowho {

#ifdef HAVE_MMDB

namespace {

std::string to_text(const MMDB_entry_data_s &d)
{
    switch (d.type) {
    case MMDB_DATA_TYPE_UTF8_STRING: return {d.utf8_string, d.data_size};
    case MMDB_DATA_TYPE_UINT16: return std::to_string(d.uint16);
    case MMDB_DATA_TYPE_UINT32: return std::to_string(d.uint32);
    case MMDB_DATA_TYPE_INT32: return std::to_string(d.int32);
    case MMDB_DATA_TYPE_UINT64: return std::to_string(d.uint64);
    case MMDB_DATA_TYPE_BOOLEAN: return d.boolean ? "true" : "false";
    default: return "";
    }
}

std::string value_at(MMDB_entry_s entry, const std::string &path)
{
    const auto parts = split_list(path, '.');
    std::vector<const char *> keys;
    for (const auto &p : parts)
        keys.push_back(p.c_str());
    keys.push_back(nullptr);
    MMDB_entry_data_s d;
    if (MMDB_aget_value(&entry, &d, keys.data()) != MMDB_SUCCESS || !d.has_data)
        return "";
    return to_text(d);
}

} // namespace

struct LocalDatabase::File {
    std::string path;
    MMDB_s db{};
    bool open = false;
    ~File()
    {
        if (open)
            MMDB_close(&db);
    }
};

bool have_mmdb_support() { return true; }

LocalDatabase::LocalDatabase(const std::vector<std::string> &files, bool verbose)
{
    for (const auto &path : files) {
        auto f = std::make_unique<File>();
        f->path = path;
        if (access(path.c_str(), R_OK) != 0)
            throw std::runtime_error(path + ": " + std::strerror(errno));
        if (const int rc = MMDB_open(path.c_str(), MMDB_MODE_MMAP, &f->db); rc != MMDB_SUCCESS)
            throw std::runtime_error(path + ": " + MMDB_strerror(rc));
        f->open = true;
        if (verbose) {
            const auto built = static_cast<std::time_t>(f->db.metadata.build_epoch);
            std::tm tm{};
            char date[32] = "?";
            if (gmtime_r(&built, &tm))
                std::strftime(date, sizeof date, "%Y-%m-%d", &tm);
            std::fprintf(stderr, "geowho: %s: %s, built %s\n", path.c_str(),
                         sanitize(f->db.metadata.database_type).c_str(), date);
        }
        files_.push_back(std::move(f));
    }
}

LocalDatabase::~LocalDatabase() = default;

LocalDatabase::Reader LocalDatabase::find(const std::string &ip) const
{
    std::vector<MMDB_entry_s> entries;
    for (const auto &f : files_) {
        int gai = 0, rc = MMDB_SUCCESS;
        const auto r = MMDB_lookup_string(&f->db, ip.c_str(), &gai, &rc);
        if (rc == MMDB_IPV6_LOOKUP_IN_IPV4_DATABASE_ERROR)
            continue;
        if (gai != 0 || rc != MMDB_SUCCESS)
            throw std::runtime_error(f->path + ": " + (gai ? gai_strerror(gai) : MMDB_strerror(rc)));
        if (r.found_entry)
            entries.push_back(r.entry);
    }
    if (entries.empty())
        return nullptr;
    return [entries](const std::string &path) {
        for (const auto &e : entries)
            if (std::string v = value_at(e, path); !v.empty())
                return v;
        return std::string();
    };
}

#else // !HAVE_MMDB

struct LocalDatabase::File {};

bool have_mmdb_support() { return false; }

LocalDatabase::LocalDatabase(const std::vector<std::string> &, bool)
{
    throw std::runtime_error("this geowho was built without support for local databases");
}

LocalDatabase::~LocalDatabase() = default;

LocalDatabase::Reader LocalDatabase::find(const std::string &) const { return nullptr; }

#endif

} // namespace geowho
