// The interface scale of the display the window is on (1.5 for a 150 % display), independent of the raylib version.
// raylib 5.x answered this from GetWindowScaleDPI(); raylib 6.x answers 1.0 unless FLAG_WINDOW_HIGHDPI is set, which
// shrinks the whole interface on a scaled display. EPUBR_SCALE=1.5 in the environment forces a value (0.5 to 4).
#pragma once
float windowScale();
