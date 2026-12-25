// The module loader: finds the modules next to the program, checks them and hands out their interfaces.
#pragma once
#include <string>
#include <vector>
#include "epubr/abi.h"
#include "epubr/mod_format.h"
#include "epubr/mod_layout.h"
#include "epubr/mod_platform.h"
#include "epubr/mod_search.h"
#include "epubr/mod_store.h"

namespace modules {
struct Info {
    std::string name, kind, build, path;
    uint32_t version = 0;
    bool isStatic = false;      // linked into the program instead of loaded from a file
    bool userFolder = false;    // came from the user's own modules folder (settings folder)
    std::string origin;         // "override", "local", "user", "system" (where it was found), "plugins" (user plug-in folder), "built in"
    const EpubrModuleInfo* info = nullptr;
    std::string trust;           // "shipped", "external" ... ("" for a built-in one)
    int (*shutdownChecked)(void) = nullptr;
    void (*shutdownFn)(void) = nullptr;   // only set when the descriptor's advertised size covers the field
};

// Stage 1 loads the platform module (needed before the log can be opened); stage 2 loads everything else.
// Both return false with a text for the user when a required module is missing or unusable.
bool loadPlatform(std::string& fatal);
// interactive = false (--modules-info, --help): modules that need approval are reported and not loaded, no dialog is shown.
// false with an empty `fatal`: the user chose Exit at the module warning (exitRequested()).
bool loadRest(std::string& fatal, bool interactive = true);
bool exitRequested();
// Records files of a modules folder as shipped with this version (used by the build and the release scripts).
bool writeManifest(const std::string& dir, const std::vector<std::string>& files, std::string& err);
// Calls the shutdown function of every accepted module, once, in the reverse order of acceptance (so a module is shut
// down before the modules it was loaded after). A module that was refused is never shut down; calling this again does nothing.
void shutdown();                 // calls each accepted module's shutdown once, newest first; safe to call again
void showFatal(const std::string& text);   // a message the user sees even before any window exists
bool ready();                    // every required module is loaded

const EpubrPlatformApi* platform();
const EpubrStoreApi* store();
const EpubrLayoutApi* layout();
const std::vector<const EpubrFormatApi*>& formats();
const EpubrFormatApi* formatFor(const std::string& path);     // by file extension; null if none can open it
const std::vector<const EpubrSearchApi*>& searchProviders();
const EpubrSearchApi* search();                                // the provider chosen in the settings (or the first), null if none

void setSetting(const std::string& key, const std::string& value);   // visible to modules through HostApi::setting
std::string setting(const std::string& key);

const std::vector<Info>& list();
std::string describe();                                        // for --modules-info and the log
std::string folder();                                          // the folder the modules are looked for first ("(built in)" for a static build)
}  // namespace modules
