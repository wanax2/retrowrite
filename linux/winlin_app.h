// winlin_app.h - what the Linux build puts in front of every RetroWrite source file
// (g++ -include linux/winlin_app.h): the Windows API stand-in, and _WIN32 so that the sources
// take their Windows code paths, which the stand-in then carries out.
//
// The C++ library headers that look at _WIN32 themselves (std::filesystem would switch to
// wide, backslash paths that this system's library does not have) are read first.
#pragma once
#include <filesystem>
#include <fstream>
#include "winlin.h"
#ifndef _WIN32
#define _WIN32 1
#endif
