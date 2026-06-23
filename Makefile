# Makefile — Mini-Pascal compiler (Flex + Bison + LLVM C++ API)
# Author: Igor Simões
#
# macOS / Homebrew oriented. The system flex/bison are too old, so we point at
# the Homebrew versions explicitly. LLVM is discovered via `llvm-config`.

# ── Toolchain discovery (Homebrew) ─────────────────────────────────────────
BREW        := $(shell brew --prefix)
FLEX        := $(BREW)/opt/flex/bin/flex
BISON       := $(BREW)/opt/bison/bin/bison
LLVM_PREFIX := $(shell brew --prefix llvm)
LLVM_CONFIG := $(LLVM_PREFIX)/bin/llvm-config
LLVM_BIN    := $(LLVM_PREFIX)/bin/

# Fall back to PATH versions if Homebrew kegs are missing.
ifeq ($(wildcard $(FLEX)),)
  FLEX := flex
endif
ifeq ($(wildcard $(BISON)),)
  BISON := bison
endif
ifeq ($(wildcard $(LLVM_CONFIG)),)
  LLVM_CONFIG := llvm-config
  LLVM_BIN    :=
endif

# ── Compiler flags ──────────────────────────────────────────────────────────
CXX        := clang++
CXXSTD     := -std=c++17
LLVM_CXX   := $(shell $(LLVM_CONFIG) --cxxflags)
LLVM_LD    := $(shell $(LLVM_CONFIG) --ldflags)
LLVM_LIBS  := $(shell $(LLVM_CONFIG) --libs core support)
LLVM_SYS   := $(shell $(LLVM_CONFIG) --system-libs)

# Strip flags that clash with our build (LLVM ships -std=c++NN and may add
# -fno-exceptions/-fno-rtti which we need disabled for dynamic_cast).
LLVM_CXX_CLEAN := $(filter-out -std=% -fno-exceptions -fno-rtti -Wno% -pedantic -Wall -Wextra,$(LLVM_CXX))

CXXFLAGS := $(CXXSTD) -g -O2 -fexceptions -frtti \
            $(LLVM_CXX_CLEAN) \
            -DLLVM_BIN_DIR='"$(LLVM_BIN)"' \
            -Isrc -Ibuild

LDFLAGS  := $(LLVM_LD) $(LLVM_LIBS) $(LLVM_SYS)

# ── Paths ───────────────────────────────────────────────────────────────────
SRC      := src
BUILD    := build
TARGET   := minipascal

PARSER_C := $(BUILD)/parser.tab.cpp
PARSER_H := $(BUILD)/parser.tab.hpp
LEXER_C  := $(BUILD)/lex.yy.cpp

OBJS := $(BUILD)/main.o $(BUILD)/codegen.o $(BUILD)/parser.tab.o $(BUILD)/lex.yy.o

# ── Default target ───────────────────────────────────────────────────────────
all: $(TARGET)

$(BUILD):
	@mkdir -p $(BUILD)

# ── Bison: grammar → parser ──────────────────────────────────────────────────
$(PARSER_C) $(PARSER_H): $(SRC)/parser.y | $(BUILD)
	$(BISON) -d -o $(PARSER_C) --defines=$(PARSER_H) $(SRC)/parser.y

# ── Flex: regexes → scanner ──────────────────────────────────────────────────
$(LEXER_C): $(SRC)/lexer.l $(PARSER_H) | $(BUILD)
	$(FLEX) -o $(LEXER_C) $(SRC)/lexer.l

# ── Compilation ──────────────────────────────────────────────────────────────
$(BUILD)/parser.tab.o: $(PARSER_C) $(PARSER_H) | $(BUILD)
	$(CXX) $(CXXFLAGS) -c -o $@ $(PARSER_C)

$(BUILD)/lex.yy.o: $(LEXER_C) $(PARSER_H) | $(BUILD)
	$(CXX) $(CXXFLAGS) -c -o $@ $(LEXER_C)

$(BUILD)/main.o: $(SRC)/main.cpp $(SRC)/ast.hpp $(SRC)/codegen.hpp $(PARSER_H) | $(BUILD)
	$(CXX) $(CXXFLAGS) -c -o $@ $(SRC)/main.cpp

$(BUILD)/codegen.o: $(SRC)/codegen.cpp $(SRC)/codegen.hpp $(SRC)/ast.hpp $(SRC)/error.hpp | $(BUILD)
	$(CXX) $(CXXFLAGS) -c -o $@ $(SRC)/codegen.cpp

# ── Link ─────────────────────────────────────────────────────────────────────
$(TARGET): $(OBJS)
	$(CXX) $(CXXFLAGS) -o $@ $(OBJS) $(LDFLAGS)
	@echo "Built ./$(TARGET)"

# ── Convenience ──────────────────────────────────────────────────────────────
.PHONY: all clean env test

# Print the toolchain versions required as evidence by the assignment.
env:
	@echo "=== gcc / clang ===";   clang --version | head -1
	@echo "=== flex ===";          $(FLEX) --version
	@echo "=== bison ===";         $(BISON) --version | head -1
	@echo "=== llvm-config ===";   $(LLVM_CONFIG) --version

# Build the compiler and run the full test suite.
test: $(TARGET)
	./run_tests.sh

clean:
	rm -rf $(BUILD) $(TARGET) *.ll *.o *.s
	rm -f tests/factor tests/isprime tests/pidigits tests/fibonacci
	rm -f tests/*.err
	rm -f factor isprime pidigits fibonacci
