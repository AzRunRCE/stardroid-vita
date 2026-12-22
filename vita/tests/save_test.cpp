// PC test of the Vita saved games: a game saved in a slot, read back, started again and
// restored goes on exactly like the game it was saved from.
//   save_test DATA_DIR CAMPAIGN_ARCHIVE QUICK_MATCH_MAP OUTPUT_PREFIX [MISSION_CODE...]
// CAMPAIGN_ARCHIVE: campaign.mpq or a CD's INSTALL.EXE (needs STARDROID_MPQ_BASE).
#include "../../native/runtime.cpp"
#include "../src/hud/portrait.h"  // first: through campaign/ its path passes 260 characters on Windows
#include "../src/campaign/menu.h"
#include "../src/campaign/story.h"
#include "../src/panels.h"
#include <cstdio>

static constexpr int kW = 960, kH = 544;
static int failures = 0;

static void check(bool ok, const std::string& what) {
	printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
	if (!ok) ++failures;
}

static void mix(double ms) {
	static std::vector<int16_t> out;
	const int n = int(48000 * ms / 1000);
	out.resize(size_t(n) * 2);
	naudio::mix(out.data(), n, 48000);
}

// Steps the game, the story polled after each step as the Vita does.
static void run(int steps, vita_campaign::Story* story) {
	for (int i = 0; i != steps; ++i) {
		native_step();
		mix(42);
		if (story) story->poll();
		if (i % 3 == 0) openbw_render(1000 + i * 42.0);  // the Vita draws a frame every few steps
	}
}

// The snapshot up to the end of the game's world (the rest: camera, selection, messages).
static std::vector<uint8_t> world_bytes() {
	std::vector<uint8_t> b;
	native_save::Codec c(false, b, g_ui->st);
	native_save::header(c, *g_ui, g_campaign);
	native_save::HostState host;
	c.io(host);
	c.world();
	return b;
}

static void start(int code, const std::string& archive) {
	close_game();
	open_archive(3, archive);
	if (code > 0) openbw_init_campaign(kW, kH, code);
	else openbw_init_race_ai(kW, kH, 1, custom_bot_slot, custom_ai_race);
}

int main(int argc, char** argv) {
	if (argc < 5) {
		printf("save_test DATA_DIR CAMPAIGN_ARCHIVE QUICK_MATCH_MAP OUTPUT_PREFIX [MISSION_CODE...]\n");
		return 2;
	}
	const std::string data = argv[1], prefix = argv[4];
	std::vector<int> codes;
	for (int i = 5; i < argc; ++i) codes.push_back(atoi(argv[i]));
	if (codes.empty()) codes = {1, 101, 401, 0};  // 0: the quick match
	try {
		open_archive(0, data + "/StarDat.mpq");
		open_archive(1, data + "/BrooDat.mpq");
		open_archive(2, data + "/Patch_rt.mpq");
		const std::string dir = prefix + "-saves/";
		vita_campaign::Saves saves(dir);
		for (int i = 0; i != vita_campaign::Saves::kSlots; ++i) remove(saves.path(i).c_str());
		check(!saves.list()[0].used, "an empty slot is empty");

		int slot = 0;
		for (int code : codes) {
			const vita_campaign::Mission* m = code > 0 ? vita_campaign::find_mission(code) : nullptr;
			const std::string archive = code > 0 ? argv[2] : argv[3];
			const std::string name = code > 0 ? std::to_string(code) + " " + m->title : "quick match";
			start(code, archive);
			std::unique_ptr<vita_campaign::Story> story;
			if (m) {
				story.reset(new vita_campaign::Story(openbw_campaign_chk(), size_t(openbw_campaign_chk_len()), m->player));
				story->enter_mission();
			}
			run(24 * 75, story.get());  // past the first transmissions

			vita_campaign::SavedGame game;
			game.info.mission = code;
			game.info.race = int(g_ui->my_race);
			game.info.frame = value_query(8, 0);
			game.info.created = 202612062041;
			game.info.title = m ? m->title : "Bataille rapide";
			game.info.map = code > 0 ? "" : archive;
			if (story) game.story = story->save();
			game.state = save_game();
			const auto camera = g_ui->screen_pos;
			saves.write(slot, game);
			const std::string objectives = story ? story->objectives : "", next = story ? story->next : "";

			vita_campaign::SavedGame back;
			check(saves.read(slot, back) && back.state == game.state && back.story == game.story && back.info.frame == game.info.frame
				&& back.info.title == game.info.title, name + ": slot " + std::to_string(slot + 1) + " read back, "
				+ std::to_string(game.state.size() / 1024) + " KB, frame " + std::to_string(game.info.frame));

			// The game goes on; then the save is loaded and goes on as long.
			run(24 * 40, story.get());
			const std::vector<uint8_t> original = world_bytes();
			const uint64_t original_sim = bwgame::sim_checksum(g_ui->st);
			const int original_frame = value_query(8, 0);
			start(code, code > 0 ? std::string(argv[2]) : back.info.map);
			std::unique_ptr<vita_campaign::Story> again;
			if (m) again.reset(new vita_campaign::Story(openbw_campaign_chk(), size_t(openbw_campaign_chk_len()), m->player));
			restore_game(back.state);
			if (again) {
				again->restore(back.story);
				check(again->objectives == objectives && again->next == next, name + ": story restored (objectives "
					+ std::to_string(objectives.size()) + " characters)");
			}
			check(value_query(8, 0) == game.info.frame && g_ui->screen_pos.x == camera.x && g_ui->screen_pos.y == camera.y,
				name + ": loaded at frame " + std::to_string(value_query(8, 0)) + ", camera " + std::to_string(camera.x) + ","
				+ std::to_string(camera.y));
			run(24 * 40, again.get());
			// The game itself (units, orders, triggers, AI...): the snapshot's world, byte for byte.
			check(value_query(8, 0) == original_frame && world_bytes() == original && bwgame::sim_checksum(g_ui->st) == original_sim,
				name + ": the loaded game goes on like the original (" + std::to_string(value_query(8, 0)) + " frames, "
				+ std::to_string(original.size() / 1024) + " KB of world identical)");
			++slot;
		}

		// The slots in the menu: the first one loads.
		const auto list = saves.list();
		check(list[0].used && list[0].game_time() == "1:15" && list[0].date() == "06/12 20:41" && !list[size_t(slot)].used,
			"slot list: " + list[0].title + " " + list[0].game_time() + " " + list[0].date());
		vita_campaign::Menu menu;
		menu.saved = list;
		menu.load(kW, kH);
		using namespace vita_controls;
		menu.press(kCross);  // one player
		menu.press(kCross);  // Brood War
		menu.press(kDown);   // from Protoss, Episode IV, in the middle: Zerg on the right
		menu.press(kDown);   // Load Game
		check(menu.press(kCross) == 0 && menu.current() == vita_campaign::Menu::kLoadGame, "menu: the slots are listed");
		menu.press(kDown);
		check(menu.press(kCross) == vita_campaign::Menu::kLoad - 1, "menu: slot 2 loads");
		for (int i = 1; i != slot; ++i) menu.press(kDown);  // to the first free slot
		check(menu.press(kCross) == 0, "menu: an empty slot loads nothing");
		std::vector<uint8_t> pixels(size_t(kW) * kH);
		vita_art::Canvas canvas{pixels.data(), kW, kW, kH};
		menu.draw(canvas);
		FILE* f = fopen((prefix + "-menu.ppm").c_str(), "wb");
		if (f) {
			fprintf(f, "P6\n%d %d\n255\n", kW, kH);
			for (uint8_t p : pixels) fwrite(menu.palette() + p * 4, 1, 3, f);
			fclose(f);
		}

		// The languages: every text translated, said by the fonts, the pause's inside its panels.
		for (int l = 0; l != vita_text::kLanguages; ++l) {
			int missing = 0, unsaid = 0;
			for (const auto& e : vita_text::kEntries) {
				if (!e.text[l] || !*e.text[l]) ++missing;
				const std::string utf8 = e.text[l] ? e.text[l] : "";
				const std::string fonts = vita_text::cp1252(utf8.c_str());
				if (std::count(fonts.begin(), fonts.end(), '?') != std::count(utf8.begin(), utf8.end(), '?')) ++unsaid;
			}
			vita_text::language() = l;
			const vita_panels::Panels panels(menu.blue(), kW, kH);
			int longest = 0, widest = 0, side = 0;
			for (auto& line : vita_panels::Panels::help_lines()) longest = std::max(longest, menu.blue().dialogue.measure(vita_text::tr(line.second)));
			for (const char* t : {"Resume", "Save", "Controls", "Mission menu", "Leave the game", "Leave the replay", "Speed: x%1"})
				widest = std::max(widest, menu.blue().large.measure(vita_text::tr(t)));
			for (const char* t : {"Next mission", "Retry", "Missions", "Menu", "Save", "Cancel"}) side = std::max(side, menu.blue().large.measure(vita_text::tr(t)));
			check(!missing && !unsaid && longest <= panels.help_room() && widest <= 268 && side <= 148, std::string(vita_text::kCodes[l]) + ": " + std::to_string(std::size(vita_text::kEntries))
				+ " texts, the help up to " + std::to_string(longest) + " pixels, the pause's lines " + std::to_string(widest) + ", side by side " + std::to_string(side));
		}
		vita_text::language() = vita_text::kFrench;
		check(vita_text::tr("Campaign") == "Campagne" && vita_text::tr("Defeat") == "D\xe9" "faite"
			&& vita_text::tr("Copy campaign.mpq to ux0:data/StarDroid/, or the INSTALL.EXE of the %1 CD to ux0:data/StarDroid/%2/, to play these missions.",
				{"Brood War", "broodwar"}).find("du CD Brood War dans ux0:data/StarDroid/broodwar/") != std::string::npos,
			"fr: texts and their values");
		int chosen = -1;
		menu.language_changed = [&](int l) { chosen = l; };
		menu.press(kCircle);  // the races
		menu.press(kCircle);  // the main menu, on One Player
		menu.press(kUp);      // the language
		menu.press(kCross);   // its list, on French
		menu.press(kDown);
		menu.press(kCross);
		check(chosen == vita_text::kGerman && vita_text::language() == vita_text::kGerman && menu.current() == vita_campaign::Menu::kMain,
			"menu: the language list picks the next one");
		menu.press(kCross);
		menu.press(kUp);
		menu.press(kCross);
		check(vita_text::language() == vita_text::kFrench, "menu: and goes back");
		menu.draw(canvas);
		if (FILE* g = fopen((prefix + "-menu-fr.ppm").c_str(), "wb")) {
			fprintf(g, "P6\n%d %d\n255\n", kW, kH);
			for (uint8_t p : pixels) fwrite(menu.palette() + p * 4, 1, 3, g);
			fclose(g);
		}
		menu.press(kDown);   // from the language to One Player
		menu.press(kCross);  // the expansion
		menu.press(kCross);  // Brood War
		menu.press(kDown);   // Zerg
		menu.press(kDown);   // Load Game
		menu.press(kCross);
		menu.draw(canvas);
		if (FILE* g = fopen((prefix + "-menu-fr-saves.ppm").c_str(), "wb")) {
			fprintf(g, "P6\n%d %d\n255\n", kW, kH);
			for (uint8_t p : pixels) fwrite(menu.palette() + p * 4, 1, 3, g);
			fclose(g);
		}
		vita_text::language() = vita_text::kEnglish;

		// A damaged file is refused, not loaded.
		{
			FILE* g = fopen(saves.path(0).c_str(), "r+b");
			fseek(g, 100, SEEK_SET);
			fputc(0x5a, g);
			fclose(g);
			bool refused = false;
			try {
				vita_campaign::SavedGame broken;
				saves.read(0, broken);
			} catch (const std::exception&) {
				refused = true;
			}
			check(refused && !saves.list()[0].error.empty(), "a damaged save is refused: " + saves.list()[0].error);
		}
		close_game();
	} catch (const std::exception& e) {
		printf("ERROR %s\n", e.what());
		return 1;
	}
	printf("%d failure(s)\n", failures);
	return failures ? 1 : 0;
}
