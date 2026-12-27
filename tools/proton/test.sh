#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/../.."
large=0
sanitize=0
for arg in "$@"; do
    case "$arg" in
        --large) large=1 ;;
        --sanitize) sanitize=1 ;;
        *) echo 'Usage: bash tools/proton/test.sh [--large] [--sanitize]' >&2; exit 2 ;;
    esac
done
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
mkdir "$tmp/session"
flags=(-std=c++17 -Wall -Wextra -UNDEBUG)
if ((sanitize)); then
    flags+=(-g -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=all -no-pie)
fi
cxx=${CXX:-g++}
"$cxx" "${flags[@]}" tools/proton/test_disk.cpp -o "$tmp/disk"
"$tmp/disk"
echo 'PASS disk configuration, shared bytes and section framing'
"$cxx" "${flags[@]}" tools/proton/test_replay.cpp src/pose_{stream,math,skeleton_layout}.cpp -o "$tmp/replay"
"$tmp/replay" "$tmp/session"
export RE_TEST_CLOCK="$tmp/session/cutscene.clock"
python3 -B -m unittest discover -s tools/proton -p 'test_*.py' -v -b
if ((large)); then
    mkdir "$tmp/large"
    "$cxx" "${flags[@]}" -O2 tools/proton/test_large.cpp -o "$tmp/stress"
    "$tmp/stress" "$tmp/large"
fi
