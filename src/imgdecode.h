// Decodes JPEG, PNG, GIF (first frame), BMP and TGA from memory into 8-bit RGBA, with stb_image compiled into the
// program itself. The program no longer depends on which image formats the raylib library was built with: raylib 6.x
// ships with JPEG switched off (SUPPORT_FILEFORMAT_JPG 0), which silently removed every JPEG cover and book image.
// The pixels are malloc'ed; release them with std::free (or hand them to raylib's UnloadImage, which frees the same way).
#pragma once
#include <cstddef>
#include <string>

struct DecodedImage {
    unsigned char* pixels = nullptr;   // width * height * 4 bytes, RGBA
    int width = 0, height = 0;
};

// false with the reason in err when the data is not a picture this can read, is damaged, or is absurdly large
// (more than 16384 pixels on a side, or more than 256 MB decoded), checked before anything is allocated.
bool decodeImage(const unsigned char* data, size_t size, DecodedImage& out, std::string& err);
