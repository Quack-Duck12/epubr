// Link and path helpers for the inside of a book.
#pragma once
#include <string>
std::string resolvePath(const std::string& dir, const std::string& href);  // decoded, fragment stripped
std::string fragOf(const std::string& href);                                // decoded #fragment, "" if none
