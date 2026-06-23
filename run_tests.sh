#!/usr/bin/env bash
#
# run_tests.sh — compile and run every Mini-Pascal test program, checking
# the output against known-correct values.
#
# Author: Igor Simões
# Usage:  ./run_tests.sh        (expects ./minipascal to be built — run `make` first)

set -u

COMPILER=./minipascal
TESTDIR=tests
PASS=0
FAIL=0

# Colors (fall back to empty when not a TTY).
if [ -t 1 ]; then
  GREEN=$'\033[0;32m'; RED=$'\033[0;31m'; BOLD=$'\033[1m'; RESET=$'\033[0m'
else
  GREEN=""; RED=""; BOLD=""; RESET=""
fi

if [ ! -x "$COMPILER" ]; then
  echo "error: $COMPILER not found. Run 'make' first." >&2
  exit 1
fi

# compile <name> — build tests/<name>.pas into tests/<name>
compile() {
  local name=$1
  echo "  compiling ${name}.pas ..."
  if ! "$COMPILER" "$TESTDIR/$name.pas" "$TESTDIR/$name" >/dev/null 2>"$TESTDIR/$name.err"; then
    echo "${RED}  COMPILE FAILED:${RESET}"
    sed 's/^/    /' "$TESTDIR/$name.err"
    return 1
  fi
  rm -f "$TESTDIR/$name.err"     # nothing went wrong; drop the empty log
  return 0
}

# check <label> <expected> <actual>
check() {
  local label=$1 expected=$2 actual=$3
  if [ "$expected" = "$actual" ]; then
    echo "    ${GREEN}PASS${RESET}  $label  ->  '$actual'"
    PASS=$((PASS + 1))
  else
    echo "    ${RED}FAIL${RESET}  $label  ->  got '$actual', expected '$expected'"
    FAIL=$((FAIL + 1))
  fi
}

echo "${BOLD}== Mini-Pascal test suite ==${RESET}"

# ── factor ───────────────────────────────────────────────────────────────────
echo "${BOLD}factor${RESET}"
if compile factor; then
  check "factor 84"  "2 2 3 7 "  "$($TESTDIR/factor 84)"
  check "factor 13"  "13 "       "$($TESTDIR/factor 13)"
  check "factor 100" "2 2 5 5 "  "$($TESTDIR/factor 100)"
fi

# ── isprime ──────────────────────────────────────────────────────────────────
echo "${BOLD}isprime${RESET}"
if compile isprime; then
  check "isprime 17" "true"  "$($TESTDIR/isprime 17)"
  check "isprime 18" "false" "$($TESTDIR/isprime 18)"
  check "isprime 2"  "true"  "$($TESTDIR/isprime 2)"
  check "isprime 1"  "false" "$($TESTDIR/isprime 1)"
fi

# ── fibonacci ────────────────────────────────────────────────────────────────
echo "${BOLD}fibonacci${RESET}"
if compile fibonacci; then
  check "fibonacci 10" "55"   "$($TESTDIR/fibonacci 10)"
  check "fibonacci 20" "6765" "$($TESTDIR/fibonacci 20)"
  check "fibonacci 0"  "0"    "$($TESTDIR/fibonacci 0)"
  check "fibonacci 1"  "1"    "$($TESTDIR/fibonacci 1)"
fi

# ── pidigits ─────────────────────────────────────────────────────────────────
echo "${BOLD}pidigits${RESET}"
if compile pidigits; then
  check "pidigits 5"  "3.1415"           "$($TESTDIR/pidigits 5)"
  check "pidigits 10" "3.141592653"      "$($TESTDIR/pidigits 10)"
  check "pidigits 16" "3.141592653589793" "$($TESTDIR/pidigits 16)"
fi

# ── Summary ──────────────────────────────────────────────────────────────────
echo ""
echo "${BOLD}Results: ${GREEN}$PASS passed${RESET}, ${RED}$FAIL failed${RESET}"
[ "$FAIL" -eq 0 ]
