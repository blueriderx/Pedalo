#pragma once
// Included first into every demucs.cpp source (see CMakeLists.txt): the library reports each step on std::cout and
// std::cerr, and those belong to whoever hosts us. One stream per thread, so parallel workers don't share its state.
#include <cstdio>
#include <iostream>

namespace std { inline thread_local ostream pedalo_quiet (nullptr); }
#define cout pedalo_quiet
#define cerr pedalo_quiet
#define fprintf(...) 0

#ifdef _WIN32
// The path is UTF-8, but fopen takes the system code page: a Korean user name would hide the model.
#include <filesystem>
#include <string>
inline FILE* pedalo_open (const char* utf8, const char*)
{
    return _wfopen (std::filesystem::path (std::u8string ((const char8_t*) utf8)).c_str(), L"rb");
}
#define fopen pedalo_open
#endif
