// winfs.h - the command processor's disks and programs on Windows: WinFs (os2cmd::Fs on the real
// drives) and startExternal (a command line run by cmd.exe, its output read on a thread). Used by
// the OS/2 Desktop's command prompts and DESQview's DOS windows.
#pragma once
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include "os2cmd.h"

namespace os2cmd {

struct WinFs : Fs {
    bool list(const std::string& dir, std::vector<FsEntry>& out) override;
    bool stat(const std::string& p, FsEntry& e) override;
    bool mkdir(const std::string& p) override;
    bool rmdir(const std::string& p) override;
    bool remove(const std::string& p) override;
    bool rename(const std::string& a, const std::string& b) override;
    bool copy(const std::string& a, const std::string& b) override;
    bool read(const std::string& p, std::string& data) override;
    bool write(const std::string& p, const std::string& data, bool append) override;
    bool driveExists(char d) override;
    uint64_t freeBytes(char d) override;
    std::string label(char d) override;
    uint32_t serial(char d) override;
};
WinFs& winFs();

struct ExtRun {
    std::mutex m;
    std::string pending;        // output not shown yet (OEM code page)
    std::atomic<bool> done{false};
    void* proc = nullptr;       // the process handle
    void kill();
    void close();
};
std::shared_ptr<ExtRun> startExternal(const std::string& line, const std::string& cwd);
std::u32string fromOem(const std::string& s);

}  // namespace os2cmd
