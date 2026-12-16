// Native file dialogs. Paths are returned as UTF-8 strings.
#pragma once
#include <string>
std::string pickEpub(std::string& err);
std::string pickFolder(std::string& err);  // native folder chooser, same contract
std::string pickBackupFile(std::string& err);
std::string saveBackupFile(std::string& err);
bool confirmMoveBook();
// Open a URL in the default browser / mail app. No shell involved. false + err on failure.
bool openUrl(const std::string& url, std::string& err);
