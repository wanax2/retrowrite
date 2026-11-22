// winlin_path.cpp - Windows-style paths for the whole C library.
//
// Much of RetroWrite hands paths like C:\home\me\notes.txt to fopen, std::ifstream and
// std::filesystem. Those end up in the C library calls below; each is replaced here by a
// version that first turns such a path into the real one (rw_translate_path in winlin.cpp:
// drive letters, backslashes, names that differ only in case) and then calls the original.
// A path without a drive letter or backslash goes through untouched.
//
// This file deliberately includes no C library headers that declare these functions, so both
// the plain and the 64-bit-offset names can be defined with C linkage whatever the build flags.
#include <dlfcn.h>
#include <stdarg.h>
#include <stddef.h>

extern "C" {
const char* rw_translate_path(const char* path, char* buf, size_t n);
void rw_make_parents(const char* unixPath);
int* __errno_location(void);
}
#define RW_PATH_MAX 4096
#define RW_O_CREAT 0100
#define RW_O_TMPFILE 020000000
#define RW_ENOENT 2
#define TR(p) char rwbuf_##p[RW_PATH_MAX]; const char* rwt_##p = rw_translate_path(p, rwbuf_##p, sizeof rwbuf_##p); bool rww_##p = rwt_##p != nullptr; if (rwt_##p) p = rwt_##p; (void)rww_##p
#define REAL(ret, name, args) static ret (*real)args = (ret (*)args)dlsym(RTLD_NEXT, #name)
#define VIS __attribute__((visibility("default")))

extern "C" {
#define OPEN_LIKE(name)                                                  \
    VIS int name(const char* path, int flags, ...) {                     \
        REAL(int, name, (const char*, int, ...));                        \
        unsigned mode = 0;                                               \
        if (flags & (RW_O_CREAT | RW_O_TMPFILE)) {                       \
            va_list ap;                                                  \
            va_start(ap, flags);                                         \
            mode = va_arg(ap, unsigned);                                 \
            va_end(ap);                                                  \
        }                                                                \
        TR(path);                                                        \
        return real(path, flags, mode);                                  \
    }
OPEN_LIKE(open)
OPEN_LIKE(open64)
#define OPENAT_LIKE(name)                                                \
    VIS int name(int dirfd, const char* path, int flags, ...) {          \
        REAL(int, name, (int, const char*, int, ...));                   \
        unsigned mode = 0;                                               \
        if (flags & (RW_O_CREAT | RW_O_TMPFILE)) {                       \
            va_list ap;                                                  \
            va_start(ap, flags);                                         \
            mode = va_arg(ap, unsigned);                                 \
            va_end(ap);                                                  \
        }                                                                \
        TR(path);                                                        \
        return real(dirfd, path, flags, mode);                           \
    }
OPENAT_LIKE(openat)
OPENAT_LIKE(openat64)

#define P1(ret, name)                                                    \
    VIS ret name(const char* path) {                                     \
        REAL(ret, name, (const char*));                                  \
        TR(path);                                                        \
        return real(path);                                               \
    }
#define P1A(ret, name, T2)                                               \
    VIS ret name(const char* path, T2 a) {                               \
        REAL(ret, name, (const char*, T2));                              \
        TR(path);                                                        \
        return real(path, a);                                            \
    }
#define P1AB(ret, name, T2, T3)                                          \
    VIS ret name(const char* path, T2 a, T3 b) {                         \
        REAL(ret, name, (const char*, T2, T3));                          \
        TR(path);                                                        \
        return real(path, a, b);                                         \
    }
#define AT(ret, name, T3, T4)                                            \
    VIS ret name(int dirfd, const char* path, T3 a, T4 b) {              \
        REAL(ret, name, (int, const char*, T3, T4));                     \
        TR(path);                                                        \
        return real(dirfd, path, a, b);                                  \
    }
#define AT1(ret, name, T3)                                               \
    VIS ret name(int dirfd, const char* path, T3 a) {                    \
        REAL(ret, name, (int, const char*, T3));                         \
        TR(path);                                                        \
        return real(dirfd, path, a);                                     \
    }

P1A(void*, fopen, const char*)
P1A(void*, fopen64, const char*)
P1AB(void*, freopen, const char*, void*)
P1AB(void*, freopen64, const char*, void*)
P1A(int, creat, unsigned)
P1A(int, creat64, unsigned)
P1A(int, stat, void*)
P1A(int, stat64, void*)
P1A(int, lstat, void*)
P1A(int, lstat64, void*)
AT(int, fstatat, void*, int)
AT(int, fstatat64, void*, int)
P1A(int, access, int)
AT(int, faccessat, int, int)
P1(int, rmdir)
P1(int, unlink)
AT1(int, unlinkat, int)
P1(int, remove)
P1(void*, opendir)
P1(int, chdir)
P1A(int, truncate, long)
P1A(int, truncate64, long long)
P1A(int, chmod, unsigned)
AT(int, fchmodat, unsigned, int)
AT(int, utimensat, const void*, int)
P1A(int, utime, const void*)
P1A(int, utimes, const void*)
P1AB(long, readlink, char*, size_t)
P1A(char*, realpath, char*)
P1A(int, statvfs, void*)
P1A(int, statvfs64, void*)

VIS int mkdir(const char* path, unsigned mode) {
    REAL(int, mkdir, (const char*, unsigned));
    TR(path);
    int r = real(path, mode);
    if (r != 0 && rww_path && *__errno_location() == RW_ENOENT) {
        // std::filesystem sees "C:\a\b\c" as one name and so makes one call for the whole chain
        rw_make_parents(path);
        r = real(path, mode);
    }
    return r;
}
VIS int rename(const char* from, const char* to) {
    REAL(int, rename, (const char*, const char*));
    TR(from);
    TR(to);
    return real(from, to);
}
VIS int renameat(int fd1, const char* from, int fd2, const char* to) {
    REAL(int, renameat, (int, const char*, int, const char*));
    TR(from);
    TR(to);
    return real(fd1, from, fd2, to);
}
VIS int link(const char* from, const char* to) {
    REAL(int, link, (const char*, const char*));
    TR(from);
    TR(to);
    return real(from, to);
}
VIS int symlink(const char* target, const char* linkpath) {
    REAL(int, symlink, (const char*, const char*));
    TR(linkpath);
    return real(target, linkpath);
}
}  // extern "C"
