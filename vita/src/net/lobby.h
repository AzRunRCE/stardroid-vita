#pragma once
// What the players of a local multiplayer game share before it starts (session.h sends it),
// apart from the network so the menus can show it.
#include <cstdint>
#include <string>
#include <vector>

namespace vita_net {

constexpr int kTcpPort = 6112, kUdpPort = 6113;
constexpr int kLead = 2;          // turns between a command and its turn at first: 8 frames, 336 ms
constexpr int kMaxLead = 8;       // at most, when the network is slow: 1.3 s
constexpr int kHashEvery = 8;     // turns between two checksums
constexpr uint32_t kSilence = 20000;  // ms without news before a player is lost
inline const char* const kVersion = "StarDroid net 4";

enum Kind { kClosed, kOpen, kHuman, kComputer };

struct Seat {
	int kind = kClosed, race = 3, start = -1;  // race 3: random; start: the map's slot, chosen at the start
	bool ready = false;                        // the player said so (a computer always is)
	std::string name;
	bool map = false;                          // the player has the map
	int team = 1;                              // in a team game: 1 to 4
};

// What every player sees of the game before it starts.
struct Lobby {
	std::string map;  // its name
	uint32_t map_size = 0;
	uint64_t map_hash = 0;
	unsigned starts = 0;  // the map's start locations, one bit per slot
	int expansion = 1, game_type = 0, level = 1;  // game type: kMelee... (custom_game.h)
	std::vector<Seat> seats;  // one per start location: the host's first

	static constexpr int kTeamGame = 3, kMaxTeams = 4;
	bool team_game() const { return game_type == kTeamGame; }
	// The teams with a player.
	int teams() const {
		unsigned seen = 0;
		for (const auto& s : seats)
			if (s.kind == kHuman || s.kind == kComputer) seen |= 1u << s.team;
		int n = 0;
		for (; seen; seen &= seen - 1) ++n;
		return n;
	}

	int count(int kind) const {
		int n = 0;
		for (const auto& s : seats) n += s.kind == kind;
		return n;
	}

	std::string encode() const {
		std::string out = "map\t" + clean(map) + "\nsize\t" + std::to_string(map_size) + "\t" + std::to_string(map_hash) + "\nstarts\t" +
			std::to_string(starts) + "\nrules\t" + std::to_string(expansion) + "\t" + std::to_string(game_type) + "\t" + std::to_string(level) + "\n";
		for (const auto& s : seats)
			out += "seat\t" + std::to_string(s.kind) + "\t" + std::to_string(s.race) + "\t" + std::to_string(s.start) + "\t" +
				std::to_string(int(s.ready)) + "\t" + std::to_string(int(s.map)) + "\t" + clean(s.name) + "\t" + std::to_string(s.team) + "\n";
		return out;
	}

	static bool decode(const std::string& text, Lobby& out) {
		Lobby l;
		size_t at = 0;
		while (at < text.size()) {
			size_t end = text.find('\n', at);
			if (end == std::string::npos) end = text.size();
			std::vector<std::string> f;
			for (size_t p = at; p <= end;) {
				size_t tab = text.find('\t', p);
				if (tab == std::string::npos || tab > end) tab = end;
				f.push_back(text.substr(p, tab - p));
				p = tab + 1;
			}
			at = end + 1;
			try {
				if (f[0] == "map" && f.size() == 2) l.map = f[1];
				else if (f[0] == "size" && f.size() == 3) l.map_size = uint32_t(std::stoul(f[1])), l.map_hash = std::stoull(f[2]);
				else if (f[0] == "starts" && f.size() == 2) l.starts = unsigned(std::stoul(f[1]));
				else if (f[0] == "rules" && f.size() == 4) l.expansion = std::stoi(f[1]), l.game_type = std::stoi(f[2]), l.level = std::stoi(f[3]);
				else if (f[0] == "seat" && f.size() == 8) {
					Seat s;
					s.kind = std::stoi(f[1]), s.race = std::stoi(f[2]), s.start = std::stoi(f[3]), s.ready = f[4] == "1", s.map = f[5] == "1";
					s.name = f[6], s.team = std::stoi(f[7]);
					if (s.team < 1 || s.team > kMaxTeams) return false;
					if (s.kind < kClosed || s.kind > kComputer || s.race < 0 || s.race > 3 || s.start < -1 || s.start > 7) return false;
					l.seats.push_back(s);
				} else if (!f[0].empty()) return false;
			} catch (...) {
				return false;
			}
		}
		if (l.seats.empty() || l.seats.size() > 8 || l.level < 0 || l.level > 2 || l.game_type < 0 || l.game_type > kTeamGame) return false;
		out = l;
		return true;
	}

	static std::string clean(std::string s) {
		for (char& c : s)
			if (c == '\t' || c == '\n' || c == '\r') c = ' ';
		return s.substr(0, 40);
	}
};

inline uint64_t fnv(const uint8_t* data, size_t size, uint64_t h = 14695981039346656037ull) {
	for (size_t i = 0; i != size; ++i) h = (h ^ data[i]) * 1099511628211ull;
	return h;
}

// A game heard on the network.
struct Found {
	std::string address, name, map;
	int port = kTcpPort, humans = 0, open = 0;
	uint32_t heard = 0;
};

}  // namespace vita_net
