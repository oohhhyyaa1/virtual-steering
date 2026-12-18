#pragma once
// Sockets on Windows (Winsock) and Linux (POSIX) behind the Winsock names the code already uses.
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
namespace vs {
using SockLen = int;
inline SOCKET openSocket(int af, int type, int proto) { return socket(af, type, proto); }
inline SOCKET acceptSocket(SOCKET ls) { return accept(ls, nullptr, nullptr); }
}
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
using SOCKET = int;
using BOOL = int;
#ifndef TRUE
#define TRUE 1
#endif
constexpr SOCKET INVALID_SOCKET = -1;
constexpr int SOCKET_ERROR = -1;
inline int closesocket(SOCKET s) { return ::close(s); }
namespace vs {
using SockLen = socklen_t;
// Close-on-exec: programs we start (adb) must not inherit our sockets. An adb server started by us lives on
// after we exit and would otherwise keep port 28777, so the next start of the app could not get it.
inline SOCKET openSocket(int af, int type, int proto) { return socket(af, type | SOCK_CLOEXEC, proto); }
inline SOCKET acceptSocket(SOCKET ls) { return accept4(ls, nullptr, nullptr, SOCK_CLOEXEC); }
}
#endif
