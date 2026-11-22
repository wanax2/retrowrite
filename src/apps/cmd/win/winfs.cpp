// winfs.cpp - the command processor on the real Windows drives (see winfs.h)
#include "winfs.h"
#include <windows.h>
#include <fstream>
#include <thread>
#include <vector>
#include "util.h"
#ifndef RW_FS
#define RW_FS(p) (p)  // the Linux build (linux/winlin.h) turns a Windows-style wide path into the real one
#endif

namespace os2cmd {

static std::wstring W(const std::string& s) { return toW(fromUtf8(s)); }
static std::string N(const std::wstring& s) { return toUtf8(fromW(s)); }
static void when(const FILETIME& ft, int& date, int& minutes) {
    FILETIME lt;
    SYSTEMTIME st;
    FileTimeToLocalFileTime(&ft, &lt);
    FileTimeToSystemTime(&lt, &st);
    date = st.wYear * 10000 + st.wMonth * 100 + st.wDay;
    minutes = st.wHour * 60 + st.wMinute;
}

bool WinFs::list(const std::string& dir, std::vector<FsEntry>& out) {
    out.clear();
    std::wstring d = W(dir);
    DWORD a = GetFileAttributesW(d.c_str());
    if (a == INVALID_FILE_ATTRIBUTES || !(a & FILE_ATTRIBUTE_DIRECTORY)) return false;
    if (d.back() != L'\\') d += L'\\';
    WIN32_FIND_DATAW f;
    HANDLE h = FindFirstFileW((d + L"*").c_str(), &f);
    if (h == INVALID_HANDLE_VALUE) return true;
    do {
        if (!wcscmp(f.cFileName, L".") || !wcscmp(f.cFileName, L"..")) continue;
        if (f.dwFileAttributes & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) continue;
        FsEntry e;
        e.name = N(f.cFileName);
        e.dir = (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
        e.size = (uint64_t)f.nFileSizeHigh << 32 | f.nFileSizeLow;
        when(f.ftLastWriteTime, e.date, e.minutes);
        out.push_back(e);
    } while (FindNextFileW(h, &f));
    FindClose(h);
    return true;
}
bool WinFs::stat(const std::string& p, FsEntry& e) {
    std::wstring w = W(p);
    if (w.size() == 3 && w[1] == L':') {
        if (!driveExists((char)w[0])) return false;
        e = FsEntry();
        e.name = p;
        e.dir = true;
        return true;
    }
    WIN32_FILE_ATTRIBUTE_DATA d;
    if (!GetFileAttributesExW(w.c_str(), GetFileExInfoStandard, &d)) return false;
    e.name = p.substr(p.find_last_of('\\') + 1);
    e.dir = (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    e.size = (uint64_t)d.nFileSizeHigh << 32 | d.nFileSizeLow;
    when(d.ftLastWriteTime, e.date, e.minutes);
    return true;
}
bool WinFs::mkdir(const std::string& p) { return CreateDirectoryW(W(p).c_str(), nullptr) != 0; }
bool WinFs::rmdir(const std::string& p) { return RemoveDirectoryW(W(p).c_str()) != 0; }
bool WinFs::remove(const std::string& p) { return DeleteFileW(W(p).c_str()) != 0; }
bool WinFs::rename(const std::string& a, const std::string& b) { return MoveFileExW(W(a).c_str(), W(b).c_str(), 0) != 0; }
bool WinFs::copy(const std::string& a, const std::string& b) { return CopyFileW(W(a).c_str(), W(b).c_str(), FALSE) != 0; }
bool WinFs::read(const std::string& p, std::string& data) {
    std::ifstream f(RW_FS(W(p).c_str()), std::ios::binary);
    if (!f) return false;
    data.assign((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    return true;
}
bool WinFs::write(const std::string& p, const std::string& data, bool append) {
    std::ofstream f(RW_FS(W(p).c_str()), std::ios::binary | (append ? std::ios::app : std::ios::trunc));
    if (!f) return false;
    f << data;
    return (bool)f;
}
bool WinFs::driveExists(char d) {
    d = (char)toupper(d);
    return d >= 'A' && d <= 'Z' && (GetLogicalDrives() >> (d - 'A') & 1);
}
uint64_t WinFs::freeBytes(char d) {
    ULARGE_INTEGER fr{};
    wchar_t root[] = {(wchar_t)d, L':', L'\\', 0};
    GetDiskFreeSpaceExW(root, &fr, nullptr, nullptr);
    return fr.QuadPart;
}
std::string WinFs::label(char d) {
    wchar_t root[] = {(wchar_t)d, L':', L'\\', 0}, name[MAX_PATH + 1] = {};
    if (!GetVolumeInformationW(root, name, MAX_PATH, nullptr, nullptr, nullptr, nullptr, 0)) return "";
    return N(name);
}
uint32_t WinFs::serial(char d) {
    wchar_t root[] = {(wchar_t)d, L':', L'\\', 0};
    DWORD sn = 0;
    GetVolumeInformationW(root, nullptr, 0, &sn, nullptr, nullptr, nullptr, 0);
    return sn;
}
WinFs& winFs() {
    static WinFs f;
    return f;
}

void ExtRun::kill() {
    if (proc) TerminateProcess((HANDLE)proc, 1);
}
void ExtRun::close() {
    if (proc) CloseHandle((HANDLE)proc);
    proc = nullptr;
}

std::u32string fromOem(const std::string& s) {
    if (s.empty()) return U"";
    int n = MultiByteToWideChar(GetOEMCP(), 0, s.data(), (int)s.size(), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(GetOEMCP(), 0, s.data(), (int)s.size(), &w[0], n);
    return fromW(w);
}

std::shared_ptr<ExtRun> startExternal(const std::string& line, const std::string& cwd) {
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    HANDLE rd = nullptr, wr = nullptr;
    if (!CreatePipe(&rd, &wr, &sa, 0)) return nullptr;
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0);
    HANDLE nul = CreateFileW(L"NUL", GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, nullptr);
    STARTUPINFOW si{};
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = nul;
    si.hStdOutput = wr;
    si.hStdError = wr;
    PROCESS_INFORMATION pi{};
    std::wstring cmd = L"cmd.exe /c " + W(line);
    std::wstring dir = W(cwd);
    std::vector<wchar_t> buf(cmd.begin(), cmd.end());
    buf.push_back(0);
    BOOL ok = CreateProcessW(nullptr, buf.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW, nullptr, dir.c_str(), &si, &pi);
    CloseHandle(wr);
    if (nul != INVALID_HANDLE_VALUE) CloseHandle(nul);
    if (!ok) {
        CloseHandle(rd);
        return nullptr;
    }
    CloseHandle(pi.hThread);
    auto st = std::make_shared<ExtRun>();
    st->proc = pi.hProcess;
    std::thread([st, rd] {
        char b[4096];
        DWORD n = 0;
        while (ReadFile(rd, b, sizeof b, &n, nullptr) && n) {
            std::lock_guard<std::mutex> g(st->m);
            st->pending.append(b, n);
        }
        CloseHandle(rd);
        WaitForSingleObject((HANDLE)st->proc, INFINITE);
        st->done = true;
    }).detach();
    return st;
}

}  // namespace os2cmd
