// The local multiplayer on the PC, with the Vita's code (vita/src/net):
//   net_test DATA_DIR self                    the lobby and the lockstep alone, three players on this PC
//   net_test DATA_DIR MAP host FRAMES [SEATS] a game hosted here: FRAMES frames (0: until the others leave),
//                                             SEATS players expected, the others a computer; a Vita can join it
//   net_test DATA_DIR - join ADDRESS FRAMES [LEAVE_AT]  a player joining the game at ADDRESS
// Each game player gives orders of its own and prints the game's checksum at its end.

#include "../../native/runtime.cpp"
#include "../src/net/net_game.h"
#include <chrono>
#include <cstdio>
#include <fstream>
#include <thread>
#include <mmsystem.h>

static int failures = 0;
static constexpr int kW = 960, kH = 544;

static void check(bool ok, const std::string& what) {
	printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
	fflush(stdout);
	if (!ok) ++failures;
}

static uint32_t now_ms() {
	using namespace std::chrono;
	return uint32_t(duration_cast<milliseconds>(steady_clock::now().time_point::time_since_epoch()).count());
}

static void nap() { std::this_thread::sleep_for(std::chrono::milliseconds(1)); }

template <typename Until>
static bool poll_all(std::initializer_list<vita_net::Session*> sessions, Until until, uint32_t limit_ms = 5000) {
	const uint32_t start = now_ms();
	while (now_ms() - start < limit_ms) {
		for (auto* s : sessions) s->poll(now_ms());
		if (until()) return true;
		nap();
	}
	return false;
}

// ---- the session alone
static void self_test() {
	using namespace vita_net;
	std::string why;
	check(network_up(why), "the network starts");
	Lobby l;
	l.map = "Test Map";
	l.starts = 0x0F;
	l.seats.resize(4);
	l.seats[0].race = 1;
	l.seats[1].kind = kOpen;
	l.seats[2].kind = kOpen;
	l.seats[3] = Seat{kComputer, 3, -1, true, ""};
	Lobby back;
	check(Lobby::decode(l.encode(), back) && back.encode() == l.encode(), "the lobby is written and read again");
	check(!Lobby::decode("seat\t9\t0\t0\t0\tx\n", back), "a damaged lobby is refused");

	std::vector<uint8_t> map(150000);
	for (size_t i = 0; i != map.size(); ++i) map[i] = uint8_t(i * 7 + i / 300);
	Session host, a, b;
	host.signature = a.signature = b.signature = 42;
	host.extra_announces = {"127.0.0.1"};
	const int port = 16112;
	check(host.create("Host", l, map, why, port), "the host waits for players (" + why + ")");
	Finder finder;
	check(finder.open(), "the games are listened to (" + finder.error + ")");
	const bool heard = poll_all({&host}, [&] { return finder.poll(now_ms()) && !finder.games.empty(); }, 3000);
	check(heard && finder.games[0].name == "Host" && finder.games[0].map == "Test Map" && finder.games[0].open == 2 && finder.games[0].port == port,
		"the game is heard on the network");
	finder.close();

	check(a.join("127.0.0.1", port, "Alice", why) && b.join("127.0.0.1", port, "Bob", why), "two players join");
	const bool joined = poll_all({&host, &a, &b}, [&] { return host.maps_received() && host.lobby.count(kHuman) == 3; });
	check(joined && a.me == 1 && b.me == 2 && a.map == map && b.map == map, "they have their seats and the map");
	check(host.news.size() == 2 && host.news[0] == "+Alice", "the host hears of them");
	a.set_race(0);
	check(poll_all({&host, &a, &b}, [&] { return host.lobby.seats[1].race == 0 && b.lobby.seats[1].race == 0; }), "a race chosen is seen by all");
	Session c;
	c.signature = 7;
	const bool refused = c.join("127.0.0.1", port, "Eve", why) && poll_all({&host, &c}, [&] { return c.state == Session::kEnded; });
	check(refused && c.error == "The game data differ.", "different data are refused (" + c.error + ")");
	host.set_seat(3, kComputer, 2);
	a.set_team(1, 3);
	check(host.lobby.seats[1].team == 1 && a.lobby.seats[1].team == 1, "no teams in a melee");
	check(!host.start(1234, why) && why == "A player is not ready yet.", "the host waits for the players to be ready");
	a.set_ready(true);
	b.set_ready(true);
	check(poll_all({&host, &a, &b}, [&] { return host.everyone_ready() && b.lobby.seats[1].ready; }), "the players say they are ready");
	check(host.start(1234, why), "the host starts (" + why + ")");
	check(poll_all({&host, &a, &b}, [&] { return a.state == Session::kPlaying && b.state == Session::kPlaying; }), "everyone starts");
	bool same = a.lobby.encode() == host.lobby.encode() && b.lobby.encode() == host.lobby.encode();
	for (const auto& s : host.lobby.seats) same &= s.start >= 0 && s.race <= 2;
	check(same, "the same seats, races and start locations for all");

	// A team game: each player its team, the host the computers'; a seat keeps its team.
	{
		Lobby t = l;
		t.game_type = Lobby::kTeamGame;
		t.seats[1].team = 2;
		t.seats[3].kind = kClosed;
		Session h, p;
		h.signature = p.signature = 42;
		check(h.create("Host", t, map, why, port + 1) && p.join("127.0.0.1", port + 1, "Alice", why), "a team game opens");
		check(poll_all({&h, &p}, [&] { return h.lobby.seats[1].kind == kHuman && h.maps_received() && p.lobby.seats[1].map; }) && h.lobby.seats[1].team == 2,
			"the player takes the seat's team");
		h.set_team(1, 1);
		check(h.lobby.seats[1].team == 2, "the host leaves a player's team alone");
		p.set_team(1, 1);
		p.set_ready(true);
		check(poll_all({&h, &p}, [&] { return h.lobby.seats[1].team == 1 && h.everyone_ready(); }), "a player changes its team");
		check(!h.start(1, why) && why == "Put the players in at least two teams.", "one team alone does not start");
		h.set_seat(3, kComputer, 2);
		h.set_team(3, 4);
		check(h.start(1, why) && poll_all({&h, &p}, [&] { return p.state == Session::kPlaying; }) && p.lobby.seats[3].team == 4 && p.lobby.encode() == h.lobby.encode(),
			"two teams start, the same for all (" + why + ")");
	}

	// The lockstep: each sends "turn, seat" for turn + kLead; the turns are the same for all.
	Session* players[3] = {&host, &a, &b};
	std::array<std::vector<uint8_t>, 8> got[3];
	bool equal = true, complete = true, leave_seen = false;
	for (int turn = 0; turn != 40 && complete; ++turn) {
		for (int k = 0; k != 3; ++k)
			if (!(k == 2 && turn >= 20)) players[k]->submit(turn + kLead, {uint8_t(turn), uint8_t(k)});
		if (turn == 20) b.close();  // Bob leaves
		const int live = turn >= 20 ? 2 : 3;
		bool ready[3] = {};
		complete = poll_all({&host, &a, &b}, [&] {
			for (int k = 0; k != live; ++k)
				if (!ready[k]) ready[k] = players[k]->turn_ready(turn, got[k]);
			return ready[0] && ready[1] && (live == 2 || ready[2]);
		});
		for (int k = 1; k != live; ++k) equal &= got[k] == got[0];
		if (turn >= kLead && turn < 20) {
			equal &= got[0][size_t(host.lobby.seats[0].start)] == std::vector<uint8_t>{uint8_t(turn - kLead), 0};
			equal &= got[0][size_t(host.lobby.seats[2].start)] == std::vector<uint8_t>{uint8_t(turn - kLead), 2};
		}
		if (got[0][size_t(host.lobby.seats[2].start)] == std::vector<uint8_t>{2, 0, 87, 1}) leave_seen = true;
	}
	check(complete && equal, "40 turns, the same for every player");
	check(leave_seen && host.departed() == 4u && host.news.back() == "-Bob", "a player who leaves sends 'leave' once");
	host.report_hash(48, 1);
	a.report_hash(48, 2);
	const bool stopped = poll_all({&host, &a}, [&] { return host.state == Session::kEnded && a.state == Session::kEnded; });
	check(stopped && a.error.find("The games differ") == 0, "different games stop everyone (" + a.error + ")");
}

// ---- a game in two processes
static void orders(int frame) {
	using namespace bwgame;
	const int me = g_ui->my_player;
	std::vector<uint16_t> workers, halls;
	for (auto* u : ptr(g_ui->st.player_units[me])) {
		const auto id = u->unit_type->id;
		const uint16_t raw = g_ui->get_unit_id(u).raw_value;
		if (id == UnitTypes::Terran_SCV || id == UnitTypes::Protoss_Probe || id == UnitTypes::Zerg_Drone) workers.push_back(raw);
		if (id == UnitTypes::Terran_Command_Center || id == UnitTypes::Protoss_Nexus) halls.push_back(raw);
	}
	bw_cmd cmd(g_ui->outgoing);
	if (frame % 240 == 24 && !halls.empty()) {
		cmd.select(halls.data(), 1);
		cmd.type(31, g_ui->my_race == race_t::terran ? UnitTypes::Terran_SCV : UnitTypes::Protoss_Probe);
	}
	if (frame % 480 == 300 && workers.size() > 2) {
		cmd.select(workers.data(), std::min<size_t>(workers.size(), 2));
		const xy to = g_ui->game_st.start_locations[me] + xy(64 * (me + 1), 96);
		cmd.default_order(to, 0, false);
	}
}

static int play(vita_net::Session& s, const std::string& map_path, int frames, int leave_at) {
	using namespace vita_net;
	start_game(kW, kH, map_path, s.lobby, s.me);
	printf("PLAYING as seat %d, player %d\n", s.me, g_ui->my_player);
	Lockstep step;
	// The PC peer (no frame count) plays at the game's speed, like a Vita, and its lead follows
	// its waits; the tests play as fast as they can, with a fixed lead.
	const bool realtime = frames == 0;
	step.adaptive = realtime;
	uint32_t last_news = uint32_t(s.news.size()), waited = 0, last = now_ms(), pending = 0, report = last;
	int ordered = -1;
	const auto started = std::chrono::steady_clock::now();
	while (s.state == Session::kPlaying) {
		const uint32_t now = now_ms();
		s.poll(now);
		const int frame = int(g_ui->st.current_frame);
		if (realtime && now - report >= 10000) {
			report = now;
			printf("NET frame=%d lead=%d (max %d) waits=%u waited=%ums ping=%u ms (max %u)\n", frame, step.lead, step.lead_max, step.waits,
				step.waited_ms, s.ping_last, s.ping_max);
			fflush(stdout);
			step.waits = step.waited_ms = 0;
			step.lead_max = step.lead;
			s.reset_ping();
		}
		if (realtime) {
			pending += now - last;
			last = now;
			if (pending < 42) {
				nap();
				continue;
			}
		}
		if (frames && frame >= frames) break;
		if (leave_at && frame >= leave_at) {
			printf("LEAVING at frame %d\n", frame);
			s.close();
			return 0;
		}
		if (frame % 4 == 0 && net_remaining == 0 && ordered != frame) {
			orders(frame);
			ordered = frame;
		}
		if (step.frame(s, now)) {
			if (realtime) pending -= 42;
		} else {
			++waited;
			if (realtime) pending = std::min<uint32_t>(pending, 42);
			nap();
		}
		while (s.news.size() > last_news) printf("NEWS %s\n", s.news[last_news++].c_str());
		if (!frames && s.hosting) {  // the PC peer: until every other player has left
			unsigned others = 0;
			for (size_t k = 0; k != s.lobby.seats.size(); ++k)
				if (s.lobby.seats[k].kind == kHuman && int(k) != s.me) others |= 1u << k;
			if ((s.departed() & others) == others) break;
		}
	}
	const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
	if (s.state == Session::kEnded) {
		printf("ENDED %s\n", s.error.c_str());
		return 1;
	}
	// The last turn's commands may still be on their way to the others: let them arrive.
	for (int i = 0; i != 500; ++i) {
		s.poll(now_ms());
		nap();
	}
	int units = 0;
	for (auto* u : bwgame::ptr(g_ui->st.player_units[size_t(g_ui->my_player)])) units += u != nullptr;
	printf("FINAL frame %d hash %016llx (%.0f ms, %u waits, %d units)\n", int(g_ui->st.current_frame), (unsigned long long)net_hash(), ms, waited, units);
	s.close();
	return 0;
}

static std::vector<uint8_t> read_file(const std::string& path) {
	std::ifstream f(path, std::ios::binary);
	return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

int main(int argc, char** argv) {
	timeBeginPeriod(1);  // naps of 1 ms, not Windows' 15.6
	try {
		if (argc < 3) throw std::runtime_error("usage: net_test DATA_DIR self | MAP host FRAMES [SEATS] | - join ADDRESS FRAMES [LEAVE_AT]");
		const std::string data = argv[1];
		open_archive(0, data + "/StarDat.mpq");
		open_archive(1, data + "/BrooDat.mpq");
		open_archive(2, data + "/Patch_rt.mpq");
		if (std::string(argv[2]) == "self") {
			self_test();
			printf("%d failure(s)\n", failures);
			return failures ? 1 : 0;
		}
		using namespace vita_net;
		std::string why;
		if (!network_up(why)) throw std::runtime_error("network: " + why);
		std::string address, broadcast;
		local_address(address, broadcast);
		Session s;
		s.signature = data_signature();
		const std::string mode = argc > 3 ? argv[3] : "";
		if (mode == "host" && argc >= 5) {
			const int frames = std::atoi(argv[4]), seats = argc > 5 ? std::atoi(argv[5]) : 2;
			Lobby l;
			l.map = "Lost Temple";
			l.starts = 0x0F;  // (4)Lost Temple
			l.seats.resize(4);
			l.seats[0].race = 1;
			for (int k = 1; k != 4; ++k) l.seats[size_t(k)] = k < seats ? Seat{kOpen, 3, -1, false, ""} : Seat{kComputer, 0, -1, true, ""};
			for (int k = 0; k != 4; ++k) l.seats[size_t(k)].team = k % 2 + 1;
			if (const char* type = std::getenv("NET_TYPE")) l.game_type = std::atoi(type);  // 3: teams 1, 2, 1, 2
			s.extra_announces = {"127.0.0.1"};
			if (!s.create("PC", l, read_file(argv[2]), why)) throw std::runtime_error("host: " + why);
			printf("HOSTING on %s (broadcast %s), waiting for %d player(s); the game begins when they are ready\n", address.c_str(),
				broadcast.c_str(), seats - 1);
			fflush(stdout);
			uint32_t ready_since = 0, last_news = 0;
			while (s.state == Session::kLobby) {
				s.poll(now_ms());
				while (s.news.size() > last_news) printf("NEWS %s\n", s.news[last_news++].c_str()), fflush(stdout);
				if (s.lobby.count(kOpen) == 0 && s.everyone_ready()) {
					if (!ready_since) ready_since = now_ms();
					if (now_ms() - ready_since > 1000 && !s.start(uint32_t(now_ms()), why)) throw std::runtime_error("start: " + why);
				} else {
					ready_since = 0;
				}
				nap();
			}
			return play(s, argv[2], frames, 0);
		}
		if (mode == "join" && argc >= 6) {
			const int frames = std::atoi(argv[5]), leave_at = argc > 6 ? std::atoi(argv[6]) : 0;
			if (const char* delay = std::getenv("NET_DELAY")) s.test_delay = uint32_t(std::atoi(delay));
			if (!s.join(argv[4], kTcpPort, "Joiner", why)) throw std::runtime_error("join: " + why);
			while (s.state == Session::kLobby) {
				s.poll(now_ms());
				if (s.me >= 0 && s.me < int(s.lobby.seats.size()) && s.lobby.seats[size_t(s.me)].map && !s.lobby.seats[size_t(s.me)].ready) s.set_ready(true);
				nap();
			}
			if (s.state != Session::kPlaying) throw std::runtime_error("lobby: " + s.error);
			const std::string path = std::string(argv[1]) + "/net-received-" + std::to_string(s.me) + ".scm";  // two joiners may share this folder
			std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(s.map.data()), std::streamsize(s.map.size()));
			return play(s, path, frames, leave_at);
		}
		throw std::runtime_error("unknown mode");
	} catch (const std::exception& error) {
		printf("ERROR %s\n", error.what());
		return 2;
	}
}
