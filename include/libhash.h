// What a .epub file found on disk is, judged by its content hash (hash.h) against the library. Kept free of any window
// code so the rules can be tested on their own.
//
//   file at a path the library already has   -> SamePath   (its content may still have changed: see applyHash)
//   hash of a book whose file is gone        -> Relocated  (a rename or move: the record keeps its id, progress, bookmarks)
//   hash of a book whose file still exists   -> Duplicate  (a copy: no second record is made, nothing is lost)
//   hash nobody has                          -> NewBook
#pragma once
#include <functional>
#include <string>
#include <vector>
#include "library.h"

namespace libhash {

enum class Kind { NewBook, Relocated, Duplicate, SamePath };

struct Verdict {
    Kind kind = Kind::NewBook;
    Recent* match = nullptr;   // the library record involved (never for NewBook)
};

// fileExists: does the record's stored path still hold a file. key: path comparison key (case/slash folding on Windows).
// With several records of the same content, a missing one is preferred for a relocation, the most recently read first.
Verdict classify(std::vector<Recent>& lib, const std::string& path, const std::string& hash,
                 const std::function<bool(const std::string&)>& fileExists,
                 const std::function<std::string(const std::string&)>& key);

// Points a record at its file's new location: id, progress, bookmarks, tags, series all stay. Bookmarks (marks) that name
// the old path follow it.
void relocate(Recent& e, const std::string& newPath, long long size, long long mtime, std::vector<Mark>* marks);

enum class HashChange { Unchanged, First, Changed };
// Records a freshly computed hash. First: there was none. Changed: the file's bytes are different now.
HashChange applyHash(Recent& e, const std::string& digest, long long size, long long mtime);

// Does this record need (re)hashing, given the file's present size and modified time?
bool needsHash(const Recent& e, long long size, long long mtime);

}  // namespace libhash
