// Finds fonts a book asks for but does not embed.
//
// Two collections are indexed by reading each font file's name table (only the table directory and the small
// name/head/OS2 tables are read, never the whole file):
//  * the system fonts (Windows Fonts folders, /usr/share/fonts, ~/Library/Fonts ...), and
//  * epubr's own font folders, most personal first, the way themes are found: the fonts folder inside the settings
//    folder (%APPDATA%\epubr\fonts, ~/.config/epubr/fonts), then fonts/ or assets/fonts/ next to the program.
//
// A request is answered with the requested family itself, else with a substitute from the alias table (Comic Sans MS ->
// Comic Relief, Arial -> Liberation Sans / Arimo ...). A font folder may hold an aliases.txt with lines such as
//     comic sans ms = Comic Relief, Comic Neue
// which is tried before the built-in table.
#pragma once
#include <cstddef>
#include <string>
#include <vector>

namespace fontlib {

struct Face {
    std::string path;     // UTF-8
    int ttcIndex = 0;     // which font of a .ttc/.otc collection
    int weight = 400;
    bool italic = false;
};

// epubr's font folders, most personal first. Folders that do not exist are ignored. Call again to rescan.
void setPackedFolders(const std::vector<std::string>& dirs);
// True when files in those folders were added, removed or changed since the last scan (and rescans them).
bool refreshPackedIfChanged();
size_t packedFontCount();   // font files (faces) found in epubr's folders
void rescanSystem();        // forget the system font index; it is rebuilt on the next lookup

// Up to four faces (regular, bold, italic, bold italic) of the family called lowerName, or of its first available
// substitute. useSystem / usePacked choose which collections may answer; the system collection is asked first for each
// candidate name. matched gets the family that was found, fromSystem which collection it came from.
std::vector<Face> find(const std::string& lowerName, bool useSystem, bool usePacked,
                       std::string* matched = nullptr, bool* fromSystem = nullptr);

}  // namespace fontlib
