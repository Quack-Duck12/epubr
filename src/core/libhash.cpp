#include "libhash.h"

namespace libhash {

Verdict classify(std::vector<Recent>& lib, const std::string& path, const std::string& hash,
                 const std::function<bool(const std::string&)>& fileExists,
                 const std::function<std::string(const std::string&)>& key) {
    Verdict v;
    std::string k = key(path);
    for (auto& e : lib) if (key(e.path) == k) { v.kind = Kind::SamePath; v.match = &e; return v; }
    if (hash.size() != 32) return v;   // no usable hash: cannot be matched, so it is a new book

    Recent* gone = nullptr;
    Recent* present = nullptr;
    for (auto& e : lib) {
        if (e.hash != hash) continue;
        if (!fileExists(e.path)) { if (!gone || e.last > gone->last) gone = &e; }
        else if (!present) present = &e;
    }
    if (gone) { v.kind = Kind::Relocated; v.match = gone; }
    else if (present) { v.kind = Kind::Duplicate; v.match = present; }
    return v;
}

void relocate(Recent& e, const std::string& newPath, long long size, long long mtime, std::vector<Mark>* marks) {
    if (marks) for (auto& m : *marks) if (m.path == e.path) m.path = newPath;
    e.path = newPath;
    e.pkey.clear();
    e.miss = 0;
    e.fsize = size;
    e.fmtime = mtime;
}

HashChange applyHash(Recent& e, const std::string& digest, long long size, long long mtime) {
    HashChange c = e.hash.empty() ? HashChange::First : (e.hash == digest ? HashChange::Unchanged : HashChange::Changed);
    e.hash = digest;
    e.fsize = size;
    e.fmtime = mtime;
    return c;
}

bool needsHash(const Recent& e, long long size, long long mtime) {
    return e.hash.size() != 32 || e.fsize != size || e.fmtime != mtime;
}

}  // namespace libhash
