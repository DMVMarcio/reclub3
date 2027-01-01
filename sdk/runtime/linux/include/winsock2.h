#pragma once
// Winsock over the sockets of Linux. Errors, and the options and levels the console's titles pass, have Windows's numbers
#include <windows.h>

#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <sys/socket.h>

using SOCKET = int;
constexpr SOCKET INVALID_SOCKET = -1;
constexpr int SOCKET_ERROR = -1;
constexpr int WSAEINTR = 10004, WSAEINVAL = 10022, WSAEWOULDBLOCK = 10035, WSAEINPROGRESS = 10036, WSAEALREADY = 10037, WSAENOTSOCK = 10038,
              WSAEMSGSIZE = 10040, WSAESOCKTNOSUPPORT = 10044, WSAEAFNOSUPPORT = 10047, WSAEADDRINUSE = 10048, WSAEADDRNOTAVAIL = 10049,
              WSAENETUNREACH = 10051, WSAECONNRESET = 10054, WSAEISCONN = 10056, WSAENOTCONN = 10057, WSAETIMEDOUT = 10060,
              WSAECONNREFUSED = 10061, WSAEHOSTUNREACH = 10065, WSAHOST_NOT_FOUND = 11001, WSA_IO_INCOMPLETE = 996, WSA_IO_PENDING = 997,
              WSA_OPERATION_ABORTED = 995;
constexpr int SO_EXCLUSIVEADDRUSE = -5;  // what Linux does by itself
#define MAKEWORD(a, b) (uint16_t((a) | (b) << 8))

struct WSADATA {};
inline int WSAStartup(WORD, WSADATA*) { return 0; }
inline int WSACleanup() { return 0; }
int WSAGetLastError();
int closesocket(SOCKET s);
#undef FIONBIO
constexpr long FIONBIO = long(0x8004667E), FIONREAD = long(0x4004667F);
int ioctlsocket(SOCKET s, long what, u_long* value);
inline int WSAIoctl(SOCKET, DWORD, void*, DWORD, void*, DWORD, DWORD*, void*, void*) { return 0; }

int setsockopt(SOCKET s, int level, int option, const char* value, int size);
int getsockopt(SOCKET s, int level, int option, char* value, int* size);
inline int getsockname(SOCKET s, sockaddr* to, int* size) { return ::getsockname(s, to, reinterpret_cast<socklen_t*>(size)); }
inline int recvfrom(SOCKET s, char* to, int room, int flags, sockaddr* from, int* size) {
    return int(::recvfrom(s, to, size_t(room), flags, from, reinterpret_cast<socklen_t*>(size)));
}
// a datagram that leaves from one of this computer's addresses, whatever its socket is bound to; a broadcast goes to that
// address's network
int SendFrom(SOCKET s, const void* data, int size, const sockaddr_in& to, uint32_t address);
inline SOCKET accept(SOCKET s, sockaddr* from, int* size) { return ::accept(s, from, reinterpret_cast<socklen_t*>(size)); }

// Winsock's sets are lists
struct WinFdSet {
    u_int fd_count = 0;
    SOCKET fd_array[64];
};
#undef FD_ZERO
#undef FD_SET
#undef FD_ISSET
#undef FD_SETSIZE
#define FD_SETSIZE 64
#define fd_set WinFdSet
#define FD_ZERO(set) ((set)->fd_count = 0)
inline void FD_SET(SOCKET s, WinFdSet* set) {
    if (set->fd_count < FD_SETSIZE) set->fd_array[set->fd_count++] = s;
}
inline bool FD_ISSET(SOCKET s, const WinFdSet* set) {
    for (u_int i = 0; i < set->fd_count; i++)
        if (set->fd_array[i] == s) return true;
    return false;
}
int select(int, WinFdSet* read, WinFdSet* write, WinFdSet* failed, timeval* wait);
