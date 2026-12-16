// SHA-256 of a whole file, the content identity of an EPUB (library.h Recent::hash, books.epub_hash in the database).
// The input is the raw bytes of the file, nothing else: no names, paths or timestamps, and the archive is not opened,
// normalised or filtered, so renaming or moving a file never changes it while any change to its bytes always does.
// Files are read in chunks; a book is never held in memory.
#pragma once
#include <cstdint>
#include <cstdio>
#include <string>

namespace hashing {

const size_t DIGEST_BYTES = 32;      // a digest is always this many raw bytes
const size_t CHUNK_BYTES = 1 << 20;  // read size

std::string sha256(const std::string& data);   // raw 32 bytes
std::string hex(const std::string& digest);    // 64 lower-case hex characters, "" for an empty/invalid digest
std::string shortId(const std::string& digest);// first 8 hex characters, for log lines

// One call: the whole file. false (reason in err) if it cannot be opened or read to its end. bytes gets the length read.
bool sha256File(const std::string& pathUtf8, std::string& digest, std::string& err, long long* bytes = nullptr);

// The same, in slices, so a background task never stalls the window: step() reads up to maxBytes and returns true while
// more remains; check failed()/error() after each call. digest() is valid once done().
class FileHasher {
public:
    FileHasher();
    ~FileHasher();
    FileHasher(const FileHasher&) = delete;
    FileHasher& operator=(const FileHasher&) = delete;
    bool begin(const std::string& pathUtf8, std::string& err);
    bool step(size_t maxBytes);
    bool done() const { return done_; }
    bool failed() const { return failed_; }
    const std::string& error() const { return err_; }
    const std::string& digest() const { return digest_; }
    long long bytes() const { return bytes_; }
private:
    struct Impl;
    Impl* p_;
    bool done_ = false, failed_ = false;
    std::string err_, digest_;
    long long bytes_ = 0;
    FILE* f_ = nullptr;
};

}  // namespace hashing
