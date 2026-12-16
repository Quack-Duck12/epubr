// Rounded rectangles drawn the same way with every raylib version.
#pragma once
#include "raylib.h"

// filled, corner radius rad in pixels
void rr(Rectangle r, float rad, Color c);
// outline of thickness th that lies OUTSIDE r (r is the rectangle it surrounds): raylib 5.x drew it that way, raylib 6.x
// draws it inside, which made every border one line-width smaller on each side
void rrl(Rectangle r, float rad, float th, Color c);
