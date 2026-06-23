#!/usr/bin/env bash
#
# setup.sh — install the toolchain needed to build the Mini-Pascal compiler.
#
# Installs Flex, Bison and LLVM, then prints the versions found so you can
# attach them as evidence. Supports macOS (Homebrew) and Debian/Ubuntu (apt).
#
# Usage:  ./setup.sh
#
set -euo pipefail

echo "== Mini-Pascal compiler — environment setup =="

install_macos() {
  if ! command -v brew >/dev/null 2>&1; then
    echo "error: Homebrew not found. Install it from https://brew.sh first." >&2
    exit 1
  fi
  echo "Installing flex, bison and llvm via Homebrew ..."
  brew install flex bison llvm
}

install_debian() {
  echo "Installing flex, bison, llvm and clang via apt ..."
  sudo apt-get update
  sudo apt-get install -y flex bison llvm clang nasm
}

case "$(uname -s)" in
  Darwin) install_macos ;;
  Linux)
    if command -v apt-get >/dev/null 2>&1; then
      install_debian
    else
      echo "Unsupported Linux distro. Please install flex, bison and llvm manually." >&2
      exit 1
    fi
    ;;
  *) echo "Unsupported OS: $(uname -s)" >&2; exit 1 ;;
esac

echo ""
echo "== Toolchain versions =="
make env

echo ""
echo "Setup complete. Build the compiler with:  make"
