// winlin.cpp - the non-graphical half of the Windows API stand-in: paths, files, time, the
// environment, INI settings, processes and threads. See winlin.h for the conventions.
#include "winlin.h"
#include "winlin_int.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <condition_variable>
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <filesystem>
#include <map>
#include <mutex>
#include <poll.h>
#include <pthread.h>
#include <pwd.h>
#include <set>
#include <signal.h>
#include <string>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/sysinfo.h>
#include <sys/time.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

// ================================================================== text
// The application keeps UTF-16 code units in wchar_t strings (it truncates to 16 bits when it
// converts), so that is what crosses this boundary in both directions.
std::string rwU8(const wchar_t* w, size_t n) {
    std::string o;
    if (!w) return o;
    for (size_t i = 0; i < n; ++i) {
        uint32_t c = (uint32_t)w[i];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < n && (uint32_t)w[i + 1] >= 0xDC00 && (uint32_t)w[i + 1] < 0xE000) {
            c = 0x10000 + ((c - 0xD800) << 10) + ((uint32_t)w[i + 1] - 0xDC00);
            ++i;
        }
        if (c < 0x80) o += (char)c;
        else if (c < 0x800) { o += (char)(0xC0 | (c >> 6)); o += (char)(0x80 | (c & 63)); }
        else if (c < 0x10000) { o += (char)(0xE0 | (c >> 12)); o += (char)(0x80 | ((c >> 6) & 63)); o += (char)(0x80 | (c & 63)); }
        else { o += (char)(0xF0 | ((c >> 18) & 7)); o += (char)(0x80 | ((c >> 12) & 63)); o += (char)(0x80 | ((c >> 6) & 63)); o += (char)(0x80 | (c & 63)); }
    }
    return o;
}
std::string rwU8(const wchar_t* w) { return w ? rwU8(w, wcslen(w)) : std::string(); }
std::string rwU8(const std::wstring& w) { return rwU8(w.data(), w.size()); }

std::wstring rwW(const char* s, size_t n) {
    std::wstring o;
    if (!s) return o;
    const unsigned char* p = (const unsigned char*)s;
    for (size_t i = 0; i < n;) {
        uint32_t c = p[i];
        int more = c < 0x80 ? 0 : (c >> 5) == 6 ? 1 : (c >> 4) == 14 ? 2 : (c >> 3) == 30 ? 3 : -1;
        if (more < 0) { o += (wchar_t)0xFFFD; ++i; continue; }
        if (i + (size_t)more >= n) { o += (wchar_t)0xFFFD; break; }  // cut off in the middle of a character
        if (more == 1) c &= 0x1F; else if (more == 2) c &= 0x0F; else if (more == 3) c &= 0x07;
        bool bad = false;
        for (int k = 1; k <= more; ++k) {
            if ((p[i + k] & 0xC0) != 0x80) { bad = true; break; }
            c = (c << 6) | (p[i + k] & 63);
        }
        if (bad) { o += (wchar_t)0xFFFD; ++i; continue; }
        i += 1 + more;
        if (c >= 0x10000) {
            c -= 0x10000;
            o += (wchar_t)(0xD800 + (c >> 10));
            o += (wchar_t)(0xDC00 + (c & 0x3FF));
        } else o += (wchar_t)c;
    }
    return o;
}
std::wstring rwW(const std::string& s) { return rwW(s.data(), s.size()); }
std::wstring rwW(const char* s) { return s ? rwW(s, strlen(s)) : std::wstring(); }

static const uint16_t kCp437[128] = {
    0x00C7, 0x00FC, 0x00E9, 0x00E2, 0x00E4, 0x00E0, 0x00E5, 0x00E7, 0x00EA, 0x00EB, 0x00E8, 0x00EF, 0x00EE, 0x00EC, 0x00C4, 0x00C5,
    0x00C9, 0x00E6, 0x00C6, 0x00F4, 0x00F6, 0x00F2, 0x00FB, 0x00F9, 0x00FF, 0x00D6, 0x00DC, 0x00A2, 0x00A3, 0x00A5, 0x20A7, 0x0192,
    0x00E1, 0x00ED, 0x00F3, 0x00FA, 0x00F1, 0x00D1, 0x00AA, 0x00BA, 0x00BF, 0x2310, 0x00AC, 0x00BD, 0x00BC, 0x00A1, 0x00AB, 0x00BB,
    0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556, 0x2555, 0x2563, 0x2551, 0x2557, 0x255D, 0x255C, 0x255B, 0x2510,
    0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E, 0x255F, 0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C, 0x2567,
    0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256B, 0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590, 0x2580,
    0x03B1, 0x00DF, 0x0393, 0x03C0, 0x03A3, 0x03C3, 0x00B5, 0x03C4, 0x03A6, 0x0398, 0x03A9, 0x03B4, 0x221E, 0x03C6, 0x03B5, 0x2229,
    0x2261, 0x00B1, 0x2265, 0x2264, 0x2320, 0x2321, 0x00F7, 0x2248, 0x00B0, 0x2219, 0x00B7, 0x221A, 0x207F, 0x00B2, 0x25A0, 0x00A0};
static const uint16_t kCp1252[32] = {0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021, 0x02C6, 0x2030, 0x0160,
                                     0x2039, 0x0152, 0x008D, 0x017D, 0x008F, 0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022,
                                     0x2013, 0x2014, 0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178};
static wchar_t byteToW(UINT cp, unsigned char b) {
    if (b < 0x80) return b;
    if (cp == CP_OEMCP || cp == 437) return kCp437[b - 0x80];
    return b < 0xA0 ? kCp1252[b - 0x80] : b;
}
static int wToByte(UINT cp, wchar_t c) {
    if ((uint32_t)c < 0x80) return (int)c;
    if (cp == CP_OEMCP || cp == 437) {
        for (int i = 0; i < 128; ++i)
            if (kCp437[i] == (uint16_t)c) return 0x80 + i;
        return -1;
    }
    if ((uint32_t)c >= 0xA0 && (uint32_t)c < 0x100) return (int)c;
    for (int i = 0; i < 32; ++i)
        if (kCp1252[i] == (uint16_t)c) return 0x80 + i;
    return -1;
}
int MultiByteToWideChar(UINT cp, DWORD, const char* s, int n, wchar_t* out, int outN) {
    if (!s) return 0;
    size_t len = n < 0 ? strlen(s) + 1 : (size_t)n;  // -1: the terminator is converted too
    std::wstring w;
    if (cp == CP_UTF8 || cp == CP_UTF7) {
        bool nul = n < 0;
        w = rwW(s, nul ? len - 1 : len);
        if (nul) w += L'\0';
    } else
        for (size_t i = 0; i < len; ++i) w += byteToW(cp, (unsigned char)s[i]);
    if (outN == 0) return (int)w.size();
    if ((int)w.size() > outN) { SetLastError(ERROR_INSUFFICIENT_BUFFER); return 0; }
    wmemcpy(out, w.data(), w.size());
    return (int)w.size();
}
int WideCharToMultiByte(UINT cp, DWORD, const wchar_t* s, int n, char* out, int outN, const char* def, BOOL* usedDef) {
    if (!s) return 0;
    size_t len = n < 0 ? wcslen(s) + 1 : (size_t)n;
    std::string o;
    if (usedDef) *usedDef = FALSE;
    if (cp == CP_UTF8 || cp == CP_UTF7) {
        bool nul = n < 0;
        o = rwU8(s, nul ? len - 1 : len);
        if (nul) o += '\0';
    } else
        for (size_t i = 0; i < len; ++i) {
            int b = wToByte(cp, s[i]);
            if (b < 0) {
                b = def ? (unsigned char)*def : '?';
                if (usedDef) *usedDef = TRUE;
            }
            o += (char)b;
        }
    if (outN == 0) return (int)o.size();
    if ((int)o.size() > outN) { SetLastError(ERROR_INSUFFICIENT_BUFFER); return 0; }
    memcpy(out, o.data(), o.size());
    return (int)o.size();
}
UINT GetACP() { return 1252; }
UINT GetOEMCP() { return 437; }
wchar_t* CharUpperW(wchar_t* s) {
    if ((uintptr_t)s < 0x10000) return (wchar_t*)(uintptr_t)towupper((wint_t)(uintptr_t)s);
    for (wchar_t* p = s; *p; ++p) *p = (wchar_t)towupper((wint_t)*p);
    return s;
}
wchar_t* CharLowerW(wchar_t* s) {
    if ((uintptr_t)s < 0x10000) return (wchar_t*)(uintptr_t)towlower((wint_t)(uintptr_t)s);
    for (wchar_t* p = s; *p; ++p) *p = (wchar_t)towlower((wint_t)*p);
    return s;
}
DWORD CharUpperBuffW(wchar_t* s, DWORD n) {
    for (DWORD i = 0; i < n; ++i) s[i] = (wchar_t)towupper((wint_t)s[i]);
    return n;
}
int CompareStringW(LCID, DWORD flags, const wchar_t* a, int an, const wchar_t* b, int bn) {
    std::wstring x = an < 0 ? std::wstring(a) : std::wstring(a, (size_t)an), y = bn < 0 ? std::wstring(b) : std::wstring(b, (size_t)bn);
    int r = (flags & NORM_IGNORECASE) ? wcscasecmp(x.c_str(), y.c_str()) : wcscmp(x.c_str(), y.c_str());
    return r < 0 ? CSTR_LESS_THAN : r > 0 ? CSTR_GREATER_THAN : CSTR_EQUAL;
}

// ================================================================== errors
static thread_local DWORD tLastError = 0;
DWORD GetLastError() { return tLastError; }
void SetLastError(DWORD e) { tLastError = e; }
UINT SetErrorMode(UINT) { return 0; }
DWORD rwErrnoToWin(int e) {
    switch (e) {
        case 0: return 0;
        case ENOENT: return ERROR_FILE_NOT_FOUND;
        case ENOTDIR: return ERROR_PATH_NOT_FOUND;
        case EACCES: case EPERM: case EROFS: return ERROR_ACCESS_DENIED;
        case EEXIST: return ERROR_ALREADY_EXISTS;
        case ENOTEMPTY: return ERROR_DIR_NOT_EMPTY;
        case ENOSPC: return ERROR_DISK_FULL;
        case ENOMEM: return ERROR_NOT_ENOUGH_MEMORY;
        case EBADF: return ERROR_INVALID_HANDLE;
        case EPIPE: return ERROR_BROKEN_PIPE;
        case EBUSY: case ETXTBSY: return ERROR_SHARING_VIOLATION;
        case EIO: return ERROR_IO_DEVICE;
        default: return ERROR_INVALID_PARAMETER;
    }
}
static BOOL failErrno() {
    tLastError = rwErrnoToWin(errno);
    return FALSE;
}

// ================================================================== the real C library, behind our own names
// (winlin_path.cpp replaces open, stat, fopen ... so that Windows-style paths work everywhere;
// in here the originals are called directly through these)
namespace real {
template <class F> static F sym(const char* name) { return (F)dlsym(RTLD_NEXT, name); }
}  // namespace real

// ================================================================== drives and path translation
namespace {
struct Drive {
    char letter;
    std::string root;   // no trailing slash except "/"
    std::string fstype, label;
};
std::mutex gDriveMx;
std::vector<Drive> gDrives;

void scanDrivesLocked() {
    if (gDrives.empty()) gDrives.push_back({'C', "/", "ext4", "LINUX"});
    std::vector<Drive> found;
    if (FILE* f = fopen("/proc/self/mounts", "r")) {
        char dev[512], mnt[1024], type[128];
        while (fscanf(f, "%511s %1023s %127s %*[^\n]", dev, mnt, type) == 3) {
            std::string m = mnt;
            for (size_t i = 0; (i = m.find("\\040", i)) != std::string::npos;) m.replace(i, 4, " ");
            bool removable = m.rfind("/media/", 0) == 0 || m.rfind("/run/media/", 0) == 0 || m.rfind("/mnt/", 0) == 0;
            if (m == "/") gDrives[0].fstype = type;
            if (!removable) continue;
            if (!strcmp(type, "tmpfs") || !strcmp(type, "autofs") || !strncmp(type, "fuse.gvfs", 9)) continue;
            Drive d{0, m, type, m.substr(m.rfind('/') + 1)};
            found.push_back(d);
        }
        fclose(f);
    }
    // keep the letters of drives still mounted; forget the ones that left; give new ones the next letter
    for (size_t i = gDrives.size(); i-- > 1;) {
        bool still = false;
        for (const Drive& d : found) still = still || d.root == gDrives[i].root;
        if (!still) gDrives.erase(gDrives.begin() + (long)i);
    }
    for (const Drive& d : found) {
        bool have = false;
        for (const Drive& g : gDrives) have = have || g.root == d.root;
        if (have) continue;
        for (char L = 'D'; L <= 'Z'; ++L) {
            bool used = false;
            for (const Drive& g : gDrives) used = used || g.letter == L;
            if (!used) {
                Drive n = d;
                n.letter = L;
                gDrives.push_back(n);
                break;
            }
        }
    }
}
const Drive* driveLocked(char letter) {
    if (gDrives.empty()) scanDrivesLocked();
    letter = (char)toupper((unsigned char)letter);
    for (const Drive& d : gDrives)
        if (d.letter == letter) return &d;
    return nullptr;
}
// the drive a Unix path is on: the longest mount root that is a prefix of it
const Drive* driveOfLocked(const std::string& unixPath) {
    if (gDrives.empty()) scanDrivesLocked();
    const Drive* best = &gDrives[0];
    for (const Drive& d : gDrives) {
        if (d.root == "/") continue;
        if (unixPath.compare(0, d.root.size(), d.root) == 0 && (unixPath.size() == d.root.size() || unixPath[d.root.size()] == '/') &&
            d.root.size() > best->root.size())
            best = &d;
    }
    return best;
}
}  // namespace

bool rwLooksWin(const char* p) {
    if (!p || !*p) return false;
    if (((p[0] >= 'A' && p[0] <= 'Z') || (p[0] >= 'a' && p[0] <= 'z')) && p[1] == ':') return true;
    return strchr(p, '\\') != nullptr;
}

static std::string realCwd() {
    char buf[4096];
    return getcwd(buf, sizeof buf) ? std::string(buf) : std::string("/");
}

// "C:\Docs\Letter.txt" -> "/Docs/Letter.txt" (no look at the disk yet)
static std::string winToUnixRaw(const std::string& win) {
    std::string s = win;
    if (s.compare(0, 4, "\\\\?\\") == 0) s.erase(0, 4);  // the long-path prefix
    bool rootRel = !s.empty() && s[0] == '\\';
    std::replace(s.begin(), s.end(), '\\', '/');
    std::lock_guard<std::mutex> lk(gDriveMx);
    if (s.size() >= 2 && isalpha((unsigned char)s[0]) && s[1] == ':') {
        const Drive* d = driveLocked(s[0]);
        std::string rest = s.substr(2);
        if (rest.empty() || rest[0] != '/') rest = "/" + rest;
        if (!d) return std::string("/nonexistent-drive-") + (char)toupper((unsigned char)s[0]) + rest;
        return d->root == "/" ? rest : d->root + rest;
    }
    if (s.size() >= 2 && s[0] == '/' && s[1] == '/' && win[0] == '\\') return s;  // \\server\share: nothing there
    if (rootRel) {  // "\dir\file": from the root of the current drive
        const Drive* d = driveOfLocked(realCwd());
        return d->root == "/" ? s : d->root + s;
    }
    return s;
}

// Windows file names are not case sensitive: when the exact name is not there, take the one that
// differs only in case, component by component
static std::string caseFix(const std::string& path) {
    static auto r_lstat = real::sym<int (*)(const char*, struct stat*)>("lstat64");  // struct stat is the 64-bit one (see build.sh)
    static auto r_opendir = real::sym<DIR* (*)(const char*)>("opendir");
    struct stat st;
    if (path.empty() || r_lstat(path.c_str(), &st) == 0) return path;
    std::string out = path[0] == '/' ? "/" : "";
    size_t i = path[0] == '/' ? 1 : 0;
    bool lost = false;
    while (i <= path.size()) {
        size_t j = path.find('/', i);
        if (j == std::string::npos) j = path.size();
        std::string comp = path.substr(i, j - i);
        i = j + 1;
        if (comp.empty()) {
            if (j >= path.size()) break;
            continue;
        }
        std::string cand = out + comp;
        if (!lost && comp != "." && comp != ".." && r_lstat(cand.c_str(), &st) != 0) {
            bool found = false;
            if (DIR* d = r_opendir(out.empty() ? "." : out.c_str())) {
                while (dirent* e = readdir(d))
                    if (strcasecmp(e->d_name, comp.c_str()) == 0) {
                        cand = out + e->d_name;
                        found = true;
                        break;
                    }
                closedir(d);
            }
            if (!found) lost = true;  // from here on the names are new: keep them as given
        }
        out = cand;
        if (j < path.size()) out += '/';
        else break;
    }
    return out;
}

std::string rwUnixPath(const char* winOrUnix) {
    if (!winOrUnix) return std::string();
    return caseFix(winToUnixRaw(winOrUnix));
}
// for winlin_path.cpp: the path as the C library should see it, or null when it is fine as it is
extern "C" const char* rw_translate_path(const char* path, char* buf, size_t n) {
    static thread_local bool busy = false;
    if (busy || !rwLooksWin(path)) return nullptr;
    busy = true;
    std::string u = rwUnixPath(path);
    busy = false;
    if (u.size() + 1 > n) return nullptr;
    memcpy(buf, u.c_str(), u.size() + 1);
    return buf;
}
extern "C" void rw_make_parents(const char* unixPath) {
    std::string p = unixPath;
    size_t cut = p.rfind('/');
    if (cut == std::string::npos || cut == 0) return;
    static auto r_mkdir = real::sym<int (*)(const char*, mode_t)>("mkdir");
    for (size_t i = 1; i <= cut; ++i)
        if (i == cut || p[i] == '/') r_mkdir(p.substr(0, i).c_str(), 0777);
}
std::string rwUnixPath(const wchar_t* win) { return win ? rwUnixPath(rwU8(win).c_str()) : std::string(); }
std::string rwUnixPath(const std::wstring& win) { return rwUnixPath(rwU8(win).c_str()); }

// "/home/user/x" -> "C:\home\user\x"; a path on a mounted removable drive gets that drive's letter
std::wstring rwWinPath(const std::string& unixPath) {
    std::string p = unixPath;
    if (p.empty()) return L"";
    if (p[0] != '/') {  // relative: only the separators change
        std::replace(p.begin(), p.end(), '/', '\\');
        return rwW(p);
    }
    std::string out;
    {
        std::lock_guard<std::mutex> lk(gDriveMx);
        const Drive* d = driveOfLocked(p);
        out = std::string(1, d->letter) + ":";
        out += d->root == "/" ? p : p.substr(d->root.size());
    }
    if (out.size() == 2) out += '/';
    std::replace(out.begin(), out.end(), '/', '\\');
    return rwW(out);
}

DWORD GetLogicalDrives() {
    std::lock_guard<std::mutex> lk(gDriveMx);
    scanDrivesLocked();
    DWORD m = 0;
    for (const Drive& d : gDrives) m |= 1u << (d.letter - 'A');
    return m;
}
DWORD GetLogicalDriveStringsW(DWORD n, wchar_t* buf) {
    DWORD m = GetLogicalDrives();
    std::wstring s;
    for (int i = 0; i < 26; ++i)
        if (m & (1u << i)) {
            s += (wchar_t)(L'A' + i);
            s += L":\\";
            s += L'\0';
        }
    s += L'\0';
    if (s.size() > n) return (DWORD)s.size();
    wmemcpy(buf, s.data(), s.size());
    return (DWORD)s.size() - 1;
}
static char driveLetterOf(const wchar_t* root) {
    if (root && iswalpha((wint_t)root[0]) && root[1] == L':') return (char)towupper((wint_t)root[0]);
    std::lock_guard<std::mutex> lk(gDriveMx);
    return driveOfLocked(root ? rwUnixPath(root) : realCwd())->letter;
}
UINT GetDriveTypeW(const wchar_t* root) {
    char L = driveLetterOf(root);
    std::lock_guard<std::mutex> lk(gDriveMx);
    const Drive* d = driveLocked(L);
    if (!d) return DRIVE_NO_ROOT_DIR;
    if (d->fstype == "iso9660" || d->fstype == "udf") return DRIVE_CDROM;
    if (d->fstype == "nfs" || d->fstype == "nfs4" || d->fstype == "cifs" || d->fstype == "smb3") return DRIVE_REMOTE;
    return d->letter == 'C' ? DRIVE_FIXED : DRIVE_REMOVABLE;
}
BOOL GetVolumeInformationW(const wchar_t* root, wchar_t* label, DWORD labelN, DWORD* serial, DWORD* maxComp, DWORD* flags,
                           wchar_t* fsName, DWORD fsN) {
    char L = driveLetterOf(root);
    Drive d;
    {
        std::lock_guard<std::mutex> lk(gDriveMx);
        const Drive* p = driveLocked(L);
        if (!p) { SetLastError(ERROR_PATH_NOT_FOUND); return FALSE; }
        d = *p;
    }
    auto put = [](wchar_t* out, DWORD n, std::string s) {
        if (!out || !n) return;
        for (char& c : s) c = (char)toupper((unsigned char)c);
        std::wstring w = rwW(s);
        if (w.size() >= n) w.resize(n - 1);
        wcscpy(out, w.c_str());
    };
    put(label, labelN, d.label);
    put(fsName, fsN, d.fstype);
    if (serial) {
        struct statvfs sv;
        *serial = statvfs(d.root.c_str(), &sv) == 0 ? (DWORD)sv.f_fsid : 0x1234ABCD;
    }
    if (maxComp) *maxComp = 255;
    if (flags) {
        struct statvfs sv;
        *flags = (statvfs(d.root.c_str(), &sv) == 0 && (sv.f_flag & ST_RDONLY)) ? FILE_READ_ONLY_VOLUME : 0;
    }
    return TRUE;
}
BOOL GetDiskFreeSpaceExW(const wchar_t* dir, ULARGE_INTEGER* avail, ULARGE_INTEGER* total, ULARGE_INTEGER* totalFree) {
    struct statvfs sv;
    std::string p = dir ? rwUnixPath(dir) : realCwd();
    if (statvfs(p.c_str(), &sv) != 0) return failErrno();
    if (avail) avail->QuadPart = (ULONGLONG)sv.f_bavail * sv.f_frsize;
    if (total) total->QuadPart = (ULONGLONG)sv.f_blocks * sv.f_frsize;
    if (totalFree) totalFree->QuadPart = (ULONGLONG)sv.f_bfree * sv.f_frsize;
    return TRUE;
}
BOOL GetDiskFreeSpaceW(const wchar_t* root, DWORD* spc, DWORD* bps, DWORD* freeC, DWORD* clusters) {
    struct statvfs sv;
    std::string p = root ? rwUnixPath(root) : realCwd();
    if (statvfs(p.c_str(), &sv) != 0) return failErrno();
    unsigned long long cl = sv.f_frsize ? sv.f_frsize : 4096;
    if (bps) *bps = 512;
    if (spc) *spc = (DWORD)(cl / 512 ? cl / 512 : 1);
    if (freeC) *freeC = (DWORD)std::min<unsigned long long>(sv.f_bavail, 0xFFFFFFFFull);
    if (clusters) *clusters = (DWORD)std::min<unsigned long long>(sv.f_blocks, 0xFFFFFFFFull);
    return TRUE;
}
DWORD QueryDosDeviceA(const char*, char*, DWORD) { SetLastError(ERROR_FILE_NOT_FOUND); return 0; }
DWORD QueryDosDeviceW(const wchar_t*, wchar_t*, DWORD) { SetLastError(ERROR_FILE_NOT_FOUND); return 0; }

// ================================================================== time
static const ULONGLONG kEpochDiff = 116444736000000000ULL;  // 1601 -> 1970 in 100 ns
FILETIME rwFileTime(time_t t, long nsec) {
    ULONGLONG v = (ULONGLONG)((long long)t * 10000000LL + nsec / 100) + kEpochDiff;
    return FILETIME{(DWORD)v, (DWORD)(v >> 32)};
}
static time_t unixOf(const FILETIME* ft, long* nsec = nullptr) {
    ULONGLONG v = ((ULONGLONG)ft->dwHighDateTime << 32) | ft->dwLowDateTime;
    if (v < kEpochDiff) { if (nsec) *nsec = 0; return 0; }
    v -= kEpochDiff;
    if (nsec) *nsec = (long)(v % 10000000ULL) * 100;
    return (time_t)(v / 10000000ULL);
}
static void tmToSt(const struct tm& tm, int ms, SYSTEMTIME* st) {
    st->wYear = (WORD)(tm.tm_year + 1900);
    st->wMonth = (WORD)(tm.tm_mon + 1);
    st->wDayOfWeek = (WORD)tm.tm_wday;
    st->wDay = (WORD)tm.tm_mday;
    st->wHour = (WORD)tm.tm_hour;
    st->wMinute = (WORD)tm.tm_min;
    st->wSecond = (WORD)tm.tm_sec;
    st->wMilliseconds = (WORD)ms;
}
void GetLocalTime(SYSTEMTIME* st) {
    struct timeval tv;
    gettimeofday(&tv, nullptr);
    struct tm tm;
    localtime_r(&tv.tv_sec, &tm);
    tmToSt(tm, (int)(tv.tv_usec / 1000), st);
}
void GetSystemTime(SYSTEMTIME* st) {
    struct timeval tv;
    gettimeofday(&tv, nullptr);
    struct tm tm;
    gmtime_r(&tv.tv_sec, &tm);
    tmToSt(tm, (int)(tv.tv_usec / 1000), st);
}
void GetSystemTimeAsFileTime(FILETIME* ft) {
    struct timeval tv;
    gettimeofday(&tv, nullptr);
    *ft = rwFileTime(tv.tv_sec, tv.tv_usec * 1000);
}
BOOL FileTimeToSystemTime(const FILETIME* ft, SYSTEMTIME* st) {
    long ns;
    time_t t = unixOf(ft, &ns);
    struct tm tm;
    gmtime_r(&t, &tm);
    tmToSt(tm, (int)(ns / 1000000), st);
    return TRUE;
}
BOOL SystemTimeToFileTime(const SYSTEMTIME* st, FILETIME* ft) {
    struct tm tm = {};
    tm.tm_year = st->wYear - 1900;
    tm.tm_mon = st->wMonth - 1;
    tm.tm_mday = st->wDay;
    tm.tm_hour = st->wHour;
    tm.tm_min = st->wMinute;
    tm.tm_sec = st->wSecond;
    *ft = rwFileTime(timegm(&tm), st->wMilliseconds * 1000000L);
    return TRUE;
}
BOOL FileTimeToLocalFileTime(const FILETIME* ft, FILETIME* local) {
    long ns;
    time_t t = unixOf(ft, &ns);
    struct tm tm;
    localtime_r(&t, &tm);
    *local = rwFileTime(t + tm.tm_gmtoff, ns);
    return TRUE;
}
BOOL LocalFileTimeToFileTime(const FILETIME* local, FILETIME* ft) {
    long ns;
    time_t t = unixOf(local, &ns);
    struct tm tm;
    gmtime_r(&t, &tm);  // the fields of the local time
    tm.tm_isdst = -1;
    *ft = rwFileTime(mktime(&tm), ns);
    return TRUE;
}
BOOL SystemTimeToTzSpecificLocalTime(const void*, const SYSTEMTIME* utc, SYSTEMTIME* local) {
    FILETIME f, l;
    SystemTimeToFileTime(utc, &f);
    FileTimeToLocalFileTime(&f, &l);
    return FileTimeToSystemTime(&l, local);
}
LONG CompareFileTime(const FILETIME* a, const FILETIME* b) {
    ULONGLONG x = ((ULONGLONG)a->dwHighDateTime << 32) | a->dwLowDateTime, y = ((ULONGLONG)b->dwHighDateTime << 32) | b->dwLowDateTime;
    return x < y ? -1 : x > y ? 1 : 0;
}
ULONGLONG GetTickCount64() {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (ULONGLONG)ts.tv_sec * 1000ULL + (ULONGLONG)ts.tv_nsec / 1000000ULL;
}
DWORD GetTickCount() { return (DWORD)GetTickCount64(); }
BOOL QueryPerformanceCounter(LARGE_INTEGER* c) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    c->QuadPart = (LONGLONG)ts.tv_sec * 1000000000LL + ts.tv_nsec;
    return TRUE;
}
BOOL QueryPerformanceFrequency(LARGE_INTEGER* f) { f->QuadPart = 1000000000LL; return TRUE; }
void Sleep(DWORD ms) { usleep((useconds_t)ms * 1000); }
BOOL GetSystemTimes(FILETIME* idle, FILETIME* kernel, FILETIME* user) {
    unsigned long long u = 0, n = 0, s = 0, i = 0;
    FILE* f = fopen("/proc/stat", "r");
    if (!f) return FALSE;
    int got = fscanf(f, "cpu %llu %llu %llu %llu", &u, &n, &s, &i);
    fclose(f);
    if (got != 4) return FALSE;
    long hz = sysconf(_SC_CLK_TCK);
    auto conv = [hz](unsigned long long t) {
        ULONGLONG v = t * (10000000ULL / (ULONGLONG)(hz > 0 ? hz : 100));
        return FILETIME{(DWORD)v, (DWORD)(v >> 32)};
    };
    if (idle) *idle = conv(i);
    if (kernel) *kernel = conv(s + i);  // as on Windows, kernel time includes idle time
    if (user) *user = conv(u + n);
    return TRUE;
}

// ================================================================== handles
namespace {
enum Kind { K_FILE, K_PIPE, K_PROC, K_THREAD, K_EVENT, K_MUTEX, K_FIND, K_JOB };
struct FindState {
    std::vector<WIN32_FIND_DATAW> items;
    size_t next = 0;
};
struct Obj {
    Kind kind;
    int fd = -1;
    bool append = false;
    // process
    pid_t pid = 0;
    bool reaped = false, stopped = false;
    DWORD exitCode = STILL_ACTIVE;
    // thread / event / mutex
    std::mutex mx;
    std::condition_variable cv;
    bool signaled = false, manual = false;
    pthread_t th{};
    bool haveThread = false;
    // find
    FindState* find = nullptr;
    // job
    std::vector<pid_t> members;
    bool killOnClose = false;
};
std::mutex gObjMx;
std::set<Obj*> gObjs;
HANDLE reg(Obj* o) {
    std::lock_guard<std::mutex> lk(gObjMx);
    gObjs.insert(o);
    return (HANDLE)o;
}
Obj* obj(HANDLE h) {
    if (!h || h == INVALID_HANDLE_VALUE) return nullptr;
    std::lock_guard<std::mutex> lk(gObjMx);
    auto it = gObjs.find((Obj*)h);
    return it == gObjs.end() ? nullptr : *it;
}
}  // namespace

int rwHandleFd(HANDLE h) {
    Obj* o = obj(h);
    return o && (o->kind == K_FILE || o->kind == K_PIPE) ? o->fd : -1;
}

// ================================================================== files
static void fillFind(const std::string& name, const struct stat& st, WIN32_FIND_DATAW* fd) {
    memset(fd, 0, sizeof *fd);
    DWORD a = 0;
    if (S_ISDIR(st.st_mode)) a |= FILE_ATTRIBUTE_DIRECTORY;
    if (!(st.st_mode & S_IWUSR)) a |= FILE_ATTRIBUTE_READONLY;
    if (name.size() > 1 && name[0] == '.' && name != "..") a |= FILE_ATTRIBUTE_HIDDEN;
    if (!a) a = FILE_ATTRIBUTE_ARCHIVE;
    fd->dwFileAttributes = a;
    fd->ftLastWriteTime = rwFileTime(st.st_mtim.tv_sec, st.st_mtim.tv_nsec);
    fd->ftCreationTime = fd->ftLastWriteTime;
    fd->ftLastAccessTime = rwFileTime(st.st_atim.tv_sec, st.st_atim.tv_nsec);
    unsigned long long sz = S_ISDIR(st.st_mode) ? 0 : (unsigned long long)st.st_size;
    fd->nFileSizeLow = (DWORD)sz;
    fd->nFileSizeHigh = (DWORD)(sz >> 32);
    std::wstring w = rwW(name);
    if (w.size() >= MAX_PATH) w.resize(MAX_PATH - 1);
    wcscpy(fd->cFileName, w.c_str());
}
static DWORD attrsOf(const std::string& unixPath, struct stat* out = nullptr) {
    struct stat st;
    if (stat(unixPath.c_str(), &st) != 0 && lstat(unixPath.c_str(), &st) != 0) {
        tLastError = rwErrnoToWin(errno);
        return INVALID_FILE_ATTRIBUTES;
    }
    if (out) *out = st;
    WIN32_FIND_DATAW fd;
    std::string base = unixPath.substr(unixPath.find_last_of('/') + 1);
    fillFind(base, st, &fd);
    return fd.dwFileAttributes;
}

// DOS wildcards, without regard to case: * any run, ? any one character; "*.*" is everything
static bool wildMatch(const char* pat, const char* s) {
    for (; *pat; ++pat, ++s) {
        if (*pat == '*') {
            while (*pat == '*') ++pat;
            if (!*pat) return true;
            for (; *s; ++s)
                if (wildMatch(pat, s)) return true;
            return wildMatch(pat, s);
        }
        if (!*s) return false;
        if (*pat != '?' && tolower((unsigned char)*pat) != tolower((unsigned char)*s)) return false;
    }
    return !*s;
}
static bool dosMatch(const std::string& pat, const std::string& name) {
    if (pat == "*" || pat == "*.*") return true;
    if (wildMatch(pat.c_str(), name.c_str())) return true;
    // "*.txt" style patterns against a name without a dot: "name." in DOS terms
    if (name.find('.') == std::string::npos && wildMatch(pat.c_str(), (name + ".").c_str())) return true;
    return false;
}

HANDLE FindFirstFileW(const wchar_t* pattern, WIN32_FIND_DATAW* out) {
    std::string pat = rwU8(pattern);
    while (pat.size() > 3 && (pat.back() == '\\' || pat.back() == '/')) pat.pop_back();
    size_t cut = pat.find_last_of("\\/");
    std::string dirWin = cut == std::string::npos ? "" : pat.substr(0, cut + 1), mask = cut == std::string::npos ? pat : pat.substr(cut + 1);
    if (cut == std::string::npos && pat.size() >= 2 && pat[1] == ':') {
        dirWin = pat.substr(0, 2) + "\\";
        mask = pat.substr(2);
    }
    std::string dir = dirWin.empty() ? "." : rwUnixPath(dirWin.c_str());
    FindState* fs = new FindState;
    bool wild = mask.find_first_of("*?") != std::string::npos;
    if (!wild) {
        std::string full = rwUnixPath(pat.c_str());
        struct stat st;
        if (mask.empty() || (stat(full.c_str(), &st) != 0 && lstat(full.c_str(), &st) != 0)) {
            delete fs;
            SetLastError(ERROR_FILE_NOT_FOUND);
            return INVALID_HANDLE_VALUE;
        }
        WIN32_FIND_DATAW fd;
        fillFind(full.substr(full.find_last_of('/') + 1), st, &fd);
        fs->items.push_back(fd);
    } else {
        DIR* d = opendir(dir.c_str());
        if (!d) {
            delete fs;
            SetLastError(errno == ENOENT || errno == ENOTDIR ? ERROR_PATH_NOT_FOUND : rwErrnoToWin(errno));
            return INVALID_HANDLE_VALUE;
        }
        char realDir[4096];
        bool isRoot = realpath(dir.c_str(), realDir) && !strcmp(realDir, "/");
        while (dirent* e = readdir(d)) {
            std::string name = e->d_name;
            if ((name == "." || name == "..") && isRoot) continue;  // a root directory has neither
            if (!dosMatch(mask, name)) continue;
            struct stat st;
            std::string full = dir + "/" + name;
            if (stat(full.c_str(), &st) != 0 && lstat(full.c_str(), &st) != 0) continue;
            WIN32_FIND_DATAW fd;
            fillFind(name, st, &fd);
            fs->items.push_back(fd);
        }
        closedir(d);
        std::sort(fs->items.begin(), fs->items.end(), [](const WIN32_FIND_DATAW& a, const WIN32_FIND_DATAW& b) {
            bool da = a.cFileName[0] == L'.' && (!a.cFileName[1] || (a.cFileName[1] == L'.' && !a.cFileName[2]));
            bool db = b.cFileName[0] == L'.' && (!b.cFileName[1] || (b.cFileName[1] == L'.' && !b.cFileName[2]));
            if (da != db) return da;
            return wcscasecmp(a.cFileName, b.cFileName) < 0;
        });
        if (fs->items.empty()) {
            delete fs;
            SetLastError(ERROR_FILE_NOT_FOUND);
            return INVALID_HANDLE_VALUE;
        }
    }
    *out = fs->items[0];
    fs->next = 1;
    Obj* o = new Obj;
    o->kind = K_FIND;
    o->find = fs;
    return reg(o);
}
HANDLE FindFirstFileExW(const wchar_t* pattern, FINDEX_INFO_LEVELS, void* fd, FINDEX_SEARCH_OPS, void*, DWORD) {
    return FindFirstFileW(pattern, (WIN32_FIND_DATAW*)fd);
}
BOOL FindNextFileW(HANDLE h, WIN32_FIND_DATAW* out) {
    Obj* o = obj(h);
    if (!o || o->kind != K_FIND) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    if (o->find->next >= o->find->items.size()) { SetLastError(ERROR_NO_MORE_FILES); return FALSE; }
    *out = o->find->items[o->find->next++];
    return TRUE;
}
BOOL FindClose(HANDLE h) { return CloseHandle(h); }

DWORD GetFileAttributesW(const wchar_t* path) { return attrsOf(rwUnixPath(path)); }
BOOL SetFileAttributesW(const wchar_t* path, DWORD attrs) {
    std::string p = rwUnixPath(path);
    struct stat st;
    if (stat(p.c_str(), &st) != 0) return failErrno();
    mode_t m = st.st_mode & 07777;
    if (attrs & FILE_ATTRIBUTE_READONLY) m &= ~(mode_t)(S_IWUSR | S_IWGRP | S_IWOTH);
    else m |= S_IWUSR;
    return chmod(p.c_str(), m) == 0 ? TRUE : failErrno();
}
BOOL GetFileAttributesExW(const wchar_t* path, GET_FILEEX_INFO_LEVELS, void* data) {
    std::string p = rwUnixPath(path);
    struct stat st;
    DWORD a = attrsOf(p, &st);
    if (a == INVALID_FILE_ATTRIBUTES) return FALSE;
    WIN32_FIND_DATAW fd;
    fillFind(p.substr(p.find_last_of('/') + 1), st, &fd);
    auto* d = (WIN32_FILE_ATTRIBUTE_DATA*)data;
    d->dwFileAttributes = fd.dwFileAttributes;
    d->ftCreationTime = fd.ftCreationTime;
    d->ftLastAccessTime = fd.ftLastAccessTime;
    d->ftLastWriteTime = fd.ftLastWriteTime;
    d->nFileSizeHigh = fd.nFileSizeHigh;
    d->nFileSizeLow = fd.nFileSizeLow;
    return TRUE;
}
int _wstat64(const wchar_t* path, struct _stat64* st) { return stat(rwUnixPath(path).c_str(), st); }
BOOL CreateDirectoryW(const wchar_t* path, SECURITY_ATTRIBUTES*) {
    return mkdir(rwUnixPath(path).c_str(), 0777) == 0 ? TRUE : failErrno();
}
BOOL RemoveDirectoryW(const wchar_t* path) { return rmdir(rwUnixPath(path).c_str()) == 0 ? TRUE : failErrno(); }
BOOL DeleteFileW(const wchar_t* path) {
    std::string p = rwUnixPath(path);
    struct stat st;
    if (lstat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) { SetLastError(ERROR_ACCESS_DENIED); return FALSE; }
    return unlink(p.c_str()) == 0 ? TRUE : failErrno();
}
BOOL CopyFileW(const wchar_t* from, const wchar_t* to, BOOL failIfExists) {
    std::string a = rwUnixPath(from), b = rwUnixPath(to);
    struct stat st;
    if (failIfExists && lstat(b.c_str(), &st) == 0) { SetLastError(ERROR_FILE_EXISTS); return FALSE; }
    int in = open(a.c_str(), O_RDONLY);
    if (in < 0) return failErrno();
    fstat(in, &st);
    if (S_ISDIR(st.st_mode)) { close(in); SetLastError(ERROR_ACCESS_DENIED); return FALSE; }
    int out = open(b.c_str(), O_WRONLY | O_CREAT | O_TRUNC, st.st_mode & 0777);
    if (out < 0) { int e = errno; close(in); errno = e; return failErrno(); }
    char buf[65536];
    ssize_t n;
    bool ok = true;
    while ((n = read(in, buf, sizeof buf)) > 0)
        for (ssize_t off = 0; off < n;) {
            ssize_t w = write(out, buf + off, (size_t)(n - off));
            if (w < 0) { ok = false; break; }
            off += w;
        }
    if (n < 0) ok = false;
    int e = errno;
    struct timespec ts[2] = {st.st_atim, st.st_mtim};
    futimens(out, ts);  // a copy keeps the date, as on Windows
    close(in);
    if (close(out) != 0) ok = false;
    if (!ok) { errno = e ? e : EIO; return failErrno(); }
    return TRUE;
}
BOOL MoveFileExW(const wchar_t* from, const wchar_t* to, DWORD flags) {
    std::string a = rwUnixPath(from), b = rwUnixPath(to);
    struct stat st;
    if (!(flags & MOVEFILE_REPLACE_EXISTING) && lstat(b.c_str(), &st) == 0 && strcasecmp(a.c_str(), b.c_str()) != 0) {
        SetLastError(ERROR_ALREADY_EXISTS);
        return FALSE;
    }
    if (rename(a.c_str(), b.c_str()) == 0) return TRUE;
    if (errno == EXDEV && (flags & MOVEFILE_COPY_ALLOWED)) {  // another drive: copy, then delete
        if (CopyFileW(from, to, FALSE) && unlink(a.c_str()) == 0) return TRUE;
        return FALSE;
    }
    return failErrno();
}
BOOL MoveFileW(const wchar_t* from, const wchar_t* to) { return MoveFileExW(from, to, MOVEFILE_COPY_ALLOWED); }
BOOL ReplaceFileW(const wchar_t* replaced, const wchar_t* replacement, const wchar_t* backup, DWORD, void*, void*) {
    if (backup) CopyFileW(replaced, backup, FALSE);
    return MoveFileExW(replacement, replaced, MOVEFILE_REPLACE_EXISTING);
}
static DWORD putW(const std::wstring& s, wchar_t* buf, DWORD n) {
    if (s.size() + 1 > n) return (DWORD)s.size() + 1;
    wcscpy(buf, s.c_str());
    return (DWORD)s.size();
}
DWORD GetCurrentDirectoryW(DWORD n, wchar_t* buf) { return putW(rwWinPath(realCwd()), buf, n); }
BOOL SetCurrentDirectoryW(const wchar_t* path) { return chdir(rwUnixPath(path).c_str()) == 0 ? TRUE : failErrno(); }

// an absolute Windows path with "." and ".." resolved, as GetFullPathName gives it (no disk access)
std::wstring rwFullWinPath(const std::wstring& in) {
    std::wstring p = in;
    std::replace(p.begin(), p.end(), L'/', L'\\');
    std::wstring cwd = rwWinPath(realCwd());
    std::wstring drive, rest;
    if (p.size() >= 2 && iswalpha((wint_t)p[0]) && p[1] == L':') {
        drive = p.substr(0, 2);
        rest = p.substr(2);
        if (rest.empty() || rest[0] != L'\\') {  // "D:name": relative to that drive's current directory
            std::wstring base = towupper((wint_t)drive[0]) == towupper((wint_t)cwd[0]) ? cwd.substr(2) : L"\\";
            if (base.back() != L'\\') base += L'\\';
            rest = base + rest;
        }
    } else if (p.size() >= 2 && p[0] == L'\\' && p[1] == L'\\') {
        return p;
    } else if (!p.empty() && p[0] == L'\\') {
        drive = cwd.substr(0, 2);
        rest = p;
    } else {
        drive = cwd.substr(0, 2);
        std::wstring base = cwd.substr(2);
        if (base.empty() || base.back() != L'\\') base += L'\\';
        rest = base + p;
    }
    std::vector<std::wstring> parts;
    size_t i = 0;
    bool trailing = rest.size() > 1 && rest.back() == L'\\';
    while (i < rest.size()) {
        size_t j = rest.find(L'\\', i);
        if (j == std::wstring::npos) j = rest.size();
        std::wstring c = rest.substr(i, j - i);
        i = j + 1;
        if (c.empty() || c == L".") continue;
        if (c == L"..") {
            if (!parts.empty()) parts.pop_back();
            continue;
        }
        parts.push_back(c);
    }
    drive[0] = (wchar_t)towupper((wint_t)drive[0]);
    std::wstring out = drive;
    for (const std::wstring& c : parts) out += L"\\" + c;
    if (parts.empty() || trailing) out += L"\\";
    return out;
}
DWORD GetFullPathNameW(const wchar_t* path, DWORD n, wchar_t* buf, wchar_t** filePart) {
    std::wstring full = rwFullWinPath(path ? path : L"");
    DWORD r = putW(full, buf, n);
    if (filePart && r < n) {
        wchar_t* slash = wcsrchr(buf, L'\\');
        *filePart = (slash && slash[1]) ? slash + 1 : nullptr;
    }
    return r;
}
DWORD GetLongPathNameW(const wchar_t* path, wchar_t* buf, DWORD n) {
    std::string u = rwUnixPath(path);
    struct stat st;
    if (lstat(u.c_str(), &st) != 0) { SetLastError(ERROR_FILE_NOT_FOUND); return 0; }
    return putW(u[0] == '/' ? rwWinPath(u) : std::wstring(path), buf, n);
}
DWORD GetShortPathNameW(const wchar_t* path, wchar_t* buf, DWORD n) { return putW(path, buf, n); }
DWORD GetTempPathW(DWORD n, wchar_t* buf) {
    const char* t = getenv("TMPDIR");
    std::wstring w = rwWinPath(t && *t ? t : "/tmp");
    if (w.back() != L'\\') w += L'\\';
    return putW(w, buf, n);
}
UINT GetTempFileNameW(const wchar_t* dir, const wchar_t* prefix, UINT unique, wchar_t* out) {
    static std::atomic<unsigned> counter{0};
    for (int tries = 0; tries < 1000; ++tries) {
        unsigned u = unique ? unique : (unsigned)((GetTickCount() + (counter++) * 7919u + (unsigned)getpid()) & 0xFFFF);
        if (!u) u = 1;
        wchar_t name[MAX_PATH];
        swprintf(name, MAX_PATH, L"%ls\\%.3ls%04X.tmp", dir, prefix ? prefix : L"tmp", u);
        if (unique) { wcscpy(out, name); return u; }
        int fd = open(rwUnixPath(name).c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
        if (fd >= 0) {
            close(fd);
            wcscpy(out, name);
            return u;
        }
        if (errno != EEXIST) break;
    }
    failErrno();
    return 0;
}
std::string rwExePath() {
    char buf[4096];
    ssize_t n = readlink("/proc/self/exe", buf, sizeof buf - 1);
    return n > 0 ? std::string(buf, (size_t)n) : std::string("/usr/bin/retrowrite");
}
DWORD GetModuleFileNameW(HMODULE, wchar_t* buf, DWORD n) {
    std::wstring w = rwWinPath(rwExePath());
    if (w.size() + 1 > n) {
        w.resize(n ? n - 1 : 0);
        if (n) wcscpy(buf, w.c_str());
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return n;
    }
    wcscpy(buf, w.c_str());
    return (DWORD)w.size();
}
DWORD SearchPathW(const wchar_t* path, const wchar_t* file, const wchar_t* ext, DWORD n, wchar_t* buf, wchar_t** filePart) {
    std::string name = rwU8(file);
    std::vector<std::string> dirs;
    if (path) dirs.push_back(rwUnixPath(path));
    else {
        std::string exe = rwExePath();
        dirs.push_back(exe.substr(0, exe.rfind('/')));
        dirs.push_back(realCwd());
        const char* pv = getenv("PATH");
        std::string all = pv ? pv : "/usr/local/bin:/usr/bin:/bin";
        for (size_t i = 0; i <= all.size();) {
            size_t j = all.find(':', i);
            if (j == std::string::npos) j = all.size();
            if (j > i) dirs.push_back(all.substr(i, j - i));
            i = j + 1;
        }
    }
    // "gcc.exe" is "gcc" here; a given extension is tried too
    std::vector<std::string> names = {name};
    if (name.size() > 4 && !strcasecmp(name.c_str() + name.size() - 4, ".exe")) names.push_back(name.substr(0, name.size() - 4));
    if (ext && name.find('.') == std::string::npos) names.push_back(name + rwU8(ext));
    if (rwLooksWin(name.c_str()) || name.find('/') != std::string::npos) {
        std::string u = rwUnixPath(name.c_str());
        if (access(u.c_str(), F_OK) == 0) {
            DWORD r = putW(u[0] == '/' ? rwWinPath(u) : rwFullWinPath(rwW(u)), buf, n);
            if (filePart && r < n) { wchar_t* s = wcsrchr(buf, L'\\'); *filePart = s ? s + 1 : buf; }
            return r;
        }
    }
    for (const std::string& d : dirs)
        for (const std::string& nm : names) {
            std::string full = d + "/" + nm;
            struct stat st;
            if (stat(full.c_str(), &st) == 0 && !S_ISDIR(st.st_mode)) {
                DWORD r = putW(rwWinPath(full), buf, n);
                if (filePart && r < n) { wchar_t* s = wcsrchr(buf, L'\\'); *filePart = s ? s + 1 : buf; }
                return r;
            }
        }
    SetLastError(ERROR_FILE_NOT_FOUND);
    return 0;
}

HANDLE CreateFileW(const wchar_t* path, DWORD access, DWORD, SECURITY_ATTRIBUTES*, DWORD disp, DWORD flags, HANDLE) {
    std::string w8 = rwU8(path);
    if (!strncmp(w8.c_str(), "\\\\.\\", 4)) {  // raw devices (\\.\C:, \\.\PhysicalDrive0, \\.\COM3): not offered
        SetLastError(ERROR_ACCESS_DENIED);
        return INVALID_HANDLE_VALUE;
    }
    std::string p = !strcasecmp(w8.c_str(), "NUL") ? "/dev/null" : rwUnixPath(w8.c_str());
    int fl = 0;
    bool rd = (access & (GENERIC_READ | GENERIC_ALL)) != 0, wr = (access & (GENERIC_WRITE | GENERIC_ALL | FILE_APPEND_DATA)) != 0;
    fl |= rd && wr ? O_RDWR : wr ? O_WRONLY : O_RDONLY;
    switch (disp) {
        case CREATE_NEW: fl |= O_CREAT | O_EXCL; break;
        case CREATE_ALWAYS: fl |= O_CREAT | O_TRUNC; break;
        case OPEN_ALWAYS: fl |= O_CREAT; break;
        case TRUNCATE_EXISTING: fl |= O_TRUNC; break;
        default: break;
    }
    if ((fl & (O_CREAT | O_TRUNC)) && !wr) fl = (fl & ~O_ACCMODE) | O_RDWR;
    struct stat st;
    bool existed = lstat(p.c_str(), &st) == 0;
    int fd = open(p.c_str(), fl | O_CLOEXEC, 0666);
    if (fd < 0) {
        if (errno == EEXIST) SetLastError(ERROR_FILE_EXISTS);
        else if (errno == EISDIR) SetLastError(ERROR_ACCESS_DENIED);
        else failErrno();
        return INVALID_HANDLE_VALUE;
    }
    SetLastError((disp == CREATE_ALWAYS || disp == OPEN_ALWAYS) && existed ? ERROR_ALREADY_EXISTS : 0);
    if (flags & FILE_FLAG_DELETE_ON_CLOSE) unlink(p.c_str());
    Obj* o = new Obj;
    o->kind = K_FILE;
    o->fd = fd;
    o->append = (access & FILE_APPEND_DATA) && !(access & GENERIC_WRITE);
    return reg(o);
}
HANDLE CreateFileA(const char* path, DWORD access, DWORD share, SECURITY_ATTRIBUTES* sa, DWORD disp, DWORD flags, HANDLE t) {
    return CreateFileW(rwW(path).c_str(), access, share, sa, disp, flags, t);
}
BOOL ReadFile(HANDLE h, void* buf, DWORD n, DWORD* got, OVERLAPPED*) {
    if (got) *got = 0;
    int fd = rwHandleFd(h);
    if (fd < 0) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    Obj* o = obj(h);
    ssize_t r;
    do r = read(fd, buf, n);
    while (r < 0 && errno == EINTR);
    if (r < 0) return failErrno();
    if (r == 0 && n > 0 && o->kind == K_PIPE) { SetLastError(ERROR_BROKEN_PIPE); return FALSE; }  // the writer is gone
    if (got) *got = (DWORD)r;
    return TRUE;
}
BOOL WriteFile(HANDLE h, const void* buf, DWORD n, DWORD* wrote, OVERLAPPED*) {
    if (wrote) *wrote = 0;
    int fd = rwHandleFd(h);
    if (fd < 0) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    if (obj(h)->append) lseek(fd, 0, SEEK_END);
    DWORD done = 0;
    while (done < n) {
        ssize_t r = write(fd, (const char*)buf + done, n - done);
        if (r < 0) {
            if (errno == EINTR) continue;
            if (wrote) *wrote = done;
            return failErrno();
        }
        done += (DWORD)r;
    }
    if (wrote) *wrote = done;
    return TRUE;
}
BOOL FlushFileBuffers(HANDLE h) {
    int fd = rwHandleFd(h);
    return fd >= 0 && fsync(fd) == 0;
}
BOOL SetFilePointerEx(HANDLE h, LARGE_INTEGER dist, LARGE_INTEGER* newPos, DWORD method) {
    int fd = rwHandleFd(h);
    if (fd < 0) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    off_t r = lseek(fd, (off_t)dist.QuadPart, method == FILE_BEGIN ? SEEK_SET : method == FILE_CURRENT ? SEEK_CUR : SEEK_END);
    if (r == (off_t)-1) return failErrno();
    if (newPos) newPos->QuadPart = r;
    return TRUE;
}
DWORD SetFilePointer(HANDLE h, LONG dist, LONG* high, DWORD method) {
    LARGE_INTEGER d, np = {};
    d.QuadPart = high ? (((LONGLONG)*high) << 32) | (DWORD)dist : (LONGLONG)dist;
    if (!SetFilePointerEx(h, d, &np, method)) return INVALID_SET_FILE_POINTER;
    if (high) *high = (LONG)(np.QuadPart >> 32);
    SetLastError(0);
    return (DWORD)np.QuadPart;
}
BOOL SetEndOfFile(HANDLE h) {
    int fd = rwHandleFd(h);
    if (fd < 0) return FALSE;
    off_t pos = lseek(fd, 0, SEEK_CUR);
    return pos != (off_t)-1 && ftruncate(fd, pos) == 0 ? TRUE : failErrno();
}
BOOL GetFileSizeEx(HANDLE h, LARGE_INTEGER* size) {
    int fd = rwHandleFd(h);
    struct stat st;
    if (fd < 0 || fstat(fd, &st) != 0) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    size->QuadPart = st.st_size;
    return TRUE;
}
DWORD GetFileSize(HANDLE h, DWORD* high) {
    LARGE_INTEGER s;
    if (!GetFileSizeEx(h, &s)) return INVALID_FILE_SIZE;
    if (high) *high = (DWORD)(s.QuadPart >> 32);
    return (DWORD)s.QuadPart;
}
BOOL GetFileTime(HANDLE h, FILETIME* c, FILETIME* a, FILETIME* w) {
    int fd = rwHandleFd(h);
    struct stat st;
    if (fd < 0 || fstat(fd, &st) != 0) return FALSE;
    if (c) *c = rwFileTime(st.st_mtim.tv_sec, st.st_mtim.tv_nsec);
    if (a) *a = rwFileTime(st.st_atim.tv_sec, st.st_atim.tv_nsec);
    if (w) *w = rwFileTime(st.st_mtim.tv_sec, st.st_mtim.tv_nsec);
    return TRUE;
}
BOOL SetFileTime(HANDLE h, const FILETIME*, const FILETIME* a, const FILETIME* w) {
    int fd = rwHandleFd(h);
    if (fd < 0) return FALSE;
    struct timespec ts[2];
    ts[0].tv_nsec = ts[1].tv_nsec = UTIME_OMIT;
    ts[0].tv_sec = ts[1].tv_sec = 0;
    if (a) ts[0].tv_sec = unixOf(a, &ts[0].tv_nsec);
    if (w) ts[1].tv_sec = unixOf(w, &ts[1].tv_nsec);
    return futimens(fd, ts) == 0 ? TRUE : failErrno();
}
BOOL GetFileInformationByHandle(HANDLE h, BY_HANDLE_FILE_INFORMATION* info) {
    int fd = rwHandleFd(h);
    struct stat st;
    if (fd < 0 || fstat(fd, &st) != 0) return FALSE;
    WIN32_FIND_DATAW fd2;
    fillFind("x", st, &fd2);
    memset(info, 0, sizeof *info);
    info->dwFileAttributes = fd2.dwFileAttributes;
    info->ftCreationTime = fd2.ftCreationTime;
    info->ftLastAccessTime = fd2.ftLastAccessTime;
    info->ftLastWriteTime = fd2.ftLastWriteTime;
    info->nFileSizeHigh = fd2.nFileSizeHigh;
    info->nFileSizeLow = fd2.nFileSizeLow;
    info->nNumberOfLinks = (DWORD)st.st_nlink;
    info->nFileIndexLow = (DWORD)st.st_ino;
    info->nFileIndexHigh = (DWORD)((unsigned long long)st.st_ino >> 32);
    info->dwVolumeSerialNumber = (DWORD)st.st_dev;
    return TRUE;
}
BOOL DeviceIoControl(HANDLE, DWORD, void*, DWORD, void*, DWORD, DWORD* returned, OVERLAPPED*) {
    if (returned) *returned = 0;
    SetLastError(ERROR_NOT_SUPPORTED);
    return FALSE;
}
BOOL CancelSynchronousIo(HANDLE) { return FALSE; }
BOOL CancelIo(HANDLE) { return FALSE; }

// ---- the wide C runtime
FILE* _wfopen(const wchar_t* path, const wchar_t* mode) {
    std::string m;
    for (const wchar_t* p = mode; p && *p; ++p) {
        if (*p == L',') break;            // ", ccs=UTF-8" and the like
        if (*p == L't' || *p == L'N' || *p == L'S' || *p == L'R' || *p == L'T' || *p == L'D') continue;  // MS-only flags
        m += (char)*p;
    }
    std::string w8 = rwU8(path);
    std::string p = !strcasecmp(w8.c_str(), "NUL") ? "/dev/null" : rwUnixPath(w8.c_str());
    FILE* f = fopen(p.c_str(), m.c_str());
    if (f) {
        struct stat st;
        if (fstat(fileno(f), &st) == 0 && S_ISDIR(st.st_mode)) {  // Windows cannot fopen a directory
            fclose(f);
            errno = EACCES;
            return nullptr;
        }
    }
    return f;
}
int _wremove(const wchar_t* path) { return remove(rwUnixPath(path).c_str()); }
int _wunlink(const wchar_t* path) { return unlink(rwUnixPath(path).c_str()); }
int _wrename(const wchar_t* from, const wchar_t* to) {
    std::string a = rwUnixPath(from), b = rwUnixPath(to);
    struct stat st;
    if (lstat(b.c_str(), &st) == 0 && strcasecmp(a.c_str(), b.c_str()) != 0) { errno = EEXIST; return -1; }  // as on Windows
    return rename(a.c_str(), b.c_str());
}
int _wmkdir(const wchar_t* path) { return mkdir(rwUnixPath(path).c_str(), 0777); }
int _wrmdir(const wchar_t* path) { return rmdir(rwUnixPath(path).c_str()); }
int _waccess(const wchar_t* path, int mode) { return access(rwUnixPath(path).c_str(), mode == 2 ? W_OK : mode == 4 ? R_OK : mode == 6 ? R_OK | W_OK : F_OK); }
int _wchdir(const wchar_t* path) { return chdir(rwUnixPath(path).c_str()); }

// ================================================================== environment and folders
static std::string homeDir() {
    const char* h = getenv("HOME");
    if (h && *h) return h;
    if (passwd* pw = getpwuid(getuid())) return pw->pw_dir;
    return "/";
}
static std::string xdgDir(const char* var, const char* fallbackUnderHome) {
    const char* v = getenv(var);
    return v && *v == '/' ? std::string(v) : homeDir() + "/" + fallbackUnderHome;
}
static std::string firstExisting(std::initializer_list<std::string> c) {
    struct stat st;
    for (const std::string& s : c)
        if (stat(s.c_str(), &st) == 0 && S_ISDIR(st.st_mode)) return s;
    return *(c.end() - 1);
}
static bool folderPath(int csidl, std::string& out) {
    std::string h = homeDir();
    switch (csidl & 0xFF) {
        case CSIDL_APPDATA: out = xdgDir("XDG_CONFIG_HOME", ".config"); return true;
        case CSIDL_LOCAL_APPDATA: case CSIDL_COMMON_APPDATA: out = xdgDir("XDG_DATA_HOME", ".local/share"); return true;
        case CSIDL_PERSONAL: out = firstExisting({h + "/Documents", h}); return true;
        case CSIDL_DESKTOP: case CSIDL_DESKTOPDIRECTORY: out = firstExisting({h + "/Desktop", h}); return true;
        case CSIDL_PROFILE: out = h; return true;
        case CSIDL_MYPICTURES: out = firstExisting({h + "/Pictures", h}); return true;
        case CSIDL_MYMUSIC: out = firstExisting({h + "/Music", h}); return true;
        case CSIDL_MYVIDEO: out = firstExisting({h + "/Videos", h}); return true;
        case CSIDL_PROGRAMS: case CSIDL_STARTMENU: out = xdgDir("XDG_DATA_HOME", ".local/share") + "/applications"; return true;
        case CSIDL_PROGRAM_FILES: out = h + "/.local/opt"; return true;
        case CSIDL_FONTS: out = "/usr/share/fonts"; return true;
        case 0xE9 /* Downloads, see FOLDERID_Downloads */: out = firstExisting({h + "/Downloads", h}); return true;
        default: return false;
    }
}
static void mkdirs(const std::string& p) {
    for (size_t i = 1; i <= p.size(); ++i)
        if (i == p.size() || p[i] == '/') mkdir(p.substr(0, i).c_str(), 0777);
}
HRESULT SHGetFolderPathW(HWND, int csidl, HANDLE, DWORD, wchar_t* path) {
    std::string u;
    if (!folderPath(csidl, u)) return E_FAIL;
    if (csidl & CSIDL_FLAG_CREATE) mkdirs(u);
    std::wstring w = rwWinPath(u);
    if (w.size() >= MAX_PATH) return E_FAIL;
    wcscpy(path, w.c_str());
    return S_OK;
}
BOOL SHGetSpecialFolderPathW(HWND h, wchar_t* path, int csidl, BOOL create) {
    return SUCCEEDED(SHGetFolderPathW(h, csidl | (create ? CSIDL_FLAG_CREATE : 0), nullptr, 0, path));
}
HRESULT SHGetKnownFolderPath(REFKNOWNFOLDERID id, DWORD flags, HANDLE, wchar_t** path) {
    std::string u;
    *path = nullptr;
    if (!folderPath(id.id == 1001 ? 0xE9 : id.id, u)) return E_FAIL;
    if (flags & 0x8000 /* KF_FLAG_CREATE */) mkdirs(u);
    std::wstring w = rwWinPath(u);
    *path = (wchar_t*)malloc((w.size() + 1) * sizeof(wchar_t));
    wcscpy(*path, w.c_str());
    return S_OK;
}
int SHCreateDirectoryExW(HWND, const wchar_t* path, const SECURITY_ATTRIBUTES*) {
    std::string u = rwUnixPath(path);
    struct stat st;
    if (stat(u.c_str(), &st) == 0) return S_ISDIR(st.st_mode) ? ERROR_ALREADY_EXISTS : ERROR_FILE_EXISTS;
    mkdirs(u);
    return stat(u.c_str(), &st) == 0 ? ERROR_SUCCESS : (int)rwErrnoToWin(errno);
}
void SHChangeNotify(LONG, UINT, const void*, const void*) {}

// What a Windows program expects to find in its environment, answered from this system
static bool winEnv(const std::wstring& nameIn, std::wstring& out) {
    std::wstring name = nameIn;
    for (wchar_t& c : name) c = (wchar_t)towupper((wint_t)c);
    std::string u;
    if (name == L"APPDATA") { folderPath(CSIDL_APPDATA, u); out = rwWinPath(u); return true; }
    if (name == L"LOCALAPPDATA" || name == L"PROGRAMDATA") { folderPath(CSIDL_LOCAL_APPDATA, u); out = rwWinPath(u); return true; }
    if (name == L"USERPROFILE" || name == L"HOME") { out = rwWinPath(homeDir()); return true; }
    if (name == L"HOMEDRIVE" || name == L"SYSTEMDRIVE") { out = L"C:"; return true; }
    if (name == L"HOMEPATH") { out = rwWinPath(homeDir()).substr(2); return true; }
    if (name == L"TEMP" || name == L"TMP") {
        wchar_t b[MAX_PATH];
        GetTempPathW(MAX_PATH, b);
        out = b;
        if (out.size() > 3 && out.back() == L'\\') out.pop_back();
        return true;
    }
    if (name == L"USERNAME") { wchar_t b[UNLEN + 1]; DWORD n = UNLEN + 1; GetUserNameW(b, &n); out = b; return true; }
    if (name == L"COMPUTERNAME") { wchar_t b[256]; DWORD n = 256; GetComputerNameW(b, &n); out = b; return true; }
    if (name == L"COMSPEC") { out = L"C:\\bin\\sh"; return true; }
    if (name == L"OS") { out = L"Linux"; return true; }
    if (name == L"PATH") {
        const char* pv = getenv("PATH");
        std::string all = pv ? pv : "";
        out.clear();
        for (size_t i = 0; i <= all.size();) {
            size_t j = all.find(':', i);
            if (j == std::string::npos) j = all.size();
            if (j > i) {
                if (!out.empty()) out += L';';
                out += rwWinPath(all.substr(i, j - i));
            }
            i = j + 1;
        }
        return true;
    }
    const char* v = getenv(rwU8(nameIn).c_str());
    if (!v) v = getenv(rwU8(name).c_str());
    if (!v) return false;
    out = rwW(v);
    return true;
}
static std::mutex gEnvMx;
static std::map<std::wstring, std::wstring> gEnvSet;      // SetEnvironmentVariableW
static std::map<std::wstring, std::wstring> gEnvReturned; // storage for what _wgetenv handed out
static bool envLookup(const wchar_t* name, std::wstring& out) {
    std::wstring key = name;
    for (wchar_t& c : key) c = (wchar_t)towupper((wint_t)c);
    auto it = gEnvSet.find(key);
    if (it != gEnvSet.end()) { out = it->second; return true; }
    return winEnv(name, out);
}
wchar_t* _wgetenv(const wchar_t* name) {
    if (!name) return nullptr;
    std::lock_guard<std::mutex> lk(gEnvMx);
    std::wstring v;
    if (!envLookup(name, v)) return nullptr;
    std::wstring& slot = gEnvReturned[name];
    if (slot != v) slot = v;
    return &slot[0];
}
DWORD GetEnvironmentVariableW(const wchar_t* name, wchar_t* buf, DWORD n) {
    std::lock_guard<std::mutex> lk(gEnvMx);
    std::wstring v;
    if (!name || !envLookup(name, v)) { SetLastError(203 /* ERROR_ENVVAR_NOT_FOUND */); return 0; }
    return putW(v, buf, n);
}
BOOL SetEnvironmentVariableW(const wchar_t* name, const wchar_t* value) {
    std::lock_guard<std::mutex> lk(gEnvMx);
    std::wstring key = name;
    for (wchar_t& c : key) c = (wchar_t)towupper((wint_t)c);
    if (value) {
        gEnvSet[key] = value;
        setenv(rwU8(name).c_str(), rwU8(value).c_str(), 1);
    } else {
        gEnvSet.erase(key);
        unsetenv(rwU8(name).c_str());
    }
    return TRUE;
}
DWORD ExpandEnvironmentStringsW(const wchar_t* src, wchar_t* dst, DWORD n) {
    std::wstring s = src, o;
    for (size_t i = 0; i < s.size();) {
        size_t j;
        if (s[i] == L'%' && (j = s.find(L'%', i + 1)) != std::wstring::npos) {
            std::wstring v;
            std::lock_guard<std::mutex> lk(gEnvMx);
            if (envLookup(s.substr(i + 1, j - i - 1).c_str(), v)) {
                o += v;
                i = j + 1;
                continue;
            }
        }
        o += s[i++];
    }
    if (o.size() + 1 > n) return (DWORD)o.size() + 1;
    wcscpy(dst, o.c_str());
    return (DWORD)o.size() + 1;
}
BOOL GetComputerNameW(wchar_t* buf, DWORD* n) {
    char h[256] = "localhost";
    gethostname(h, sizeof h);
    h[255] = 0;
    if (char* dot = strchr(h, '.')) *dot = 0;
    std::wstring w = rwW(h);
    for (wchar_t& c : w) c = (wchar_t)towupper((wint_t)c);
    if (w.size() + 1 > *n) { *n = (DWORD)w.size() + 1; SetLastError(ERROR_MORE_DATA); return FALSE; }
    wcscpy(buf, w.c_str());
    *n = (DWORD)w.size();
    return TRUE;
}
BOOL GetUserNameW(wchar_t* buf, DWORD* n) {
    const char* u = getenv("USER");
    passwd* pw = getpwuid(getuid());
    std::wstring w = rwW(pw ? pw->pw_name : (u ? u : "user"));
    if (w.size() + 1 > *n) { *n = (DWORD)w.size() + 1; SetLastError(ERROR_INSUFFICIENT_BUFFER); return FALSE; }
    wcscpy(buf, w.c_str());
    *n = (DWORD)w.size() + 1;
    return TRUE;
}

// ================================================================== INI files
namespace {
struct IniSection {
    std::wstring name;
    std::vector<std::pair<std::wstring, std::wstring>> kv;  // an empty key is a line kept as it was (comment, blank)
};
struct IniFile {
    std::vector<IniSection> secs;
    struct timespec mtime{};
    off_t size = -1;
};
std::mutex gIniMx;
std::map<std::string, IniFile> gIni;

std::wstring trimW(const std::wstring& s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == L' ' || s[a] == L'\t' || s[a] == L'\r')) ++a;
    while (b > a && (s[b - 1] == L' ' || s[b - 1] == L'\t' || s[b - 1] == L'\r')) --b;
    return s.substr(a, b - a);
}
bool ieq(const std::wstring& a, const std::wstring& b) { return wcscasecmp(a.c_str(), b.c_str()) == 0; }

IniFile& iniLoad(const std::string& path) {
    IniFile& f = gIni[path];
    struct stat st;
    if (stat(path.c_str(), &st) != 0) {
        if (f.size != -2) { f.secs.clear(); f.size = -2; }
        return f;
    }
    if (f.size == st.st_size && f.mtime.tv_sec == st.st_mtim.tv_sec && f.mtime.tv_nsec == st.st_mtim.tv_nsec) return f;
    f.secs.clear();
    f.size = st.st_size;
    f.mtime = st.st_mtim;
    std::string data;
    if (FILE* fp = fopen(path.c_str(), "rb")) {
        char buf[65536];
        size_t n;
        while ((n = fread(buf, 1, sizeof buf, fp)) > 0) data.append(buf, n);
        fclose(fp);
    }
    std::wstring text;
    if (data.size() >= 2 && (unsigned char)data[0] == 0xFF && (unsigned char)data[1] == 0xFE) {  // UTF-16 from Windows
        for (size_t i = 2; i + 1 < data.size(); i += 2) text += (wchar_t)((unsigned char)data[i] | ((unsigned char)data[i + 1] << 8));
    } else {
        if (data.size() >= 3 && !memcmp(data.data(), "\xEF\xBB\xBF", 3)) data.erase(0, 3);
        text = rwW(data);
    }
    f.secs.push_back(IniSection{});  // what comes before the first [section]
    size_t i = 0;
    while (i < text.size()) {
        size_t j = text.find(L'\n', i);
        if (j == std::wstring::npos) j = text.size();
        std::wstring line = text.substr(i, j - i);
        i = j + 1;
        if (!line.empty() && line.back() == L'\r') line.pop_back();
        std::wstring t = trimW(line);
        if (t.size() >= 2 && t[0] == L'[' && t.find(L']') != std::wstring::npos) {
            f.secs.push_back(IniSection{t.substr(1, t.find(L']') - 1), {}});
            continue;
        }
        size_t eq = t.find(L'=');
        if (t.empty() || t[0] == L';' || t[0] == L'#' || eq == std::wstring::npos) {
            if (!t.empty()) f.secs.back().kv.push_back({L"", line});
            continue;
        }
        std::wstring val = trimW(t.substr(eq + 1));
        if (val.size() >= 2 && ((val[0] == L'"' && val.back() == L'"') || (val[0] == L'\'' && val.back() == L'\''))) val = val.substr(1, val.size() - 2);
        f.secs.back().kv.push_back({trimW(t.substr(0, eq)), val});
    }
    return f;
}
bool iniSave(const std::string& path, IniFile& f) {
    std::string out;
    for (size_t s = 0; s < f.secs.size(); ++s) {
        const IniSection& sec = f.secs[s];
        if (s > 0) out += "[" + rwU8(sec.name) + "]\n";
        for (auto& kv : sec.kv) out += kv.first.empty() ? rwU8(kv.second) + "\n" : rwU8(kv.first) + "=" + rwU8(kv.second) + "\n";
    }
    std::string tmp = path + ".tmp~";
    FILE* fp = fopen(tmp.c_str(), "wb");
    if (!fp) return false;
    bool ok = fwrite(out.data(), 1, out.size(), fp) == out.size();
    ok = fclose(fp) == 0 && ok;
    if (!ok || rename(tmp.c_str(), path.c_str()) != 0) {
        unlink(tmp.c_str());
        return false;
    }
    struct stat st;
    if (stat(path.c_str(), &st) == 0) {
        f.size = st.st_size;
        f.mtime = st.st_mtim;
    }
    return true;
}
// a list result: items separated by NULs, ended by two; returns the count of characters written
DWORD putList(const std::vector<std::wstring>& items, wchar_t* out, DWORD n) {
    if (!out || n == 0) return 0;
    std::wstring s;
    for (const std::wstring& it : items) {
        s += it;
        s += L'\0';
    }
    if (s.size() + 1 > n) {  // truncated: Windows returns n-2
        if (n >= 2) {
            wmemcpy(out, s.data(), n - 2);
            out[n - 2] = out[n - 1] = 0;
            return n - 2;
        }
        out[0] = 0;
        return 0;
    }
    wmemcpy(out, s.data(), s.size());
    out[s.size()] = 0;
    return (DWORD)s.size() - (s.empty() ? 0 : 1);
}
}  // namespace

DWORD GetPrivateProfileStringW(const wchar_t* sec, const wchar_t* key, const wchar_t* def, wchar_t* out, DWORD n, const wchar_t* file) {
    std::lock_guard<std::mutex> lk(gIniMx);
    IniFile& f = iniLoad(rwUnixPath(file));
    if (!sec) {
        std::vector<std::wstring> names;
        for (size_t i = 1; i < f.secs.size(); ++i) names.push_back(f.secs[i].name);
        return putList(names, out, n);
    }
    for (size_t i = 1; i < f.secs.size(); ++i) {
        if (!ieq(f.secs[i].name, sec)) continue;
        if (!key) {
            std::vector<std::wstring> keys;
            for (auto& kv : f.secs[i].kv)
                if (!kv.first.empty()) keys.push_back(kv.first);
            return putList(keys, out, n);
        }
        for (auto& kv : f.secs[i].kv)
            if (!kv.first.empty() && ieq(kv.first, key)) {
                if (!out || !n) return 0;
                std::wstring v = kv.second;
                if (v.size() + 1 > n) v.resize(n - 1);
                wcscpy(out, v.c_str());
                return (DWORD)v.size();
            }
    }
    if (!out || !n) return 0;
    std::wstring d = def ? def : L"";
    if (d.size() + 1 > n) d.resize(n - 1);
    wcscpy(out, d.c_str());
    return (DWORD)d.size();
}
UINT GetPrivateProfileIntW(const wchar_t* sec, const wchar_t* key, INT def, const wchar_t* file) {
    wchar_t b[64];
    if (!GetPrivateProfileStringW(sec, key, L"", b, 64, file)) return (UINT)def;
    return (UINT)wcstol(b, nullptr, 10);
}
DWORD GetPrivateProfileSectionW(const wchar_t* sec, wchar_t* out, DWORD n, const wchar_t* file) {
    std::lock_guard<std::mutex> lk(gIniMx);
    IniFile& f = iniLoad(rwUnixPath(file));
    std::vector<std::wstring> lines;
    for (size_t i = 1; i < f.secs.size(); ++i)
        if (ieq(f.secs[i].name, sec))
            for (auto& kv : f.secs[i].kv)
                if (!kv.first.empty()) lines.push_back(kv.first + L"=" + kv.second);
    return putList(lines, out, n);
}
BOOL WritePrivateProfileStringW(const wchar_t* sec, const wchar_t* key, const wchar_t* val, const wchar_t* file) {
    std::lock_guard<std::mutex> lk(gIniMx);
    std::string path = rwUnixPath(file);
    if (!sec) return TRUE;  // "flush the cache"
    IniFile& f = iniLoad(path);
    if (f.secs.empty()) f.secs.push_back(IniSection{});
    size_t si = 0;
    for (size_t i = 1; i < f.secs.size(); ++i)
        if (ieq(f.secs[i].name, sec)) { si = i; break; }
    if (!key) {
        if (si) f.secs.erase(f.secs.begin() + (long)si);
    } else {
        if (!si) {
            if (!val) return TRUE;
            f.secs.push_back(IniSection{sec, {}});
            si = f.secs.size() - 1;
        }
        auto& kv = f.secs[si].kv;
        auto it = std::find_if(kv.begin(), kv.end(), [&](const std::pair<std::wstring, std::wstring>& p) { return !p.first.empty() && ieq(p.first, key); });
        if (!val) {
            if (it != kv.end()) kv.erase(it);
        } else if (it != kv.end()) it->second = val;
        else kv.push_back({key, val});
    }
    mkdirs(path.substr(0, path.rfind('/')));
    if (!iniSave(path, f)) return failErrno();
    return TRUE;
}

// ================================================================== memory and the machine
struct GHdr {
    size_t size;
    size_t pad;
};
HGLOBAL GlobalAlloc(UINT flags, size_t n) {
    GHdr* h = (GHdr*)malloc(sizeof(GHdr) + (n ? n : 1));
    if (!h) return nullptr;
    h->size = n;
    if (flags & GMEM_ZEROINIT) memset(h + 1, 0, n);
    return (HGLOBAL)(h + 1);
}
void* GlobalLock(HGLOBAL h) { return h; }
BOOL GlobalUnlock(HGLOBAL) { return TRUE; }
HGLOBAL GlobalFree(HGLOBAL h) {
    if (h) free((GHdr*)h - 1);
    return nullptr;
}
size_t GlobalSize(HGLOBAL h) { return h ? ((GHdr*)h - 1)->size : 0; }
HLOCAL LocalAlloc(UINT flags, size_t n) { return (flags & 0x40) ? calloc(1, n ? n : 1) : malloc(n ? n : 1); }
HLOCAL LocalFree(HLOCAL h) { free(h); return nullptr; }
void CoTaskMemFree(void* p) { free(p); }
BOOL GlobalMemoryStatusEx(MEMORYSTATUSEX* m) {
    struct sysinfo si;
    if (sysinfo(&si) != 0) return FALSE;
    unsigned long long unit = si.mem_unit ? si.mem_unit : 1, avail = (unsigned long long)si.freeram * unit;
    if (FILE* f = fopen("/proc/meminfo", "r")) {  // "available" counts the cache that can be given back
        char line[256];
        unsigned long long kb;
        while (fgets(line, sizeof line, f))
            if (sscanf(line, "MemAvailable: %llu kB", &kb) == 1) { avail = kb * 1024ULL; break; }
        fclose(f);
    }
    m->ullTotalPhys = (unsigned long long)si.totalram * unit;
    m->ullAvailPhys = avail;
    m->ullTotalPageFile = m->ullTotalPhys + (unsigned long long)si.totalswap * unit;
    m->ullAvailPageFile = avail + (unsigned long long)si.freeswap * unit;
    m->ullTotalVirtual = sizeof(void*) == 4 ? 0xC0000000ULL : 0x7FFFFFFFFFFFULL;
    m->ullAvailVirtual = m->ullTotalVirtual;
    m->ullAvailExtendedVirtual = 0;
    m->dwMemoryLoad = m->ullTotalPhys ? (DWORD)(100 - avail * 100 / m->ullTotalPhys) : 0;
    return TRUE;
}
void GetSystemInfo(SYSTEM_INFO* si) {
    memset(si, 0, sizeof *si);
    si->wProcessorArchitecture = sizeof(void*) == 8 ? PROCESSOR_ARCHITECTURE_AMD64 : PROCESSOR_ARCHITECTURE_INTEL;
    si->dwPageSize = (DWORD)sysconf(_SC_PAGESIZE);
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    si->dwNumberOfProcessors = (DWORD)(n > 0 ? n : 1);
    si->dwActiveProcessorMask = n >= (long)(8 * sizeof(DWORD_PTR)) ? ~(DWORD_PTR)0 : (((DWORD_PTR)1 << n) - 1);
    si->dwAllocationGranularity = 65536;
}
void GetNativeSystemInfo(SYSTEM_INFO* si) { GetSystemInfo(si); }
BOOL GetVersionExW(OSVERSIONINFOW* v) {
    v->dwMajorVersion = 10;
    v->dwMinorVersion = 0;
    v->dwBuildNumber = 19045;
    v->dwPlatformId = 2;
    v->szCSDVersion[0] = 0;
    return TRUE;
}
HMODULE GetModuleHandleW(const wchar_t*) { return (HMODULE)(uintptr_t)1; }
void* GetProcAddress(HMODULE, const char*) { return nullptr; }
HMODULE LoadLibraryW(const wchar_t*) { SetLastError(ERROR_FILE_NOT_FOUND); return nullptr; }
BOOL FreeLibrary(HMODULE) { return TRUE; }
BOOL Beep(DWORD, DWORD) { return TRUE; }
BOOL MessageBeep(UINT) { return TRUE; }
void OutputDebugStringW(const wchar_t* s) { if (getenv("RW_DEBUG")) fprintf(stderr, "%s", rwU8(s).c_str()); }
void OutputDebugStringA(const char* s) { if (getenv("RW_DEBUG")) fprintf(stderr, "%s", s); }
BOOL IsDebuggerPresent() { return FALSE; }
DWORD GetFileVersionInfoSizeW(const wchar_t*, DWORD*) { return 0; }
BOOL GetFileVersionInfoW(const wchar_t*, DWORD, DWORD, void*) { return FALSE; }
BOOL VerQueryValueW(const void*, const wchar_t*, void**, UINT*) { return FALSE; }
int GetUserDefaultLocaleName(wchar_t* buf, int n) {
    const char* l = getenv("LC_ALL");
    if (!l || !*l) l = getenv("LC_MESSAGES");
    if (!l || !*l) l = getenv("LANG");
    std::string s = l && *l && strcmp(l, "C") && strcmp(l, "POSIX") ? l : "en_US";
    s = s.substr(0, s.find_first_of(".@"));
    std::replace(s.begin(), s.end(), '_', '-');
    std::wstring w = rwW(s);
    if ((int)w.size() + 1 > n) return 0;
    wcscpy(buf, w.c_str());
    return (int)w.size() + 1;
}
LCID GetUserDefaultLCID() { return 0x409; }
DWORD FormatMessageW(DWORD flags, const void*, DWORD id, DWORD, wchar_t* buf, DWORD n, va_list*) {
    const char* text = "The operation failed.";
    switch (id) {
        case ERROR_FILE_NOT_FOUND: text = "The system cannot find the file specified."; break;
        case ERROR_PATH_NOT_FOUND: text = "The system cannot find the path specified."; break;
        case ERROR_ACCESS_DENIED: text = "Access is denied."; break;
        case ERROR_DISK_FULL: text = "There is not enough space on the disk."; break;
        case ERROR_ALREADY_EXISTS: case ERROR_FILE_EXISTS: text = "The file exists."; break;
        case ERROR_DIR_NOT_EMPTY: text = "The directory is not empty."; break;
        case ERROR_NOT_SUPPORTED: text = "The request is not supported."; break;
        default: break;
    }
    std::wstring w = rwW(text);
    if (flags & FORMAT_MESSAGE_ALLOCATE_BUFFER) {
        wchar_t* m = (wchar_t*)malloc((w.size() + 1) * sizeof(wchar_t));
        wcscpy(m, w.c_str());
        *(wchar_t**)buf = m;
        return (DWORD)w.size();
    }
    if (w.size() + 1 > n) return 0;
    wcscpy(buf, w.c_str());
    return (DWORD)w.size();
}

// ---- registry: absent
LSTATUS RegOpenKeyExW(HKEY, const wchar_t*, DWORD, DWORD, HKEY* out) { if (out) *out = nullptr; return ERROR_FILE_NOT_FOUND; }
LSTATUS RegCreateKeyExW(HKEY, const wchar_t*, DWORD, wchar_t*, DWORD, DWORD, SECURITY_ATTRIBUTES*, HKEY* out, DWORD*) {
    if (out) *out = nullptr;
    return ERROR_ACCESS_DENIED;
}
LSTATUS RegQueryValueExW(HKEY, const wchar_t*, DWORD*, DWORD*, BYTE*, DWORD*) { return ERROR_FILE_NOT_FOUND; }
LSTATUS RegSetValueExW(HKEY, const wchar_t*, DWORD, DWORD, const BYTE*, DWORD) { return ERROR_ACCESS_DENIED; }
LSTATUS RegDeleteValueW(HKEY, const wchar_t*) { return ERROR_FILE_NOT_FOUND; }
LSTATUS RegDeleteKeyW(HKEY, const wchar_t*) { return ERROR_FILE_NOT_FOUND; }
LSTATUS RegDeleteTreeW(HKEY, const wchar_t*) { return ERROR_FILE_NOT_FOUND; }
LSTATUS RegEnumKeyExW(HKEY, DWORD, wchar_t*, DWORD*, DWORD*, wchar_t*, DWORD*, FILETIME*) { return ERROR_NO_MORE_ITEMS; }
LSTATUS RegEnumValueW(HKEY, DWORD, wchar_t*, DWORD*, DWORD*, DWORD*, BYTE*, DWORD*) { return ERROR_NO_MORE_ITEMS; }
LSTATUS RegGetValueW(HKEY, const wchar_t*, const wchar_t*, DWORD, DWORD*, void*, DWORD*) { return ERROR_FILE_NOT_FOUND; }
LSTATUS RegCloseKey(HKEY) { return ERROR_SUCCESS; }

// ---- COM: no classes are registered here
HRESULT CoInitializeEx(void*, DWORD) { return S_OK; }
HRESULT CoInitialize(void*) { return S_OK; }
void CoUninitialize() {}
HRESULT CoCreateInstance(REFCLSID, void*, DWORD, REFIID, void** out) {
    if (out) *out = nullptr;
    return (HRESULT)0x80040154;  // REGDB_E_CLASSNOTREG
}

// ---- saved passwords: scrambled with a per-user key so they are not readable at a glance
static void scramble(const BYTE* in, DWORD n, BYTE* out) {
    std::string key = homeDir() + "|RetroWrite|" + std::to_string((unsigned)getuid());
    uint32_t h = 2166136261u;
    for (DWORD i = 0; i < n; ++i) {
        h = (h ^ (unsigned char)key[i % key.size()]) * 16777619u;
        out[i] = in[i] ^ (BYTE)(h >> 13);
    }
}
BOOL CryptProtectData(DATA_BLOB* in, const wchar_t*, DATA_BLOB*, void*, void*, DWORD, DATA_BLOB* out) {
    out->cbData = in->cbData + 4;
    out->pbData = (BYTE*)malloc(out->cbData);
    memcpy(out->pbData, "RWL1", 4);
    scramble(in->pbData, in->cbData, out->pbData + 4);
    return TRUE;
}
BOOL CryptUnprotectData(DATA_BLOB* in, wchar_t** desc, DATA_BLOB*, void*, void*, DWORD, DATA_BLOB* out) {
    if (desc) *desc = nullptr;
    if (in->cbData < 4 || memcmp(in->pbData, "RWL1", 4)) return FALSE;  // e.g. a blob written on Windows
    out->cbData = in->cbData - 4;
    out->pbData = (BYTE*)malloc(out->cbData ? out->cbData : 1);
    scramble(in->pbData + 4, out->cbData, out->pbData);
    return TRUE;
}

// ---- serial ports: none yet
BOOL GetCommState(HANDLE, DCB*) { return FALSE; }
BOOL SetCommState(HANDLE, DCB*) { return FALSE; }
BOOL SetCommTimeouts(HANDLE, COMMTIMEOUTS*) { return FALSE; }
BOOL GetCommModemStatus(HANDLE, DWORD*) { return FALSE; }
BOOL EscapeCommFunction(HANDLE, DWORD) { return FALSE; }
BOOL SetCommBreak(HANDLE) { return FALSE; }
BOOL ClearCommBreak(HANDLE) { return FALSE; }
BOOL PurgeComm(HANDLE, DWORD) { return FALSE; }
BOOL SetupComm(HANDLE, DWORD, DWORD) { return FALSE; }

// ================================================================== processes
// A Windows command line names Windows paths; before it goes to the shell here, the paths in it
// are turned into the real ones ("C:\home\me\a.c" -> /home/me/a.c), and a leading "cmd /c" goes.
std::string rwUnixCommand(const std::string& cmd) {
    std::string s = cmd;
    // strip `"C:\bin\sh" /c ` or `cmd.exe /c ` at the front: the rest is the command itself
    {
        size_t i = 0;
        while (i < s.size() && s[i] == ' ') ++i;
        size_t start = i;
        std::string first;
        if (i < s.size() && s[i] == '"') {
            size_t j = s.find('"', i + 1);
            if (j != std::string::npos) { first = s.substr(i + 1, j - i - 1); i = j + 1; }
        } else {
            size_t j = s.find(' ', i);
            if (j == std::string::npos) j = s.size();
            first = s.substr(i, j - i);
            i = j;
        }
        std::string base = first.substr(first.find_last_of("\\/") + 1);
        for (char& c : base) c = (char)tolower((unsigned char)c);
        if (base == "cmd.exe" || base == "cmd" || base == "sh" || base == "command.com") {
            // cmd's switches up to /c (or /k): "/d /s /c command"
            size_t k = i;
            bool found = false;
            for (;;) {
                while (k < s.size() && s[k] == ' ') ++k;
                if (k + 1 < s.size() && s[k] == '/' && isalpha((unsigned char)s[k + 1]) && (k + 2 == s.size() || s[k + 2] == ' ')) {
                    char sw = (char)tolower((unsigned char)s[k + 1]);
                    k += 2;
                    if (sw == 'c' || sw == 'k') { found = true; break; }
                    continue;
                }
                break;
            }
            if (found) {
                s = s.substr(std::min(s.size(), k));
                // cmd /c "the whole command inside one more pair of quotes"
                size_t a = s.find_first_not_of(' ');
                if (a != std::string::npos && s[a] == '"' && s.back() == '"' && std::count(s.begin(), s.end(), '"') > 2) s = s.substr(a + 1, s.size() - a - 2);
                else if (a != std::string::npos) s = s.substr(a);
            } else if (base != "sh") {
                s = "sh" + s.substr(i);
            }
        }
        (void)start;
    }
    if (s.compare(0, 7, "python ") == 0 && access("/usr/bin/python", X_OK) != 0 && access("/usr/local/bin/python", X_OK) != 0) s = "python3" + s.substr(6);
    std::string out;
    for (size_t i = 0; i < s.size();) {
        bool boundary = i == 0 || strchr(" \t\"'=(<>|&;,", s[i - 1]) != nullptr;
        if (boundary && i + 2 < s.size() && isalpha((unsigned char)s[i]) && s[i + 1] == ':' && (s[i + 2] == '\\' || s[i + 2] == '/')) {
            bool quoted = i > 0 && s[i - 1] == '"';
            size_t j = i;
            while (j < s.size() && (quoted ? s[j] != '"' : !strchr(" \t\"'<>|&;", s[j]))) ++j;
            out += rwUnixPath(s.substr(i, j - i).c_str());
            i = j;
            continue;
        }
        out += s[i++];
    }
    return out;
}

BOOL CreateProcessW(const wchar_t* app, wchar_t* cmd, SECURITY_ATTRIBUTES*, SECURITY_ATTRIBUTES*, BOOL, DWORD flags, void*,
                    const wchar_t* cwd, STARTUPINFOW* si, PROCESS_INFORMATION* pi) {
    std::string command = cmd ? rwU8(cmd) : (app ? "\"" + rwU8(app) + "\"" : std::string());
    if (command.empty()) { SetLastError(ERROR_INVALID_PARAMETER); return FALSE; }
    std::string sh = rwUnixCommand(command);
    std::string dir = cwd ? rwUnixPath(cwd) : std::string();
    int in = -1, out = -1, err = -1;
    if (si && (si->dwFlags & STARTF_USESTDHANDLES)) {
        in = rwHandleFd(si->hStdInput);
        out = rwHandleFd(si->hStdOutput);
        err = rwHandleFd(si->hStdError);
    }
    bool suspended = (flags & CREATE_SUSPENDED) != 0;
    int ready[2];
    if (pipe2(ready, O_CLOEXEC) != 0) return failErrno();
    pid_t pid = fork();
    if (pid < 0) { close(ready[0]); close(ready[1]); return failErrno(); }
    if (pid == 0) {
        setpgid(0, 0);  // its own group: the whole tree can be signalled (see the job objects)
        if (!dir.empty() && chdir(dir.c_str()) != 0) {
            int e = errno;
            (void)!write(ready[1], &e, sizeof e);
            _exit(127);
        }
        if (in >= 0) dup2(in, 0);
        else if (si && (si->dwFlags & STARTF_USESTDHANDLES)) { int n = open("/dev/null", O_RDONLY); if (n >= 0) dup2(n, 0); }
        if (out >= 0) dup2(out, 1);
        if (err >= 0) dup2(err, 2);
        signal(SIGPIPE, SIG_DFL);
        if (suspended) raise(SIGSTOP);
        execl("/bin/sh", "sh", "-c", sh.c_str(), (char*)nullptr);
        int e = errno;
        (void)!write(ready[1], &e, sizeof e);
        _exit(127);
    }
    close(ready[1]);
    setpgid(pid, pid);
    int childErr = 0;
    if (!suspended) {
        ssize_t n;
        do n = read(ready[0], &childErr, sizeof childErr);
        while (n < 0 && errno == EINTR);
        if (n != (ssize_t)sizeof childErr) childErr = 0;
    }
    close(ready[0]);
    if (childErr) {
        waitpid(pid, nullptr, 0);
        errno = childErr;
        return failErrno();
    }
    Obj* p = new Obj;
    p->kind = K_PROC;
    p->pid = pid;
    p->stopped = suspended;
    Obj* t = new Obj;  // the "primary thread": only ResumeThread and CloseHandle are meaningful
    t->kind = K_PROC;
    t->pid = pid;
    t->reaped = true;  // never waits
    t->stopped = suspended;
    pi->hProcess = reg(p);
    pi->hThread = reg(t);
    pi->dwProcessId = (DWORD)pid;
    pi->dwThreadId = (DWORD)pid;
    return TRUE;
}
static void reap(Obj* o, bool block) {
    if (o->reaped || o->pid <= 0) return;
    int st = 0;
    pid_t r;
    do r = waitpid(o->pid, &st, block ? 0 : WNOHANG);
    while (r < 0 && errno == EINTR);
    if (r == o->pid) {
        o->reaped = true;
        o->exitCode = WIFEXITED(st) ? (DWORD)WEXITSTATUS(st) : WIFSIGNALED(st) ? (DWORD)(0xC0000000u | (unsigned)WTERMSIG(st)) : 1;
    } else if (r < 0 && errno == ECHILD) {
        o->reaped = true;
        if (o->exitCode == STILL_ACTIVE) o->exitCode = 0;
    }
}
BOOL TerminateProcess(HANDLE h, UINT code) {
    Obj* o = obj(h);
    if (!o || o->kind != K_PROC) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    if (o->pid == getpid()) _exit((int)code);
    if (!o->reaped) {
        kill(-o->pid, SIGKILL);
        kill(o->pid, SIGKILL);
    }
    return TRUE;
}
BOOL GetExitCodeProcess(HANDLE h, DWORD* code) {
    Obj* o = obj(h);
    if (!o || o->kind != K_PROC) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    reap(o, false);
    *code = o->reaped ? o->exitCode : STILL_ACTIVE;
    return TRUE;
}
DWORD ResumeThread(HANDLE h) {
    Obj* o = obj(h);
    if (!o) return (DWORD)-1;
    if (o->kind == K_PROC && o->stopped) {
        // the child raised SIGSTOP on itself; make sure it got there before it is continued
        for (int i = 0; i < 200; ++i) {
            int st;
            if (waitpid(o->pid, &st, WUNTRACED | WNOHANG) == o->pid && WIFSTOPPED(st)) break;
            usleep(1000);
        }
        kill(o->pid, SIGCONT);
        o->stopped = false;
        return 1;
    }
    return 0;
}
DWORD GetCurrentProcessId() { return (DWORD)getpid(); }
DWORD GetCurrentThreadId() { return (DWORD)(uintptr_t)pthread_self(); }
HANDLE GetCurrentProcess() { return (HANDLE)(intptr_t)-1; }
HANDLE GetCurrentThread() { return (HANDLE)(intptr_t)-2; }
HANDLE OpenProcess(DWORD, BOOL, DWORD) { SetLastError(ERROR_ACCESS_DENIED); return nullptr; }
BOOL QueryFullProcessImageNameW(HANDLE, DWORD, wchar_t* buf, DWORD* n) {
    std::wstring w = rwWinPath(rwExePath());
    if (w.size() + 1 > *n) return FALSE;
    wcscpy(buf, w.c_str());
    *n = (DWORD)w.size();
    return TRUE;
}
BOOL CreatePipe(HANDLE* rd, HANDLE* wr, SECURITY_ATTRIBUTES*, DWORD) {
    int fds[2];
    if (pipe2(fds, O_CLOEXEC) != 0) return failErrno();
    Obj* a = new Obj;
    a->kind = K_PIPE;
    a->fd = fds[0];
    Obj* b = new Obj;
    b->kind = K_PIPE;
    b->fd = fds[1];
    *rd = reg(a);
    *wr = reg(b);
    return TRUE;
}
BOOL PeekNamedPipe(HANDLE h, void* buf, DWORD n, DWORD* got, DWORD* avail, DWORD* left) {
    int fd = rwHandleFd(h);
    if (fd < 0) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    if (got) *got = 0;
    if (left) *left = 0;
    int bytes = 0;
    ioctl(fd, FIONREAD, &bytes);
    if (bytes <= 0) {
        struct pollfd p = {fd, POLLIN, 0};
        if (poll(&p, 1, 0) > 0 && (p.revents & (POLLHUP | POLLERR)) && !(p.revents & POLLIN)) {
            SetLastError(ERROR_BROKEN_PIPE);
            return FALSE;
        }
        bytes = 0;
    }
    if (avail) *avail = (DWORD)bytes;
    (void)buf;
    (void)n;
    return TRUE;
}
BOOL SetHandleInformation(HANDLE h, DWORD mask, DWORD flags) {
    int fd = rwHandleFd(h);
    if (fd < 0) return FALSE;
    if (mask & HANDLE_FLAG_INHERIT) {  // not inheritable = close on exec
        int f = fcntl(fd, F_GETFD);
        fcntl(fd, F_SETFD, (flags & HANDLE_FLAG_INHERIT) ? (f & ~FD_CLOEXEC) : (f | FD_CLOEXEC));
    }
    return TRUE;
}
BOOL DuplicateHandle(HANDLE, HANDLE h, HANDLE, HANDLE* out, DWORD, BOOL inherit, DWORD) {
    Obj* o = obj(h);
    if (!o || o->fd < 0) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    int fd = fcntl(o->fd, inherit ? F_DUPFD : F_DUPFD_CLOEXEC, 3);
    if (fd < 0) return failErrno();
    Obj* d = new Obj;
    d->kind = o->kind;
    d->fd = fd;
    *out = reg(d);
    return TRUE;
}
HANDLE GetStdHandle(DWORD which) {
    static HANDLE h[3];
    int i = which == STD_INPUT_HANDLE ? 0 : which == STD_OUTPUT_HANDLE ? 1 : 2;
    if (!h[i]) {
        Obj* o = new Obj;
        o->kind = K_FILE;
        o->fd = i;
        h[i] = reg(o);
    }
    return h[i];
}

// ---- threads, events, mutexes
namespace {
struct ThreadStart {
    LPTHREAD_START_ROUTINE fn;
    void* arg;
    Obj* o;
};
void* threadMain(void* p) {
    ThreadStart* ts = (ThreadStart*)p;
    DWORD r = ts->fn(ts->arg);
    {
        std::lock_guard<std::mutex> lk(ts->o->mx);
        ts->o->exitCode = r;
        ts->o->signaled = true;
    }
    ts->o->cv.notify_all();
    delete ts;
    return nullptr;
}
}  // namespace
HANDLE CreateThread(SECURITY_ATTRIBUTES*, size_t, LPTHREAD_START_ROUTINE fn, void* arg, DWORD, DWORD* tid) {
    Obj* o = new Obj;
    o->kind = K_THREAD;
    ThreadStart* ts = new ThreadStart{fn, arg, o};
    HANDLE h = reg(o);
    if (pthread_create(&o->th, nullptr, threadMain, ts) != 0) {
        delete ts;
        CloseHandle(h);
        return nullptr;
    }
    pthread_detach(o->th);
    o->haveThread = true;
    if (tid) *tid = (DWORD)(uintptr_t)o->th;
    return h;
}
HANDLE CreateEventW(SECURITY_ATTRIBUTES*, BOOL manual, BOOL initial, const wchar_t*) {
    Obj* o = new Obj;
    o->kind = K_EVENT;
    o->manual = manual;
    o->signaled = initial;
    return reg(o);
}
BOOL SetEvent(HANDLE h) {
    Obj* o = obj(h);
    if (!o || o->kind != K_EVENT) return FALSE;
    {
        std::lock_guard<std::mutex> lk(o->mx);
        o->signaled = true;
    }
    o->cv.notify_all();
    return TRUE;
}
BOOL ResetEvent(HANDLE h) {
    Obj* o = obj(h);
    if (!o || o->kind != K_EVENT) return FALSE;
    std::lock_guard<std::mutex> lk(o->mx);
    o->signaled = false;
    return TRUE;
}
HANDLE CreateMutexW(SECURITY_ATTRIBUTES*, BOOL owned, const wchar_t*) {
    Obj* o = new Obj;
    o->kind = K_MUTEX;
    o->signaled = !owned;
    SetLastError(0);
    return reg(o);
}
BOOL ReleaseMutex(HANDLE h) {
    Obj* o = obj(h);
    if (!o || o->kind != K_MUTEX) return FALSE;
    {
        std::lock_guard<std::mutex> lk(o->mx);
        o->signaled = true;
    }
    o->cv.notify_one();
    return TRUE;
}
DWORD WaitForSingleObject(HANDLE h, DWORD ms) {
    Obj* o = obj(h);
    if (!o) { SetLastError(ERROR_INVALID_HANDLE); return WAIT_FAILED; }
    if (o->kind == K_PROC) {
        if (ms == INFINITE) {
            reap(o, true);
            return WAIT_OBJECT_0;
        }
        ULONGLONG until = GetTickCount64() + ms;
        for (;;) {
            reap(o, false);
            if (o->reaped) return WAIT_OBJECT_0;
            if (GetTickCount64() >= until) return WAIT_TIMEOUT;
            usleep(2000);
        }
    }
    if (o->kind == K_THREAD || o->kind == K_EVENT || o->kind == K_MUTEX) {
        std::unique_lock<std::mutex> lk(o->mx);
        auto ready = [o] { return o->signaled; };
        if (ms == INFINITE) o->cv.wait(lk, ready);
        else if (!o->cv.wait_for(lk, std::chrono::milliseconds(ms), ready)) return WAIT_TIMEOUT;
        if (o->kind == K_MUTEX || (o->kind == K_EVENT && !o->manual)) o->signaled = false;
        return WAIT_OBJECT_0;
    }
    if (o->kind == K_FILE || o->kind == K_PIPE) {
        struct pollfd p = {o->fd, POLLIN, 0};
        int r = poll(&p, 1, ms == INFINITE ? -1 : (int)ms);
        return r > 0 ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
    }
    return WAIT_FAILED;
}
DWORD WaitForMultipleObjects(DWORD n, const HANDLE* h, BOOL all, DWORD ms) {
    ULONGLONG until = ms == INFINITE ? ~0ULL : GetTickCount64() + ms;
    for (;;) {
        DWORD ready = 0;
        for (DWORD i = 0; i < n; ++i)
            if (WaitForSingleObject(h[i], 0) == WAIT_OBJECT_0) {
                if (!all) return WAIT_OBJECT_0 + i;
                ++ready;
            }
        if (all && ready == n) return WAIT_OBJECT_0;
        if (GetTickCount64() >= until) return WAIT_TIMEOUT;
        usleep(2000);
    }
}
void InitializeCriticalSection(CRITICAL_SECTION* cs) { cs->impl = new std::recursive_mutex; }
void DeleteCriticalSection(CRITICAL_SECTION* cs) {
    delete (std::recursive_mutex*)cs->impl;
    cs->impl = nullptr;
}
void EnterCriticalSection(CRITICAL_SECTION* cs) { ((std::recursive_mutex*)cs->impl)->lock(); }
void LeaveCriticalSection(CRITICAL_SECTION* cs) { ((std::recursive_mutex*)cs->impl)->unlock(); }
LONG InterlockedExchange(volatile LONG* t, LONG v) { return __atomic_exchange_n(t, v, __ATOMIC_SEQ_CST); }
LONG InterlockedIncrement(volatile LONG* t) { return __atomic_add_fetch(t, 1, __ATOMIC_SEQ_CST); }
LONG InterlockedDecrement(volatile LONG* t) { return __atomic_sub_fetch(t, 1, __ATOMIC_SEQ_CST); }

// ---- job objects
HANDLE CreateJobObjectW(SECURITY_ATTRIBUTES*, const wchar_t*) {
    Obj* o = new Obj;
    o->kind = K_JOB;
    return reg(o);
}
BOOL SetInformationJobObject(HANDLE job, int cls, void* info, DWORD) {
    Obj* o = obj(job);
    if (!o || o->kind != K_JOB) return FALSE;
    if (cls == JobObjectExtendedLimitInformation)
        o->killOnClose = (((JOBOBJECT_EXTENDED_LIMIT_INFORMATION*)info)->BasicLimitInformation.LimitFlags & JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE) != 0;
    return TRUE;
}
BOOL AssignProcessToJobObject(HANDLE job, HANDLE process) {
    Obj* o = obj(job);
    Obj* p = obj(process);
    if (!o || o->kind != K_JOB || !p || p->kind != K_PROC) return FALSE;
    o->members.push_back(p->pid);
    return TRUE;
}
BOOL TerminateJobObject(HANDLE job, UINT) {
    Obj* o = obj(job);
    if (!o || o->kind != K_JOB) return FALSE;
    for (pid_t pid : o->members) kill(-pid, SIGKILL);
    return TRUE;
}

BOOL CloseHandle(HANDLE h) {
    Obj* o = obj(h);
    if (!o) { SetLastError(ERROR_INVALID_HANDLE); return FALSE; }
    {
        std::lock_guard<std::mutex> lk(gObjMx);
        gObjs.erase(o);
    }
    switch (o->kind) {
        case K_FILE: case K_PIPE:
            if (o->fd > 2) close(o->fd);
            break;
        case K_PROC:
            reap(o, false);  // a child that already ended does not stay a zombie
            if (!o->reaped && o->pid > 0) {
                pid_t pid = o->pid;
                std::thread([pid] { int st; while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {} }).detach();
            }
            break;
        case K_FIND: delete o->find; break;
        case K_JOB:
            if (o->killOnClose)
                for (pid_t pid : o->members) kill(-pid, SIGKILL);
            break;
        case K_THREAD:
            if (!o->signaled) return TRUE;  // still running: its entry code holds the object (a small leak, as a detached thread)
            break;
        default: break;
    }
    delete o;
    return TRUE;
}

// ================================================================== the shell
static bool spawnDetached(const std::vector<std::string>& argv, const std::string& dir) {
    pid_t pid = fork();
    if (pid < 0) return false;
    if (pid == 0) {
        setsid();
        if (fork() != 0) _exit(0);  // the grandchild belongs to init: nothing to reap
        if (!dir.empty() && chdir(dir.c_str()) != 0) {}
        int n = open("/dev/null", O_RDWR);
        if (n >= 0) { dup2(n, 0); dup2(n, 1); dup2(n, 2); }
        std::vector<char*> av;
        for (const std::string& a : argv) av.push_back((char*)a.c_str());
        av.push_back(nullptr);
        execvp(av[0], av.data());
        _exit(127);
    }
    int st;
    while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
    return true;
}
static bool onPath(const char* prog) {
    const char* pv = getenv("PATH");
    std::string all = pv ? pv : "/usr/bin:/bin";
    for (size_t i = 0; i <= all.size();) {
        size_t j = all.find(':', i);
        if (j == std::string::npos) j = all.size();
        if (access((all.substr(i, j - i) + "/" + prog).c_str(), X_OK) == 0) return true;
        i = j + 1;
    }
    return false;
}
// split a Windows parameter string into arguments ("quoted parts" stay together), paths translated
static std::vector<std::string> splitArgs(const std::string& s) {
    std::vector<std::string> out;
    std::string cur;
    bool inQ = false, any = false;
    for (char c : s) {
        if (c == '"') { inQ = !inQ; any = true; continue; }
        if ((c == ' ' || c == '\t') && !inQ) {
            if (any || !cur.empty()) out.push_back(cur);
            cur.clear();
            any = false;
            continue;
        }
        cur += c;
    }
    if (any || !cur.empty()) out.push_back(cur);
    for (std::string& a : out)
        if (a.size() > 2 && isalpha((unsigned char)a[0]) && a[1] == ':' && (a[2] == '\\' || a[2] == '/')) a = rwUnixPath(a.c_str());
    return out;
}
HINSTANCE ShellExecuteW(HWND, const wchar_t* verb, const wchar_t* file, const wchar_t* params, const wchar_t* dir, int) {
    if (!file || !*file) return (HINSTANCE)(uintptr_t)2;
    std::string f = rwU8(file), v = verb ? rwU8(verb) : "open";
    std::string d = dir && *dir ? rwUnixPath(dir) : std::string();
    bool url = f.find("://") != std::string::npos || !strncasecmp(f.c_str(), "mailto:", 7);
    std::vector<std::string> argv;
    if (!url) {
        std::string u = rwUnixPath(f.c_str());
        struct stat st;
        bool exists = stat(u.c_str(), &st) == 0;
        if (!exists && f.find_first_of("\\/") == std::string::npos) {  // a program by name: "notepad.exe", "gcc"
            std::string prog = f;
            if (prog.size() > 4 && !strcasecmp(prog.c_str() + prog.size() - 4, ".exe")) prog.resize(prog.size() - 4);
            if (!onPath(prog.c_str())) return (HINSTANCE)(uintptr_t)2;
            argv.push_back(prog);
        } else if (!exists) {
            return (HINSTANCE)(uintptr_t)2;
        } else if (!S_ISDIR(st.st_mode) && (st.st_mode & S_IXUSR) && v != "edit" && v != "print" && v != "explore") {
            argv.push_back(u);  // a program
        } else {
            f = u;
        }
        if (!argv.empty() && params)
            for (const std::string& a : splitArgs(rwU8(params))) argv.push_back(a);
    }
    if (argv.empty()) {
        if (!onPath("xdg-open")) return (HINSTANCE)(uintptr_t)31;  // SE_ERR_NOASSOC
        argv = {"xdg-open", f};
    }
    return spawnDetached(argv, d) ? (HINSTANCE)(uintptr_t)42 : (HINSTANCE)(uintptr_t)2;
}
BOOL ShellExecuteExW(SHELLEXECUTEINFOW* info) {
    info->hProcess = nullptr;
    // with SEE_MASK_NOCLOSEPROCESS the caller waits for the program: start it as a child it can wait on
    if ((info->fMask & SEE_MASK_NOCLOSEPROCESS) && info->lpFile) {
        std::wstring cmd = L"\"" + std::wstring(info->lpFile) + L"\"";
        if (info->lpParameters && *info->lpParameters) cmd += L" " + std::wstring(info->lpParameters);
        STARTUPINFOW si = {};
        PROCESS_INFORMATION pi = {};
        std::string u = rwUnixPath(info->lpFile);
        struct stat st;
        if (stat(u.c_str(), &st) == 0 && !S_ISDIR(st.st_mode) && !(st.st_mode & S_IXUSR)) cmd = L"xdg-open " + cmd;  // a document
        if (!CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, FALSE, 0, nullptr, info->lpDirectory, &si, &pi)) {
            info->hInstApp = (HINSTANCE)(uintptr_t)2;
            return FALSE;
        }
        CloseHandle(pi.hThread);
        info->hProcess = pi.hProcess;
        info->hInstApp = (HINSTANCE)(uintptr_t)42;
        return TRUE;
    }
    info->hInstApp = ShellExecuteW(info->hwnd, info->lpVerb, info->lpFile, info->lpParameters, info->lpDirectory, info->nShow);
    return (uintptr_t)info->hInstApp > 32;
}

// the freedesktop.org trash: files/ holds the items, info/ where they came from and when
static bool toTrash(const std::string& path) {
    namespace fs = std::filesystem;
    std::string base = xdgDir("XDG_DATA_HOME", ".local/share") + "/Trash";
    mkdirs(base + "/files");
    mkdirs(base + "/info");
    std::string name = path.substr(path.find_last_of('/') + 1), cand = name;
    struct stat st;
    for (int i = 2; lstat((base + "/files/" + cand).c_str(), &st) == 0 || lstat((base + "/info/" + cand + ".trashinfo").c_str(), &st) == 0; ++i)
        cand = name + "." + std::to_string(i);
    char abs[4096];
    std::string full = realpath(path.c_str(), abs) ? abs : path;
    std::string enc;
    for (unsigned char c : full) {
        if (isalnum(c) || strchr("/-_.~", c)) enc += (char)c;
        else { char b[4]; snprintf(b, sizeof b, "%%%02X", c); enc += b; }
    }
    time_t now = time(nullptr);
    struct tm tm;
    localtime_r(&now, &tm);
    char when[32];
    strftime(when, sizeof when, "%Y-%m-%dT%H:%M:%S", &tm);
    std::string infoPath = base + "/info/" + cand + ".trashinfo";
    FILE* f = fopen(infoPath.c_str(), "w");
    if (!f) return false;
    fprintf(f, "[Trash Info]\nPath=%s\nDeletionDate=%s\n", enc.c_str(), when);
    fclose(f);
    std::error_code ec;
    fs::rename(path, base + "/files/" + cand, ec);
    if (ec) {  // another filesystem: the trash there would be .Trash-uid; simply not offered
        unlink(infoPath.c_str());
        return false;
    }
    return true;
}
static std::vector<std::wstring> multiSz(const wchar_t* p) {
    std::vector<std::wstring> out;
    while (p && *p) {
        out.push_back(p);
        p += wcslen(p) + 1;
    }
    return out;
}
int SHFileOperationW(SHFILEOPSTRUCTW* op) {
    namespace fs = std::filesystem;
    op->fAnyOperationsAborted = FALSE;
    std::vector<std::wstring> from = multiSz(op->pFrom), to = multiSz(op->pTo);
    std::error_code ec;
    int rc = 0;
    for (size_t i = 0; i < from.size(); ++i) {
        // a wildcard in the last part names several items
        std::vector<std::string> items;
        if (from[i].find_first_of(L"*?") != std::wstring::npos) {
            WIN32_FIND_DATAW fd;
            std::wstring dir = from[i].substr(0, from[i].find_last_of(L"\\/") + 1);
            HANDLE h = FindFirstFileW(from[i].c_str(), &fd);
            if (h != INVALID_HANDLE_VALUE) {
                do
                    if (wcscmp(fd.cFileName, L".") && wcscmp(fd.cFileName, L"..")) items.push_back(rwUnixPath(dir + fd.cFileName));
                while (FindNextFileW(h, &fd));
                FindClose(h);
            }
        } else items.push_back(rwUnixPath(from[i]));
        for (const std::string& src : items) {
            struct stat st;
            if (lstat(src.c_str(), &st) != 0) { rc = ERROR_FILE_NOT_FOUND; continue; }
            if (op->wFunc == FO_DELETE) {
                if ((op->fFlags & FOF_ALLOWUNDO) && toTrash(src)) continue;
                fs::remove_all(src, ec);
                if (ec) rc = ERROR_ACCESS_DENIED;
                continue;
            }
            if (to.empty()) { rc = ERROR_INVALID_PARAMETER; continue; }
            std::string dst = rwUnixPath((op->fFlags & FOF_MULTIDESTFILES) && i < to.size() ? to[i] : to[0]);
            struct stat ds;
            bool dstIsDir = stat(dst.c_str(), &ds) == 0 && S_ISDIR(ds.st_mode);
            if (dstIsDir && op->wFunc != FO_RENAME) dst += "/" + src.substr(src.find_last_of('/') + 1);
            if ((op->fFlags & FOF_RENAMEONCOLLISION) && lstat(dst.c_str(), &ds) == 0) {
                std::string stem = dst, ext;
                size_t dot = dst.find_last_of('.'), slash = dst.find_last_of('/');
                if (dot != std::string::npos && dot > slash + 1) { stem = dst.substr(0, dot); ext = dst.substr(dot); }
                for (int k = 2; lstat(dst.c_str(), &ds) == 0; ++k) dst = stem + " (" + std::to_string(k) + ")" + ext;
            }
            mkdirs(dst.substr(0, dst.rfind('/')));
            if (op->wFunc == FO_COPY) {
                fs::copy(src, dst, fs::copy_options::recursive | fs::copy_options::overwrite_existing | fs::copy_options::copy_symlinks, ec);
            } else {
                fs::rename(src, dst, ec);
                if (ec) {
                    ec.clear();
                    fs::copy(src, dst, fs::copy_options::recursive | fs::copy_options::overwrite_existing | fs::copy_options::copy_symlinks, ec);
                    if (!ec) fs::remove_all(src, ec);
                }
            }
            if (ec) rc = ERROR_ACCESS_DENIED;
        }
    }
    return rc;
}
HRESULT SHQueryRecycleBinW(const wchar_t*, SHQUERYRBINFO* info) {
    namespace fs = std::filesystem;
    info->i64Size = info->i64NumItems = 0;
    std::error_code ec;
    std::string dir = xdgDir("XDG_DATA_HOME", ".local/share") + "/Trash/files";
    for (auto it = fs::directory_iterator(dir, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) {
        ++info->i64NumItems;
        std::error_code e2;
        if (it->is_regular_file(e2)) info->i64Size += (LONGLONG)it->file_size(e2);
    }
    return S_OK;
}
HRESULT SHEmptyRecycleBinW(HWND, const wchar_t*, DWORD) {
    namespace fs = std::filesystem;
    std::error_code ec;
    std::string base = xdgDir("XDG_DATA_HOME", ".local/share") + "/Trash";
    for (const char* sub : {"/files", "/info"}) {
        std::vector<fs::path> all;
        for (auto it = fs::directory_iterator(base + sub, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) all.push_back(it->path());
        for (auto& p : all) fs::remove_all(p, ec);
    }
    return S_OK;
}

// ================================================================== the data compiled into the Windows .exe
extern "C" {
extern const unsigned char rw_res2_start[], rw_res2_end[];  // thesaurus.bin, see linux/res.S
}
HRSRC FindResourceW(HMODULE, const wchar_t* name, const wchar_t* type) {
    if ((uintptr_t)type == 10 && (uintptr_t)name == 2 && (uintptr_t)rw_res2_end > (uintptr_t)rw_res2_start) return (HRSRC)(uintptr_t)2;
    return nullptr;
}
HRSRC FindResourceA(HMODULE m, const char* name, const char* type) { return FindResourceW(m, (const wchar_t*)name, (const wchar_t*)type); }
HGLOBAL LoadResource(HMODULE, HRSRC r) { return (uintptr_t)r == 2 ? (HGLOBAL)rw_res2_start : nullptr; }
void* LockResource(HGLOBAL h) { return h; }
DWORD SizeofResource(HMODULE, HRSRC r) { return (uintptr_t)r == 2 ? (DWORD)(rw_res2_end - rw_res2_start) : 0; }

// ================================================================== printing
static std::string defaultPrinter() {
    std::string name;
    if (FILE* f = popen("lpstat -d 2>/dev/null", "r")) {
        char line[512];
        while (fgets(line, sizeof line, f)) {
            const char* colon = strrchr(line, ':');  // "system default destination: NAME"
            if (colon && strstr(line, "destination")) {
                name = colon + 1;
                while (!name.empty() && (name.back() == '\n' || name.back() == ' ')) name.pop_back();
                while (!name.empty() && name[0] == ' ') name.erase(0, 1);
            }
        }
        pclose(f);
    }
    return name;
}
bool rwPrintPdf(const wchar_t* pdfPath, int from, int to, std::wstring& err) {
    std::string pdf = rwUnixPath(pdfPath);
    std::string printer = onPath("lp") ? defaultPrinter() : std::string();
    if (!printer.empty()) {
        std::vector<std::string> argv = {"lp", "-d", printer, "-t", "RetroWrite"};
        if (from > 0) {
            argv.push_back("-P");
            argv.push_back(std::to_string(from) + "-" + std::to_string(to > 0 ? to : from));
        }
        argv.push_back(pdf);
        if (spawnDetached(argv, "")) return true;
        err = L"The printer did not take the document";
        return false;
    }
    if (onPath("xdg-open") && spawnDetached({"xdg-open", pdf}, "")) return true;  // print it from the viewer
    err = L"No printer is set up; the pages are in " + rwWinPath(pdf);
    return false;
}
