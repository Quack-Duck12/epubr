// Library cover pictures, prepared on background threads.
//
// Opening a book, unzipping its cover, decoding the picture and shrinking it is slow work, and doing it inside the frame
// made the library home stutter when it was scrolled fast. Now worker threads do all of it; the main thread is left with
// the one step that must stay there, uploading the finished pixels to the graphics card (raylib's OpenGL context belongs
// to the main thread).
//
// Main thread, every frame the library is drawn:   want(the books whose covers the screen needs, most urgent first)
// Main thread, every pass of the program loop:     while (poll(r)) { upload r.pixels; ...; std::free(r.pixels); }
//
// want() replaces the previous list: a book that was queued but not started and is no longer wanted (scrolled past) is
// dropped, so a fast scroll never works through the covers it flew over. Only a cover already being prepared finishes.
// Nothing here touches the library database (it is not thread safe) or raylib.
#pragma once
#include <string>
#include <utility>
#include <vector>

namespace covers {

const int MAX_HEIGHT = 420;   // covers are kept at most this many pixels tall (cards never show them larger)

struct Result {
    std::string path;                       // the book
    bool opened = false;                    // the book could be read, so authors/series below are its real metadata
    std::vector<std::string> authors;
    std::string series;
    float seriesNo = 0;
    unsigned char* pixels = nullptr;        // RGBA, width * height * 4, malloc'ed: release with std::free. Null: no usable cover
    int width = 0, height = 0;
    std::vector<std::pair<std::string, std::string>> warnings;   // (log key, message) for elog::warnOnce, written by the main thread
};

// The whole job on the calling thread: open the book (metadata only), read and decode its cover, shrink it. This is what
// a worker runs; the dev screenshot mode calls it directly. Never touches shared state, so any thread may call it.
void build(const std::string& path, const std::string& title, Result& out);

void start(int threads);                    // starts the workers (once)
void stop();                                // finishes the jobs under way, joins the workers, frees unclaimed results
// The books to prepare now, most urgent first. titles[i] belongs to paths[i] (used in log messages only).
void want(const std::vector<std::pair<std::string, std::string>>& pathAndTitle);
bool poll(Result& out);                     // a finished cover, if there is one (never blocks)
int busy();                                 // covers queued, being prepared, or finished and not yet taken

}  // namespace covers
