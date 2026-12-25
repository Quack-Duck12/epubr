# Build description of this module (read by the makefile). See docs/MODULES.md.
MOD_OS := Windows
MOD_LIBS := -lcomdlg32 -lshell32 -lole32
# needed to run: installed next to the program, not in modules/
MOD_CORE := yes
