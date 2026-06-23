// main.cpp — Mini-Pascal compiler driver
// Author: Igor Simões
//
// Pipeline:
//   1. Parse  → Bison/Flex build the AST (g_program)
//   2. Codegen → LLVM IR emitted to <stem>.ll
//   3. Compile → llc + clang produce a native executable

#include "ast.hpp"
#include "codegen.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>

// Bison/Flex interface
extern int        yyparse();
extern int        yylineno;
extern FILE*      yyin;
extern ProgramNode* g_program;

// ── Utility: run a shell command and abort on failure ─────────────────────

static void runCmd(const std::string& cmd) {
    int ret = std::system(cmd.c_str());
    if (ret != 0) {
        std::cerr << "error: command failed (exit " << ret << "):\n  "
                  << cmd << "\n";
        std::exit(1);
    }
}

// ── Main ─────────────────────────────────────────────────────────────────

int main(int argc, char* argv[]) {
    if (argc < 2) {
        std::cerr << "usage: minipascal <source.pas> [output]\n";
        return 1;
    }

    const char* srcPath = argv[1];

    // Derive the output name from the source file name (strip extension).
    std::string stem = srcPath;
    auto lastSlash = stem.rfind('/');
    if (lastSlash != std::string::npos) stem = stem.substr(lastSlash + 1);
    auto lastDot = stem.rfind('.');
    if (lastDot != std::string::npos) stem = stem.substr(0, lastDot);

    std::string outExe = (argc >= 3) ? argv[2] : stem;
    std::string irFile = stem + ".ll";
    std::string objFile = stem + ".o";

    // ── 1. Open source file ────────────────────────────────────────────────
    yyin = fopen(srcPath, "r");
    if (!yyin) {
        std::cerr << "error: cannot open '" << srcPath << "'\n";
        return 1;
    }

    // ── 2. Parse (Flex + Bison) ────────────────────────────────────────────
    if (yyparse() != 0 || !g_program) {
        std::cerr << "error: parsing failed\n";
        fclose(yyin);
        return 1;
    }
    fclose(yyin);

    // ── 3. Code generation ─────────────────────────────────────────────────
    CodeGen cg;
    cg.generate(*g_program);

    // ── 4. Write LLVM IR ───────────────────────────────────────────────────
    cg.writeIR(irFile);
    std::cout << "IR  → " << irFile << "\n";

    // ── 5. Compile IR → object file ───────────────────────────────────────
    // Use llc from the same LLVM installation detected at build time.
    // LLVM_BIN_DIR is injected by the Makefile as a -D definition.
#ifndef LLVM_BIN_DIR
#define LLVM_BIN_DIR ""
#endif
    std::string llcPath  = std::string(LLVM_BIN_DIR) + "llc";
    std::string clangPath = std::string(LLVM_BIN_DIR) + "clang";

    runCmd(llcPath + " -filetype=obj -o " + objFile + " " + irFile);
    std::cout << "OBJ → " << objFile << "\n";

    // ── 6. Link → native executable ───────────────────────────────────────
    runCmd(clangPath + " -o " + outExe + " " + objFile);
    std::cout << "EXE → " << outExe << "\n";

    return 0;
}
