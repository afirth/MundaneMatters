#pragma once
// Just enough of Windows for Confirm.cpp and the UI hosts' headers to build on Linux.
using HMODULE = void*;
using FARPROC = void*;
constexpr unsigned MAX_PATH = 260;
HMODULE GetModuleHandleW(const wchar_t* name);
FARPROC GetProcAddress(HMODULE module, const char* name);
unsigned GetModuleFileNameW(HMODULE module, wchar_t* out, unsigned size);
