#pragma once
// Sockets on Windows (Winsock) and Linux (POSIX) behind the Winsock names the code already uses.
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
namespace vs { using SockLen = int; }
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
namespace vs { using SockLen = socklen_t; }
#endif
