// Native "open file" dialog. Kept apart from raylib because windows.h clashes with raylib names.
#pragma once
#include <string>
// Returns chosen path (UTF-8), or "" if cancelled/unavailable. err gets a hint when unavailable.
std::string pickEpub(std::string& err);
