// Plain text error log: <settings folder>/epubr.log, with timestamps. Home folder paths are shortened to "~"
// so logs can be shared without exposing the user name. Book contents are never logged.
#pragma once
#include <string>

namespace elog {
void init(const std::string& dir);          // sets the log location and rotates an oversized log
std::string path();
std::string scrub(const std::string& text); // replaces the home folder with ~
void write(const char* level, const std::string& msg);
inline void info(const std::string& m) { write("INFO ", m); }
inline void warn(const std::string& m) { write("WARN ", m); }
inline void error(const std::string& m) { write("ERROR", m); }
bool warnOnce(const std::string& key, const std::string& msg);   // each key is logged once per run; true if it was logged now
void clear();
}
