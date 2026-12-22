#pragma once
// The sockets of the local multiplayer, on the Vita (SceNet) and on Windows (winsock, for
// the tests and the PC peer): TCP between the players, UDP broadcasts to find the games.
// Everything is non-blocking but connect(), which a LAN answers at once.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>

#ifdef __vita__
#include <psp2/net/net.h>
#include <psp2/net/netctl.h>
#include <psp2/sysmodule.h>
#include <cstdlib>
#else
#include <winsock2.h>
#include <ws2tcpip.h>
#endif

namespace vita_net {

#ifdef __vita__
using Handle = int;
constexpr Handle kNone = -1;
#else
using Handle = SOCKET;
const Handle kNone = INVALID_SOCKET;
#endif

// The network, started once. False (and `error`) when the console has no Wi-Fi link.
inline bool network_up(std::string& error) {
#ifdef __vita__
	static bool started = false;
	if (!started) {
		sceSysmoduleLoadModule(SCE_SYSMODULE_NET);
		SceNetInitParam param;
		param.size = 512 * 1024;
		param.memory = malloc(size_t(param.size));
		param.flags = 0;
		const int r = sceNetInit(&param);
		if (r < 0 && unsigned(r) != 0x80410110u) {  // already started
			error = "sceNetInit " + std::to_string(r);
			return false;
		}
		sceNetCtlInit();
		started = true;
	}
	int state = 0;
	if (sceNetCtlInetGetState(&state) < 0 || state != SCE_NETCTL_STATE_CONNECTED) {
		error = "Wi-Fi";
		return false;
	}
	return true;
#else
	static bool started = false;
	if (!started) {
		WSADATA data;
		if (WSAStartup(MAKEWORD(2, 2), &data) != 0) {
			error = "WSAStartup";
			return false;
		}
		started = true;
	}
	return true;
#endif
}

// This machine's address on the LAN and its network's broadcast address, "" when unknown.
inline void local_address(std::string& address, std::string& broadcast) {
	address.clear();
	broadcast = "255.255.255.255";
#ifdef __vita__
	SceNetCtlInfo ip, mask;
	if (sceNetCtlInetGetInfo(SCE_NETCTL_INFO_GET_IP_ADDRESS, &ip) < 0) return;
	address = ip.ip_address;
	if (sceNetCtlInetGetInfo(SCE_NETCTL_INFO_GET_NETMASK, &mask) < 0) return;
	unsigned a = 0, m = 0;
	sceNetInetPton(SCE_NET_AF_INET, ip.ip_address, &a);
	sceNetInetPton(SCE_NET_AF_INET, mask.netmask, &m);
	const unsigned b = a | ~m;
	char text[16];
	sceNetInetNtop(SCE_NET_AF_INET, &b, text, sizeof text);
	broadcast = text;
#else
	char name[256];
	if (gethostname(name, sizeof name) != 0) return;
	addrinfo hints{}, *found = nullptr;
	hints.ai_family = AF_INET;
	if (getaddrinfo(name, nullptr, &hints, &found) != 0 || !found) return;
	const auto* b = reinterpret_cast<const uint8_t*>(&reinterpret_cast<sockaddr_in*>(found->ai_addr)->sin_addr);
	address = std::to_string(b[0]) + "." + std::to_string(b[1]) + "." + std::to_string(b[2]) + "." + std::to_string(b[3]);
	freeaddrinfo(found);
#endif
}

class Socket {
public:
	Socket() = default;
	explicit Socket(Handle h) : h(h) {}
	Socket(const Socket&) = delete;
	Socket& operator=(const Socket&) = delete;
	Socket(Socket&& o) noexcept : h(o.h) { o.h = kNone; }
	Socket& operator=(Socket&& o) noexcept {
		if (this != &o) {
			close();
			h = o.h;
			o.h = kNone;
		}
		return *this;
	}
	~Socket() { close(); }
	explicit operator bool() const { return h != kNone; }

	void close() {
		if (h == kNone) return;
#ifdef __vita__
		sceNetSocketClose(h);
#else
		closesocket(h);
#endif
		h = kNone;
	}

	// A TCP socket waiting for players on `port`.
	static Socket listen_tcp(int port, std::string& error) {
		Socket s(make(true));
		if (!s) return fail(error, "socket");
#ifdef __vita__
		s.option_reuse();  // not on Windows, where it lets a second program take the same port
#endif
		if (!s.bind_any(port)) return fail(error, "bind " + std::to_string(port));
#ifdef __vita__
		if (sceNetListen(s.h, 8) < 0) return fail(error, "listen");
#else
		if (::listen(s.h, 8) != 0) return fail(error, "listen");
#endif
		s.nonblocking();
		return s;
	}

	// A connection to `address:port`, then non-blocking.
	static Socket connect_tcp(const std::string& address, int port, std::string& error) {
		Socket s(make(true));
		if (!s) return fail(error, "socket");
		uint8_t addr[16];
		if (!s.address_of(address, port, addr)) return fail(error, "address " + address);
#ifdef __vita__
		if (sceNetConnect(s.h, reinterpret_cast<SceNetSockaddr*>(addr), 16) < 0) return fail(error, "connect " + address);
		int one = 1;
		sceNetSetsockopt(s.h, SCE_NET_IPPROTO_TCP, SCE_NET_TCP_NODELAY, &one, sizeof one);
#else
		if (::connect(s.h, reinterpret_cast<sockaddr*>(addr), 16) != 0) return fail(error, "connect " + address);
		BOOL one = TRUE;
		setsockopt(s.h, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&one), sizeof one);
#endif
		s.nonblocking();
		return s;
	}

	// A player who connected, or an empty socket.
	Socket accept_tcp(std::string& peer) {
		uint8_t addr[16] = {};
#ifdef __vita__
		unsigned n = sizeof addr;
		const int c = sceNetAccept(h, reinterpret_cast<SceNetSockaddr*>(addr), &n);
		if (c < 0) return Socket();
		Socket s(c);
		int one = 1;
		sceNetSetsockopt(s.h, SCE_NET_IPPROTO_TCP, SCE_NET_TCP_NODELAY, &one, sizeof one);
#else
		int n = sizeof addr;
		const SOCKET c = ::accept(h, reinterpret_cast<sockaddr*>(addr), &n);
		if (c == INVALID_SOCKET) return Socket();
		Socket s(c);
		BOOL one = TRUE;
		setsockopt(s.h, IPPROTO_TCP, TCP_NODELAY, reinterpret_cast<const char*>(&one), sizeof one);
#endif
		s.nonblocking();
		peer = std::to_string(addr[4]) + "." + std::to_string(addr[5]) + "." + std::to_string(addr[6]) + "." + std::to_string(addr[7]);
		return s;
	}

	// A UDP socket: bound to `port` to hear the games, or to any port to announce one.
	static Socket udp(int port, std::string& error) {
		Socket s(make(false));
		if (!s) return fail(error, "socket");
		s.option_reuse();
#ifdef __vita__
		int one = 1;
		sceNetSetsockopt(s.h, SCE_NET_SOL_SOCKET, SCE_NET_SO_BROADCAST, &one, sizeof one);
#else
		BOOL one = TRUE;
		setsockopt(s.h, SOL_SOCKET, SO_BROADCAST, reinterpret_cast<const char*>(&one), sizeof one);
#endif
		if (!s.bind_any(port)) return fail(error, "bind " + std::to_string(port));
		s.nonblocking();
		return s;
	}

	// Sent bytes (maybe fewer), 0 when the socket is full, -1 when the connection is lost.
	int send(const void* data, size_t size) {
#ifdef __vita__
		const int r = sceNetSend(h, data, unsigned(size), 0);
		if (r < 0) return unsigned(r) == SCE_NET_ERROR_EAGAIN || unsigned(r) == SCE_NET_ERROR_EWOULDBLOCK ? 0 : -1;
#else
		const int r = ::send(h, static_cast<const char*>(data), int(size), 0);
		if (r < 0) return WSAGetLastError() == WSAEWOULDBLOCK ? 0 : -1;
#endif
		return r;
	}

	// Received bytes, 0 when there are none yet, -1 when the connection is closed or lost.
	int receive(void* data, size_t size) {
#ifdef __vita__
		const int r = sceNetRecv(h, data, unsigned(size), 0);
		if (r < 0) return unsigned(r) == SCE_NET_ERROR_EAGAIN || unsigned(r) == SCE_NET_ERROR_EWOULDBLOCK ? 0 : -1;
#else
		const int r = ::recv(h, static_cast<char*>(data), int(size), 0);
		if (r < 0) return WSAGetLastError() == WSAEWOULDBLOCK ? 0 : -1;
#endif
		return r == 0 ? -1 : r;
	}

	bool send_to(const std::string& address, int port, const void* data, size_t size) {
		uint8_t addr[16];
		if (!address_of(address, port, addr)) return false;
#ifdef __vita__
		return sceNetSendto(h, data, unsigned(size), 0, reinterpret_cast<SceNetSockaddr*>(addr), 16) >= 0;
#else
		return ::sendto(h, static_cast<const char*>(data), int(size), 0, reinterpret_cast<sockaddr*>(addr), 16) >= 0;
#endif
	}

	// A datagram and its sender, or -1.
	int receive_from(void* data, size_t size, std::string& from) {
		uint8_t addr[16] = {};
#ifdef __vita__
		unsigned n = sizeof addr;
		const int r = sceNetRecvfrom(h, data, unsigned(size), 0, reinterpret_cast<SceNetSockaddr*>(addr), &n);
#else
		int n = sizeof addr;
		const int r = ::recvfrom(h, static_cast<char*>(data), int(size), 0, reinterpret_cast<sockaddr*>(addr), &n);
#endif
		if (r < 0) return -1;
		from = std::to_string(addr[4]) + "." + std::to_string(addr[5]) + "." + std::to_string(addr[6]) + "." + std::to_string(addr[7]);
		return r;
	}

private:
	Handle h = kNone;

	static Socket fail(std::string& error, const std::string& what) {
		error = what;
		return Socket();
	}

	static Handle make(bool tcp) {
#ifdef __vita__
		const int s = sceNetSocket("stardroid", SCE_NET_AF_INET, tcp ? SCE_NET_SOCK_STREAM : SCE_NET_SOCK_DGRAM, 0);
		return s < 0 ? kNone : s;
#else
		return ::socket(AF_INET, tcp ? SOCK_STREAM : SOCK_DGRAM, tcp ? IPPROTO_TCP : IPPROTO_UDP);
#endif
	}

	void nonblocking() {
#ifdef __vita__
		int one = 1;
		sceNetSetsockopt(h, SCE_NET_SOL_SOCKET, SCE_NET_SO_NBIO, &one, sizeof one);
#else
		u_long one = 1;
		ioctlsocket(h, FIONBIO, &one);
#endif
	}

	void option_reuse() {
#ifdef __vita__
		int one = 1;
		sceNetSetsockopt(h, SCE_NET_SOL_SOCKET, SCE_NET_SO_REUSEADDR, &one, sizeof one);
#else
		BOOL one = TRUE;
		setsockopt(h, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&one), sizeof one);
#endif
	}

	// A sockaddr_in (the same 16 bytes on both systems, but the Vita's length byte).
	static bool address_of(const std::string& address, int port, uint8_t (&out)[16]) {
		std::memset(out, 0, sizeof out);
#ifdef __vita__
		SceNetSockaddrIn a{};
		a.sin_len = sizeof a;
		a.sin_family = SCE_NET_AF_INET;
		a.sin_port = sceNetHtons(uint16_t(port));
		if (address.empty()) a.sin_addr.s_addr = SCE_NET_INADDR_ANY;
		else if (sceNetInetPton(SCE_NET_AF_INET, address.c_str(), &a.sin_addr) <= 0) return false;
#else
		sockaddr_in a{};
		a.sin_family = AF_INET;
		a.sin_port = htons(uint16_t(port));
		if (address.empty()) a.sin_addr.s_addr = INADDR_ANY;
		else {
			unsigned q[4];
			char end;
			if (std::sscanf(address.c_str(), "%u.%u.%u.%u%c", &q[0], &q[1], &q[2], &q[3], &end) != 4 || q[0] > 255 || q[1] > 255 || q[2] > 255 || q[3] > 255)
				return false;
			auto* b = reinterpret_cast<uint8_t*>(&a.sin_addr);
			for (int i = 0; i != 4; ++i) b[i] = uint8_t(q[i]);
		}
#endif
		std::memcpy(out, &a, sizeof out);
		return true;
	}

	bool bind_any(int port) {
		uint8_t addr[16];
		address_of("", port, addr);
#ifdef __vita__
		return sceNetBind(h, reinterpret_cast<SceNetSockaddr*>(addr), 16) >= 0;
#else
		return ::bind(h, reinterpret_cast<sockaddr*>(addr), 16) == 0;
#endif
	}
};

}  // namespace vita_net
