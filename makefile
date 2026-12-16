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
TARGET_BASE := epubr
CC  := gcc
CXX := g++
WINDRES ?= windres
SRC_DIR := src
OBJ_BASE_DIR := obj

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

# OS-specific object directory with build mode
OBJ_DIR := $(OBJ_BASE_DIR)/$(PLATFORM)/$(MODE)

# ========================
# OS-specific shell commands
# ========================
ifeq ($(PLATFORM),Windows)
    TARGET := $(TARGET_BASE).exe
    MKDIR_CMD  = if not exist "$(OBJ_DIR)" mkdir "$(OBJ_DIR)"
    RMEXE_CMD  = if exist "$(TARGET)" del /q "$(TARGET)"
    RUN_CMD    = "$(CURDIR)/$(TARGET)"
    PLATFORM_LIBS := -lopengl32 -lgdi32 -lwinmm -lcomdlg32 -lshell32 -lole32 -static -mwindows
else
    TARGET := $(TARGET_BASE)
    MKDIR_CMD  = mkdir -p "$(OBJ_DIR)"
    RMEXE_CMD  = rm -f "$(TARGET)"
    RUN_CMD    = "$(CURDIR)/$(TARGET)"
    PLATFORM_LIBS := -lGL -lm -lpthread -ldl -lrt -lX11
endif

# ========================
# Include + lib paths
# ========================
INCLUDES := -I"$(CURDIR)/include" -I"$(CURDIR)/third_party/lexbor" -I"$(CURDIR)/third_party/sqlite"
COMMON_LDFLAGS := -L"$(CURDIR)/lib/$(PLATFORM)" -L"$(CURDIR)/lib" -llexbor -lsqlite3 -lraylib $(CUSTOM_LIBS)
LDFLAGS := $(COMMON_LDFLAGS) $(PLATFORM_LIBS)

# ========================
# Build mode selection
# ========================
ifeq ($(MODE),debug)
    CFLAGS   := $(STD_FLAGS) $(WARNING_FLAGS) $(CUSTOM_FLAGS) -Og -g -D_DEBUG
    CXXFLAGS := $(CXX_STD_FLAGS) $(WARNING_FLAGS) $(CUSTOM_FLAGS) -Og -g -D_DEBUG
endif
ifeq ($(MODE),release)
    CFLAGS   := $(STD_FLAGS) $(WARNING_FLAGS) $(CUSTOM_FLAGS) -O2 -DNDEBUG
    CXXFLAGS := $(CXX_STD_FLAGS) $(WARNING_FLAGS) $(CUSTOM_FLAGS) -O2 -DNDEBUG
endif

# ========================
# Source discovery
# ========================
C_SOURCES   := $(wildcard $(SRC_DIR)/*.c)
CPP_SOURCES := $(wildcard $(SRC_DIR)/*.cpp)
C_OBJECTS   := $(patsubst $(SRC_DIR)/%.c,$(OBJ_DIR)/%.o,$(C_SOURCES))
CPP_OBJECTS := $(patsubst $(SRC_DIR)/%.cpp,$(OBJ_DIR)/%.o,$(CPP_SOURCES))
OBJECTS := $(C_OBJECTS) $(CPP_OBJECTS)

# TinyCThread (zlib license): portable C11 threads (header in include/), compiled together with the program.
TCT_SRC := third_party/tinycthread/tinycthread.c
TCT_OBJ := $(OBJ_DIR)/tinycthread.o
OBJECTS += $(TCT_OBJ)

# Embed the Windows icon in the executable for Windows Explorer.
ifeq ($(PLATFORM),Windows)
    RESOURCE_OBJECT := $(OBJ_DIR)/epubr_icon.o
    OBJECTS += $(RESOURCE_OBJECT)
endif

# Use C++ linker if any C++ files exist
ifeq ($(strip $(CPP_SOURCES)),)
    LINKER := $(CC)
else
    LINKER := $(CXX)
endif

define newline


endef
ifeq ($(PLATFORM),Windows)
    RMLEX_CMD = if exist "lib\$(PLATFORM)\liblexbor.a" del /q "lib\$(PLATFORM)\liblexbor.a"
else
    RMLEX_CMD = rm -f "lib/$(PLATFORM)/liblexbor.a"
endif

.PHONY: all build debug release run clean clean-output help info debug-run purge lexbor sqlite

# ========================
# Targets
#	build/release/debug compile; run variants also launch the executable.
# ========================
all: build

build: build-info $(TARGET)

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
	@$(info Build Mode: $(MODE))
	@$(info Platform: $(PLATFORM))
	@$(info C Standard: $(C_STD))
	@$(info C++ Standard: $(CXX_STD))
	@$(info Warning Flags: $(WARNING_FLAGS))
	@$(info Object Dir: $(OBJ_DIR))
	@$(info ============================)

# ========================
# lexbor (HTML + CSS parser, Apache-2.0, see third_party/lexbor/LICENSE and NOTICE)
# Built once into lib/<platform>/liblexbor.a, then reused. "make lexbor" rebuilds it.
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
LEX_OBJ_DIR := $(OBJ_BASE_DIR)/$(PLATFORM)/lexbor
LEX_LIB := lib/$(PLATFORM)/liblexbor.a
LEX_CFLAGS := -std=gnu11 -O2 -DNDEBUG -DLEXBOR_STATIC -w -I"$(CURDIR)/$(LEX_DIR)" -I"$(CURDIR)/$(LEX_DIR)/lexbor/ports/$(LEX_PORT)"
LEX_OBJS := $(foreach s,$(LEX_SRC),$(LEX_OBJ_DIR)/$(subst /,_,$(basename $(s))).o)

define LEX_RULE
$(LEX_OBJ_DIR)/$(subst /,_,$(basename $(1))).o: $(LEX_DIR)/$(1) | $(LEX_OBJ_DIR)
	$$(CC) $$(LEX_CFLAGS) -c "$$<" -o "$$@"
endef
$(foreach s,$(LEX_SRC),$(eval $(call LEX_RULE,$(s))))

ifeq ($(PLATFORM),Windows)
LEX_MKDIR = if not exist "$(LEX_OBJ_DIR)" mkdir "$(LEX_OBJ_DIR)"
else
LEX_MKDIR = mkdir -p "$(LEX_OBJ_DIR)"
endif
$(LEX_OBJ_DIR):
	@$(LEX_MKDIR)

# one short ar call per object keeps every command line short (Windows has a tight limit)
$(LEX_LIB): $(LEX_OBJS)
	@$(info Archiving $(LEX_LIB) ...)
	@$(RMLEX_CMD)
	$(foreach o,$(LEX_OBJS),@$(AR) rcs "$@" "$(o)"$(newline))

lexbor:
	@$(RMLEX_CMD)
	@$(MAKE) $(LEX_LIB)

# ========================
# SQLite (public domain), built once into lib/<platform>/libsqlite3.a. "make sqlite" rebuilds it.
# ========================
SQL_DIR := third_party/sqlite
SQL_OBJ_DIR := $(OBJ_BASE_DIR)/$(PLATFORM)/sqlite
SQL_OBJ := $(SQL_OBJ_DIR)/sqlite3.o
SQL_LIB := lib/$(PLATFORM)/libsqlite3.a
SQL_CFLAGS := -O2 -DNDEBUG -w -DSQLITE_THREADSAFE=0 -DSQLITE_OMIT_LOAD_EXTENSION=1 -DSQLITE_DEFAULT_FOREIGN_KEYS=1 -DSQLITE_DQS=0 \
    -DSQLITE_OMIT_DEPRECATED=1 -DSQLITE_OMIT_SHARED_CACHE=1 -DSQLITE_DEFAULT_MEMSTATUS=0 -DSQLITE_USE_ALLOCA=1 -DSQLITE_LIKE_DOESNT_MATCH_BLOBS=1

$(SQL_OBJ): $(SQL_DIR)/sqlite3.c $(SQL_DIR)/sqlite3.h | $(SQL_OBJ_DIR)
	$(info Compiling SQLite (once, about half a minute) ...)
	$(CC) $(SQL_CFLAGS) -c "$<" -o "$@"

ifeq ($(PLATFORM),Windows)
SQL_MKDIR = if not exist "$(SQL_OBJ_DIR)" mkdir "$(SQL_OBJ_DIR)"
RMSQL_CMD = if exist "lib\$(PLATFORM)\libsqlite3.a" del /q "lib\$(PLATFORM)\libsqlite3.a"
else
SQL_MKDIR = mkdir -p "$(SQL_OBJ_DIR)"
RMSQL_CMD = rm -f "lib/$(PLATFORM)/libsqlite3.a"
endif
$(SQL_OBJ_DIR):
	@$(SQL_MKDIR)

$(SQL_LIB): $(SQL_OBJ)
	@$(RMSQL_CMD)
	@$(AR) rcs "$@" "$(SQL_OBJ)"

sqlite:
	@$(RMSQL_CMD)
	@$(MAKE) $(SQL_LIB)

$(TARGET): $(OBJECTS) $(LEX_LIB) $(SQL_LIB)
	@$(info )
	@$(info Linking...)
	$(LINKER) $(OBJECTS) $(LDFLAGS) -o "$(TARGET)"

# ========================
# Compile rules
# ========================
$(OBJ_DIR)/%.o: $(SRC_DIR)/%.c | $(OBJ_DIR)
	@$(info Compiling C $< ...)
	$(CC) $(CFLAGS) $(INCLUDES) -c "$<" -o "$@"

$(TCT_OBJ): $(TCT_SRC) include/tinycthread.h | $(OBJ_DIR)
	@$(info Compiling C $< ...)
	$(CC) $(CFLAGS) $(INCLUDES) -c "$<" -o "$@"

$(OBJ_DIR)/%.o: $(SRC_DIR)/%.cpp | $(OBJ_DIR)
	@$(info Compiling C++ $< ...)
	$(CXX) $(CXXFLAGS) $(INCLUDES) -c "$<" -o "$@"

ifeq ($(PLATFORM),Windows)
$(RESOURCE_OBJECT): assets/epubr_icon.rc assets/epubr.ico | $(OBJ_DIR)
	@$(info Embedding application icon...)
	$(WINDRES) -i assets/epubr_icon.rc -o "$@"
endif

$(OBJ_DIR):
	@$(MKDIR_CMD)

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
else
	@ rm -rf "$(OBJ_BASE_DIR)/$(PLATFORM)" 2>/dev/null
	@ rmdir "$(OBJ_BASE_DIR)" 2>/dev/null || true
	@ rm -f "$(TARGET)" 2>/dev/null
endif
	@$(info Done.)

clean-output:
	@$(info Removing output file for $(PLATFORM)...)
	@$(RMEXE_CMD)
	@$(info Done.)

purge:
	@$(info NUKING all build artifacts (all OS outputs)...)
ifeq ($(PLATFORM),Windows)
	@if exist "$(OBJ_BASE_DIR)" rmdir /s /q "$(OBJ_BASE_DIR)"
	@if exist "$(TARGET_BASE).exe" del /q "$(TARGET_BASE).exe"
	@if exist "$(TARGET_BASE)" del /q "$(TARGET_BASE)"
else
	@rm -rf "$(OBJ_BASE_DIR)"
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
