#!/bin/bash
# syntax_tests.sh TEST.cpp... : g++ -fsyntax-only of unit tests with the lane's include path (no run; local syntax checks only)
for t in "$@"; do
    if /usr/bin/c++ -DDGF_HAS_OPENAL -DDGF_HAS_SDL2 -DDGF_HAS_VORBIS -Isrc -isystem /usr/include/SDL2 -O0 -DNDEBUG -std=gnu++17 -fsyntax-only -w "$t" 2> /tmp/syntax_test.err; then
        echo "ok   $t"
    else
        echo "FAIL $t"
        head -8 /tmp/syntax_test.err
    fi
done
