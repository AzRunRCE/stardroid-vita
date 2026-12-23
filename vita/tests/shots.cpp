// PC tool: pictures of the game for its public pages, drawn by the same code as the console.
//   shots DATA_DIR MAP OUTPUT_PREFIX SEED MINUTES RACE
// Computers play each other (free for all); the picture is taken from the side of RACE
// (0 Zerg, 1 Terran, 2 Protoss) when the most shots fly near its units, those selected.
#include "../../native/runtime.cpp"
#include "../src/hud/portrait.h"  // first: through campaign/ its path passes 260 characters on Windows
#include "../src/campaign/story.h"
#include "../src/campaign/menu.h"
#include "../src/custom_game.h"
#include "../src/controls.h"
#include "../src/hud/hud.h"
#include "panel_picture.h"
#include <memory>

static constexpr int kW = 960, kH = 544;

int main(int argc, char** argv) {
	try {
		if (argc < 7) throw std::runtime_error("usage: shots DATA_DIR MAP OUTPUT_PREFIX SEED MINUTES RACE");
		const std::string data = argv[1], prefix = argv[3];
		open_archive(0, data + "/StarDat.mpq");
		open_archive(1, data + "/BrooDat.mpq");
		open_archive(2, data + "/Patch_rt.mpq");
		const int seed = atoi(argv[4]), minutes = atoi(argv[5]), seen = atoi(argv[6]);
		vita_custom::Skirmish s;
		// Slots 0 to 3 of a four-player map: the idle player, then one computer of each race.
		s.me = seed & 3;
		s.race = 1;
		s.level = 2;
		s.ffa = true;
		s.expansion = true;
		for (int k = 1; k != 4; ++k) s.computers.push_back({(s.me + k) & 3, (k + seed / 4) % 3});
		vita_custom::start_skirmish(kW, kH, argv[2], s);
		std::unique_ptr<vita_hud::Hud> huds[8];
		int best[8] = {};
		double now = 1000;
		for (const auto& c : s.computers) {
			if (c.second != seen) continue;
			huds[c.first] = std::make_unique<vita_hud::Hud>(kW, kH);
			huds[c.first]->load(c.second);
		}
		auto& ui = *g_ui;
		using namespace bwgame;
		for (int frame = 0; frame != 24 * 60 * minutes; ++frame) {
			ui.outcome = 0;
			native_step();
			now += 42;
			if (frame < 24 * 60 * 4 || frame % 12) continue;
			std::vector<xy> shots;
			for (auto* b : ptr(ui.st.active_bullets)) if (b->sprite) shots.push_back(b->sprite->position);
			if (shots.size() < 6) continue;
			for (const auto& c : s.computers) {
				if (c.second != seen) continue;
				const int me = c.first;
				int top = 0;
				xy where;
				for (size_t i = 0; i < shots.size(); i += 1 + shots.size() / 12) {
					const xy at = shots[i];
					const auto near = [&](xy p) { return std::abs(p.x - at.x) < 380 && std::abs(p.y - at.y) < 170; };
					int flying = 0, mine = 0, theirs = 0, army = 0;
					for (const auto& p : shots) flying += near(p);
					for (int owner = 0; owner != 8; ++owner)
						for (auto* u : ptr(ui.st.player_units[owner])) {
							if (!u->sprite || !near(u->sprite->position) || (owner != me && ui.unit_is_undetected(u, me))) continue;
							(owner == me ? mine : theirs) += ui.ut_building(u) ? 1 : 2;
							army += owner == me && !ui.ut_turret(u) && vita_controls::Picks{}.fights(u);
						}
					if (mine < 16 || theirs < 12 || army < 8) continue;
					const int score = flying * 5 + std::min(army, 16) * 3 + std::min(mine, 60) + std::min(theirs, 60);
					if (score > top) top = score, where = at;
				}
				if (top <= best[me] * 11 / 10) continue;
				best[me] = top;
				const int old = ui.my_player;
				const auto race = ui.my_race;
				ui.my_player = me;
				ui.my_race = race_t(c.second);
				ui.fog_player = me;
				ui.fog_snapshots.assign(2500, {});
				ui.screen_pos = {where.x - kW / 2, where.y - 210};
				ui.clamp_viewport();
				ui.current_selection_clear();
				std::vector<std::pair<int, unit_t*>> squad;
				for (auto* u : ptr(ui.st.player_units[me])) {
					if (!u->sprite || ui.ut_turret(u) || !vita_controls::Picks{}.fights(u)) continue;
					const xy d = u->sprite->position - where;
					if (std::abs(d.x) < 420 && std::abs(d.y) < 180) squad.push_back({d.x * d.x + d.y * d.y, u});
				}
				std::sort(squad.begin(), squad.end());
				for (size_t i = 0; i != squad.size() && i != 12; ++i) ui.current_selection_add(squad[i].second);
				vita_art::Canvas canvas;
				for (int i = 0; i != 60; ++i) {  // the portrait appears after its static
					openbw_render(now += 50);
					auto& surface = *ui.indexed_surface;
					canvas = {static_cast<uint8_t*>(surface.lock()), int(surface.pitch), kW, kH};
					surface.unlock();
					huds[me]->draw(canvas, now);
				}
				PanelPicture(canvas.pixels, size_t(canvas.pitch), kW, kH, ui.tileset_img.wpe.data(), 100).save(prefix + "-race" + std::to_string(c.second) + ".ppm");
				printf("race %d, %d:%02d: score %d, %d selected\n", c.second, frame / 24 / 60, frame / 24 % 60, top, int(std::min<size_t>(12, squad.size())));
				ui.current_selection_clear();
				ui.my_player = old;
				ui.my_race = race;
				ui.fog_player = -1;
			}
		}
		close_game();
	} catch (const std::exception& e) {
		printf("ERROR %s\n", e.what());
		return 1;
	}
}
