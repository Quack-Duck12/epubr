# ========================
# Shell selection (Windows)
# ========================
# The Windows commands below (if not exist, del, mkdir ...) are written for cmd.exe. If an sh.exe is on PATH
# (Git, MSYS ...) make would pick it instead and plain commands fail with "CreateProcess(echo ...) failed".
ifeq ($(OS),Windows_NT)
    SHELL := cmd.exe
    .SHELLFLAGS := /c
endif

# ========================
# Project configuration
# ========================
# epubr is a small program plus modules (modules/epubr_<name>.dll or .so) that it loads at start:
# platform (operating system), store (library database), format (EPUB), layout and the search sites.
#   make                      the program and all modules
#   make STATIC_MODULES=1     one single executable with the modules built in (tests, debugging)
TARGET_BASE := epubr
CC  := gcc
CXX := g++
WINDRES ?= windres
# llvm-mingw has no plain gcc/g++/windres, only the x86_64-w64-mingw32- names: use them when gcc is not on the PATH.
ifeq ($(OS),Windows_NT)
    ifeq ($(strip $(shell where gcc 2>nul)),)
        ifneq ($(strip $(shell where x86_64-w64-mingw32-gcc 2>nul)),)
            CC  := x86_64-w64-mingw32-gcc
            CXX := x86_64-w64-mingw32-g++
            WINDRES := x86_64-w64-mingw32-windres
        endif
    endif
endif
OBJ_BASE_DIR := obj
DIST_DIR := dist

# Add your custom libraries here (e.g., -lglfw3 -lbox2d)
CUSTOM_LIBS  :=
# Add your custom compiler flags here (e.g., -Wno-missing-field-initializers for using raymath.h in c++)
CUSTOM_FLAGS := -DMINIZ_NO_ARCHIVE_WRITING_APIS -DMINIZ_NO_TIME -DLEXBOR_STATIC

# ========================
# Language standard selection
# ========================
C_STD   ?= gnu11
CXX_STD ?= c++17 # C++ standard (c++98, c++11, c++14, c++17, c++20, c++23)

# ========================
# Configurable compiler flags (true/false)
# ========================
WALL      := $(or $(WALL),true)   # Enable all common warnings (-Wall)
WERROR    := $(or $(WERROR),false) # Treat warnings as errors (-Werror)
WEXTRA    := $(or $(WEXTRA),true) # Enable extra warnings beyond -Wall (-Wextra)
WPEDANTIC := $(or $(WPEDANTIC),false) # Enforce strict ISO C/C++ compliance (-Wpedantic)
WSHADOW   := $(or $(WSHADOW),false) # Warn when a local variable shadows another variable (-Wshadow)

# Build the warning flags
WARNING_FLAGS := $(if $(filter true,$(WALL)),-Wall) \
                 $(if $(filter true,$(WERROR)),-Werror) \
                 $(if $(filter true,$(WEXTRA)),-Wextra) \
                 $(if $(filter true,$(WPEDANTIC)),-Wpedantic) \
                 $(if $(filter true,$(WSHADOW)),-Wshadow)

# Build the standard flags
STD_FLAGS := -std=$(C_STD)
CXX_STD_FLAGS := -std=$(CXX_STD)

# ========================
# OS detection
# ========================
ifeq ($(OS),Windows_NT)
    PLATFORM := Windows
else
    UNAME_S := $(shell uname -s)
    ifeq ($(UNAME_S),Linux)
        PLATFORM := Linux
    else ifeq ($(UNAME_S),Darwin)
        PLATFORM := macOS
    else
        PLATFORM := Unknown
    endif
endif
ifeq ($(PLATFORM),Unknown)
$(error Unsupported platform: $(UNAME_S))
endif

# ========================
# Parallel build: all processors by default. "make JOBS=2" or "make -j2" chooses another number, JOBS=1 is serial.
# ========================
ifeq ($(PLATFORM),Windows)
    JOBS ?= $(or $(NUMBER_OF_PROCESSORS),1)
else
    JOBS ?= $(or $(shell nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null),1)
endif
# only in the top make (sub-makes share its job slots), and never over a -j given on the command line
ifeq ($(MAKELEVEL),0)
    ifeq ($(filter -j%,$(MAKEFLAGS)),)
        MAKEFLAGS += -j$(JOBS)
    endif
endif
# "make clean build" and the like must run one goal after the other, or cleaning would race the build
ifneq ($(filter clean clean-output purge module-clean lexbor sqlite,$(MAKECMDGOALS)),)
    ifneq ($(words $(MAKECMDGOALS)),1)
.NOTPARALLEL:
    endif
endif

# ========================
# Parallel build: one job per processor unless -j is given. JOBS=n changes the number (JOBS=1: one at a time).
# ========================
ifeq ($(PLATFORM),Windows)
    JOBS ?= $(NUMBER_OF_PROCESSORS)
else
    JOBS ?= $(shell nproc 2>/dev/null || sysctl -n hw.ncpu 2>/dev/null)
endif
# an on-request library named together with other goals: both would rewrite the same manifest at once
ifneq ($(filter epubr_% modules/epubr_% build/debug/%,$(MAKECMDGOALS)),)
    ifneq ($(words $(MAKECMDGOALS)),1)
.NOTPARALLEL:
    endif
endif
# only the outermost make: the ones it starts share its job slots
ifeq ($(MAKELEVEL),0)
    ifeq ($(filter -j%,$(MAKEFLAGS)),)
        MAKEFLAGS += -j$(or $(strip $(JOBS)),1)
    endif
endif
# "make clean build" and the like must run in the order written
ifneq ($(filter clean clean-output purge module-clean lexbor sqlite,$(MAKECMDGOALS)),)
    ifneq ($(words $(MAKECMDGOALS)),1)
.NOTPARALLEL:
    endif
endif

# ========================
# Build mode default
# ========================
# The goals decide the mode (there is no second make process): debug and debug-run build in debug mode, test in the
# single-executable configuration; the command line (MODE=..., STATIC_MODULES=1) always wins.
ifneq ($(filter debug debug-run,$(MAKECMDGOALS)),)
    MODE := debug
else
    MODE ?= release
endif
ifneq ($(filter test,$(MAKECMDGOALS)),)
    STATIC_MODULES := 1
endif
STATIC_MODULES ?=

# Where the finished program and libraries go: release next to the sources (as always), debug in build/debug/, so the two
# never overwrite each other.
DEBUG_OUT := build/debug
OUT := $(if $(filter debug,$(MODE)),$(DEBUG_OUT)/)
CORE_DIR := $(if $(OUT),$(DEBUG_OUT),.)
MOD_DIR := $(OUT)modules

# OS-specific object directory with build mode
OBJ_DIR := $(OBJ_BASE_DIR)/$(PLATFORM)/$(MODE)$(if $(STATIC_MODULES),-static)

# ========================
# OS-specific shell commands
# ========================
ifeq ($(PLATFORM),Windows)
    TARGET := $(OUT)$(TARGET_BASE).exe
    MODEXT := .dll
    PLATFORM_MODULE := platform_win
    MKDIR_FN   = if not exist "$(1)" mkdir "$(1)"
    RMEXE_CMD  = if exist "$(subst /,\,$(TARGET))" del /q "$(subst /,\,$(TARGET))"
    RUN_CMD    = "$(CURDIR)/$(TARGET)"
    PLATFORM_LIBS := -lopengl32 -lgdi32 -lwinmm -lcomdlg32 -lshell32 -lole32 -static -mwindows
    PIC :=
else
    TARGET := $(OUT)$(TARGET_BASE)
    MODEXT := .so
    PLATFORM_MODULE := platform_linux
    MKDIR_FN   = mkdir -p "$(1)"
    RMEXE_CMD  = rm -f "$(TARGET)"
    RUN_CMD    = "$(CURDIR)/$(TARGET)"
    PLATFORM_LIBS := -lGL -lm -lpthread -ldl -lrt -lX11
    PIC := -fPIC
endif
MKDIR_CMD = $(call MKDIR_FN,$(OBJ_DIR))

# ========================
# Include + lib paths
# ========================
INCLUDES := -I"$(CURDIR)/include" -I"$(CURDIR)/third_party" -I"$(CURDIR)/third_party/lexbor" -I"$(CURDIR)/third_party/sqlite" -I"$(CURDIR)/third_party/tinycthread" -I"$(CURDIR)/src/app"
LIBDIRS := -L"$(CURDIR)/lib/$(PLATFORM)" -L"$(CURDIR)/lib"
# lexbor and SQLite are built position independent (they end up inside the module libraries)
# (on Windows the libraries are not position independent code, so the ones in lib/Windows are used as they are)
LIBSUF := $(if $(filter Windows,$(PLATFORM)),,_pic)
LEXLIB := -llexbor$(LIBSUF)
SQLLIB := -lsqlite3$(LIBSUF)
HOST_LIBS := $(LIBDIRS) -lraylib $(if $(STATIC_MODULES),$(LEXLIB) $(SQLLIB)) $(CUSTOM_LIBS) $(PLATFORM_LIBS)

# ========================
# Build mode selection
# ========================
ifeq ($(MODE),debug)
    OPT := -Og -g -D_DEBUG
endif
ifeq ($(MODE),release)
    OPT := -O2 -DNDEBUG
endif
MODE_DEFS := $(if $(STATIC_MODULES),-DEPUBR_STATIC_MODULES)
# -MMD -MP: every object remembers the headers it used, so editing a header rebuilds what depends on it
DEPFLAGS := -MMD -MP
CFLAGS   := $(STD_FLAGS) $(WARNING_FLAGS) $(CUSTOM_FLAGS) $(OPT) $(DEPFLAGS)
CXXFLAGS := $(CXX_STD_FLAGS) $(WARNING_FLAGS) $(CUSTOM_FLAGS) $(OPT) $(MODE_DEFS) $(DEPFLAGS)
# modules: position independent, only the entry point is visible
MOD_FLAGS := $(PIC) -fvisibility=hidden -fvisibility-inlines-hidden

# ========================
# Sources and module discovery
# ========================
# rwildcard <dir> <pattern>: files below a folder, at any depth (works with cmd.exe, no external tools)
rwildcard = $(foreach d,$(wildcard $(1:=/*)),$(call rwildcard,$(d),$(2)) $(filter $(subst *,%,$(2)),$(d)))

# The program: everything in src/, plus a few helpers shared with the modules (modules_src/common).
MODSRC := modules_src
COMMON_HOST := bookpath chapter_flat library_util log_op
HOST_CPP := $(sort $(call rwildcard,src,*.cpp) $(addprefix $(MODSRC)/common/,$(addsuffix .cpp,$(COMMON_HOST))))
HOST_C := third_party/miniz/miniz.c third_party/tinycthread/tinycthread.c

# A module is a folder under modules_src/ that contains sources (modules_src/common is not a module: it holds helpers).
# Dropping a new folder there is all it takes: it is found, compiled (every .cpp/.c below it, any depth) and linked into
# modules/epubr_<folder>.dll|.so. An optional module.mk in the folder (a makefile fragment) can set:
#   MOD_SHARE   extra source files (paths from the project root) compiled into this module, e.g. helpers from modules_src/common
#   MOD_LIBS    libraries: the words lexbor and sqlite, or linker flags such as -lshell32
#   MOD_OS      the platforms it is for (Windows Linux macOS); default: all
#   MOD_DEFAULT no = not part of a normal build (make modules/epubr_<folder>.so builds it on request)
# Every module also gets modules_src/common/{module_support,log_shim,log_op}.cpp. See docs/MODULES.md.
MOD_BASE := $(MODSRC)/common/module_support.cpp $(MODSRC)/common/log_shim.cpp $(MODSRC)/common/log_op.cpp
MOD_CANDIDATES := $(patsubst $(MODSRC)/%/,%,$(wildcard $(MODSRC)/*/))
ALL_MODS := $(sort $(foreach m,$(filter-out common,$(MOD_CANDIDATES)),$(if $(call rwildcard,$(MODSRC)/$(m),*.cpp) $(call rwildcard,$(MODSRC)/$(m),*.c),$(m))))

# ---- module.mk checks: a mistake is reported, never silently ignored. Goals that build nothing skip them, so that a
# broken module.mk cannot stop "make clean".
VALIDATE := $(filter-out clean clean-output purge help info,$(or $(MAKECMDGOALS),all))
MOD_KNOWN := $(filter MOD_%,$(.VARIABLES)) MOD_SHARE MOD_LIBS MOD_OS MOD_DEFAULT MOD_CORE MOD_KNOWN
mod_error = $(error $(MODSRC)/$(1)/module.mk: $(2))
check_yes_no = $(if $(filter-out 1,$(words $($(2))))$(filter-out yes no,$($(2))),$(call mod_error,$(1),$(2) must be yes or no (it is "$($(2))")))
check_share = $(if $(filter %.c %.cpp,$(2)),$(if $(wildcard $(2)),,$(call mod_error,$(1),MOD_SHARE file not found: $(2) (paths start at the project root))),$(call mod_error,$(1),MOD_SHARE takes .c and .cpp files only: $(2)))
check_lib = $(if $(wildcard $(2)),,$(call mod_error,$(1),unknown MOD_LIBS word "$(2)" (use lexbor or sqlite or a linker flag such as -lm or a library file)))
define check_module
$(if $(filter-out $(MOD_KNOWN),$(filter MOD_%,$(.VARIABLES))),$(call mod_error,$(1),unknown setting $(filter-out $(MOD_KNOWN),$(filter MOD_%,$(.VARIABLES))) (the settings are MOD_OS MOD_DEFAULT MOD_CORE MOD_SHARE MOD_LIBS)))
$(call check_yes_no,$(1),MOD_DEFAULT)
$(call check_yes_no,$(1),MOD_CORE)
$(if $(filter-out Windows Linux macOS,$(MOD_OS)),$(call mod_error,$(1),unknown MOD_OS value "$(filter-out Windows Linux macOS,$(MOD_OS))" (use Windows Linux macOS; case matters)))
$(foreach f,$(MOD_SHARE),$(call check_share,$(1),$(f)))
$(if $(filter -framework,$(MOD_LIBS)),,$(foreach l,$(filter-out lexbor sqlite -%,$(MOD_LIBS)),$(call check_lib,$(1),$(l))))
endef

define LOAD_MODULE
MOD_SHARE :=
MOD_LIBS :=
MOD_OS :=
MOD_DEFAULT := yes
MOD_CORE := no
-include $(MODSRC)/$(1)/module.mk
$$(if $$(VALIDATE),$$(call check_module,$(1)))
mod_$(1)_CPP := $$(sort $$(call rwildcard,$(MODSRC)/$(1),*.cpp))
mod_$(1)_C := $$(sort $$(call rwildcard,$(MODSRC)/$(1),*.c))
mod_$(1)_SHARE := $$(MOD_SHARE)
mod_$(1)_LIBS := $$(MOD_LIBS)
mod_$(1)_OS := $$(MOD_OS)
mod_$(1)_DEFAULT := $$(MOD_DEFAULT)
mod_$(1)_CORE := $$(MOD_CORE)
endef
$(foreach m,$(ALL_MODS),$(eval $(call LOAD_MODULE,$(m))))

os_ok = $(if $(mod_$(1)_OS),$(filter $(PLATFORM),$(mod_$(1)_OS)),yes)
OS_MODS := $(foreach m,$(ALL_MODS),$(if $(call os_ok,$(m)),$(m)))                       # usable on this platform
MODS := $(foreach m,$(OS_MODS),$(if $(filter yes,$(mod_$(m)_DEFAULT)),$(m)))           # built by default

NO_MODULE_GOALS := print-core module-clean module-info clean clean-output purge help info lexbor sqlite
ifeq ($(strip $(MODS)),)
ifneq ($(filter-out $(NO_MODULE_GOALS),$(or $(MAKECMDGOALS),all)),)
$(error No modules found for $(PLATFORM) in $(MODSRC)/. A module is a folder there that contains .cpp files; see docs/MODULES.md)
endif
endif

ifneq ($(STATIC_MODULES),)
# One executable: every usable module's own sources join the program (registered at start-up by EPUBR_MODULE_ENTRY); the
# helpers modules share with the program are already in it; the module-side shims are only for separately built modules.
STATIC_OWN_CPP := $(sort $(foreach m,$(OS_MODS),$(mod_$(m)_CPP)))
STATIC_SHARE := $(sort $(foreach m,$(OS_MODS),$(mod_$(m)_SHARE)))
HOST_CPP := $(sort $(HOST_CPP) $(STATIC_OWN_CPP) $(filter-out $(MODSRC)/common/module_support.cpp $(MODSRC)/common/log_shim.cpp,$(filter %.cpp,$(STATIC_SHARE))))
HOST_C := $(sort $(HOST_C) $(filter %.c,$(STATIC_SHARE)) $(foreach m,$(OS_MODS),$(mod_$(m)_C)))
endif

# ---- build output: one tagged line per step. V=1 also shows the full commands; -s prints only warnings and errors.
Q := $(if $(filter 1,$(V)),,@)
silent = $(findstring s,$(filter-out --%,$(firstword -$(MAKEFLAGS))))
say = $(if $(silent),,$(info [$(1)] $(2)))
# the tag (and module name) for an object folder
tag_of = $(if $(filter m_%,$(notdir $(1))),MODULE,$(if $(filter tool,$(notdir $(1))),TOOL,APP))
who_of = $(if $(filter m_%,$(notdir $(1))), ($(patsubst m_%,%,$(notdir $(1)))))

# ---- configuration stamps: a file holding the settings something was built with. It is rewritten only when they differ,
# so whatever depends on it is rebuilt exactly then (a flag, MOD_LIBS or MOD_SHARE changed; a comment in module.mk did not).
ifeq ($(filter 4.2% 4.3% 4.4% 5.%,$(MAKE_VERSION)),)
$(error GNU make 4.2 or newer is required, this is $(MAKE_VERSION))
endif
# FORCE is the first rule in this file, so say what a bare "make" builds
.DEFAULT_GOAL := all
.PHONY: FORCE
FORCE:
same = $(and $(findstring [$(1)],[$(2)]),$(findstring [$(2)],[$(1)]))
# in a recipe: $(call write_stamp,text)
# never under make -n or -q: a dry run must not record settings that nothing was built with
dry_run = $(findstring n,$(filter-out --%,$(firstword -$(MAKEFLAGS))))$(findstring q,$(filter-out --%,$(firstword -$(MAKEFLAGS))))
# (strip: make 4.3 can leave the final newline on what $(file <) reads, GNU bug 58497)
write_stamp = $(if $(dry_run)$(call same,$(strip $(if $(wildcard $@),$(file <$@))),$(strip $(1))),,$(file >$@,$(1)))
# $(1) = object folder, $(2) = the extra flags its objects get
define COMPILE_STAMP
$(1)/.compile: FORCE | $(1)
	@$$(call write_stamp,$$(CC) $$(CXX) $$(CFLAGS) $$(CXXFLAGS) $(2) $$(INCLUDES))
endef
# $(1) = stamp file, $(2) = its folder, $(3) = names of the variables that describe the link
define LINK_STAMP
$(1): FORCE | $(2)
	@$$(call write_stamp,$$(CXX) $(foreach v,$(3),$$($(v))))
endef

# A rule for one object. $(1) object folder, $(2) source, $(3) extra flags.
define CXX_OBJ
$(1)/$(basename $(notdir $(2))).o: $(2) $(1)/.compile | $(1)
	@$$(call say,$(call tag_of,$(1)),Compiling C++ $$<$(call who_of,$(1)))
	$$(Q)$$(CXX) $$(CXXFLAGS) $(3) $$(INCLUDES) -c "$$<" -o "$$@"
endef
define C_OBJ
$(1)/$(basename $(notdir $(2))).o: $(2) $(1)/.compile | $(1)
	@$$(call say,$(call tag_of,$(1)),Compiling C $$<$(call who_of,$(1)))
	$$(Q)$$(CC) $$(CFLAGS) $(3) $$(INCLUDES) -c "$$<" -o "$$@"
endef
# the same file name twice in one object folder would silently clash
check_unique = $(if $(filter-out $(words $(sort $(notdir $(1)))),$(words $(notdir $(1)))),$(error Two source files have the same name in one build: $(1)))

HOST_OBJS := $(addprefix $(OBJ_DIR)/,$(notdir $(HOST_CPP:.cpp=.o) $(HOST_C:.c=.o)))
$(call check_unique,$(HOST_CPP) $(HOST_C))
# Embed the Windows icon in the executable for Windows Explorer.
ifeq ($(PLATFORM),Windows)
    RESOURCE_OBJECT := $(OBJ_DIR)/epubr_icon.o
    HOST_OBJS += $(RESOURCE_OBJECT)
endif

empty :=
space := $(empty) $(empty)
define newline


endef
ifeq ($(PLATFORM),Windows)
    RMLEX_CMD = if exist "lib\$(PLATFORM)\liblexbor$(LIBSUF).a" del /q "lib\$(PLATFORM)\liblexbor$(LIBSUF).a"
else
    RMLEX_CMD = rm -f "lib/$(PLATFORM)/liblexbor$(LIBSUF).a"
endif

.PHONY: print-modules print-core all build debug release run clean clean-output help info debug-run purge lexbor sqlite mods mods-copy exe-copy test build-info

# ========================
# Targets
#	build/release/debug compile; run variants also launch the executable.
# ========================
all: build

build: build-info exe-copy $(if $(STATIC_MODULES),,mods-copy)
	@$(call say,DONE,$(TARGET)$(if $(STATIC_MODULES),, and its modules) up to date ($(MODE)))

mods: module

# debug / release only choose the mode (see "Build mode default" above)
debug: build

release: build

run: build
	@$(info )
	@$(info Running $(TARGET)...)
	@$(RUN_CMD)

debug-run: build
	@$(info )
	@$(info Running debug $(TARGET)...)
	@$(RUN_CMD)

info:
	@$(info )
	@$(info ============================)
	@$(info Platform: $(PLATFORM))
	@$(info C Standard: $(C_STD))
	@$(info C++ Standard: $(CXX_STD))
	@$(info Warning Flags: $(WARNING_FLAGS))
	@$(info ============================)

# The modules a normal build produces (one line): the release scripts use this list, so adding a module folder is enough.
print-modules:
	@$(info $(MODS))

build-info:
	@$(if $(silent),,$(info ))
	@$(if $(silent),,$(info ============================))
	@$(if $(silent),,$(info Build Mode: $(MODE), output in $(if $(OUT),$(DEBUG_OUT)/,the project folder)$(if $(STATIC_MODULES), (single executable, modules built in), (program + modules folder))))
	@$(if $(silent),,$(info Platform: $(PLATFORM)))
	@$(if $(silent),,$(info C Standard: $(C_STD)))
	@$(if $(silent),,$(info C++ Standard: $(CXX_STD)))
	@$(if $(silent),,$(info Warning Flags: $(WARNING_FLAGS)))
	@$(if $(silent),,$(info Object Dir: $(OBJ_DIR)))
	@$(if $(silent),,$(info Jobs: $(JOBS) (default; -j or JOBS= changes it)))
	@$(if $(silent),,$(info ============================))

# ========================
# lexbor (HTML + CSS parser, Apache-2.0, see third_party/lexbor/LICENSE and NOTICE)
# Built once into lib/<platform>/liblexbor_pic.a on Linux (position independent, for the modules), then reused.
# "make lexbor" rebuilds it.
# ========================
LEX_DIR := third_party/lexbor
include $(LEX_DIR)/sources.mk
ifeq ($(PLATFORM),Windows)
    LEX_SRC := $(LEX_SRC_COMMON) $(LEX_SRC_WINDOWS_NT)
    LEX_PORT := windows_nt
else
    LEX_SRC := $(LEX_SRC_COMMON) $(LEX_SRC_POSIX)
    LEX_PORT := posix
endif
LEX_OBJ_DIR := $(OBJ_BASE_DIR)/$(PLATFORM)/lexbor$(LIBSUF)
LEX_LIB := lib/$(PLATFORM)/liblexbor$(LIBSUF).a
LEX_CFLAGS := -std=gnu11 -O2 -DNDEBUG -DLEXBOR_STATIC -w $(PIC) -MMD -MP -I"$(CURDIR)/$(LEX_DIR)" -I"$(CURDIR)/$(LEX_DIR)/lexbor/ports/$(LEX_PORT)"
LEX_OBJS := $(foreach s,$(LEX_SRC),$(LEX_OBJ_DIR)/$(subst /,_,$(basename $(s))).o)

define LEX_RULE
$(LEX_OBJ_DIR)/$(subst /,_,$(basename $(1))).o: $(LEX_DIR)/$(1) | $(LEX_OBJ_DIR)
	@$$(call say,LIB,Compiling C $$<)
	$$(Q)$$(CC) $$(LEX_CFLAGS) -c "$$<" -o "$$@"
endef
$(foreach s,$(LEX_SRC),$(eval $(call LEX_RULE,$(s))))

$(LEX_OBJ_DIR):
	@$(call MKDIR_FN,$(LEX_OBJ_DIR))

# -MMD -MP wrote a .d file next to every object: a changed lexbor header rebuilds exactly the objects that include it
# (and, through them, the archive). Without .d files yet (a clean tree) everything is built anyway.
-include $(wildcard $(LEX_OBJ_DIR)/*.d)

# one short ar call per object keeps every command line short (Windows has a tight limit)
$(LEX_LIB): $(LEX_OBJS)
	@$(call say,LIB,Archiving $(LEX_LIB))
	@$(RMLEX_CMD)
	$(foreach o,$(LEX_OBJS),$(Q)$(AR) rcs "$@" "$(o)"$(newline))

lexbor:
	@$(RMLEX_CMD)
	@$(MAKE) $(LEX_LIB)

# ========================
# SQLite (public domain), built once into lib/<platform>/libsqlite3_pic.a. "make sqlite" rebuilds it.
# ========================
SQL_DIR := third_party/sqlite
SQL_OBJ_DIR := $(OBJ_BASE_DIR)/$(PLATFORM)/sqlite$(LIBSUF)
SQL_OBJ := $(SQL_OBJ_DIR)/sqlite3.o
SQL_LIB := lib/$(PLATFORM)/libsqlite3$(LIBSUF).a
SQL_CFLAGS := -O2 -DNDEBUG -w $(PIC) -DSQLITE_THREADSAFE=0 -DSQLITE_OMIT_LOAD_EXTENSION=1 -DSQLITE_DEFAULT_FOREIGN_KEYS=1 -DSQLITE_DQS=0 \
    -DSQLITE_OMIT_DEPRECATED=1 -DSQLITE_OMIT_SHARED_CACHE=1 -DSQLITE_DEFAULT_MEMSTATUS=0 -DSQLITE_USE_ALLOCA=1 -DSQLITE_LIKE_DOESNT_MATCH_BLOBS=1

$(SQL_OBJ): $(SQL_DIR)/sqlite3.c $(SQL_DIR)/sqlite3.h | $(SQL_OBJ_DIR)
	@$(call say,LIB,Compiling SQLite (once; about half a minute))
	$(Q)$(CC) $(SQL_CFLAGS) -c "$<" -o "$@"

ifeq ($(PLATFORM),Windows)
RMSQL_CMD = if exist "lib\$(PLATFORM)\libsqlite3$(LIBSUF).a" del /q "lib\$(PLATFORM)\libsqlite3$(LIBSUF).a"
else
RMSQL_CMD = rm -f "lib/$(PLATFORM)/libsqlite3$(LIBSUF).a"
endif
$(SQL_OBJ_DIR):
	@$(call MKDIR_FN,$(SQL_OBJ_DIR))

$(SQL_LIB): $(SQL_OBJ)
	@$(RMSQL_CMD)
	@$(call say,LIB,Archiving $@)
	$(Q)$(AR) rcs "$@" "$(SQL_OBJ)"

sqlite:
	@$(RMSQL_CMD)
	@$(MAKE) $(SQL_LIB)

# ========================
# The program
# ========================
# Linked inside the object folder (one per mode and link kind), then copied next to the sources, so switching between
# a normal build and STATIC_MODULES=1 always puts the right program in place.
EXE_BUILT := $(OBJ_DIR)/$(notdir $(TARGET))
$(EXE_BUILT): $(HOST_OBJS) $(OBJ_DIR)/.link $(if $(STATIC_MODULES),$(LEX_LIB) $(SQL_LIB))
	@$(call say,LINK,Linking $(TARGET))
	$(Q)$(CXX) $(HOST_OBJS) $(HOST_LIBS) -o "$@"

.PHONY: exe-copy
exe-copy: $(EXE_BUILT) $(if $(OUT),| $(MOD_DIR))
ifeq ($(PLATFORM),Windows)
	@copy /y "$(subst /,\,$(EXE_BUILT))" "$(subst /,\,$(TARGET))" >nul
else
	@cp -f "$(EXE_BUILT)" "$(TARGET)"
endif

$(eval $(call COMPILE_STAMP,$(OBJ_DIR),))
$(eval $(call LINK_STAMP,$(OBJ_DIR)/.link,$(OBJ_DIR),HOST_OBJS HOST_LIBS))

# One rule per source file (so two folders may hold a file of the same name without any search-path guessing).
$(foreach f,$(filter-out $(STATIC_OWN_CPP),$(HOST_CPP)),$(eval $(call CXX_OBJ,$(OBJ_DIR),$(f),)))
$(foreach f,$(HOST_C),$(eval $(call C_OBJ,$(OBJ_DIR),$(f),$(if $(filter $(MODSRC)/%,$(f)),-I"$(CURDIR)/$(patsubst %/,%,$(dir $(f)))"))))
# In a single-executable build the modules' own sources get EPUBR_STATIC_MODULE: their entry points register themselves.
$(foreach f,$(STATIC_OWN_CPP),$(eval $(call CXX_OBJ,$(OBJ_DIR),$(f),-DEPUBR_STATIC_MODULE -I"$(CURDIR)/$(patsubst %/,%,$(dir $(f)))")))

ifeq ($(PLATFORM),Windows)
$(RESOURCE_OBJECT): assets/epubr_icon.rc assets/epubr.ico | $(OBJ_DIR)
	@$(call say,APP,Embedding the application icon)
	$(Q)$(WINDRES) -i assets/epubr_icon.rc -o "$@"
endif

$(OBJ_DIR):
	@$(MKDIR_CMD)

-include $(wildcard $(OBJ_DIR)/*.d)

# ========================
# The modules (shared libraries in modules/)
# ========================
# Built in $(OBJ_DIR)/mods (one folder per mode, like the program) and copied into modules/ on every build, so a debug and a
# release build never leave each other's libraries behind.
MODS_BUILT_DIR := $(OBJ_DIR)/mods
$(MODS_BUILT_DIR):
	@$(call MKDIR_FN,$(MODS_BUILT_DIR))

# $(1) = module name. Each module has its own object folder, so helpers shared by several modules are compiled once per module.
define MODULE_RULES
M_$(1)_DIR := $(OBJ_DIR)/m_$(1)
M_$(1)_SHARE_CPP := $$(sort $(MOD_BASE) $$(filter %.cpp,$$(mod_$(1)_SHARE)))
M_$(1)_SHARE_C := $$(sort $$(filter %.c,$$(mod_$(1)_SHARE)))
M_$(1)_ALL := $$(mod_$(1)_CPP) $$(M_$(1)_SHARE_CPP) $$(mod_$(1)_C) $$(M_$(1)_SHARE_C)
$$(call check_unique,$$(M_$(1)_ALL))
M_$(1)_OBJS := $$(addprefix $$(M_$(1)_DIR)/,$$(addsuffix .o,$$(basename $$(notdir $$(M_$(1)_ALL)))))
M_$(1)_INC := $$(foreach d,$$(sort $$(patsubst %/,%,$$(dir $$(mod_$(1)_CPP) $$(mod_$(1)_C)))),-I"$$(CURDIR)/$$(d)")
M_$(1)_LIBFLAGS := $$(foreach l,$$(mod_$(1)_LIBS),$$(if $$(filter lexbor,$$(l)),$$(LEXLIB),$$(if $$(filter sqlite,$$(l)),$$(SQLLIB),$$(l))))
M_$(1)_LIBDEPS := $$(if $$(filter lexbor,$$(mod_$(1)_LIBS)),$$(LEX_LIB)) $$(if $$(filter sqlite,$$(mod_$(1)_LIBS)),$$(SQL_LIB))
$$(M_$(1)_DIR):
	@$$(call MKDIR_FN,$$(M_$(1)_DIR))
$$(eval $$(call COMPILE_STAMP,$$(M_$(1)_DIR),$$$$(MOD_FLAGS) $$$$(PIC) $$$$(M_$(1)_INC)))
$$(eval $$(call LINK_STAMP,$$(M_$(1)_DIR)/.link,$$(M_$(1)_DIR),M_$(1)_OBJS LIBDIRS M_$(1)_LIBFLAGS))
$$(foreach f,$$(mod_$(1)_CPP),$$(eval $$(call CXX_OBJ,$$(M_$(1)_DIR),$$(f),$$(MOD_FLAGS) $$(M_$(1)_INC))))
$$(foreach f,$$(M_$(1)_SHARE_CPP),$$(eval $$(call CXX_OBJ,$$(M_$(1)_DIR),$$(f),$$(MOD_FLAGS))))
$$(foreach f,$$(mod_$(1)_C) $$(M_$(1)_SHARE_C),$$(eval $$(call C_OBJ,$$(M_$(1)_DIR),$$(f),$$(PIC) -fvisibility=hidden $$(M_$(1)_INC))))
$(MODS_BUILT_DIR)/epubr_$(1)$(MODEXT): $$(M_$(1)_OBJS) $$(M_$(1)_LIBDEPS) $$(M_$(1)_DIR)/.link | $(MODS_BUILT_DIR)
	@$$(call say,LINK,Linking module $(1))
	$$(Q)$$(CXX) -shared $(if $(filter Windows,$(PLATFORM)),-static,-static-libstdc++ -static-libgcc) $$(M_$(1)_OBJS) $$(LIBDIRS) $$(M_$(1)_LIBFLAGS) -o "$$@"
-include $$(wildcard $$(M_$(1)_DIR)/*.d)
endef
ifeq ($(STATIC_MODULES),)
$(foreach m,$(OS_MODS),$(eval $(call MODULE_RULES,$(m))))
endif

MODS_BUILT := $(foreach m,$(MODS),$(MODS_BUILT_DIR)/epubr_$(m)$(MODEXT))
# Core libraries (MOD_CORE := yes) go next to the program, optional modules into modules/. Each of the two folders gets an
# epubr.manifest recording what this build shipped; anything else there needs the user's approval at start.
CORE_MODS := $(foreach m,$(OS_MODS),$(if $(filter yes,$(mod_$(m)_CORE)),$(m)))
libs = $(foreach m,$(1),$(MODS_BUILT_DIR)/epubr_$(m)$(MODEXT))
CORE_BUILT := $(call libs,$(filter $(CORE_MODS),$(MODS)))
OPT_BUILT := $(call libs,$(filter-out $(CORE_MODS),$(MODS)))
# The manifests are written by a small tool of their own, so module builds never build or relink the program.
TOOL_DIR := $(OBJ_DIR)/tool
MANIFEST_TOOL := $(TOOL_DIR)/epubr-manifest$(if $(filter Windows,$(PLATFORM)),.exe)
TOOL_SRC := tools/write_manifest.cpp src/modules/modpolicy.cpp src/core/hash.cpp
$(TOOL_DIR):
	@$(call MKDIR_FN,$(TOOL_DIR))
$(foreach f,$(TOOL_SRC),$(eval $(call CXX_OBJ,$(TOOL_DIR),$(f),)))
$(eval $(call COMPILE_STAMP,$(TOOL_DIR),))
$(MANIFEST_TOOL): $(addprefix $(TOOL_DIR)/,$(notdir $(TOOL_SRC:.cpp=.o))) | $(TOOL_DIR)
	@$(call say,LINK,Linking the manifest tool)
	$(Q)$(CXX) $(filter %.o,$^) $(if $(filter Windows,$(PLATFORM)),-static) -o "$@"
-include $(wildcard $(TOOL_DIR)/*.d)

# $(1) = write | update, $(2) = folder, $(3) = module names
manifest = @"$(CURDIR)/$(MANIFEST_TOOL)" $(1) "$(2)" $(foreach m,$(3),epubr_$(m)$(MODEXT))
core_of = $(filter $(CORE_MODS),$(1))
opt_of = $(filter-out $(CORE_MODS),$(1))

# ---- MODULE=name narrows "make module" and "make module-clean" to one module; other goals ignore it
ONE := $(if $(filter module mods module-clean,$(MAKECMDGOALS)),$(strip $(MODULE)))
ifneq ($(ONE),)
    ifneq ($(words $(ONE)),1)
        $(error MODULE takes one module name, got "$(ONE)")
    endif
    ifeq ($(filter $(ONE),$(OS_MODS)),)
        $(error Unknown module "$(ONE)" for $(PLATFORM). Modules: $(OS_MODS))
    endif
endif
SEL := $(or $(ONE),$(MODS))

print-core:
	@$(info $(filter $(CORE_MODS),$(MODS)))

$(MOD_DIR):
	@$(call MKDIR_FN,$(MOD_DIR))

# compile and link -> copy into place -> record in the manifests
.PHONY: module module-build module-stage module-clean module-info
module-build: $(call libs,$(SEL))

# always copied, so the folders match this build (also after switching between debug and release)
module-stage: module-build | $(MOD_DIR)
ifeq ($(PLATFORM),Windows)
	$(foreach f,$(call libs,$(call core_of,$(SEL))),@copy /y "$(subst /,\,$(f))" "$(subst /,\,$(CORE_DIR))" >nul$(newline))
	$(foreach f,$(call libs,$(call opt_of,$(SEL))),@copy /y "$(subst /,\,$(f))" "$(MOD_DIR)" >nul$(newline))
else
	$(if $(call core_of,$(SEL)),@cp -f $(call libs,$(call core_of,$(SEL))) "$(CORE_DIR)/")
	$(if $(call opt_of,$(SEL)),@cp -f $(call libs,$(call opt_of,$(SEL))) "$(MOD_DIR)/")
endif

# copies that no longer belong where they are (MOD_CORE or MOD_OS changed)
STALE := $(foreach m,$(call core_of,$(SEL)),$(MOD_DIR)/epubr_$(m)$(MODEXT)) $(foreach m,$(call opt_of,$(SEL)),$(OUT)epubr_$(m)$(MODEXT))
STALE += $(if $(ONE),,$(foreach m,$(filter-out $(OS_MODS),$(ALL_MODS)),$(OUT)epubr_$(m)$(MODEXT) $(MOD_DIR)/epubr_$(m)$(MODEXT)))
STALE := $(wildcard $(STALE))

module: module-stage $(MANIFEST_TOOL)
ifeq ($(PLATFORM),Windows)
	$(foreach f,$(STALE),@del /q "$(subst /,\,$(f))"$(newline))
else
	$(if $(strip $(STALE)),@rm -f $(STALE))
endif
ifeq ($(STATIC_MODULES),)
ifeq ($(ONE),)
	$(call manifest,update,$(CORE_DIR),$(CORE_MODS))
	$(call manifest,update,$(MOD_DIR),$(call opt_of,$(OS_MODS)))
else
	$(call manifest,update,$(CORE_DIR),$(ONE))
	$(call manifest,update,$(MOD_DIR),$(ONE))
endif
else
	$(error make module builds separate libraries; leave out STATIC_MODULES)
endif

mods-copy: module

# module objects of every mode and the copied libraries; the program and lexbor/SQLite stay
MODE_DIRS := $(OBJ_BASE_DIR)/$(PLATFORM)/release $(OBJ_BASE_DIR)/$(PLATFORM)/debug
CLEAN_MODS := $(or $(ONE),$(ALL_MODS))
CLEAN_DIRS := $(foreach d,$(MODE_DIRS),$(foreach m,$(CLEAN_MODS),$(d)/m_$(m)))
OUT_PREFIXES := ./ $(DEBUG_OUT)/
CLEAN_FILES := $(foreach m,$(CLEAN_MODS),$(foreach o,$(OUT_PREFIXES),$(o)epubr_$(m)$(MODEXT) $(o)modules/epubr_$(m)$(MODEXT)) $(foreach d,$(MODE_DIRS),$(d)/mods/epubr_$(m)$(MODEXT)))
module-clean: $(if $(ONE),$(MANIFEST_TOOL))
ifeq ($(PLATFORM),Windows)
	$(foreach d,$(CLEAN_DIRS),@if exist "$(subst /,\,$(d))" rmdir /s /q "$(subst /,\,$(d))"$(newline))
	$(foreach f,$(CLEAN_FILES),@if exist "$(subst /,\,$(f))" del /q "$(subst /,\,$(f))"$(newline))
else
	@rm -rf $(CLEAN_DIRS)
	@rm -f $(CLEAN_FILES)
endif
ifneq ($(ONE),)
	$(foreach o,$(if $(call core_of,$(ONE)),. $(DEBUG_OUT),modules $(DEBUG_OUT)/modules),$(if $(wildcard $(o)),$(call manifest,update,$(o),$(ONE))$(newline)))
else
ifeq ($(PLATFORM),Windows)
	$(foreach o,$(OUT_PREFIXES),@if exist "$(subst /,\,$(o)epubr.manifest)" del /q "$(subst /,\,$(o)epubr.manifest)"$(newline)@if exist "$(subst /,\,$(o)modules/epubr.manifest)" del /q "$(subst /,\,$(o)modules/epubr.manifest)"$(newline))
else
	@rm -f $(foreach o,$(OUT_PREFIXES),$(o)epubr.manifest $(o)modules/epubr.manifest)
endif
endif

module-info:
	@:
	@$(info Modules in $(MODSRC)/ ($(PLATFORM)):)
	$(foreach m,$(ALL_MODS),@$(info $(space)  $(m): $(if $(call os_ok,$(m)),,not for this platform; )$(if $(filter yes,$(mod_$(m)_CORE)),core,optional), $(if $(filter yes,$(mod_$(m)_DEFAULT)),built by default,on request), os=$(or $(mod_$(m)_OS),all), libs=$(or $(mod_$(m)_LIBS),none), share=$(or $(mod_$(m)_SHARE),none))$(newline))
	@$(info )

# a library that is not part of a normal build, on request: make epubr_platform_null.so (core) or modules/epubr_<name>.so
$(OUT)epubr_%$(MODEXT): $(MODS_BUILT_DIR)/epubr_%$(MODEXT) | $(MANIFEST_TOOL) $(if $(OUT),$(MOD_DIR))
ifeq ($(PLATFORM),Windows)
	@copy /y "$(subst /,\,$<)" "$(subst /,\,$@)" >nul
else
	@cp -f "$<" "$@"
endif
	$(call manifest,update,$(CORE_DIR),$*)

$(MOD_DIR)/epubr_%$(MODEXT): $(MODS_BUILT_DIR)/epubr_%$(MODEXT) | $(MOD_DIR) $(MANIFEST_TOOL)
ifeq ($(PLATFORM),Windows)
	@copy /y "$(subst /,\,$<)" "$(subst /,\,$@)" >nul
else
	@cp -f "$<" "$@"
endif
	$(call manifest,update,$(MOD_DIR),$*)

# ========================
# Tests (Linux and Windows): the single-executable configuration is built here (nothing stale: ordinary dependency tracking), then
# tests/v14/run.sh links the test programs against those objects, runs them, and builds the shared-library program for
# the loader tests. A failing test makes make fail.
# ========================
ifeq ($(PLATFORM),Linux)
test: $(HOST_OBJS) $(LEX_LIB) $(SQL_LIB)
	@$(info )
	@$(info Running the tests (single executable, modules built in)...)
	+@EPUBR_OBJ="$(CURDIR)/$(OBJ_DIR)" MODE=$(MODE) bash tests/v14/run.sh
else ifeq ($(PLATFORM),Windows)
# Windows: the same scripts, run with Git Bash (tests/v14/run.cmd finds it). Needs Python 3 with Pillow.
test: $(HOST_OBJS) $(LEX_LIB) $(SQL_LIB)
	@$(info Running the tests (single executable, modules built in)...)
	+@set "EPUBR_OBJ=$(CURDIR)/$(OBJ_DIR)"&& set "MODE=$(MODE)"&& set "CC=$(CC)"&& set "CXX=$(CXX)"&& set "EPUBR_MAKE=$(MAKE_COMMAND)"&& call tests\v14\run.cmd
else
test:
	$(error make test is supported on Linux and Windows)
endif

# ========================
# test data the test scripts generate (books, pictures, covers)
GENERATED_DIRS := tests/v14/generated tests/fonts/generated

# ========================
# Cleanup
#	clean         intermediate files: this platform's objects and the generated test data
#	clean-output  the finished program, libraries and manifests of the current mode (release or debug)
#	purge         everything that was generated, for every platform and mode, including dist/
# Only files the build itself makes are removed, by name. Anything else (your own module in modules/, say) stays, and a
# folder is removed only when that leaves it empty. The libraries committed under lib/ are never touched.
# ========================
# names a manifest recorded (also covers a module whose source folder is gone); only plain library names are accepted
plain = $(if $(findstring /,$(1))$(findstring \,$(1))$(findstring *,$(1))$(findstring ?,$(1))$(findstring [,$(1)),,$(filter %.dll %.so,$(1)))
recorded = $(foreach w,$(filter epubr_%,$(strip $(if $(wildcard $(1)),$(file <$(1))))),$(call plain,$(w)))
ANY_LIBS := $(foreach m,$(ALL_MODS),epubr_$(m).dll epubr_$(m).so)
manifest_files = $(1)epubr.manifest $(1)epubr.manifest.tmp
# the existing outputs below one output folder prefix ("./" or "build/debug/")
outputs_in = $(wildcard $(1)$(TARGET_BASE) $(1)$(TARGET_BASE).exe $(call manifest_files,$(1)) $(call manifest_files,$(1)modules/) $(addprefix $(1),$(sort $(ANY_LIBS) $(call recorded,$(1)epubr.manifest))) $(addprefix $(1)modules/,$(sort $(ANY_LIBS) $(call recorded,$(1)modules/epubr.manifest))))
# Only the _pic archives. The others (lib/<platform>/liblexbor.a, libsqlite3.a) are kept in the repository: never remove them.
THIRD_PARTY_LIBS := $(foreach p,Linux Windows macOS,lib/$(p)/liblexbor_pic.a lib/$(p)/libsqlite3_pic.a)

ifeq ($(PLATFORM),Windows)
    rm_files = $(foreach f,$(wildcard $(1)),@del /f /q "$(subst /,\,$(f))"$(newline))
    rm_tree = $(foreach d,$(wildcard $(1)),@rmdir /s /q "$(subst /,\,$(d))"$(newline))
    rm_empty = $(foreach d,$(1),@(if exist "$(subst /,\,$(d))" rmdir "$(subst /,\,$(d))" 2>nul) || ver >nul$(newline))
else
    rm_files = $(if $(wildcard $(1)),@rm -f $(wildcard $(1))$(newline))
    rm_tree = $(if $(wildcard $(1)),@rm -rf $(wildcard $(1))$(newline))
    rm_empty = $(foreach d,$(1),@rmdir $(d) 2>/dev/null || true$(newline))
endif

.PHONY: clean clean-output purge
clean:
	@$(call say,CLEAN,Removing intermediate files for $(PLATFORM))
	$(call rm_tree,$(OBJ_BASE_DIR)/$(PLATFORM) $(GENERATED_DIRS))
	$(call rm_empty,$(OBJ_BASE_DIR))
	@$(call say,DONE,Intermediate files removed (make clean-output or make purge remove the program too))

clean-output:
	@$(call say,CLEAN,Removing the $(MODE) program and libraries)
	$(call rm_files,$(call outputs_in,$(if $(OUT),$(OUT),./)))
	$(call rm_empty,$(MOD_DIR) $(if $(OUT),$(DEBUG_OUT) build))
	@$(call say,DONE,Output removed)

purge:
	@$(call say,CLEAN,Removing everything that was generated)
	$(call rm_files,$(call outputs_in,./) $(call outputs_in,$(DEBUG_OUT)/) $(THIRD_PARTY_LIBS))
	$(call rm_tree,$(OBJ_BASE_DIR) $(DIST_DIR) $(GENERATED_DIRS))
	$(call rm_empty,modules $(DEBUG_OUT)/modules $(DEBUG_OUT) build)
	@$(call say,DONE,All generated files removed)

help:
	@$(info )
	@$(info Available targets:)
	@$(info   make / make release  - Build in release mode (-O2 -DNDEBUG))
	@$(info   make debug           - Build in debug mode (-Og -g -D_DEBUG) into build/debug/)
	@$(info   make run             - Build and run (release mode))
	@$(info   make module          - Build only the modules, never the program (MODULE=name: just one; mods is an alias))
	@$(info   make module-clean    - Remove module objects and libraries (MODULE=name: just one))
	@$(info   make module-info     - List the discovered modules and their settings)
	@$(info   make debug-run       - Build and run (debug mode))
	@$(info   make clean           - Remove intermediate files: objects and generated test data)
	@$(info   make clean-output    - Remove the built program and libraries of this mode)
	@$(info   make purge           - Remove everything generated, including dist/; your own files stay)
	@$(info   make STATIC_MODULES=1 - One single executable with the modules built in (tests, debugging))
	@$(info   make test            - Build the single-executable variant, run all tests (Linux); fails if one fails)
	@$(info   make info            - Show build configuration)
	@$(info   make V=1             - Show the full compiler and linker commands (make -s: only warnings and errors))
	@$(info   make JOBS=n          - Number of parallel jobs (default: one per processor; -j also works))
	@$(info )
	@$(info Configurable flags (set to true/false):)
	@$(info   WALL=$(WALL)         - Enable -Wall warnings)
	@$(info   WERROR=$(WERROR)     - Treat warnings as errors)
	@$(info   WEXTRA=$(WEXTRA)     - Enable -Wextra warnings)
	@$(info   WPEDANTIC=$(WPEDANTIC) - Enable -Wpedantic)
	@$(info   WSHADOW=$(WSHADOW)   - Enable -Wshadow)
	@$(info )
	@$(info Builds use all processors. Fewer: make JOBS=2, or make -j2)
	@$(info Example: make WERROR=false WEXTRA=true)
	@$(info )
