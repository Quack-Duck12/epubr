#include "modpolicy.h"

#include <filesystem>
#include <fstream>
#include <sstream>

#include "hash.h"

namespace fs = std::filesystem;

namespace modpolicy {

const char* const MANIFEST_NAME = "epubr.manifest";

namespace {
const char* MANIFEST_HEAD = "epubr-modules";
const char* ACKS_HEAD = "epubr-module-acks 1";

bool isSha(const std::string& s) { return s.size() == 64 && s.find_first_not_of("0123456789abcdef") == std::string::npos; }
void chomp(std::string& s) { if (!s.empty() && s.back() == '\r') s.pop_back(); }

// Written beside the target and renamed over it, so a crash never leaves half a file.
bool replaceFile(const std::string& path, const std::string& text, std::string& err) {
    fs::path target = fs::u8path(path), tmp = fs::u8path(path + ".tmp");
    {
        std::ofstream o(tmp, std::ios::binary | std::ios::trunc);
        o << text;
        o.close();
        if (!o) { err = "cannot write " + path; return false; }
    }
    std::error_code ec;
    fs::rename(tmp, target, ec);
    if (ec) { err = "cannot replace " + path + ": " + ec.message(); fs::remove(tmp, ec); return false; }
    return true;
}
}  // namespace

std::string fileSha256(const std::string& path) {
    std::ifstream in(fs::u8path(path), std::ios::binary);
    if (!in) return "";
    std::ostringstream all;
    all << in.rdbuf();
    if (in.bad()) return "";
    return hashing::hex(hashing::sha256(all.str()));
}

Manifest loadManifest(const std::string& dir) {
    Manifest m;
    std::ifstream in(fs::u8path(dir) / MANIFEST_NAME);
    std::string line, head, fmt;
    if (!std::getline(in, line)) return m;
    chomp(line);
    std::istringstream h(line);
    if (!(h >> head >> fmt >> m.version) || head != MANIFEST_HEAD || fmt != "1") return Manifest();
    while (std::getline(in, line)) {
        chomp(line);
        if (line.empty()) continue;
        size_t sp = line.find(' ');
        std::string sha = line.substr(0, sp);
        if (sp == std::string::npos || !isSha(sha)) return Manifest();   // a damaged record records nothing
        m.files[line.substr(sp + 1)] = sha;
    }
    m.present = true;
    return m;
}

bool writeManifest(const std::string& dir, const std::vector<std::string>& files, const std::string& version, std::string& err) {
    std::string text = std::string(MANIFEST_HEAD) + " 1 " + version + "\n";
    std::error_code ec;
    for (auto& f : files) {
        fs::path p = fs::u8path(dir) / fs::u8path(f);
        if (!fs::is_regular_file(p, ec)) continue;
        std::string sha = fileSha256(p.u8string());
        if (sha.empty()) { err = "cannot read " + p.u8string(); return false; }
        text += sha + " " + f + "\n";
    }
    return replaceFile((fs::u8path(dir) / MANIFEST_NAME).u8string(), text, err);
}

bool updateManifest(const std::string& dir, const std::vector<std::string>& files, const std::string& version, std::string& err) {
    Manifest m = loadManifest(dir);
    if (!m.present || m.version != version) m.files.clear();
    std::error_code ec;
    for (auto& f : files) {
        fs::path p = fs::u8path(dir) / fs::u8path(f);
        m.files.erase(f);
        if (!fs::is_regular_file(p, ec)) continue;
        std::string sha = fileSha256(p.u8string());
        if (sha.empty()) { err = "cannot read " + p.u8string(); return false; }
        m.files[f] = sha;
    }
    std::string text = std::string(MANIFEST_HEAD) + " 1 " + version + "\n";
    for (auto& e : m.files) text += e.second + " " + e.first + "\n";
    return replaceFile((fs::u8path(dir) / MANIFEST_NAME).u8string(), text, err);
}

Trust classify(const Manifest& m, const std::string& file, const std::string& sha, const std::string& appVersion) {
    if (!m.present) return Trust::External;
    auto it = m.files.find(file);
    if (it == m.files.end()) return Trust::External;
    if (sha.empty() || it->second != sha) return Trust::Modified;
    return m.version == appVersion ? Trust::Shipped : Trust::OtherVersion;
}

const char* label(Trust t) {
    switch (t) {
        case Trust::Shipped: return "shipped";
        case Trust::OtherVersion: return "other version";
        case Trust::Modified: return "modified";
        default: return "external";
    }
}
const char* reason(Trust t) {
    switch (t) {
        case Trust::OtherVersion: return "It was installed by a different version of epubr.";
        case Trust::Modified: return "The file has changed since epubr was installed or built.";
        case Trust::External: return "It is not part of this epubr installation.";
        default: return "";
    }
}

bool Acks::has(const std::string& name, const std::string& sha) const { return !damaged && !sha.empty() && entries.count({name, sha}) > 0; }
void Acks::add(const std::string& name, const std::string& sha) {
    if (sha.empty()) return;
    forget(name);
    entries.insert({name, sha});
}
void Acks::forget(const std::string& name) {
    for (auto it = entries.begin(); it != entries.end();) it = it->first == name ? entries.erase(it) : std::next(it);
}

Acks loadAcks(const std::string& file) {
    Acks a;
    std::ifstream in(fs::u8path(file));
    std::string line;
    if (!in) return a;
    if (!std::getline(in, line)) { a.damaged = true; return a; }
    chomp(line);
    if (line != ACKS_HEAD) { a.damaged = true; return a; }
    while (std::getline(in, line)) {
        chomp(line);
        if (line.empty()) continue;
        std::istringstream s(line);
        std::string name, sha;
        if (!(s >> name >> sha) || !isSha(sha)) { a.damaged = true; a.entries.clear(); return a; }
        a.entries.insert({name, sha});
    }
    return a;
}

bool saveAcks(const std::string& file, const Acks& a, std::string& err) {
    std::error_code ec;
    fs::create_directories(fs::u8path(file).parent_path(), ec);
    std::string text = std::string(ACKS_HEAD) + "\n";
    for (auto& e : a.entries) text += e.first + " " + e.second + "\n";
    return replaceFile(file, text, err);
}

Order resolve(const std::vector<Node>& nodes) {
    Order r;
    std::map<std::string, const Node*> by;
    for (auto& n : nodes) by.emplace(n.name, &n);
    auto inRange = [](const Dep& d, uint32_t v) { return (!d.min || v >= d.min) && (!d.max || v <= d.max); };
    std::set<std::string> done;
    // Repeatedly take the first module whose dependencies are all settled.
    for (bool progress = true; progress;) {
        progress = false;
        for (auto& n : nodes) {
            if (done.count(n.name) || r.rejected.count(n.name)) continue;
            std::string why;
            bool wait = false;
            for (auto& d : n.deps) {
                auto it = by.find(d.name);
                bool usable = it != by.end() && inRange(d, it->second->version) && !r.rejected.count(d.name);
                if (!usable) {
                    if (d.optional) continue;
                    if (it == by.end()) why = "it requires module \"" + d.name + "\", which is not available";
                    else if (r.rejected.count(d.name)) why = "it requires module \"" + d.name + "\", which cannot be used";
                    else why = "it requires another version of module \"" + d.name + "\" (found " + std::to_string(it->second->version) + ")";
                    break;
                }
                if (!done.count(d.name)) wait = true;
            }
            if (!why.empty()) { r.rejected[n.name] = why; progress = true; }
            else if (!wait) { done.insert(n.name); r.order.push_back(n.name); progress = true; break; }
        }
    }
    for (auto& n : nodes)
        if (!done.count(n.name) && !r.rejected.count(n.name)) r.rejected[n.name] = "its dependencies form a cycle, or depend on one";
    return r;
}
}  // namespace modpolicy
