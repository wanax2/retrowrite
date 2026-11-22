// winlin_shell.h - shell, common dialogs, printing, COM, serial ports: the parts of Windows that
// have no direct equivalent. Where a call cannot work here it fails the way Windows reports
// failure, and the application falls back as it would on a PC without that feature.
#pragma once
#include <sys/stat.h>
#include <string>

// ------------------------------------------------------------------ known folders
enum {
    CSIDL_DESKTOP = 0, CSIDL_PROGRAMS = 2, CSIDL_PERSONAL = 5, CSIDL_MYDOCUMENTS = 5, CSIDL_FAVORITES = 6,
    CSIDL_STARTUP = 7, CSIDL_RECENT = 8, CSIDL_SENDTO = 9, CSIDL_BITBUCKET = 10, CSIDL_STARTMENU = 11,
    CSIDL_MYMUSIC = 13, CSIDL_MYVIDEO = 14, CSIDL_DESKTOPDIRECTORY = 16, CSIDL_FONTS = 20, CSIDL_COMMON_APPDATA = 35,
    CSIDL_APPDATA = 26, CSIDL_LOCAL_APPDATA = 28, CSIDL_WINDOWS = 36, CSIDL_SYSTEM = 37, CSIDL_PROGRAM_FILES = 38,
    CSIDL_MYPICTURES = 39, CSIDL_PROFILE = 40, CSIDL_FLAG_CREATE = 0x8000,
};
#define SHGFP_TYPE_CURRENT 0
HRESULT SHGetFolderPathW(HWND h, int csidl, HANDLE token, DWORD flags, wchar_t* path);
BOOL SHGetSpecialFolderPathW(HWND h, wchar_t* path, int csidl, BOOL create);
struct KNOWNFOLDERID { int id; };
typedef const KNOWNFOLDERID& REFKNOWNFOLDERID;
inline const KNOWNFOLDERID FOLDERID_RoamingAppData{CSIDL_APPDATA}, FOLDERID_LocalAppData{CSIDL_LOCAL_APPDATA},
    FOLDERID_Programs{CSIDL_PROGRAMS}, FOLDERID_UserProgramFiles{CSIDL_PROGRAM_FILES}, FOLDERID_Downloads{1001},
    FOLDERID_Documents{CSIDL_PERSONAL}, FOLDERID_Desktop{CSIDL_DESKTOPDIRECTORY}, FOLDERID_Profile{CSIDL_PROFILE},
    FOLDERID_Pictures{CSIDL_MYPICTURES}, FOLDERID_Music{CSIDL_MYMUSIC}, FOLDERID_Videos{CSIDL_MYVIDEO};
HRESULT SHGetKnownFolderPath(REFKNOWNFOLDERID id, DWORD flags, HANDLE token, wchar_t** path);  // CoTaskMemFree the result
int SHCreateDirectoryExW(HWND h, const wchar_t* path, const SECURITY_ATTRIBUTES* sa);
void SHChangeNotify(LONG event, UINT flags, const void* a, const void* b);
enum : DWORD { SHCNE_UPDATEDIR = 0x1000, SHCNE_ASSOCCHANGED = 0x08000000, SHCNE_CREATE = 2, SHCNE_DELETE = 4,
               SHCNF_IDLIST = 0, SHCNF_PATHW = 5 };

// ------------------------------------------------------------------ starting things
HINSTANCE ShellExecuteW(HWND h, const wchar_t* verb, const wchar_t* file, const wchar_t* params, const wchar_t* dir, int show);
struct SHELLEXECUTEINFOW {
    DWORD cbSize;
    ULONG fMask;
    HWND hwnd;
    const wchar_t *lpVerb, *lpFile, *lpParameters, *lpDirectory;
    int nShow;
    HINSTANCE hInstApp;
    void* lpIDList;
    const wchar_t* lpClass;
    HKEY hkeyClass;
    DWORD dwHotKey;
    HANDLE hIcon, hProcess;
};
#define SEE_MASK_NOCLOSEPROCESS 0x40
#define SEE_MASK_NOASYNC 0x100
#define SEE_MASK_FLAG_NO_UI 0x400
BOOL ShellExecuteExW(SHELLEXECUTEINFOW* info);

// file operations with the shell's semantics (recycle bin, copy a tree)
enum : UINT { FO_MOVE = 1, FO_COPY = 2, FO_DELETE = 3, FO_RENAME = 4 };
enum : WORD {
    FOF_MULTIDESTFILES = 1, FOF_SILENT = 4, FOF_RENAMEONCOLLISION = 8, FOF_NOCONFIRMATION = 0x10, FOF_ALLOWUNDO = 0x40,
    FOF_FILESONLY = 0x80, FOF_NOCONFIRMMKDIR = 0x200, FOF_NOERRORUI = 0x400, FOF_NO_UI = 0x614,
};
struct SHFILEOPSTRUCTW {
    HWND hwnd;
    UINT wFunc;
    const wchar_t *pFrom, *pTo;  // double-null-terminated lists
    WORD fFlags;
    BOOL fAnyOperationsAborted;
    void* hNameMappings;
    const wchar_t* lpszProgressTitle;
};
int SHFileOperationW(SHFILEOPSTRUCTW* op);
struct SHQUERYRBINFO {
    DWORD cbSize;
    LONGLONG i64Size, i64NumItems;
};
HRESULT SHQueryRecycleBinW(const wchar_t* root, SHQUERYRBINFO* info);
HRESULT SHEmptyRecycleBinW(HWND h, const wchar_t* root, DWORD flags);

// drag and drop of files onto the window
void DragAcceptFiles(HWND h, BOOL accept);
UINT DragQueryFileW(HDROP drop, UINT i, wchar_t* buf, UINT n);
void DragFinish(HDROP drop);

// ------------------------------------------------------------------ common dialogs
struct OPENFILENAMEW {
    DWORD lStructSize;
    HWND hwndOwner;
    HINSTANCE hInstance;
    const wchar_t* lpstrFilter;
    wchar_t* lpstrCustomFilter;
    DWORD nMaxCustFilter, nFilterIndex;
    wchar_t* lpstrFile;
    DWORD nMaxFile;
    wchar_t* lpstrFileTitle;
    DWORD nMaxFileTitle;
    const wchar_t *lpstrInitialDir, *lpstrTitle;
    DWORD Flags;
    WORD nFileOffset, nFileExtension;
    const wchar_t* lpstrDefExt;
    LPARAM lCustData;
    void* lpfnHook;
    const wchar_t* lpTemplateName;
};
enum : DWORD { OFN_OVERWRITEPROMPT = 2, OFN_HIDEREADONLY = 4, OFN_NOCHANGEDIR = 8, OFN_PATHMUSTEXIST = 0x800,
               OFN_FILEMUSTEXIST = 0x1000, OFN_EXPLORER = 0x80000 };
BOOL GetOpenFileNameW(OPENFILENAMEW* ofn);
BOOL GetSaveFileNameW(OPENFILENAMEW* ofn);
DWORD CommDlgExtendedError();

// ------------------------------------------------------------------ printing
// A printer device context is a page bitmap here (see winlin_ui.cpp): PrintDlgW offers the
// default CUPS printer or "print to PDF file" and EndDoc hands the pages over.
struct DEVMODEW {
    wchar_t dmDeviceName[32];
    WORD dmSpecVersion, dmDriverVersion, dmSize, dmDriverExtra;
    DWORD dmFields;
    short dmOrientation, dmPaperSize, dmPaperLength, dmPaperWidth, dmScale, dmCopies, dmDefaultSource, dmPrintQuality;
    short dmColor, dmDuplex, dmYResolution, dmTTOption, dmCollate;
};
struct DEVNAMES {
    WORD wDriverOffset, wDeviceOffset, wOutputOffset, wDefault;
};
struct PRINTDLGW {
    DWORD lStructSize;
    HWND hwndOwner;
    HGLOBAL hDevMode, hDevNames;
    HDC hDC;
    DWORD Flags;
    WORD nFromPage, nToPage, nMinPage, nMaxPage, nCopies;
    HINSTANCE hInstance;
    LPARAM lCustData;
    void *lpfnPrintHook, *lpfnSetupHook;
    const wchar_t *lpPrintTemplateName, *lpSetupTemplateName;
    HGLOBAL hPrintTemplate, hSetupTemplate;
};
enum : DWORD {
    PD_ALLPAGES = 0, PD_SELECTION = 1, PD_PAGENUMS = 2, PD_NOSELECTION = 4, PD_NOPAGENUMS = 8, PD_COLLATE = 0x10,
    PD_PRINTSETUP = 0x40, PD_RETURNDC = 0x100, PD_RETURNDEFAULT = 0x400, PD_USEDEVMODECOPIESANDCOLLATE = 0x40000,
    PD_HIDEPRINTTOFILE = 0x100000, DMORIENT_PORTRAIT = 1, DMORIENT_LANDSCAPE = 2, DM_ORIENTATION = 1,
};
BOOL PrintDlgW(PRINTDLGW* pd);
BOOL GetDefaultPrinterW(wchar_t* buf, DWORD* n);
HDC CreateDCW(const wchar_t* driver, const wchar_t* device, const wchar_t* port, const DEVMODEW* dm);

// ------------------------------------------------------------------ menus (only a shell context menu uses them)
HMENU CreatePopupMenu();
UINT GetMenuItemID(HMENU m, int pos);
SHORT VkKeyScanW(wchar_t ch);

// ------------------------------------------------------------------ COM
struct GUID {
    uint32_t Data1;
    uint16_t Data2, Data3;
    uint8_t Data4[8];
};
typedef GUID IID, CLSID;
typedef const GUID &REFIID, &REFCLSID, &REFGUID;
enum : DWORD { COINIT_APARTMENTTHREADED = 2, COINIT_MULTITHREADED = 0, COINIT_DISABLE_OLE1DDE = 4,
               CLSCTX_INPROC_SERVER = 1, CLSCTX_ALL = 23 };
HRESULT CoInitializeEx(void* reserved, DWORD model);
HRESULT CoInitialize(void* reserved);
void CoUninitialize();
HRESULT CoCreateInstance(REFCLSID cls, void* outer, DWORD ctx, REFIID iid, void** out);  // always fails: no COM classes here
struct IUnknown {
    virtual HRESULT QueryInterface(REFIID, void**) = 0;
    virtual ULONG AddRef() = 0;
    virtual ULONG Release() = 0;
};
#define LOCALE_NAME_MAX_LENGTH 85
int GetUserDefaultLocaleName(wchar_t* buf, int n);
LCID GetUserDefaultLCID();
int GetLocaleInfoW(LCID l, DWORD type, wchar_t* buf, int n);
int GetDateFormatW(LCID l, DWORD flags, const SYSTEMTIME* st, const wchar_t* fmt, wchar_t* buf, int n);
int GetTimeFormatW(LCID l, DWORD flags, const SYSTEMTIME* st, const wchar_t* fmt, wchar_t* buf, int n);
enum : DWORD { FORMAT_MESSAGE_ALLOCATE_BUFFER = 0x100, FORMAT_MESSAGE_IGNORE_INSERTS = 0x200,
               FORMAT_MESSAGE_FROM_SYSTEM = 0x1000 };
DWORD FormatMessageW(DWORD flags, const void* src, DWORD id, DWORD lang, wchar_t* buf, DWORD n, va_list* args);

// ------------------------------------------------------------------ data protection
struct DATA_BLOB {
    DWORD cbData;
    BYTE* pbData;
};
// Windows ties the blob to the user's login. Here it is only scrambled, so that a saved
// password is not readable at a glance in the settings file; it is not encryption.
BOOL CryptProtectData(DATA_BLOB* in, const wchar_t* desc, DATA_BLOB* entropy, void*, void*, DWORD flags, DATA_BLOB* out);
BOOL CryptUnprotectData(DATA_BLOB* in, wchar_t** desc, DATA_BLOB* entropy, void*, void*, DWORD flags, DATA_BLOB* out);

// ------------------------------------------------------------------ more file calls
enum FINDEX_INFO_LEVELS { FindExInfoStandard = 0, FindExInfoBasic = 1 };
enum FINDEX_SEARCH_OPS { FindExSearchNameMatch = 0, FindExSearchLimitToDirectories = 1 };
#define FIND_FIRST_EX_LARGE_FETCH 2
#define FILE_ATTRIBUTE_NOT_CONTENT_INDEXED 0x2000
#define FILE_APPEND_DATA 4
HANDLE FindFirstFileExW(const wchar_t* pattern, FINDEX_INFO_LEVELS lvl, void* fd, FINDEX_SEARCH_OPS op, void* filter, DWORD flags);
DWORD GetLogicalDriveStringsW(DWORD n, wchar_t* buf);
DWORD GetPrivateProfileSectionW(const wchar_t* sec, wchar_t* out, DWORD n, const wchar_t* file);
struct _stat64 : stat {};   // (with 64-bit file sizes: the build sets _FILE_OFFSET_BITS=64)
int _wstat64(const wchar_t* path, struct _stat64* st);
#define LoadCursor LoadCursorW
#define LoadIcon LoadIconW

// ------------------------------------------------------------------ serial ports (COMn: is /dev/ttyS(n-1) or /dev/ttyUSB*)
struct DCB {
    DWORD DCBlength, BaudRate;
    DWORD fBinary : 1, fParity : 1, fOutxCtsFlow : 1, fOutxDsrFlow : 1, fDtrControl : 2, fDsrSensitivity : 1,
        fTXContinueOnXoff : 1, fOutX : 1, fInX : 1, fErrorChar : 1, fNull : 1, fRtsControl : 2, fAbortOnError : 1,
        fDummy2 : 17;
    WORD wReserved, XonLim, XoffLim;
    BYTE ByteSize, Parity, StopBits;
    char XonChar, XoffChar, ErrorChar, EofChar, EvtChar;
    WORD wReserved1;
};
struct COMMTIMEOUTS {
    DWORD ReadIntervalTimeout, ReadTotalTimeoutMultiplier, ReadTotalTimeoutConstant, WriteTotalTimeoutMultiplier,
        WriteTotalTimeoutConstant;
};
enum : DWORD {
    NOPARITY = 0, ODDPARITY = 1, EVENPARITY = 2, MARKPARITY = 3, SPACEPARITY = 4, ONESTOPBIT = 0, ONE5STOPBITS = 1,
    TWOSTOPBITS = 2, DTR_CONTROL_DISABLE = 0, DTR_CONTROL_ENABLE = 1, DTR_CONTROL_HANDSHAKE = 2,
    RTS_CONTROL_DISABLE = 0, RTS_CONTROL_ENABLE = 1, RTS_CONTROL_HANDSHAKE = 2, SETRTS = 3, CLRRTS = 4, SETDTR = 5,
    CLRDTR = 6, MS_CTS_ON = 0x10, MS_DSR_ON = 0x20, MS_RING_ON = 0x40, MS_RLSD_ON = 0x80,
    PURGE_TXCLEAR = 4, PURGE_RXCLEAR = 8,
};
BOOL GetCommState(HANDLE h, DCB* dcb);
BOOL SetCommState(HANDLE h, DCB* dcb);
BOOL SetCommTimeouts(HANDLE h, COMMTIMEOUTS* t);
BOOL GetCommModemStatus(HANDLE h, DWORD* status);
BOOL EscapeCommFunction(HANDLE h, DWORD fn);
BOOL SetCommBreak(HANDLE h);
BOOL ClearCommBreak(HANDLE h);
BOOL PurgeComm(HANDLE h, DWORD flags);
BOOL SetupComm(HANDLE h, DWORD in, DWORD out);

// ------------------------------------------------------------------ shell item ids (only as opaque values here)
typedef void *PITEMID_CHILD, *PIDLIST_ABSOLUTE;
typedef const void* PCUITEMID_CHILD;

// ------------------------------------------------------------------ volume layout queries (winioctl.h): not available
struct STARTING_VCN_INPUT_BUFFER { LARGE_INTEGER StartingVcn; };
struct STARTING_LCN_INPUT_BUFFER { LARGE_INTEGER StartingLcn; };
struct RETRIEVAL_POINTERS_BUFFER {
    DWORD ExtentCount;
    LARGE_INTEGER StartingVcn;
    struct { LARGE_INTEGER NextVcn, Lcn; } Extents[1];
};
struct VOLUME_BITMAP_BUFFER {
    LARGE_INTEGER StartingLcn, BitmapSize;
    BYTE Buffer[1];
};
#define FSCTL_GET_VOLUME_BITMAP 0x9006F
#define FSCTL_GET_RETRIEVAL_POINTERS 0x90073

std::wstring rwWinPath(const std::string& unixPath);  // /home/me/x -> C:\home\me\x
