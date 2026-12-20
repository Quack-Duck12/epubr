// The library database (SQLite). Schema: books, authors, book_authors, tags, book_tags, categories, series (with
// parents), bookmarks, ignored_files, settings. The app keeps the library in memory and writes what changed.
#pragma once
#include <map>
#include <string>
#include <vector>
#include "library.h"

namespace db {
bool open(const std::string& pathUtf8, std::string& err);   // creates or upgrades the schema
void close();
bool isOpen();
const std::string& path();

struct Loaded {
    std::vector<Recent> books;
    std::vector<Mark> marks;                    // newest first
    std::vector<std::string> ignored;
    std::map<std::string, std::string> settings;
};
bool loadAll(Loaded& out, std::string& err);

struct Tx {   // groups writes into one transaction (nesting is fine)
    Tx();
    ~Tx();
    Tx(const Tx&) = delete;
    Tx& operator=(const Tx&) = delete;
    void fail();   // roll back instead of committing
    bool owner;
    bool failed = false;
    void* h = nullptr;   // the store module's transaction
};

bool saveBook(Recent& b, std::string& err);                 // insert or update, with authors, tags, category, series
bool removeBook(Recent& b);
bool saveMarks(const std::vector<Mark>& marks);             // replaces all bookmarks (marks need bookId)
bool saveIgnored(const std::vector<std::string>& paths);    // replaces the list
bool saveSettings(const std::map<std::string, std::string>& kv);
bool clearLibrary();                                        // every book, bookmark and ignored file
void pruneOrphans();                                        // authors, tags, categories and series nobody uses

bool exportTo(const std::string& pathUtf8, std::string& err);   // consistent copy of the database
bool isLibraryFile(const std::string& pathUtf8);                 // does this file look like an epubr library?
long long countBooks();
std::vector<long long> findIdsByHash(const std::string& digest);   // ids of the books with this 32-byte SHA-256, through idx_books_epub_hash
std::string explainHashLookup();                                   // the SQLite query plan of that lookup (tests check it names the index)
}
