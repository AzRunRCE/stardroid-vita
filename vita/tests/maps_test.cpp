// PC test of the player's maps on the Vita: the catalog of a Maps folder, the quick match
// against several computers, the scenarios with their triggers, and their saved games.
//   maps_test DATA_DIR MAPS_DIR OUTPUT_PREFIX
// Writes OUTPUT_PREFIX-cache.txt (the catalog) and the menu's screens: -step1.ppm to -step3.ppm, -view.ppm...
// MAPS_DIR: the game's Maps folder (with its scenario/ and campaign/ folders).
#include "../../native/runtime.cpp"
#include "../src/hud/portrait.h"  // first: through campaign/ its path passes 260 characters on Windows
#include "../src/campaign/story.h"
#include "../src/campaign/menu.h"
#include "../src/custom_game.h"
#include "../src/replays.h"
#include <chrono>
#include <cstdio>

static constexpr int kW = 960, kH = 544;
static int failures = 0;

static void check(bool ok, const std::string& what) {
	printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
	if (!ok) ++failures;
}

static void save_ppm(const std::string& path, const vita_art::Canvas& c, const uint8_t* wpe) {
	FILE* f = fopen(path.c_str(), "wb");
	if (!f) return;
	fprintf(f, "P6\n%d %d\n255\n", c.width, c.height);
	for (int y = 0; y != c.height; ++y)
		for (int x = 0; x != c.width; ++x) fwrite(wpe + c.pixels[size_t(y) * c.pitch + x] * 4, 1, 3, f);
	fclose(f);
}

// The menu as the Vita shows it: the page, then the map's picture over it.
static void save_menu(const std::string& path, vita_campaign::Menu& menu, double now = 0) {
	std::vector<uint8_t> pixels(size_t(kW) * kH);
	vita_art::Canvas c{pixels.data(), kW, kW, kH};
	menu.draw(c, now);
	const uint8_t* wpe = menu.palette();
	const auto& p = menu.shown;
	std::vector<uint8_t> out;
	for (int y = 0; y != kH; ++y)
		for (int x = 0; x != kW; ++x) {
			const bool over = p.visible && x >= p.x && x < p.x + p.w && y >= p.y && y < p.y + p.h;
			const uint32_t v = over ? p.pixels[size_t(y - p.y) * size_t(p.w) + size_t(x - p.x)] : 0;
			for (int k = 0; k != 3; ++k) out.push_back(over ? uint8_t(v >> (8 * k)) : wpe[pixels[size_t(y) * kW + x] * 4 + k]);
		}
	if (FILE* f = fopen(path.c_str(), "wb")) {
		fprintf(f, "P6\n%d %d\n255\n", kW, kH);
		fwrite(out.data(), 1, out.size(), f);
		fclose(f);
	}
}

static double ms_since(std::chrono::steady_clock::time_point start) {
	return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

static int units_of(int owner) {
	int n = 0;
	for (auto* u : bwgame::ptr(g_ui->st.player_units[owner])) n += u->sprite != nullptr;
	return n;
}

static const vita_maps::MapInfo* find(const vita_maps::Catalog& catalog, const std::string& file) {
	for (const auto& m : catalog.maps)
		if (m.path.size() >= file.size() && m.path.compare(m.path.size() - file.size(), file.size(), file) == 0) return &m;
	return nullptr;
}

int main(int argc, char** argv) {
	try {
		if (argc < 4) throw std::runtime_error("usage: maps_test DATA_DIR MAPS_DIR OUTPUT_PREFIX");
		const std::string data = argv[1], cache = argv[3] + std::string("-cache.txt");
		std::string root = argv[2];
		if (root.back() != '/') root += '/';
		if (const char* code = getenv("MAPS_LANGUAGE")) vita_text::language() = std::max(0, vita_text::language_from_code(code));
		open_archive(0, data + "/StarDat.mpq");
		open_archive(1, data + "/BrooDat.mpq");
		open_archive(2, data + "/Patch_rt.mpq");

		// ---- the catalog
		remove(cache.c_str());
		constexpr int kSlot = 10;
		int unreadable = 0;
		const auto reader = [&](const std::string& path) {
			std::vector<uint8_t> chk;
			try {
				open_archive(kSlot, path);
				const auto bytes = read_asset(kSlot, "staredit\\scenario.chk");
				chk.assign(bytes.begin(), bytes.end());
			} catch (const std::exception& error) {
				printf("     unreadable %s: %s\n", path.c_str(), error.what());
				++unreadable;
			}
			return chk;
		};
		vita_maps::Catalog catalog;
		auto start = std::chrono::steady_clock::now();
		catalog.scan(root, cache, reader);
		open_archive(kSlot, "");
		const double first = ms_since(start);
		const auto melee = catalog.melee();
		const auto scenarios = catalog.scenarios();
		printf("     %u maps, %u melee, %u scenarios, %d unreadable, %.0f ms\n", unsigned(catalog.maps.size()), unsigned(melee.size()),
			unsigned(scenarios.size()), unreadable, first);
		for (const auto* m : scenarios) printf("     scenario %-40s (%d) %s\n", m->name.c_str(), m->players(), m->folder.c_str());
		int shown = 0;
		for (const auto* m : melee)
			if (shown++ < 12) printf("     melee    %-40s (%d) %s%s\n", m->name.c_str(), m->players(), m->folder.c_str(), m->expansion ? " BW" : "");
		for (const auto& m : catalog.maps)
			if (!m.melee() && !m.playable_scenario()) printf("     neither  %s ok=%d starts=%d humans=%d\n", m.path.c_str(), m.ok, m.start_count(), m.human_count());
		check(catalog.maps.size() > 100 && melee.size() > 100, "the melee maps are listed");
		check(scenarios.size() >= 10, "the scenarios are listed");
		const auto* wakka = find(catalog, "scenario/(2)Wakka Wakka.scm");
		const auto* enslavers = find(catalog, "campaign/(1)Enslavers01.scm");
		const auto* lost_temple = find(catalog, "(4)Lost Temple.scm");
		check(wakka && wakka->playable_scenario(), "Wakka Wakka is a scenario");
		check(enslavers && enslavers->playable_scenario(), "Enslavers 1 is a scenario");
		check(lost_temple && lost_temple->melee() && lost_temple->start_count() == 4, "Lost Temple is a 4 players melee map");
		check(catalog.maps.front().folder.empty(), "the root's maps first");
		start = std::chrono::steady_clock::now();
		vita_maps::Catalog again;
		again.scan(root, cache, [&](const std::string& path) { printf("     read again %s\n", path.c_str()); return std::vector<uint8_t>(); });
		const double second = ms_since(start);
		check(again.read_count == 0 && again.maps.size() == catalog.maps.size() && again.scenarios().size() == scenarios.size(),
			"the second scan takes everything from the cache (" + std::to_string(int(second)) + " ms)");
		if (!lost_temple || !enslavers || !wakka) throw std::runtime_error("maps missing");

		// ---- the maps' pictures
		vita_maps::PicturePainter painter;
		const auto read_picture = [&](const std::string& path, vita_maps::Picture& out) {
			const auto chk = reader(path);
			open_archive(kSlot, "");
			return painter.paint(chk, out);
		};
		{
			int drawn = 0, missing = 0, dark = 0;
			for (const auto& m : catalog.maps) {
				if (!m.melee() && !m.solo_scenario()) continue;
				vita_maps::Picture p;
				if (!read_picture(m.path, p) || p.width != m.width * 4 || p.height != m.height * 4 || int(p.starts.size()) < m.start_count()) {
					printf("     no picture: %s\n", m.path.c_str());
					++missing;
					continue;
				}
				++drawn;
				uint64_t light = 0;
				for (uint32_t c : p.pixels) light += (c & 255) + (c >> 8 & 255) + (c >> 16 & 255);
				dark += light / p.pixels.size() < 24;
			}
			check(drawn > 150 && !missing && !dark, std::to_string(drawn) + " maps have their picture, " + std::to_string(dark) + " too dark");
		}

		// ---- a custom game's three steps: the map, the rules, the players
		{
			using Menu = vita_campaign::Menu;
			Menu menu;
			menu.melee = melee;
			menu.scenarios = scenarios;
			menu.own_maps = true;
			menu.read_picture = read_picture;
			int changes = 0;
			menu.options_changed = [&] { ++changes; };
			menu.load(kW, kH);
			menu.lists_changed();
			using namespace vita_controls;
			const std::string out = argv[3];
			menu.press(kCross);  // one player
			menu.press(kCross);  // Brood War, chosen first
			menu.press(kDown);   // from Protoss, Episode IV, in the middle: Zerg on the right
			menu.press(kDown);   // Load Game
			menu.press(kDown);   // Custom Game
			check(menu.press(kCross) == 0 && menu.current() == Menu::kCustom && menu.chosen_map(), "custom game: the maps first");
			// Every map offered, by tab: the melee maps, the scenarios for one player, nothing else.
			const auto walk = [&](const std::function<bool(const vita_maps::MapInfo&)>& right) {
				std::vector<const vita_maps::MapInfo*> seen;
				bool good = true;
				while (menu.chosen_map() && std::find(seen.begin(), seen.end(), menu.chosen_map()) == seen.end()) {
					good = good && right(*menu.chosen_map());
					seen.push_back(menu.chosen_map());
					menu.press(kDown);
				}
				return good ? int(seen.size()) : -1;
			};
			int alone = 0;
			for (const auto* m : scenarios) alone += m->solo_scenario();
			check(walk([](const vita_maps::MapInfo& m) { return m.melee() || m.solo_scenario(); }) == int(melee.size()) + alone && alone > 0 && alone < int(scenarios.size()),
				"all the maps a game alone can play, " + std::to_string(alone) + " scenarios of " + std::to_string(scenarios.size()));
			menu.press(kR);
			const int two = walk([](const vita_maps::MapInfo& m) { return m.melee() && m.start_count() == 2; });
			menu.press(kR);
			menu.press(kR);
			const int four = walk([](const vita_maps::MapInfo& m) { return m.melee() && m.start_count() == 4; });
			menu.press(kL);
			menu.press(kL);
			menu.press(kL);
			menu.press(kL);  // before "All": the last tab
			const int scripted = walk([](const vita_maps::MapInfo& m) { return m.solo_scenario(); });
			check(two > 10 && four > 30 && scripted == alone, "the tabs: " + std::to_string(two) + " maps for 2, " + std::to_string(four) + " for 4, " +
					std::to_string(scripted) + " scenarios");
			// A scenario: its own settings, nothing to choose in the rules.
			save_menu(out + "-scenario.ppm", menu, 0);
			save_menu(out + "-scenario.ppm", menu, 1000);  // rested: its picture
			check(menu.shown.visible, "the map the list rests on is shown");
			menu.press(kCross);
			check(menu.current() == Menu::kRules && menu.game_type() == Menu::kMapSettings, "a scenario keeps its map's settings");
			menu.press(kRight);
			menu.press(kCross);
			check(menu.current() == Menu::kPlayers && menu.game_type() == Menu::kMapSettings && menu.press(kCross) == Menu::kScenario, "a scenario is played");
			menu.press(kCircle);
			menu.press(kCircle);
			check(menu.current() == Menu::kCustom && menu.chosen_map() && menu.chosen_map()->solo_scenario(), "CIRCLE goes back, step by step, to the map");
			// Lost Temple, four players.
			for (int i = 0; i != 4; ++i) menu.press(kR);
			for (int i = 0; i != 100 && menu.chosen_map() != lost_temple; ++i) menu.press(kDown);
			check(menu.chosen_map() == lost_temple && menu.options.map_filter == 4, "Lost Temple in the maps for 4");
			save_menu(out + "-step1.ppm", menu, 2000);
			save_menu(out + "-step1.ppm", menu, 3000);
			menu.press(kTriangle);
			check(menu.current() == Menu::kMapView, "TRIANGLE shows the map");
			save_menu(out + "-view.ppm", menu, 3000);
			check(menu.shown.visible && menu.shown.h == kH, "over the whole screen's height");
			menu.press(kCircle);
			check(menu.current() == Menu::kCustom, "CIRCLE closes it");
			menu.press(kCross);
			check(menu.current() == Menu::kRules && menu.game_type() == Menu::kMelee && menu.options.map == lost_temple->path, "then the rules, a melee first");
			menu.press(kRight);
			check(menu.game_type() == Menu::kFreeForAll, "the game type changes");
			menu.press(kRight);
			check(menu.game_type() == Menu::kTeamGame, "to a team game");
			menu.press(kDown);
			menu.press(kRight);  // hard
			save_menu(out + "-step2.ppm", menu, 3000);
			check(menu.options.level == 2 && menu.shown.visible, "the difficulty changes, the map still shown");
			menu.press(kStart);
			check(menu.current() == Menu::kPlayers, "then the players");
			menu.press(kDown);      // the first computer
			menu.press(kRight);     // random -> Zerg
			menu.press(kSquare);    // team 2 -> 3
			menu.press(kDown);
			menu.press(kRight);     // closed -> random, team 1
			save_menu(out + "-step3.ppm", menu, 3000);
			check(menu.options.computers[0] == 0 && menu.options.computers[1] == Menu::kRandom && menu.options.teams[1] == 3 && changes >= 6,
				"the players' races and teams change");
			menu.press(kUp);
			menu.press(kSquare);
			menu.press(kSquare);  // 3 -> 4 -> 1: everyone in team 1
			check(menu.press(kCross) == 0 && !menu.notice.empty(), "one team alone does not start: " + menu.notice);
			menu.press(kSquare);
			check(menu.press(kCross) == Menu::kQuickMatch && menu.options.map == lost_temple->path, "CROSS plays the map");
			// Touch: the next and back buttons, a tab, a row twice.
			const auto touch = [&](int x, int y) { return menu.tap(menu.fit.screen_x(x), menu.fit.screen_y(y)); };
			touch(60, 450);
			check(menu.current() == Menu::kRules, "touch: Back");
			touch(300, 80);
			check(menu.game_type() == Menu::kOneOnOne, "touch: the game type");
			touch(450, 450);
			check(menu.current() == Menu::kPlayers, "touch: Next");
			save_menu(out + "-duel.ppm", menu, 3000);
			touch(60, 25);
			check(menu.current() == Menu::kCustom, "touch: the first step");
			touch(450, 120);
			check(menu.current() == Menu::kMapView, "touch: the map's picture");
			touch(450, 120);
			touch(100, 120);
			const auto* touched = menu.chosen_map();
			touch(100, 120);
			check(touched && menu.current() == Menu::kRules && menu.chosen_map() == touched, "touch: a map chosen, then opened");

			// The plans of each game type.
			const int computers[7] = {0, vita_custom::kRandom, -1, -1, -1, -1, -1}, closed[7] = {-1, -1, -1, -1, -1, -1, -1};
			const int teams[8] = {1, 2, 1, 2, 1, 2, 1, 2};
			const auto custom = vita_custom::plan_custom(*lost_temple, 1, computers, 2, vita_custom::kFreeForAll, teams, true, 99);
			check(custom.computers.size() == 2 && custom.ffa && custom.level == 2 && custom.computers[0].second == 0 && custom.teams.empty(),
				"free for all planned: " + custom.encode());
			const auto duel = vita_custom::plan_custom(*lost_temple, 1, closed, 1, vita_custom::kOneOnOne, teams, true, 99);
			check(duel.computers.size() == 1 && !duel.ffa, "a duel always has its opponent: " + duel.encode());
			const auto team_plan = vita_custom::plan_custom(*lost_temple, 1, computers, 1, vita_custom::kTeams, teams, true, 99);
			check(team_plan.teams.size() == 8 && team_plan.teams[size_t(team_plan.me)] == 1 && team_plan.teams[size_t(team_plan.computers[0].first)] == 2 &&
					team_plan.teams[size_t(team_plan.computers[1].first)] == 1, "teams planned: " + team_plan.encode());
			for (const auto& plan : {custom, duel, team_plan}) {
				vita_custom::Skirmish read_back;
				check(vita_custom::Skirmish::decode(plan.encode(), read_back) && read_back.encode() == plan.encode() && read_back.teams == plan.teams,
					"the plan is written and read back");
			}
			// Back from a game with the lists read again: the map played still chosen.
			const std::string kept = menu.options.map;
			menu.melee.erase(menu.melee.begin());
			menu.lists_changed();
			check(menu.chosen_map() && menu.chosen_map()->path == kept, "the map chosen stays when the list changes");
			// StarCraft: no Brood War map.
			menu.press(kCircle);
			menu.options.expansion = 0;
			menu.options.map_filter = 0;
			menu.lists_changed();
			check(walk([](const vita_maps::MapInfo& m) { return !m.expansion; }) > 100, "StarCraft lists only its own maps");
			// A network game: every melee map, no scenario.
			menu.network = true;
			menu.lists_changed();
			check(walk([](const vita_maps::MapInfo& m) { return m.melee(); }) == int(menu.melee.size()), "the network lists every melee map, no scenario");
			menu.options.map_filter = 4;
			menu.lists_changed();
			for (int i = 0; i != 100 && menu.chosen_map() != lost_temple; ++i) menu.press(kDown);
			menu.options.game_type = Menu::kTeamGame;
			const vita_net::Lobby net_lobby = menu.network_lobby();
			check(net_lobby.seats.size() == 4 && net_lobby.seats[1].kind == vita_net::kOpen && net_lobby.starts == lost_temple->starts &&
					net_lobby.map == lost_temple->name && net_lobby.team_game() && net_lobby.seats[2].team == menu.options.teams[2],
				"network game: the chosen map's lobby, its slots open");
			menu.press(kCross);
			save_menu(out + "-net-rules.ppm", menu, 3000);
			check(menu.current() == Menu::kRules && menu.press(kCross) == Menu::kHostGame, "network game: its players come in the lobby");
			menu.options.game_type = Menu::kOneOnOne;
			check(menu.network_lobby().seats.size() == 2, "network duel: two seats");
		}

		// ---- a team game: the ally and the enemies
		{
			const int computers[7] = {1, 0, 2, -1, -1, -1, -1}, teams[8] = {1, 2, 1, 2, 1, 1, 1, 1};
			const auto plan = vita_custom::plan_custom(*lost_temple, 1, computers, 2, vita_custom::kTeams, teams, true, 5);
			vita_custom::start_skirmish(kW, kH, lost_temple->path, plan);
			const int ally = plan.computers[1].first, enemy = plan.computers[0].first, enemy2 = plan.computers[2].first;
			const auto& st = g_ui->st;
			check(st.alliances[plan.me][ally] && st.alliances[ally][plan.me] && !st.alliances[plan.me][enemy] && st.alliances[enemy][enemy2] &&
					!st.alliances[ally][enemy] && (st.shared_vision[plan.me] >> ally & 1), "teams: the ally, the enemies, the shared sight");
			for (int i = 0; i != 24 * 60; ++i) native_step();
			check(value_query(7, 0) == 0, "the team game goes on");
			auto state = save_game();
			const int frame = value_query(8, 0);
			vita_custom::Skirmish again_plan;
			check(vita_custom::Skirmish::decode(plan.encode(), again_plan), "its setup is read back");
			vita_custom::start_skirmish(kW, kH, lost_temple->path, again_plan);
			restore_game(state);
			check(value_query(8, 0) == frame && g_ui->st.alliances[plan.me][ally], "a saved team game is loaded again");
			const auto kill = [&](int owner) {
				std::vector<bwgame::unit_t*> units;
				for (auto* u : bwgame::ptr(g_ui->st.player_units[size_t(owner)])) units.push_back(u);
				for (auto* u : units) g_ui->kill_unit(u);
			};
			kill(enemy);
			for (int i = 0; i != 96; ++i) native_step(), g_ui->poll_events();
			check(value_query(7, 0) == 0, "one enemy of two lost: the game goes on");
			kill(enemy2);
			for (int i = 0; i != 96 && !value_query(7, 0); ++i) native_step(), g_ui->poll_events();
			check(value_query(7, 0) == 1, "both enemies lost: victory with the ally");
			close_game();
		}

		// ---- every map offered starts (MAPS_ALL=1)
		if (getenv("MAPS_ALL")) {
			int started = 0, bad = 0;
			for (const auto& m : catalog.maps) {
				if (!m.melee() && !m.solo_scenario()) continue;
				try {
					if (m.scenario) {
						vita_custom::start_scenario(kW, kH, m, vita_custom::Scenario{vita_custom::scenario_race(m, 1, 3)}, 3);
					} else {
						const int everyone[7] = {0, 1, 2, 0, 1, 2, 0}, teams[8] = {1, 2, 1, 2, 1, 2, 1, 2};
						const auto plan = vita_custom::plan_custom(m, 1, everyone, 1, vita_custom::kMelee, teams, true, 3);
						vita_custom::start_skirmish(kW, kH, m.path, plan);
						for (const auto& c : plan.computers)
							if (!units_of(c.first)) throw std::runtime_error("a computer has no unit");
					}
					if (!units_of(g_ui->my_player)) throw std::runtime_error("the player has no unit");
					for (int i = 0; i != 24 * 10; ++i) native_step();
					if (value_query(7, 0)) throw std::runtime_error("over after ten seconds");
					++started;
				} catch (const std::exception& error) {
					printf("     %s: %s\n", m.path.c_str(), error.what());
					++bad;
				}
			}
			close_game();
			check(!bad, "every map offered starts: " + std::to_string(started) + ", " + std::to_string(bad) + " do not");
		}

		// ---- the quick match: three computers
		const auto plan = vita_custom::plan_skirmish(*lost_temple, 2, 3, vita_custom::kRandom, 1, 1234);
		check(plan.computers.size() == 3 && plan.race == 2, "three computers planned: " + plan.encode());
		vita_custom::Skirmish decoded;
		check(vita_custom::Skirmish::decode(plan.encode(), decoded) && decoded.encode() == plan.encode(), "the plan is written and read back");
		check(vita_custom::plan_skirmish(*lost_temple, 1, 9, 1, 1, 5).computers.size() == 3, "no more computers than start locations");
		vita_custom::start_skirmish(kW, kH, lost_temple->path, plan);
		check(g_ui->my_player == plan.me && int(g_ui->my_race) == 2, "the player is Protoss in slot " + std::to_string(plan.me));
		std::vector<int> before;
		for (const auto& c : plan.computers) before.push_back(units_of(c.first));
		for (int i = 0; i != 24 * 120; ++i) native_step();
		bool all_grew = true;
		for (size_t i = 0; i != plan.computers.size(); ++i) {
			const int now = units_of(plan.computers[i].first);
			printf("     computer slot %d race %d: %d -> %d units\n", plan.computers[i].first, plan.computers[i].second, before[i], now);
			all_grew &= now > before[i];
		}
		check(all_grew, "every computer builds in the first two minutes");
		check(g_ui->st.alliances[plan.computers[0].first][plan.computers[1].first] && !g_ui->st.alliances[plan.me][plan.computers[0].first],
			"the computers are allied against the player");
		check(value_query(7, 0) == 0, "the game goes on");
		const auto quick_state = save_game();
		const int quick_frame = value_query(8, 0);

		// ---- its replay, kept, listed, read and played back to the same game
		{
			const uint64_t expected = uint64_t(bwgame::sim_checksum(g_ui->st));
			const auto bytes = native_replay::save();
			check(bytes.size() > 1000, "the quick match is recorded: " + std::to_string(bytes.size()) + " bytes");
			const std::string folder = std::string(argv[3]) + "-replays/";
			for (const auto& r : vita_replays::list(folder)) remove(r.path.c_str());
			const std::string name = vita_replays::file_name(lost_temple->name, 202612101405);
			check(name == "2026-12-10 14h05 The Lost Temple.rep", "a replay's name: " + name);
			check(vita_replays::file_name("Big: Game? \\x/ \xe9t\xe9", 202601020304) == "2026-01-02 03h04 Big Game x _t_.rep", "a name the console accepts");
			check(vita_replays::write(folder, name, bytes) && vita_replays::write(folder, vita_replays::file_name("Older", 202612091200), bytes),
				"replays written");
			const auto listed = vita_replays::list(folder);
			check(listed.size() == 2 && listed[0].name == "2026-12-10 14h05 The Lost Temple" && listed[1].name == "2026-12-09 12h00 Older",
				"replays listed newest first");
			const auto back = listed.empty() ? std::vector<uint8_t>() : vita_replays::read(listed[0].path);
			check(back == bytes, "a replay read back");
			const auto summary = vita_replays::summary(native_replay::info(back.data(), back.size()));
			check(summary.ok && summary.frames == quick_frame && summary.players.size() == 4 && summary.expansion,
				"its summary: " + summary.map + ", " + summary.length() + ", " + std::to_string(summary.players.size()) + " players");
			{  // the menu's list: Load Replay on the races' screen
				using Menu = vita_campaign::Menu;
				using namespace vita_controls;
				Menu menu;
				menu.load(kW, kH);
				menu.replays = listed;
				int read = 0;
				menu.replay_summary = [&](const vita_replays::Replay& r) {
					++read;
					const auto b = vita_replays::read(r.path);
					return vita_replays::summary(native_replay::info(b.data(), b.size()));
				};
				menu.press(kCross);  // one player
				menu.press(kCross);  // Brood War
				for (int i = 0; i != 4; ++i) menu.press(kDown);  // Zerg, Load Game, Custom Game, Load Replay
				check(menu.press(kCross) == 0 && menu.current() == Menu::kReplayList, "the replays' screen opens");
				std::vector<uint8_t> pixels(size_t(kW) * kH);
				vita_art::Canvas canvas{pixels.data(), kW, kW, kH};
				menu.draw(canvas);
				menu.draw(canvas);
				save_ppm(argv[3] + std::string("-replays.ppm"), canvas, menu.palette());
				check(read == 1, "the chosen replay is read once");
				menu.press(kDown);
				check(menu.press(kCross) == Menu::kReplay - 1, "CROSS watches the chosen replay");
				menu.press(kCircle);
				check(menu.current() == Menu::kCampaign, "CIRCLE goes back to the races");
			}
			{  // the local network's screens: the games heard, then a lobby
				using Menu = vita_campaign::Menu;
				using namespace vita_controls;
				Menu menu;
				menu.melee = melee;
				menu.own_maps = true;
				menu.read_picture = read_picture;
				menu.load(kW, kH);
				menu.lists_changed();
				menu.press(kDown);  // Multiplayer
				check(menu.press(kCross) == 0 && menu.current() == Menu::kNetwork, "multiplayer opens the local network");
				vita_net::Found game;
				game.address = "192.168.1.20", game.name = "Alice", game.map = "The Lost Temple", game.humans = 1, game.open = 2;
				menu.games = {game};
				menu.net_line = "Name: Bob     Your address: 192.168.1.21";
				std::vector<uint8_t> pixels(size_t(kW) * kH);
				vita_art::Canvas canvas{pixels.data(), kW, kW, kH};
				menu.draw(canvas);
				save_ppm(argv[3] + std::string("-network.ppm"), canvas, menu.palette());
				check(menu.press(kTriangle) == Menu::kEditName, "TRIANGLE changes the name");
				menu.press(kDown);
				check(menu.press(kCross) == Menu::kJoin, "CROSS joins the game heard");
				menu.press(kUp);
				check(menu.press(kCross) == 0 && menu.current() == Menu::kCustom && menu.network, "Create Game opens the maps");
				menu.press(kCircle);
				check(menu.current() == Menu::kNetwork && !menu.network, "CIRCLE goes back to the network");
				vita_net::Lobby l;
				l.map = "The Lost Temple";
				l.game_type = vita_net::Lobby::kTeamGame;
				l.seats.resize(4);
				l.seats[0] = vita_net::Seat{vita_net::kHuman, 1, -1, true, "Alice", true};
				l.seats[1] = vita_net::Seat{vita_net::kHuman, 3, -1, false, "Bob"};
				l.seats[2] = vita_net::Seat{vita_net::kComputer, 0, -1, true, ""};
				l.seats[3] = vita_net::Seat{vita_net::kOpen, 3, -1, false, ""};
				for (int k = 0; k != 4; ++k) l.seats[size_t(k)].team = k % 2 + 1;
				std::vector<std::pair<int, int>> changes;
				std::vector<int> team_changes;
				menu.team_changed = [&](int seat) { team_changes.push_back(seat); };
				menu.lobby = &l;
				menu.lobby_map = lost_temple;
				menu.lobby_can_go = false;
				menu.lobby_host = true;
				menu.lobby_me = 0;
				menu.lobby_status = "Waiting for players.";
				menu.seat_changed = [&](int seat, int step) { changes.push_back({seat, step}); };
				menu.open_lobby();
				save_menu(argv[3] + std::string("-lobby.ppm"), menu);
				check(menu.shown.visible, "the lobby shows the map");
				menu.press(kTriangle);
				check(menu.current() == Menu::kMapView, "TRIANGLE shows the lobby's map");
				menu.press(kCircle);
				check(menu.current() == Menu::kLobby, "CIRCLE goes back to the lobby");
				menu.press(kDown);
				menu.press(kRight);
				menu.press(kSquare);
				check(team_changes.size() == 1 && team_changes[0] == 1, "SQUARE changes a seat's team");
				check(changes.size() == 1 && changes[0] == std::make_pair(1, 1), "the host changes a seat");
				check(menu.press(kStart) == Menu::kLobbyStart && menu.press(kCircle) == Menu::kLobbyLeave, "START begins, CIRCLE leaves");
				menu.lobby_host = false;
				menu.lobby_me = 1;
				menu.press(kUp);
				menu.press(kLeft);
				check(changes.size() == 2 && changes[1] == std::make_pair(1, -1) && menu.press(kStart) == 0, "a player changes only its own race");
				check(menu.press(kCross) == Menu::kLobbyReady, "CROSS: the player is ready");
				menu.leave_lobby("");
				check(menu.current() == Menu::kNetwork && !menu.lobby_map, "the lobby left: the network's games");
			}
			const auto started = std::chrono::steady_clock::now();
			native_replay::open(back.data(), back.size());
			openbw_resize(kW, kH);
			check(native_replay::is_active() && openbw_framebuffer_width() == kW && openbw_framebuffer_height() == kH, "the replay opens at the screen's size");
			while (value_query(8, 0) < quick_frame) {
				const int before = value_query(8, 0);
				native_step();
				if (value_query(8, 0) == before) break;
			}
			const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
			check(value_query(8, 0) == quick_frame && uint64_t(bwgame::sim_checksum(g_ui->st)) == expected,
				"the replay plays the same game to frame " + std::to_string(value_query(8, 0)) + " (" + std::to_string(int(ms)) + " ms)");
			native_step();
			check(value_query(8, 0) == quick_frame, "the replay stops at its end");
			native_replay::set_view(plan.computers[0].first);
			check(native_replay::viewpoint == plan.computers[0].first && g_ui->fog_player == plan.computers[0].first, "the replay seen by a computer");
			native_replay::set_view(-1);
			check(native_replay::viewpoint == -1, "the replay seen by all");
			std::vector<uint8_t> damaged = bytes;
			damaged[damaged.size() / 2] ^= 0x55;
			check(!vita_replays::summary([&] {
				try {
					return native_replay::info(damaged.data(), damaged.size());
				} catch (const std::exception&) {
					return std::string();
				}
			}()).ok, "a damaged replay is refused");
			close_game();
		}
		{
			auto state = quick_state;
			const int frame = quick_frame;
			vita_custom::start_skirmish(kW, kH, lost_temple->path, decoded);
			restore_game(state);
			check(value_query(8, 0) == frame && g_ui->my_player == plan.me, "a saved quick match is loaded again");
			for (int i = 0; i != 24 * 5; ++i) native_step();
		}

		// ---- a scenario played alone
		vita_custom::Scenario chosen{0};
		chosen.race = vita_custom::scenario_race(*enslavers, 0, 7);
		vita_custom::start_scenario(kW, kH, *enslavers, chosen, 7);
		check(g_campaign != nullptr && g_ui->my_player == enslavers->human_slot(), "Enslavers 1 starts as a mission, slot " + std::to_string(g_ui->my_player));
		vita_campaign::Story story(openbw_campaign_chk(), size_t(openbw_campaign_chk_len()), g_ui->my_player);
		printf("     briefing actions %u, objectives \"%s\"\n", unsigned(story.actions.size()), story.objectives.substr(0, 60).c_str());
		check(!story.actions.empty(), "its briefing is read");
		story.enter_mission();
		const int minerals = g_ui->st.current_minerals[g_ui->my_player];
		for (int i = 0; i != 24 * 90; ++i) {
			native_step();
			story.poll();
		}
		printf("     minerals %d -> %d\n", minerals, g_ui->st.current_minerals[g_ui->my_player]);
		check(minerals == 0 && g_ui->st.current_minerals[g_ui->my_player] > 0, "its triggers run (Set Resources)");
		check(units_of(g_ui->my_player) > 0 && value_query(7, 0) == 0, "the player has units and the mission goes on");
		{
			auto state = save_game();
			const int frame = value_query(8, 0);
			vita_custom::Scenario back;
			check(vita_custom::Scenario::decode(chosen.encode(), back), "the scenario setup is read back");
			vita_custom::start_scenario(kW, kH, *enslavers, back, 7);
			restore_game(state);
			check(value_query(8, 0) == frame, "a saved scenario is loaded again");
		}

		// ---- a scenario for two
		const int race = vita_custom::scenario_race(*wakka, 1, 9);
		vita_custom::start_scenario(kW, kH, *wakka, vita_custom::Scenario{race}, 9);
		vita_campaign::Story wakka_story(openbw_campaign_chk(), size_t(openbw_campaign_chk_len()), g_ui->my_player);
		wakka_story.enter_mission();
		int seen = 0, texts = 0, revision = wakka_story.message_revision;
		for (int i = 0; i != 24 * 60; ++i) {
			native_step();
			wakka_story.poll();
			if (wakka_story.message_revision != revision && !wakka_story.message.empty()) {
				if (texts < 3) printf("     text: %s\n", wakka_story.message.substr(0, 70).c_str());
				++texts;
				revision = wakka_story.message_revision;
			}
		}
		printf("     %d texts\n", texts);
		for (int p = 0; p != 8; ++p) seen += units_of(p) > 0;
		printf("     Wakka Wakka: race %d, %d players with units, outcome %d\n", race, seen, value_query(7, 0));
		check(units_of(g_ui->my_player) > 0, "Wakka Wakka gives the player units");
		close_game();
	} catch (const std::exception& error) {
		printf("FAIL %s\n", error.what());
		return 1;
	}
	printf("%d failures\n", failures);
	return failures != 0;
}
