#pragma once
// The games on the player's own maps (maps.h): the quick match against one to seven
// computers, and the scenarios, maps played with their own settings like the campaign's
// missions (their triggers, forces, texts and voices). Included after the engine
// (native/runtime.cpp), whose games it starts.
#include "maps.h"
#include <cstdio>
#include <random>
#include <string>
#include <utility>
#include <vector>

namespace vita_custom {

constexpr int kRandom = 3;  // a race choice: 0 Zerg, 1 Terran, 2 Protoss, or kRandom

// The game types. Melee: the computers are allied against the player. Teams: each slot has
// a team, whose players are allied and share their sight.
enum GameType { kMelee, kFreeForAll, kOneOnOne, kTeams, kGameTypes };

// A melee against the computer as it was started; written in the saved games to start it
// again. `ffa`: every computer for itself (else they are allies); `expansion`: Brood War's
// units (saves from before these choices were Brood War melees).
struct Skirmish {
	int me = 0, race = 1, level = 1;  // level 0 easy, 1 normal, 2 hard
	std::vector<std::pair<int, int>> computers;  // slot, race
	bool ffa = false, expansion = true;
	std::vector<int> teams;  // a team game's: each slot's team, 1 to 8; empty otherwise

	std::string encode() const {
		std::string s = "skirmish me=" + std::to_string(me) + " race=" + std::to_string(race) + " level=" + std::to_string(level) + " ai=";
		for (size_t i = 0; i != computers.size(); ++i)
			s += (i ? "," : "") + std::to_string(computers[i].first) + ":" + std::to_string(computers[i].second);
		if (ffa) s += " ffa=1";
		if (!expansion) s += " bw=0";
		if (!teams.empty()) {
			s += " teams=";
			for (int t : teams) s += char('0' + t);
		}
		return s;
	}

	static bool decode(const std::string& text, Skirmish& out) {
		if (text.compare(0, 9, "skirmish ") != 0) return false;
		Skirmish s;
		char computers[128] = {};
		if (sscanf(text.c_str(), "skirmish me=%d race=%d level=%d ai=%127s", &s.me, &s.race, &s.level, computers) < 3) return false;
		for (const char* p = computers; *p;) {
			int slot = -1, race = -1, used = 0;
			if (sscanf(p, "%d:%d%n", &slot, &race, &used) != 2) return false;
			s.computers.push_back({slot, race});
			p += used;
			if (*p == ',') ++p;
		}
		s.ffa = text.find(" ffa=1") != std::string::npos;
		s.expansion = text.find(" bw=0") == std::string::npos;
		const size_t teams = text.find(" teams=");
		if (teams != std::string::npos) {
			for (size_t k = teams + 7; k < text.size() && text[k] >= '1' && text[k] <= '8'; ++k) s.teams.push_back(text[k] - '0');
			if (s.teams.size() != 8) return false;
		}
		auto valid = [](int slot, int race) { return slot >= 0 && slot < 8 && race >= 0 && race <= 2; };
		if (!valid(s.me, s.race) || s.level < 0 || s.level > 2 || s.computers.empty()) return false;
		for (const auto& c : s.computers)
			if (!valid(c.first, c.second) || c.first == s.me) return false;
		out = s;
		return true;
	}
};

// The player and `opponents` computers on start locations drawn at random.
inline Skirmish plan_skirmish(const vita_maps::MapInfo& map, int race, int opponents, int computer_race, int level, uint32_t seed) {
	std::mt19937 random(seed);
	std::vector<int> starts;
	for (int i = 0; i != 8; ++i)
		if (map.starts >> i & 1) starts.push_back(i);
	if (starts.size() < 2) starts = {0, 1};
	for (size_t i = starts.size() - 1; i > 0; --i) std::swap(starts[i], starts[random() % (i + 1)]);
	auto pick = [&](int choice) { return choice >= 0 && choice <= 2 ? choice : int(random() % 3); };
	Skirmish s;
	s.me = starts[0];
	s.race = pick(race);
	s.level = std::max(0, std::min(2, level));
	const int count = std::max(1, std::min(opponents, int(starts.size()) - 1));
	for (int i = 1; i <= count; ++i) s.computers.push_back({starts[size_t(i)], pick(computer_race)});
	return s;
}

// The custom game's slots (campaign/menu.h): the player and a computer for each open slot
// after it (`computers`: -1 closed, else a race or kRandom), on start locations drawn at
// random, as in the original. `teams`: the team of each of these slots, the player's first.
inline Skirmish plan_custom(const vita_maps::MapInfo& map, int race, const int (&computers)[7], int level, int type, const int (&teams)[8], bool expansion,
		uint32_t seed) {
	std::mt19937 random(seed);
	std::vector<int> starts;
	for (int i = 0; i != 8; ++i)
		if (map.starts >> i & 1) starts.push_back(i);
	if (starts.size() < 2) starts = {0, 1};
	for (size_t i = starts.size() - 1; i > 0; --i) std::swap(starts[i], starts[random() % (i + 1)]);
	auto pick = [&](int choice) { return choice >= 0 && choice <= 2 ? choice : int(random() % 3); };
	Skirmish s;
	s.me = starts[0];
	s.race = pick(race);
	s.level = std::max(0, std::min(2, level));
	s.ffa = type == kFreeForAll;
	s.expansion = expansion || map.expansion;
	if (type == kOneOnOne) {  // always an opponent
		s.computers.push_back({starts[1], pick(computers[0])});
		return s;
	}
	for (size_t k = 1; k < starts.size() && k <= 7; ++k)
		if (computers[k - 1] >= 0) s.computers.push_back({starts[k], pick(computers[k - 1])});
	if (type == kTeams) {
		s.teams.assign(8, 1);
		for (size_t k = 0; k < starts.size() && k < 8; ++k) s.teams[size_t(starts[k])] = std::max(1, std::min(8, teams[k]));
	}
	return s;
}

inline void start_skirmish(int width, int height, const std::string& map, const Skirmish& s) {
	close_game();
	open_archive(3, map);
	int races[8], controllers[8];
	for (int i = 0; i != 8; ++i) {
		races[i] = 1;
		controllers[i] = 0;
	}
	races[s.me] = s.race;
	controllers[s.me] = 1;
	for (const auto& c : s.computers) {
		races[c.first] = c.second;
		controllers[c.first] = 2;
	}
	// Melee: the computers form a team; free for all: each for itself.
	const bool team_game = s.teams.size() == 8;
	configured_init(width, height, s.me, races, controllers, s.level, s.expansion, s.ffa, false, team_game ? s.teams.data() : nullptr, team_game);
}

// A scenario as it was started.
struct Scenario {
	int race = 1;  // the player's, when the map lets the player choose

	std::string encode() const { return "scenario race=" + std::to_string(race); }
	static bool decode(const std::string& text, Scenario& out) {
		Scenario s;
		if (sscanf(text.c_str(), "scenario race=%d", &s.race) != 1 || s.race < 0 || s.race > 2) return false;
		out = s;
		return true;
	}
};

// The race the player gets on a scenario's map: the map's own, else the one chosen.
inline int scenario_race(const vita_maps::MapInfo& map, int chosen, uint32_t seed) {
	const int slot = std::max(0, map.human_slot()), side = map.sides[slot];
	if (side <= 2) return side;
	if (side == 5 && chosen >= 0 && chosen <= 2) return chosen;  // the player chooses
	return int(std::mt19937(seed)() % 3);
}

// The map's first human slot is the player's; the other human slots keep their units, idle,
// and the map's computers follow its triggers, as in the campaign.
inline void start_scenario(int width, int height, const vita_maps::MapInfo& map, const Scenario& s, uint32_t seed) {
	const int slot = map.human_slot();
	if (slot < 0) throw std::runtime_error("No human player in this map");
	close_game();
	open_archive(3, map.path);
	g_campaign_prefix = "";
	g_campaign_expansion = map.expansion;
	bwgame::mp_slot player{slot, bwgame::race_t(s.race)};
	init_game(width, height, slot, &player, 1, true);
	// Races left to the players' choice, or to chance, in the map.
	std::mt19937 random(seed);
	for (int i = 0; i != 12; ++i) {
		auto& p = g_ui->st.players[i];
		if (int(p.race) > 2) p.race = i == slot ? bwgame::race_t(s.race) : bwgame::race_t(random() % 3);
	}
	g_ui->rep.game_name = "OpenBW Scenario";
}

}  // namespace vita_custom
