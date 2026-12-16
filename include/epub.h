// EPUB container: zip access, OPF spine, table of contents.
#pragma once
#include <cstdio>
#include <string>
#include <unordered_map>
#include <vector>
#include "miniz.h"

struct TocEntry {
    std::string label;
    int spine;          // index into Epub::spine
    std::string frag;   // anchor inside the chapter, may be empty
    int level;
};

struct Epub {
    std::string detail;                 // extra diagnostics when load() fails (for the log)
    std::vector<std::string> authors;   // every dc:creator, in order
    std::string title, author, publisher, language, coverPath, series;   // author: the authors joined with ", "
    float seriesNo = 0;                 // position in series, 0 if unknown
    std::vector<std::string> spine;     // zip paths in reading order
    std::vector<double> sizes;    // uncompressed bytes per spine item
    std::vector<double> csizes;   // the same chapters' sizes inside the zip (compressed), for layout-independent page counts
    std::vector<TocEntry> toc;
    std::vector<std::string> fontFiles; // font resources the package manifest declares (zip paths)

    Epub() = default;
    Epub(const Epub&) = delete;
    Epub& operator=(const Epub&) = delete;
    ~Epub();

    bool load(const char* path, std::string& err, bool metaOnly = false);  // metaOnly: metadata, cover, chapter list and sizes; no table of contents
    bool read(const std::string& name, std::string& out);
    // A font file of the book. Fonts that META-INF/encryption.xml lists as obfuscated (IDPF or Adobe font
    // mangling) are restored to the real font; the archive itself is never modified. err says why it failed.
    bool readFont(const std::string& path, std::string& out, std::string& err);
    // The manifest font a stylesheet's url() means: the exact path, or the same path in another letter case, or the
    // only font with that file name. Empty if there is none.
    std::string findFont(const std::string& path) const;

private:
    mz_zip_archive zip_{};
    FILE* fp_ = nullptr;
    bool open_ = false;
    void parseNcx(const std::string& path, const std::vector<std::string>& idx);
    void parseNav(const std::string& path);
    int spineIndex(const std::string& path) const;
    void parseEncryption();
    std::string encKey(const std::string& path) const;
    std::unordered_map<std::string, std::string> encUri_;           // zip path -> the EncryptionMethod Algorithm URI
    std::unordered_map<std::string, int> enc_;                       // zip path -> 1 IDPF font mangling, 2 Adobe, 3 anything else (DRM)
    std::vector<std::pair<std::string, std::string>> idents_;        // dc:identifier (id attribute, text), in document order
    std::string uniqueId_;                                           // package@unique-identifier
};

std::string resolvePath(const std::string& dir, const std::string& href);  // decoded, fragment stripped
std::string fragOf(const std::string& href);                                // decoded #fragment, "" if none
