// Plain text log: <settings folder>/epubr.log, with timestamps. Home folder paths are shortened to "~" so logs can be
// shared without exposing the user name. Book contents are never logged (titles, paths, sizes and identifiers are).
//
// Levels, used the same way everywhere:
//   DEBUG  execution flow, intermediate values, decisions. Only written when detailed logging is on (Settings, --debug
//          or EPUBR_DEBUG=1).
//   INFO   a significant operation finished, an important state changed.
//   WARN   something went wrong but the program carried on: a fallback or default was used, an item was skipped.
//   ERROR  an operation failed or could not be completed.
//
// Every line carries the current book as [book:<id> "<title>"] once setContext() was called, and lines written through
// an Op also carry its number (#12), so the lines of one operation can be followed through the file.
#pragma once
#include <chrono>
#include <string>

namespace elog {
void init(const std::string& dir);          // sets the log location and rotates an oversized log
std::string path();
std::string scrub(const std::string& text); // replaces the home folder with ~
void write(const char* level, const std::string& msg);
void setDebug(bool on);
bool debugOn();
void setContext(const std::string& tag);    // the book being worked on, "" for none
void crumb(const std::string& step);        // remembers the last steps (always, even with detailed logging off)
std::string crumbs();                        // the remembered steps, oldest first, joined with " > "
inline void debug(const std::string& m) { if (debugOn()) write("DEBUG", m); else crumb(m); }
// After this, a crash (access violation, abort, illegal instruction ...) is written to the log with what failed and the
// last steps taken, then the program ends as it would have. It cannot prevent the crash; it makes it explainable.
void installCrashReport();
inline void info(const std::string& m) { write("INFO ", m); }
inline void warn(const std::string& m) { write("WARN ", m); }
inline void error(const std::string& m) { write("ERROR", m); }
bool warnOnce(const std::string& key, const std::string& msg);   // each key is logged once per run; true if it was logged now
bool errorOnce(const std::string& key, const std::string& msg);
bool debugOnce(const std::string& key, const std::string& msg);   // DEBUG, each key once per run (and only built into a line when detailed logging is on)
void clearOnce(const std::string& keyPrefix);                    // lets the keys that start with this be logged again (a new book)
void clear();

// One significant operation: logs its start (DEBUG), and exactly one end line: done() at INFO or fail() at ERROR, both
// with the time taken. An Op that goes out of scope without either is reported as a WARN so a forgotten path shows.
class Op {
public:
    explicit Op(const std::string& name, const std::string& detail = "", bool routine = false);
    ~Op();
    Op(const Op&) = delete;
    Op& operator=(const Op&) = delete;
    void debug(const std::string& m) const;
    void info(const std::string& m) const;
    void warn(const std::string& m) const;
    void error(const std::string& m) const;
    // outcome: what happened to the work (recovered, used a fallback, abandoned)
    void done(const std::string& detail = "");
    void fail(const std::string& reason, const std::string& outcome = "abandoned");
    int id() const { return id_; }
private:
    std::string line(const std::string& m) const;
    int id_;
    std::string name_;
    std::chrono::steady_clock::time_point t0_;
    bool ended_ = false, routine_ = false;
};
}
