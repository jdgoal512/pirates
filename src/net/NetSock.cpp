// The UDP socket layer, on Winsock (Windows) and on POSIX sockets (Linux, Android, macOS). Ported from DENYHAX's
// Pirates! PvP mod (github.com/DENYHAX/sidmeierspirates-pvp, MIT): make_socket and the send/recv helpers of
// src/pvp.c are what this replaces. The mod's SIO_UDP_CONNRESET ioctl is not here -- these sockets are never
// connect()ed, so it cannot fire -- and its error codes are not passed on to the caller either (the events that
// used them name the port instead).
//
// The two branches share everything below the socket calls: both worlds have sockaddr_in with the same fields,
// AF_INET, htonl/htons and inet_ntoa, so the address helpers are written once.

#include "net/NetSock.h"

#ifdef PIRATES_PVP

#if defined(_WIN32)
#include <winsock2.h>
#include <ws2tcpip.h> // getaddrinfo
#include <windows.h>  // after winsock2.h, the one safe order: windows.h would otherwise pull in the old winsock.h
#else
#include <sys/types.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netdb.h> // getaddrinfo
#include <arpa/inet.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <time.h>
#endif

#include <string.h>
#include <stdio.h>

#if defined(_WIN32)
static bool s_wsaStarted;
#endif

static void AddrToSock(const NetAddr& a, struct sockaddr_in* out)
{
    memset(out, 0, sizeof *out);
    out->sin_family = AF_INET;
    out->sin_addr.s_addr = a.ip;
    out->sin_port = a.port;
}

static NetAddr SockToAddr(const struct sockaddr_in& a)
{
    NetAddr r;
    r.ip = a.sin_addr.s_addr;
    r.port = a.sin_port;
    return r;
}

bool Net_SockStartup()
{
#if defined(_WIN32)
    if (s_wsaStarted)
        return true;
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0)
        return false;
    s_wsaStarted = true;
#endif
    return true;
}

void Net_SockShutdown()
{
#if defined(_WIN32)
    if (s_wsaStarted) {
        WSACleanup();
        s_wsaStarted = false;
    }
#endif
}

NetSocket Net_SockOpen(int port, bool broadcast)
{
    if (!Net_SockStartup())
        return NET_INVALID_SOCKET;
#if defined(_WIN32)
    SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
#else
    int s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
#endif
    struct sockaddr_in me;
    memset(&me, 0, sizeof me);
    me.sin_family = AF_INET;
    me.sin_addr.s_addr = htonl(INADDR_ANY);
    me.sin_port = htons((unsigned short)port);
#if defined(_WIN32)
    if (s == INVALID_SOCKET || bind(s, (struct sockaddr*)&me, sizeof me) == SOCKET_ERROR) {
        if (s != INVALID_SOCKET)
            closesocket(s);
        return NET_INVALID_SOCKET;
    }
    u_long nb = 1;
    ioctlsocket(s, FIONBIO, &nb);
#else
    if (s < 0 || bind(s, (struct sockaddr*)&me, sizeof me) < 0) {
        if (s >= 0)
            close(s);
        return NET_INVALID_SOCKET;
    }
    int fl = fcntl(s, F_GETFL, 0);
    fcntl(s, F_SETFL, fl | O_NONBLOCK);
#endif
    if (broadcast) {
        int yes = 1;
        setsockopt(s, SOL_SOCKET, SO_BROADCAST, (const char*)&yes, sizeof yes);
    }
    return s;
}

bool Net_SockSend(NetSocket s, const NetAddr& to, const void* data, int len)
{
    if (s == NET_INVALID_SOCKET)
        return false;
    struct sockaddr_in sa;
    AddrToSock(to, &sa);
#if defined(_WIN32)
    return sendto((SOCKET)s, (const char*)data, len, 0, (const struct sockaddr*)&sa, sizeof sa) != SOCKET_ERROR;
#else
    return sendto((int)s, data, len, 0, (const struct sockaddr*)&sa, sizeof sa) >= 0;
#endif
}

int Net_SockRecv(NetSocket s, NetAddr* from, void* data, int maxLen)
{
    if (s == NET_INVALID_SOCKET)
        return -1;
    struct sockaddr_in fa;
#if defined(_WIN32)
    int fl = sizeof fa; // Winsock takes int*
    int n = recvfrom((SOCKET)s, (char*)data, maxLen, 0, (struct sockaddr*)&fa, &fl);
    if (n == SOCKET_ERROR) {
        int e = WSAGetLastError();
        if (e == WSAEWOULDBLOCK)
            return 0;
        return -1;
    }
#else
    socklen_t fl = sizeof fa; // POSIX takes socklen_t*
    int n = recvfrom((int)s, data, maxLen, 0, (struct sockaddr*)&fa, &fl);
    if (n < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK)
            return 0;
        return -1;
    }
#endif
    if (from)
        *from = SockToAddr(fa);
    return n;
}

void Net_SockClose(NetSocket& s)
{
    if (s == NET_INVALID_SOCKET)
        return;
#if defined(_WIN32)
    closesocket((SOCKET)s);
#else
    close((int)s);
#endif
    s = NET_INVALID_SOCKET;
}

bool Net_AddrResolve(const char* host, int port, NetAddr* out)
{
    if (!host || !host[0])
        return false;
    char portStr[16];
    snprintf(portStr, sizeof portStr, "%d", port);
    struct addrinfo hints;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    struct addrinfo* res = NULL;
    if (getaddrinfo(host, portStr, &hints, &res) != 0 || !res)
        return false;
    *out = SockToAddr(*((struct sockaddr_in*)res->ai_addr));
    freeaddrinfo(res);
    return true;
}

int Net_CollectLanIps(char* ipsOut, int ipsOutSize, unsigned int* addrsOut, int maxAddrs)
{
    char host[256];
    ipsOut[0] = 0;
    int n = 0;
    if (gethostname(host, sizeof host))
        return 0;
    struct addrinfo hints;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    struct addrinfo* res = NULL;
    if (getaddrinfo(host, NULL, &hints, &res))
        return 0;
    for (struct addrinfo* r = res; r; r = r->ai_next) {
        struct in_addr ia = ((struct sockaddr_in*)r->ai_addr)->sin_addr;
        const char* ip = inet_ntoa(ia);
        if (!strncmp(ip, "127.", 4) || !strncmp(ip, "169.254.", 8))
            continue;
        if (strstr(ipsOut, ip))
            continue;
        if (n < maxAddrs)
            addrsOut[n++] = ia.s_addr;
        if (strlen(ipsOut) + strlen(ip) + 3 >= (size_t)ipsOutSize)
            continue;
        if (ipsOut[0])
            strcat(ipsOut, ", ");
        strcat(ipsOut, ip);
    }
    freeaddrinfo(res);
    return n;
}

void Net_AddrText(const NetAddr& a, char* out, int n)
{
    struct in_addr ia;
    ia.s_addr = a.ip;
    snprintf(out, n, "%s:%d", inet_ntoa(ia), ntohs(a.port));
}

NetAddr Net_AddrMake(unsigned int ipHostOrder, int port)
{
    NetAddr a;
    a.ip = htonl(ipHostOrder);
    a.port = htons((unsigned short)port);
    return a;
}

NetAddr Net_AddrAny(int port)
{
    return Net_AddrMake(INADDR_ANY, port);
}

NetAddr Net_AddrBroadcast(int port)
{
    return Net_AddrMake(INADDR_BROADCAST, port);
}

NetAddr Net_AddrLoopback(int port)
{
    return Net_AddrMake(0x7f000001u, port); // 127.0.0.1
}

NetAddr Net_AddrSubnetBroadcast(unsigned int ipNetworkOrder, int port)
{
    unsigned int host = ntohl(ipNetworkOrder);
    host = (host & 0xFFFFFF00u) | 0xFFu; // the last octet to 255
    NetAddr a;
    a.ip = htonl(host);
    a.port = htons((unsigned short)port);
    return a;
}

unsigned int Net_NowMs()
{
#if defined(_WIN32)
    static LARGE_INTEGER freq;
    LARGE_INTEGER c;
    if (!freq.QuadPart)
        QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&c);
    return (unsigned int)((double)c.QuadPart * 1000.0 / (double)freq.QuadPart);
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (unsigned int)(ts.tv_sec * 1000u + ts.tv_nsec / 1000000u);
#endif
}

#endif