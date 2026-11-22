# RetroWrite on Linux

`sh linux/build.sh` builds `build/linux/retrowrite`, a native Linux program (x86-64 or 32-bit x86)
from the same sources as `RetroWrite.exe`. `sh linux/install.sh` installs it with a desktop entry.

    apt install g++ pkg-config libsdl2-dev libfreetype-dev libfontconfig-dev libhunspell-dev
    sh linux/build.sh && sudo sh linux/install.sh
    retrowrite                 # the look used last (WordPerfect 4.2 the first time)
    retrowrite --os2desk       # any look by its key; the Windows form /os2desk works too
    retrowrite --wp51 letter.docx

At run time it needs SDL2, FreeType, Fontconfig, the Liberation and DejaVu fonts, and - for
spelling - Hunspell with a dictionary (`hunspell-en-us`).

## How it works

RetroWrite is written against the Windows API. Rather than fork every file, the Linux build
compiles `src/` as it is and supplies the part of Windows the program uses:

| file | what it stands in for |
|------|-----------------------|
| `winlin.h`, `winlin_shell.h`, `winlin_sock.h` | the declarations (`include/windows.h` and the other header names just include these) |
| `winlin.cpp` | files, paths, time, the environment, INI settings, processes, pipes, threads, the trash, printing |
| `winlin_path.cpp` | Windows-style paths for the C library (`fopen`, `std::ifstream`, `std::filesystem`) |
| `winlin_ui.cpp` | one SDL2 window with a Windows message loop, keyboard and mouse as `WM_` messages, timers, the few GDI blits, clipboard, message boxes, `main` |
| `canvas_ft.cpp` | the graphical looks' Canvas, text drawn with FreeType (replaces `shell/canvas_gdi.cpp`) |
| `spell_linux.cpp` | spelling with Hunspell (replaces `shell/spell.cpp`) |
| `install_linux.cpp` | nothing to install into (replaces `shell/install.cpp`) |
| `picture_linux.cpp` | PNG/JPEG/BMP/GIF decoding for Ventura's pictures and the window icon (stb_image) |
| `res.S` | the thesaurus and icon that the Windows build keeps as resources |

Conventions that keep the application code unchanged:

* **Paths stay Windows-style inside the program.** `C:` is `/`, so `/home/me/letter.txt` is
  `C:\home\me\letter.txt` on every screen; mounted USB sticks and cards (`/media`, `/run/media`,
  `/mnt`) are `D:`, `E:` ... Names are matched without regard to case when the exact name is
  not there, as Windows programs expect.
* **`_WIN32` is defined for the application sources** (after the C++ library headers have been
  read, see `winlin_app.h`), so they take their Windows code paths and the stand-in carries
  them out. The stand-in's own files are compiled without it.
* **wchar_t strings hold UTF-16 code units**, as the sources assume, although wchar_t is 32 bits
  wide here.
* Settings are in `~/.config/RetroWrite/RetroWrite.ini` (`%APPDATA%`), a look's own data next to it.

Source changes for Linux are few and marked `RW_LINUX`: the Recycle Bin of the Norton Utilities
look is the desktop's trash (`apps/nu/dos/nu.cpp`), Ventura loads pictures through
`picture_linux.cpp`, printing a document makes a PDF and sends it to the default CUPS printer or,
with none set up, opens it in the PDF viewer (`shell/main.cpp`), and five places that open a
file stream with a wide path go through `RW_FS()`.

## What is different from Windows

* Printing from Ventura Publisher and DeScribe (which drive a Windows printer directly), the
  Windows open/save dialogs, serial ports (a real modem on COMn), the disk maps of Norton
  Utilities / PC Tools that read the volume bitmap, registering as the handler for file types,
  "replace Notepad", and the Outlook integration are not available; each reports that or stays
  empty, as on a PC without the feature.
* The Amber Pro looks (Ami Pro, Word Pro, DeScribe 5) are a separate Qt program and are not part
  of this build.
* A second `retrowrite` started while one runs opens its own window (no hand-over of files to
  the running copy).
* Programs are started through `/bin/sh`: a command such as `gcc -o "C:\src\a.exe" "C:\src\a.c"`
  has its paths turned into real ones first. `python` means `python3` where only that exists.
* Saved BBS passwords are scrambled, not encrypted (Windows ties them to the login).
* Fonts: Tahoma, Times New Roman and Courier New are drawn with Liberation Sans, Serif and Mono.

## Keeping it current

A new RetroWrite version needs no work here unless it calls something from Windows that
`winlin.h` does not declare yet: the compiler then names it, and it is added to the header and
implemented (or stubbed to fail cleanly) in `winlin.cpp` / `winlin_ui.cpp`.
