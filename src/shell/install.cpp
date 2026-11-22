// install.cpp - see install.h.
#include "install.h"
#include <windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <objbase.h>
#include <cstdlib>

namespace {

std::wstring gSelfDelete;
void selfDelete();
const wchar_t* kUninstKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\RetroWrite";

std::wstring known(REFKNOWNFOLDERID id) {
    PWSTR p = nullptr;
    std::wstring r;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_CREATE, nullptr, &p))) r = p;
    if (p) CoTaskMemFree(p);
    return r;
}
std::wstring thisExe() {
    wchar_t b[MAX_PATH * 2];
    DWORD n = GetModuleFileNameW(nullptr, b, MAX_PATH * 2);
    return std::wstring(b, n);
}
std::wstring shortcutPath() { return known(FOLDERID_Programs) + L"\\RetroWrite.lnk"; }
bool regSet(const wchar_t* name, const std::wstring& v) {
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kUninstKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) != ERROR_SUCCESS) return false;
    LONG r = RegSetValueExW(k, name, 0, REG_SZ, (const BYTE*)v.c_str(), (DWORD)((v.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(k);
    return r == ERROR_SUCCESS;
}
bool regDword(const wchar_t* name, DWORD v) {
    HKEY k;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kUninstKey, 0, nullptr, 0, KEY_SET_VALUE, nullptr, &k, nullptr) != ERROR_SUCCESS) return false;
    LONG r = RegSetValueExW(k, name, 0, REG_DWORD, (const BYTE*)&v, sizeof v);
    RegCloseKey(k);
    return r == ERROR_SUCCESS;
}
std::wstring version() {
    std::wstring exe = thisExe();
    DWORD h = 0, n = GetFileVersionInfoSizeW(exe.c_str(), &h);
    if (!n) return L"";
    std::wstring buf(n, L'\0');
    if (!GetFileVersionInfoW(exe.c_str(), 0, n, &buf[0])) return L"";
    VS_FIXEDFILEINFO* fi = nullptr;
    UINT len = 0;
    if (!VerQueryValueW(&buf[0], L"\\", (void**)&fi, &len) || !fi) return L"";
    return std::to_wstring(HIWORD(fi->dwFileVersionMS)) + L"." + std::to_wstring(LOWORD(fi->dwFileVersionMS));
}
bool makeShortcut(const std::wstring& lnk, const std::wstring& target, const std::wstring& dir) {
    IShellLinkW* sl = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, (void**)&sl)) || !sl) return false;
    sl->SetPath(target.c_str());
    sl->SetWorkingDirectory(dir.c_str());
    sl->SetDescription(L"RetroWrite - retro DOS and OS/2 programs");
    sl->SetIconLocation(target.c_str(), 0);
    IPersistFile* pf = nullptr;
    bool ok = false;
    if (SUCCEEDED(sl->QueryInterface(IID_IPersistFile, (void**)&pf)) && pf) {
        ok = SUCCEEDED(pf->Save(lnk.c_str(), TRUE));
        pf->Release();
    }
    sl->Release();
    return ok;
}

}  // namespace

std::wstring rwInstallDir() {
    std::wstring p = known(FOLDERID_UserProgramFiles);
    if (p.empty()) {  // not every Windows (or Wine) knows that folder: it is LocalAppData\Programs
        p = known(FOLDERID_LocalAppData);
        if (!p.empty()) p += L"\\Programs";
    }
    return p.empty() ? L"" : p + L"\\RetroWrite";
}

bool rwInstalled() {
    std::wstring exe = rwInstallDir() + L"\\RetroWrite.exe";
    HKEY k;
    bool reg = RegOpenKeyExW(HKEY_CURRENT_USER, kUninstKey, 0, KEY_READ, &k) == ERROR_SUCCESS;
    if (reg) RegCloseKey(k);
    return reg && GetFileAttributesW(exe.c_str()) != INVALID_FILE_ATTRIBUTES;
}

bool rwInstall(std::wstring& msg) {
    std::wstring dir = rwInstallDir();
    if (dir.size() < 12) {
        msg = L"Windows did not say where per-user programs go.";
        return false;
    }
    SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
    std::wstring src = thisExe(), dst = dir + L"\\RetroWrite.exe";
    if (lstrcmpiW(src.c_str(), dst.c_str()) != 0) {
        if (!CopyFileW(src.c_str(), dst.c_str(), FALSE)) {
            msg = L"Could not copy RetroWrite to " + dir + L" (is the installed copy running?)";
            return false;
        }
        // the read-me travels with it when it sits next to this copy
        std::wstring srcDir = src.substr(0, src.find_last_of(L'\\'));
        CopyFileW((srcDir + L"\\README.txt").c_str(), (dir + L"\\README.txt").c_str(), FALSE);
    }
    bool ok = makeShortcut(shortcutPath(), dst, dir);
    std::wstring v = version();
    ok &= regSet(L"DisplayName", L"RetroWrite");
    regSet(L"DisplayVersion", v);
    regSet(L"DisplayIcon", dst + L",0");
    regSet(L"InstallLocation", dir);
    regSet(L"Publisher", L"RetroWrite");
    regSet(L"Comments", L"Retro DOS and OS/2 programs for Windows");
    ok &= regSet(L"UninstallString", L"\"" + dst + L"\" /uninstall");
    regDword(L"NoModify", 1);
    regDword(L"NoRepair", 1);
    WIN32_FILE_ATTRIBUTE_DATA fa;
    if (GetFileAttributesExW(dst.c_str(), GetFileExInfoStandard, &fa)) regDword(L"EstimatedSize", fa.nFileSizeLow / 1024);
    SHChangeNotify(SHCNE_UPDATEDIR, SHCNF_PATHW, known(FOLDERID_Programs).c_str(), nullptr);
    msg = ok ? L"Installed in " + dir + L" - RetroWrite is in the Start menu and in Settings > Apps."
             : L"Installed in " + dir + L", but the Start menu entry could not be made.";
    return ok;
}

bool rwUninstall(std::wstring& msg) {
    std::wstring dir = rwInstallDir();
    DeleteFileW(shortcutPath().c_str());
    RegDeleteTreeW(HKEY_CURRENT_USER, kUninstKey);
    std::wstring exe = dir + L"\\RetroWrite.exe";
    DeleteFileW((dir + L"\\README.txt").c_str());
    if (lstrcmpiW(thisExe().c_str(), exe.c_str()) == 0) {
        // the installed copy is the one running: it goes when this process ends
        gSelfDelete = L"cmd.exe /c ping 127.0.0.1 -n 3 > nul & del /f /q \"" + exe + L"\" & rmdir \"" + dir + L"\"";
        std::atexit(selfDelete);
    } else {
        DeleteFileW(exe.c_str());
        RemoveDirectoryW(dir.c_str());
    }
    SHChangeNotify(SHCNE_UPDATEDIR, SHCNF_PATHW, known(FOLDERID_Programs).c_str(), nullptr);
    msg = L"RetroWrite has been removed. Your documents and settings (in %APPDATA%\\RetroWrite) are still there.";
    return true;
}

namespace {
void selfDelete() {
    {
        std::wstring cmd = gSelfDelete;
        STARTUPINFOW si = {};
        si.cb = sizeof si;
        si.dwFlags = STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        PROCESS_INFORMATION pi = {};
        std::wstring buf = cmd;
        if (CreateProcessW(nullptr, &buf[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
            CloseHandle(pi.hThread);
            CloseHandle(pi.hProcess);
        }
    }
}
}  // namespace
