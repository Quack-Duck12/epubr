#include "epub.h"
#include <algorithm>
#include <cstring>
#include <unordered_map>
#include "xml.h"
#include "pathutil.h"
#include "log.h"

namespace {
const char* ALG_IDPF = "http://www.idpf.org/2008/embedding";
const char* ALG_ADOBE = "http://ns.adobe.com/pdf/enc#RC";

// SHA-1 (RFC 3174), only for the key of IDPF font obfuscation.
void sha1(const std::string& in, unsigned char out[20]) {
    uint32_t h[5] = {0x67452301u, 0xEFCDAB89u, 0x98BADCFEu, 0x10325476u, 0xC3D2E1F0u};
    std::string m = in;
    m += (char)0x80;
    while (m.size() % 64 != 56) m += '\0';
    uint64_t bits = (uint64_t)in.size() * 8;
    for (int i = 7; i >= 0; --i) m += (char)((bits >> (i * 8)) & 0xFF);
    auto rol = [](uint32_t v, int n) { return (v << n) | (v >> (32 - n)); };
    for (size_t off = 0; off < m.size(); off += 64) {
        uint32_t w[80];
        for (int i = 0; i < 16; ++i) {
            const unsigned char* p = (const unsigned char*)m.data() + off + 4 * i;
            w[i] = ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
        }
        for (int i = 16; i < 80; ++i) w[i] = rol(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4];
        for (int i = 0; i < 80; ++i) {
            uint32_t f, k;
            if (i < 20) { f = (b & c) | (~b & d); k = 0x5A827999u; }
            else if (i < 40) { f = b ^ c ^ d; k = 0x6ED9EBA1u; }
            else if (i < 60) { f = (b & c) | (b & d) | (c & d); k = 0x8F1BBCDCu; }
            else { f = b ^ c ^ d; k = 0xCA62C1D6u; }
            uint32_t t = rol(a, 5) + f + e + k + w[i];
            e = d; d = c; c = rol(b, 30); b = a; a = t;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e;
    }
    for (int i = 0; i < 5; ++i) { out[4 * i] = (unsigned char)(h[i] >> 24); out[4 * i + 1] = (unsigned char)(h[i] >> 16); out[4 * i + 2] = (unsigned char)(h[i] >> 8); out[4 * i + 3] = (unsigned char)h[i]; }
}

bool fontMagic(const std::string& d) {  // TrueType, OpenType/CFF, collection, WOFF, WOFF2
    if (d.size() < 4) return false;
    return d.compare(0, 4, std::string("\0\1\0\0", 4)) == 0 || d.compare(0, 4, "OTTO") == 0 || d.compare(0, 4, "true") == 0 ||
           d.compare(0, 4, "ttcf") == 0 || d.compare(0, 4, "wOFF") == 0 || d.compare(0, 4, "wOF2") == 0;
}

void xorPrefix(std::string& d, const unsigned char* key, size_t keyLen, size_t count) {
    count = std::min(count, d.size());
    for (size_t i = 0; i < count; ++i) d[i] = (char)((unsigned char)d[i] ^ key[i % keyLen]);
}

bool uuidKey(const std::string& ident, unsigned char out[16]) {  // "urn:uuid:xxxxxxxx-xxxx-..." -> 16 bytes
    std::string hex;
    std::string t = ident;
    size_t u = t.find("uuid:");
    if (u != std::string::npos) t = t.substr(u + 5);
    for (char c : t) {
        if (c == '-' || c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '{' || c == '}') continue;
        if (!isxdigit((unsigned char)c)) return false;
        hex += c;
    }
    if (hex.size() != 32) return false;
    for (int i = 0; i < 16; ++i) out[i] = (unsigned char)strtol(hex.substr(2 * i, 2).c_str(), nullptr, 16);
    return true;
}
}  // namespace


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

std::string fragOf(const std::string& href) {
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
    // a library scan opens hundreds of books for their metadata only: that is routine, so it stays at DEBUG
    elog::Op op(metaOnly ? "read EPUB metadata" : "open EPUB", std::string("path=") + path, metaOnly);
    fp_ = pu::fopenRead(path, &detail);
    if (!fp_) { err = "Cannot open file"; op.fail("cannot open the file: " + (detail.empty() ? std::string("unknown reason") : detail)); return false; }
    memset(&zip_, 0, sizeof zip_);
    if (!mz_zip_reader_init_cfile(&zip_, fp_, 0, 0)) {
        err = "Not a valid EPUB (zip) file";
        op.fail(std::string("not a readable zip archive (") + mz_zip_get_error_string(mz_zip_get_last_error(&zip_)) + ")");
        return false;
    }
    open_ = true;
    op.debug("zip archive opened: " + std::to_string(mz_zip_reader_get_num_files(&zip_)) + " entries");

    std::string cont;
    if (!read("META-INF/container.xml", cont)) { err = "Missing META-INF/container.xml"; op.fail("META-INF/container.xml is not in the archive"); return false; }
    std::string opfPath;
    {
        Lexer lx(cont); Tok t;
        while (lx.next(t))
            if (t.type == Tok::OPEN && t.name == "rootfile") {
                if (auto* a = t.get("full-path")) { opfPath = *a; break; }
            }
    }
    if (opfPath.empty()) { err = "No package document"; op.fail("container.xml has no <rootfile full-path=...>"); return false; }
    std::string opfDir = dirOf(opfPath), opf;
    if (!read(opfPath, opf)) { err = "Cannot read package document"; op.fail("package document \"" + opfPath + "\" named by container.xml is not in the archive"); return false; }
    op.debug("package document: " + opfPath + " (" + std::to_string(opf.size()) + " bytes)");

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
                else if (t.name == "package") { if (auto* a = t.get("unique-identifier")) uniqueId_ = *a; }
                else if (inMeta && t.name == "identifier" && !t.selfClose) {
                    auto* id = t.get("id");
                    idents_.emplace_back(id ? *id : std::string(), std::string());
                    fld = &idents_.back().second;
                }
                else if (inMeta && t.name == "creator" && !t.selfClose) { authors.emplace_back(); fld = &authors.back(); }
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
                        {   // font resources (embedded fonts), by media type or by extension
                            std::string mt, hl = manifest[*id].href;
                            if (auto* m = t.get("media-type")) mt = *m;
                            for (auto& c : mt) c = (char)tolower((unsigned char)c);
                            for (auto& c : hl) c = (char)tolower((unsigned char)c);
                            auto ends = [&](const char* e) { size_t n = strlen(e); return hl.size() > n && hl.compare(hl.size() - n, n, e) == 0; };
                            bool isFont = mt.compare(0, 5, "font/") == 0 || mt.find("font") != std::string::npos || mt == "application/vnd.ms-opentype" ||
                                          ends(".ttf") || ends(".otf") || ends(".ttc") || ends(".woff") || ends(".woff2");
                            if (isFont && std::find(fontFiles.begin(), fontFiles.end(), manifest[*id].href) == fontFiles.end()) fontFiles.push_back(manifest[*id].href);
                        }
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
                if (t.name == "creator" || t.name == "publisher" || t.name == "language" || t.name == "identifier") fld = nullptr;
                if (t.name == "meta") { fld = nullptr; posFld = nullptr; }
                if (t.name == "metadata") inMeta = false;
            }
        }
        title = squash(title); publisher = squash(publisher); language = squash(language);
        for (auto& a : authors) a = squash(a);
        authors.erase(std::remove_if(authors.begin(), authors.end(), [](const std::string& a) { return a.empty(); }), authors.end());
        author.clear();
        for (auto& a : authors) { if (!author.empty()) author += ", "; author += a; }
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
    op.debug("package: " + std::to_string(manifest.size()) + " manifest item(s), " + std::to_string(ids.size()) + " spine itemref(s), " +
             std::to_string(fontFiles.size()) + " font file(s), " + std::to_string(idents_.size()) + " dc:identifier(s), unique-identifier=\"" + uniqueId_ + "\"");
    if (title.empty()) { elog::warn("Package \"" + opfPath + "\" has no dc:title: the book will be called \"Untitled\""); }
    if (!metaOnly) parseEncryption();

    int skipped = 0;
    for (auto& id : ids) {
        auto it = manifest.find(id);
        if (it == manifest.end()) { ++skipped; elog::warn("Spine item idref=\"" + id + "\" is not in the manifest: skipped"); continue; }
        int idx = mz_zip_reader_locate_file(&zip_, it->second.href.c_str(), nullptr, 0);
        if (idx < 0) { ++skipped; elog::warn("Spine item \"" + it->second.href + "\" (idref=\"" + id + "\") is not in the archive: skipped"); continue; }
        mz_zip_archive_file_stat st;
        if (!mz_zip_reader_file_stat(&zip_, (mz_uint)idx, &st)) { ++skipped; elog::warn("Spine item \"" + it->second.href + "\": cannot read its zip entry: skipped"); continue; }
        spine.push_back(it->second.href);
        sizes.push_back((double)st.m_uncomp_size + 1.0);
        csizes.push_back((double)st.m_comp_size);
    }
    if (spine.empty()) { err = "Book has no readable content"; op.fail("none of the " + std::to_string(ids.size()) + " spine item(s) could be found in the archive"); return false; }

    if (metaOnly) {   // a library scan: the chapter list and sizes are enough (they give the page count), no table of contents
        if (title.empty()) title = "Untitled";
        op.done("title=\"" + title + "\" spine=" + std::to_string(spine.size()) + (skipped ? " (" + std::to_string(skipped) + " skipped)" : std::string()));
        return true;
    }
    const char* tocFrom = "none";
    if (!tocId.empty() && manifest.count(tocId)) { parseNcx(manifest[tocId].href, ids); if (!toc.empty()) tocFrom = "NCX"; }
    else if (!tocId.empty()) elog::warn("Spine toc=\"" + tocId + "\" is not in the manifest: no NCX table of contents");
    if (toc.empty() && !navPath.empty()) { parseNav(navPath); if (!toc.empty()) tocFrom = "nav document"; }
    if (toc.empty()) {
        elog::warn("The book has no usable table of contents (NCX " + std::string(tocId.empty() ? "absent" : "unusable") + ", nav document " + (navPath.empty() ? "absent" : "unusable") +
                   "): using one numbered entry per spine item");
        for (size_t i = 0; i < spine.size(); ++i) toc.push_back({"Section " + std::to_string(i + 1), (int)i, "", 0});
        tocFrom = "generated";
    }
    if (title.empty()) title = "Untitled";
    if (coverPath.empty()) elog::debug("No cover image found in the manifest");
    op.done("title=\"" + title + "\" spine=" + std::to_string(spine.size()) + (skipped ? " (" + std::to_string(skipped) + " skipped)" : std::string()) +
            " toc=" + std::to_string(toc.size()) + " from " + tocFrom + " fonts=" + std::to_string(fontFiles.size()) + " obfuscated/encrypted=" + std::to_string(enc_.size()));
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

// META-INF/encryption.xml lists resources whose bytes are not stored as is. Two schemes only scramble the first bytes
// of a font so that other software does not pick it up (IDPF "font mangling" and Adobe's variant); anything else
// listed there is real encryption (DRM), which this reader cannot open.
static std::string algName(int alg, const std::string& uri) {
    if (alg == 1) return "IDPF obfuscation";
    if (alg == 2) return "Adobe obfuscation";
    return "unsupported algorithm " + (uri.empty() ? std::string("(none given)") : uri);
}

static std::string idLabel(const std::string& id) {   // enough of an identifier to tell books apart, not all of it
    std::string t;
    for (char c : id) if (c != ' ' && c != '\n' && c != '\r' && c != '\t') t += c;
    return t.size() > 22 ? t.substr(0, 22) + "..." : t;
}

// META-INF/encryption.xml: which resources are obfuscated (fonts) or encrypted (DRM), and how.
void Epub::parseEncryption() {
    enc_.clear();
    encUri_.clear();
    std::string xml;
    if (!read("META-INF/encryption.xml", xml)) { elog::debug("No META-INF/encryption.xml: no obfuscated or encrypted resources"); return; }
    Lexer lx(xml);
    Tok t;
    int alg = 0, blocks = 0;
    std::string uri;
    while (lx.next(t)) {
        if (t.type != Tok::OPEN) continue;
        if (t.name == "encrypteddata") { alg = 0; uri.clear(); ++blocks; }
        else if (t.name == "encryptionmethod") {
            auto* a = t.get("algorithm");
            uri = a ? *a : std::string();
            alg = !a ? 3 : (*a == ALG_IDPF ? 1 : (*a == ALG_ADOBE ? 2 : 3));
        } else if (t.name == "cipherreference") {
            if (auto* u = t.get("uri")) {
                std::string p = resolvePath("", *u);
                enc_[p] = alg ? alg : 3;
                encUri_[p] = uri;
                if (!alg) elog::warn("encryption.xml: \"" + p + "\" has no EncryptionMethod before its CipherReference: treated as unsupported");
            } else elog::warn("encryption.xml: a CipherReference has no URI attribute: ignored");
            alg = 0;
        }
    }
    int n1 = 0, n2 = 0, n3 = 0;
    for (auto& e : enc_) { (e.second == 1 ? n1 : e.second == 2 ? n2 : n3)++; }
    if (enc_.empty()) {
        elog::warn("META-INF/encryption.xml is present (" + std::to_string(xml.size()) + " bytes, " + std::to_string(blocks) + " EncryptedData block(s)) but lists no resources: fonts will be read as plain files");
        return;
    }
    elog::info("encryption.xml: " + std::to_string(enc_.size()) + " resource(s): " + std::to_string(n2) + " Adobe-obfuscated, " + std::to_string(n1) + " IDPF-obfuscated, " +
               std::to_string(n3) + " other (DRM or unknown)");
    for (auto& e : enc_) {
        bool inZip = mz_zip_reader_locate_file(&zip_, e.first.c_str(), nullptr, 0) >= 0;
        elog::debug("encryption.xml: \"" + e.first + "\" -> " + algName(e.second, encUri_[e.first]) + (inZip ? "" : " (NOT in the archive)"));
        if (!inZip) elog::warn("encryption.xml lists \"" + e.first + "\" but the archive has no such entry (check the path and its letter case)");
        if (e.second == 3) elog::warn("encryption.xml: \"" + e.first + "\" uses " + algName(3, encUri_[e.first]) + ": it cannot be read");
    }
}

// the zip path in enc_ for a path asked for (exact, else ignoring letter case), or ""
std::string Epub::encKey(const std::string& path) const {
    if (enc_.count(path)) return path;
    auto low = [](std::string v) { for (auto& c : v) c = (char)tolower((unsigned char)c); return v; };
    std::string lp = low(path);
    for (auto& e : enc_) if (low(e.first) == lp) return e.first;
    return "";
}

std::string Epub::findFont(const std::string& path) const {
    auto low = [](std::string v) { for (auto& c : v) c = (char)tolower((unsigned char)c); return v; };
    auto base = [](const std::string& v) { size_t s = v.rfind('/'); return s == std::string::npos ? v : v.substr(s + 1); };
    for (auto& f : fontFiles) if (f == path) return f;
    std::string lp = low(path), lb = low(base(path)), only;
    int n = 0;
    for (auto& f : fontFiles) {
        if (low(f) == lp) return f;
        if (low(base(f)) == lb) { only = f; ++n; }
    }
    return n == 1 ? only : std::string();
}

bool Epub::readFont(const std::string& path, std::string& out, std::string& err) {
    if (!read(path, out)) { err = "the font file \"" + path + "\" is not in the book"; return false; }
    std::string ek = encKey(path);
    if (ek.empty()) {
        if (!fontMagic(out)) elog::debug("Font \"" + path + "\": not listed in encryption.xml and has no TrueType/OpenType header (" + std::to_string(out.size()) + " bytes)");
        else elog::debug("Font \"" + path + "\": plain, not obfuscated (" + std::to_string(out.size()) + " bytes)");
        return true;
    }
    if (ek != path) elog::warn("Font \"" + path + "\" is listed in encryption.xml as \"" + ek + "\" (different letter case): matched anyway");
    int alg = enc_[ek];
    if (alg == 3) { err = "the font is encrypted (DRM), not just obfuscated: " + algName(3, encUri_[ek]); return false; }

    // The key comes from the package's unique identifier: package@unique-identifier names the dc:identifier whose text
    // is used. A book that names the wrong one (or none) can still work if another identifier restores a valid font
    // header; that is a fallback, so it is reported.
    std::vector<std::pair<std::string, std::string>> idents;   // (label, text)
    bool resolved = false;
    for (auto& p : idents_) if (!uniqueId_.empty() && p.first == uniqueId_) { idents.emplace_back("unique-identifier \"" + uniqueId_ + "\"", p.second); resolved = true; }
    if (uniqueId_.empty()) elog::warnOnce("uid-missing:" + std::to_string((size_t)this), "Package has no unique-identifier attribute: trying every dc:identifier as the font key");
    else if (!resolved) elog::warnOnce("uid-unmatched:" + uniqueId_, "package unique-identifier=\"" + uniqueId_ + "\" matches no dc:identifier id: trying every dc:identifier as the font key");
    size_t primary = idents.size();
    for (auto& p : idents_) if (uniqueId_.empty() || p.first != uniqueId_) idents.emplace_back("other dc:identifier" + (p.first.empty() ? std::string() : " id=\"" + p.first + "\""), p.second);
    elog::debug("Font \"" + path + "\": restoring (" + algName(alg, "") + "), " + std::to_string(idents.size()) + " candidate identifier(s), first: " + (idents.empty() ? std::string("none") : idents[0].first + " = " + idLabel(idents[0].second)));

    for (size_t k = 0; k < idents.size(); ++k) {
        const std::string& id = idents[k].second;
        bool ok = false;
        std::string x;
        if (alg == 1) {  // IDPF: SHA-1 of the identifier without white space, first 1040 bytes
            std::vector<std::string> variants;
            std::string s;
            for (char c : id) if (c != ' ' && c != '\t' && c != '\r' && c != '\n') s += c;
            variants.push_back(s);
            if (s.compare(0, 9, "urn:uuid:") == 0) variants.push_back(s.substr(9));
            for (size_t vi = 0; vi < variants.size() && !ok; ++vi) {
                unsigned char key[20];
                sha1(variants[vi], key);
                x = out;
                xorPrefix(x, key, 20, 1040);
                ok = fontMagic(x);
                if (ok && vi > 0) elog::warn("Font \"" + path + "\": restored only with the identifier minus its \"urn:uuid:\" prefix (not what the specification says)");
            }
        } else {        // Adobe: the 16 bytes of the identifier's UUID, first 1024 bytes
            unsigned char key[16];
            if (!uuidKey(id, key)) { elog::debug("Font \"" + path + "\": " + idents[k].first + " = " + idLabel(id) + " is not a UUID, so it cannot be an Adobe key"); continue; }
            x = out;
            xorPrefix(x, key, 16, 1024);
            ok = fontMagic(x);
        }
        if (ok) {
            out.swap(x);
            if (k < primary) elog::info("Font \"" + path + "\" restored: " + algName(alg, "") + ", key from " + idents[k].first + " = " + idLabel(id) + ", " + std::to_string(out.size()) + " bytes");
            else elog::warn("Font \"" + path + "\" restored with " + idents[k].first + " = " + idLabel(id) + ", not the package's unique-identifier: the book's metadata is inconsistent");
            return true;
        }
        elog::debug("Font \"" + path + "\": " + idents[k].first + " = " + idLabel(id) + " did not produce a valid font header");
    }
    if (fontMagic(out)) { elog::warn("Font \"" + path + "\" is listed as obfuscated but already has a valid header: used as stored"); return true; }
    err = "the " + algName(alg, "") + " font could not be restored: " + (idents.empty() ? std::string("the book has no dc:identifier to take the key from")
                                                                                   : "none of the " + std::to_string(idents.size()) + " dc:identifier(s) produced a valid font header (package unique-identifier=\"" + uniqueId_ + "\")");
    return false;
}
