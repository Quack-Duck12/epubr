# Build description of this module (read by the makefile). See docs/MODULES.md.
MOD_SHARE := modules_src/common/library_util.cpp src/core/pathutil.cpp
MOD_LIBS := sqlite
# needed to run: installed next to the program, not in modules/
MOD_CORE := yes
