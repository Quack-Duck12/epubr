#include "epub.h"
#include <cstring>
#include <unordered_map>
#include "xml.h"
#ifdef _WIN32
#include <windows.h>
#endif

static FILE* fopenUtf8(const char* path) {
#ifdef _WIN32
    int n = MultiByteToWideChar(CP_UTF8, 0, path, -1, nullptr, 0);
    if (n <= 0) return nullptr;
    std::wstring w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, path, -1, &w[0], n);
    return _wfopen(w.c_str(), L"rb");
#else
    return fopen(path, "rb");
#endif
}

static std::string dirOf(const std::string& p) {
    size_t s = p.rfind('/');
    return s == std::string::npos ? "" : p.substr(0, s);
}

static std::string urlDecode(const std::string& s) {
    std::string o;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size() + 0 && isxdigit((unsigned char)s[i + 1]) && isxdigit((unsigned char)s[i + 2])) {
            o += (char)strtol(s.substr(i + 1, 2).c_str(), nullptr, 16);
            i += 2;
        } else o += s[i];
    }
    return o;
}

std::string resolvePath(const std::string& dir, const std::string& href) {
    std::string h = href;
    size_t q = h.find_first_of("#?");
    if (q != std::string::npos) h.erase(q);
    h = urlDecode(h);
    std::string full = (!h.empty() && h[0] == '/') ? h.substr(1) : (dir.empty() ? h : dir + "/" + h);
    std::vector<std::string> parts;
    size_t i = 0;
    while (i <= full.size()) {
        size_t j = full.find('/', i);
        if (j == std::string::npos) j = full.size();
        std::string seg = full.substr(i, j - i);
        if (seg == "..") { if (!parts.empty()) parts.pop_back(); }
        else if (!seg.empty() && seg != ".") parts.push_back(seg);
        i = j + 1;
    }
    std::string out;
    for (size_t k = 0; k < parts.size(); ++k) { if (k) out += '/'; out += parts[k]; }
    return out;
}

static std::string fragOf(const std::string& href) {
    size_t h = href.find('#');
    return h == std::string::npos ? "" : urlDecode(href.substr(h + 1));
}

static std::string squash(const std::string& s) {
    std::string o;
    bool sp = false;
    for (char c : s) {
        if (c == ' ' || c == '\n' || c == '\t' || c == '\r') { sp = !o.empty(); continue; }
        if (sp) { o += ' '; sp = false; }
        o += c;
    }
    return o;
}

Epub::~Epub() {
    if (open_) mz_zip_reader_end(&zip_);
    if (fp_) fclose(fp_);
}

bool Epub::read(const std::string& name, std::string& out) {
    size_t n = 0;
    void* p = mz_zip_reader_extract_file_to_heap(&zip_, name.c_str(), &n, 0);
    if (!p) return false;
    out.assign((const char*)p, n);
    mz_free(p);
    return true;
}

int Epub::spineIndex(const std::string& path) const {
    for (size_t i = 0; i < spine.size(); ++i) if (spine[i] == path) return (int)i;
    return -1;
}

bool Epub::load(const char* path, std::string& err, bool metaOnly) {
    fp_ = fopenUtf8(path);
    if (!fp_) { err = "Cannot open file"; return false; }
    memset(&zip_, 0, sizeof zip_);
    if (!mz_zip_reader_init_cfile(&zip_, fp_, 0, 0)) { err = "Not a valid EPUB (zip) file"; return false; }
    open_ = true;

    std::string cont;
    if (!read("META-INF/container.xml", cont)) { err = "Missing META-INF/container.xml"; return false; }
    std::string opfPath;
    {
        Lexer lx(cont); Tok t;
        while (lx.next(t))
            if (t.type == Tok::OPEN && t.name == "rootfile") {
                if (auto* a = t.get("full-path")) { opfPath = *a; break; }
            }
    }
    if (opfPath.empty()) { err = "No package document"; return false; }
    std::string opfDir = dirOf(opfPath), opf;
    if (!read(opfPath, opf)) { err = "Cannot read package document"; return false; }

    struct Item { std::string href, props; };
    std::unordered_map<std::string, Item> manifest;
    std::vector<std::string> ids;
    std::string tocId, navPath;
    {
        Lexer lx(opf); Tok t;
        bool inMeta = false, inTitle = false;
        std::string* fld = nullptr;
        std::string coverId, collId, posText;
        std::string* posFld = nullptr;
        while (lx.next(t)) {
            if (t.type == Tok::OPEN) {
                if (t.name == "metadata") inMeta = true;
                else if (t.name == "title" && inMeta && title.empty()) inTitle = true;
                else if (inMeta && t.name == "creator" && author.empty()) fld = &author;
                else if (inMeta && t.name == "publisher" && publisher.empty()) fld = &publisher;
                else if (inMeta && t.name == "language" && language.empty()) fld = &language;
                else if (inMeta && t.name == "meta") {
                    auto *n = t.get("name"), *c = t.get("content"), *pr = t.get("property"), *rf = t.get("refines");
                    if (n && c && *n == "cover") coverId = *c;
                    else if (n && c && *n == "calibre:series" && series.empty()) series = *c;
                    else if (n && c && *n == "calibre:series_index") seriesNo = (float)atof(c->c_str());
                    else if (pr && *pr == "belongs-to-collection" && series.empty() && !t.selfClose) {
                        fld = &series;
                        if (auto* id = t.get("id")) collId = *id;
                    } else if (pr && *pr == "group-position" && rf && !t.selfClose && posText.empty()) posFld = &posText;
                } else if (t.name == "item") {
                    auto *id = t.get("id"), *href = t.get("href");
                    if (id && href) {
                        auto* pr = t.get("properties");
                        manifest[*id] = {resolvePath(opfDir, *href), pr ? *pr : ""};
                        if (pr && pr->find("nav") != std::string::npos) navPath = manifest[*id].href;
                        if (pr && pr->find("cover-image") != std::string::npos) coverPath = manifest[*id].href;
                    }
                } else if (t.name == "spine") { if (auto* a = t.get("toc")) tocId = *a; }
                else if (t.name == "itemref") { if (auto* a = t.get("idref")) ids.push_back(*a); }
            } else if (t.type == Tok::TEXT && inTitle) title += decodeEntities(t.text);
            else if (t.type == Tok::TEXT && fld) *fld += decodeEntities(t.text);
            else if (t.type == Tok::TEXT && posFld) *posFld += decodeEntities(t.text);
            else if (t.type == Tok::CLOSE) {
                if (t.name == "title") inTitle = false;
                if (t.name == "creator" || t.name == "publisher" || t.name == "language") fld = nullptr;
                if (t.name == "meta") { fld = nullptr; posFld = nullptr; }
                if (t.name == "metadata") inMeta = false;
            }
        }
        title = squash(title); author = squash(author); publisher = squash(publisher); language = squash(language);
        series = squash(series);
        if (seriesNo <= 0 && !posText.empty()) seriesNo = (float)atof(posText.c_str());
        if (coverPath.empty() && !coverId.empty() && manifest.count(coverId)) coverPath = manifest[coverId].href;
        if (coverPath.empty())  // fallback: an image item whose id says "cover"
            for (auto& kv : manifest) {
                std::string id = kv.first, h = kv.second.href;
                for (auto& c : id) c = (char)tolower((unsigned char)c);
                for (auto& c : h) c = (char)tolower((unsigned char)c);
                auto ends = [&](const char* e) { size_t n = strlen(e); return h.size() > n && h.compare(h.size() - n, n, e) == 0; };
                if ((ends(".jpg") || ends(".jpeg") || ends(".png")) && id.find("cover") != std::string::npos) { coverPath = kv.second.href; break; }
            }
    }
    if (metaOnly) { if (title.empty()) title = "Untitled"; return true; }

    for (auto& id : ids) {
        auto it = manifest.find(id);
        if (it == manifest.end()) continue;
        int idx = mz_zip_reader_locate_file(&zip_, it->second.href.c_str(), nullptr, 0);
        if (idx < 0) continue;
        mz_zip_archive_file_stat st;
        if (!mz_zip_reader_file_stat(&zip_, (mz_uint)idx, &st)) continue;
        spine.push_back(it->second.href);
        sizes.push_back((double)st.m_uncomp_size + 1.0);
    }
    if (spine.empty()) { err = "Book has no readable content"; return false; }

    if (!tocId.empty() && manifest.count(tocId)) parseNcx(manifest[tocId].href, ids);
    if (toc.empty() && !navPath.empty()) parseNav(navPath);
    if (toc.empty())
        for (size_t i = 0; i < spine.size(); ++i) toc.push_back({"Section " + std::to_string(i + 1), (int)i, "", 0});
    if (title.empty()) title = "Untitled";
    return true;
}

void Epub::parseNcx(const std::string& path, const std::vector<std::string>&) {
    std::string xml;
    if (!read(path, xml)) return;
    std::string dir = dirOf(path);
    Lexer lx(xml); Tok t;
    int depth = 0;
    bool inLabel = false, inText = false;
    std::string label;
    while (lx.next(t)) {
        if (t.type == Tok::OPEN) {
            if (t.name == "navpoint") { ++depth; label.clear(); }
            else if (t.name == "navlabel") inLabel = true;
            else if (t.name == "text" && inLabel) inText = true;
            else if (t.name == "content") {
                auto* src = t.get("src");
                if (!src || depth == 0) continue;
                int si = spineIndex(resolvePath(dir, *src));
                if (si >= 0) toc.push_back({squash(label), si, fragOf(*src), depth - 1});
            }
        } else if (t.type == Tok::TEXT) {
            if (inText) label += decodeEntities(t.text);
        } else if (t.type == Tok::CLOSE) {
            if (t.name == "navpoint") --depth;
            else if (t.name == "navlabel") inLabel = false;
            else if (t.name == "text") inText = false;
        }
        if (t.type == Tok::OPEN && t.name == "navlabel") label.clear();
    }
}

void Epub::parseNav(const std::string& path) {
    std::string xml;
    if (!read(path, xml)) return;
    std::string dir = dirOf(path);
    Lexer lx(xml); Tok t;
    bool want = false, inA = false;
    int depth = 0;
    std::string label, href;
    while (lx.next(t)) {
        if (t.type == Tok::OPEN) {
            if (t.name == "nav") { auto* ty = t.get("type"); want = ty && ty->find("toc") != std::string::npos; depth = 0; }
            else if (want && t.name == "ol") ++depth;
            else if (want && t.name == "a") { inA = true; label.clear(); auto* h = t.get("href"); href = h ? *h : ""; }
        } else if (t.type == Tok::TEXT) {
            if (inA) label += decodeEntities(t.text);
        } else if (t.type == Tok::CLOSE) {
            if (t.name == "nav") { if (want && !toc.empty()) return; want = false; }
            else if (want && t.name == "ol") --depth;
            else if (want && t.name == "a") {
                inA = false;
                int si = href.empty() ? -1 : spineIndex(resolvePath(dir, href));
                if (si >= 0) toc.push_back({squash(label), si, fragOf(href), depth > 0 ? depth - 1 : 0});
            }
        }
    }
}
