// install_linux.cpp - shell/install.cpp puts RetroWrite into the Windows Start menu and the
// installed-apps list. On Linux the program is installed by whatever placed it (a package, the
// Eee PC image, or a copy in ~/bin), so there is nothing for it to do here.
#include <string>

#include "install.h"

bool rwInstalled() { return true; }
std::wstring rwInstallDir() { return L""; }
bool rwInstall(std::wstring& msg) {
    msg = L"RetroWrite is already set up on this system.";
    return true;
}
bool rwUninstall(std::wstring& msg) {
    msg = L"Remove RetroWrite the way it was installed (the system's package manager).";
    return false;
}
