// PC test of the Vita campaign: the mission menu, briefings and the first minutes of missions.
//   campaign_test DATA_DIR STARCRAFT_CD BROODWAR_CD OUTPUT_PREFIX [MISSION_CODE...]
// The CD archives are the INSTALL.EXE of each CD (or StarCraft.mpq / BroodWar.mpq).
// Writes OUTPUT_PREFIX-menu.ppm, -<code>-briefing-<s>.ppm and -<code>-mission.ppm.
#include "../../native/runtime.cpp"
#include "../src/hud/portrait.h"  // first: through campaign/ its path passes 260 characters on Windows
#include "../src/hud/hud.h"
#include "../src/campaign/briefing.h"
#include "../src/campaign/menu.h"
#include "../src/campaign/missions.h"
#include "panel_picture.h"
#include <chrono>
#include <cstdio>

static constexpr int kW = 960, kH = 544;
static int failures = 0;

static void check(bool ok, const std::string& what) {
	printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
	if (!ok) ++failures;
}

static void save(const std::string& path, const vita_art::Canvas& c, const uint8_t* wpe) {
	FILE* f = fopen(path.c_str(), "wb");
	if (!f) return;
	fprintf(f, "P6\n%d %d\n255\n", c.width, c.height);
	std::vector<uint8_t> row(size_t(c.width) * 3);
	for (int y = 0; y != c.height; ++y) {
		for (int x = 0; x != c.width; ++x) {
			const uint8_t* rgb = wpe + c.pixels[size_t(y) * c.pitch + x] * 4;
			row[size_t(x) * 3] = rgb[0];
			row[size_t(x) * 3 + 1] = rgb[1];
			row[size_t(x) * 3 + 2] = rgb[2];
		}
		fwrite(row.data(), 1, row.size(), f);
	}
	fclose(f);
}

// The mixer, as the Vita's audio thread runs it: voices advance and end.
static void mix(double ms) {
	static std::vector<int16_t> out;
	const int n = int(48000 * ms / 1000);
	out.resize(size_t(n) * 2);
	naudio::mix(out.data(), n, 48000);
}

int main(int argc, char** argv) {
	if (argc < 5) {
		printf("campaign_test DATA_DIR STARCRAFT_CD BROODWAR_CD OUTPUT_PREFIX [MISSION_CODE...]\n");
		return 2;
	}
	const std::string data = argv[1], prefix = argv[4];
	std::vector<int> codes;
	for (int i = 5; i < argc; ++i) codes.push_back(atoi(argv[i]));
	if (codes.empty()) codes = {50, 1, 101, 201, 301, 401, 501};
	try {
		open_archive(0, data + "/StarDat.mpq");
		open_archive(1, data + "/BrooDat.mpq");
		open_archive(2, data + "/Patch_rt.mpq");
		std::vector<uint8_t> pixels(size_t(kW) * kH);
		vita_art::Canvas canvas{pixels.data(), kW, kW, kH};

		// The titles: each map's own in the data's language; missions.json's for English data.
		{
			const std::string found[2] = {argv[2], argv[3]};
			std::string opened;
			const auto start = std::chrono::steady_clock::now();
			vita_campaign::titles().refresh(found, [&](const vita_campaign::Mission& m) {
				if (found[m.expansion] != opened) {
					open_archive(9, found[m.expansion]);
					opened = found[m.expansion];
				}
				const auto data = read_asset(9, std::string(m.prefix) + "staredit/scenario.chk");
				return std::vector<uint8_t>(data.begin(), data.end());
			});
			open_archive(9, "");
			const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
			if (FILE* f = fopen((prefix + "-titles.txt").c_str(), "wb")) {
				for (const auto& m : vita_missions::kMissions) fprintf(f, "%d %s\n", m.code, vita_campaign::mission_title(m).c_str());
				fclose(f);
			}
			const auto title = [](int code) { return vita_campaign::mission_title(*vita_campaign::find_mission(code)); };
			const size_t count = vita_campaign::titles().count();
			if (!count) {
				bool same = true;
				for (const auto& m : vita_missions::kMissions) same = same && title(m.code) == vita_text::cp1252(m.title);
				check(same, "titles: English data keeps missions.json's (" + std::to_string(int(ms)) + " ms)");
			} else {
				check(title(1) == "LES TERRES DESERTIQUES" && title(401) == "Coup d'Envoi" && title(405) == "La Chute de l'Empereur (Niveau Z\xe9" "ro)"
					&& title(50) == vita_text::tr("Boot Camp") && count == 63,
					"titles: " + std::to_string(count) + " from the maps (" + std::to_string(int(ms)) + " ms): " + title(1) + ", " + title(401));
			}
			// Kept in a file for the next start, while the archives keep their keys.
			const std::string keys[2] = {found[0] + "\t1", found[1] + "\t2"}, other[2] = {found[0] + "\t1", found[1] + "\t3"};
			const std::string cache = prefix + "-titles-cache.txt";
			vita_campaign::titles().save(cache, keys);
			vita_campaign::Titles kept;
			bool same = kept.load(cache, found, keys) && kept.count() == count;
			for (const auto& m : vita_missions::kMissions) same = same && kept(m) == title(m.code);
			vita_campaign::Titles changed;
			check(same && !changed.load(cache, found, other), "titles: kept in a file, read again only for the same archives");
		}

		// The menus, a funnel: one player, StarCraft, the Zerg race, its third mission; Brood
		// War's missions need their CD; the custom game on the packaged map.
		remove((prefix + "-progress.txt").c_str());
		vita_campaign::Progress progress(prefix + "-progress.txt");
		progress.complete(*vita_campaign::find_mission(50));
		progress.complete(*vita_campaign::find_mission(1));
		using Menu = vita_campaign::Menu;
		Menu menu;
		menu.progress = &progress;
		menu.archive_present = [](bool expansion) { return !expansion; };
		vita_maps::MapInfo weave;
		weave.path = "app0:map.scx";
		weave.name = "Weave";
		weave.ok = true;
		weave.starts = 0x3;
		menu.melee = {&weave};
		menu.load(kW, kH);
		menu.lists_changed();
		using namespace vita_controls;
		menu.draw(canvas, 1000);
		save(prefix + "-main.ppm", canvas, menu.palette());
		check(menu.current() == Menu::kMain && menu.press(kCross) == 0 && menu.current() == Menu::kExpansion,
			"menu: one player asks StarCraft or Brood War");
		menu.draw(canvas, 1500);
		save(prefix + "-expansion.ppm", canvas, menu.palette());
		menu.press(kLeft);  // Brood War comes chosen
		check(menu.press(kCross) == 0 && menu.current() == Menu::kCampaign && menu.options.expansion == 0, "menu: StarCraft's three races");
		menu.draw(canvas, 2000);
		save(prefix + "-races.ppm", canvas, menu.palette());
		menu.press(kLeft);  // from Terran, the episode begun, to Zerg on the left
		check(menu.press(kCross) == 0 && menu.current() == Menu::kMissions, "menu: Zerg's episode opens its missions");
		menu.press(kDown);
		menu.press(kDown);
		check(menu.press(kCross) == 103, "menu: Zerg mission 3 starts");
		menu.draw(canvas, 2500);
		save(prefix + "-menu.ppm", canvas, menu.palette());
		menu.press(kCircle);
		menu.press(kCircle);
		check(menu.current() == Menu::kMain, "menu: CIRCLE goes back up");
		menu.press(kCross);
		menu.press(kRight);  // Brood War
		menu.press(kCross);
		check(menu.current() == Menu::kCampaign && menu.options.expansion == 1 && menu.press(kCross) == 0 && menu.current() == Menu::kMissions
			&& menu.press(kCross) == 0, "menu: no Brood War mission without its CD");
		menu.draw(canvas, 3000);
		save(prefix + "-missions-bw.ppm", canvas, menu.palette());
		menu.press(kCircle);
		menu.draw(canvas, 3500);
		save(prefix + "-races-bw.ppm", canvas, menu.palette());
		menu.press(kDown);
		menu.press(kDown);
		menu.press(kDown);  // from Protoss in the middle: Zerg, Load Game, Custom Game
		check(menu.press(kCross) == 0 && menu.current() == Menu::kCustom && menu.chosen_map() == &weave, "menu: the custom game, on the packaged map");
		check(menu.press(kCross) == 0 && menu.current() == Menu::kRules && menu.press(kCross) == 0 && menu.current() == Menu::kPlayers,
			"menu: the map, then the rules, then the players");
		check(menu.press(kCross) == Menu::kQuickMatch && menu.options.map == weave.path, "menu: CROSS plays the map against a computer");
		for (int i = 0; i != 4; ++i) menu.press(kCircle);
		check(menu.current() == Menu::kMain && menu.press(kDown) == 0 && menu.press(kDown) == 0 && menu.press(kCross) == Menu::kQuit,
			"menu: Quit");
		check(vita_campaign::Progress(prefix + "-progress.txt").completed(*vita_campaign::find_mission(1)), "menu: progress kept");
		const auto* first = vita_campaign::find_mission(1);
		check(vita_campaign::next_mission(*first, "")->code == 2, "next mission in order");
		check(vita_campaign::next_mission(*vita_campaign::find_mission(404), "campaign/expterran/terran05b.scx")->code == 415,
			"next mission named by the map");

		for (int code : codes) {
			const vita_campaign::Mission* m = vita_campaign::find_mission(code);
			if (!m) {
				check(false, "mission " + std::to_string(code) + " is in the catalogue");
				continue;
			}
			const std::string name = std::to_string(code) + " " + m->title;
			open_archive(3, m->expansion ? argv[3] : argv[2]);
			close_game();
			openbw_init_campaign(kW, kH, code);
			vita_campaign::Story story(openbw_campaign_chk(), size_t(openbw_campaign_chk_len()), m->player);
			check(!story.actions.empty(), name + ": briefing actions " + std::to_string(story.actions.size()));
			vita_campaign::Briefing briefing;
			briefing.load(m->race, code == 50, kW, kH);
			story.replay();
			double now = 1000;
			int shown = 0, transmissions = 0, last_revision = story.message_revision;
			bool over = false;
			for (int frame = 0; frame != 60 * 60 * 5 && !over; ++frame) {  // five minutes at most
				const double dt = 1000 / 60.0;
				now += dt;
				mix(dt);
				story.tick(dt);
				for (int p : story.portraits) shown = std::max(shown, p >= 0 ? 1 : 0);
				if (story.message_revision != last_revision && story.transmission) ++transmissions;
				last_revision = story.message_revision;
				briefing.draw(canvas, story, vita_campaign::mission_title(*m), now, false);
				if (frame == 60 * 4 || frame == 60 * 12)
					save(prefix + "-" + std::to_string(code) + "-briefing-" + std::to_string(frame / 60) + ".ppm", canvas, briefing.palette());
				over = story.briefing_over();
			}
			check(shown, name + ": a portrait is shown");
			check(transmissions > 0, name + ": transmissions " + std::to_string(transmissions));
			check(over, name + ": the briefing ends after " + std::to_string(int((now - 1000) / 1000)) + " s");
			check(briefing.hit(briefing.fit.screen_x(500), briefing.fit.screen_y(300)) == vita_campaign::Briefing::kStart, name + ": the projector starts");

			// The mission: three minutes of game, the story polled after the steps.
			story.enter_mission();
			vita_hud::Hud hud(kW, kH);
			hud.load(int(g_ui->my_race));
			hud.campaign_text = &story.message;
			hud.countdown = true;
			int speaking = 0, texts = 0;
			bool saved = false;
			for (int step = 0; step != 24 * 180; ++step) {
				native_step();
				mix(42);
				now += 42;
				story.poll();
				speaking += story.speaker() >= 0;
				texts += !story.message.empty();
				if (step % 3) continue;
				openbw_render(now);
				auto& surface = *g_ui->indexed_surface;
				vita_art::Canvas world{static_cast<uint8_t*>(surface.lock()), int(surface.pitch), kW, kH};
				surface.unlock();
				hud.transmission_type = story.speaker();
				hud.transmission_talk = vita_campaign::voice_playing();
				hud.draw(world, now);
				if (!saved && story.speaker() >= 0 && !story.message.empty() && step > 24 * 3) {
					save(prefix + "-" + std::to_string(code) + "-mission.ppm", world, g_ui->tileset_img.wpe.data());
					saved = true;
				}
			}
			check(true, name + ": " + std::to_string(speaking) + " steps with a speaker, " + std::to_string(texts) + " with a text, objectives "
				+ std::to_string(story.objectives.size()) + " characters, outcome " + std::to_string(value_query(7, 0)));
			hud.paused = true;
			{
				openbw_render(now);
				auto& surface = *g_ui->indexed_surface;
				vita_art::Canvas world{static_cast<uint8_t*>(surface.lock()), int(surface.pitch), kW, kH};
				surface.unlock();
				hud.draw(world, now);
				vita_panels::Panels panels(menu.blue(), kW, kH);
				vita_panels::Pause pause;
				vita_panels::Pause::Game game;
				game.campaign = true;
				game.objectives = story.objectives;
				pause.open();
				pause.draw(panels, game);
				PanelPicture picture(world.pixels, size_t(world.pitch), kW, kH, g_ui->tileset_img.wpe.data(), 53);
				picture.draw(pause.card);
				picture.save(prefix + "-" + std::to_string(code) + "-paused.ppm");
				check(pause.card.y >= 0 && pause.card.y + pause.card.h <= kH, name + ": the pause and its objectives fit, " + std::to_string(pause.card.h) + " pixels");
			}
		}
		close_game();
	} catch (const std::exception& e) {
		printf("ERROR %s\n", e.what());
		return 1;
	}
	printf("%d failure(s)\n", failures);
	return failures ? 1 : 0;
}
