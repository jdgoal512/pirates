#ifndef NET_NETSOCK_H
#define NET_NETSOCK_H

// The UDP socket layer: non-blocking IPv4 datagrams, one API on every platform. Windows gets Winsock; the Linux,
// Android and macOS builds get the POSIX sockets underneath (the game's own code never touches sockets, so this is
// the tree's only networking). The mod's socket code -- make_socket, send_on and the recvfrom loops in src/pvp.c --
// is what this replaces; its SIO_UDP_CONNRESET ioctl is left out, because these sockets are never connect()ed and
// it cannot fire there.

#include <stddef.h> // size_t, for the socket handle

// A socket handle: Winsock's SOCKET is UINT_PTR (64-bit on x64 Windows), a POSIX socket is an int; both fit in a
// pointer-sized unsigned, and the invalid value -- Winsock's INVALID_SOCKET is all-ones, POSIX's -1 is too when
// widened -- is all-ones on both. Cast at the call, inside NetSock.cpp.
typedef size_t NetSocket;
const NetSocket NET_INVALID_SOCKET = (NetSocket)-1;

// An IPv4 endpoint, in the byte order the socket calls take: ip as sin_addr.s_addr, port as sin_port.
struct NetAddr {
    unsigned int ip;
    unsigned short port;
};

// Winsock's WSAStartup on Windows (idempotent; false on failure), a no-op elsewhere. Net_SockOpen calls it anyway,
// so this exists only to start Winsock at game init.
bool Net_SockStartup();
// The Winsock half of the cleanup (WSACleanup); the sockets themselves are NetSession's to close.
void Net_SockShutdown();

// A non-blocking UDP socket bound to INADDR_ANY:port (port 0 = any free port), with SO_BROADCAST when asked for.
// NET_INVALID_SOCKET on failure.
NetSocket Net_SockOpen(int port, bool broadcast);
// True when the datagram went out.
bool Net_SockSend(NetSocket s, const NetAddr& to, const void* data, int len);
// More than 0: bytes read, *from filled in. 0: nothing waiting (the socket is non-blocking). -1: the socket died.
int Net_SockRecv(NetSocket s, NetAddr* from, void* data, int maxLen);
// Close, and set the handle back to NET_INVALID_SOCKET.
void Net_SockClose(NetSocket& s);

// "host" (a name or a dotted quad) and a port -> the endpoint. False when it does not resolve.
bool Net_AddrResolve(const char* host, int port, NetAddr* out);
// The machine's LAN addresses: its host name resolved, minus loopback and link-local, minus duplicates. The
// "d.d.d.d" strings, comma separated, go into ipsOut; the addresses, in network order, into addrsOut, up to
// maxAddrs of them (the strings are not capped at that -- the mod showed them all). Returns the address count.
int Net_CollectLanIps(char* ipsOut, int ipsOutSize, unsigned int* addrsOut, int maxAddrs);
// "ip:port" into out (at most n bytes).
void Net_AddrText(const NetAddr& a, char* out, int n);
// The usual endpoints. ip comes in host byte order here, and goes out in the byte order the sockets take.
NetAddr Net_AddrMake(unsigned int ipHostOrder, int port);
NetAddr Net_AddrAny(int port);
NetAddr Net_AddrBroadcast(int port);
NetAddr Net_AddrLoopback(int port);
// The /24 subnet broadcast of a network-order address (its last octet to 0xFF), as the mod's discovery had it.
NetAddr Net_AddrSubnetBroadcast(unsigned int ipNetworkOrder, int port);

// Milliseconds from a monotonic clock, wrapping. The differences are what matter, and they are computed in
// unsigned int, so a wrap is harmless.
unsigned int Net_NowMs();

#endif