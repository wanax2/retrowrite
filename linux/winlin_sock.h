// winlin_sock.h - Winsock names on top of BSD sockets (included by the winsock2.h/ws2tcpip.h stand-ins)
#pragma once
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

#define INVALID_SOCKET (-1)
#define SOCKET_ERROR (-1)
#define SD_RECEIVE SHUT_RD
#define SD_SEND SHUT_WR
#define SD_BOTH SHUT_RDWR
struct WSADATA {
    WORD wVersion, wHighVersion;
};
inline int WSAStartup(WORD, WSADATA* d) {
    if (d) d->wVersion = d->wHighVersion = 0x0202;
    return 0;
}
inline int WSACleanup() { return 0; }
inline int WSAGetLastError() { return errno; }
inline void WSASetLastError(int e) { errno = e; }
inline int closesocket(SOCKET s) { return ::close(s); }
inline int ioctlsocket(SOCKET s, long cmd, unsigned long* arg) { return ::ioctl(s, (unsigned long)cmd, arg); }
typedef struct pollfd WSAPOLLFD;
inline int WSAPoll(WSAPOLLFD* f, unsigned long n, int ms) { return ::poll(f, n, ms); }
enum {
    WSAEWOULDBLOCK = EWOULDBLOCK, WSAEINPROGRESS = EINPROGRESS, WSAEALREADY = EALREADY, WSAECONNREFUSED = ECONNREFUSED,
    WSAECONNRESET = ECONNRESET, WSAECONNABORTED = ECONNABORTED, WSAETIMEDOUT = ETIMEDOUT, WSAENETUNREACH = ENETUNREACH,
    WSAEHOSTUNREACH = EHOSTUNREACH, WSAEADDRINUSE = EADDRINUSE, WSAEINTR = EINTR, WSAENOTCONN = ENOTCONN,
    WSAEISCONN = EISCONN, WSAEINVAL = EINVAL,
    WSAHOST_NOT_FOUND = 11001, WSATRY_AGAIN = 11002, WSANO_DATA = 11004,   // getaddrinfo results, see rwGaiToWsa
};
