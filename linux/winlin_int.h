// winlin_int.h - shared between the parts of the Windows stand-in (not seen by the application)
#pragma once
#include <string>
#include "winlin.h"

std::string rwU8(const wchar_t* w, size_t n);
std::wstring rwW(const char* s, size_t n);
std::wstring rwW(const std::string& s);
std::wstring rwW(const char* s);
std::wstring rwWinPath(const std::string& unixPath);       // /home/me/x -> C:\home\me\x
std::wstring rwFullWinPath(const std::wstring& winPath);   // absolute, "." and ".." resolved
bool rwLooksWin(const char* path);
std::string rwExePath();
std::string rwUnixCommand(const std::string& windowsCommandLine);
int rwHandleFd(HANDLE h);
FILETIME rwFileTime(time_t t, long nsec);
DWORD rwErrnoToWin(int e);

// a memory device context over pixels someone else owns (the graphical looks' canvas), so that
// BitBlt can copy it to the window
HDC rwCreateMemDC();
void rwSetMemDC(HDC dc, uint32_t* bits, int w, int h);
void rwDeleteMemDC(HDC dc);
