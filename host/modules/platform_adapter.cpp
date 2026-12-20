// dialog.h implemented over the platform module.
#include "dialog.h"

#include "platform.h"

namespace {
std::string pick(int what, std::string& err) {
    char out[4096] = "", e[512] = "";
    int r = epubr_platform()->pick(what, out, sizeof out, e, sizeof e);
    if (r != 1) { if (e[0]) err = e; return ""; }
    return out;
}
}  // namespace

std::string pickEpub(std::string& err) { return pick(EPUBR_PICK_EPUB, err); }
std::string pickFolder(std::string& err) { return pick(EPUBR_PICK_FOLDER, err); }
std::string pickBackupFile(std::string& err) { return pick(EPUBR_PICK_BACKUP_OPEN, err); }
std::string saveBackupFile(std::string& err) { return pick(EPUBR_PICK_BACKUP_SAVE, err); }
bool confirmMoveBook() { return epubr_platform()->confirm_move_book() != 0; }
bool openUrl(const std::string& url, std::string& err) {
    char e[512] = "";
    if (epubr_platform()->open_url(url.c_str(), e, sizeof e)) return true;
    err = e[0] ? e : "Could not open the link";
    return false;
}
