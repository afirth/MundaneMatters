#!/bin/sh
# Builds src/Confirm.cpp against stubs and a fake Magelight, and runs the checks.
# Needs g++ 13+ and nlohmann-json (Ubuntu: nlohmann-json3-dev).
set -e
root=$(cd "$(dirname "$0")/../.." && pwd)
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
# PrismaUI's header spells it Windows.h; both spellings in Git would clash on Windows.
echo '#include "windows.h"' > "$out/Windows.h"
# Copied away from src/, or its own Game.h and Papyrus.h would be found before the stubs.
cp "$root/src/Confirm.cpp" "$root/src/Confirm.h" "$root/src/Shown.cpp" "$root/src/Shown.h" "$root/tests/popup/popup_test.cpp" "$out"
"${CXX:-g++}" -std=c++23 -pthread -I "$out" -I "$root/tests/popup/stubs" -I "$root/include" ${JSON_INCLUDE:+-I "$JSON_INCLUDE"} \
	-include "$root/tests/popup/stubs/pch.h" "$out/Confirm.cpp" "$out/Shown.cpp" "$out/popup_test.cpp" -o "$out/popup_test"
"$out/popup_test"
