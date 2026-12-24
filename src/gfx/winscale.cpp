#include "winscale.h"
#include <algorithm>
#include <cstdlib>
#include <string>
#include "raylib.h"
#include "pathutil.h"

// raylib's own GLFW is built into libraylib; its monitor scale is what GetWindowScaleDPI() used to report.
extern "C" {
struct GLFWmonitor;
GLFWmonitor** glfwGetMonitors(int* count);
void glfwGetMonitorContentScale(GLFWmonitor* monitor, float* xscale, float* yscale);
}

float windowScale() {
    static const float forced = [] {   // EPUBR_SCALE=1.5 forces the interface scale (for a display that reports it wrongly)
        std::string v = pu::getenvUtf8("EPUBR_SCALE");
        float f = v.empty() ? 0.0f : (float)atof(v.c_str());
        return (f >= 0.5f && f <= 4.0f) ? f : 0.0f;
    }();
    if (forced > 0) return forced;
    float s = std::max(1.0f, GetWindowScaleDPI().x);
    int n = 0;
    GLFWmonitor** m = glfwGetMonitors(&n);
    if (m && n > 0) {   // the monitor the window is on; the larger of this and raylib's answer, so either raylib version works
        int cur = GetCurrentMonitor();
        float sx = 1, sy = 1;
        glfwGetMonitorContentScale(m[cur >= 0 && cur < n ? cur : 0], &sx, &sy);
        s = std::max(s, sx);
    }
    return s;
}
