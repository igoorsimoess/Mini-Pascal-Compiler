#pragma once
// error.hpp — Compile-time error and warning reporting
// Author: Igor Simões

#include <cstdlib>
#include <iostream>
#include <string>

// Terminate compilation immediately with a human-readable error.
[[noreturn]] inline void compileError(int line, const std::string& msg) {
    std::cerr << "error: line " << line << ": " << msg << "\n";
    std::exit(1);
}

// Non-fatal diagnostic.
inline void compileWarning(int line, const std::string& msg) {
    std::cerr << "warning: line " << line << ": " << msg << "\n";
}
