// install.h - putting RetroWrite on the PC properly (install.cpp): a copy of the program in
// %LOCALAPPDATA%\Programs\RetroWrite, a Start menu shortcut and an entry in Windows' installed
// apps list (Settings > Apps) whose Uninstall runs "RetroWrite.exe /uninstall". All per user: no
// administrator rights. Documents and settings (%APPDATA%\RetroWrite) are never touched.
#pragma once
#include <string>

bool rwInstalled();                         // the Start menu entry and the installed copy are there
std::wstring rwInstallDir();
bool rwInstall(std::wstring& msg);          // copies this program there (replacing an older copy)
bool rwUninstall(std::wstring& msg);        // removes it again (the copy goes once it has stopped)
