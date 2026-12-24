#include "app.h"
#include "locations.h"

namespace app {


// ---------------------------------------------------------------- themes: plain text files, one per theme
std::string themesDir() { std::string d = configDir(); return d.empty() ? d : d + "/themes"; }

std::string thTrim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
std::string thLower(std::string s) { for (auto& c : s) c = (char)std::tolower((unsigned char)c); return s; }
Color mixColor(Color a, Color b, float t) {
    auto m = [&](unsigned char x, unsigned char y) { return (unsigned char)std::lround(x + (y - x) * t); };
    return Color{m(a.r, b.r), m(a.g, b.g), m(a.b, b.b), 255};
}
bool parseColor(const std::string& in, Color& out) {  // #RRGGBB, #RGB, #RRGGBBAA or r,g,b
    std::string v = thTrim(in);
    if (v.empty()) return false;
    if (v[0] == '#') {
        std::string h = v.substr(1);
        for (char c : h) if (!std::isxdigit((unsigned char)c)) return false;
        if (h.size() == 3) { std::string e; for (char c : h) { e += c; e += c; } h = e; }
        if (h.size() != 6 && h.size() != 8) return false;
        auto b = [&](int i) { return (unsigned char)strtol(h.substr(i, 2).c_str(), nullptr, 16); };
        out = Color{b(0), b(2), b(4), h.size() == 8 ? b(6) : (unsigned char)255};
        return true;
    }
    int n[4] = {0, 0, 0, 255}, k = 0;
    std::stringstream ss(v);
    std::string x;
    while (k < 4 && std::getline(ss, x, ',')) {
        char* e = nullptr;
        long l = strtol(x.c_str(), &e, 10);
        if (e == x.c_str() || l < 0 || l > 255) return false;
        n[k++] = (int)l;
    }
    if (k < 3) return false;
    out = Color{(unsigned char)n[0], (unsigned char)n[1], (unsigned char)n[2], (unsigned char)n[3]};
    return true;
}
bool parseThemeFile(const std::filesystem::path& p, Theme& th, std::string& err, bool* hidden) {
    std::ifstream in(p);
    if (!in) { err = "cannot read file"; return false; }
    std::string line, name;
    Color c[5]{};
    bool has[5] = {false, false, false, false, false};
    while (std::getline(in, line)) {
        std::string l = thTrim(line);
        if (l.empty() || l[0] == '#' || l[0] == ';') continue;
        size_t eq = l.find('=');
        if (eq == std::string::npos) continue;
        std::string k = thLower(thTrim(l.substr(0, eq))), v = thTrim(l.substr(eq + 1));
        if (k == "name") { name = v; continue; }
        if (k == "hidden" || k == "disabled") { std::string b = thLower(v); if (hidden) *hidden = (b == "true" || b == "1" || b == "yes"); continue; }
        int slot = (k == "background" || k == "bg") ? 0 : (k == "text" || k == "fg" || k == "foreground") ? 1 : (k == "dim" || k == "muted") ? 2
                 : k == "accent" ? 3 : (k == "panel" || k == "surface") ? 4 : -1;
        if (slot < 0) continue;
        if (!parseColor(v, c[slot])) { err = "bad colour for '" + k + "'"; return false; }
        has[slot] = true;
    }
    if (hidden && *hidden) return true;  // switched off: the colours do not matter
    if (!has[0] || !has[1]) { err = "needs at least background and text"; return false; }
    c[0].a = c[1].a = 255;
    if (!has[2]) c[2] = mixColor(c[1], c[0], 0.5f);
    if (!has[3]) c[3] = Color{176, 78, 42, 255};
    if (!has[4]) c[4] = mixColor(c[0], c[1], 0.06f);
    th = Theme{c[0], c[1], c[2], c[3], c[4], name};
    return true;
}
void writeDefaultThemes(const std::filesystem::path& dir) {
    static const char* FILES[4] = {"01-paper.theme", "02-sepia.theme", "03-night.theme", "04-black.theme"};
    for (int i = 0; i < 4; ++i) {
        const Theme& t = BUILTIN_THEMES[i];
        std::ofstream o(dir / FILES[i]);
        if (!o) return;
        auto hex = [](Color c) { char b[16]; snprintf(b, sizeof b, "#%02X%02X%02X", c.r, c.g, c.b); return std::string(b); };
        o << "# epubr theme. Edit the colours, or copy this file to make your own, then press Reload in Settings.\n"
             "# Colours are #RRGGBB (also #RGB or r,g,b). Only background and text are required.\n"
             "# dim = secondary text and borders, accent = links, buttons and highlights, panel = bars and menus.\n"
             "# Themes are listed in file name order. Delete a file to remove its theme.\n"
          << "name = " << t.name << "\nbackground = " << hex(t.bg) << "\ntext = " << hex(t.fg) << "\ndim = " << hex(t.dim)
          << "\naccent = " << hex(t.accent) << "\npanel = " << hex(t.panel) << "\n";
    }
}
int themeIndex(const std::string& name) {
    if (name.empty()) return -1;
    for (size_t i = 0; i < THEMES.size(); ++i) if (thLower(THEMES[i].name) == thLower(name)) return (int)i;
    return -1;
}
std::vector<std::filesystem::path> themeFilesIn(const std::filesystem::path& dir) {
    namespace fs = std::filesystem;
    std::vector<fs::path> files;
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
        if (it->is_regular_file(ec) && thLower(it->path().extension().u8string()) == ".theme") files.push_back(it->path());
    return files;
}
// Themes come from plain .theme files. The folders, most personal first: the themes folder inside the settings
// folder, then the ones that ship with the program (themes/ or assets/themes/ next to it; assets/themes/ in the
// working folder when run from the source tree). A file in an earlier folder replaces a same-named file in a later
// one, and a file with "hidden = true" switches that theme off. The picker lists them in file name order.
void loadThemes() {
    namespace fs = std::filesystem;
    std::string cur = (A.theme >= 0 && A.theme < (int)THEMES.size()) ? THEMES[A.theme].name : "";
    themeErrors.clear();
    std::error_code ec;
    std::vector<fs::path> dirs;
    auto addDir = [&](const fs::path& p) {
        if (!fs::is_directory(p, ec)) return;
        for (auto& d : dirs) if (fs::equivalent(p, d, ec)) return;
        dirs.push_back(p);
    };
    std::string cd = themesDir();
    fs::path userDir = cd.empty() ? fs::path() : fs::u8path(cd);
    if (!cd.empty()) { fs::create_directories(userDir, ec); addDir(userDir); }
    // Bundled themes: the copy next to the program first (a development build or a portable folder), then the per-user
    // install, then the system install. A file of the same name in an earlier folder wins; your own folder above wins over all.
    std::string where;
    for (auto& d : loc::resourceDirs("themes")) { addDir(fs::u8path(d.path)); where += (where.empty() ? "" : "; ") + d.origin + " " + d.path; }
    elog::debug("Theme folders (best first): " + (cd.empty() ? std::string() : "yours " + cd + "; ") + where);
    bool any = false;
    for (auto& d : dirs) if (!themeFilesIn(d).empty()) any = true;
    if (!any && !cd.empty()) { writeDefaultThemes(userDir); addDir(userDir); }  // nothing anywhere: write the built-ins as editable examples

    std::map<std::string, fs::path> byFile;  // lower-case file name -> path; the first folder to have it wins; sorted by name
    for (auto& d : dirs) for (auto& f : themeFilesIn(d)) byFile.emplace(thLower(f.filename().u8string()), f);
    std::vector<Theme> out;
    for (auto& kv : byFile) {
        const fs::path& f = kv.second;
        Theme th;
        std::string err;
        bool hide = false;
        if (!parseThemeFile(f, th, err, &hide)) { themeErrors.push_back(f.filename().u8string() + ": " + err); elog::warnOnce("theme:" + f.u8string() + err, "Theme file " + f.u8string() + " not used: " + err); continue; }
        if (hide) continue;
        if (th.name.empty()) {
            std::string st = f.stem().u8string();
            size_t k = 0;
            while (k < st.size() && (std::isdigit((unsigned char)st[k]) || st[k] == '-' || st[k] == '_' || st[k] == ' ')) ++k;
            th.name = k < st.size() ? st.substr(k) : st;
            if (!th.name.empty()) th.name[0] = (char)std::toupper((unsigned char)th.name[0]);
        }
        bool dup = false;
        for (auto& o : out) if (thLower(o.name) == thLower(th.name)) dup = true;
        if (!dup) out.push_back(th);
    }
    if (out.empty()) { out.assign(BUILTIN_THEMES, BUILTIN_THEMES + 4); themeErrors.push_back("No usable theme files found; using the built-in themes"); elog::warnOnce("theme-none", "No usable theme files were found in the theme folders: the built-in themes are used [fallback]"); }
    elog::debug("Themes loaded: " + std::to_string(out.size()) + " usable, " + std::to_string(themeErrors.size()) + " problem(s)");
    THEMES = out;
    int idx = themeIndex(cur);
    A.theme = idx >= 0 ? idx : std::clamp(A.theme, 0, (int)THEMES.size() - 1);
}
}  // namespace app
