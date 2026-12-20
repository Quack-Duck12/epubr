// elog::Op: one logged operation (start, one end line, forgotten-end warning). It only uses the plain log functions, so
// the program and every separately built module can share this file.
#include "log.h"

#include <atomic>

namespace elog {
namespace {
std::atomic<int> g_opSeq{0};
}

Op::Op(const std::string& name, const std::string& detail, bool routine) : id_(++g_opSeq), name_(name), t0_(std::chrono::steady_clock::now()), routine_(routine) {
    elog::debug(line("start" + (detail.empty() ? std::string() : ": " + detail)));
}
std::string Op::line(const std::string& m) const { return "#" + std::to_string(id_) + " " + name_ + " " + m; }
void Op::debug(const std::string& m) const { elog::debug("#" + std::to_string(id_) + " " + m); }
void Op::info(const std::string& m) const { elog::info("#" + std::to_string(id_) + " " + m); }
void Op::warn(const std::string& m) const { elog::warn("#" + std::to_string(id_) + " " + m); }
void Op::error(const std::string& m) const { elog::error("#" + std::to_string(id_) + " " + m); }
void Op::done(const std::string& detail) {
    if (ended_) return;
    ended_ = true;
    long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0_).count();
    std::string m = line("done in " + std::to_string(ms) + " ms" + (detail.empty() ? std::string() : ": " + detail));
    if (routine_) elog::debug(m); else elog::info(m);
}
void Op::fail(const std::string& reason, const std::string& outcome) {
    if (ended_) return;
    ended_ = true;
    long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0_).count();
    elog::error(line("failed after " + std::to_string(ms) + " ms: " + reason + (outcome.empty() ? std::string() : " [" + outcome + "]")));
}
Op::~Op() {
    if (!ended_) elog::warn(line("ended without a result (a code path did not report done or fail)"));
}

}  // namespace elog
