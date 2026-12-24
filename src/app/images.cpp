#include "app.h"

namespace app {


// ---------------------------------------------------------------- images
const char* imageInfo(const std::string& d, int& w, int& h) {
    const unsigned char* p = (const unsigned char*)d.data();
    size_t n = d.size();
    auto be32 = [&](size_t i) { return (int)(((unsigned)p[i] << 24) | (p[i + 1] << 16) | (p[i + 2] << 8) | p[i + 3]); };
    auto le32 = [&](size_t i) { return (int)(p[i] | (p[i + 1] << 8) | (p[i + 2] << 16) | ((unsigned)p[i + 3] << 24)); };
    w = h = 0;
    if (n > 24 && !memcmp(p, "\x89PNG", 4)) { w = be32(16); h = be32(20); return ".png"; }
    if (n > 10 && !memcmp(p, "GIF8", 4)) { w = p[6] | (p[7] << 8); h = p[8] | (p[9] << 8); return ".gif"; }
    if (n > 26 && p[0] == 'B' && p[1] == 'M') { w = le32(18); h = std::abs(le32(22)); return ".bmp"; }
    if (n > 4 && p[0] == 0xFF && p[1] == 0xD8) {
        size_t i = 2;
        while (i + 9 < n) {
            if (p[i] != 0xFF) { ++i; continue; }
            int m = p[i + 1];
            if (m == 0xFF) { ++i; continue; }
            if (m >= 0xC0 && m <= 0xCF && m != 0xC4 && m != 0xC8 && m != 0xCC) {
                h = (p[i + 5] << 8) | p[i + 6]; w = (p[i + 7] << 8) | p[i + 8];
                return ".jpg";
            }
            if (m == 0xD8 || (m >= 0xD0 && m <= 0xD7) || m == 0x01) { i += 2; continue; }
            i += 2 + ((p[i + 2] << 8) | p[i + 3]);
        }
    }
    return nullptr;
}

bool imgDims(const std::string& path, int& w, int& h) {
    auto it = A.dims.find(path);
    if (it != A.dims.end()) { w = it->second.first; h = it->second.second; return w > 0; }
    std::string data;
    w = h = 0;
    if (A.book && A.book->read(path, data)) imageInfo(data, w, h);
    A.dims[path] = {w, h};
    return w > 0;
}

// A picture from memory as a raylib Image, decoded by the program's own decoder (imgdecode.h) rather than raylib's, whose
// supported formats depend on how the library was built (raylib 6.x leaves JPEG out by default).
Image loadPicture(const unsigned char* data, size_t size, std::string* why) {
    DecodedImage d;
    std::string err;
    if (!decodeImage(data, size, d, err)) { if (why) *why = err; return Image{}; }
    Image im{};
    im.data = d.pixels;
    im.width = d.width;
    im.height = d.height;
    im.mipmaps = 1;
    im.format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
    return im;
}

const Texture2D* imgTexture(const std::string& path) {
    auto it = A.imgTex.find(path);
    if (it == A.imgTex.end()) {
        Texture2D t{};
        std::string data;
        int w, h;
        if (A.book && A.book->read(path, data)) {
            if (const char* ext = imageInfo(data, w, h)) {
                std::string why;
                Image im = loadPicture((const unsigned char*)data.data(), data.size(), &why);
                if (im.data) { t = LoadTextureFromImage(im); UnloadImage(im); SetTextureFilter(t, TEXTURE_FILTER_BILINEAR); if (!t.id) elog::warnOnce("imgtex:" + path, "Image \"" + path + "\" decoded (" + std::to_string(im.width) + "x" + std::to_string(im.height) + ") but could not be uploaded to the graphics card: the image is left out"); }
                else elog::warnOnce("imgdec:" + path, "Image \"" + path + "\" (" + std::to_string(data.size()) + " bytes, " + ext + ") could not be decoded: " + why + " [the image is left out]");
            } else elog::warnOnce("imgfmt:" + path, "Image \"" + path + "\" (" + std::to_string(data.size()) + " bytes) is not a format the reader can show (PNG, JPEG, GIF, BMP): the image is left out");
        } else if (A.book) elog::warnOnce("imgmissing:" + path, "Image \"" + path + "\" is not in the book: the image is left out");
        it = A.imgTex.emplace(path, t).first;
    }
    return it->second.id ? &it->second : nullptr;
}

void clearImages() {
    for (auto& kv : A.imgTex) if (kv.second.id) UnloadTexture(kv.second);
    A.imgTex.clear();
}
}  // namespace app
