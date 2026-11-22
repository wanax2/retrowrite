// winlin.h - the slice of the Windows API that RetroWrite uses, declared for Linux.
//
// RetroWrite is written against Win32. On Linux the sources are compiled unchanged with
// linux/include on the include path, where <windows.h> and friends are one-line files that
// include this header; winlin.cpp (files, time, processes, settings) and winlin_ui.cpp (one
// SDL2 window, the message loop, the few GDI calls, the clipboard) implement it.
//
// Conventions kept from Windows so the application code needs no changes:
//   * wchar_t strings throughout (32-bit here; nothing in the shim assumes UTF-16)
//   * paths look like C:\home\user\file.txt - drive C: is "/", other letters are the mounted
//     removable drives - and are matched without regard to case when the exact name is absent
#pragma once
#ifndef RW_LINUX
#define RW_LINUX 1
#endif
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <cwchar>
#include <cwctype>
#include <strings.h>

// ------------------------------------------------------------------ basic types
typedef int BOOL;
typedef unsigned char BYTE;
typedef uint16_t WORD;
typedef uint32_t DWORD;
typedef int32_t LONG;
typedef uint32_t ULONG;
typedef int INT;
typedef unsigned int UINT;
typedef int16_t SHORT;
typedef uint16_t USHORT;
typedef int64_t LONGLONG;
typedef uint64_t ULONGLONG;
typedef uint64_t DWORD64;
typedef uintptr_t DWORD_PTR, ULONG_PTR, UINT_PTR;
typedef intptr_t INT_PTR, LONG_PTR;
typedef uintptr_t WPARAM;
typedef intptr_t LPARAM, LRESULT;
typedef int32_t HRESULT;
typedef wchar_t WCHAR;
typedef char CHAR;
typedef wchar_t *LPWSTR, *PWSTR, *LPOLESTR;
typedef const wchar_t *LPCWSTR, *PCWSTR;
typedef char *LPSTR;
typedef const char *LPCSTR;
typedef void *LPVOID, *PVOID;
typedef const void* LPCVOID;
typedef DWORD* LPDWORD;
typedef BYTE* LPBYTE;
typedef float FLOAT;
typedef size_t SIZE_T;
typedef WORD ATOM;
typedef DWORD COLORREF;
typedef DWORD LCID;

typedef void* HANDLE;
typedef HANDLE HWND, HDC, HINSTANCE, HMODULE, HGLOBAL, HLOCAL, HFONT, HBITMAP, HBRUSH, HPEN, HGDIOBJ, HRGN, HMENU,
    HCURSOR, HICON, HDROP, HRSRC, HMONITOR, HKL;
struct HKEY__;
typedef HKEY__* HKEY;
typedef HKEY* PHKEY;
typedef int SOCKET;

#ifndef TRUE
#define TRUE 1
#define FALSE 0
#endif
#define WINAPI
#define CALLBACK
#define APIENTRY
#define STDMETHODCALLTYPE
#define __stdcall
#define __cdecl
#define CONST const
#define VOID void
#define MAX_PATH 260
#define INVALID_HANDLE_VALUE ((HANDLE)(intptr_t)-1)
#define INFINITE 0xFFFFFFFFu
#define MAXDWORD 0xFFFFFFFFu

#define LOWORD(l) ((WORD)(((uintptr_t)(l)) & 0xffff))
#define HIWORD(l) ((WORD)((((uintptr_t)(l)) >> 16) & 0xffff))
#define LOBYTE(w) ((BYTE)(((uintptr_t)(w)) & 0xff))
#define HIBYTE(w) ((BYTE)((((uintptr_t)(w)) >> 8) & 0xff))
#define MAKEWORD(a, b) ((WORD)(((BYTE)(a)) | ((WORD)((BYTE)(b))) << 8))
#define MAKELONG(a, b) ((LONG)(((WORD)(a)) | ((DWORD)((WORD)(b))) << 16))
#define MAKELPARAM(l, h) ((LPARAM)(DWORD)MAKELONG(l, h))
#define MAKEWPARAM(l, h) ((WPARAM)(DWORD)MAKELONG(l, h))
#define RGB(r, g, b) ((COLORREF)(((BYTE)(r) | ((WORD)((BYTE)(g)) << 8)) | (((DWORD)(BYTE)(b)) << 16)))
#define GetRValue(c) ((BYTE)(c))
#define GetGValue(c) ((BYTE)((c) >> 8))
#define GetBValue(c) ((BYTE)((c) >> 16))
#define MAKEINTRESOURCEW(i) ((LPCWSTR)(uintptr_t)(WORD)(i))
#define MAKEINTRESOURCEA(i) ((LPCSTR)(uintptr_t)(WORD)(i))
#define MAKEINTRESOURCE MAKEINTRESOURCEW
#define TEXT(s) L##s
#define UNREFERENCED_PARAMETER(x) (void)(x)

// ------------------------------------------------------------------ HRESULT / errors
#define S_OK ((HRESULT)0)
#define S_FALSE ((HRESULT)1)
#define E_FAIL ((HRESULT)0x80004005)
#define E_NOTIMPL ((HRESULT)0x80004001)
#define E_NOINTERFACE ((HRESULT)0x80004002)
#define SUCCEEDED(hr) (((HRESULT)(hr)) >= 0)
#define FAILED(hr) (((HRESULT)(hr)) < 0)
enum {
    ERROR_SUCCESS = 0, NO_ERROR = 0, ERROR_FILE_NOT_FOUND = 2, ERROR_PATH_NOT_FOUND = 3, ERROR_ACCESS_DENIED = 5,
    ERROR_INVALID_HANDLE = 6, ERROR_NOT_ENOUGH_MEMORY = 8, ERROR_NO_MORE_FILES = 18, ERROR_CRC = 23,
    ERROR_SECTOR_NOT_FOUND = 27, ERROR_READ_FAULT = 30, ERROR_SHARING_VIOLATION = 32, ERROR_HANDLE_EOF = 38,
    ERROR_NOT_SUPPORTED = 50, ERROR_FILE_EXISTS = 80, ERROR_INVALID_PARAMETER = 87, ERROR_BROKEN_PIPE = 109,
    ERROR_DISK_FULL = 112, ERROR_INSUFFICIENT_BUFFER = 122, ERROR_DIR_NOT_EMPTY = 145, ERROR_ALREADY_EXISTS = 183,
    ERROR_MORE_DATA = 234, ERROR_NO_MORE_ITEMS = 259, ERROR_IO_DEVICE = 1117, ERROR_CANCELLED = 1223,
};
DWORD GetLastError();
void SetLastError(DWORD e);
UINT SetErrorMode(UINT m);
#define SEM_FAILCRITICALERRORS 1
#define SEM_NOOPENFILEERRORBOX 0x8000

// ------------------------------------------------------------------ C runtime names
FILE* _wfopen(const wchar_t* path, const wchar_t* mode);
wchar_t* _wgetenv(const wchar_t* name);
int _wremove(const wchar_t* path);
int _wrename(const wchar_t* from, const wchar_t* to);
int _wmkdir(const wchar_t* path);
int _wrmdir(const wchar_t* path);
int _wunlink(const wchar_t* path);
int _waccess(const wchar_t* path, int mode);
int _wchdir(const wchar_t* path);
inline int _wcsicmp(const wchar_t* a, const wchar_t* b) { return wcscasecmp(a, b); }
inline int _wcsnicmp(const wchar_t* a, const wchar_t* b, size_t n) { return wcsncasecmp(a, b, n); }
inline int _stricmp(const char* a, const char* b) { return strcasecmp(a, b); }
inline int _strnicmp(const char* a, const char* b, size_t n) { return strncasecmp(a, b, n); }
inline int stricmp(const char* a, const char* b) { return strcasecmp(a, b); }
inline int strnicmp(const char* a, const char* b, size_t n) { return strncasecmp(a, b, n); }
inline int lstrcmpiW(const wchar_t* a, const wchar_t* b) { return wcscasecmp(a, b); }
inline int lstrcmpiA(const char* a, const char* b) { return strcasecmp(a, b); }
inline int lstrcmpW(const wchar_t* a, const wchar_t* b) { return wcscmp(a, b); }
inline int lstrlenW(const wchar_t* a) { return a ? (int)wcslen(a) : 0; }
inline int _wtoi(const wchar_t* s) { return (int)wcstol(s, nullptr, 10); }
inline long long _wtoi64(const wchar_t* s) { return wcstoll(s, nullptr, 10); }
inline double _wtof(const wchar_t* s) { return wcstod(s, nullptr); }
inline long long _atoi64(const char* s) { return strtoll(s, nullptr, 10); }
inline int gmtime_s(struct tm* out, const time_t* t) { return gmtime_r(t, out) ? 0 : 1; }
inline int localtime_s(struct tm* out, const time_t* t) { return localtime_r(t, out) ? 0 : 1; }
inline time_t _mkgmtime(struct tm* t) { return timegm(t); }
#define _fseeki64 fseeko
#define _ftelli64 ftello
#define _strdup strdup
#define _wcsdup wcsdup
#define _snprintf snprintf
#define _vsnprintf vsnprintf
#define _fileno fileno
#define _getpid getpid
#define _popen popen
#define _pclose pclose
#define _alloca alloca
#define _countof(a) (sizeof(a) / sizeof((a)[0]))
#define ZeroMemory(p, n) memset((p), 0, (n))
#define CopyMemory(d, s, n) memcpy((d), (s), (n))
#define SecureZeroMemory(p, n) memset((p), 0, (n))
struct _stat64;  // (the sources use std::filesystem or the Win32 calls for file information)

// ------------------------------------------------------------------ time
struct SYSTEMTIME {
    WORD wYear, wMonth, wDayOfWeek, wDay, wHour, wMinute, wSecond, wMilliseconds;
};
struct FILETIME {
    DWORD dwLowDateTime, dwHighDateTime;
};
typedef SYSTEMTIME* LPSYSTEMTIME;
union LARGE_INTEGER {
    struct { DWORD LowPart; LONG HighPart; };
    struct { DWORD LowPart; LONG HighPart; } u;
    LONGLONG QuadPart;
};
union ULARGE_INTEGER {
    struct { DWORD LowPart; DWORD HighPart; };
    struct { DWORD LowPart; DWORD HighPart; } u;
    ULONGLONG QuadPart;
};
void GetLocalTime(SYSTEMTIME* st);
void GetSystemTime(SYSTEMTIME* st);
void GetSystemTimeAsFileTime(FILETIME* ft);
BOOL FileTimeToSystemTime(const FILETIME* ft, SYSTEMTIME* st);
BOOL SystemTimeToFileTime(const SYSTEMTIME* st, FILETIME* ft);
BOOL FileTimeToLocalFileTime(const FILETIME* ft, FILETIME* local);
BOOL LocalFileTimeToFileTime(const FILETIME* local, FILETIME* ft);
BOOL SystemTimeToTzSpecificLocalTime(const void* tz, const SYSTEMTIME* utc, SYSTEMTIME* local);
LONG CompareFileTime(const FILETIME* a, const FILETIME* b);
DWORD GetTickCount();
ULONGLONG GetTickCount64();
BOOL QueryPerformanceCounter(LARGE_INTEGER* c);
BOOL QueryPerformanceFrequency(LARGE_INTEGER* f);
void Sleep(DWORD ms);
BOOL GetSystemTimes(FILETIME* idle, FILETIME* kernel, FILETIME* user);

// ------------------------------------------------------------------ files
enum : DWORD {
    FILE_ATTRIBUTE_READONLY = 0x1, FILE_ATTRIBUTE_HIDDEN = 0x2, FILE_ATTRIBUTE_SYSTEM = 0x4,
    FILE_ATTRIBUTE_DIRECTORY = 0x10, FILE_ATTRIBUTE_ARCHIVE = 0x20, FILE_ATTRIBUTE_NORMAL = 0x80,
    FILE_ATTRIBUTE_TEMPORARY = 0x100, FILE_ATTRIBUTE_REPARSE_POINT = 0x400, FILE_ATTRIBUTE_COMPRESSED = 0x800,
    INVALID_FILE_ATTRIBUTES = 0xFFFFFFFFu, INVALID_FILE_SIZE = 0xFFFFFFFFu, INVALID_SET_FILE_POINTER = 0xFFFFFFFFu,
    GENERIC_READ = 0x80000000u, GENERIC_WRITE = 0x40000000u, GENERIC_ALL = 0x10000000u,
    FILE_SHARE_READ = 1, FILE_SHARE_WRITE = 2, FILE_SHARE_DELETE = 4,
    CREATE_NEW = 1, CREATE_ALWAYS = 2, OPEN_EXISTING = 3, OPEN_ALWAYS = 4, TRUNCATE_EXISTING = 5,
    FILE_FLAG_SEQUENTIAL_SCAN = 0x08000000, FILE_FLAG_BACKUP_SEMANTICS = 0x02000000, FILE_FLAG_OVERLAPPED = 0x40000000,
    FILE_FLAG_NO_BUFFERING = 0x20000000, FILE_FLAG_WRITE_THROUGH = 0x80000000u, FILE_FLAG_DELETE_ON_CLOSE = 0x04000000,
    FILE_BEGIN = 0, FILE_CURRENT = 1, FILE_END = 2,
    MOVEFILE_REPLACE_EXISTING = 1, MOVEFILE_COPY_ALLOWED = 2, MOVEFILE_WRITE_THROUGH = 8,
    FILE_READ_ONLY_VOLUME = 0x00080000, FILE_READ_ATTRIBUTES = 0x80, FILE_WRITE_ATTRIBUTES = 0x100,
    DRIVE_UNKNOWN = 0, DRIVE_NO_ROOT_DIR = 1, DRIVE_REMOVABLE = 2, DRIVE_FIXED = 3, DRIVE_REMOTE = 4, DRIVE_CDROM = 5,
    DRIVE_RAMDISK = 6,
};
struct WIN32_FIND_DATAW {
    DWORD dwFileAttributes;
    FILETIME ftCreationTime, ftLastAccessTime, ftLastWriteTime;
    DWORD nFileSizeHigh, nFileSizeLow, dwReserved0, dwReserved1;
    wchar_t cFileName[MAX_PATH];
    wchar_t cAlternateFileName[14];
};
typedef WIN32_FIND_DATAW WIN32_FIND_DATA;
struct WIN32_FILE_ATTRIBUTE_DATA {
    DWORD dwFileAttributes;
    FILETIME ftCreationTime, ftLastAccessTime, ftLastWriteTime;
    DWORD nFileSizeHigh, nFileSizeLow;
};
struct BY_HANDLE_FILE_INFORMATION {
    DWORD dwFileAttributes;
    FILETIME ftCreationTime, ftLastAccessTime, ftLastWriteTime;
    DWORD dwVolumeSerialNumber, nFileSizeHigh, nFileSizeLow, nNumberOfLinks, nFileIndexHigh, nFileIndexLow;
};
enum GET_FILEEX_INFO_LEVELS { GetFileExInfoStandard = 0 };
struct SECURITY_ATTRIBUTES {
    DWORD nLength;
    void* lpSecurityDescriptor;
    BOOL bInheritHandle;
};
typedef SECURITY_ATTRIBUTES* LPSECURITY_ATTRIBUTES;
struct OVERLAPPED {
    uintptr_t Internal, InternalHigh;
    DWORD Offset, OffsetHigh;
    HANDLE hEvent;
};
typedef OVERLAPPED* LPOVERLAPPED;

HANDLE CreateFileW(const wchar_t* path, DWORD access, DWORD share, SECURITY_ATTRIBUTES* sa, DWORD disp, DWORD flags, HANDLE tmpl);
HANDLE CreateFileA(const char* path, DWORD access, DWORD share, SECURITY_ATTRIBUTES* sa, DWORD disp, DWORD flags, HANDLE tmpl);
BOOL ReadFile(HANDLE h, void* buf, DWORD n, DWORD* got, OVERLAPPED* ov);
BOOL WriteFile(HANDLE h, const void* buf, DWORD n, DWORD* wrote, OVERLAPPED* ov);
BOOL CloseHandle(HANDLE h);
BOOL FlushFileBuffers(HANDLE h);
DWORD SetFilePointer(HANDLE h, LONG dist, LONG* high, DWORD method);
BOOL SetFilePointerEx(HANDLE h, LARGE_INTEGER dist, LARGE_INTEGER* newPos, DWORD method);
BOOL SetEndOfFile(HANDLE h);
DWORD GetFileSize(HANDLE h, DWORD* high);
BOOL GetFileSizeEx(HANDLE h, LARGE_INTEGER* size);
BOOL GetFileTime(HANDLE h, FILETIME* c, FILETIME* a, FILETIME* w);
BOOL SetFileTime(HANDLE h, const FILETIME* c, const FILETIME* a, const FILETIME* w);
BOOL GetFileInformationByHandle(HANDLE h, BY_HANDLE_FILE_INFORMATION* info);
BOOL DeviceIoControl(HANDLE h, DWORD code, void* in, DWORD inSize, void* out, DWORD outSize, DWORD* returned, OVERLAPPED* ov);
BOOL CancelSynchronousIo(HANDLE thread);
BOOL CancelIo(HANDLE h);

HANDLE FindFirstFileW(const wchar_t* pattern, WIN32_FIND_DATAW* fd);
BOOL FindNextFileW(HANDLE h, WIN32_FIND_DATAW* fd);
BOOL FindClose(HANDLE h);
DWORD GetFileAttributesW(const wchar_t* path);
BOOL SetFileAttributesW(const wchar_t* path, DWORD attrs);
BOOL GetFileAttributesExW(const wchar_t* path, GET_FILEEX_INFO_LEVELS lvl, void* data);
BOOL CreateDirectoryW(const wchar_t* path, SECURITY_ATTRIBUTES* sa);
BOOL RemoveDirectoryW(const wchar_t* path);
BOOL DeleteFileW(const wchar_t* path);
BOOL CopyFileW(const wchar_t* from, const wchar_t* to, BOOL failIfExists);
BOOL MoveFileW(const wchar_t* from, const wchar_t* to);
BOOL MoveFileExW(const wchar_t* from, const wchar_t* to, DWORD flags);
BOOL ReplaceFileW(const wchar_t* replaced, const wchar_t* replacement, const wchar_t* backup, DWORD flags, void*, void*);
DWORD GetCurrentDirectoryW(DWORD n, wchar_t* buf);
BOOL SetCurrentDirectoryW(const wchar_t* path);
DWORD GetFullPathNameW(const wchar_t* path, DWORD n, wchar_t* buf, wchar_t** filePart);
DWORD GetLongPathNameW(const wchar_t* path, wchar_t* buf, DWORD n);
DWORD GetShortPathNameW(const wchar_t* path, wchar_t* buf, DWORD n);
DWORD GetTempPathW(DWORD n, wchar_t* buf);
UINT GetTempFileNameW(const wchar_t* dir, const wchar_t* prefix, UINT unique, wchar_t* out);
DWORD GetModuleFileNameW(HMODULE m, wchar_t* buf, DWORD n);
DWORD SearchPathW(const wchar_t* path, const wchar_t* file, const wchar_t* ext, DWORD n, wchar_t* buf, wchar_t** filePart);
DWORD GetLogicalDrives();
UINT GetDriveTypeW(const wchar_t* root);
BOOL GetDiskFreeSpaceExW(const wchar_t* dir, ULARGE_INTEGER* avail, ULARGE_INTEGER* total, ULARGE_INTEGER* totalFree);
BOOL GetDiskFreeSpaceW(const wchar_t* root, DWORD* sectorsPerCluster, DWORD* bytesPerSector, DWORD* freeClusters, DWORD* clusters);
BOOL GetVolumeInformationW(const wchar_t* root, wchar_t* label, DWORD labelN, DWORD* serial, DWORD* maxComp, DWORD* flags,
                           wchar_t* fsName, DWORD fsN);
DWORD QueryDosDeviceA(const char* dev, char* out, DWORD n);
DWORD QueryDosDeviceW(const wchar_t* dev, wchar_t* out, DWORD n);

// INI files (the settings)
DWORD GetPrivateProfileStringW(const wchar_t* sec, const wchar_t* key, const wchar_t* def, wchar_t* out, DWORD n, const wchar_t* file);
UINT GetPrivateProfileIntW(const wchar_t* sec, const wchar_t* key, INT def, const wchar_t* file);
BOOL WritePrivateProfileStringW(const wchar_t* sec, const wchar_t* key, const wchar_t* val, const wchar_t* file);

// ------------------------------------------------------------------ strings / code pages
enum : UINT { CP_ACP = 0, CP_OEMCP = 1, CP_UTF7 = 65000, CP_UTF8 = 65001 };
#define MB_ERR_INVALID_CHARS 8
#define WC_NO_BEST_FIT_CHARS 0x400
int MultiByteToWideChar(UINT cp, DWORD flags, const char* s, int n, wchar_t* out, int outN);
int WideCharToMultiByte(UINT cp, DWORD flags, const wchar_t* s, int n, char* out, int outN, const char* def, BOOL* usedDef);
UINT GetACP();
UINT GetOEMCP();
wchar_t* CharUpperW(wchar_t* s);
wchar_t* CharLowerW(wchar_t* s);
DWORD CharUpperBuffW(wchar_t* s, DWORD n);
int CompareStringW(LCID l, DWORD flags, const wchar_t* a, int an, const wchar_t* b, int bn);
#define LOCALE_USER_DEFAULT 0x400
#define NORM_IGNORECASE 1
#define CSTR_LESS_THAN 1
#define CSTR_EQUAL 2
#define CSTR_GREATER_THAN 3

// ------------------------------------------------------------------ memory
#define GMEM_FIXED 0
#define GMEM_MOVEABLE 2
#define GMEM_ZEROINIT 0x40
#define GHND 0x42
#define GPTR 0x40
#define LMEM_FIXED 0
#define LPTR 0x40
HGLOBAL GlobalAlloc(UINT flags, size_t n);
void* GlobalLock(HGLOBAL h);
BOOL GlobalUnlock(HGLOBAL h);
HGLOBAL GlobalFree(HGLOBAL h);
size_t GlobalSize(HGLOBAL h);
HLOCAL LocalAlloc(UINT flags, size_t n);
HLOCAL LocalFree(HLOCAL h);
void CoTaskMemFree(void* p);
struct MEMORYSTATUSEX {
    DWORD dwLength, dwMemoryLoad;
    ULONGLONG ullTotalPhys, ullAvailPhys, ullTotalPageFile, ullAvailPageFile, ullTotalVirtual, ullAvailVirtual,
        ullAvailExtendedVirtual;
};
BOOL GlobalMemoryStatusEx(MEMORYSTATUSEX* m);

// ------------------------------------------------------------------ system information
struct SYSTEM_INFO {
    union {
        DWORD dwOemId;
        struct { WORD wProcessorArchitecture, wReserved; };
    };
    DWORD dwPageSize;
    void *lpMinimumApplicationAddress, *lpMaximumApplicationAddress;
    DWORD_PTR dwActiveProcessorMask;
    DWORD dwNumberOfProcessors, dwProcessorType, dwAllocationGranularity;
    WORD wProcessorLevel, wProcessorRevision;
};
enum { PROCESSOR_ARCHITECTURE_INTEL = 0, PROCESSOR_ARCHITECTURE_ARM = 5, PROCESSOR_ARCHITECTURE_AMD64 = 9,
       PROCESSOR_ARCHITECTURE_ARM64 = 12 };
void GetSystemInfo(SYSTEM_INFO* si);
void GetNativeSystemInfo(SYSTEM_INFO* si);
struct OSVERSIONINFOW {
    DWORD dwOSVersionInfoSize, dwMajorVersion, dwMinorVersion, dwBuildNumber, dwPlatformId;
    wchar_t szCSDVersion[128];
};
struct OSVERSIONINFOEXW : OSVERSIONINFOW {
    WORD wServicePackMajor, wServicePackMinor, wSuiteMask;
    BYTE wProductType, wReserved;
};
BOOL GetVersionExW(OSVERSIONINFOW* v);
#define MAX_COMPUTERNAME_LENGTH 31
#define UNLEN 256
BOOL GetComputerNameW(wchar_t* buf, DWORD* n);
BOOL GetUserNameW(wchar_t* buf, DWORD* n);
DWORD GetEnvironmentVariableW(const wchar_t* name, wchar_t* buf, DWORD n);
BOOL SetEnvironmentVariableW(const wchar_t* name, const wchar_t* value);
DWORD ExpandEnvironmentStringsW(const wchar_t* src, wchar_t* dst, DWORD n);
HMODULE GetModuleHandleW(const wchar_t* name);
void* GetProcAddress(HMODULE m, const char* name);
HMODULE LoadLibraryW(const wchar_t* name);
BOOL FreeLibrary(HMODULE m);
wchar_t* GetCommandLineW();
wchar_t** CommandLineToArgvW(const wchar_t* cmd, int* argc);
BOOL Beep(DWORD freq, DWORD ms);
BOOL MessageBeep(UINT type);
void OutputDebugStringW(const wchar_t* s);
void OutputDebugStringA(const char* s);
BOOL IsDebuggerPresent();

// resources compiled into the Windows program (the thesaurus, the bundled Amber Pro): on Linux
// they are files next to the executable, see winlin.cpp
HRSRC FindResourceW(HMODULE m, const wchar_t* name, const wchar_t* type);
HRSRC FindResourceA(HMODULE m, const char* name, const char* type);
HGLOBAL LoadResource(HMODULE m, HRSRC r);
void* LockResource(HGLOBAL h);
DWORD SizeofResource(HMODULE m, HRSRC r);
#define RT_RCDATA MAKEINTRESOURCEW(10)

// version information of a file: none here
struct VS_FIXEDFILEINFO {
    DWORD dwSignature, dwStrucVersion, dwFileVersionMS, dwFileVersionLS, dwProductVersionMS, dwProductVersionLS,
        dwFileFlagsMask, dwFileFlags, dwFileOS, dwFileType, dwFileSubtype, dwFileDateMS, dwFileDateLS;
};
DWORD GetFileVersionInfoSizeW(const wchar_t* file, DWORD* handle);
BOOL GetFileVersionInfoW(const wchar_t* file, DWORD handle, DWORD n, void* data);
BOOL VerQueryValueW(const void* block, const wchar_t* sub, void** out, UINT* len);

// ------------------------------------------------------------------ processes, threads, synchronisation
struct STARTUPINFOW {
    DWORD cb;
    wchar_t *lpReserved, *lpDesktop, *lpTitle;
    DWORD dwX, dwY, dwXSize, dwYSize, dwXCountChars, dwYCountChars, dwFillAttribute, dwFlags;
    WORD wShowWindow, cbReserved2;
    BYTE* lpReserved2;
    HANDLE hStdInput, hStdOutput, hStdError;
};
struct PROCESS_INFORMATION {
    HANDLE hProcess, hThread;
    DWORD dwProcessId, dwThreadId;
};
enum : DWORD {
    STARTF_USESHOWWINDOW = 1, STARTF_USESTDHANDLES = 0x100,
    CREATE_NEW_CONSOLE = 0x10, CREATE_NO_WINDOW = 0x08000000, CREATE_SUSPENDED = 4, DETACHED_PROCESS = 8,
    CREATE_NEW_PROCESS_GROUP = 0x200, CREATE_UNICODE_ENVIRONMENT = 0x400, CREATE_BREAKAWAY_FROM_JOB = 0x01000000,
    STACK_SIZE_PARAM_IS_A_RESERVATION = 0x10000,
    WAIT_OBJECT_0 = 0, WAIT_TIMEOUT = 258, WAIT_FAILED = 0xFFFFFFFFu, WAIT_ABANDONED = 0x80,
    STILL_ACTIVE = 259, HANDLE_FLAG_INHERIT = 1,
    STD_INPUT_HANDLE = (DWORD)-10, STD_OUTPUT_HANDLE = (DWORD)-11, STD_ERROR_HANDLE = (DWORD)-12,
    PROCESS_QUERY_LIMITED_INFORMATION = 0x1000, PROCESS_TERMINATE = 1, SYNCHRONIZE = 0x100000,
};
BOOL CreateProcessW(const wchar_t* app, wchar_t* cmd, SECURITY_ATTRIBUTES* pa, SECURITY_ATTRIBUTES* ta, BOOL inherit,
                    DWORD flags, void* env, const wchar_t* cwd, STARTUPINFOW* si, PROCESS_INFORMATION* pi);
BOOL TerminateProcess(HANDLE p, UINT code);
BOOL GetExitCodeProcess(HANDLE p, DWORD* code);
DWORD WaitForSingleObject(HANDLE h, DWORD ms);
DWORD WaitForMultipleObjects(DWORD n, const HANDLE* h, BOOL all, DWORD ms);
DWORD GetCurrentProcessId();
DWORD GetCurrentThreadId();
HANDLE GetCurrentProcess();
HANDLE GetCurrentThread();
HANDLE OpenProcess(DWORD access, BOOL inherit, DWORD pid);
BOOL QueryFullProcessImageNameW(HANDLE p, DWORD flags, wchar_t* buf, DWORD* n);
BOOL CreatePipe(HANDLE* rd, HANDLE* wr, SECURITY_ATTRIBUTES* sa, DWORD size);
BOOL PeekNamedPipe(HANDLE h, void* buf, DWORD n, DWORD* got, DWORD* avail, DWORD* left);
BOOL SetHandleInformation(HANDLE h, DWORD mask, DWORD flags);
BOOL DuplicateHandle(HANDLE sp, HANDLE h, HANDLE tp, HANDLE* out, DWORD access, BOOL inherit, DWORD opts);
#define DUPLICATE_SAME_ACCESS 2
HANDLE GetStdHandle(DWORD which);
typedef DWORD (*LPTHREAD_START_ROUTINE)(void*);
HANDLE CreateThread(SECURITY_ATTRIBUTES* sa, size_t stack, LPTHREAD_START_ROUTINE fn, void* arg, DWORD flags, DWORD* tid);
DWORD ResumeThread(HANDLE t);
HANDLE CreateEventW(SECURITY_ATTRIBUTES* sa, BOOL manual, BOOL initial, const wchar_t* name);
BOOL SetEvent(HANDLE e);
BOOL ResetEvent(HANDLE e);
HANDLE CreateMutexW(SECURITY_ATTRIBUTES* sa, BOOL owned, const wchar_t* name);
BOOL ReleaseMutex(HANDLE m);
struct CRITICAL_SECTION {
    void* impl;
};
void InitializeCriticalSection(CRITICAL_SECTION* cs);
void DeleteCriticalSection(CRITICAL_SECTION* cs);
void EnterCriticalSection(CRITICAL_SECTION* cs);
void LeaveCriticalSection(CRITICAL_SECTION* cs);
LONG InterlockedExchange(volatile LONG* target, LONG v);
LONG InterlockedIncrement(volatile LONG* target);
LONG InterlockedDecrement(volatile LONG* target);
// job objects (a child process tree that dies with us): the child is put in its own process
// group instead, and TerminateJobObject signals the group
struct JOBOBJECT_BASIC_LIMIT_INFORMATION {
    LARGE_INTEGER PerProcessUserTimeLimit, PerJobUserTimeLimit;
    DWORD LimitFlags;
    size_t MinimumWorkingSetSize, MaximumWorkingSetSize;
    DWORD ActiveProcessLimit;
    uintptr_t Affinity;
    DWORD PriorityClass, SchedulingClass;
};
struct IO_COUNTERS {
    ULONGLONG ReadOperationCount, WriteOperationCount, OtherOperationCount, ReadTransferCount, WriteTransferCount,
        OtherTransferCount;
};
struct JOBOBJECT_EXTENDED_LIMIT_INFORMATION {
    JOBOBJECT_BASIC_LIMIT_INFORMATION BasicLimitInformation;
    IO_COUNTERS IoInfo;
    size_t ProcessMemoryLimit, JobMemoryLimit, PeakProcessMemoryUsed, PeakJobMemoryUsed;
};
enum { JobObjectExtendedLimitInformation = 9 };
#define JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE 0x2000
HANDLE CreateJobObjectW(SECURITY_ATTRIBUTES* sa, const wchar_t* name);
BOOL SetInformationJobObject(HANDLE job, int cls, void* info, DWORD n);
BOOL AssignProcessToJobObject(HANDLE job, HANDLE process);
BOOL TerminateJobObject(HANDLE job, UINT code);

// ------------------------------------------------------------------ registry (there is none: every call fails)
#define HKEY_CLASSES_ROOT ((HKEY)(uintptr_t)0x80000000u)
#define HKEY_CURRENT_USER ((HKEY)(uintptr_t)0x80000001u)
#define HKEY_LOCAL_MACHINE ((HKEY)(uintptr_t)0x80000002u)
enum : DWORD {
    KEY_READ = 0x20019, KEY_WRITE = 0x20006, KEY_SET_VALUE = 2, KEY_QUERY_VALUE = 1, KEY_ALL_ACCESS = 0xF003F,
    KEY_WOW64_64KEY = 0x100, REG_SZ = 1, REG_EXPAND_SZ = 2, REG_BINARY = 3, REG_DWORD = 4, REG_MULTI_SZ = 7,
    REG_OPTION_NON_VOLATILE = 0,
};
typedef LONG LSTATUS;
LSTATUS RegOpenKeyExW(HKEY root, const wchar_t* sub, DWORD opts, DWORD sam, HKEY* out);
LSTATUS RegCreateKeyExW(HKEY root, const wchar_t* sub, DWORD, wchar_t*, DWORD opts, DWORD sam, SECURITY_ATTRIBUTES*, HKEY* out, DWORD* disp);
LSTATUS RegQueryValueExW(HKEY k, const wchar_t* name, DWORD*, DWORD* type, BYTE* data, DWORD* n);
LSTATUS RegSetValueExW(HKEY k, const wchar_t* name, DWORD, DWORD type, const BYTE* data, DWORD n);
LSTATUS RegDeleteValueW(HKEY k, const wchar_t* name);
LSTATUS RegDeleteKeyW(HKEY k, const wchar_t* sub);
LSTATUS RegDeleteTreeW(HKEY k, const wchar_t* sub);
LSTATUS RegEnumKeyExW(HKEY k, DWORD i, wchar_t* name, DWORD* n, DWORD*, wchar_t*, DWORD*, FILETIME*);
LSTATUS RegEnumValueW(HKEY k, DWORD i, wchar_t* name, DWORD* n, DWORD*, DWORD* type, BYTE* data, DWORD* dn);
LSTATUS RegGetValueW(HKEY k, const wchar_t* sub, const wchar_t* name, DWORD flags, DWORD* type, void* data, DWORD* n);
LSTATUS RegCloseKey(HKEY k);
#define RRF_RT_REG_SZ 2
#define RRF_RT_REG_DWORD 0x10
#define RRF_RT_ANY 0xFFFF

// ------------------------------------------------------------------ geometry and windows
struct POINT { LONG x, y; };
struct SIZE { LONG cx, cy; };
struct RECT { LONG left, top, right, bottom; };
typedef RECT *LPRECT;
typedef const RECT* LPCRECT;
typedef POINT* LPPOINT;
struct MSG {
    HWND hwnd;
    UINT message;
    WPARAM wParam;
    LPARAM lParam;
    DWORD time;
    POINT pt;
};
typedef LRESULT (*WNDPROC)(HWND, UINT, WPARAM, LPARAM);
typedef void (*TIMERPROC)(HWND, UINT, UINT_PTR, DWORD);
struct WNDCLASSEXW {
    UINT cbSize, style;
    WNDPROC lpfnWndProc;
    int cbClsExtra, cbWndExtra;
    HINSTANCE hInstance;
    HICON hIcon;
    HCURSOR hCursor;
    HBRUSH hbrBackground;
    const wchar_t *lpszMenuName, *lpszClassName;
    HICON hIconSm;
};
struct PAINTSTRUCT {
    HDC hdc;
    BOOL fErase;
    RECT rcPaint;
    BOOL fRestore, fIncUpdate;
    BYTE rgbReserved[32];
};
struct WINDOWPLACEMENT {
    UINT length, flags, showCmd;
    POINT ptMinPosition, ptMaxPosition;
    RECT rcNormalPosition;
};
struct MINMAXINFO {
    POINT ptReserved, ptMaxSize, ptMaxPosition, ptMinTrackSize, ptMaxTrackSize;
};
struct MONITORINFO {
    DWORD cbSize;
    RECT rcMonitor, rcWork;
    DWORD dwFlags;
};
struct COPYDATASTRUCT {
    ULONG_PTR dwData;
    DWORD cbData;
    void* lpData;
};
struct CREATESTRUCTW {
    void* lpCreateParams;
};
enum : UINT {
    WM_NULL = 0, WM_CREATE = 1, WM_DESTROY = 2, WM_MOVE = 3, WM_SIZE = 5, WM_ACTIVATE = 6, WM_SETFOCUS = 7,
    WM_KILLFOCUS = 8, WM_PAINT = 0xF, WM_CLOSE = 0x10, WM_QUIT = 0x12, WM_ERASEBKGND = 0x14, WM_ACTIVATEAPP = 0x1C,
    WM_SETCURSOR = 0x20, WM_GETMINMAXINFO = 0x24, WM_COPYDATA = 0x4A, WM_NCDESTROY = 0x82, WM_KEYDOWN = 0x100,
    WM_KEYUP = 0x101, WM_CHAR = 0x102, WM_SYSKEYDOWN = 0x104, WM_SYSKEYUP = 0x105, WM_SYSCHAR = 0x106,
    WM_COMMAND = 0x111, WM_SYSCOMMAND = 0x112, WM_TIMER = 0x113, WM_MOUSEMOVE = 0x200, WM_LBUTTONDOWN = 0x201,
    WM_LBUTTONUP = 0x202, WM_LBUTTONDBLCLK = 0x203, WM_RBUTTONDOWN = 0x204, WM_RBUTTONUP = 0x205,
    WM_RBUTTONDBLCLK = 0x206, WM_MBUTTONDOWN = 0x207, WM_MBUTTONUP = 0x208, WM_MOUSEWHEEL = 0x20A,
    WM_DROPFILES = 0x233, WM_DPICHANGED = 0x2E0, WM_USER = 0x400, WM_APP = 0x8000,
};
enum : DWORD {
    WS_OVERLAPPED = 0, WS_CAPTION = 0xC00000, WS_SYSMENU = 0x80000, WS_THICKFRAME = 0x40000, WS_MINIMIZEBOX = 0x20000,
    WS_MAXIMIZEBOX = 0x10000, WS_OVERLAPPEDWINDOW = 0xCF0000, WS_POPUP = 0x80000000u, WS_VISIBLE = 0x10000000,
    WS_EX_TOPMOST = 8, WS_EX_APPWINDOW = 0x40000,
    CS_VREDRAW = 1, CS_HREDRAW = 2, CS_DBLCLKS = 8, CS_OWNDC = 0x20,
    SW_HIDE = 0, SW_SHOWNORMAL = 1, SW_NORMAL = 1, SW_SHOWMINIMIZED = 2, SW_SHOWMAXIMIZED = 3, SW_MAXIMIZE = 3,
    SW_SHOWNOACTIVATE = 4, SW_SHOW = 5, SW_MINIMIZE = 6, SW_SHOWMINNOACTIVE = 7, SW_RESTORE = 9, SW_SHOWDEFAULT = 10,
    SWP_NOSIZE = 1, SWP_NOMOVE = 2, SWP_NOZORDER = 4, SWP_NOACTIVATE = 0x10, SWP_FRAMECHANGED = 0x20,
    SWP_SHOWWINDOW = 0x40, SWP_NOOWNERZORDER = 0x200,
    SM_CXSCREEN = 0, SM_CYSCREEN = 1, SM_MOUSEPRESENT = 19, SM_CMOUSEBUTTONS = 43, SM_CXVIRTUALSCREEN = 78,
    SM_CYVIRTUALSCREEN = 79,
    SPI_GETWORKAREA = 0x30, MONITOR_DEFAULTTONULL = 0, MONITOR_DEFAULTTOPRIMARY = 1, MONITOR_DEFAULTTONEAREST = 2,
    MK_LBUTTON = 1, MK_RBUTTON = 2, MK_SHIFT = 4, MK_CONTROL = 8, WHEEL_DELTA = 120,
    MAPVK_VK_TO_VSC = 0, MAPVK_VSC_TO_VK = 1, MAPVK_VK_TO_CHAR = 2,
    MB_OK = 0, MB_OKCANCEL = 1, MB_ABORTRETRYIGNORE = 2, MB_YESNOCANCEL = 3, MB_YESNO = 4, MB_RETRYCANCEL = 5,
    MB_ICONERROR = 0x10, MB_ICONSTOP = 0x10, MB_ICONHAND = 0x10, MB_ICONQUESTION = 0x20, MB_ICONWARNING = 0x30,
    MB_ICONEXCLAMATION = 0x30, MB_ICONINFORMATION = 0x40, MB_ICONASTERISK = 0x40, MB_DEFBUTTON2 = 0x100,
    MB_DEFBUTTON3 = 0x200, MB_SETFOREGROUND = 0x10000, MB_TOPMOST = 0x40000, MB_TASKMODAL = 0x2000,
    IDOK = 1, IDCANCEL = 2, IDABORT = 3, IDRETRY = 4, IDIGNORE = 5, IDYES = 6, IDNO = 7,
    SMTO_ABORTIFHUNG = 2, SMTO_NORMAL = 0,
    IMAGE_BITMAP = 0, IMAGE_ICON = 1, IMAGE_CURSOR = 2, LR_DEFAULTCOLOR = 0, LR_SHARED = 0x8000,
    SC_CLOSE = 0xF060, SC_MINIMIZE = 0xF020, SC_MAXIMIZE = 0xF030, SC_RESTORE = 0xF120,
    MF_BYPOSITION = 0x400, MF_BYCOMMAND = 0,
};
#define GWL_STYLE (-16)
#define GWL_EXSTYLE (-20)
#define GWLP_USERDATA (-21)
#define HWND_TOP ((HWND)0)
#define HWND_TOPMOST ((HWND)(intptr_t)-1)
#define HWND_NOTOPMOST ((HWND)(intptr_t)-2)
#define HWND_BROADCAST ((HWND)(intptr_t)0xffff)
#define CW_USEDEFAULT ((int)0x80000000)
#define IDC_ARROW MAKEINTRESOURCEW(32512)
#define IDC_IBEAM MAKEINTRESOURCEW(32513)
#define IDC_WAIT MAKEINTRESOURCEW(32514)
#define IDC_HAND MAKEINTRESOURCEW(32649)
#define IDI_APPLICATION MAKEINTRESOURCEW(32512)
#define GET_WHEEL_DELTA_WPARAM(wp) ((short)HIWORD(wp))
#define GET_KEYSTATE_WPARAM(wp) (LOWORD(wp))
#define GET_X_LPARAM(lp) ((int)(short)LOWORD(lp))
#define GET_Y_LPARAM(lp) ((int)(short)HIWORD(lp))

ATOM RegisterClassExW(const WNDCLASSEXW* wc);
HWND CreateWindowExW(DWORD ex, const wchar_t* cls, const wchar_t* title, DWORD style, int x, int y, int w, int h, HWND parent,
                     HMENU menu, HINSTANCE inst, void* param);
BOOL DestroyWindow(HWND h);
BOOL ShowWindow(HWND h, int cmd);
BOOL UpdateWindow(HWND h);
BOOL IsWindow(HWND h);
BOOL IsIconic(HWND h);
BOOL IsZoomed(HWND h);
BOOL IsWindowVisible(HWND h);
BOOL GetClientRect(HWND h, RECT* r);
BOOL GetWindowRect(HWND h, RECT* r);
BOOL SetWindowPos(HWND h, HWND after, int x, int y, int w, int cy, UINT flags);
BOOL MoveWindow(HWND h, int x, int y, int w, int cy, BOOL repaint);
BOOL SetWindowTextW(HWND h, const wchar_t* text);
LONG_PTR GetWindowLongPtrW(HWND h, int idx);
LONG_PTR SetWindowLongPtrW(HWND h, int idx, LONG_PTR v);
inline LONG GetWindowLongW(HWND h, int idx) { return (LONG)GetWindowLongPtrW(h, idx); }
inline LONG SetWindowLongW(HWND h, int idx, LONG v) { return (LONG)SetWindowLongPtrW(h, idx, v); }
BOOL GetWindowPlacement(HWND h, WINDOWPLACEMENT* p);
BOOL SetWindowPlacement(HWND h, const WINDOWPLACEMENT* p);
BOOL AdjustWindowRectEx(RECT* r, DWORD style, BOOL menu, DWORD ex);
BOOL SystemParametersInfoW(UINT action, UINT param, void* data, UINT flags);
int GetSystemMetrics(int idx);
HMONITOR MonitorFromWindow(HWND h, DWORD flags);
BOOL GetMonitorInfoW(HMONITOR m, MONITORINFO* mi);
HWND GetForegroundWindow();
BOOL SetForegroundWindow(HWND h);
BOOL AllowSetForegroundWindow(DWORD pid);
HWND GetActiveWindow();
HWND SetFocus(HWND h);
HWND GetFocus();
HWND SetCapture(HWND h);
BOOL ReleaseCapture();
HWND FindWindowW(const wchar_t* cls, const wchar_t* title);
DWORD GetWindowThreadProcessId(HWND h, DWORD* pid);
BOOL InvalidateRect(HWND h, const RECT* r, BOOL erase);
HDC BeginPaint(HWND h, PAINTSTRUCT* ps);
BOOL EndPaint(HWND h, const PAINTSTRUCT* ps);
HDC GetDC(HWND h);
int ReleaseDC(HWND h, HDC dc);
UINT_PTR SetTimer(HWND h, UINT_PTR id, UINT ms, TIMERPROC proc);
BOOL KillTimer(HWND h, UINT_PTR id);
BOOL GetMessageW(MSG* m, HWND h, UINT lo, UINT hi);
BOOL PeekMessageW(MSG* m, HWND h, UINT lo, UINT hi, UINT remove);
#define PM_NOREMOVE 0
#define PM_REMOVE 1
BOOL TranslateMessage(const MSG* m);
LRESULT DispatchMessageW(const MSG* m);
BOOL PostMessageW(HWND h, UINT m, WPARAM wp, LPARAM lp);
LRESULT SendMessageW(HWND h, UINT m, WPARAM wp, LPARAM lp);
LRESULT SendMessageTimeoutW(HWND h, UINT m, WPARAM wp, LPARAM lp, UINT flags, UINT ms, DWORD_PTR* result);
void PostQuitMessage(int code);
LRESULT DefWindowProcW(HWND h, UINT m, WPARAM wp, LPARAM lp);
int MessageBoxW(HWND h, const wchar_t* text, const wchar_t* title, UINT type);
int MessageBoxA(HWND h, const char* text, const char* title, UINT type);
HCURSOR LoadCursorW(HINSTANCE i, const wchar_t* name);
HCURSOR SetCursor(HCURSOR c);
int ShowCursor(BOOL show);
HICON LoadIconW(HINSTANCE i, const wchar_t* name);
HANDLE LoadImageW(HINSTANCE i, const wchar_t* name, UINT type, int cx, int cy, UINT flags);
BOOL GetCursorPos(POINT* p);
BOOL ScreenToClient(HWND h, POINT* p);
BOOL ClientToScreen(HWND h, POINT* p);
SHORT GetKeyState(int vk);
SHORT GetAsyncKeyState(int vk);
UINT MapVirtualKeyW(UINT code, UINT type);
int GetKeyboardType(int which);
BOOL SetProcessDPIAware();
UINT GetDpiForWindow(HWND h);
HMENU GetSystemMenu(HWND h, BOOL revert);
int GetMenuItemCount(HMENU m);
int GetMenuStringW(HMENU m, UINT item, wchar_t* buf, int n, UINT flags);
BOOL DestroyMenu(HMENU m);
struct KEYBDINPUT {
    WORD wVk, wScan;
    DWORD dwFlags, time;
    ULONG_PTR dwExtraInfo;
};
struct INPUT {
    DWORD type;
    union {
        KEYBDINPUT ki;
        BYTE pad[32];
    };
};
#define INPUT_KEYBOARD 1
#define KEYEVENTF_KEYUP 2
UINT SendInput(UINT n, INPUT* in, int size);
struct DISPLAY_DEVICEW {
    DWORD cb;
    wchar_t DeviceName[32], DeviceString[128];
    DWORD StateFlags;
    wchar_t DeviceID[128], DeviceKey[128];
};
#define DISPLAY_DEVICE_PRIMARY_DEVICE 4
BOOL EnumDisplayDevicesW(const wchar_t* dev, DWORD i, DISPLAY_DEVICEW* dd, DWORD flags);

// virtual keys (macros, as in the Windows headers: some sources define the ones they use themselves)
#define VK_LBUTTON 0x01
#define VK_RBUTTON 0x02
#define VK_CANCEL 0x03
#define VK_BACK 0x08
#define VK_TAB 0x09
#define VK_CLEAR 0x0C
#define VK_RETURN 0x0D
#define VK_SHIFT 0x10
#define VK_CONTROL 0x11
#define VK_MENU 0x12
#define VK_PAUSE 0x13
#define VK_CAPITAL 0x14
#define VK_ESCAPE 0x1B
#define VK_SPACE 0x20
#define VK_PRIOR 0x21
#define VK_NEXT 0x22
#define VK_END 0x23
#define VK_HOME 0x24
#define VK_LEFT 0x25
#define VK_UP 0x26
#define VK_RIGHT 0x27
#define VK_DOWN 0x28
#define VK_SELECT 0x29
#define VK_PRINT 0x2A
#define VK_SNAPSHOT 0x2C
#define VK_INSERT 0x2D
#define VK_DELETE 0x2E
#define VK_HELP 0x2F
#define VK_LWIN 0x5B
#define VK_RWIN 0x5C
#define VK_APPS 0x5D
#define VK_SLEEP 0x5F
#define VK_NUMPAD0 0x60
#define VK_NUMPAD1 0x61
#define VK_NUMPAD2 0x62
#define VK_NUMPAD3 0x63
#define VK_NUMPAD4 0x64
#define VK_NUMPAD5 0x65
#define VK_NUMPAD6 0x66
#define VK_NUMPAD7 0x67
#define VK_NUMPAD8 0x68
#define VK_NUMPAD9 0x69
#define VK_MULTIPLY 0x6A
#define VK_ADD 0x6B
#define VK_SEPARATOR 0x6C
#define VK_SUBTRACT 0x6D
#define VK_DECIMAL 0x6E
#define VK_DIVIDE 0x6F
#define VK_F1 0x70
#define VK_F2 0x71
#define VK_F3 0x72
#define VK_F4 0x73
#define VK_F5 0x74
#define VK_F6 0x75
#define VK_F7 0x76
#define VK_F8 0x77
#define VK_F9 0x78
#define VK_F10 0x79
#define VK_F11 0x7A
#define VK_F12 0x7B
#define VK_F13 0x7C
#define VK_F14 0x7D
#define VK_F15 0x7E
#define VK_F16 0x7F
#define VK_F17 0x80
#define VK_F18 0x81
#define VK_F19 0x82
#define VK_F20 0x83
#define VK_F21 0x84
#define VK_F22 0x85
#define VK_F23 0x86
#define VK_F24 0x87
#define VK_NUMLOCK 0x90
#define VK_SCROLL 0x91
#define VK_LSHIFT 0xA0
#define VK_RSHIFT 0xA1
#define VK_LCONTROL 0xA2
#define VK_RCONTROL 0xA3
#define VK_LMENU 0xA4
#define VK_RMENU 0xA5
#define VK_OEM_1 0xBA
#define VK_OEM_PLUS 0xBB
#define VK_OEM_COMMA 0xBC
#define VK_OEM_MINUS 0xBD
#define VK_OEM_PERIOD 0xBE
#define VK_OEM_2 0xBF
#define VK_OEM_3 0xC0
#define VK_OEM_4 0xDB
#define VK_OEM_5 0xDC
#define VK_OEM_6 0xDD
#define VK_OEM_7 0xDE
#define VK_OEM_102 0xE2

// ------------------------------------------------------------------ clipboard
enum : UINT { CF_TEXT = 1, CF_BITMAP = 2, CF_OEMTEXT = 7, CF_DIB = 8, CF_UNICODETEXT = 13, CF_HDROP = 15 };
BOOL OpenClipboard(HWND h);
BOOL CloseClipboard();
BOOL EmptyClipboard();
HANDLE SetClipboardData(UINT fmt, HANDLE data);
HANDLE GetClipboardData(UINT fmt);
BOOL IsClipboardFormatAvailable(UINT fmt);
UINT RegisterClipboardFormatW(const wchar_t* name);
DWORD GetClipboardSequenceNumber();

// ------------------------------------------------------------------ GDI (what the host and the printing code call)
struct BITMAPINFOHEADER {
    DWORD biSize;
    LONG biWidth, biHeight;
    WORD biPlanes, biBitCount;
    DWORD biCompression, biSizeImage;
    LONG biXPelsPerMeter, biYPelsPerMeter;
    DWORD biClrUsed, biClrImportant;
};
struct RGBQUAD { BYTE rgbBlue, rgbGreen, rgbRed, rgbReserved; };
struct BITMAPINFO {
    BITMAPINFOHEADER bmiHeader;
    RGBQUAD bmiColors[1];
};
#pragma pack(push, 2)
struct BITMAPFILEHEADER {
    WORD bfType;
    DWORD bfSize;
    WORD bfReserved1, bfReserved2;
    DWORD bfOffBits;
};
#pragma pack(pop)
#define LF_FACESIZE 32
struct LOGFONTW {
    LONG lfHeight, lfWidth, lfEscapement, lfOrientation, lfWeight;
    BYTE lfItalic, lfUnderline, lfStrikeOut, lfCharSet, lfOutPrecision, lfClipPrecision, lfQuality, lfPitchAndFamily;
    wchar_t lfFaceName[LF_FACESIZE];
};
struct TEXTMETRICW {
    LONG tmHeight, tmAscent, tmDescent, tmInternalLeading, tmExternalLeading, tmAveCharWidth, tmMaxCharWidth, tmWeight,
        tmOverhang, tmDigitizedAspectX, tmDigitizedAspectY;
    wchar_t tmFirstChar, tmLastChar, tmDefaultChar, tmBreakChar;
    BYTE tmItalic, tmUnderlined, tmStruckOut, tmPitchAndFamily, tmCharSet;
};
struct DOCINFOW {
    int cbSize;
    const wchar_t *lpszDocName, *lpszOutput, *lpszDatatype;
    DWORD fwType;
};
enum : DWORD {
    BI_RGB = 0, DIB_RGB_COLORS = 0, SRCCOPY = 0x00CC0020, COLORONCOLOR = 3, HALFTONE = 4,
    TRANSPARENT = 1, OPAQUE = 2, FW_NORMAL = 400, FW_BOLD = 700, DEFAULT_CHARSET = 1, ANSI_CHARSET = 0, OEM_CHARSET = 255,
    NONANTIALIASED_QUALITY = 3, DEFAULT_QUALITY = 0, CLEARTYPE_QUALITY = 5, ANTIALIASED_QUALITY = 4,
    FIXED_PITCH = 1, VARIABLE_PITCH = 2, DEFAULT_PITCH = 0, FF_MODERN = 0x30, FF_SWISS = 0x20, FF_ROMAN = 0x10,
    FF_DONTCARE = 0, OUT_DEFAULT_PRECIS = 0, CLIP_DEFAULT_PRECIS = 0,
    ETO_OPAQUE = 2, ETO_CLIPPED = 4, TA_LEFT = 0, TA_RIGHT = 2, TA_CENTER = 6, TA_TOP = 0, TA_BOTTOM = 8,
    TA_BASELINE = 24, TA_NOUPDATECP = 0,
    HORZRES = 8, VERTRES = 10, LOGPIXELSX = 88, LOGPIXELSY = 90, PHYSICALWIDTH = 110, PHYSICALHEIGHT = 111,
    PHYSICALOFFSETX = 112, PHYSICALOFFSETY = 113,
    BLACK_BRUSH = 4, WHITE_BRUSH = 0, NULL_BRUSH = 5, BLACK_PEN = 7, WHITE_PEN = 6, NULL_PEN = 8, DEFAULT_GUI_FONT = 17,
    SYSTEM_FONT = 13, PS_SOLID = 0, MM_TEXT = 1,
};
HDC CreateCompatibleDC(HDC dc);
BOOL DeleteDC(HDC dc);
HGDIOBJ SelectObject(HDC dc, HGDIOBJ o);
BOOL DeleteObject(HGDIOBJ o);
HGDIOBJ GetStockObject(int which);
HBRUSH CreateSolidBrush(COLORREF c);
HPEN CreatePen(int style, int width, COLORREF c);
HBITMAP CreateDIBSection(HDC dc, const BITMAPINFO* bi, UINT usage, void** bits, HANDLE section, DWORD offset);
HBITMAP CreateCompatibleBitmap(HDC dc, int w, int h);
HFONT CreateFontIndirectW(const LOGFONTW* lf);
HFONT CreateFontW(int h, int w, int esc, int orient, int weight, DWORD italic, DWORD underline, DWORD strike, DWORD charset,
                  DWORD outPrec, DWORD clipPrec, DWORD quality, DWORD pitch, const wchar_t* face);
HRGN CreateRectRgn(int l, int t, int r, int b);
int SelectClipRgn(HDC dc, HRGN r);
int IntersectClipRect(HDC dc, int l, int t, int r, int b);
int SaveDC(HDC dc);
BOOL RestoreDC(HDC dc, int saved);
int SetBkMode(HDC dc, int mode);
COLORREF SetBkColor(HDC dc, COLORREF c);
COLORREF SetTextColor(HDC dc, COLORREF c);
UINT SetTextAlign(HDC dc, UINT align);
int SetStretchBltMode(HDC dc, int mode);
BOOL SetBrushOrgEx(HDC dc, int x, int y, POINT* old);
int SetMapMode(HDC dc, int mode);
int FillRect(HDC dc, const RECT* r, HBRUSH b);
BOOL Rectangle(HDC dc, int l, int t, int r, int b);
BOOL MoveToEx(HDC dc, int x, int y, POINT* old);
BOOL LineTo(HDC dc, int x, int y);
BOOL BitBlt(HDC dst, int x, int y, int w, int h, HDC src, int sx, int sy, DWORD rop);
BOOL StretchBlt(HDC dst, int x, int y, int w, int h, HDC src, int sx, int sy, int sw, int sh, DWORD rop);
int StretchDIBits(HDC dc, int x, int y, int w, int h, int sx, int sy, int sw, int sh, const void* bits, const BITMAPINFO* bi,
                  UINT usage, DWORD rop);
int SetDIBitsToDevice(HDC dc, int x, int y, DWORD w, DWORD h, int sx, int sy, UINT start, UINT lines, const void* bits,
                      const BITMAPINFO* bi, UINT usage);
BOOL GetTextMetricsW(HDC dc, TEXTMETRICW* tm);
BOOL GetTextExtentPoint32W(HDC dc, const wchar_t* s, int n, SIZE* sz);
BOOL ExtTextOutW(HDC dc, int x, int y, UINT opts, const RECT* r, const wchar_t* s, UINT n, const INT* dx);
BOOL TextOutW(HDC dc, int x, int y, const wchar_t* s, int n);
int GetDeviceCaps(HDC dc, int idx);
BOOL GdiFlush();
int MulDiv(int a, int b, int c);
int StartDocW(HDC dc, const DOCINFOW* di);
int EndDoc(HDC dc);
int AbortDoc(HDC dc);
int StartPage(HDC dc);
int EndPage(HDC dc);

// ------------------------------------------------------------------ everything else, by header
#include "winlin_shell.h"

// ------------------------------------------------------------------ for the few places that need the real path
// (std::ifstream and friends take no wchar_t path outside Windows)
#include <string>
std::string rwU8(const wchar_t* w);
std::string rwU8(const std::wstring& w);
std::string rwUnixPath(const char* winOrUnixPath);
std::string rwUnixPath(const wchar_t* winPath);
std::string rwUnixPath(const std::wstring& winPath);
#define RW_FS(p) rwUnixPath(p).c_str()

// printing: a finished PDF goes to the default CUPS printer (pages from..to, or all when from is 0);
// with no printer set up it is opened in the desktop's PDF viewer instead
bool rwPrintPdf(const wchar_t* pdfPath, int from, int to, std::wstring& err);
