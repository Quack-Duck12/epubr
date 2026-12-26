// Decisions about modules that need no operating-system code: the installation record, the list of acknowledged
// modules and the dependency order. Usable before the platform module is loaded.
#pragma once
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace modpolicy {

// ---- installation record: <folder>/epubr.manifest, written by the build and the release scripts ----
extern const char* const MANIFEST_NAME;
struct Manifest {
    bool present = false;
    std::string version;                          // the application version that wrote it
    std::map<std::string, std::string> files;     // file name -> SHA-256 (hex)
};
Manifest loadManifest(const std::string& dir);
// Records the named files of dir; names that are not there are left out.
bool writeManifest(const std::string& dir, const std::vector<std::string>& files, const std::string& version, std::string& err);
// Records (or, for a file that is gone, forgets) only the named files and keeps the other entries as they are.
// Entries written by another version are dropped.
bool updateManifest(const std::string& dir, const std::vector<std::string>& files, const std::string& version, std::string& err);
std::string fileSha256(const std::string& path);  // hex, "" if the file cannot be read

enum class Trust { Shipped, OtherVersion, Modified, External };
Trust classify(const Manifest& m, const std::string& file, const std::string& sha, const std::string& appVersion);
const char* label(Trust t);
const char* reason(Trust t);

// ---- modules the user asked not to be warned about again: one "name sha256" line each ----
struct Acks {
    std::set<std::pair<std::string, std::string>> entries;
    bool damaged = false;                         // then nothing counts as acknowledged
    bool has(const std::string& name, const std::string& sha) const;
    void add(const std::string& name, const std::string& sha);
    void forget(const std::string& name);
};
Acks loadAcks(const std::string& file);
bool saveAcks(const std::string& file, const Acks& a, std::string& err);

// ---- dependency order ----
struct Dep { std::string name; bool optional = false; uint32_t min = 0, max = 0; };   // 0 = no limit
struct Node { std::string name; uint32_t version = 0; std::vector<Dep> deps; };
struct Order {
    std::vector<std::string> order;               // every module after the ones it needs
    std::map<std::string, std::string> rejected;  // name -> why
};
// Keeps the given order where dependencies allow it.
Order resolve(const std::vector<Node>& nodes);
}  // namespace modpolicy
