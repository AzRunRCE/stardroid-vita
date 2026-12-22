#pragma once
// A local multiplayer game, Vita to Vita (or a PC) over Wi-Fi: the host waits on TCP and
// announces its game by UDP broadcast; the players join, receive the map and choose a
// race in the lobby; then the game runs in lockstep. Every 4 frames is a turn: each player
// sends the commands of turn t + kLead, the host gathers every player's and sends the
// whole turn back to all, and nobody plays turn t before having it. Every 8 turns each
// player sends a checksum of its game, which the host compares with its own.
// No engine here (net_game.h joins it to the game), so the tests can play it alone.
#include "lobby.h"
#include "socket.h"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <random>
#include <string>
#include <vector>

namespace vita_net {

// Listens to the games' announcements.
class Finder {
public:
	std::vector<Found> games;
	std::string error;

	bool open() {
		if (socket) return true;
		socket = Socket::udp(kUdpPort, error);
		return bool(socket);
	}
	void close() {
		socket.close();
		games.clear();
	}

	// True when the list changed.
	bool poll(uint32_t now) {
		bool changed = false;
		char data[512];
		std::string from;
		for (int n; socket && (n = socket.receive_from(data, sizeof data - 1, from)) > 0;) {
			const std::string text(data, size_t(n));
			std::vector<std::string> f;
			for (size_t p = 0; p <= text.size();) {
				size_t tab = text.find('\t', p);
				if (tab == std::string::npos) tab = text.size();
				f.push_back(text.substr(p, tab - p));
				p = tab + 1;
			}
			if (f.size() != 6 || f[0] != kVersion) continue;
			Found g;
			try {
				g.address = from, g.port = std::stoi(f[1]), g.name = f[2], g.map = f[3], g.humans = std::stoi(f[4]), g.open = std::stoi(f[5]);
			} catch (...) {
				continue;
			}
			g.heard = now;
			auto it = std::find_if(games.begin(), games.end(), [&](const Found& o) { return o.address == g.address && o.port == g.port; });
			if (it == games.end()) {
				games.push_back(g);
				changed = true;
			} else {
				changed |= it->name != g.name || it->map != g.map || it->humans != g.humans || it->open != g.open;
				*it = g;
			}
		}
		const size_t before = games.size();
		games.erase(std::remove_if(games.begin(), games.end(), [&](const Found& g) { return now - g.heard > 4000; }), games.end());
		return changed || games.size() != before;
	}

private:
	Socket socket;
};

class Session {
public:
	enum State { kIdle, kLobby, kPlaying, kEnded };
	State state = kIdle;
	bool hosting = false;
	int me = -1;  // my seat
	Lobby lobby;
	std::vector<uint8_t> map;  // the map's file: the host's own, or as received
	std::string error;         // why the session ended
	std::vector<std::string> news;  // "+name" joined, "-name" left, "!turn name" a different game: the host's
	std::vector<std::string> extra_announces;  // more addresses for the announcement (the tests)
	uint64_t signature = 0;    // the game data's: the same for all
	uint32_t test_delay = 0;   // the tests' slow network: each message held from delay/2 to 3*delay/2 ms

	~Session() { close(); }

	// Hosts `l` (its first seat mine) with the map's bytes.
	bool create(const std::string& name, Lobby l, std::vector<uint8_t> bytes, std::string& why, int port = kTcpPort) {
		close();
		listener = Socket::listen_tcp(port, why);
		if (!listener) return false;
		announcer = Socket::udp(0, why);
		local_address(address, broadcast);
		tcp_port = port;
		hosting = true;
		me = 0;
		map = std::move(bytes);
		lobby = std::move(l);
		lobby.map_size = uint32_t(map.size());
		lobby.map_hash = fnv(map.data(), map.size());
		take_seat(lobby.seats.at(0), Seat{kHuman, lobby.seats[0].race, -1, true, Lobby::clean(name), true});
		state = kLobby;
		return true;
	}

	// Joins the game at `host`; the lobby arrives with the next polls.
	bool join(const std::string& host, int port, const std::string& name, std::string& why) {
		close();
		Peer p;
		p.socket = Socket::connect_tcp(host, port, why);
		if (!p.socket) return false;
		peers.push_back(std::move(p));
		hosting = false;
		state = kLobby;
		send(peers[0], kHello, text(kVersion) + text(Lobby::clean(name)) + number(signature, 8));
		return true;
	}

	void close() {
		if (state == kLobby || state == kPlaying) {
			if (hosting)
				for (auto& p : peers) send(p, kError, text("The host left the game."));
			else if (!peers.empty())
				send(peers[0], kLeave, "");
			for (auto& p : peers) flush(p);
		}
		peers.clear();
		listener.close();
		announcer.close();
		if (state != kEnded) state = kIdle;
		ready.clear(), inputs.clear(), have.clear(), my_hashes.clear(), their_hashes.clear();
		next_build = kLead;
		alive = left = leave_sent = 0;
		me = -1;
	}

	// The network's news: call it every frame.
	void poll(uint32_t now) {
		last_now = now;
		if (state != kLobby && state != kPlaying) return;
		if (hosting) {
			std::string peer;
			for (Socket s; (s = listener.accept_tcp(peer));) {
				Peer p;
				p.socket = std::move(s);
				p.address = peer;
				p.heard = now;
				peers.push_back(std::move(p));
			}
			if (state == kLobby && now - announced >= 1000) announce(now);
		}
		for (size_t i = 0; i < peers.size() && state != kEnded; ++i) {
			Peer& p = peers[i];
			if (p.fresh) p.heard = p.pinged = now, p.fresh = false;
			if (!p.lost) read(p, now);
			if (state == kEnded) break;
			if (!p.lost && now - p.pinged >= 500) {
				send(p, kPing, number(now, 4));
				p.pinged = now;
			}
			if (!p.lost) flush(p);
			if (!p.lost && now - p.heard > kSilence) p.lost = true;
			if (p.lost) {
				if (!hosting) {
					end(error.empty() ? "The connection to the host was lost." : error);
					break;
				}
				drop(i--);
			}
		}
		if (state == kEnded) {
			peers.clear();
			listener.close();
			announcer.close();
			return;
		}
		if (hosting && state == kPlaying) build_turns();
	}

	// ---- the lobby
	// The host changes a seat: open, closed or a computer of a race (a player there is sent away).
	void set_seat(int seat, int kind, int race) {
		if (!hosting || state != kLobby || seat <= 0 || seat >= int(lobby.seats.size())) return;
		Seat& s = lobby.seats[size_t(seat)];
		if (s.kind == kHuman)
			for (auto& p : peers)
				if (p.seat == seat) {
					send(p, kError, text("The host closed your slot."));
					flush(p);
					p.lost = true;
					p.seat = -1;
				}
		take_seat(s, Seat{kind, race, -1, kind == kComputer, ""});
		share_lobby();
	}

	// A seat's team in a team game: mine, or for the host any seat's but another player's.
	void set_team(int seat, int team) {
		if (state != kLobby || !lobby.team_game() || team < 1 || team > Lobby::kMaxTeams || seat < 0 || seat >= int(lobby.seats.size())) return;
		Seat& s = lobby.seats[size_t(seat)];
		if (seat != me && (!hosting || s.kind == kHuman)) return;
		s.team = team;
		if (hosting) share_lobby();
		else send(peers[0], kTeam, std::string(1, char(team)));
	}

	void set_race(int race) {
		if (state != kLobby || me < 0 || me >= int(lobby.seats.size())) return;
		lobby.seats[size_t(me)].race = race;
		if (hosting) share_lobby();
		else send(peers[0], kRace, std::string(1, char(race)));
	}

	// A player says it is ready (once it has the map): the host starts when all are.
	void set_ready(bool ready) {
		if (state != kLobby || hosting || me < 0 || me >= int(lobby.seats.size()) || !lobby.seats[size_t(me)].map) return;
		lobby.seats[size_t(me)].ready = ready;
		send(peers[0], kReady, std::string(1, char(ready)));
	}

	bool maps_received() const {
		for (const auto& s : lobby.seats)
			if (s.kind == kHuman && !s.map) return false;
		return true;
	}
	bool everyone_ready() const {
		for (const auto& s : lobby.seats)
			if (s.kind == kHuman && (!s.map || !s.ready)) return false;
		return true;
	}
	int players() const { return lobby.count(kHuman) + lobby.count(kComputer); }

	// The host starts: the random races and the start locations are drawn, the open seats close.
	bool start(uint32_t seed, std::string& why) {
		if (!hosting || state != kLobby) return false;
		if (players() < 2) return why = "Two players are needed.", false;
		if (!maps_received()) return why = "A player is still receiving the map.", false;
		if (!everyone_ready()) return why = "A player is not ready yet.", false;
		if (lobby.team_game() && lobby.teams() < 2) return why = "Put the players in at least two teams.", false;
		std::mt19937 random(seed);
		std::vector<int> starts;
		for (int i = 0; i != 8; ++i)
			if (lobby.starts >> i & 1) starts.push_back(i);
		if (starts.size() < lobby.seats.size()) return why = "The map has too few start locations.", false;
		for (size_t i = starts.size() - 1; i > 0; --i) std::swap(starts[i], starts[random() % (i + 1)]);
		size_t next = 0;
		for (auto& s : lobby.seats) {
			if (s.kind == kOpen) s.kind = kClosed;
			if (s.kind == kHuman || s.kind == kComputer) {
				if (s.race > 2) s.race = int(random() % 3);
				s.start = starts[next++];
			}
		}
		alive = 0;
		for (size_t k = 0; k != lobby.seats.size(); ++k)
			if (lobby.seats[k].kind == kHuman) alive |= 1u << k;
		for (auto& p : peers)
			if (p.seat >= 0) send(p, kStart, lobby.encode());
		state = kPlaying;
		return true;
	}

	// ---- the game
	// The commands of turn `turn`, mine.
	void submit(int turn, const std::vector<uint8_t>& commands) {
		if (state != kPlaying) return;
		if (hosting) {
			inputs[turn][size_t(me)] = commands;
			have[turn] |= 1u << me;
			build_turns();
		} else {
			send(peers[0], kInput, number(uint32_t(turn), 4) + std::string(commands.begin(), commands.end()));
			flush(peers[0]);
		}
	}

	// Every player's commands of turn `turn`, by player slot, when they are all here.
	bool turn_ready(int turn, std::array<std::vector<uint8_t>, 8>& out) {
		if (turn < kLead) {
			for (auto& c : out) c.clear();
			return true;
		}
		auto it = ready.find(turn);
		if (it == ready.end()) return false;
		out = std::move(it->second);
		ready.erase(it);
		return true;
	}

	void report_hash(int turn, uint64_t hash) {
		if (state != kPlaying) return;
		if (!hosting) {
			send(peers[0], kHash, number(uint32_t(turn), 4) + number(hash, 8));
			return;
		}
		my_hashes[turn] = hash;
		auto it = their_hashes.find(turn);
		if (it != their_hashes.end()) {
			for (const auto& h : it->second) compare(turn, h.first, h.second);
			their_hashes.erase(it);
		}
		while (my_hashes.size() > 64) my_hashes.erase(my_hashes.begin());
	}

	// The pings' round trips since reset_ping(), in ms: the last one and the longest.
	uint32_t ping_last = 0, ping_max = 0;
	void reset_ping() { ping_max = 0; }

	// Who the game waits for at `turn`, for the screen.
	std::string waiting_for(int turn) const {
		if (!hosting) return peers.empty() ? "" : "host";
		std::string names;
		auto it = have.find(turn);
		const unsigned got = it == have.end() ? 0 : it->second;
		for (size_t k = 0; k != lobby.seats.size(); ++k)
			if (alive >> k & 1 && !(got >> k & 1) && int(k) != me) names += (names.empty() ? "" : ", ") + lobby.seats[k].name;
		return names;
	}

	// The seats of the players who left during the game.
	unsigned departed() const { return left; }

private:
	enum Type : uint8_t { kHello = 1, kWelcome, kLobbyState, kMap, kMapOk, kRace, kStart, kInput, kTurn, kHash, kLeave, kError, kPing, kPong, kReady, kTeam };
	struct Peer {
		Socket socket;
		std::string address;
		std::vector<uint8_t> in, out;
		int seat = -1;
		bool lost = false, fresh = true;  // fresh: not polled yet
		std::vector<std::pair<uint32_t, std::string>> held;  // test_delay's messages, by the time they leave
		uint32_t heard = 0, pinged = 0;
	};
	std::vector<Peer> peers;  // the host's players, or the client's host
	Socket listener, announcer;
	std::string address, broadcast;
	int tcp_port = kTcpPort;
	uint32_t last_now = 0, announced = 0;
	std::map<int, std::array<std::vector<uint8_t>, 8>> ready;   // whole turns, by player slot
	std::map<int, std::array<std::vector<uint8_t>, 8>> inputs;  // the host's: by seat
	std::map<int, unsigned> have;                               // the host's: seats heard, by turn
	std::map<int, uint64_t> my_hashes;
	std::map<int, std::vector<std::pair<int, uint64_t>>> their_hashes;
	int next_build = kLead;
	unsigned alive = 0, left = 0, leave_sent = 0;  // seats, one bit each

	// Someone else in a seat: its team stays.
	static void take_seat(Seat& seat, Seat who) {
		who.team = seat.team;
		seat = who;
	}

	static std::string number(uint64_t v, int bytes) {
		std::string s;
		for (int i = 0; i != bytes; ++i) s += char(uint8_t(v >> (8 * i)));
		return s;
	}
	static uint64_t read_number(const std::string& s, size_t at, int bytes) {
		uint64_t v = 0;
		for (int i = 0; i != bytes && at + size_t(i) < s.size(); ++i) v |= uint64_t(uint8_t(s[at + size_t(i)])) << (8 * i);
		return v;
	}
	static std::string text(const std::string& s) { return number(s.size(), 2) + s; }
	static bool read_text(const std::string& s, size_t& at, std::string& out) {
		if (at + 2 > s.size()) return false;
		const size_t n = size_t(read_number(s, at, 2));
		if (at + 2 + n > s.size()) return false;
		out = s.substr(at + 2, n);
		at += 2 + n;
		return true;
	}

	// A ping goes back as it came; a pong tells how long the trip took.
	void answer(Peer& p, Type type, const std::string& m) {
		if (type == kPing) {
			send(p, kPong, m);
			flush(p);
			return;
		}
		if (m.size() != 4) return;
		ping_last = last_now - uint32_t(read_number(m, 0, 4));
		ping_max = std::max(ping_max, ping_last);
	}

	void send(Peer& p, Type type, const std::string& payload) {
		if (p.lost) return;
		const std::string head = number(payload.size() + 1, 4) + char(type);
		if (test_delay) {
			uint32_t at = last_now + test_delay / 2 + uint32_t(std::rand()) % (test_delay + 1);
			if (!p.held.empty()) at = std::max(at, p.held.back().first);  // in order, as TCP
			p.held.push_back({at, head + payload});
			return;
		}
		p.out.insert(p.out.end(), head.begin(), head.end());
		p.out.insert(p.out.end(), payload.begin(), payload.end());
	}

	void flush(Peer& p) {
		size_t released = 0;
		for (; released < p.held.size() && p.held[released].first <= last_now; ++released)
			p.out.insert(p.out.end(), p.held[released].second.begin(), p.held[released].second.end());
		p.held.erase(p.held.begin(), p.held.begin() + long(released));
		while (!p.out.empty() && !p.lost) {
			const int n = p.socket.send(p.out.data(), p.out.size());
			if (n < 0) p.lost = true;
			if (n <= 0) break;
			p.out.erase(p.out.begin(), p.out.begin() + n);
		}
	}

	void read(Peer& p, uint32_t now) {
		uint8_t data[8192];
		bool closed = false;  // after the messages already here: the last may say why
		for (int n; (n = p.socket.receive(data, sizeof data)) != 0;) {
			if (n < 0) {
				closed = true;
				break;
			}
			p.in.insert(p.in.end(), data, data + n);
			p.heard = now;
		}
		size_t at = 0;
		while (p.in.size() - at >= 5 && !p.lost && state != kEnded) {
			const uint32_t size = uint32_t(p.in[at]) | uint32_t(p.in[at + 1]) << 8 | uint32_t(p.in[at + 2]) << 16 | uint32_t(p.in[at + 3]) << 24;
			if (size == 0 || size > (1u << 20)) {
				p.lost = true;
				break;
			}
			if (p.in.size() - at - 4 < size) break;
			const Type type = Type(p.in[at + 4]);
			const std::string payload(p.in.begin() + long(at) + 5, p.in.begin() + long(at) + 4 + long(size));
			at += 4 + size;
			if (hosting) host_message(p, type, payload);
			else client_message(p, type, payload);
		}
		if (state != kEnded) p.in.erase(p.in.begin(), p.in.begin() + long(at));
		if (closed) p.lost = true;
	}

	// The session is over; its sockets close at the next poll.
	void end(const std::string& why) {
		if (state == kEnded) return;
		error = why;
		state = kEnded;
	}

	// ---- the host
	void announce(uint32_t now) {
		announced = now;
		const std::string a = std::string(kVersion) + "\t" + std::to_string(tcp_port) + "\t" + lobby.seats[0].name + "\t" + lobby.map + "\t" +
			std::to_string(lobby.count(kHuman)) + "\t" + std::to_string(lobby.count(kOpen));
		announcer.send_to("255.255.255.255", kUdpPort, a.data(), a.size());
		if (broadcast != "255.255.255.255") announcer.send_to(broadcast, kUdpPort, a.data(), a.size());
		for (const auto& to : extra_announces) announcer.send_to(to, kUdpPort, a.data(), a.size());
	}

	void share_lobby() {
		const std::string l = lobby.encode();
		for (auto& p : peers)
			if (p.seat >= 0) send(p, kLobbyState, l);
	}

	void refuse(Peer& p, const std::string& why) {
		send(p, kError, text(why));
		flush(p);
		p.lost = true;
	}

	void host_message(Peer& p, Type type, const std::string& m) {
		if (type == kPing || type == kPong) return answer(p, type, m);
		if (type == kHello) {
			size_t at = 0;
			std::string version, name;
			if (p.seat >= 0 || !read_text(m, at, version) || !read_text(m, at, name) || at + 8 != m.size()) return refuse(p, "Invalid message.");
			if (version != kVersion) return refuse(p, "The game versions differ.");
			if (read_number(m, at, 8) != signature) return refuse(p, "The game data differ.");
			if (state != kLobby) return refuse(p, "The game has started.");
			int seat = -1;
			for (size_t k = 1; k < lobby.seats.size() && seat < 0; ++k)
				if (lobby.seats[k].kind == kOpen) seat = int(k);
			if (seat < 0) return refuse(p, "The game is full.");
			p.seat = seat;
			take_seat(lobby.seats[size_t(seat)], Seat{kHuman, 3, -1, false, Lobby::clean(name.empty() ? "?" : name)});
			news.push_back("+" + lobby.seats[size_t(seat)].name);
			send(p, kWelcome, std::string(1, char(seat)));
			share_lobby();
			for (size_t at2 = 0; at2 < map.size(); at2 += 32768) {
				const size_t n = std::min<size_t>(32768, map.size() - at2);
				send(p, kMap, number(at2, 4) + std::string(map.begin() + long(at2), map.begin() + long(at2 + n)));
			}
			return;
		}
		if (p.seat < 0) return refuse(p, "Invalid message.");
		Seat& seat = lobby.seats[size_t(p.seat)];
		switch (type) {
		case kMapOk:
			seat.map = true;
			share_lobby();
			return;
		case kReady:
			if (state == kLobby && m.size() == 1 && seat.map) {
				seat.ready = m[0] != 0;
				share_lobby();
			}
			return;
		case kRace:
			if (state == kLobby && m.size() == 1 && uint8_t(m[0]) <= 3) {
				seat.race = uint8_t(m[0]);
				share_lobby();
			}
			return;
		case kTeam:
			if (state == kLobby && lobby.team_game() && m.size() == 1 && m[0] >= 1 && m[0] <= Lobby::kMaxTeams) {
				seat.team = m[0];
				share_lobby();
			}
			return;
		case kInput: {
			const int turn = int(read_number(m, 0, 4));
			if (state != kPlaying || m.size() < 4 || turn < next_build || turn > next_build + 64 || have[turn] >> p.seat & 1) return refuse(p, "Invalid turn.");
			inputs[turn][size_t(p.seat)].assign(m.begin() + 4, m.end());
			have[turn] |= 1u << p.seat;
			build_turns();
			return;
		}
		case kHash: {
			const int turn = int(read_number(m, 0, 4));
			const uint64_t h = read_number(m, 4, 8);
			if (my_hashes.count(turn)) compare(turn, p.seat, h);
			else their_hashes[turn].push_back({p.seat, h});
			return;
		}
		case kLeave:
			p.lost = true;
			return;
		default:
			return refuse(p, "Invalid message.");
		}
	}

	void compare(int turn, int seat, uint64_t h) {
		if (h == my_hashes[turn]) return;
		const std::string why = "The games differ.";
		news.push_back("!" + std::to_string(turn) + " " + lobby.seats[size_t(seat)].name);
		for (auto& p : peers) {
			send(p, kError, text(why));
			flush(p);
		}
		end(why);
	}

	void drop(size_t i) {
		Peer& p = peers[i];
		if (p.seat >= 0) {
			Seat& s = lobby.seats[size_t(p.seat)];
			news.push_back("-" + s.name);
			if (state == kLobby) {
				take_seat(s, Seat{kOpen, 3, -1, false, ""});
			} else {
				alive &= ~(1u << p.seat);
				left |= 1u << p.seat;
			}
		}
		peers.erase(peers.begin() + long(i));
		if (state == kLobby) share_lobby();
		if (state == kPlaying) build_turns();
	}

	// Each turn every player still there has sent; a player who left sends "leave" once.
	void build_turns() {
		while (state == kPlaying) {
			const unsigned got = have.count(next_build) ? have[next_build] : 0;
			if ((got & alive) != alive) return;
			std::array<std::vector<uint8_t>, 8> turn;
			auto& in = inputs[next_build];
			for (size_t k = 0; k != lobby.seats.size(); ++k) {
				const Seat& s = lobby.seats[k];
				if (s.kind != kHuman || s.start < 0) continue;
				if (got >> k & 1) turn[size_t(s.start)] = std::move(in[k]);
				else if (left >> k & 1 && !(leave_sent >> k & 1)) {
					turn[size_t(s.start)] = {2, 0, 87, 1};  // player_leave(1)
					leave_sent |= 1u << k;
				}
			}
			std::string payload = number(uint32_t(next_build), 4);
			for (const auto& c : turn) payload += number(c.size(), 2) + std::string(c.begin(), c.end());
			for (auto& p : peers)
				if (p.seat >= 0) {
					send(p, kTurn, payload);
					flush(p);
				}
			ready[next_build] = std::move(turn);
			inputs.erase(next_build);
			have.erase(next_build);
			++next_build;
		}
	}

	// ---- a player
	void client_message(Peer& p, Type type, const std::string& m) {
		(void)p;
		switch (type) {
		case kPing:
		case kPong:
			return answer(p, type, m);
		case kWelcome:
			if (m.size() == 1) me = uint8_t(m[0]);
			return;
		case kLobbyState: {
			Lobby l;
			if (!Lobby::decode(m, l)) return end("Invalid message.");
			if (map.size() != l.map_size) {
				map.assign(l.map_size, 0);
				received = 0;
			}
			lobby = l;
			return;
		}
		case kMap: {
			const size_t at = size_t(read_number(m, 0, 4));
			if (m.size() < 4 || at + m.size() - 4 > map.size()) return end("Invalid message.");
			std::copy(m.begin() + 4, m.end(), map.begin() + long(at));
			received += m.size() - 4;
			if (received == map.size()) {
				if (fnv(map.data(), map.size()) != lobby.map_hash) return end("The map was damaged on its way.");
				send(peers[0], kMapOk, "");
			}
			return;
		}
		case kStart: {
			Lobby l;
			if (!Lobby::decode(m, l) || me < 0 || me >= int(l.seats.size()) || l.seats[size_t(me)].start < 0) return end("Invalid message.");
			lobby = l;
			state = kPlaying;
			return;
		}
		case kTurn: {
			const int turn = int(read_number(m, 0, 4));
			std::array<std::vector<uint8_t>, 8> t;
			size_t at = 4;
			for (auto& c : t) {
				if (at + 2 > m.size()) return end("Invalid message.");
				const size_t n = size_t(read_number(m, at, 2));
				if (at + 2 + n > m.size()) return end("Invalid message.");
				c.assign(m.begin() + long(at) + 2, m.begin() + long(at + 2 + n));
				at += 2 + n;
			}
			ready[turn] = std::move(t);
			return;
		}
		case kError: {
			size_t at = 0;
			std::string why;
			read_text(m, at, why);
			return end(why.empty() ? "The host closed the game." : why);
		}
		default:
			return end("Invalid message.");
		}
	}
	size_t received = 0;
};

}  // namespace vita_net
