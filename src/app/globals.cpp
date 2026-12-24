#include "app.h"

namespace app {

const Theme BUILTIN_THEMES[4] = {
    {{251, 250, 246, 255}, {34, 34, 36, 255}, {140, 140, 136, 255}, {176, 78, 42, 255}, {240, 238, 231, 255}, "Paper"},
    {{244, 236, 216, 255}, {67, 52, 34, 255}, {150, 130, 104, 255}, {160, 82, 36, 255}, {234, 224, 198, 255}, "Sepia"},
    {{22, 24, 29, 255}, {200, 203, 211, 255}, {104, 108, 118, 255}, {224, 138, 92, 255}, {30, 33, 40, 255}, "Night"},
    {{0, 0, 0, 255}, {190, 190, 190, 255}, {110, 110, 110, 255}, {230, 160, 60, 255}, {22, 22, 22, 255}, "Black"},
};
std::vector<Theme> THEMES(BUILTIN_THEMES, BUILTIN_THEMES + 4);
// replaced by the theme files at start
const float COLEM[3] = {28.f, 34.f, 44.f};
App A;
std::vector<std::string> themeErrors;
const char* SORTS[5] = {"Recent", "Added", "Title", "Author", "Progress"};
const char* DIMS[4] = {"Status", "Category", "Tags", "Series"};

}  // namespace app
