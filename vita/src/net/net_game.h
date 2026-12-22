#pragma once
// The engine's side of a local multiplayer game (session.h): its start from the lobby,
// and its frames in lockstep. Included after native/runtime.cpp.
#include "session.h"

namespace vita_net {

// The game data's signature: the same archives for every player.
inline uint64_t data_signature() {
	uint64_t h = fnv(reinterpret_cast<const uint8_t*>(kVersion), std::strlen(kVersion));
	for (int i = 0; i != 3; ++i) {
		const uint64_t size = archives[size_t(i)].size;
		h = fnv(reinterpret_cast<const uint8_t*>(&size), sizeof size, h);
	}
	return h;
}

// The lobby's game, the map (in archive 3) at `map_path`, as seat `me`.
inline void start_game(int width, int height, const std::string& map_path, const Lobby& lobby, int me) {
	close_game();
	open_archive(3, map_path);
	int races[8], controllers[8], teams[8];
	for (int i = 0; i != 8; ++i) races[i] = teams[i] = 1, controllers[i] = 0;
	for (const auto& s : lobby.seats)
		if (s.start >= 0 && (s.kind == kHuman || s.kind == kComputer)) {
			races[s.start] = std::max(0, std::min(2, s.race));
			controllers[s.start] = s.kind == kHuman ? 1 : 2;
			teams[s.start] = s.team;
		}
	configured_init(width, height, lobby.seats.at(size_t(me)).start, races, controllers, lobby.level, lobby.expansion != 0,
		lobby.game_type == 1, true, lobby.team_game() ? teams : nullptr, lobby.team_game());
}

// A game's frames in lockstep: at each turn, my commands leave for turn + lead, and the
// turn is played once every player's are here. The lead grows by a turn when the game had to
// wait (a slow Wi-Fi: the Vita's saves power and holds packets up to a few tenths of a second)
// and shrinks again after 30 s without waiting. Each turn still gets one input from each
// player: when the lead grows, the turns skipped get an empty one; when it shrinks, the
// commands wait for the next turn not sent yet.
class Lockstep {
public:
	int lead = kLead, submitted = kLead - 1, hashed = -1;
	bool adaptive = true;
	// Since the last report: the waits (each longer than 30 ms) and their time, the most lead.
	uint32_t waits = 0, waited_ms = 0;
	int lead_max = kLead;

	// One frame, or false when the game waits for a player.
	bool frame(Session& session, uint32_t now) {
		if (!g_ui || !net_active) return false;
		if (net_remaining == 0) {
			const int turn = int(g_ui->st.current_frame / 4);
			if (submitted < turn + lead) {
				std::vector<uint8_t> mine(g_ui->outgoing.begin(), g_ui->outgoing.end());
				g_ui->outgoing.clear();
				try {
					net_validate(mine.data(), mine.size());
				} catch (const std::exception&) {
					mine.clear();  // a command the others would refuse
				}
				for (int t = submitted + 1; t <= turn + lead; ++t) session.submit(t, t == submitted + 1 ? mine : std::vector<uint8_t>());
				submitted = turn + lead;
			}
			if (turn % kHashEvery == 0 && hashed < turn) {
				session.report_hash(turn, net_hash());
				hashed = turn;
			}
			if (!session.turn_ready(turn, commands)) {
				if (!wait_began) wait_began = now ? now : 1;
				return false;
			}
			if (turn >= 16) waited(now);  // not the first 2.7 s: the others may still be loading
			else wait_began = 0;
			net_apply_all(commands);
		}
		net_step();
		return true;
	}

private:
	std::array<std::vector<uint8_t>, 8> commands;
	uint32_t wait_began = 0, last_wait = 0, last_raise = 0;

	void waited(uint32_t now) {
		const uint32_t w = wait_began ? now - wait_began : 0;
		wait_began = 0;
		if (!last_wait) last_wait = now;
		if (w >= 30) {
			++waits;
			waited_ms += w;
			last_wait = now;
			if (adaptive && lead < kMaxLead && now - last_raise >= 1000) {
				++lead;
				last_raise = now;
			}
		} else if (adaptive && lead > kLead && now - last_wait >= 30000) {
			--lead;
			last_wait = now;
		}
		lead_max = std::max(lead_max, lead);
	}
};

}  // namespace vita_net
