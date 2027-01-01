#include <winsock2.h>

#include <fcntl.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <iterator>

int WSAGetLastError() {
    switch (errno) {
        case EAGAIN:
        case EINPROGRESS: return WSAEWOULDBLOCK;
        case EINTR: return WSAEINTR;
        case EALREADY: return WSAEALREADY;
        case EBADF:
        case ENOTSOCK: return WSAENOTSOCK;
        case EMSGSIZE: return WSAEMSGSIZE;
        case EADDRINUSE: return WSAEADDRINUSE;
        case EADDRNOTAVAIL: return WSAEADDRNOTAVAIL;
        case ENETUNREACH: return WSAENETUNREACH;
        case EPIPE:
        case ECONNRESET: return WSAECONNRESET;
        case EISCONN: return WSAEISCONN;
        case ENOTCONN: return WSAENOTCONN;
        case ETIMEDOUT: return WSAETIMEDOUT;
        case ECONNREFUSED: return WSAECONNREFUSED;
        case EHOSTUNREACH: return WSAEHOSTUNREACH;
        default: return WSAEINVAL;
    }
}

int closesocket(SOCKET s) { return ::close(s); }

int ioctlsocket(SOCKET s, long what, u_long* value) {
    if (uint32_t(what) == uint32_t(FIONREAD)) {
        int waiting = 0;
        int result = ::ioctl(s, TIOCINQ, &waiting);
        *value = u_long(waiting);
        return result;
    }
    int flags = ::fcntl(s, F_GETFL);
    return ::fcntl(s, F_SETFL, *value ? flags | O_NONBLOCK : flags & ~O_NONBLOCK);
}

int SendFrom(SOCKET s, const void* data, int size, const sockaddr_in& to, uint32_t address) {
    iovec piece{const_cast<void*>(data), size_t(size)};
    alignas(cmsghdr) char control[CMSG_SPACE(sizeof(in_pktinfo))] = {};
    msghdr message{};
    message.msg_name = const_cast<sockaddr_in*>(&to);
    message.msg_namelen = sizeof(to);
    message.msg_iov = &piece;
    message.msg_iovlen = 1;
    message.msg_control = control;
    message.msg_controllen = sizeof(control);
    cmsghdr* head = CMSG_FIRSTHDR(&message);
    head->cmsg_level = IPPROTO_IP;
    head->cmsg_type = IP_PKTINFO;
    head->cmsg_len = CMSG_LEN(sizeof(in_pktinfo));
    in_pktinfo from{};
    from.ipi_spec_dst.s_addr = address;
    std::memcpy(CMSG_DATA(head), &from, sizeof(from));
    return int(::sendmsg(s, &message, 0));
}

namespace {

constexpr int kWindowsSocketLevel = 0xFFFF;

struct Option {
    int windows, linux_;
};
constexpr Option kOptions[] = {{0x0004, SO_REUSEADDR}, {0x0008, SO_KEEPALIVE}, {0x0020, SO_BROADCAST}, {0x1001, SO_SNDBUF}, {0x1002, SO_RCVBUF}, {0x1007, SO_ERROR}, {0x1008, SO_TYPE}};

// false for one Linux has no answer to
bool Native(int& level, int& option) {
    if (level != kWindowsSocketLevel) return option != SO_EXCLUSIVEADDRUSE;
    level = SOL_SOCKET;
    for (const Option& o : kOptions) {
        if (o.windows != option) continue;
        option = o.linux_;
        return true;
    }
    return false;
}

}  // namespace

int setsockopt(SOCKET s, int level, int option, const char* value, int size) {
    if (!Native(level, option)) return 0;
    return ::setsockopt(s, level, option, static_cast<const void*>(value), socklen_t(size));
}

int getsockopt(SOCKET s, int level, int option, char* value, int* size) {
    if (!Native(level, option)) {
        std::memset(value, 0, size_t(*size));
        return 0;
    }
    return ::getsockopt(s, level, option, static_cast<void*>(value), reinterpret_cast<socklen_t*>(size));
}

int select(int, WinFdSet* read, WinFdSet* write, WinFdSet* failed, timeval* wait) {
    pollfd all[3 * FD_SETSIZE];
    nfds_t count = 0;
    WinFdSet* sets[] = {read, write, failed};
    constexpr short kAsked[] = {POLLIN, POLLOUT, 0}, kAnswers[] = {POLLIN | POLLHUP | POLLERR, POLLOUT, POLLERR | POLLNVAL};
    for (size_t i = 0; i < std::size(sets); i++)
        for (u_int k = 0; sets[i] && k < sets[i]->fd_count; k++) all[count++] = {sets[i]->fd_array[k], kAsked[i], 0};
    int ready = ::poll(all, count, wait ? int(wait->tv_sec * 1000 + (wait->tv_usec + 999) / 1000) : -1);
    if (ready < 0) return -1;
    int found = 0;
    const pollfd* at = all;
    for (size_t i = 0; i < std::size(sets); i++) {
        if (!sets[i]) continue;
        u_int had = sets[i]->fd_count;
        sets[i]->fd_count = 0;
        for (u_int k = 0; k < had; k++, at++) {
            if (!(at->revents & kAnswers[i])) continue;
            sets[i]->fd_array[sets[i]->fd_count++] = at->fd;
            found++;
        }
    }
    return found;
}
