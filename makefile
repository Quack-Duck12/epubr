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
MOD_DIR := modules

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
# Build mode default
# ========================
MODE ?= release
STATIC_MODULES ?=

# OS-specific object directory with build mode
OBJ_DIR := $(OBJ_BASE_DIR)/$(PLATFORM)/$(MODE)$(if $(STATIC_MODULES),-static)

# ========================
# OS-specific shell commands
# ========================
ifeq ($(PLATFORM),Windows)
    TARGET := $(TARGET_BASE).exe
    MODEXT := .dll
    PLATFORM_MODULE := platform_win
    MKDIR_FN   = if not exist "$(1)" mkdir "$(1)"
    RMEXE_CMD  = if exist "$(TARGET)" del /q "$(TARGET)"
    RUN_CMD    = "$(CURDIR)/$(TARGET)"
    PLATFORM_LIBS := -lopengl32 -lgdi32 -lwinmm -lcomdlg32 -lshell32 -lole32 -static -mwindows
    PIC :=
else
    TARGET := $(TARGET_BASE)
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
INCLUDES := -I"$(CURDIR)/include" -I"$(CURDIR)/third_party" -I"$(CURDIR)/third_party/lexbor" -I"$(CURDIR)/third_party/sqlite" -I"$(CURDIR)/third_party/tinycthread" -I"$(CURDIR)/host/app"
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
# Sources
# ========================
# The program: host/, plus a few helpers shared with the modules (modules_src/common).
HOST_DIRS := host host/app host/ui host/core host/gfx host/modules
COMMON_HOST := bookpath chapter_flat library_util log_op
HOST_CPP := $(foreach d,$(HOST_DIRS),$(wildcard $(d)/*.cpp)) $(addprefix modules_src/common/,$(addsuffix .cpp,$(COMMON_HOST)))
HOST_C := third_party/miniz/miniz.c third_party/tinycthread/tinycthread.c

# The modules: own sources, helpers they share with the program, C sources, libraries.
MODS := $(PLATFORM_MODULE) store_sqlite format_epub layout_basic search_ecosia search_wiktionary
SHARED_BASE := modules_src/common/module_support.cpp modules_src/common/log_shim.cpp modules_src/common/log_op.cpp
mod_platform_win_SRC := modules_src/platform_win/platform_win.cpp
mod_platform_win_LIBS := -lcomdlg32 -lshell32 -lole32
mod_platform_linux_SRC := modules_src/platform_linux/platform_linux.cpp
mod_platform_null_SRC := modules_src/platform_null/platform_null.cpp
mod_store_sqlite_SRC := modules_src/store_sqlite/store_module.cpp modules_src/store_sqlite/db.cpp
mod_store_sqlite_SHARE := modules_src/common/library_util.cpp host/core/pathutil.cpp $(SHARED_BASE)
mod_store_sqlite_LIBS := $(SQLLIB)
mod_format_epub_SRC := modules_src/format_epub/format_module.cpp modules_src/format_epub/epub.cpp modules_src/format_epub/doc.cpp
mod_format_epub_SHARE := modules_src/common/bookpath.cpp modules_src/common/chapter_flat.cpp host/core/pathutil.cpp $(SHARED_BASE)
mod_format_epub_CSRC := third_party/miniz/miniz.c
mod_format_epub_LIBS := $(LEXLIB)
mod_layout_basic_SRC := modules_src/layout_basic/layout.cpp modules_src/layout_basic/layout_module.cpp
mod_layout_basic_SHARE := modules_src/common/chapter_flat.cpp $(SHARED_BASE)
mod_search_ecosia_SRC := modules_src/search_ecosia/search_ecosia.cpp
mod_search_ecosia_SHARE := modules_src/common/module_support.cpp
mod_search_wiktionary_SRC := modules_src/search_wiktionary/search_wiktionary.cpp
mod_search_wiktionary_SHARE := modules_src/common/module_support.cpp

ifneq ($(STATIC_MODULES),)
# one executable: the modules' own sources join the program (the shared helpers are already in it)
MOD_STATIC_SRC := $(foreach m,$(MODS),$(mod_$(m)_SRC)) $(mod_platform_null_SRC)   # the null platform is there for tests: EPUBR_PLATFORM=null
HOST_CPP += $(MOD_STATIC_SRC)
HOST_C += $(foreach m,$(MODS),$(mod_$(m)_CSRC))
HOST_C := $(sort $(HOST_C))
endif

HOST_OBJS := $(addprefix $(OBJ_DIR)/,$(notdir $(HOST_CPP:.cpp=.o))) $(addprefix $(OBJ_DIR)/,$(notdir $(HOST_C:.c=.o)))
SRC_VPATH := $(sort $(dir $(HOST_CPP) $(HOST_C)))
vpath %.cpp $(SRC_VPATH)
vpath %.c $(SRC_VPATH)

# Embed the Windows icon in the executable for Windows Explorer.
ifeq ($(PLATFORM),Windows)
    RESOURCE_OBJECT := $(OBJ_DIR)/epubr_icon.o
    HOST_OBJS += $(RESOURCE_OBJECT)
endif

MOD_FILES := $(if $(STATIC_MODULES),,$(foreach m,$(MODS),$(MOD_DIR)/epubr_$(m)$(MODEXT)))

define newline


endef
ifeq ($(PLATFORM),Windows)
    RMLEX_CMD = if exist "lib\$(PLATFORM)\liblexbor$(LIBSUF).a" del /q "lib\$(PLATFORM)\liblexbor$(LIBSUF).a"
else
    RMLEX_CMD = rm -f "lib/$(PLATFORM)/liblexbor$(LIBSUF).a"
endif

.PHONY: all build debug release run clean clean-output help info debug-run purge lexbor sqlite mods test

# ========================
# Targets
#	build/release/debug compile; run variants also launch the executable.
# ========================
all: build

build: build-info exe-copy $(MOD_FILES)

mods: $(MOD_FILES)

debug:
	@$(MAKE) MODE=debug build

release:
	@$(MAKE) MODE=release build

run: build
	@$(info )
	@$(info Running $(TARGET)...)
	@$(RUN_CMD)

debug-run: debug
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

build-info:
	@$(info )
	@$(info ============================)
	@$(info Build Mode: $(MODE)$(if $(STATIC_MODULES), (single executable, modules built in), (program + modules folder)))
	@$(info Platform: $(PLATFORM))
	@$(info C Standard: $(C_STD))
	@$(info C++ Standard: $(CXX_STD))
	@$(info Warning Flags: $(WARNING_FLAGS))
	@$(info Object Dir: $(OBJ_DIR))
	@$(info ============================)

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
LEX_CFLAGS := -std=gnu11 -O2 -DNDEBUG -DLEXBOR_STATIC -w $(PIC) -I"$(CURDIR)/$(LEX_DIR)" -I"$(CURDIR)/$(LEX_DIR)/lexbor/ports/$(LEX_PORT)"
LEX_OBJS := $(foreach s,$(LEX_SRC),$(LEX_OBJ_DIR)/$(subst /,_,$(basename $(s))).o)

define LEX_RULE
$(LEX_OBJ_DIR)/$(subst /,_,$(basename $(1))).o: $(LEX_DIR)/$(1) | $(LEX_OBJ_DIR)
	$$(CC) $$(LEX_CFLAGS) -c "$$<" -o "$$@"
endef
$(foreach s,$(LEX_SRC),$(eval $(call LEX_RULE,$(s))))

$(LEX_OBJ_DIR):
	@$(call MKDIR_FN,$(LEX_OBJ_DIR))

# one short ar call per object keeps every command line short (Windows has a tight limit)
$(LEX_LIB): $(LEX_OBJS)
	@$(info Archiving $(LEX_LIB) ...)
	@$(RMLEX_CMD)
	$(foreach o,$(LEX_OBJS),@$(AR) rcs "$@" "$(o)"$(newline))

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
	$(info Compiling SQLite (once, about half a minute) ...)
	$(CC) $(SQL_CFLAGS) -c "$<" -o "$@"

ifeq ($(PLATFORM),Windows)
RMSQL_CMD = if exist "lib\$(PLATFORM)\libsqlite3$(LIBSUF).a" del /q "lib\$(PLATFORM)\libsqlite3$(LIBSUF).a"
else
RMSQL_CMD = rm -f "lib/$(PLATFORM)/libsqlite3$(LIBSUF).a"
endif
$(SQL_OBJ_DIR):
	@$(call MKDIR_FN,$(SQL_OBJ_DIR))

$(SQL_LIB): $(SQL_OBJ)
	@$(RMSQL_CMD)
	@$(AR) rcs "$@" "$(SQL_OBJ)"

sqlite:
	@$(RMSQL_CMD)
	@$(MAKE) $(SQL_LIB)

# ========================
# The program
# ========================
# Linked inside the object folder (one per mode and link kind), then copied next to the sources, so switching between
# a normal build and STATIC_MODULES=1 always puts the right program in place.
EXE_BUILT := $(OBJ_DIR)/$(TARGET)
$(EXE_BUILT): $(HOST_OBJS) $(if $(STATIC_MODULES),$(LEX_LIB) $(SQL_LIB))
	@$(info )
	@$(info Linking...)
	$(CXX) $(HOST_OBJS) $(HOST_LIBS) -o "$@"

.PHONY: exe-copy
exe-copy: $(EXE_BUILT)
ifeq ($(PLATFORM),Windows)
	@copy /y "$(subst /,\,$(EXE_BUILT))" "$(TARGET)" >nul
else
	@cp -f "$(EXE_BUILT)" "$(TARGET)"
endif

$(OBJ_DIR)/%.o: %.c | $(OBJ_DIR)
	@$(info Compiling C $< ...)
	$(CC) $(CFLAGS) $(INCLUDES) -c "$<" -o "$@"

$(OBJ_DIR)/%.o: %.cpp | $(OBJ_DIR)
	@$(info Compiling C++ $< ...)
	$(CXX) $(CXXFLAGS) $(INCLUDES) -c "$<" -o "$@"

# In a single-executable build the modules' entry points get their built-in names.
ifneq ($(STATIC_MODULES),)
$(addprefix $(OBJ_DIR)/,$(notdir $(MOD_STATIC_SRC:.cpp=.o))): CXXFLAGS += -DEPUBR_STATIC_MODULE
endif

ifeq ($(PLATFORM),Windows)
$(RESOURCE_OBJECT): assets/epubr_icon.rc assets/epubr.ico | $(OBJ_DIR)
	@$(info Embedding application icon...)
	$(WINDRES) -i assets/epubr_icon.rc -o "$@"
endif

$(OBJ_DIR):
	@$(MKDIR_CMD)

-include $(wildcard $(OBJ_DIR)/*.d) $(wildcard $(OBJ_DIR)/m_*/*.d)

# ========================
# The modules (shared libraries in modules/)
# ========================
$(MOD_DIR):
	@$(call MKDIR_FN,$(MOD_DIR))

# $(1) = module name. Each module has its own object folder (shared helpers are compiled once per module).
define MODULE_RULES
M_$(1)_DIR := $(OBJ_DIR)/m_$(1)
M_$(1)_CPP := $(mod_$(1)_SRC) $(mod_$(1)_SHARE)
M_$(1)_OBJS := $$(addprefix $$(M_$(1)_DIR)/,$$(notdir $$(M_$(1)_CPP:.cpp=.o))) $$(addprefix $$(M_$(1)_DIR)/,$$(notdir $$(mod_$(1)_CSRC:.c=.o)))
$$(M_$(1)_DIR):
	@$$(call MKDIR_FN,$$(M_$(1)_DIR))
$$(M_$(1)_DIR)/%.o: %.cpp | $$(M_$(1)_DIR)
	@$$(info Compiling C++ $$< for module $(1) ...)
	$$(CXX) $$(CXXFLAGS) $$(MOD_FLAGS) $$(INCLUDES) -I"$$(CURDIR)/modules_src/$(1)" -c "$$<" -o "$$@"
$$(M_$(1)_DIR)/%.o: %.c | $$(M_$(1)_DIR)
	@$$(info Compiling C $$< for module $(1) ...)
	$$(CC) $$(CFLAGS) $$(PIC) -fvisibility=hidden $$(INCLUDES) -c "$$<" -o "$$@"
$(MOD_DIR)/epubr_$(1)$(MODEXT): $$(M_$(1)_OBJS) $(if $(findstring lexbor,$(mod_$(1)_LIBS)),$(LEX_LIB)) $(if $(findstring sqlite,$(mod_$(1)_LIBS)),$(SQL_LIB)) | $(MOD_DIR)
	@$$(info Linking module $(1) ...)
	$$(CXX) -shared $(if $(filter Windows,$(PLATFORM)),-static,-static-libstdc++ -static-libgcc) $$(M_$(1)_OBJS) $$(LIBDIRS) $(mod_$(1)_LIBS) -o "$$@"
endef
ifeq ($(STATIC_MODULES),)
vpath %.cpp $(sort $(dir $(foreach m,$(MODS) platform_null,$(mod_$(m)_SRC) $(mod_$(m)_SHARE))))
vpath %.c $(sort $(dir $(foreach m,$(MODS),$(mod_$(m)_CSRC))))
$(foreach m,$(MODS),$(eval $(call MODULE_RULES,$(m))))
endif

# the test platform module (never part of a normal build): make modules/epubr_platform_null$(MODEXT)
mod_platform_null_SHARE :=
$(eval $(call MODULE_RULES,platform_null))

# ========================
# Cleanup
#	clean removes this platform's objects and executable; purge removes outputs for all platforms.
# ========================
clean:
	@$(info Cleaning build artifacts for $(PLATFORM)...)
ifeq ($(PLATFORM),Windows)
	@if exist "$(OBJ_BASE_DIR)\$(PLATFORM)" rmdir /s /q "$(OBJ_BASE_DIR)\$(PLATFORM)" 2>nul
	@ if exist "$(OBJ_BASE_DIR)" ( \
        dir /b /a-d "$(OBJ_BASE_DIR)" 2>nul | findstr . >nul || \
        rmdir /q "$(OBJ_BASE_DIR)" 2>nul \
      )
	@ if exist "$(TARGET)" del /q /f "$(TARGET)" 2>nul
	@ if exist "$(MOD_DIR)" rmdir /s /q "$(MOD_DIR)" 2>nul
else
	@ rm -rf "$(OBJ_BASE_DIR)/$(PLATFORM)" 2>/dev/null
	@ rmdir "$(OBJ_BASE_DIR)" 2>/dev/null || true
	@ rm -f "$(TARGET)" 2>/dev/null
	@ rm -rf "$(MOD_DIR)" 2>/dev/null
endif
	@$(info Done.)

clean-output:
	@$(info Removing output file for $(PLATFORM)...)
	@$(RMEXE_CMD)
ifeq ($(PLATFORM),Windows)
	@if exist "$(MOD_DIR)" rmdir /s /q "$(MOD_DIR)"
else
	@rm -rf "$(MOD_DIR)"
endif
	@$(info Done.)

purge:
	@$(info NUKING all build artifacts (all OS outputs)...)
ifeq ($(PLATFORM),Windows)
	@if exist "$(OBJ_BASE_DIR)" rmdir /s /q "$(OBJ_BASE_DIR)"
	@if exist "$(TARGET_BASE).exe" del /q "$(TARGET_BASE).exe"
	@if exist "$(TARGET_BASE)" del /q "$(TARGET_BASE)"
	@if exist "$(MOD_DIR)" rmdir /s /q "$(MOD_DIR)"
else
	@rm -rf "$(OBJ_BASE_DIR)" "$(MOD_DIR)"
	@rm -f "$(TARGET_BASE)"
	@rm -f "$(TARGET_BASE).exe"
endif
	@$(info All build outputs removed.)

help:
	@$(info )
	@$(info Available targets:)
	@$(info   make / make release  - Build in release mode (-O2 -DNDEBUG))
	@$(info   make debug           - Build in debug mode (-Og -g -D_DEBUG))
	@$(info   make run             - Build and run (release mode))
	@$(info   make debug-run       - Build and run (debug mode))
	@$(info   make clean           - Remove current platform objects + exe)
	@$(info   make clean-output    - Remove only OS executable)
	@$(info   make purge           - Remove all objects and all executables)
	@$(info   make STATIC_MODULES=1 - One single executable with the modules built in (tests, debugging))
	@$(info   make test            - Build the single-executable variant and run the unit tests)
	@$(info   make info            - Show build configuration)
	@$(info )
	@$(info Configurable flags (set to true/false):)
	@$(info   WALL=$(WALL)         - Enable -Wall warnings)
	@$(info   WERROR=$(WERROR)     - Treat warnings as errors)
	@$(info   WEXTRA=$(WEXTRA)     - Enable -Wextra warnings)
	@$(info   WPEDANTIC=$(WPEDANTIC) - Enable -Wpedantic)
	@$(info   WSHADOW=$(WSHADOW)   - Enable -Wshadow)
	@$(info )
	@$(info Example: make WERROR=false WEXTRA=true)
	@$(info )
