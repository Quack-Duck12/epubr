# Build description of this module (read by the makefile). See docs/MODULES.md.
MOD_SHARE := modules_src/common/bookpath.cpp modules_src/common/chapter_flat.cpp src/core/pathutil.cpp third_party/miniz/miniz.c
MOD_LIBS := lexbor
# needed to run: installed next to the program, not in modules/
MOD_CORE := yes
