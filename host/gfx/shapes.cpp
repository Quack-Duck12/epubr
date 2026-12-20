#include "shapes.h"
#include <algorithm>

void rr(Rectangle r, float rad, Color c) {
    if (r.width <= 0 || r.height <= 0) return;
    DrawRectangleRounded(r, std::min(1.0f, rad * 2 / std::min(r.width, r.height)), 8, c);
}
void rrl(Rectangle r, float rad, float th, Color c) {
    if (r.width <= 0 || r.height <= 0) return;
#if defined(RAYLIB_VERSION_MAJOR) && RAYLIB_VERSION_MAJOR >= 6
    // raylib 6.x draws this outline inside the rectangle, 5.x drew it outside. Every border in the program was designed
    // for outside, so grow the rectangle by the line width to get the same picture with either version.
    r.x -= th; r.y -= th; r.width += 2 * th; r.height += 2 * th; rad += th;
#endif
    DrawRectangleRoundedLinesEx(r, std::min(1.0f, rad * 2 / std::min(r.width, r.height)), 8, th, c);
}
