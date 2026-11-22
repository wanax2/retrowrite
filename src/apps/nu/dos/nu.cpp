// nu.cpp - The Norton Utilities 5.0 (Peter Norton Computing, 1990), as NORTON.EXE showed it: a
// menu of the utilities on the left, what the highlighted one does on the right. Each one works on
// this computer, the safe way:
//
//   Disk Doctor      a read-only check of a drive: volume, boot record (when Windows lets us read
//                    it), allocation, the whole directory structure, and on request a surface test
//                    that reads every file
//   UnErase          the Recycle Bin: what was deleted, from where and when; U brings a file back
//   Speed Disk       the drive map, and how fragmented the files under a folder are (NTFS keeps
//                    itself in order: O opens Windows' Optimize Drives)
//   Disk Editor      a file in hex and ASCII; type over bytes, Ctrl+W writes them back
//   File Attributes  Archive / Read-only / System / Hidden of the files in a folder
//   File Find        files by name (wildcards) and by text they contain, in a folder and below
//   NCD              Norton Change Directory: the tree drawn sideways, speed search, Enter changes
//                    to the directory
//   System Info      system summary, the Computing Index (this machine against an IBM PC/XT),
//                    disks, memory
//
// Long jobs (File Find, NCD's scan, Disk Doctor) run a slice at a time between screen updates, so
// keys still work and Esc stops them.
#include <windows.h>
#include <shellapi.h>
#include <shlobj.h>
#include <winioctl.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <deque>
#include "look.h"

using namespace look;

namespace {

std::u32string U8(const std::string& s) { return fromUtf8(s); }
std::string W8(const std::wstring& s) { return wToUtf8(s); }
std::string commas(unsigned long long v) {
    std::string s = std::to_string(v);
    for (int i = (int)s.size() - 3; i > 0; i -= 3) s.insert(i, ",");
    return s;
}
std::string padR(std::string s, int w) {
    if (w <= 0) return "";
    if ((int)s.size() > w) s.resize(w);
    return s + std::string(w - s.size(), ' ');
}
std::string padL(std::string s, int w) {
    if ((int)s.size() >= w) return s;
    return std::string(w - s.size(), ' ') + s;
}
std::u32string padRU(std::u32string s, int w) {
    if (w <= 0) return U"";
    if ((int)s.size() > w) s.resize(w);
    return s + std::u32string(w - s.size(), U' ');
}
std::string bytesText(unsigned long long b) {
    char buf[64];
    if (b >= (1ull << 40)) snprintf(buf, sizeof buf, "%.1f TB", b / (double)(1ull << 40));
    else if (b >= (1ull << 30)) snprintf(buf, sizeof buf, "%.1f GB", b / (double)(1ull << 30));
    else if (b >= (1ull << 20)) snprintf(buf, sizeof buf, "%.1f MB", b / (double)(1ull << 20));
    else if (b >= 1024) snprintf(buf, sizeof buf, "%.1f KB", b / 1024.0);
    else snprintf(buf, sizeof buf, "%llu bytes", b);
    return buf;
}
// DOS style date and time: 10-20-26  1:26p
std::string dosDate(const FILETIME& ft) {
    FILETIME lt;
    SYSTEMTIME st;
    if (!FileTimeToLocalFileTime(&ft, &lt) || !FileTimeToSystemTime(&lt, &st)) return "";
    char buf[32];
    int h = st.wHour % 12;
    snprintf(buf, sizeof buf, "%2d-%02d-%02d %2d:%02d%c", st.wMonth, st.wDay, st.wYear % 100, h ? h : 12, st.wMinute,
             st.wHour < 12 ? 'a' : 'p');
    return buf;
}
std::wstring upW(std::wstring s) {
    for (auto& c : s) c = (wchar_t)towupper(c);
    return s;
}
std::wstring joinPath(const std::wstring& dir, const std::wstring& name) {
    if (dir.empty()) return name;
    return dir.back() == L'\\' ? dir + name : dir + L"\\" + name;
}
std::wstring parentOf(const std::wstring& p) {
    size_t i = p.find_last_of(L'\\');
    if (i == std::wstring::npos) return p;
    if (i <= 2) return p.substr(0, 3);   // C:\ stays
    return p.substr(0, i);
}
std::wstring driveOf(const std::wstring& p) {
    if (p.size() >= 2 && p[1] == L':') return std::wstring(1, (wchar_t)towupper(p[0])) + L":\\";
    return L"C:\\";
}
// *.TXT, A*.*, *.* - DOS wildcards, any case; several separated by spaces, ; or ,
bool wild(const std::wstring& name, const std::wstring& pat) {
    std::wstring n = upW(name), p = upW(pat);
    if (p == L"*.*" || p == L"*") return true;
    std::function<bool(size_t, size_t)> m = [&](size_t i, size_t j) -> bool {
        if (j == p.size()) return i == n.size();
        if (p[j] == L'*') return m(i, j + 1) || (i < n.size() && m(i + 1, j));
        if (p[j] == L'.' && i == n.size() && j + 1 < p.size() && p[j + 1] == L'*') return m(i, j + 2);
        if (i < n.size() && (p[j] == L'?' || p[j] == n[i])) return m(i + 1, j + 1);
        return false;
    };
    return m(0, 0);
}
bool wildList(const std::wstring& name, const std::wstring& pats) {
    std::wstring cur;
    bool any = false;
    for (size_t i = 0; i <= pats.size(); ++i) {
        if (i == pats.size() || pats[i] == L' ' || pats[i] == L';' || pats[i] == L',') {
            if (!cur.empty()) {
                any = true;
                if (wild(name, cur)) return true;
            }
            cur.clear();
        } else cur += pats[i];
    }
    return !any;
}
bool isDots(const wchar_t* n) { return n[0] == L'.' && (n[1] == 0 || (n[1] == L'.' && n[2] == 0)); }
std::string regString(HKEY root, const wchar_t* key, const wchar_t* value) {
    wchar_t buf[512];
    DWORD sz = sizeof buf, type = 0;
    HKEY h;
    if (RegOpenKeyExW(root, key, 0, KEY_READ, &h) != ERROR_SUCCESS) return "";
    std::string r;
    if (RegQueryValueExW(h, value, nullptr, &type, (BYTE*)buf, &sz) == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ)) {
        buf[std::min<DWORD>(sz / 2, 511)] = 0;
        r = W8(buf);
        while (!r.empty() && (r.back() == ' ' || r.back() == 0)) r.pop_back();
        size_t i = 0;
        while (i < r.size() && r[i] == ' ') ++i;
        r = r.substr(i);
    }
    RegCloseKey(h);
    return r;
}
#ifndef RW_LINUX
std::wstring strretText(STRRET& s, PCUITEMID_CHILD pidl) {
    std::wstring r;
    switch (s.uType) {
        case STRRET_WSTR:
            if (s.pOleStr) {
                r = s.pOleStr;
                CoTaskMemFree(s.pOleStr);
            }
            break;
        case STRRET_CSTR: r = toW(fromUtf8(s.cStr)); break;
        case STRRET_OFFSET: r = toW(fromUtf8((const char*)pidl + s.uOffset)); break;
    }
    return r;
}
#endif

// a one-line text field for the dialogs
struct Field {
    std::u32string text;
    int cur = 0;
    bool fresh = true;   // the first typed character replaces the text
    void set(const std::u32string& t) {
        text = t;
        cur = (int)t.size();
        fresh = true;
    }
    bool key(const Key& k) {
        switch (k.vk) {
            case VK_LEFT: fresh = false; if (cur > 0) --cur; return true;
            case VK_RIGHT: fresh = false; if (cur < (int)text.size()) ++cur; return true;
            case VK_HOME: fresh = false; cur = 0; return true;
            case VK_END: fresh = false; cur = (int)text.size(); return true;
            case VK_DELETE:
                fresh = false;
                if (cur < (int)text.size()) text.erase(cur, 1);
                return true;
        }
        return false;
    }
    void ch(char32_t c) {
        if (c == 8) {
            if (fresh) {
                text.clear();
                cur = 0;
            } else if (cur > 0) text.erase(--cur, 1);
            fresh = false;
            return;
        }
        if (c < 32) return;
        if (fresh) {
            text.clear();
            cur = 0;
            fresh = false;
        }
        text.insert(text.begin() + cur++, c);
    }
};

// ------------------------------------------------------------------ the utilities, as listed
enum Util { U_NDD, U_UNERASE, U_SPEEDISK, U_DISKEDIT, U_FA, U_FILEFIND, U_NCD, U_SI, U_COUNT };
struct UtilInfo {
    const char* name;
    const char* topic;
    const char* cmd;        // the DOS command line
    const char* text;       // the description
};
const UtilInfo kUtils[U_COUNT] = {
    {"Disk Doctor", "RECOVERY", "NDD [d:] [/SURFACE]",
     "Diagnoses a disk: the volume, the boot record, how the space is allocated and every directory on it. "
     "On request a surface test reads every file to make sure all of it can still be read. "
     "Under Windows it only looks: nothing on the disk is changed."},
    {"UnErase", "RECOVERY", "UNERASE [filespec]",
     "Recovers erased files. Lists the files in the Recycle Bin with where they came from and when they "
     "were erased; U puts the highlighted file back where it was."},
    {"Speed Disk", "SPEED", "SPEEDISK [d:]",
     "Shows how the files are laid out on a disk, and which files under a folder are fragmented "
     "(stored in more than one piece). Windows optimizes its drives on a schedule; O opens its "
     "Optimize Drives."},
    {"Disk Editor", "TOOLS", "DISKEDIT [filename]",
     "Shows a file byte by byte, in hex and as characters. Type over the bytes in either column; "
     "Ctrl+W writes the changes back. Ctrl+S searches, Ctrl+G goes to an offset."},
    {"File Attributes", "TOOLS", "FA [filespec] [/A] [/HID] [/R] [/SYS]",
     "Lists the files in a directory with their Archive, Read-only, System and Hidden attributes, "
     "and turns each of them on or off."},
    {"File Find", "TOOLS", "FILEFIND [filespec] [search text]",
     "Finds files by name - wildcards like *.TXT, several separated by spaces - and, if you like, by "
     "text they contain, in a directory and all the directories below it."},
    {"NCD", "TOOLS", "NCD [directory]",
     "Norton Change Directory: draws the tree of directories on a disk. Type the first letters of a "
     "name to go to it (speed search); Enter makes it the current directory. F6 renames, F7 makes a "
     "directory, F8 removes an empty one."},
    {"System Info", "TOOLS", "SI",
     "Reports on this computer: the processor, Windows, video, disks and memory, and the Computing "
     "Index - how much faster this computer computes than the original IBM PC/XT."},
};

// a job that runs in slices between screen updates
struct Budget {
    std::chrono::steady_clock::time_point end;
    explicit Budget(int ms) : end(std::chrono::steady_clock::now() + std::chrono::milliseconds(ms)) {}
    bool left() const { return std::chrono::steady_clock::now() < end; }
};

// ------------------------------------------------------------------ System Info
struct SysInfo {
    std::vector<std::pair<std::string, std::string>> summary;   // label, value
    struct Disk {
        std::string letter, type, fs, label;
        unsigned long long total = 0, free = 0;
        DWORD cluster = 0;
    };
    std::vector<Disk> disks;
    MEMORYSTATUSEX mem{};
    double ci = 0;            // Computing Index, PC/XT = 1
    bool measured = false;
};
std::string windowsVersion() {
    typedef LONG(WINAPI * RtlGetVersionFn)(OSVERSIONINFOEXW*);
    OSVERSIONINFOEXW v{};
    v.dwOSVersionInfoSize = sizeof v;
    if (auto f = (RtlGetVersionFn)(void*)GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion")) f(&v);
    std::string name = regString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"ProductName");
    if (v.dwMajorVersion == 10 && v.dwBuildNumber >= 22000 && name.find("Windows 10") == 0) name.replace(8, 2, "11");
    if (name.empty()) name = "Windows " + std::to_string(v.dwMajorVersion) + "." + std::to_string(v.dwMinorVersion);
    std::string disp = regString(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"DisplayVersion");
    return name + (disp.empty() ? "" : " " + disp) + " (build " + std::to_string(v.dwBuildNumber) + ")";
}
std::string driveTypeName(UINT t) {
    switch (t) {
        case DRIVE_REMOVABLE: return "Removable";
        case DRIVE_FIXED: return "Hard disk";
        case DRIVE_REMOTE: return "Network";
        case DRIVE_CDROM: return "CD-ROM";
        case DRIVE_RAMDISK: return "RAM disk";
    }
    return "Unknown";
}
void readDisks(SysInfo& si) {
    si.disks.clear();
    DWORD mask = GetLogicalDrives();
    for (int i = 0; i < 26; ++i) {
        if (!(mask & (1u << i))) continue;
        SysInfo::Disk d;
        wchar_t root[4] = {(wchar_t)(L'A' + i), L':', L'\\', 0};
        d.letter = std::string(1, (char)('A' + i)) + ":";
        UINT t = GetDriveTypeW(root);
        d.type = driveTypeName(t);
        if (t == DRIVE_REMOVABLE || t == DRIVE_CDROM || t == DRIVE_NO_ROOT_DIR) {
            // don't spin up an empty drive
            UINT old = SetErrorMode(SEM_FAILCRITICALERRORS);
            ULARGE_INTEGER a, tot, fr;
            if (GetDiskFreeSpaceExW(root, &a, &tot, &fr)) d.total = tot.QuadPart, d.free = fr.QuadPart;
            SetErrorMode(old);
        } else {
            ULARGE_INTEGER a, tot, fr;
            if (GetDiskFreeSpaceExW(root, &a, &tot, &fr)) d.total = tot.QuadPart, d.free = fr.QuadPart;
        }
        wchar_t label[MAX_PATH + 1] = {0}, fs[MAX_PATH + 1] = {0};
        UINT old = SetErrorMode(SEM_FAILCRITICALERRORS);
        if (GetVolumeInformationW(root, label, MAX_PATH, nullptr, nullptr, nullptr, fs, MAX_PATH)) d.label = W8(label), d.fs = W8(fs);
        DWORD spc = 0, bps = 0, fc = 0, tc = 0;
        if (GetDiskFreeSpaceW(root, &spc, &bps, &fc, &tc)) d.cluster = spc * bps;
        SetErrorMode(old);
        si.disks.push_back(d);
    }
}
void gatherSysInfo(SysInfo& si) {
    si.summary.clear();
    auto add = [&](const std::string& a, const std::string& b) { si.summary.push_back({a, b}); };
    wchar_t cn[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD n = MAX_COMPUTERNAME_LENGTH + 1;
    add("Computer Name", GetComputerNameW(cn, &n) ? W8(cn) : "(unknown)");
    add("Operating System", windowsVersion());
    std::string bv = regString(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\BIOS", L"BIOSVendor");
    std::string bd = regString(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\BIOS", L"BIOSReleaseDate");
    std::string sm = regString(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\BIOS", L"SystemManufacturer");
    std::string sp = regString(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\BIOS", L"SystemProductName");
    if (!sm.empty() || !sp.empty()) add("Computer", sm + (sm.empty() || sp.empty() ? "" : " ") + sp);
    add("Built-in BIOS", bv.empty() ? "(not reported)" : bv + (bd.empty() ? "" : ", " + bd));
    std::string cpu = regString(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString");
    SYSTEM_INFO sys;
    GetNativeSystemInfo(&sys);
    add("Main Processor", cpu.empty() ? "(not reported)" : cpu);
    add("Processors", std::to_string(sys.dwNumberOfProcessors) + " logical, " +
                          (sys.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_AMD64 ? "x64" :
                           sys.wProcessorArchitecture == PROCESSOR_ARCHITECTURE_ARM64 ? "ARM64" : "x86"));
    DISPLAY_DEVICEW dd{};
    dd.cb = sizeof dd;
    std::string vid;
    for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &dd, 0); ++i)
        if (dd.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) {
            vid = W8(dd.DeviceString);
            break;
        }
    add("Video Display Adapter", (vid.empty() ? std::string("VGA compatible") : vid) + ", " +
                                     std::to_string(GetSystemMetrics(SM_CXSCREEN)) + " x " + std::to_string(GetSystemMetrics(SM_CYSCREEN)));
    add("Mouse", GetSystemMetrics(SM_MOUSEPRESENT) ? std::to_string(GetSystemMetrics(SM_CMOUSEBUTTONS)) + " buttons" : "None");
    int kt = GetKeyboardType(0);
    add("Keyboard", kt == 4 ? "Enhanced 101/102-key" : kt == 7 ? "Japanese" : "Type " + std::to_string(kt));
    readDisks(si);
    std::string dl;
    for (auto& d : si.disks) dl += (dl.empty() ? "" : " ") + d.letter;
    add("Logical Disks", dl);
    si.mem.dwLength = sizeof si.mem;
    GlobalMemoryStatusEx(&si.mem);
    add("Memory", bytesText(si.mem.ullTotalPhys) + ", " + bytesText(si.mem.ullAvailPhys) + " free");
    unsigned long long up = GetTickCount64() / 1000;
    add("Running for", std::to_string(up / 86400) + " days " + std::to_string(up / 3600 % 24) + " hours " +
                           std::to_string(up / 60 % 60) + " minutes");
}
// the Computing Index: a fixed integer loop (multiply, add, xor, shift - the kind of work SI's
// test did), timed, against the rate an 8088 at 4.77 MHz manages on the same loop (about 40
// clocks a round: 120,000 rounds a second)
double measureCI() {
    volatile unsigned sink = 0;
    unsigned x = 12345, rounds = 0;
    auto t0 = std::chrono::steady_clock::now();
    double secs = 0;
    do {
        for (int i = 0; i < 200000; ++i) {
            x = x * 1103515245u + 12345u;
            x ^= x >> 7;
        }
        rounds += 200000;
        secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    } while (secs < 0.25);
    sink = x;
    (void)sink;
    return rounds / secs / 120000.0;
}

// ------------------------------------------------------------------ UnErase: the Recycle Bin
struct BinItem {
    std::wstring name, from, deleted, size, path;
    unsigned long long bytes = 0;
    PITEMID_CHILD pidl = nullptr;
};
#ifdef RW_LINUX
// Linux: the desktop's trash (~/.local/share/Trash, the freedesktop.org layout) is the Recycle Bin.
// files/ holds what was deleted; info/NAME.trashinfo says where it came from and when.
struct RecycleBin {
    void* bin = nullptr;
    std::vector<BinItem> items;
    std::vector<std::wstring> infos;  // the .trashinfo of each item
    std::string err;
    void clear() {
        items.clear();
        infos.clear();
    }
    static std::wstring trashDir() {
        wchar_t d[MAX_PATH] = L"";
        SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, d);
        return std::wstring(d) + L"\\Trash";
    }
    bool open(HWND) {
        clear();
        err.clear();
        std::wstring base = trashDir();
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileW((base + L"\\info\\*.trashinfo").c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE) return true;  // nothing was ever deleted
        do {
            std::wstring info = base + L"\\info\\" + fd.cFileName;
            std::string text;
            if (FILE* f = _wfopen(info.c_str(), L"rb")) {
                char buf[4096];
                size_t n;
                while ((n = fread(buf, 1, sizeof buf, f)) > 0) text.append(buf, n);
                fclose(f);
            }
            std::string orig, when;
            size_t i = 0;
            while (i < text.size()) {
                size_t j = text.find('\n', i);
                if (j == std::string::npos) j = text.size();
                std::string line = text.substr(i, j - i);
                i = j + 1;
                if (line.compare(0, 5, "Path=") == 0) {
                    for (size_t k = 5; k < line.size(); ++k) {  // percent-encoded
                        if (line[k] == '%' && k + 2 < line.size()) {
                            orig += (char)std::strtol(line.substr(k + 1, 2).c_str(), nullptr, 16);
                            k += 2;
                        } else orig += line[k];
                    }
                } else if (line.compare(0, 13, "DeletionDate=") == 0) when = line.substr(13);
            }
            if (orig.empty()) continue;
            std::wstring stored = fd.cFileName;
            stored.resize(stored.size() - 10);  // ".trashinfo"
            BinItem it;
            std::wstring full = rwWinPath(orig);
            size_t cut = full.find_last_of(L'\\');
            it.name = cut == std::wstring::npos ? full : full.substr(cut + 1);
            it.from = cut == std::wstring::npos ? L"" : full.substr(0, cut);
            if (it.from.size() == 2) it.from += L"\\";
            for (char& c : when)
                if (c == 'T') c = ' ';
            it.deleted = toW(fromUtf8(when.substr(0, 16)));
            it.path = base + L"\\files\\" + stored;
            WIN32_FILE_ATTRIBUTE_DATA fa;
            if (GetFileAttributesExW(it.path.c_str(), GetFileExInfoStandard, &fa)) {
                it.bytes = ((unsigned long long)fa.nFileSizeHigh << 32) | fa.nFileSizeLow;
                it.size = (fa.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ? L"<DIR>" : std::to_wstring(it.bytes);
            } else continue;  // the info outlived the file
            items.push_back(it);
            infos.push_back(info);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
        std::vector<size_t> order(items.size());
        for (size_t k = 0; k < order.size(); ++k) order[k] = k;
        std::sort(order.begin(), order.end(), [&](size_t a, size_t b) { return upW(items[a].name) < upW(items[b].name); });
        std::vector<BinItem> si;
        std::vector<std::wstring> sn;
        for (size_t k : order) {
            si.push_back(items[k]);
            sn.push_back(infos[k]);
        }
        items.swap(si);
        infos.swap(sn);
        return true;
    }
    bool restore(HWND, int i, std::string& e) {
        if (i < 0 || i >= (int)items.size()) return false;
        std::wstring back = joinPath(items[i].from, items[i].name);
        if (GetFileAttributesW(back.c_str()) != INVALID_FILE_ATTRIBUTES) {
            e = "A file of that name is there again";
            return false;
        }
        SHCreateDirectoryExW(nullptr, items[i].from.c_str(), nullptr);
        if (!MoveFileExW(items[i].path.c_str(), back.c_str(), MOVEFILE_COPY_ALLOWED)) {
            e = "The file couldn't be put back";
            return false;
        }
        DeleteFileW(infos[i].c_str());
        return true;
    }
};
#else
struct RecycleBin {
    IShellFolder2* bin = nullptr;
    std::vector<BinItem> items;
    std::string err;
    ~RecycleBin() { clear(); }
    void clear() {
        for (auto& i : items) CoTaskMemFree(i.pidl);
        items.clear();
        if (bin) bin->Release();
        bin = nullptr;
    }
    bool open(HWND hwnd) {
        clear();
        err.clear();
        IShellFolder* desk = nullptr;
        if (FAILED(SHGetDesktopFolder(&desk))) {
            err = "The desktop folder isn't available";
            return false;
        }
        PIDLIST_ABSOLUTE pidlBin = nullptr;
        HRESULT hr = SHGetSpecialFolderLocation(hwnd, CSIDL_BITBUCKET, &pidlBin);
        if (SUCCEEDED(hr)) hr = desk->BindToObject(pidlBin, nullptr, IID_IShellFolder2, (void**)&bin);
        CoTaskMemFree(pidlBin);
        desk->Release();
        if (FAILED(hr) || !bin) {
            err = "The Recycle Bin isn't available";
            return false;
        }
        // which columns hold what (the names are English on English Windows; else the usual order)
        int cFrom = 1, cDate = 2, cSize = 3;
        for (int c = 0; c < 12; ++c) {
            SHELLDETAILS sd{};
            if (FAILED(bin->GetDetailsOf(nullptr, c, &sd))) break;
            std::wstring h = upW(strretText(sd.str, nullptr));
            if (h.find(L"ORIGINAL") != std::wstring::npos) cFrom = c;
            else if (h.find(L"DELETED") != std::wstring::npos) cDate = c;
            else if (h == L"SIZE") cSize = c;
        }
        IEnumIDList* en = nullptr;
        if (bin->EnumObjects(hwnd, SHCONTF_FOLDERS | SHCONTF_NONFOLDERS | SHCONTF_INCLUDEHIDDEN, &en) != S_OK || !en) return true;
        PITEMID_CHILD p = nullptr;
        while (en->Next(1, &p, nullptr) == S_OK) {
            BinItem it;
            it.pidl = p;
            STRRET sr;
            if (SUCCEEDED(bin->GetDisplayNameOf(p, SHGDN_INFOLDER, &sr))) it.name = strretText(sr, p);
            if (SUCCEEDED(bin->GetDisplayNameOf(p, SHGDN_FORPARSING, &sr))) it.path = strretText(sr, p);
            auto col = [&](int c) {
                SHELLDETAILS sd{};
                return SUCCEEDED(bin->GetDetailsOf(p, c, &sd)) ? strretText(sd.str, p) : std::wstring();
            };
            it.from = col(cFrom);
            it.deleted = col(cDate);
            it.size = col(cSize);
            WIN32_FILE_ATTRIBUTE_DATA fa;
            if (!it.path.empty() && GetFileAttributesExW(it.path.c_str(), GetFileExInfoStandard, &fa))
                it.bytes = ((unsigned long long)fa.nFileSizeHigh << 32) | fa.nFileSizeLow;
            // strip the invisible direction marks Windows puts in dates
            std::wstring d;
            for (wchar_t c : it.deleted)
                if (c != 0x200E && c != 0x200F) d += c;
            it.deleted = d;
            items.push_back(it);
        }
        en->Release();
        std::sort(items.begin(), items.end(), [](const BinItem& a, const BinItem& b) { return upW(a.name) < upW(b.name); });
        return true;
    }
    bool restore(HWND hwnd, int i, std::string& e) {
        if (!bin || i < 0 || i >= (int)items.size()) return false;
        IContextMenu* cm = nullptr;
        PCUITEMID_CHILD arr[1] = {items[i].pidl};
        if (FAILED(bin->GetUIObjectOf(hwnd, 1, arr, IID_IContextMenu, nullptr, (void**)&cm)) || !cm) {
            e = "Windows won't restore this file";
            return false;
        }
        // the item's own Restore command: by its verb "undelete", or by its name
        int cmd = -1;
        HMENU m = CreatePopupMenu();
        if (SUCCEEDED(cm->QueryContextMenu(m, 0, 1, 0x7FFF, CMF_NORMAL))) {
            for (int k = 0; k < GetMenuItemCount(m) && cmd < 0; ++k) {
                UINT id = GetMenuItemID(m, k);
                if (id == (UINT)-1 || id == 0) continue;
                wchar_t verb[64] = {0}, text[128] = {0};
                if (SUCCEEDED(cm->GetCommandString(id - 1, GCS_VERBW, nullptr, (LPSTR)verb, 63)) && upW(verb) == L"UNDELETE") cmd = (int)id - 1;
                GetMenuStringW(m, k, text, 127, MF_BYPOSITION);
                std::wstring t = upW(text);
                if (cmd < 0 && (t.find(L"RESTORE") != std::wstring::npos || t.find(L"UNDELETE") != std::wstring::npos)) cmd = (int)id - 1;
            }
        }
        DestroyMenu(m);
        CMINVOKECOMMANDINFO ci{};
        ci.cbSize = sizeof ci;
        ci.hwnd = hwnd;
        ci.lpVerb = cmd >= 0 ? MAKEINTRESOURCEA(cmd) : "undelete";
        ci.nShow = SW_SHOWNORMAL;
        HRESULT hr = cm->InvokeCommand(&ci);
        cm->Release();
        // believe it when the file is back
        std::wstring back = joinPath(items[i].from, items[i].name);
        if (FAILED(hr) || GetFileAttributesW(back.c_str()) == INVALID_FILE_ATTRIBUTES) {
            e = "Windows couldn't restore the file";
            return false;
        }
        return true;
    }
};
#endif

// ------------------------------------------------------------------ NCD: the tree
struct DirNode {
    std::wstring name;
    int parent = -1, depth = 0;
    std::vector<int> kids;
    bool scanned = false;
};
struct DirTree {
    std::vector<DirNode> n;
    std::deque<int> todo;      // nodes still to read
    bool done = false;
    static const int kMax = 60000;
    void start(const std::wstring& root) {
        n.clear();
        todo.clear();
        DirNode r;
        r.name = root;
        n.push_back(r);
        todo.push_back(0);
        done = false;
    }
    std::wstring path(int i) const {
        if (i <= 0) return n.empty() ? L"" : n[0].name;
        return joinPath(path(n[i].parent), n[i].name);
    }
    void scanOne(int i) {
        n[i].scanned = true;
        std::wstring pat = joinPath(path(i), L"*");
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileExW(pat.c_str(), FindExInfoBasic, &fd, FindExSearchLimitToDirectories, nullptr, 2 /*LARGE_FETCH*/);
        if (h == INVALID_HANDLE_VALUE) return;
        std::vector<std::wstring> names;
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || isDots(fd.cFileName)) continue;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;   // junctions would loop
            names.push_back(fd.cFileName);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
        std::sort(names.begin(), names.end(), [](const std::wstring& a, const std::wstring& b) { return upW(a) < upW(b); });
        for (auto& nm : names) {
            if ((int)n.size() >= kMax) break;
            DirNode d;
            d.name = nm;
            d.parent = i;
            d.depth = n[i].depth + 1;
            n[i].kids.push_back((int)n.size());
            todo.push_back((int)n.size());
            n.push_back(d);
        }
    }
    // breadth first, so the top of the tree is there at once
    bool step(const Budget& b) {
        while (!todo.empty() && b.left()) {
            int i = todo.front();
            todo.pop_front();
            scanOne(i);
        }
        done = todo.empty() || (int)n.size() >= kMax;
        if (done) todo.clear();
        return !done;
    }
    // depth-first order (the order NCD draws in)
    void order(std::vector<int>& out) const {
        out.clear();
        if (n.empty()) return;
        std::vector<int> st{0};
        while (!st.empty()) {
            int i = st.back();
            st.pop_back();
            out.push_back(i);
            for (int k = (int)n[i].kids.size() - 1; k >= 0; --k) st.push_back(n[i].kids[k]);
        }
    }
};

// ------------------------------------------------------------------ File Find
struct FoundFile {
    std::wstring dir, name;
    unsigned long long size = 0;
    FILETIME mtime{};
};
struct FindJob {
    std::wstring specs, where;
    std::string text;          // lower case, "" = any
    bool subdirs = true;
    std::deque<std::wstring> dirs;
    std::vector<FoundFile> found;
    std::wstring current;
    unsigned long long scannedFiles = 0, scannedDirs = 0;
    bool running = false;
    // the file being searched for text, a piece at a time
    HANDLE fh = INVALID_HANDLE_VALUE;
    FoundFile pending;
    std::string carry;
    void begin() {
        dirs.clear();
        found.clear();
        dirs.push_back(where);
        scannedFiles = scannedDirs = 0;
        running = true;
    }
    void stop() {
        if (fh != INVALID_HANDLE_VALUE) CloseHandle(fh);
        fh = INVALID_HANDLE_VALUE;
        dirs.clear();
        queue.clear();
        running = false;
    }
    std::deque<FoundFile> queue;   // names that match, waiting for the text test
    static char low(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c + 32) : c; }
    // reads on in the pending file; true when that file is finished
    bool textStep(const Budget& b) {
        char buf[65536];
        DWORD got = 0;
        while (b.left()) {
            if (!ReadFile(fh, buf, sizeof buf, &got, nullptr) || got == 0) {
                CloseHandle(fh);
                fh = INVALID_HANDLE_VALUE;
                return true;
            }
            std::string hay = carry;
            hay.reserve(carry.size() + got);
            for (DWORD i = 0; i < got; ++i) hay += low(buf[i]);
            if (hay.find(text) != std::string::npos) {
                found.push_back(pending);
                CloseHandle(fh);
                fh = INVALID_HANDLE_VALUE;
                return true;
            }
            carry = hay.size() >= text.size() ? hay.substr(hay.size() - (text.size() - 1)) : hay;
        }
        return false;
    }
    bool step(const Budget& b) {
        if (!running) return false;
        while (b.left()) {
            if (fh != INVALID_HANDLE_VALUE) {
                if (!textStep(b)) return true;
                continue;
            }
            if (!queue.empty()) {
                pending = queue.front();
                queue.pop_front();
                current = joinPath(pending.dir, pending.name);
                fh = CreateFileW(current.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                 OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
                carry.clear();
                continue;
            }
            if (dirs.empty()) {
                running = false;
                current.clear();
                return false;
            }
            std::wstring d = dirs.front();
            dirs.pop_front();
            current = d;
            ++scannedDirs;
            WIN32_FIND_DATAW fd;
            HANDLE h = FindFirstFileExW(joinPath(d, L"*").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr, 2);
            if (h == INVALID_HANDLE_VALUE) continue;
            std::vector<std::wstring> sub;
            std::vector<FoundFile> here;
            do {
                if (isDots(fd.cFileName)) continue;
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                    if (subdirs && !(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) sub.push_back(joinPath(d, fd.cFileName));
                    continue;
                }
                ++scannedFiles;
                if (!wildList(fd.cFileName, specs)) continue;
                FoundFile f;
                f.dir = d;
                f.name = fd.cFileName;
                f.size = ((unsigned long long)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
                f.mtime = fd.ftLastWriteTime;
                here.push_back(f);
            } while (FindNextFileW(h, &fd));
            FindClose(h);
            std::sort(here.begin(), here.end(), [](const FoundFile& a, const FoundFile& b) { return upW(a.name) < upW(b.name); });
            std::sort(sub.begin(), sub.end(), [](const std::wstring& a, const std::wstring& b) { return upW(a) < upW(b); });
            // depth first, like FileFind's listing: this directory's subdirectories come next
            for (auto it = sub.rbegin(); it != sub.rend(); ++it) dirs.push_front(*it);
            for (auto& f : here) {
                if (text.empty()) found.push_back(f);
                else queue.push_back(f);
            }
        }
        return true;
    }
};

// ------------------------------------------------------------------ Disk Doctor
struct DoctorJob {
    std::wstring drive;        // "C:\"
    enum Test { T_VOLUME, T_BOOT, T_ALLOC, T_DIRS, T_SURFACE, T_COUNT };
    int test = 0;              // the one running
    int state[T_COUNT] = {0};  // 0 waiting, 1 running, 2 ok, 3 problem, 4 skipped
    std::vector<std::string> report;
    bool running = false, surface = false;
    // directory walk
    std::deque<std::wstring> dirs;
    unsigned long long nDirs = 0, nFiles = 0, nBytes = 0, nDenied = 0, nFuture = 0, nLong = 0, nZeroDate = 0;
    std::vector<std::wstring> files;     // for the surface test
    size_t fileIdx = 0;
    unsigned long long readBytes = 0, badFiles = 0;
    std::vector<std::wstring> badList;
    HANDLE fh = INVALID_HANDLE_VALUE;
    std::wstring currentFile;
    FILETIME now{};
    void begin(const std::wstring& d, bool surf) {
        drive = d;
        surface = surf;
        test = 0;
        for (int& s : state) s = 0;
        report.clear();
        dirs.clear();
        files.clear();
        badList.clear();
        nDirs = nFiles = nBytes = nDenied = nFuture = nLong = nZeroDate = 0;
        fileIdx = 0;
        readBytes = badFiles = 0;
        running = true;
        GetSystemTimeAsFileTime(&now);
        ULARGE_INTEGER u;
        u.LowPart = now.dwLowDateTime;
        u.HighPart = now.dwHighDateTime;
        u.QuadPart += 864000000000ull;   // a day's grace for clocks and time zones
        now.dwLowDateTime = u.LowPart;
        now.dwHighDateTime = u.HighPart;
    }
    void stop() {
        if (fh != INVALID_HANDLE_VALUE) CloseHandle(fh);
        fh = INVALID_HANDLE_VALUE;
        running = false;
    }
    static bool dosName(const std::wstring& n) {
        size_t dot = n.find(L'.');
        std::wstring base = n.substr(0, dot), ext = dot == std::wstring::npos ? L"" : n.substr(dot + 1);
        if (base.empty() || base.size() > 8 || ext.size() > 3 || ext.find(L'.') != std::wstring::npos) return false;
        for (wchar_t c : n)
            if (c == L' ' || c > 126 || c == L'+' || c == L',' || c == L';' || c == L'=' || c == L'[' || c == L']') return false;
        return true;
    }
    void runVolume() {
        wchar_t label[MAX_PATH + 1] = {0}, fs[MAX_PATH + 1] = {0};
        DWORD serial = 0, maxc = 0, flags = 0;
        if (!GetVolumeInformationW(drive.c_str(), label, MAX_PATH, &serial, &maxc, &flags, fs, MAX_PATH)) {
            state[T_VOLUME] = 3;
            report.push_back("Volume: the drive can't be read (is there a disk in it?)");
            return;
        }
        char sn[32];
        snprintf(sn, sizeof sn, "%04X-%04X", (unsigned)(serial >> 16), (unsigned)(serial & 0xFFFF));
        report.push_back("Volume " + std::string(*label ? W8(label) : "has no label") + ", serial number " + sn + ", " + W8(fs) +
                         " file system" + ((flags & FILE_READ_ONLY_VOLUME) ? ", read-only" : ""));
        state[T_VOLUME] = 2;
    }
    void runBoot() {
        std::wstring dev = L"\\\\.\\" + drive.substr(0, 2);
        HANDLE h = CreateFileW(dev.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) {
            state[T_BOOT] = 4;
            report.push_back("Boot record: skipped - Windows lets only an administrator read it");
            return;
        }
        unsigned char sec[4096];
        DWORD got = 0;
        bool ok = ReadFile(h, sec, 4096, &got, nullptr) && got >= 512;
        CloseHandle(h);
        if (!ok) {
            state[T_BOOT] = 4;
            report.push_back("Boot record: skipped - it couldn't be read");
            return;
        }
        std::string oem((const char*)sec + 3, 8);
        bool sig = sec[510] == 0x55 && sec[511] == 0xAA;
        state[T_BOOT] = sig ? 2 : 3;
        report.push_back("Boot record: " + std::string(sig ? "valid" : "no boot signature") + ", made by \"" + oem + "\"");
    }
    void runAlloc() {
        DWORD spc = 0, bps = 0, fc = 0, tc = 0;
        ULARGE_INTEGER a, tot, fr;
        if (!GetDiskFreeSpaceW(drive.c_str(), &spc, &bps, &fc, &tc) || !GetDiskFreeSpaceExW(drive.c_str(), &a, &tot, &fr)) {
            state[T_ALLOC] = 3;
            report.push_back("Allocation: the drive's space can't be read");
            return;
        }
        unsigned long long clus = (unsigned long long)spc * bps;
        bool ok = fr.QuadPart <= tot.QuadPart && clus > 0;
        state[T_ALLOC] = ok ? 2 : 3;
        report.push_back("Allocation: " + commas(tot.QuadPart / std::max(1ull, clus)) + " clusters of " + commas(clus) + " bytes, " +
                         bytesText(fr.QuadPart) + " free of " + bytesText(tot.QuadPart));
    }
    bool dirsStep(const Budget& b) {
        if (dirs.empty() && nDirs == 0) dirs.push_back(drive);
        while (b.left()) {
            if (dirs.empty()) return true;
            std::wstring d = dirs.front();
            dirs.pop_front();
            ++nDirs;
            currentFile = d;
            WIN32_FIND_DATAW fd;
            HANDLE h = FindFirstFileExW(joinPath(d, L"*").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr, 2);
            if (h == INVALID_HANDLE_VALUE) {
                if (GetLastError() == ERROR_ACCESS_DENIED) ++nDenied;
                continue;
            }
            do {
                if (isDots(fd.cFileName)) continue;
                if (!dosName(fd.cFileName)) ++nLong;
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                    if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) dirs.push_back(joinPath(d, fd.cFileName));
                    continue;
                }
                ++nFiles;
                unsigned long long sz = ((unsigned long long)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
                nBytes += sz;
                if (CompareFileTime(&fd.ftLastWriteTime, &now) > 0) ++nFuture;
                if (fd.ftLastWriteTime.dwHighDateTime == 0 && fd.ftLastWriteTime.dwLowDateTime == 0) ++nZeroDate;
                if (surface && sz > 0 && files.size() < 2000000) files.push_back(joinPath(d, fd.cFileName));
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
        return false;
    }
    bool surfaceStep(const Budget& b) {
        static char buf[1 << 20];
        while (b.left()) {
            if (fh == INVALID_HANDLE_VALUE) {
                if (fileIdx >= files.size()) return true;
                currentFile = files[fileIdx++];
                fh = CreateFileW(currentFile.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                 OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
                if (fh == INVALID_HANDLE_VALUE) continue;   // in use or locked: not a disk problem
            }
            DWORD got = 0;
            if (!ReadFile(fh, buf, sizeof buf, &got, nullptr)) {
                DWORD e = GetLastError();
                if (e == ERROR_CRC || e == ERROR_SECTOR_NOT_FOUND || e == ERROR_READ_FAULT || e == ERROR_IO_DEVICE) {
                    ++badFiles;
                    if (badList.size() < 50) badList.push_back(currentFile);
                }
                CloseHandle(fh);
                fh = INVALID_HANDLE_VALUE;
                continue;
            }
            if (got == 0) {
                CloseHandle(fh);
                fh = INVALID_HANDLE_VALUE;
                continue;
            }
            readBytes += got;
        }
        return false;
    }
    bool step(const Budget& b) {
        if (!running) return false;
        while (b.left() && test < T_COUNT) {
            state[test] = state[test] ? state[test] : 1;
            switch (test) {
                case T_VOLUME: runVolume(); break;
                case T_BOOT: runBoot(); break;
                case T_ALLOC: runAlloc(); break;
                case T_DIRS:
                    if (!dirsStep(b)) return true;
                    state[T_DIRS] = nFuture ? 3 : 2;
                    report.push_back("Directories: " + commas(nDirs) + " directories, " + commas(nFiles) + " files, " + bytesText(nBytes) +
                                     (nDenied ? "; " + commas(nDenied) + " closed to this user (skipped)" : ""));
                    if (nFuture) report.push_back("  " + commas(nFuture) + " file(s) dated in the future");
                    if (nZeroDate) report.push_back("  " + commas(nZeroDate) + " file(s) with no date");
                    report.push_back("  " + commas(nLong) + " names DOS couldn't hold (longer than 8.3) - Windows keeps a short name for them");
                    break;
                case T_SURFACE:
                    if (!surface) {
                        state[T_SURFACE] = 4;
                        report.push_back("Surface test: not run (press S on the first screen to read every file)");
                        break;
                    }
                    if (!surfaceStep(b)) return true;
                    state[T_SURFACE] = badFiles ? 3 : 2;
                    report.push_back("Surface test: read " + bytesText(readBytes) + " in " + commas(files.size()) + " files, " +
                                     (badFiles ? commas(badFiles) + " with unreadable data" : std::string("no unreadable data")));
                    for (auto& f : badList) report.push_back("  " + W8(f));
                    break;
            }
            ++test;
        }
        if (test >= T_COUNT) {
            running = false;
            currentFile.clear();
        }
        return running;
    }
};

// ------------------------------------------------------------------ Speed Disk: fragmentation
struct FragFile {
    std::wstring path;
    unsigned long long size = 0;
    int extents = 1;
};
struct FragJob {
    std::wstring root;
    std::deque<std::wstring> dirs;
    std::vector<FragFile> frag;          // files in more than one piece
    unsigned long long files = 0, fragmented = 0, unknown = 0, extentsTotal = 0;
    bool running = false;
    std::vector<unsigned char> map;      // the drive map: 0 free, 1 used (from the volume bitmap)
    bool realMap = false;
    void begin(const std::wstring& r) {
        root = r;
        dirs.clear();
        dirs.push_back(r);
        frag.clear();
        files = fragmented = unknown = extentsTotal = 0;
        running = true;
    }
    static int extentsOf(const std::wstring& p) {
        HANDLE h = CreateFileW(p.c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0,
                               nullptr);
        if (h == INVALID_HANDLE_VALUE) return -1;
        STARTING_VCN_INPUT_BUFFER in{};
        in.StartingVcn.QuadPart = 0;
        alignas(8) unsigned char out[16384];
        int n = 0;
        for (;;) {
            DWORD got = 0;
            BOOL ok = DeviceIoControl(h, FSCTL_GET_RETRIEVAL_POINTERS, &in, sizeof in, out, sizeof out, &got, nullptr);
            DWORD e = ok ? 0 : GetLastError();
            if (!ok && e != ERROR_MORE_DATA) {
                CloseHandle(h);
                return e == ERROR_HANDLE_EOF ? 1 : (n ? n : -1);   // EOF: resident in the MFT, one piece
            }
            auto* rp = (RETRIEVAL_POINTERS_BUFFER*)out;
            // pieces that follow on from the one before on the disk count as one
            long long prevEnd = -1, prevVcn = rp->StartingVcn.QuadPart;
            for (DWORD i = 0; i < rp->ExtentCount; ++i) {
                long long lcn = rp->Extents[i].Lcn.QuadPart, len = rp->Extents[i].NextVcn.QuadPart - prevVcn;
                if (lcn != -1 && lcn != prevEnd) ++n;
                prevEnd = lcn == -1 ? -1 : lcn + len;
                prevVcn = rp->Extents[i].NextVcn.QuadPart;
            }
            if (ok) break;
            in.StartingVcn = rp->Extents[rp->ExtentCount - 1].NextVcn;
        }
        CloseHandle(h);
        return std::max(1, n);
    }
    bool step(const Budget& b) {
        if (!running) return false;
        while (b.left()) {
            if (dirs.empty()) {
                running = false;
                std::sort(frag.begin(), frag.end(), [](const FragFile& a, const FragFile& c) { return a.extents > c.extents; });
                if (frag.size() > 500) frag.resize(500);
                return false;
            }
            std::wstring d = dirs.front();
            dirs.pop_front();
            WIN32_FIND_DATAW fd;
            HANDLE h = FindFirstFileExW(joinPath(d, L"*").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr, 2);
            if (h == INVALID_HANDLE_VALUE) continue;
            do {
                if (isDots(fd.cFileName)) continue;
                std::wstring p = joinPath(d, fd.cFileName);
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                    if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT)) dirs.push_back(p);
                    continue;
                }
                unsigned long long sz = ((unsigned long long)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
                if (sz == 0) continue;
                ++files;
                int e = extentsOf(p);
                if (e < 0) {
                    ++unknown;
                    continue;
                }
                extentsTotal += e;
                if (e > 1) {
                    ++fragmented;
                    frag.push_back({p, sz, e});
                }
            } while (FindNextFileW(h, &fd) && b.left());
            FindClose(h);
        }
        return true;
    }
    // the real map, when Windows lets us read the volume bitmap (an administrator); cells used/free
    void readMap(const std::wstring& drive, int cells) {
        map.assign(cells, 0);
        realMap = false;
        std::wstring dev = L"\\\\.\\" + drive.substr(0, 2);
        HANDLE h = CreateFileW(dev.c_str(), FILE_READ_ATTRIBUTES | SYNCHRONIZE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) return;
        STARTING_LCN_INPUT_BUFFER in{};
        std::vector<unsigned char> out(1 << 20);
        std::vector<unsigned char> bits;
        long long total = 0;
        for (;;) {
            DWORD got = 0;
            BOOL ok = DeviceIoControl(h, FSCTL_GET_VOLUME_BITMAP, &in, sizeof in, out.data(), (DWORD)out.size(), &got, nullptr);
            if (!ok && GetLastError() != ERROR_MORE_DATA) break;
            auto* vb = (VOLUME_BITMAP_BUFFER*)out.data();
            if (total == 0) total = vb->BitmapSize.QuadPart;
            size_t nbytes = got - offsetof(VOLUME_BITMAP_BUFFER, Buffer);
            bits.insert(bits.end(), vb->Buffer, vb->Buffer + nbytes);
            if (ok) break;
            in.StartingLcn.QuadPart = vb->StartingLcn.QuadPart + (long long)nbytes * 8;
            if ((long long)bits.size() * 8 >= total) break;
        }
        CloseHandle(h);
        if (total <= 0 || bits.empty()) return;
        long long per = std::max(1LL, total / cells);
        for (int c = 0; c < cells; ++c) {
            long long used = 0, n = 0;
            for (long long k = c * per; k < std::min(total, (c + 1) * per); k += std::max(1LL, per / 64)) {
                if (k / 8 >= (long long)bits.size()) break;
                used += (bits[k / 8] >> (k % 8)) & 1;
                ++n;
            }
            map[c] = n && used * 2 >= n ? 1 : 0;
        }
        realMap = true;
    }
};

// ================================================================== the look
struct Pal {
    uint8_t desk, bar, barHot, dlg, box, title, sel, hot, dim, data, changed, cur, msg, good, bad, fill, empty;
};
const Pal kColor = {AT(LIGHTGRAY, BLUE),  AT(BLACK, LIGHTGRAY), AT(RED, LIGHTGRAY), AT(BLACK, LIGHTGRAY), AT(WHITE, LIGHTGRAY),
                    AT(BLUE, LIGHTGRAY),  AT(WHITE, BLUE),      AT(RED, LIGHTGRAY), AT(DARKGRAY, LIGHTGRAY), AT(WHITE, BLUE),
                    AT(YELLOW, BLUE),     AT(BLACK, CYAN),      AT(WHITE, RED),      AT(GREEN, LIGHTGRAY), AT(RED, LIGHTGRAY),
                    AT(LIGHTCYAN, BLUE),  AT(DARKGRAY, BLUE)};
const Pal kMono = {AT(LIGHTGRAY, BLACK), AT(BLACK, LIGHTGRAY), AT(WHITE, LIGHTGRAY), AT(BLACK, LIGHTGRAY), AT(BLACK, LIGHTGRAY),
                   AT(BLACK, LIGHTGRAY), AT(LIGHTGRAY, BLACK), AT(WHITE, LIGHTGRAY), AT(DARKGRAY, LIGHTGRAY), AT(LIGHTGRAY, BLACK),
                   AT(WHITE, BLACK),     AT(BLACK, LIGHTGRAY), AT(BLACK, LIGHTGRAY), AT(BLACK, LIGHTGRAY), AT(WHITE, LIGHTGRAY),
                   AT(WHITE, BLACK),     AT(DARKGRAY, BLACK)};

struct NuState {   // kept while the program runs (looks come and go)
    bool mono = false, byName = false;
    int sel = 0;
    SysInfo si;
    std::wstring fragRoot;
};
NuState& NS() {
    static NuState s;
    return s;
}

class NortonUtilTheme : public LookBase {
public:
    explicit NortonUtilTheme(App& a) : LookBase(a), N(NS()) {}
    ~NortonUtilTheme() override {
        find.stop();
        doctor.stop();
        // at program exit COM is already gone: leave the Recycle Bin's objects to the process
        if (!IsWindow((HWND)A.hwnd)) {
            binList.bin = nullptr;
            for (auto& i : binList.items) i.pidl = nullptr;
        }
    }
    const wchar_t* name() const override { return L"Norton Utilities"; }
    bool idle() const override { return pr.type == Prompt::NONE && scr == S_MAIN && pull < 0; }
    bool requestClose() override {
        exitCheck();
        return false;
    }

private:
    NuState& N;
    const Pal* P = &kColor;
    enum Scr { S_MAIN, S_SI, S_DE, S_FF, S_UE, S_NCD, S_NDD, S_SD, S_FRAG, S_FA, S_HELP };
    int scr = S_MAIN, helpFrom = S_MAIN, helpUtil = 0;

    // ---------------------------------------------------------------- common drawing
    void bar(Screen& s, int y, const std::string& left, const std::string& right) {
        s.fill(0, y, W, 1, U' ', P->bar);
        s.text(1, y, U8(left), P->bar, W - 2);
        if (!right.empty()) s.text(W - 1 - (int)U8(right).size(), y, U8(right), P->bar);
    }
    // a menu bar: "~O~bject" style words
    void menuBar(Screen& s, const std::vector<std::string>& words, const std::string& right) {
        s.fill(0, 0, W, 1, U' ', P->bar);
        int x = 1;
        for (auto& w : words) {
            x += s.hot(x, 0, w.c_str(), P->bar, P->barHot) + 2;
        }
        if (!right.empty()) s.text(W - 1 - (int)right.size(), 0, right.c_str(), P->bar);
    }
    void dialog(Screen& s, int x, int y, int w, int h, const std::string& title) {
        s.fill(x, y, w, h, U' ', P->dlg);
        s.box(x + 1, y, w - 2, h, P->box, true);
        if (!title.empty()) {
            std::u32string t = U" " + U8(title) + U" ";
            s.text(x + (w - (int)t.size()) / 2, y, t, P->title);
        }
        if (!N.mono) s.shadow(x, y, w, h);
    }
    void wrap(const std::string& t, int w, std::vector<std::string>& out) {
        std::string line;
        size_t i = 0;
        while (i < t.size()) {
            size_t j = t.find(' ', i);
            if (j == std::string::npos) j = t.size();
            std::string word = t.substr(i, j - i);
            if (!line.empty() && (int)(line.size() + 1 + word.size()) > w) {
                out.push_back(line);
                line.clear();
            }
            line += (line.empty() ? "" : " ") + word;
            i = j + 1;
        }
        if (!line.empty()) out.push_back(line);
    }
    void bottom(Screen& s, const std::string& keys) {
        if (pr.type != Prompt::NONE) {
            s.fill(0, H - 1, W, 1, U' ', P->bar);
            drawPrompt(s, 1, H - 1, P->bar, AT(WHITE, BLACK), W - 2);
            return;
        }
        if (!msg.empty()) {
            s.fill(0, H - 1, W, 1, U' ', P->msg);
            s.text(1, H - 1, fitMsg(msg, W - 2), P->msg, W - 2);
            return;
        }
        bar(s, H - 1, keys, "");
    }
    void keepRunning() { InvalidateRect((HWND)A.hwnd, nullptr, FALSE); }

public:
    void draw(Screen& s) override {
        W = s.w;
        H = s.h;
        P = N.mono ? &kMono : &kColor;
        takeNotice();
        // slices of whatever is running, then the screen that shows how far it got
        bool more = false;
        if (find.running) more |= find.step(Budget(30));
        if (!tree.done && scr == S_NCD) {
            more |= tree.step(Budget(30));
            if (tree.done || tree.n.size() != treeShown) layoutTree();
        }
        if (doctor.running) more |= doctor.step(Budget(30));
        if (frag.running) more |= frag.step(Budget(30));
        s.clear(P->desk);
        s.curOn = false;
        switch (scr) {
            case S_MAIN: drawMain(s); break;
            case S_SI: drawSI(s); break;
            case S_DE: drawDE(s); break;
            case S_FF: drawFF(s); break;
            case S_UE: drawUE(s); break;
            case S_NCD: drawNCD(s); break;
            case S_NDD: drawNDD(s); break;
            case S_SD: drawSD(s); break;
            case S_FRAG: drawFrag(s); break;
            case S_FA: drawFA(s); break;
            case S_HELP: drawHelp(s); break;
        }
        if (more) keepRunning();
    }

private:
    // ---------------------------------------------------------------- the main menu
    struct Row {
        int util;              // -1: a topic heading
        std::string text;
    };
    std::vector<Row> rows() const {
        std::vector<Row> r;
        if (N.byName) {
            std::vector<int> u;
            for (int i = 0; i < U_COUNT; ++i) u.push_back(i);
            std::sort(u.begin(), u.end(), [](int a, int b) { return std::string(kUtils[a].name) < kUtils[b].name; });
            for (int i : u) r.push_back({i, kUtils[i].name});
            return r;
        }
        std::string topic;
        for (int i = 0; i < U_COUNT; ++i) {
            if (topic != kUtils[i].topic) {
                topic = kUtils[i].topic;
                r.push_back({-1, topic});
            }
            r.push_back({i, kUtils[i].name});
        }
        return r;
    }
    int pull = -1, pullSel = 0;   // the open pull-down
    struct PullItem {
        std::string label, key;
        std::function<void()> run;
    };
    std::vector<std::pair<std::string, std::vector<PullItem>>> pulls() {
        return {{"~M~enu",
                 {{"Run the command", "Enter", [this] { runUtil(curUtil()); }},
                  {"Sort by ~N~ame", "", [this] { N.byName = true; fixSel(); }},
                  {"Sort by ~T~opic", "", [this] { N.byName = false; fixSel(); }},
                  {"E~x~it", "Esc", [this] { exitCheck(); }}}},
                {"~C~onfiguration",
                 {{"~C~olor", "", [this] { N.mono = false; }}, {"~M~onochrome", "", [this] { N.mono = true; }}}},
                {"~H~elp",
                 {{"~H~elp on the command", "F1", [this] { help(curUtil()); }},
                  {"~A~bout Norton Utilities", "", [this] {
                       say(U("The Norton Utilities 5.0 - in RetroWrite. Every utility works on this computer's own disks."));
                   }}}}};
    }
    int curUtil() const {
        auto r = rows();
        int i = std::clamp(N.sel, 0, (int)r.size() - 1);
        return r[i].util < 0 ? 0 : r[i].util;
    }
    void fixSel() {
        auto r = rows();
        N.sel = std::clamp(N.sel, 0, (int)r.size() - 1);
        if (r[N.sel].util < 0) N.sel = std::min((int)r.size() - 1, N.sel + 1);
    }
    void moveSel(int d) {
        auto r = rows();
        int i = N.sel;
        for (int k = 0; k < (int)r.size(); ++k) {
            i = std::clamp(i + d, 0, (int)r.size() - 1);
            if (r[i].util >= 0) {
                N.sel = i;
                return;
            }
            if ((d < 0 && i == 0) || (d > 0 && i == (int)r.size() - 1)) return;
        }
    }
    void drawMain(Screen& s) {
        auto pl = pulls();
        std::vector<std::string> words;
        for (auto& p : pl) words.push_back(p.first);
        menuBar(s, words, "Norton Utilities");
        fixSel();
        auto r = rows();
        int dw = std::min(W - 4, 76), dh = std::min(H - 4, 20);
        int dx = (W - dw) / 2, dy = 2 + (H - 4 - dh) / 2;
        dialog(s, dx, dy, dw, dh, "Norton Utilities 5.0");
        int lw = 24, lx = dx + 3, ly = dy + 2, lh = dh - 4;
        s.box(lx - 1, ly - 1, lw + 2, lh + 2, P->box, false);
        s.text(lx + 1, ly - 1, U(" Commands "), P->title);
        int top = std::max(0, N.sel - lh + 1);
        for (int i = 0; i < lh && top + i < (int)r.size(); ++i) {
            const Row& row = r[top + i];
            if (row.util < 0) {
                s.text(lx, ly + i, U8(" " + row.text), P->dim, lw);
                continue;
            }
            bool on = top + i == N.sel;
            s.fill(lx, ly + i, lw, 1, U' ', on ? P->sel : P->dlg);
            s.text(lx + 2, ly + i, U8(row.text), on ? P->sel : P->dlg, lw - 2);
        }
        // the description
        const UtilInfo& u = kUtils[curUtil()];
        int rx = lx + lw + 3, rw = dx + dw - rx - 3;
        s.box(rx - 1, ly - 1, rw + 2, lh + 2, P->box, false);
        s.text(rx + 1, ly - 1, U(" Description "), P->title);
        s.text(rx + 1, ly, U8(u.name), P->title, rw - 2);
        std::vector<std::string> lines;
        wrap(u.text, rw - 2, lines);
        for (int i = 0; i < (int)lines.size() && ly + 2 + i < ly + lh - 2; ++i) s.text(rx + 1, ly + 2 + i, U8(lines[i]), P->dlg, rw - 2);
        s.text(rx + 1, ly + lh - 1, U8(std::string("Command: ") + u.cmd), P->dim, rw - 2);
        bottom(s, "Enter Run   F1 Help   F10 Menu   Esc Exit       " + std::string(u.name));
        if (pull >= 0) drawPull(s, pl);
    }
    void drawPull(Screen& s, const std::vector<std::pair<std::string, std::vector<PullItem>>>& pl) {
        int x = 1;
        for (int i = 0; i < pull; ++i) x += Screen::hotLen(pl[i].first.c_str()) + 2;
        auto& items = pl[pull].second;
        int w = 0;
        for (auto& it : items) w = std::max(w, Screen::hotLen(it.label.c_str()) + (int)it.key.size() + 4);
        w += 4;
        s.fill(x - 1, 0, Screen::hotLen(pl[pull].first.c_str()) + 2, 1, U' ', P->sel);
        s.hot(x, 0, pl[pull].first.c_str(), P->sel, P->sel);
        s.fill(x - 1, 1, w, (int)items.size() + 2, U' ', P->dlg);
        s.box(x - 1, 1, w, (int)items.size() + 2, P->box, false);
        if (!N.mono) s.shadow(x - 1, 1, w, (int)items.size() + 2);
        for (int i = 0; i < (int)items.size(); ++i) {
            bool on = i == pullSel;
            uint8_t a = on ? P->sel : P->dlg;
            s.fill(x, 2 + i, w - 2, 1, U' ', a);
            s.hot(x + 1, 2 + i, items[i].label.c_str(), a, on ? a : P->hot);
            s.text(x + w - 3 - (int)items[i].key.size(), 2 + i, items[i].key.c_str(), a);
        }
    }
    bool pullKey(const Key& k) {
        auto pl = pulls();
        int n = (int)pl[pull].second.size();
        switch (k.vk) {
            case VK_ESCAPE: eatChar = true; pull = -1; return true;
            case VK_LEFT: pull = (pull + (int)pl.size() - 1) % (int)pl.size(); pullSel = 0; return true;
            case VK_RIGHT: pull = (pull + 1) % (int)pl.size(); pullSel = 0; return true;
            case VK_UP: pullSel = (pullSel + n - 1) % n; return true;
            case VK_DOWN: pullSel = (pullSel + 1) % n; return true;
            case VK_RETURN: {
                eatChar = true;
                auto run = pl[pull].second[pullSel].run;
                pull = -1;
                run();
                return true;
            }
        }
        return true;
    }
    bool pullChar(char32_t c) {
        auto pl = pulls();
        c = upc(c);
        auto& items = pl[pull].second;
        for (auto& it : items) {
            size_t t = it.label.find('~');
            if (t != std::string::npos && t + 1 < it.label.size() && (char32_t)toupper(it.label[t + 1]) == c) {
                auto run = it.run;
                pull = -1;
                run();
                return true;
            }
        }
        return true;
    }
    void mainKey(const Key& k) {
        if (k.vk == FK(10)) {
            pull = 0;
            pullSel = 0;
            return;
        }
        if (k.alt) {
            const char* hk = "MCH";
            for (int i = 0; i < 3; ++i)
                if (k.vk == (int)hk[i]) {
                    eatChar = true;
                    pull = i;
                    pullSel = 0;
                    return;
                }
        }
        switch (k.vk) {
            case VK_UP: moveSel(-1); return;
            case VK_DOWN: moveSel(1); return;
            case VK_HOME: N.sel = 0; fixSel(); return;
            case VK_END: N.sel = (int)rows().size() - 1; return;
            case VK_RETURN: eatChar = true; runUtil(curUtil()); return;
            case VK_ESCAPE: eatChar = true; exitCheck(); return;
        }
    }
    void mainChar(char32_t c) {
        // the first letter of a command
        c = upc(c);
        auto r = rows();
        for (int k = 1; k <= (int)r.size(); ++k) {
            int i = (N.sel + k) % (int)r.size();
            if (r[i].util >= 0 && (char32_t)toupper(r[i].text[0]) == c) {
                N.sel = i;
                return;
            }
        }
    }
    void runUtil(int u) {
        msg.clear();
        switch (u) {
            case U_NDD: startNDD(); break;
            case U_UNERASE: startUE(); break;
            case U_SPEEDISK: startSD(); break;
            case U_DISKEDIT: askFile(U("File to edit: "), [this](const std::wstring& p) { openDE(p, false, S_MAIN); }); break;
            case U_FA: startFA(A.cwd()); break;
            case U_FILEFIND: startFF(); break;
            case U_NCD: startNCD(driveOf(A.cwd())); break;
            case U_SI: startSI(); break;
        }
    }
    void help(int u) {
        helpUtil = u;
        helpFrom = scr;
        scr = S_HELP;
    }
    void back() {
        msg.clear();
        scr = S_MAIN;
    }

    // ---------------------------------------------------------------- System Info
    int siPage = 0;
    static constexpr const char* kSIPages[] = {"System Summary", "CPU Speed", "Disk Summary", "Memory Summary"};
    void startSI() {
        gatherSysInfo(N.si);
        siPage = 0;
        scr = S_SI;
    }
    void drawSI(Screen& s) {
        menuBar(s, {"~S~ystem", "~D~isks", "~M~emory", "~B~enchmarks", "~Q~uit"}, "System Information");
        int dw = std::min(W - 4, 74), dh = std::min(H - 3, 21);
        int dx = (W - dw) / 2, dy = 1 + (H - 2 - dh) / 2;
        dialog(s, dx, dy, dw, dh, kSIPages[siPage]);
        int x = dx + 4, y = dy + 2, w = dw - 8;
        SysInfo& si = N.si;
        if (siPage == 0) {
            for (auto& kv : si.summary) {
                if (y >= dy + dh - 2) break;
                s.text(x, y, U8(padL(kv.first, 22) + ": "), P->dlg);
                s.text(x + 24, y, U8(kv.second), P->title, w - 24);
                ++y;
            }
        } else if (siPage == 1) {
            if (!si.measured) {
                si.ci = measureCI();
                si.measured = true;
            }
            char ci[64];
            snprintf(ci, sizeof ci, "%s", commas((unsigned long long)std::llround(si.ci)).c_str());
            s.text(x, y, U("Main Processor: "), P->dlg);
            std::string cpuName;
            for (auto& kv : si.summary)
                if (kv.first == "Main Processor") cpuName = kv.second;
            s.text(x + 16, y++, U8(cpuName), P->title, w - 16);
            ++y;
            s.text(x, y, U("Computing Index (CI): "), P->dlg);
            s.text(x + 22, y++, U8(ci), P->title);
            s.text(x, y++, U("Computer speed relative to the IBM PC/XT (4.77 MHz 8088 = 1)"), P->dim, w);
            y += 1;
            // the bars, on a scale where each mark is ten times faster
            int bw = w - 18;
            double top = std::max(10.0, std::pow(10.0, std::ceil(std::log10(std::max(1.0, si.ci)))));
            auto len = [&](double v) { return (int)std::lround(bw * std::log10(std::max(1.0, v) * 10) / std::log10(top * 10)); };
            auto barLine = [&](const char* label, double v, uint8_t a) {
                s.text(x, y, U8(padR(label, 16)), P->dlg);
                s.fill(x + 17, y, std::max(1, len(v)), 1, 0x2588, a);
                ++y;
            };
            barLine("This computer", si.ci, N.mono ? AT(BLACK, LIGHTGRAY) : AT(RED, LIGHTGRAY));
            ++y;
            barLine("IBM PC/XT", 1, N.mono ? AT(BLACK, LIGHTGRAY) : AT(BLUE, LIGHTGRAY));
            ++y;
            // the scale
            s.fill(x + 17, y, bw, 1, 0x2500, P->dim);
            for (double v = 1; v <= top * 1.01; v *= 10) {
                int px = x + 17 + len(v) - 1;
                s.put(px, y, 0x2534, P->dim);
                std::string t = v >= 1000000 ? commas((unsigned long long)(v / 1000000)) + "M" : commas((unsigned long long)v);
                s.text(std::max(x + 17, px - (int)t.size() / 2), y + 1, U8(t), P->dim);
            }
            y += 3;
            s.text(x, y, U("Each mark on the scale is ten times faster than the one before."), P->dim, w);
            s.text(x, y + 1, U("R runs the test again."), P->dim, w);
        } else if (siPage == 2) {
            s.text(x, y++, U8(padR("Drive", 7) + padR("Type", 11) + padR("Label", 14) + padR("Format", 7) + padL("Size", 11) + padL("Free", 11)), P->title, w);
            for (auto& d : si.disks) {
                if (y >= dy + dh - 3) break;
                std::string line = padR(d.letter, 7) + padR(d.type, 11) + padR(d.label, 14) + padR(d.fs, 7) +
                                   padL(d.total ? bytesText(d.total) : "-", 11) + padL(d.total ? bytesText(d.free) : "-", 11);
                s.text(x, y++, U8(line), P->dlg, w);
            }
            ++y;
            s.text(x, y, U("Cluster sizes: "), P->dim);
            std::string cl;
            for (auto& d : si.disks)
                if (d.cluster) cl += d.letter + " " + commas(d.cluster) + "  ";
            s.text(x + 15, y, U8(cl), P->dim, w - 15);
        } else {
            si.mem.dwLength = sizeof si.mem;
            GlobalMemoryStatusEx(&si.mem);
            auto& m = si.mem;
            auto row = [&](const std::string& a, unsigned long long v) {
                s.text(x, y, U8(padL(a, 26) + ": "), P->dlg);
                s.text(x + 28, y++, U8(padL(bytesText(v), 10) + "   (" + commas(v / 1024) + "K)"), P->title, w - 28);
            };
            row("Physical memory", m.ullTotalPhys);
            row("Available", m.ullAvailPhys);
            row("Page file", m.ullTotalPageFile);
            row("Page file available", m.ullAvailPageFile);
            row("Address space (per program)", m.ullTotalVirtual);
            y += 1;
            s.text(x, y, U("Memory in use: "), P->dlg);
            int bw = w - 22;
            int used = (int)std::lround(bw * m.dwMemoryLoad / 100.0);
            s.fill(x + 15, y, used, 1, 0x2588, N.mono ? AT(BLACK, LIGHTGRAY) : AT(RED, LIGHTGRAY));
            s.fill(x + 15 + used, y, bw - used, 1, 0x2591, P->dim);
            s.text(x + 16 + bw, y, U8(std::to_string(m.dwMemoryLoad) + "%"), P->title);
            y += 2;
            s.text(x, y, U("A DOS program had 640K of conventional memory to work in;"), P->dim, w);
            s.text(x, y + 1, U8("this computer has " + commas(m.ullTotalPhys / (640 * 1024)) + " times that."), P->dim, w);
        }
        bottom(s, "PgDn Next   PgUp Previous   1-4 Page   Esc Quit");
    }
    void siKey(const Key& k) {
        switch (k.vk) {
            case VK_NEXT: siPage = (siPage + 1) % 4; return;
            case VK_PRIOR: siPage = (siPage + 3) % 4; return;
            case VK_ESCAPE: eatChar = true; back(); return;
        }
    }
    void siChar(char32_t c) {
        c = upc(c);
        if (c >= U'1' && c <= U'4') siPage = (int)(c - U'1');
        else if (c == U'S') siPage = 0;
        else if (c == U'B') siPage = 1;
        else if (c == U'D') siPage = 2;
        else if (c == U'M') siPage = 3;
        else if (c == U'Q') back();
        else if (c == U'R' && siPage == 1) N.si.measured = false;
    }

    // ---------------------------------------------------------------- Disk Editor
    std::wstring dePath;
    std::vector<unsigned char> de, deOrig;
    long long deCur = 0, deTop = 0;
    bool deAscii = false, deLow = false, deRO = false;
    int deFrom = S_MAIN;
    std::string deFind;
    void openDE(const std::wstring& p0, bool readOnly, int from) {
        std::wstring p = A.fullPath(p0);
        HANDLE h = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) {
            say(U8("Can't open " + W8(p)));
            return;
        }
        LARGE_INTEGER sz;
        GetFileSizeEx(h, &sz);
        if (sz.QuadPart > (64ll << 20)) {
            CloseHandle(h);
            say(U("The Disk Editor here takes files up to 64 MB"));
            return;
        }
        de.assign((size_t)sz.QuadPart, 0);
        DWORD got = 0;
        bool ok = de.empty() || (ReadFile(h, de.data(), (DWORD)de.size(), &got, nullptr) && got == de.size());
        CloseHandle(h);
        if (!ok) {
            say(U("The file couldn't be read"));
            return;
        }
        deOrig = de;
        dePath = p;
        deCur = deTop = 0;
        deLow = false;
        deRO = readOnly || (GetFileAttributesW(p.c_str()) & FILE_ATTRIBUTE_READONLY);
        deFrom = from;
        scr = S_DE;
    }
    bool deChanged() const { return de != deOrig; }
    int deRows() const { return std::max(1, H - 5); }
    void drawDE(Screen& s) {
        menuBar(s, {"~O~bject", "~E~dit", "~L~ink", "~V~iew", "~I~nfo", "~T~ools", "~Q~uit"}, "Disk Editor");
        s.fill(0, 1, W, 1, U' ', P->data);
        s.text(1, 1, U8("Object: File  " + W8(dePath) + (deRO ? "  (read only)" : "")), P->fill, W - 2);
        int rows = deRows();
        long long n = (long long)de.size();
        long long curRow = deCur / 16;
        if (curRow < deTop) deTop = curRow;
        if (curRow >= deTop + rows) deTop = curRow - rows + 1;
        int hx = 11, ax = hx + 16 * 3 + 2;
        for (int r = 0; r < rows; ++r) {
            long long off = (deTop + r) * 16;
            if (off > n || (off == n && n > 0)) break;
            char buf[16];
            snprintf(buf, sizeof buf, "%08llX:", off);
            s.text(1, 2 + r, buf, P->fill);
            for (int c = 0; c < 16; ++c) {
                long long i = off + c;
                if (i >= n) break;
                unsigned char b = de[i];
                bool ch = b != deOrig[i];
                uint8_t a = ch ? P->changed : P->data;
                char hx2[4];
                snprintf(hx2, sizeof hx2, "%02X", b);
                int px = hx + c * 3 + (c >= 8 ? 1 : 0);
                if (i == deCur && !deAscii) {
                    s.put(px, 2 + r, (char32_t)hx2[0], deLow ? a : P->cur);
                    s.put(px + 1, 2 + r, (char32_t)hx2[1], deLow ? P->cur : a);
                } else {
                    s.put(px, 2 + r, (char32_t)hx2[0], a);
                    s.put(px + 1, 2 + r, (char32_t)hx2[1], a);
                }
                char32_t g = b < 32 || b == 127 ? U'.' : b < 127 ? (char32_t)b : cp437(b);
                s.put(ax + 1 + c, 2 + r, g, i == deCur && deAscii ? P->cur : i == deCur ? AT(WHITE, CYAN) : a);
            }
        }
        if (n == 0) s.text(hx, 2, U("(the file is empty)"), P->fill);
        // the status line
        char st[160];
        snprintf(st, sizeof st, "Offset %s, hex %llX   Size %s bytes   %s%s", commas(deCur).c_str(), deCur, commas(n).c_str(),
                 deAscii ? "ASCII" : "Hex", deChanged() ? "   (changed - Ctrl+W writes)" : "");
        bar(s, H - 2, st, "");
        bottom(s, "Tab Hex/ASCII  Ctrl+W Write  Ctrl+U Undo  Ctrl+S Find  Ctrl+G Go to  F3 Open  Esc Quit");
    }
    static char32_t cp437(unsigned char b) {
        static const char32_t hi[128] = {
            0xC7, 0xFC, 0xE9, 0xE2, 0xE4, 0xE0, 0xE5, 0xE7, 0xEA, 0xEB, 0xE8, 0xEF, 0xEE, 0xEC, 0xC4, 0xC5, 0xC9, 0xE6, 0xC6, 0xF4, 0xF6, 0xF2,
            0xFB, 0xF9, 0xFF, 0xD6, 0xDC, 0xA2, 0xA3, 0xA5, 0x20A7, 0x192, 0xE1, 0xED, 0xF3, 0xFA, 0xF1, 0xD1, 0xAA, 0xBA, 0xBF, 0x2310, 0xAC, 0xBD,
            0xBC, 0xA1, 0xAB, 0xBB, 0x2591, 0x2592, 0x2593, 0x2502, 0x2524, 0x2561, 0x2562, 0x2556, 0x2555, 0x2563, 0x2551, 0x2557, 0x255D, 0x255C,
            0x255B, 0x2510, 0x2514, 0x2534, 0x252C, 0x251C, 0x2500, 0x253C, 0x255E, 0x255F, 0x255A, 0x2554, 0x2569, 0x2566, 0x2560, 0x2550, 0x256C,
            0x2567, 0x2568, 0x2564, 0x2565, 0x2559, 0x2558, 0x2552, 0x2553, 0x256B, 0x256A, 0x2518, 0x250C, 0x2588, 0x2584, 0x258C, 0x2590, 0x2580,
            0x3B1, 0xDF, 0x393, 0x3C0, 0x3A3, 0x3C3, 0xB5, 0x3C4, 0x3A6, 0x398, 0x3A9, 0x3B4, 0x221E, 0x3C6, 0x3B5, 0x2229, 0x2261, 0xB1, 0x2265,
            0x2264, 0x2320, 0x2321, 0xF7, 0x2248, 0xB0, 0x2219, 0xB7, 0x221A, 0x207F, 0xB2, 0x25A0, 0xA0};
        return hi[b - 128];
    }
    bool deWrite() {
        HANDLE h = CreateFileW(dePath.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        if (h == INVALID_HANDLE_VALUE) {
            say(U("The file can't be written (in use, or read only)"));
            return false;
        }
        DWORD put = 0;
        bool ok = de.empty() || (WriteFile(h, de.data(), (DWORD)de.size(), &put, nullptr) && put == de.size());
        CloseHandle(h);
        if (!ok) {
            say(U("Writing failed"));
            return false;
        }
        deOrig = de;
        say(U("Changes written"));
        return true;
    }
    void deLeave() {
        if (!deChanged()) {
            scr = deFrom;
            return;
        }
        askKey(U("Write the changes? (Y)es, (N)o - discard them, Esc to stay "), [this](char32_t c) {
            if (c == U'Y') {
                if (deWrite()) scr = deFrom;
            } else if (c == U'N') {
                de = deOrig;
                scr = deFrom;
            }
        });
    }
    void deKey(const Key& k) {
        long long n = (long long)de.size();
        long long last = std::max(0LL, n - 1);
        int rows = deRows();
        auto go = [&](long long v) {
            deCur = std::clamp(v, 0LL, last);
            deLow = false;
        };
        if (k.ctrl && !k.alt) {
            switch (k.vk) {
                case 'W':
                    eatChar = true;
                    if (deRO) say(U("Read only: the file can't be changed here"));
                    else if (!deChanged()) say(U("Nothing has changed"));
                    else askYN(U("Write the changes to the file? "), [this](bool y) {
                        if (y) deWrite();
                    });
                    return;
                case 'U': eatChar = true; de = deOrig; say(U("Changes undone")); return;
                case 'S':
                    eatChar = true;
                    ask(U("Find (text, or hex like 4D 5A): "), U8(deFind), [this](const std::u32string& v) { deSearch(S8(v)); });
                    return;
                case 'G':
                    eatChar = true;
                    ask(U("Go to offset (decimal, or hex with h or 0x): "), U"", [this](const std::u32string& v) {
                        std::string t = S8(v);
                        long long o = 0;
                        try {
                            if (t.size() > 2 && t[0] == '0' && (t[1] == 'x' || t[1] == 'X')) o = std::stoll(t.substr(2), nullptr, 16);
                            else if (!t.empty() && (t.back() == 'h' || t.back() == 'H')) o = std::stoll(t.substr(0, t.size() - 1), nullptr, 16);
                            else o = std::stoll(t);
                        } catch (...) {
                            say(U("That isn't an offset"));
                            return;
                        }
                        deCur = std::clamp(o, 0LL, std::max(0LL, (long long)de.size() - 1));
                    });
                    return;
                case VK_HOME: go(0); return;
                case VK_END: go(last); return;
            }
        }
        switch (k.vk) {
            case VK_LEFT: go(deCur - 1); return;
            case VK_RIGHT: go(deCur + 1); return;
            case VK_UP: go(deCur - 16); return;
            case VK_DOWN: go(deCur + 16); return;
            case VK_PRIOR: deTop = std::max(0LL, deTop - rows); go(deCur - 16LL * rows); return;
            case VK_NEXT: deTop += rows; go(deCur + 16LL * rows); return;
            case VK_HOME: go(deCur - deCur % 16); return;
            case VK_END: go(deCur - deCur % 16 + 15); return;
            case VK_TAB: eatChar = true; deAscii = !deAscii; deLow = false; return;
            case VK_ESCAPE: eatChar = true; deLeave(); return;
        }
        if (k.vk == FK(3)) askFile(U("File to edit: "), [this](const std::wstring& p) {
            if (deChanged()) {
                say(U("Write (Ctrl+W) or undo (Ctrl+U) the changes first"));
                return;
            }
            openDE(p, false, deFrom);
        });
    }
    void deChar(char32_t c) {
        if (de.empty()) return;
        if (deRO) {
            say(U("Read only: the file can't be changed here"));
            return;
        }
        if (deAscii) {
            if (c < 32 || c > 255) return;
            de[deCur] = (unsigned char)c;
            deCur = std::min<long long>(deCur + 1, (long long)de.size() - 1);
            return;
        }
        int v = c >= U'0' && c <= U'9' ? (int)(c - U'0') : (c >= U'a' && c <= U'f') ? (int)(c - U'a' + 10) : (c >= U'A' && c <= U'F') ? (int)(c - U'A' + 10) : -1;
        if (v < 0) return;
        unsigned char& b = de[deCur];
        if (!deLow) {
            b = (unsigned char)((v << 4) | (b & 0x0F));
            deLow = true;
        } else {
            b = (unsigned char)((b & 0xF0) | v);
            deLow = false;
            deCur = std::min<long long>(deCur + 1, (long long)de.size() - 1);
        }
    }
    void deSearch(const std::string& t) {
        deFind = t;
        std::vector<unsigned char> pat;
        // hex bytes if it's all pairs of hex digits
        bool hex = !t.empty();
        std::string digits;
        for (char c : t) {
            if (c == ' ') continue;
            if (!isxdigit((unsigned char)c)) hex = false;
            digits += c;
        }
        if (hex && digits.size() % 2 == 0 && t.find(' ') != std::string::npos) {
            for (size_t i = 0; i < digits.size(); i += 2) pat.push_back((unsigned char)std::stoi(digits.substr(i, 2), nullptr, 16));
        } else pat.assign(t.begin(), t.end());
        if (pat.empty()) return;
        auto low = [](unsigned char c) { return (unsigned char)(c >= 'A' && c <= 'Z' ? c + 32 : c); };
        size_t n = de.size();
        for (size_t k = 1; k <= n; ++k) {
            size_t i = (size_t)(deCur + k) % n;
            if (i + pat.size() > n) continue;
            bool ok = true;
            for (size_t j = 0; j < pat.size() && ok; ++j) ok = low(de[i + j]) == low(pat[j]);
            if (ok) {
                deCur = (long long)i;
                deLow = false;
                say(U8("Found at offset " + commas(i)));
                return;
            }
        }
        say(U("Not found"));
    }
    static std::string S8(const std::u32string& s) { return toUtf8(s); }

    // ---------------------------------------------------------------- File Find
    FindJob find;
    Field ffName, ffText, ffWhere;
    int ffFocus = 0;          // 0..2 the fields, 3 the list
    int ffSel = 0, ffTop = 0;
    bool ffSub = true;
    void startFF() {
        if (ffWhere.text.empty()) {
            ffName.set(U"*.*");
            ffWhere.set(fromW(A.cwd()));
        }
        ffFocus = 0;
        ffName.fresh = true;
        scr = S_FF;
    }
    // the list as shown: directory headings and files
    struct FFRow {
        int file;   // -1: a directory heading
        std::wstring dir;
    };
    std::vector<FFRow> ffRows() const {
        std::vector<FFRow> r;
        std::wstring dir;
        for (int i = 0; i < (int)find.found.size(); ++i) {
            if (find.found[i].dir != dir) {
                dir = find.found[i].dir;
                r.push_back({-1, dir});
            }
            r.push_back({i, dir});
        }
        return r;
    }
    void drawField(Screen& s, int x, int y, int w, const std::string& label, Field& f, bool on) {
        s.text(x, y, U8(label), P->dlg);
        int fx = x + (int)label.size() + 1;
        int fw = w - (int)label.size() - 1;
        uint8_t a = on ? AT(WHITE, BLACK) : AT(BLACK, CYAN);
        if (N.mono) a = on ? AT(WHITE, BLACK) : AT(BLACK, LIGHTGRAY);
        s.fill(fx, y, fw, 1, U' ', a);
        int sc = std::max(0, f.cur - fw + 1);
        s.text(fx, y, f.text.substr(std::min<size_t>(sc, f.text.size())), on && f.fresh ? AT(BLACK, CYAN) : a, fw);
        if (on && pr.type == Prompt::NONE) {
            s.curOn = true;
            s.curX = fx + f.cur - sc;
            s.curY = y;
        }
    }
    void drawFF(Screen& s) {
        menuBar(s, {"~S~earch", "~L~ist", "~Q~uit"}, "File Find");
        int dw = std::min(W - 2, 78), dx = (W - dw) / 2;
        dialog(s, dx, 1, dw, 6, "");
        drawField(s, dx + 4, 2, dw - 8, "File Name: ", ffName, ffFocus == 0);
        drawField(s, dx + 4, 3, dw - 8, "Containing:", ffText, ffFocus == 1);
        drawField(s, dx + 4, 4, dw - 26, "Where:     ", ffWhere, ffFocus == 2);
        s.text(dx + dw - 20, 4, U8(std::string(ffSub ? "[x]" : "[ ]") + " Subdirectories"), P->dlg);
        // the list
        int ly = 8, lh = H - ly - 3;
        dialog(s, dx, ly - 1, dw, lh + 2, find.running ? "Searching" : "Files Found");
        auto r = ffRows();
        ffSel = std::clamp(ffSel, 0, std::max(0, (int)r.size() - 1));
        if (!r.empty() && r[ffSel].file < 0 && ffSel + 1 < (int)r.size()) ++ffSel;
        if (ffSel < ffTop) ffTop = ffSel > 0 && r[ffSel - 1].file < 0 ? ffSel - 1 : ffSel;
        if (ffSel >= ffTop + lh) ffTop = ffSel - lh + 1;
        int w = dw - 6;
        for (int i = 0; i < lh && ffTop + i < (int)r.size(); ++i) {
            const FFRow& row = r[ffTop + i];
            int y = ly + i;
            if (row.file < 0) {
                s.text(dx + 3, y, U8(W8(row.dir)), P->title, w);
                continue;
            }
            const FoundFile& f = find.found[row.file];
            bool on = ffTop + i == ffSel && ffFocus == 3;
            uint8_t a = on ? P->sel : P->dlg;
            s.fill(dx + 3, y, w, 1, U' ', a);
            std::string line = "   " + padR(W8(f.name), w - 37) + padL(commas(f.size), 14) + "  " + dosDate(f.mtime);
            s.text(dx + 3, y, U8(line), a, w);
        }
        std::string st;
        if (find.running) st = "Searching " + W8(find.current);
        else st = commas(find.found.size()) + " file(s) found in " + commas(find.scannedDirs) + " directories";
        bar(s, H - 2, st, "");
        if (ffFocus == 3) bottom(s, "Enter Edit  G Go to dir  V View text  F Fields  Esc " + std::string(find.running ? "Stop" : "Quit"));
        else bottom(s, "Enter Start search   Tab Next field   Space Subdirectories (on Where)   Esc Quit");
    }
    void ffStart() {
        find.stop();
        find.specs = toW(ffName.text.empty() ? U"*.*" : ffName.text);
        std::string t = S8(ffText.text);
        for (auto& c : t) c = (char)((c >= 'A' && c <= 'Z') ? c + 32 : c);
        find.text = t;
        std::wstring w = toW(ffWhere.text);
        if (w.empty()) w = A.cwd();
        w = A.fullPath(w);
        if (w.size() == 2 && w[1] == L':') w += L"\\";
        find.where = w;
        find.subdirs = ffSub;
        find.begin();
        ffSel = ffTop = 0;
        ffFocus = 3;
    }
    void ffKey(const Key& k) {
        if (ffFocus < 3) {
            Field& f = ffFocus == 0 ? ffName : ffFocus == 1 ? ffText : ffWhere;
            switch (k.vk) {
                case VK_TAB:
                case VK_DOWN:
                    eatChar = true;
                    ffFocus = k.shift ? (ffFocus + 2) % 3 : (ffFocus + 1) % 3;
                    if (k.vk == VK_DOWN && ffFocus == 0 && !find.found.empty()) ffFocus = 3;
                    return;
                case VK_UP: ffFocus = (ffFocus + 2) % 3; return;
                case VK_RETURN: eatChar = true; ffStart(); return;
                case VK_ESCAPE: eatChar = true; find.stop(); back(); return;
            }
            f.key(k);
            return;
        }
        auto r = ffRows();
        auto moveTo = [&](int i, int dir) {
            i = std::clamp(i, 0, std::max(0, (int)r.size() - 1));
            while (i >= 0 && i < (int)r.size() && r[i].file < 0) i += dir;
            if (i >= 0 && i < (int)r.size()) ffSel = i;
        };
        int lh = H - 11;
        switch (k.vk) {
            case VK_UP: moveTo(ffSel - 1, -1); return;
            case VK_DOWN: moveTo(ffSel + 1, 1); return;
            case VK_PRIOR: moveTo(ffSel - lh, -1); return;
            case VK_NEXT: moveTo(ffSel + lh, 1); return;
            case VK_HOME: moveTo(0, 1); return;
            case VK_END: moveTo((int)r.size() - 1, -1); return;
            case VK_TAB: eatChar = true; ffFocus = 0; return;
            case VK_ESCAPE:
                eatChar = true;
                if (find.running) {
                    find.stop();
                    say(U("Search stopped"));
                } else back();
                return;
            case VK_RETURN:
                eatChar = true;
                if (!r.empty() && r[ffSel].file >= 0) {
                    const FoundFile& f = find.found[r[ffSel].file];
                    openDE(joinPath(f.dir, f.name), false, S_FF);
                }
                return;
        }
    }
    void ffChar(char32_t c) {
        if (ffFocus < 3) {
            if (ffFocus == 2 && c == U' ' && ffWhere.fresh) {
                ffSub = !ffSub;
                return;
            }
            Field& f = ffFocus == 0 ? ffName : ffFocus == 1 ? ffText : ffWhere;
            f.ch(c);
            return;
        }
        c = upc(c);
        auto r = ffRows();
        if (r.empty() || r[ffSel].file < 0) {
            if (c == U'F') ffFocus = 0;
            return;
        }
        const FoundFile& f = find.found[r[ffSel].file];
        if (c == U'G') {
            SetCurrentDirectoryW(f.dir.c_str());
            say(U8("Current directory: " + W8(f.dir)));
        } else if (c == U'V') {
            std::wstring err;
            if (A.open(joinPath(f.dir, f.name), 0, err)) say(U8("Opened in RetroWrite - switch looks to edit it as a document"));
            else error(err);
        } else if (c == U'F') ffFocus = 0;
    }

    // ---------------------------------------------------------------- UnErase
    RecycleBin binList;
    int ueSel = 0, ueTop = 0;
    void startUE() {
        if (!binList.open((HWND)A.hwnd)) say(U8(binList.err));
        ueSel = ueTop = 0;
        scr = S_UE;
    }
    void drawUE(Screen& s) {
        menuBar(s, {"~F~ile", "~S~earch", "~O~ptions", "~Q~uit"}, "UnErase");
        int dw = std::min(W - 2, 78), dx = (W - dw) / 2, dh = H - 3;
        dialog(s, dx, 1, dw, dh, "Erased Files - Recycle Bin");
        int w = dw - 6, x = dx + 3;
        int nw = std::max(12, std::min(26, w - 11 - 2 - 21 - 20));
        int fw = w - nw - 11 - 2 - 21;
        s.text(x, 2, U8(padR("Name", nw) + padL("Size", 11) + "  " + padR("Erased", 21) + "Came from"), P->title, w);
        int lh = dh - 4;
        int n = (int)binList.items.size();
        ueSel = std::clamp(ueSel, 0, std::max(0, n - 1));
        if (ueSel < ueTop) ueTop = ueSel;
        if (ueSel >= ueTop + lh) ueTop = ueSel - lh + 1;
        for (int i = 0; i < lh && ueTop + i < n; ++i) {
            const BinItem& it = binList.items[ueTop + i];
            bool on = ueTop + i == ueSel;
            uint8_t a = on ? P->sel : P->dlg;
            s.fill(x, 3 + i, w, 1, U' ', a);
            std::string size = it.bytes ? commas(it.bytes) : W8(it.size);
            std::string from = W8(it.from);
            if ((int)from.size() > fw) from = "..." + from.substr(from.size() - std::max(1, fw - 3));
            std::string line = padR(W8(it.name), nw - 1) + " " + padL(size, 11) + "  " + padR(W8(it.deleted), 20) + " " + from;
            s.text(x, 3 + i, U8(line), a, w);
        }
        if (n == 0 && binList.err.empty()) s.text(x, 4, U("The Recycle Bin is empty: no erased files to recover."), P->dlg, w);
        bar(s, H - 2, commas(n) + " erased file(s)" + (n ? "   " + W8(binList.items[ueSel].name) : std::string()), "");
        bottom(s, "U UnErase   Enter View   R Reread   Esc Quit");
    }
    void ueKey(const Key& k) {
        int n = (int)binList.items.size(), lh = H - 7;
        switch (k.vk) {
            case VK_UP: ueSel = std::max(0, ueSel - 1); return;
            case VK_DOWN: ueSel = std::min(std::max(0, n - 1), ueSel + 1); return;
            case VK_PRIOR: ueSel = std::max(0, ueSel - lh); return;
            case VK_NEXT: ueSel = std::min(std::max(0, n - 1), ueSel + lh); return;
            case VK_HOME: ueSel = 0; return;
            case VK_END: ueSel = std::max(0, n - 1); return;
            case VK_ESCAPE: eatChar = true; binList.clear(); back(); return;
            case VK_RETURN:
                eatChar = true;
                if (n && !binList.items[ueSel].path.empty()) {
                    if (GetFileAttributesW(binList.items[ueSel].path.c_str()) & FILE_ATTRIBUTE_DIRECTORY) say(U("That's a directory: UnErase it to see its files"));
                    else openDE(binList.items[ueSel].path, true, S_UE);
                }
                return;
        }
    }
    void ueChar(char32_t c) {
        c = upc(c);
        if (c == U'R') {
            binList.open((HWND)A.hwnd);
            return;
        }
        if (c != U'U' || binList.items.empty()) return;
        BinItem it = binList.items[ueSel];
        std::string e;
        if (binList.restore((HWND)A.hwnd, ueSel, e)) {
            binList.open((HWND)A.hwnd);
            say(U8(W8(it.name) + " is back in " + W8(it.from)));
        } else say(U8(e));
    }

    // ---------------------------------------------------------------- NCD
    DirTree tree;
    std::vector<int> tOrder, tRow;       // DFS order; each node's row
    std::vector<std::vector<int>> tRows; // the nodes on each row
    size_t treeShown = 0;
    int tSel = 0, tTop = 0, tLeft = 0;
    std::u32string speed;
    static const int kCol = 16;          // columns per level: connector 3 + name 13
    void startNCD(const std::wstring& drive) {
        if (tree.n.empty() || upW(tree.n[0].name) != upW(drive)) {
            tree.start(drive);
            tSel = 0;
        }
        speed.clear();
        layoutTree();
        // the current directory is selected as soon as the scan finds it
        tWant = upW(A.cwd());
        tSeen = 0;
        findWanted();
        scr = S_NCD;
    }
    std::wstring tWant;
    size_t tSeen = 0;
    void findWanted() {
        if (tWant.empty()) return;
        for (; tSeen < tree.n.size(); ++tSeen)
            if (upW(tree.path((int)tSeen)) == tWant) {
                tSel = (int)tSeen;
                tWant.clear();
                return;
            }
    }
    void layoutTree() {
        findWanted();
        treeShown = tree.n.size();
        tree.order(tOrder);
        tRow.assign(tree.n.size(), 0);
        tRows.clear();
        int next = 0;
        for (int i : tOrder) {
            const DirNode& d = tree.n[i];
            if (d.parent >= 0 && tree.n[d.parent].kids[0] == i) tRow[i] = tRow[d.parent];
            else tRow[i] = next;
            next = std::max(next, tRow[i] + 1);
            if ((int)tRows.size() <= tRow[i]) tRows.resize(tRow[i] + 1);
            tRows[tRow[i]].push_back(i);
        }
    }
    void drawNCD(Screen& s) {
        bar(s, 0, "Norton Change Directory", tree.done ? commas(tree.n.size()) + " directories" : "Reading the disk... " + commas(tree.n.size()));
        int y0 = 2, rows = H - 6;
        if (tree.n.empty()) return;
        tSel = std::clamp(tSel, 0, (int)tree.n.size() - 1);
        int r = tRow[tSel], d = tree.n[tSel].depth;
        if (r < tTop) tTop = r;
        if (r >= tTop + rows) tTop = r - rows + 1;
        int cols = std::max(1, (W - 2) / kCol);
        if (d < tLeft) tLeft = d;
        if (d >= tLeft + cols) tLeft = d - cols + 1;
        for (int y = 0; y < rows && tTop + y < (int)tRows.size(); ++y) {
            for (int i : tRows[tTop + y]) {
                const DirNode& nd = tree.n[i];
                int x = 1 + (nd.depth - tLeft) * kCol;
                if (x + kCol <= 0 || x >= W) continue;
                // the connector from the parent
                if (nd.parent >= 0) {
                    const auto& sib = tree.n[nd.parent].kids;
                    bool first = sib[0] == i, last = sib.back() == i;
                    const char32_t* c = first ? (last ? U"───" : U"─┬─") : (last ? U" └─" : U" ├─");
                    s.text(x, y0 + y, c, P->fill);
                    if (first) {
                        // on from the end of the parent's name
                        const DirNode& pn = tree.n[nd.parent];
                        int pl = nd.parent == 0 ? 3 : std::min((int)pn.name.size(), kCol - 4);
                        int px = 1 + (pn.depth - tLeft) * kCol + 3 + pl;
                        for (int xx = std::max(0, px); xx < x; ++xx) s.put(xx, y0 + y, 0x2500, P->fill);
                    }
                    // the vertical line down to the next sibling
                    if (!last) {
                        size_t k = std::find(sib.begin(), sib.end(), i) - sib.begin();
                        int r2 = tRow[sib[k + 1]];
                        for (int yy = tRow[i] + 1; yy < r2; ++yy)
                            if (yy >= tTop && yy < tTop + rows) s.put(x + 1, y0 + yy - tTop, 0x2502, P->fill);
                    }
                }
                std::u32string nm = i == 0 ? fromW(nd.name.substr(0, 2) + L"\\") : fromW(nd.name);
                if ((int)nm.size() > kCol - 4) nm = nm.substr(0, kCol - 5) + U"…";
                bool on = i == tSel;
                s.text(x + 3, y0 + y, nm, on ? P->cur : P->data);
            }
        }
        // speed search and the path
        s.fill(0, H - 3, W, 1, U' ', P->desk);
        s.text(1, H - 3, U("Speed search: "), P->fill);
        s.text(15, H - 3, speed + U"_", AT(WHITE, BLACK));
        bar(s, H - 2, W8(tree.path(tSel)), "");
        bottom(s, "Enter Change  F2 Reread  F3 Drive  F6 Rename  F7 Mkdir  F8 Remove  Esc Quit");
    }
    void ncdMove(int dRow) {
        if (tree.n.empty()) return;
        int r = tRow[tSel], d = tree.n[tSel].depth;
        int nr = r + dRow;
        while (nr >= 0 && nr < (int)tRows.size()) {
            // the node on that row nearest this one's column
            int best = -1, bd = 1 << 30;
            for (int i : tRows[nr]) {
                int dd = std::abs(tree.n[i].depth - d);
                if (dd < bd) bd = dd, best = i;
            }
            if (best >= 0) {
                tSel = best;
                return;
            }
            nr += dRow;
        }
    }
    void ncdSpeed() {
        if (speed.empty()) return;
        std::wstring want = upW(toW(speed));
        int n = (int)tOrder.size();
        int at = (int)(std::find(tOrder.begin(), tOrder.end(), tSel) - tOrder.begin());
        for (int k = 0; k < n; ++k) {
            int i = tOrder[(at + k) % n];
            if (i > 0 && upW(tree.n[i].name).compare(0, want.size(), want) == 0) {
                tSel = i;
                return;
            }
        }
        speed.pop_back();   // nothing starts that way: the letter isn't taken
    }
    void ncdKey(const Key& k) {
        if (tree.n.empty()) return;
        tWant.clear();
        switch (k.vk) {
            case VK_UP: speed.clear(); ncdMove(-1); return;
            case VK_DOWN: speed.clear(); ncdMove(1); return;
            case VK_PRIOR: speed.clear(); ncdMove(-(H - 7)); return;
            case VK_NEXT: speed.clear(); ncdMove(H - 7); return;
            case VK_LEFT: speed.clear(); if (tree.n[tSel].parent >= 0) tSel = tree.n[tSel].parent; return;
            case VK_RIGHT: speed.clear(); if (!tree.n[tSel].kids.empty()) tSel = tree.n[tSel].kids[0]; return;
            case VK_HOME: speed.clear(); tSel = 0; return;
            case VK_BACK: eatChar = true; if (!speed.empty()) speed.pop_back(); return;
            case VK_ESCAPE: eatChar = true; back(); return;
            case VK_RETURN: {
                eatChar = true;
                if (k.ctrl) {
                    // the next match for the same letters
                    if (!speed.empty()) {
                        int keep = tSel;
                        int at = (int)(std::find(tOrder.begin(), tOrder.end(), tSel) - tOrder.begin());
                        tSel = tOrder[(at + 1) % tOrder.size()];
                        std::u32string sp = speed;
                        ncdSpeed();
                        if (speed != sp) {
                            speed = sp;
                            tSel = keep;
                        }
                    }
                    return;
                }
                std::wstring p = tree.path(tSel);
                if (SetCurrentDirectoryW(p.c_str())) {
                    back();
                    say(U8("Current directory: " + W8(p)));
                } else say(U("Can't change to that directory"));
                return;
            }
        }
        if (k.vk == FK(2)) {
            tree.start(tree.n[0].name);
            tSel = 0;
            layoutTree();
        } else if (k.vk == FK(3)) {
            ask(U("Drive: "), U"", [this](const std::u32string& v) {
                if (v.empty()) return;
                std::wstring d = std::wstring(1, (wchar_t)towupper((wchar_t)v[0])) + L":\\";
                if (GetDriveTypeW(d.c_str()) <= DRIVE_NO_ROOT_DIR) {
                    say(U("There's no such drive"));
                    return;
                }
                tree.start(d);
                tSel = 0;
                layoutTree();
            });
        } else if (k.vk == FK(6)) {
            if (tSel == 0) return;
            ask(U("Rename to: "), fromW(tree.n[tSel].name), [this](const std::u32string& v) {
                std::wstring from = tree.path(tSel), to = joinPath(parentOf(from), toW(v));
                if (v.empty() || !MoveFileW(from.c_str(), to.c_str())) say(U("Can't rename that directory"));
                else tree.n[tSel].name = toW(v);
            });
        } else if (k.vk == FK(7)) {
            ask(U("Make directory: "), U"", [this](const std::u32string& v) {
                if (v.empty()) return;
                std::wstring p = joinPath(tree.path(tSel), toW(v));
                if (!CreateDirectoryW(p.c_str(), nullptr)) {
                    say(U("Can't make that directory"));
                    return;
                }
                DirNode d;
                d.name = toW(v);
                d.parent = tSel;
                d.depth = tree.n[tSel].depth + 1;
                d.scanned = true;
                int id = (int)tree.n.size();
                tree.n.push_back(d);
                auto& kids = tree.n[tSel].kids;
                kids.push_back(id);
                std::sort(kids.begin(), kids.end(), [this](int a, int b) { return upW(tree.n[a].name) < upW(tree.n[b].name); });
                layoutTree();
                tSel = id;
            });
        } else if (k.vk == FK(8)) {
            if (tSel == 0) return;
            std::wstring p = tree.path(tSel);
            askYN(U8("Remove " + W8(p) + "? "), [this, p](bool y) {
                if (!y) return;
                if (!RemoveDirectoryW(p.c_str())) {
                    say(U("Only an empty directory can be removed"));
                    return;
                }
                int par = tree.n[tSel].parent;
                auto& kids = tree.n[par].kids;
                kids.erase(std::remove(kids.begin(), kids.end(), tSel), kids.end());
                tSel = par;
                layoutTree();
            });
        }
    }
    void ncdChar(char32_t c) {
        if (c <= 32 || tree.n.empty()) return;
        tWant.clear();
        speed += c;
        ncdSpeed();
    }

    // ---------------------------------------------------------------- drive choice (NDD, Speed Disk)
    std::vector<std::wstring> drives;
    int drvSel = 0;
    bool choosing = false, ndSurface = false;
    void listDrives() {
        drives.clear();
        DWORD mask = GetLogicalDrives();
        for (int i = 2; i < 26; ++i) {   // A: and B: would be floppies
            if (!(mask & (1u << i))) continue;
            wchar_t root[4] = {(wchar_t)(L'A' + i), L':', L'\\', 0};
            UINT t = GetDriveTypeW(root);
            if (t == DRIVE_FIXED || t == DRIVE_REMOVABLE || t == DRIVE_RAMDISK) drives.push_back(root);
        }
        if (drives.empty()) drives.push_back(L"C:\\");
        drvSel = 0;
        std::wstring c = driveOf(A.cwd());
        for (int i = 0; i < (int)drives.size(); ++i)
            if (drives[i] == c) drvSel = i;
        choosing = true;
    }
    void drawDriveChoice(Screen& s, const std::string& title, const std::string& what, bool surfaceBox) {
        int dw = 48, dh = (int)drives.size() + 7 + (surfaceBox ? 2 : 0);
        int dx = (W - dw) / 2, dy = (H - dh) / 2;
        dialog(s, dx, dy, dw, dh, title);
        s.text(dx + 4, dy + 2, U8(what), P->dlg);
        for (int i = 0; i < (int)drives.size(); ++i) {
            bool on = i == drvSel;
            uint8_t a = on ? P->sel : P->dlg;
            s.fill(dx + 6, dy + 4 + i, 10, 1, U' ', a);
            s.text(dx + 8, dy + 4 + i, U8(W8(drives[i].substr(0, 2))), a);
            UINT t = GetDriveTypeW(drives[i].c_str());
            s.text(dx + 18, dy + 4 + i, U8(driveTypeName(t)), P->dim);
        }
        if (surfaceBox)
            s.text(dx + 6, dy + 5 + (int)drives.size(), U8(std::string(ndSurface ? "[x]" : "[ ]") + " Surface test - read every file (S)"), P->dlg);
    }
    bool driveKey(const Key& k, std::function<void(const std::wstring&)> go) {
        switch (k.vk) {
            case VK_UP: drvSel = std::max(0, drvSel - 1); return true;
            case VK_DOWN: drvSel = std::min((int)drives.size() - 1, drvSel + 1); return true;
            case VK_ESCAPE: eatChar = true; choosing = false; back(); return true;
            case VK_RETURN:
                eatChar = true;
                choosing = false;
                go(drives[drvSel]);
                return true;
        }
        return false;
    }
    bool driveChar(char32_t c) {
        c = upc(c);
        for (int i = 0; i < (int)drives.size(); ++i)
            if ((char32_t)drives[i][0] == c) {
                drvSel = i;
                return true;
            }
        return false;
    }

    // ---------------------------------------------------------------- Disk Doctor
    DoctorJob doctor;
    int ndTop = 0;
    void startNDD() {
        listDrives();
        ndSurface = false;
        scr = S_NDD;
    }
    void drawNDD(Screen& s) {
        bar(s, 0, "Norton Disk Doctor", "");
        if (choosing) {
            drawDriveChoice(s, "Diagnose", "Select the drive to diagnose:", true);
            bottom(s, "Enter Diagnose   S Surface test   Esc Cancel");
            return;
        }
        static const char* names[] = {"Volume information", "Boot record", "File allocation", "Directory structure", "Surface test"};
        static const char* stateText[] = {"", "Testing...", "No problems found", "Problems found", "Skipped"};
        int dw = std::min(W - 4, 74), dx = (W - dw) / 2;
        if (doctor.running) {
            int dh = 12, dy = (H - dh) / 2;
            dialog(s, dx, dy, dw, dh, "Diagnosing Drive " + W8(doctor.drive.substr(0, 2)));
            for (int t = 0; t < DoctorJob::T_COUNT; ++t) {
                int st = doctor.state[t];
                bool now = t == doctor.test;
                s.text(dx + 6, dy + 2 + t, now ? U"\u25BA" : st == 2 ? U"\u221A" : st == 3 ? U"!" : st == 4 ? U"-" : U" ", now ? P->hot : P->good);
                s.text(dx + 8, dy + 2 + t, U8(padR(names[t], 24)), now ? P->title : P->dlg);
                s.text(dx + 34, dy + 2 + t, U8(stateText[now ? 1 : st]), st == 3 ? P->bad : P->dim);
            }
            std::string cur;
            if (doctor.test == DoctorJob::T_DIRS)
                cur = commas(doctor.nDirs) + " directories, " + commas(doctor.nFiles) + " files: " + W8(doctor.currentFile);
            else if (doctor.test == DoctorJob::T_SURFACE) {
                double f = doctor.files.empty() ? 1 : doctor.fileIdx / (double)doctor.files.size();
                int bw = dw - 12;
                s.fill(dx + 6, dy + 9, (int)(bw * f), 1, 0x2588, P->title);
                s.fill(dx + 6 + (int)(bw * f), dy + 9, bw - (int)(bw * f), 1, 0x2591, P->dim);
                cur = bytesText(doctor.readBytes) + " read: " + W8(doctor.currentFile);
            }
            s.text(dx + 6, dy + 8, U8(cur), P->dim, dw - 12);
            bottom(s, "Esc Stop");
            return;
        }
        // the report
        int dh = H - 4, dy = 2;
        dialog(s, dx, dy, dw, dh, "Disk Doctor Report - Drive " + W8(doctor.drive.substr(0, 2)));
        bool problems = false;
        for (int t = 0; t < DoctorJob::T_COUNT; ++t) problems |= doctor.state[t] == 3;
        s.text(dx + 4, dy + 2, U8(problems ? "Norton Disk Doctor found the problems listed below." : "Norton Disk Doctor found no problems on this drive."),
               problems ? P->bad : P->good, dw - 8);
        std::vector<std::string> lines;
        for (auto& r : doctor.report) {
            std::vector<std::string> w;
            wrap(r, dw - 10, w);
            for (size_t i = 0; i < w.size(); ++i) lines.push_back((i ? "    " : "") + w[i]);
        }
        int lh = dh - 6;
        ndTop = std::clamp(ndTop, 0, std::max(0, (int)lines.size() - lh));
        for (int i = 0; i < lh && ndTop + i < (int)lines.size(); ++i) s.text(dx + 4, dy + 4 + i, U8(lines[ndTop + i]), P->dlg, dw - 8);
        bottom(s, "Esc Done   Up/Down Scroll   Nothing on the disk was changed");
    }
    void nddKey(const Key& k) {
        if (choosing) {
            driveKey(k, [this](const std::wstring& d) {
                doctor.begin(d, ndSurface);
                ndTop = 0;
            });
            return;
        }
        if (doctor.running) {
            if (k.vk == VK_ESCAPE) {
                eatChar = true;
                doctor.stop();
                doctor.report.push_back("Stopped before the end.");
            }
            return;
        }
        switch (k.vk) {
            case VK_UP: --ndTop; return;
            case VK_DOWN: ++ndTop; return;
            case VK_ESCAPE:
            case VK_RETURN: eatChar = true; back(); return;
        }
    }
    void nddChar(char32_t c) {
        if (!choosing) return;
        if (upc(c) == U'S') ndSurface = !ndSurface;
        else driveChar(c);
    }

    // ---------------------------------------------------------------- Speed Disk
    FragJob frag;
    std::wstring sdDrive;
    int frSel = 0, frTop = 0;
    unsigned long long sdTotal = 0, sdFree = 0, sdCluster = 0;
    void startSD() {
        listDrives();
        scr = S_SD;
    }
    void sdBegin(const std::wstring& d) {
        sdDrive = d;
        ULARGE_INTEGER a, tot, fr;
        sdTotal = sdFree = 0;
        if (GetDiskFreeSpaceExW(d.c_str(), &a, &tot, &fr)) sdTotal = tot.QuadPart, sdFree = fr.QuadPart;
        DWORD spc = 0, bps = 0, fc = 0, tc = 0;
        sdCluster = GetDiskFreeSpaceW(d.c_str(), &spc, &bps, &fc, &tc) ? (unsigned long long)spc * bps : 0;
        frag.map.clear();
        std::wstring root = N.fragRoot.empty() || driveOf(N.fragRoot) != d ? (driveOf(A.cwd()) == d ? A.cwd() : d) : N.fragRoot;
        frag.begin(root);
    }
    void drawSD(Screen& s) {
        bar(s, 0, "Speed Disk", sdDrive.empty() ? "" : "Drive " + W8(sdDrive.substr(0, 2)));
        if (choosing) {
            drawDriveChoice(s, "Speed Disk", "Select the drive to look at:", false);
            bottom(s, "Enter Select   Esc Cancel");
            return;
        }
        // the map
        int mx = 1, my = 2, mw = W - 2, mh = std::max(3, H - 11);
        int cells = mw * mh;
        if ((int)frag.map.size() != cells) frag.readMap(sdDrive, cells);
        double usedFrac = sdTotal ? (sdTotal - sdFree) / (double)sdTotal : 0;
        for (int i = 0; i < cells; ++i) {
            bool used = frag.realMap ? frag.map[i] != 0 : i < (int)std::lround(cells * usedFrac);
            s.put(mx + i % mw, my + i / mw, used ? 0x25A0 : 0x2591, used ? P->fill : P->empty);
        }
        // the status panel
        int py = my + mh + 1, pw = W - 2;
        dialog(s, 0, py - 1, W, H - py, "");
        unsigned long long checked = frag.files - frag.unknown;
        double pct = checked ? 100.0 * (checked - frag.fragmented) / checked : 100.0;
        char line[200];
        snprintf(line, sizeof line, "Drive %s  %s, %s used, %s free, clusters of %s bytes", W8(sdDrive.substr(0, 2)).c_str(),
                 bytesText(sdTotal).c_str(), bytesText(sdTotal - sdFree).c_str(), bytesText(sdFree).c_str(), commas(sdCluster).c_str());
        s.text(3, py, U8(line), P->dlg, pw - 4);
        std::string tail = " " + commas(checked) + " files checked, " + commas(frag.fragmented) + " fragmented";
        char pc[32];
        snprintf(pc, sizeof pc, " - %.1f%% unfragmented", pct);
        tail += pc;
        std::string root = W8(frag.root);
        int room = pw - 4 - (int)tail.size() - 1;
        if ((int)root.size() > room) root = "..." + root.substr(root.size() - std::max(4, room - 3));
        snprintf(line, sizeof line, "%s:%s", root.c_str(), tail.c_str());
        s.text(3, py + 1, U8(line), P->dlg, pw - 4);
        std::string rec = frag.running ? "Checking the files..." :
                          pct >= 99 ? "Recommendation: the files are in good order. Optimization isn't needed." :
                          pct >= 90 ? "Recommendation: a little fragmentation. Windows' scheduled optimization takes care of it." :
                                      "Recommendation: optimize this drive - O opens Windows' Optimize Drives.";
        s.text(3, py + 2, U8(rec), P->title, pw - 4);
        s.text(3, py + 4, U8(frag.realMap ? "\u25A0 Used   \u2591 Unused   - the drive's cluster map" :
                                            "\u25A0 Used  \u2591 Unused   (from the totals: the cluster map needs admin rights)"),
               P->dim, pw - 4);
        bottom(s, "F Fragmentation report   D Folder to check   O Optimize (Windows)   Esc Quit");
    }
    void sdKey(const Key& k) {
        if (choosing) {
            driveKey(k, [this](const std::wstring& d) { sdBegin(d); });
            return;
        }
        if (k.vk == VK_ESCAPE) {
            eatChar = true;
            frag.running = false;
            back();
        }
    }
    void sdChar(char32_t c) {
        if (choosing) {
            driveChar(c);
            return;
        }
        c = upc(c);
        if (c == U'F') {
            frSel = frTop = 0;
            scr = S_FRAG;
        } else if (c == U'O') {
            HINSTANCE r = ShellExecuteW((HWND)A.hwnd, L"open", L"dfrgui.exe", nullptr, nullptr, SW_SHOWNORMAL);
            if ((INT_PTR)r <= 32) say(U("Windows' Optimize Drives isn't available here"));
        } else if (c == U'D') {
            ask(U("Check the files under: "), fromW(frag.root), [this](const std::u32string& v) {
                std::wstring p = A.fullPath(toW(v));
                if (!(GetFileAttributesW(p.c_str()) & FILE_ATTRIBUTE_DIRECTORY) || GetFileAttributesW(p.c_str()) == INVALID_FILE_ATTRIBUTES) {
                    say(U("That isn't a directory"));
                    return;
                }
                N.fragRoot = p;
                sdBegin(driveOf(p));
            });
        }
    }
    void drawFrag(Screen& s) {
        bar(s, 0, "Speed Disk - Fragmentation Report", W8(frag.root));
        int dw = W - 2, dh = H - 3;
        dialog(s, 1, 1, dw, dh, "Fragmented Files");
        int x = 4, w = dw - 6, lh = dh - 4;
        s.text(x, 2, U8(padR("File", w - 22) + padL("Size", 12) + padL("Pieces", 10)), P->title, w);
        int n = (int)frag.frag.size();
        frSel = std::clamp(frSel, 0, std::max(0, n - 1));
        if (frSel < frTop) frTop = frSel;
        if (frSel >= frTop + lh) frTop = frSel - lh + 1;
        for (int i = 0; i < lh && frTop + i < n; ++i) {
            const FragFile& f = frag.frag[frTop + i];
            bool on = frTop + i == frSel;
            uint8_t a = on ? P->sel : P->dlg;
            s.fill(x, 3 + i, w, 1, U' ', a);
            std::string p = W8(f.path);
            int pw = w - 22;
            if ((int)p.size() > pw) p = "..." + p.substr(p.size() - pw + 3);
            s.text(x, 3 + i, U8(padR(p, pw) + padL(bytesText(f.size), 12) + padL(commas(f.extents), 10)), a, w);
        }
        if (n == 0) s.text(x, 4, U8(frag.running ? "Checking..." : "No fragmented files: every file is in one piece."), P->dlg, w);
        bottom(s, "Esc Back");
    }
    void fragKey(const Key& k) {
        int n = (int)frag.frag.size(), lh = H - 7;
        switch (k.vk) {
            case VK_UP: frSel = std::max(0, frSel - 1); return;
            case VK_DOWN: frSel = std::min(std::max(0, n - 1), frSel + 1); return;
            case VK_PRIOR: frSel = std::max(0, frSel - lh); return;
            case VK_NEXT: frSel = std::min(std::max(0, n - 1), frSel + lh); return;
            case VK_ESCAPE:
            case VK_RETURN: eatChar = true; scr = S_SD; return;
        }
    }

    // ---------------------------------------------------------------- File Attributes
    struct FAEnt {
        std::wstring name;
        DWORD attr = 0;
        unsigned long long size = 0;
        FILETIME mtime{};
    };
    std::wstring faDir;
    std::vector<FAEnt> fa;
    int faSel = 0, faTop = 0;
    void startFA(const std::wstring& d) {
        faDir = d;
        fa.clear();
        WIN32_FIND_DATAW fd;
        HANDLE h = FindFirstFileExW(joinPath(d, L"*").c_str(), FindExInfoBasic, &fd, FindExSearchNameMatch, nullptr, 2);
        if (h != INVALID_HANDLE_VALUE) {
            do {
                if (fd.cFileName[0] == L'.' && fd.cFileName[1] == 0) continue;
                if (isDots(fd.cFileName) && parentOf(d) == d) continue;
                FAEnt e;
                e.name = fd.cFileName;
                e.attr = fd.dwFileAttributes;
                e.size = ((unsigned long long)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
                e.mtime = fd.ftLastWriteTime;
                fa.push_back(e);
            } while (FindNextFileW(h, &fd));
            FindClose(h);
        }
        std::sort(fa.begin(), fa.end(), [](const FAEnt& a, const FAEnt& b) {
            bool da = a.attr & FILE_ATTRIBUTE_DIRECTORY, db = b.attr & FILE_ATTRIBUTE_DIRECTORY;
            if (da != db) return da;
            if (a.name == L"..") return true;
            if (b.name == L"..") return false;
            return upW(a.name) < upW(b.name);
        });
        faSel = faTop = 0;
        scr = S_FA;
    }
    void drawFA(Screen& s) {
        bar(s, 0, "File Attributes", "");
        int dw = std::min(W - 2, 78), dx = (W - dw) / 2, dh = H - 3;
        dialog(s, dx, 1, dw, dh, W8(faDir));
        int x = dx + 3, w = dw - 6, lh = dh - 4;
        int nw = w - 46;
        s.text(x, 2, U8(padR("Name", nw) + padL("Size", 12) + "  " + padR("Date", 16) + " Arc R/O Sys Hid"), P->title, w);
        int n = (int)fa.size();
        faSel = std::clamp(faSel, 0, std::max(0, n - 1));
        if (faSel < faTop) faTop = faSel;
        if (faSel >= faTop + lh) faTop = faSel - lh + 1;
        for (int i = 0; i < lh && faTop + i < n; ++i) {
            const FAEnt& e = fa[faTop + i];
            bool on = faTop + i == faSel, dir = e.attr & FILE_ATTRIBUTE_DIRECTORY;
            uint8_t a = on ? P->sel : P->dlg;
            s.fill(x, 3 + i, w, 1, U' ', a);
            auto flag = [&](DWORD f, const char* t) { return std::string((e.attr & f) ? t : "   ") + " "; };
            std::string line = padR(W8(e.name), nw) + padL(dir ? "<DIR>" : commas(e.size), 12) + "  " + padR(e.name == L".." ? "" : dosDate(e.mtime), 16) +
                               " " + flag(FILE_ATTRIBUTE_ARCHIVE, "Arc") + flag(FILE_ATTRIBUTE_READONLY, "R/O") + flag(FILE_ATTRIBUTE_SYSTEM, "Sys") +
                               flag(FILE_ATTRIBUTE_HIDDEN, "Hid");
            s.text(x, 3 + i, U8(line), a, w);
        }
        bar(s, H - 2, commas(n) + " entries", "");
        bottom(s, "A Archive  R Read-only  S System  H Hidden  (turn on/off)  Enter Open dir  Esc Quit");
    }
    void faKey(const Key& k) {
        int n = (int)fa.size(), lh = H - 7;
        switch (k.vk) {
            case VK_UP: faSel = std::max(0, faSel - 1); return;
            case VK_DOWN: faSel = std::min(std::max(0, n - 1), faSel + 1); return;
            case VK_PRIOR: faSel = std::max(0, faSel - lh); return;
            case VK_NEXT: faSel = std::min(std::max(0, n - 1), faSel + lh); return;
            case VK_HOME: faSel = 0; return;
            case VK_END: faSel = std::max(0, n - 1); return;
            case VK_ESCAPE: eatChar = true; back(); return;
            case VK_BACK: eatChar = true; if (parentOf(faDir) != faDir) startFA(parentOf(faDir)); return;
            case VK_RETURN:
                eatChar = true;
                if (n && (fa[faSel].attr & FILE_ATTRIBUTE_DIRECTORY)) startFA(fa[faSel].name == L".." ? parentOf(faDir) : joinPath(faDir, fa[faSel].name));
                return;
        }
    }
    void faChar(char32_t c) {
        if (fa.empty()) return;
        c = upc(c);
        DWORD f = c == U'A' ? FILE_ATTRIBUTE_ARCHIVE : c == U'R' ? FILE_ATTRIBUTE_READONLY : c == U'S' ? FILE_ATTRIBUTE_SYSTEM : c == U'H' ? FILE_ATTRIBUTE_HIDDEN : 0;
        FAEnt& e = fa[faSel];
        if (!f || e.name == L"..") return;
        DWORD na = (e.attr ^ f) & (FILE_ATTRIBUTE_ARCHIVE | FILE_ATTRIBUTE_READONLY | FILE_ATTRIBUTE_SYSTEM | FILE_ATTRIBUTE_HIDDEN |
                                   FILE_ATTRIBUTE_NOT_CONTENT_INDEXED);
        if (!na) na = FILE_ATTRIBUTE_NORMAL;
        if (!SetFileAttributesW(joinPath(faDir, e.name).c_str(), na)) {
            say(U("Windows won't change that attribute here"));
            return;
        }
        e.attr = GetFileAttributesW(joinPath(faDir, e.name).c_str());
    }

    // ---------------------------------------------------------------- help
    void drawHelp(Screen& s) {
        const UtilInfo& u = kUtils[helpUtil];
        int dw = std::min(W - 4, 70), dh = std::min(H - 2, 20);
        int dx = (W - dw) / 2, dy = (H - dh) / 2;
        dialog(s, dx, dy, dw, dh, std::string(u.name) + " Help");
        std::vector<std::string> lines;
        wrap(u.text, dw - 8, lines);
        lines.push_back("");
        lines.push_back(std::string("DOS command: ") + u.cmd);
        lines.push_back("");
        static const char* keys[U_COUNT] = {
            "Choose the drive, S for the surface test, Enter to start. Esc stops a test; the report lists what was found.",
            "Up/Down choose a file, U UnErases it (back where it came from), Enter shows it in the Disk Editor, R reads the Recycle Bin again.",
            "F lists the fragmented files, D chooses the folder whose files are checked, O opens Windows' Optimize Drives.",
            "Arrows move, Tab switches between the hex and ASCII columns, type to change bytes, Ctrl+W writes, Ctrl+U undoes, Ctrl+S finds, Ctrl+G goes to an offset, F3 opens another file.",
            "Up/Down choose, A R S H turn Archive, Read-only, System, Hidden on or off, Enter opens a directory, Backspace goes up.",
            "Tab moves between the fields, Enter searches, Space on Where turns subdirectories on or off. In the list: Enter edits in the Disk Editor, V opens the file in RetroWrite, G makes its directory current, Esc stops.",
            "Arrows move through the tree, type letters to speed search (Ctrl+Enter: the next match), Enter changes directory. F2 reads the disk again, F3 another drive, F6 rename, F7 make, F8 remove.",
            "PgDn and PgUp turn the pages: System Summary, CPU Speed, Disk Summary, Memory Summary. R runs the speed test again."};
        wrap(keys[helpUtil], dw - 8, lines);
        for (int i = 0; i < (int)lines.size() && i < dh - 4; ++i) s.text(dx + 4, dy + 2 + i, U8(lines[i]), i == 0 ? P->dlg : P->dlg, dw - 8);
        bottom(s, "Any key returns");
    }

    // ---------------------------------------------------------------- keys
public:
    void onKey(const Key& k) override {
        if (k.vk == VK_SHIFT || k.vk == VK_CONTROL || k.vk == VK_MENU || k.vk == VK_CAPITAL) return;
        eatChar = false;
        if (promptKey(k)) return;
        if (scr != S_DE || k.vk != VK_ESCAPE) msg.clear();
        if (scr == S_HELP) {
            eatChar = true;
            scr = helpFrom;
            return;
        }
        if (scr == S_MAIN && pull >= 0) {
            pullKey(k);
            return;
        }
        if (k.vk == FK(1)) {
            static const int util[] = {0, U_SI, U_DISKEDIT, U_FILEFIND, U_UNERASE, U_NCD, U_NDD, U_SPEEDISK, U_SPEEDISK, U_FA, 0};
            help(scr == S_MAIN ? curUtil() : util[scr]);
            return;
        }
        switch (scr) {
            case S_MAIN: mainKey(k); return;
            case S_SI: siKey(k); return;
            case S_DE: deKey(k); return;
            case S_FF: ffKey(k); return;
            case S_UE: ueKey(k); return;
            case S_NCD: ncdKey(k); return;
            case S_NDD: nddKey(k); return;
            case S_SD: sdKey(k); return;
            case S_FRAG: fragKey(k); return;
            case S_FA: faKey(k); return;
        }
    }
    void onChar(char32_t c) override {
        if (eatChar) {
            eatChar = false;
            return;
        }
        if (promptChar(c)) return;
        if (scr == S_MAIN && pull >= 0) {
            pullChar(c);
            return;
        }
        if (scr == S_FF && ffFocus < 3) {
            ffChar(c);
            return;
        }
        if (c < 32) return;
        switch (scr) {
            case S_MAIN: mainChar(c); return;
            case S_SI: siChar(c); return;
            case S_DE: deChar(c); return;
            case S_FF: ffChar(c); return;
            case S_UE: ueChar(c); return;
            case S_NCD: ncdChar(c); return;
            case S_NDD: nddChar(c); return;
            case S_SD: sdChar(c); return;
            case S_FA: faChar(c); return;
        }
    }
    void onWheel(int lines) override {
        switch (scr) {
            case S_MAIN: moveSel(-lines); return;
            case S_DE: deTop = std::max(0LL, deTop - lines * 3); deCur = std::clamp(deCur - lines * 48LL, 0LL, std::max(0LL, (long long)de.size() - 1)); return;
            case S_UE: ueSel = std::clamp(ueSel - lines, 0, std::max(0, (int)binList.items.size() - 1)); return;
            case S_FA: faSel = std::clamp(faSel - lines, 0, std::max(0, (int)fa.size() - 1)); return;
            case S_FRAG: frSel = std::clamp(frSel - lines, 0, std::max(0, (int)frag.frag.size() - 1)); return;
            case S_NDD: ndTop -= lines; return;
            default: return;
        }
    }
};

}  // namespace

Theme* makeNortonUtilTheme(App& a) { return new NortonUtilTheme(a); }
