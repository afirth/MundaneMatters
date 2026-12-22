#!/bin/sh
# Runs the plugin's own word checks (cut from src/) on German, English and mixed lines, without the game.
# Needs g++ 13+, python3 and nlohmann-json (Ubuntu: nlohmann-json3-dev).
set -e
root=$(cd "$(dirname "$0")/../.." && pwd)
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
python3 "$root/tests/phrases/shown.py" "$root"
python3 "$root/tests/phrases/checks.py" "$root" "$out/checks.inl" "$out/english.txt" "$out/turn.inl"
"${CXX:-g++}" -std=c++23 -O1 -pthread -I "$out" -I "$root/src" ${JSON_INCLUDE:+-I "$JSON_INCLUDE"} \
	-include "$root/tests/phrases/pch.h" "$root/src/Phrases.cpp" "$root/src/Shown.cpp" "$root/tests/phrases/phrases_test.cpp" -o "$out/phrases_test"
"$out/phrases_test" "$root/data/SKSE/Plugins/MundaneMatters/lang" "$out/english.txt"
"${CXX:-g++}" -std=c++23 -O1 -pthread -I "$out" -I "$root/src" ${JSON_INCLUDE:+-I "$JSON_INCLUDE"} \
	-include "$root/tests/phrases/pch.h" "$root/src/Phrases.cpp" "$root/src/Shown.cpp" "$root/tests/phrases/classifier_test.cpp" -o "$out/classifier_test"
"$out/classifier_test" "$root/data/SKSE/Plugins/MundaneMatters/lang"
