#include "imgdecode.h"
#include <cstdlib>

// everything stb_image defines stays private to this file, so it cannot clash with the copy inside raylib
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_STDIO
#define STBI_NO_HDR
#define STBI_NO_LINEAR
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_ONLY_GIF
#define STBI_ONLY_BMP
#define STBI_ONLY_TGA
#include "../third_party/stb/stb_image.h"

bool decodeImage(const unsigned char* data, size_t size, DecodedImage& out, std::string& err) {
    out = DecodedImage();
    if (!data || size < 8) { err = "too little data to be a picture"; return false; }
    if (size > 0x7FFFFFFF) { err = "data too large"; return false; }
    int w = 0, h = 0, comp = 0;
    if (size >= 24 && data[0] == 0x89 && data[1] == 'P' && data[2] == 'N' && data[3] == 'G') {   // stb's own reason for a huge PNG is overwritten by later loaders
        unsigned pw = ((unsigned)data[16] << 24) | (data[17] << 16) | (data[18] << 8) | data[19], ph = ((unsigned)data[20] << 24) | (data[21] << 16) | (data[22] << 8) | data[23];
        if (pw > 16384 || ph > 16384) { err = "picture is " + std::to_string(pw) + "x" + std::to_string(ph) + ", beyond the supported 16384 pixels on a side"; return false; }
    }
    if (!stbi_info_from_memory(data, (int)size, &w, &h, &comp)) { err = std::string("not a readable JPEG/PNG/GIF/BMP/TGA picture (") + stbi_failure_reason() + ")"; return false; }
    if (w <= 0 || h <= 0 || w > 16384 || h > 16384) { err = "picture is " + std::to_string(w) + "x" + std::to_string(h) + ", beyond the supported 16384 pixels on a side"; return false; }
    if ((unsigned long long)w * (unsigned long long)h * 4ull > 256ull * 1024 * 1024) { err = "picture would need more than 256 MB decoded"; return false; }
    unsigned char* px = stbi_load_from_memory(data, (int)size, &w, &h, &comp, 4);
    if (!px) { err = std::string("damaged picture (") + stbi_failure_reason() + ")"; return false; }
    out.pixels = px;
    out.width = w;
    out.height = h;
    return true;
}
