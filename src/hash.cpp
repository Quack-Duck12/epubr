#include "hash.h"
#include <cerrno>
#include <cstring>
#include <vector>
#include "pathutil.h"
#include "../third_party/picosha2/picosha2.h"

namespace hashing {

struct FileHasher::Impl {
    picosha2::hash256_one_by_one h;
    std::vector<unsigned char> buf;
};

std::string sha256(const std::string& data) {
    picosha2::hash256_one_by_one h;
    h.init();
    h.process(data.begin(), data.end());
    h.finish();
    std::string out(DIGEST_BYTES, '\0');
    h.get_hash_bytes(out.begin(), out.end());
    return out;
}

std::string hex(const std::string& d) {
    if (d.size() != DIGEST_BYTES) return "";
    static const char* H = "0123456789abcdef";
    std::string o;
    for (unsigned char c : d) { o += H[c >> 4]; o += H[c & 15]; }
    return o;
}

std::string shortId(const std::string& d) { std::string h = hex(d); return h.empty() ? "none" : h.substr(0, 8); }

FileHasher::FileHasher() : p_(new Impl) { p_->buf.resize(CHUNK_BYTES); }
FileHasher::~FileHasher() { if (f_) fclose(f_); delete p_; }

bool FileHasher::begin(const std::string& pathUtf8, std::string& err) {
    if (f_) { fclose(f_); f_ = nullptr; }
    done_ = failed_ = false;
    digest_.clear();
    bytes_ = 0;
    p_->h.init();
    std::string why;
    f_ = pu::fopenRead(pathUtf8, &why);
    if (!f_) { failed_ = true; err_ = err = "cannot open the file" + (why.empty() ? std::string() : ": " + why); return false; }
    return true;
}

bool FileHasher::step(size_t maxBytes) {
    if (done_ || failed_ || !f_) return false;
    size_t left = maxBytes ? maxBytes : (size_t)-1;
    while (left > 0) {
        size_t want = std::min(left, p_->buf.size());
        size_t n = fread(p_->buf.data(), 1, want, f_);
        if (n > 0) { p_->h.process(p_->buf.begin(), p_->buf.begin() + n); bytes_ += (long long)n; left -= n; }
        if (n < want) {
            if (ferror(f_)) { failed_ = true; err_ = std::string("read error after ") + std::to_string(bytes_) + " bytes: " + strerror(errno); fclose(f_); f_ = nullptr; return false; }
            p_->h.finish();   // end of file
            digest_.assign(DIGEST_BYTES, '\0');
            p_->h.get_hash_bytes(digest_.begin(), digest_.end());
            done_ = true;
            fclose(f_);
            f_ = nullptr;
            return false;
        }
    }
    return true;
}

bool sha256File(const std::string& pathUtf8, std::string& digest, std::string& err, long long* bytes) {
    FileHasher h;
    if (!h.begin(pathUtf8, err)) return false;
    while (h.step(0)) {}
    if (h.failed()) { err = h.error(); return false; }
    digest = h.digest();
    if (bytes) *bytes = h.bytes();
    return true;
}

}  // namespace hashing
