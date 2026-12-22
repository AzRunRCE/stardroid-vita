#pragma once
// The menus, a funnel like the original's: the main menu (one player, multiplayer, quit,
// and the language of these screens), StarCraft or Brood War, then the campaign's three
// races, each opening the missions of its episode, the saved games, the replays and the custom
// game. Those layouts are the original dialogs (rez/glumain.bin, glugamemode.bin,
// glucmpgn.bin), with their pictures and animated buttons
// (glue_video.h: each control's videos, offsets and glow come from its layout), from the
// player's data; the texts are in the chosen language. The pad
// (arrows, cross, circle, triangle, L, R, START) and the touch screen choose.
// A game is created in three steps of our own: its map, among those it can play (maps.h) and
// with its picture (map_picture.h), its rules, its players. Multiplayer opens the local
// network's games (net/): the games heard on the Wi-Fi, the same steps to create one, its
// players in a lobby.
#include "../controls.h"
#include "../map_picture.h"
#include "../maps.h"
#include "../net/lobby.h"
#include "../replays.h"
#include "../text.h"
#include "fit.h"
#include "glue.h"
#include "glue_video.h"
#include "missions.h"
#include "saves.h"
#include "skin.h"
#include <map>
#include "titles.h"
#include <algorithm>
#include <functional>

namespace vita_campaign {

class Menu {
public:
	static constexpr int kQuickMatch = -1, kScenario = -2, kQuit = -3, kNothing = 0;  // or a mission code
	static constexpr int kLoad = -100;                                                // kLoad - slot: a saved game
	static constexpr int kReplay = -1000;                                             // kReplay - i: replays[i]
	static constexpr int kJoin = -2000;                                               // kJoin - i: games[i]
	static constexpr int kHostGame = -4, kLobbyStart = -5, kLobbyLeave = -6, kLobbyReady = -7;  // the local network's
	static constexpr int kEditName = -8;                                              // the player's name, typed
	static constexpr int kRandom = 3;                                                 // a race choice
	static constexpr int kClosed = -1;                                                // a slot without a computer
	static constexpr int kComputers = 7;                                              // the slots after the player's

	enum Screen { kMain, kExpansion, kLanguage, kCampaign, kMissions, kLoadGame, kReplayList, kNetwork,
		kCustom, kRules, kPlayers, kLobby,  // a game's map, rules and players; a network game's
		kMapView };
	enum GameType { kMelee, kFreeForAll, kOneOnOne, kTeamGame, kMapSettings };  // as custom_game.h, then the map's own
	enum MapFilter { kAllMaps = 0, kScenarioMaps = 1 };                         // or a number of players

	// Which CD archive is there: missions of a missing one are listed, not playable.
	std::function<bool(bool expansion)> archive_present = [](bool) { return true; };
	const Progress* progress = nullptr;
	std::string notice;  // a line at the top (a failed load, a choice missing)
	std::vector<SaveInfo> saved;  // the slots, read when the menu opens
	std::vector<vita_replays::Replay> replays;  // newest first, read when the menu opens
	// What a replay holds (map, length, players): read when it is chosen, kept by path and size.
	std::function<vita_replays::Summary(const vita_replays::Replay&)> replay_summary;
	GlueFit fit;                  // the 640x480 screens enlarged to the screen's height
	// The local multiplayer, kept up to date by the host app: the games heard on the network,
	// this console's address (or why there is no network), then the lobby joined or hosted.
	std::vector<vita_net::Found> games;
	std::string net_line;
	bool network = false;  // the steps create a network game
	const vita_net::Lobby* lobby = nullptr;
	const vita_maps::MapInfo* lobby_map = nullptr;  // once it is here
	int lobby_me = -1;
	bool lobby_host = false;
	bool lobby_can_go = true;  // the host can start, the player can be ready
	std::string lobby_status;
	std::function<void(int seat, int step)> seat_changed = [](int, int) {};
	std::function<void(int seat)> team_changed = [](int) {};
	// A map seen from above, from its file (map_picture.h).
	std::function<bool(const std::string& path, vita_maps::Picture& out)> read_picture;
	// The picture the screen just drawn shows over it, in its own colours: for the host to
	// draw. `revision` grows when the pixels change.
	struct Shown {
		bool visible = false;
		int x = 0, y = 0, w = 0, h = 0, revision = 0;
		std::vector<uint32_t> pixels;
	} shown;
	std::function<void(int)> language_changed = [](int) {};  // to keep the choice
	// The player's maps, set when the menu opens; `own_maps`: whether the maps folder has any
	// (else a line says where to copy them).
	std::vector<const vita_maps::MapInfo*> melee, scenarios;
	bool own_maps = false;

	// The choices, kept in the settings.
	struct Options {
		int expansion = 1;                       // 0 StarCraft, 1 Brood War
		int race = 1, level = 1;                 // level 0 easy, 1 normal, 2 hard
		int game_type = kMelee;
		int computers[kComputers] = {kRandom, kClosed, kClosed, kClosed, kClosed, kClosed, kClosed};  // kClosed or a race
		int teams[kComputers + 1] = {1, 2, 1, 2, 1, 2, 1, 2};  // in a team game, the player's first
		int scenario_race = 1;
		int map_filter = kAllMaps;  // the list's tab
		std::string map;            // the map played last
	} options;
	std::function<void()> options_changed = [] {};

	Screen current() const { return screen; }

	void load(int screen_width, int screen_height) {
		left = top = 0;  // drawn in fit's canvas, then enlarged
		fit.layout(screen_width, screen_height);
		mm.load("palmm", {190, 24, 16}, {72, 8, 8});
		nl.load_blue();
		main_layout = glue_dialog(require("rez/glumain.bin"));
		race_layout = glue_dialog(require("rez/glucmpgn.bin"));
		mode_layout = glue_dialog(require("rez/glugamemode.bin"));
		const auto picture = [](const char* name, const uint8_t* wpe) {
			const Bytes b = read(name);
			return b.empty() ? Image() : Pcx(b).image(wpe, true);
		};
		tail = picture("glue/mainmenu/etail.pcx", mm.wpe);
		game_mode = picture("glue/palmm/retail_ex.pcx", mm.wpe);
		history = picture("glue/campaign/phist.pcx", mm.wpe);
		bottom_left = picture("glue/campaign/pbotl.pcx", mm.wpe);
		bottom_right = picture("glue/campaign/pbotr.pcx", mm.wpe);
		go(screen);
	}

	const uint8_t* palette() const { return uses_nl() ? nl.wpe : mm.wpe; }
	const Style& blue() const { return nl; }  // for what is drawn over the game (panels.h)

	// After `melee` or `scenarios` changed: the map chosen last chosen again.
	void lists_changed() {
		if (map_path.empty()) map_path = options.map;
		rebuild();
	}

	// The map chosen for kQuickMatch, kScenario or kHostGame, and the game type.
	const vita_maps::MapInfo* chosen_map() const { return cursor >= 0 && cursor < int(listed.size()) ? listed[size_t(cursor)] : nullptr; }
	int game_type() const { return chosen_map() ? type_of(*chosen_map()) : options.game_type; }

	// Buttons pressed this frame (vita_controls::Button bits): a mission's code, kQuickMatch,
	// kScenario, kLoad - slot, kQuit, or kNothing.
	int press(unsigned pressed) {
		using namespace vita_controls;
		switch (screen) {
		case kMain:
		case kExpansion:
		case kLanguage:
		case kCampaign: {
			const auto list = items();
			if (pressed & (kUp | kLeft)) move(list, -1);
			if (pressed & (kDown | kRight)) move(list, 1);
			if (pressed & kCross && focus >= 0 && focus < int(list.size()) && list[size_t(focus)].enabled) return act(list[size_t(focus)].action);
			if (pressed & kCircle) back();
			return kNothing;
		}
		case kMissions:
			if (pressed & kUp) mission = (mission + std::max(1, int(missions.size())) - 1) % std::max(1, int(missions.size()));
			if (pressed & kDown) mission = (mission + 1) % std::max(1, int(missions.size()));
			if (pressed & kCross) return start_mission();
			if (pressed & kCircle) back();
			return kNothing;
		case kLoadGame:
			if (pressed & kUp) slot = (slot + Saves::kSlots - 1) % Saves::kSlots;
			if (pressed & kDown) slot = (slot + 1) % Saves::kSlots;
			if (pressed & kCross) return slot < int(saved.size()) && saved[size_t(slot)].used ? kLoad - slot : kNothing;
			if (pressed & kCircle) back();
			return kNothing;
		case kCustom:
			return press_maps(pressed);
		case kRules:
			return press_rules(pressed);
		case kPlayers:
			return press_players(pressed);
		case kLobby:
			return press_lobby(pressed);
		case kMapView:
			if (pressed & (kCross | kCircle | kTriangle | kStart)) screen = view_from;
			return kNothing;
		case kNetwork: {
			const int n = 1 + int(games.size());
			net_cursor = std::max(0, std::min(net_cursor, n - 1));
			if (pressed & kUp) net_cursor = (net_cursor + n - 1) % n;
			if (pressed & kDown) net_cursor = (net_cursor + 1) % n;
			if (pressed & kCross) return open_network_row(net_cursor);
			if (pressed & kTriangle) return kEditName;
			if (pressed & kCircle) back();
			return kNothing;
		}
		case kReplayList: {
			const int n = int(replays.size());
			if (n && pressed & kUp) replay_cursor = (replay_cursor + n - 1) % n;
			if (n && pressed & kDown) replay_cursor = (replay_cursor + 1) % n;
			if (n && pressed & kL) replay_cursor = std::max(0, replay_cursor - kReplayRows);
			if (n && pressed & kR) replay_cursor = std::min(n - 1, replay_cursor + kReplayRows);
			if (pressed & kCross && replay_cursor < n) return kReplay - replay_cursor;
			if (pressed & kCircle) back();
			return kNothing;
		}
		}
		return kNothing;
	}

	// A touch released at x, y: picks a button; touching the chosen one again uses it.
	int tap(int x, int y) {
		const int lx = fit.glue_x(x), ly = fit.glue_y(y);
		switch (screen) {
		case kMain:
		case kExpansion:
		case kLanguage:
		case kCampaign: {
			const auto list = items();
			for (int i = int(list.size()) - 1; i >= 0; --i) {  // the last drawn on top
				const Item& item = list[size_t(i)];
				if (!item.w.contains(lx, ly) || !item.enabled) continue;
				set_focus(i);
				return act(item.action);
			}
			if (screen == kExpansion || screen == kLanguage) {
				const int px = (kGlueWidth - kPopupWidth) / 2, py = (kGlueHeight - kPopupHeight) / 2;
				if (lx < px || lx >= px + kPopupWidth || ly < py || ly >= py + kPopupHeight) back();
			}
			return kNothing;
		}
		case kMissions: {
			const int hx = hist_x(), hy = hist_y();
			for (int i = first_mission(); i < int(missions.size()) && i < first_mission() + kHistRows; ++i)
				if (inside(lx, ly, hx + 11, hist_row(i), 358, kHistRow)) {
					const bool again = mission == i;
					mission = i;
					return again ? start_mission() : kNothing;
				}
			if (inside(lx, ly, hx + 65, hy + 210, 123, 29)) return start_mission();
			if (inside(lx, ly, hx + 195, hy + 210, 123, 29) || !inside(lx, ly, hx, hy, kHistWidth, kHistHeight)) back();
			return kNothing;
		}
		case kLoadGame:
			for (int i = 0; i != Saves::kSlots; ++i)
				if (inside(lx, ly, kListX, list_row(i), kListW, kRow)) {
					const bool again = slot == i;
					slot = i;
					return again && i < int(saved.size()) && saved[size_t(i)].used ? kLoad - i : kNothing;
				}
			if (!inside(lx, ly, kListX - 16, kPanelY, kListW + 32, panel_height(Saves::kSlots))) back();
			return kNothing;
		case kCustom:
		case kRules:
		case kPlayers:
		case kLobby:
			return tap_creation(lx, ly);
		case kMapView:
			screen = view_from;
			return kNothing;
		case kNetwork:
			for (int i = 0; i <= int(games.size()) && i < kReplayRows; ++i)
				if (inside(lx, ly, kListX, list_row(i), kListW, kRow)) {
					const bool again = net_cursor == i;
					net_cursor = i;
					return again ? open_network_row(i) : kNothing;
				}
			if (inside(lx, ly, kListX, list_row(kReplayRows) + 4, kListW, 20)) return kEditName;  // the name's line
			if (!inside(lx, ly, kListX - 16, kPanelY, kListW + 32, panel_height(kReplayRows))) back();
			return kNothing;
		case kReplayList:
			for (int i = first_replay(); i < int(replays.size()) && i < first_replay() + kReplayRows; ++i)
				if (inside(lx, ly, kListX, list_row(i - first_replay()), kListW, kRow)) {
					const bool again = replay_cursor == i;
					replay_cursor = i;
					return again ? kReplay - i : kNothing;
				}
			if (!inside(lx, ly, kListX - 16, kPanelY, kListW + 32, panel_height(kReplayRows))) back();
			return kNothing;
		}
		return kNothing;
	}

	// `now`: milliseconds, for the animated buttons.
	// On `c`, the screen: the 640x480 screen enlarged to its height, the help and the notices
	// in the bands at its sides.
	void draw(Canvas& screen_canvas, double now = 0) {
		using vita_text::tr;
		now_ms = now;
		open_videos();
		band_note.clear();
		marks.clear();
		shown.visible = false;
		const Style& g = look();
		fit.layout(screen_canvas.width, screen_canvas.height);
		Canvas c = fit.canvas();
		c.fill(0, 0, c.width, c.height, g.black);
		switch (screen) {
		case kMain:
			draw_main(c);
			break;
		case kExpansion:
		case kLanguage:
			draw_main(c, false);
			draw_popup(c);
			break;
		case kCampaign:
			draw_races(c);
			break;
		case kMissions:
			draw_races(c, false);
			draw_missions(c);
			break;
		case kLoadGame:
			fit.wide_background(nl.background, nl.wpe).draw(c, left, top);
			draw_saves(c);
			break;
		case kCustom:
			draw_maps(c);
			break;
		case kRules:
			draw_rules(c);
			break;
		case kPlayers:
			draw_players(c);
			break;
		case kMapView:
			draw_view(screen_canvas);
			break;
		case kReplayList:
			fit.wide_background(nl.background, nl.wpe).draw(c, left, top);
			draw_replays(c);
			break;
		case kNetwork:
			fit.wide_background(nl.background, nl.wpe).draw(c, left, top);
			draw_network(c);
			break;
		case kLobby:
			draw_lobby(c);
			break;
		}
		const Image* backdrop = screen == kMain || screen == kExpansion || screen == kLanguage ? &mm.background
			: screen == kMapView ? nullptr : uses_nl() ? &nl.background : nullptr;
		fit.present(screen_canvas, backdrop, g.wpe, g.black, backdrop == &nl.background);
		draw_marks(screen_canvas);
		fit.band_text(screen_canvas, g.small, notice.empty() ? band_note : notice, true, false, 4);
	}

private:
	enum Action {
		kOnePlayer = 1, kMultiplayer, kQuitGame, kChooseLanguage, kStarCraft, kBroodWar, kCancel, kLanguageChoice,  // + language
		kEpisodeChoice = 20,                                                                                      // + episode
		kLoadGames = 40, kCustomGame, kReplays,
	};
	struct Item {
		GlueWidget w;
		std::string text;
		bool enabled = true;
		int action = 0;
	};
	// What is drawn over the enlarged screen, at the Vita's own resolution, so that thin lines
	// stay even: x, y, w, h in 640x480 coordinates.
	enum MarkKind { kPaneMark, kOffMark, kOnMark, kHotMark, kBarMark, kFillMark, kFrameMark, kCrossMark, kCircleMark, kTriangleMark, kSquareMark, kLeftMark, kRightMark };
	struct Mark {
		int kind, x, y, w, h;
		uint8_t color;
	};
	static constexpr int kPopupWidth = 360, kPopupHeight = 200;
	static constexpr int kRaceIds[3] = {8, 7, 6}, kExpansionRaceIds[3] = {6, 8, 7};  // glucmpgn.bin's, by race
	static constexpr int kHistWidth = 380, kHistHeight = 251, kHistRow = 16, kHistRows = 10;  // the missions' dialog
	static constexpr int kRow = 24, kPanelY = 48, kListX = 116, kListW = 408;

	Style mm, nl;  // the main menu's look and the other screens'
	std::vector<GlueWidget> main_layout, race_layout, mode_layout;
	Image tail, bottom_left, bottom_right;
	Image game_mode, history;  // the expansion's dialog (its frame and both logos), the missions'
	std::vector<Mark> marks;
	// A video of a button where the layout puts it (see GlueSmk): a loop, a disc under a race,
	// the glow while the button is chosen.
	struct Clip {
		GlueVideo video;
		int x = 0, y = 0;
		unsigned flags = 0;
	};
	static constexpr int kClips = 3;  // a button's videos at most
	Clip main_clips[4][kClips];       // one player, multiplayer, editor, quit
	Clip race_clips[3][kClips];       // Zerg, Terran, Protoss
	int videos_open = -1;             // 0 the main menu's, 1 StarCraft's races, 2 Brood War's
	std::string band_note;            // what the screen drawn asks, in the band at the right
	Screen screen = kMain;
	int left = 0, top = 0;
	int focus = 0;
	double focus_since = 0, now_ms = 0;
	int episode = 0, mission = 0, slot = 0;
	static constexpr int kReplayRows = 9;
	int replay_cursor = 0;
	std::map<std::string, vita_replays::Summary> summaries;  // by path and size
	std::vector<const Mission*> missions;
	// The steps of a game: the maps of the tab chosen, the one chosen (its path, kept when the
	// list changes) and the first shown; the rule and the player chosen.
	std::vector<const vita_maps::MapInfo*> listed;
	std::string map_path;
	int cursor = 0, first = 0, rule = 0, player = 0;
	// The picture read last, and the one the list rests on (its path and size).
	vita_maps::Picture picture;
	std::string picture_key, picture_wanted;
	double picture_since = 0;
	Screen view_from = kCustom;

	static bool inside(int x, int y, int bx, int by, int bw, int bh) { return x >= bx && x < bx + bw && y >= by && y < by + bh; }
	bool uses_nl() const { return screen >= kLoadGame; }
	const Style& look() const { return uses_nl() ? nl : mm; }

	// A dialog's frame and its dark inside, from the original pieces, in 640x480 coordinates;
	// a darker box when the pieces are missing.
	void dialog_frame(Canvas& c, int x, int y, int w, int h) {
		const Image* p = look().dialog;
		for (int i = 0; i != 9; ++i)
			if (!p[i]) return panel(c, x, y, w, h);
		x += left;
		y += top;
		const auto tile = [&](const Image& im, int x0, int y0, int x1, int y1) {  // repeated over [x0, x1) x [y0, y1)
			for (int ty = y0; ty < y1; ty += im.height)
				for (int tx = x0; tx < x1; tx += im.width) im.draw(c, tx, ty, 0, 0, std::min(im.width, x1 - tx), std::min(im.height, y1 - ty));
		};
		const int l = p[3].width, r = p[5].width, t = p[1].height, b = p[7].height;
		darken(c, x - left + l, y - top + t, w - l - r, h - t - b);
		tile(p[1], x + p[0].width, y, x + w - p[2].width, y + t);
		tile(p[7], x + p[6].width, y + h - b, x + w - p[8].width, y + h);
		tile(p[3], x, y + p[0].height, x + l, y + h - p[6].height);
		tile(p[5], x + w - r, y + p[2].height, x + w, y + h - p[8].height);
		p[0].draw(c, x, y);
		p[2].draw(c, x + w - p[2].width, y);
		p[6].draw(c, x, y + h - p[6].height);
		p[8].draw(c, x + w - p[8].width, y + h - p[8].height);
	}

	static GlueWidget widget(const std::vector<GlueWidget>& layout, int id, GlueWidget fallback = GlueWidget()) {
		for (const auto& w : layout)
			if (w.id == id) return w;
		return fallback;
	}

	static GlueWidget box(int x, int y, int w, int h, uint32_t flags) {
		GlueWidget g;
		g.x = x;
		g.y = y;
		g.w = w;
		g.h = h;
		g.flags = flags;
		g.type = 14;
		return g;
	}

	static std::string race_name(int race) {
		return race == 0 ? "Zerg" : race == 1 ? "Terran" : race == 2 ? "Protoss" : vita_text::tr("Random");
	}

	// The text cut to `width` pixels, "..." at its end when cut.
	static std::string fitted(const Font& font, std::string s, int width) {
		if (font.measure(s) <= width) return s;
		while (!s.empty() && font.measure(s + "...") > width) s.pop_back();
		return s + "...";
	}

	// ---- moving between the screens

	void go(Screen s) {
		screen = s;
		notice.clear();
		focus = 0;
		focus_since = now_ms;
		if (s == kExpansion) focus = options.expansion ? 1 : 0;
		if (s == kLanguage) focus = vita_text::language();
		if (s == kCampaign) set_focus(first_unfinished_race());
		if (s == kCustom) lists_changed();
		if (s == kNetwork) network = false;
		if (s == kRules) rule = 0;
		if (s == kPlayers) player = 0;
		const auto list = items();
		if (focus < int(list.size()) && !list[size_t(focus)].enabled) move(list, 1);
	}

	void back() {
		switch (screen) {
		case kExpansion:
		case kLanguage:
		case kCampaign:
			go(kMain);
			break;
		case kNetwork:
			go(kMain);
			break;
		case kRules:
			go(kCustom);
			break;
		case kPlayers:
			go(kRules);
			break;
		case kCustom:
			if (network) {
				go(kNetwork);
				break;
			}
			[[fallthrough]];
		case kMissions:
		case kLoadGame:
		case kReplayList: {
			const int race = episode_race_item();
			go(kCampaign);
			if (race >= 0) set_focus(race);
			break;
		}
		default:
			break;
		}
	}

	void set_focus(int i) {
		if (i != focus) focus_since = now_ms;
		focus = i;
	}

	// The pad goes through the items in order, the races from left to right.
	void move(const std::vector<Item>& list, int step) {
		const int n = int(list.size());
		std::vector<int> order(size_t(n), 0);
		for (int i = 0; i != n; ++i) order[size_t(i)] = i;
		if (screen == kCampaign && n >= 3)
			std::stable_sort(order.begin(), order.begin() + 3, [&](int a, int b) { return list[size_t(a)].w.x < list[size_t(b)].w.x; });
		const int at = int(std::find(order.begin(), order.end(), focus) - order.begin()) % std::max(1, n);
		for (int k = 1; k <= n; ++k) {
			const int i = order[size_t(((at + step * k) % n + n) % n)];
			if (list[size_t(i)].enabled) {
				set_focus(i);
				return;
			}
		}
	}

	int act(int action) {
		switch (action) {
		case kOnePlayer:
			go(kExpansion);
			return kNothing;
		case kMultiplayer:
			go(kNetwork);
			net_cursor = 0;
			return kNothing;
		case kQuitGame:
			return kQuit;
		case kChooseLanguage:
			go(kLanguage);
			return kNothing;
		case kStarCraft:
		case kBroodWar:
			options.expansion = action == kBroodWar;
			options_changed();
			go(kCampaign);
			return kNothing;
		case kCancel:
			back();
			return kNothing;
		case kLoadGames:
			go(kLoadGame);
			slot = 0;
			return kNothing;
		case kCustomGame:
			go(kCustom);
			return kNothing;
		case kReplays:
			go(kReplayList);
			replay_cursor = 0;
			return kNothing;
		default:
			break;
		}
		if (action >= kLanguageChoice && action < kLanguageChoice + vita_text::kLanguages) {
			vita_text::language() = action - kLanguageChoice;
			language_changed(vita_text::language());
			go(kMain);
			set_focus(3);
		} else if (action >= kEpisodeChoice && action < kEpisodeChoice + 6) {
			open_episode(action - kEpisodeChoice);
		}
		return kNothing;
	}

	// ---- the buttons of the main menu, the pop-ups and the races

	// The episodes of the expansion chosen, by race: Zerg, Terran, Protoss.
	int episode_of(int race) const {
		for (int i = 0; i != 6; ++i)
			if (kEpisodes[i].expansion == (options.expansion != 0) && kEpisodes[i].race == race) return i;
		return 0;
	}

	int first_unfinished_race() const {
		int best = -1;
		for (int race = 0; race != 3; ++race) {
			const int e = episode_of(race);
			const bool done = progress && progress->count(kEpisodes[e]) == int(episode_missions(kEpisodes[e]).size());
			if (!done && (best < 0 || e < episode_of(best))) best = race;
		}
		return best < 0 ? (options.expansion ? 2 : 1) : best;
	}

	int episode_race_item() const { return screen == kMissions ? kEpisodes[episode].race : -1; }

	std::vector<Item> items() const { return items(screen); }

	std::vector<Item> items(Screen s) const {
		using vita_text::tr;
		std::vector<Item> out;
		const auto add = [&](GlueWidget w, std::string text, int action, bool enabled = true) {
			Item item;
			item.w = w;
			item.text = std::move(text);
			item.action = action;
			item.enabled = enabled;
			out.push_back(item);
		};
		if (s == kMain) {
			add(widget(main_layout, 3, box(0, 0, 400, 190, 0x6218)), tr("Single Player"), kOnePlayer);
			add(widget(main_layout, 4, box(78, 190, 283, 178, 0x1106218)), tr("Multiplayer"), kMultiplayer);
			add(widget(main_layout, 2, box(395, 320, 231, 136, 0x1204258)), tr("Quit"), kQuitGame);
			GlueWidget language = widget(main_layout, 8, box(60, 400, 170, 20, 0x2104218));
			const GlueWidget name = widget(main_layout, 9, box(40, 430, 170, 20, 0x2104218));
			language.h = name.y + name.h - language.y;  // both lines, for the touch screen
			language.rh = 0;
			language.flags &= ~0x2000000u;
			add(language, tr("Language"), kChooseLanguage);
		} else if (s == kExpansion) {
			const int px = (kGlueWidth - kPopupWidth) / 2, py = (kGlueHeight - kPopupHeight) / 2;
			const auto at = [&](int id, GlueWidget fallback) {
				GlueWidget w = widget(mode_layout, id, fallback);
				w.x += px;
				w.y += py;
				return w;
			};
			add(at(6, box(26, 38, 190, 56, 0x4280218)), "StarCraft", kStarCraft);
			add(at(7, box(134, 114, 190, 56, 0x4200218)), "Brood War", kBroodWar);
			add(at(3, box(8, 160, 120, 29, 0x2200258)), tr("Cancel"), kCancel);
		} else if (s == kLanguage) {
			const int px = (kGlueWidth - kPopupWidth) / 2, py = (kGlueHeight - kPopupHeight) / 2;
			for (int i = 0; i != vita_text::kLanguages; ++i)
				add(box(px + 30, py + 14 + i * 30, kPopupWidth - 60, 28, 0x2204218), vita_text::cp1252(vita_text::kNames[i]), kLanguageChoice + i);
		} else if (s == kCampaign) {
			static const char* const kNumbers[] = {"I", "II", "III", "IV", "V", "VI"};
			// StarCraft: Zerg on the left, Terran in the middle, Protoss on the right; Brood War:
			// Terran, Protoss (lower), Zerg.
			const GlueWidget fallbacks[3] = {box(5, 41, 220, 330, 0x4206218), box(162, 4, 356, 278, 0x2206218), box(391, 7, 238, 364, 0x2206218)};
			for (int race = 0; race != 3; ++race) {
				const int e = episode_of(race);
				const int id = options.expansion ? kExpansionRaceIds[race] : kRaceIds[race];
				GlueWidget w = widget(race_layout, id, fallbacks[id == 8 ? 0 : id == 7 ? 1 : 2]);
				if (options.expansion) {  // the wider captions of Brood War's numbers: "Episode IV"
					w.tx = std::max(0, w.tx - 30);
					w.rw = std::min(w.w, w.rw + 30);
					if (id == 7) w.y += 18;
				}
				add(w, race_name(race) + "\n" + tr("Episode") + " " + kNumbers[e], kEpisodeChoice + e);
			}
			add(widget(race_layout, 5, box(243, 368, 189, 20, 0x2204218)), tr("Load Saved"), kLoadGames);
			add(widget(race_layout, 10, box(222, 406, 208, 20, 0x2204218)), tr("Play Custom"), kCustomGame);
			add(widget(race_layout, 11, box(238, 444, 194, 20, 0x2204218)), tr("Load Replay"), kReplays);
			add(widget(race_layout, 9, box(470, 406, 158, 20, 0x2204258)), tr("Cancel"), kCancel);
		}
		return out;
	}

	// ---- the videos

	void open_videos() {
		const bool races = screen == kCampaign || screen == kMissions;
		const int wanted = screen == kMain || screen == kExpansion || screen == kLanguage ? 0 : races ? 1 + (options.expansion != 0) : -1;
		if (wanted == videos_open) return;
		for (auto& button : main_clips)
			for (auto& k : button) k.video.close();
		for (auto& button : race_clips)
			for (auto& k : button) k.video.close();
		videos_open = wanted;
		if (wanted == 0) {
			const int ids[4] = {3, 4, 5, 2};
			for (int i = 0; i != 4; ++i) open_clips(main_clips[i], widget(main_layout, ids[i]));
		} else if (wanted > 0) {
			for (int race = 0; race != 3; ++race) open_clips(race_clips[race], wanted == 1 ? widget(race_layout, kRaceIds[race]) : expansion_race(race));
		}
	}

	void open_clips(Clip (&clips)[kClips], const GlueWidget& w) {
		int n = 0;
		for (const GlueSmk& v : w.videos) {
			if (n == kClips) break;
			Clip& k = clips[n];
			if (!k.video.open(v.name, mm.wpe)) continue;
			k.x = w.x + v.x;
			k.y = w.y + v.y;
			k.flags = v.flags;
			++n;
		}
	}

	// Brood War's races: the data lacks their layout (rez/gluexpcmpgn.bin), so their videos go
	// where the original screen shows them, on StarCraft's discs, the middle one lower.
	static GlueWidget expansion_race(int race) {
		static const struct {
			const char* name;
			int x, y, disc_x, disc_y, glow_x, glow_y;
		} k[3] = {
			{"xzerg", 436, 28, 462, 277, 391, 47},  // on the right
			{"xterr", 23, 67, 33, 278, 0, 86},      // on the left
			{"xprot", 236, 10, 239, 212, 191, 29},  // in the middle
		};
		const auto& r = k[race];
		GlueWidget w;
		w.videos = {{"glue\\campaign\\disk.smk", r.disc_x, r.disc_y, 4}, {std::string("glue\\expcampaign\\") + r.name + ".smk", r.x, r.y, 7},
			{std::string("glue\\expcampaign\\") + r.name + "on.smk", r.glow_x, r.glow_y, 12}};
		return w;
	}

	// A button's videos: the darker ones lit while it is `lit`, the glow over them while it is
	// chosen (`glow`).
	void draw_clips(Canvas& c, Clip (&clips)[kClips], bool lit, bool glow) {
		for (Clip& k : clips)
			if (k.video.ready() && !(k.flags & 8)) k.video.draw(c, left + k.x, top + k.y, now_ms, true, k.flags & 2 && !lit ? mm.dim : nullptr);
		if (glow)
			for (Clip& k : clips)
				if (k.video.ready() && k.flags & 8) k.video.draw(c, left + k.x, top + k.y, now_ms - focus_since, true);
	}

	// ---- drawing

	// `live`: the screen has the pad (else a pop-up is over it).
	void draw_main(Canvas& c, bool live = true) {
		mm.background.draw(c, left, top);
		const int focused_video[4] = {0, 1, -1, 2};  // the item of each video: one player, multiplayer, editor, quit
		for (int i = 0; i != 4; ++i) {
			const bool chosen = live && focused_video[i] >= 0 && focus == focused_video[i];
			draw_clips(c, main_clips[i], chosen, chosen);
		}
		if (tail) {
			const GlueWidget w = widget(main_layout, 1, box(224, 346, 90, 114, 0));
			tail.draw(c, left + w.x, top + w.y);
		}
		const auto list = items(kMain);
		for (int i = 0; i != int(list.size()); ++i) mm.label(c, list[size_t(i)].w, list[size_t(i)].text, left, top, live && i == focus);
		GlueWidget name = widget(main_layout, 9, box(40, 430, 170, 20, 0x2104218));
		name.w = 180;
		name.rw = 0;
		mm.label(c, name, vita_text::cp1252(vita_text::kNames[vita_text::language()]), left, top, live && focus == 3);
		mm.label(c, widget(main_layout, 5, box(375, 104, 225, 148, 0x1106218)), vita_text::tr("Campaign Editor"), left, top, false, false);
		mm.small.draw(c, "StarDroid Vita", left + 4, top + kGlueHeight - 14, kGlueWidth - 8, 2, 2);
	}

	void draw_popup(Canvas& c) {
		const int px = (kGlueWidth - kPopupWidth) / 2, py = (kGlueHeight - kPopupHeight) / 2;
		if (screen == kExpansion && game_mode) {  // the original: its frame and both logos over the menu, darker
			darken(c, px, py, game_mode.width, game_mode.height);
			game_mode.draw(c, left + px, top + py);
			GlueWidget title = widget(mode_layout, 2, box(10, 10, 340, 140, 0x808));
			title.x += px;
			title.y += py;
			mm.dialogue.draw(c, vita_text::tr("Select Game Type"), left + title.x, top + title.y + 4, title.w, 1, 2);
		} else {
			dialog_frame(c, px, py, kPopupWidth, kPopupHeight);
		}
		const auto list = items();
		for (int i = 0; i != int(list.size()); ++i) {
			const Item& item = list[size_t(i)];
			if (screen == kLanguage && i == focus) select_bar(c, item.w.x - 4, item.w.y, item.w.w + 8, item.w.h);
			mm.label(c, item.w, item.text, left, top, i == focus, item.enabled);
		}
		if (screen == kLanguage)
			mm.small.draw(c, vita_text::tr("Mission texts and voices stay in the language of your game data."), left + px + 24,
				top + py + kPopupHeight - 46, kPopupWidth - 48, 1, 2, 14);
	}

	void draw_races(Canvas& c, bool live = true) {
		const auto list = items(kCampaign);
		const int lit = screen == kMissions ? kEpisodes[episode].race : focus;
		for (int race = 0; race != 3; ++race) draw_clips(c, race_clips[race], lit == race, live && focus == race);
		if (bottom_left) bottom_left.draw(c, left + widget(race_layout, 1, box(0, 352, 0, 0, 0)).x, top + widget(race_layout, 1, box(0, 352, 0, 0, 0)).y);
		if (bottom_right) bottom_right.draw(c, left + widget(race_layout, 3, box(217, 370, 0, 0, 0)).x, top + widget(race_layout, 3, box(217, 370, 0, 0, 0)).y);
		const int shown = screen == kMissions ? kEpisodes[episode].race : focus;
		for (int i = 0; i != int(list.size()); ++i) mm.label(c, list[size_t(i)].w, list[size_t(i)].text, left, top, i == shown, list[size_t(i)].enabled);
	}

	int list_row(int i) const { return kPanelY + 40 + i * kRow; }
	int panel_height(int rows) const { return 40 + std::max(rows, 3) * kRow + 56; }

	// The missions' dialog, in the middle like the original's: its title, the list, OK and Cancel.
	int hist_x() const { return (kGlueWidth - kHistWidth) / 2; }
	int hist_y() const { return (kGlueHeight - kHistHeight) / 2; }
	int first_mission() const {
		const int n = int(missions.size());
		return n <= kHistRows ? 0 : std::max(0, std::min(mission - kHistRows / 2, n - kHistRows));
	}
	int hist_row(int i) const { return hist_y() + 41 + (i - first_mission()) * kHistRow; }

	void draw_missions(Canvas& c) {
		using vita_text::tr;
		const Episode& e = kEpisodes[episode];
		const int hx = hist_x(), hy = hist_y();
		if (history) {
			darken(c, hx, hy, history.width, history.height);
			history.draw(c, left + hx, top + hy);
		} else {
			dialog_frame(c, hx, hy, kHistWidth, kHistHeight);
		}
		mm.dialogue.draw(c, tr("Select a starting mission:"), left + hx + 11, top + hy + 14, 358, 1, 2);
		const bool present = archive_present(e.expansion);
		for (int i = first_mission(); i < int(missions.size()) && i < first_mission() + kHistRows; ++i) {
			const Mission& m = *missions[size_t(i)];
			const bool chosen = i == mission;
			const int y = hist_row(i);
			if (chosen) select_bar(c, hx + 14, y, 352, kHistRow);
			c.frame(left + hx + 20, top + y + 4, 8, 8, mm.grey);  // ticked once won
			if (progress && progress->completed(m)) c.fill(left + hx + 22, top + y + 6, 4, 4, mm.highlight);
			const std::string title = m.number > 0 ? std::to_string(m.number) + ". " + mission_title(m) : mission_title(m);
			mm.small.draw(c, fitted(mm.small, title, 330), left + hx + 34, top + y + (kHistRow - mm.small.height) / 2, 330, 0, !present ? 5 : chosen ? 4 : 2);
		}
		if (first_mission() > 0) mm.small.draw(c, "...", left + hx + 11, top + hy + 31, 358, 1, 5);
		if (first_mission() + kHistRows < int(missions.size())) mm.small.draw(c, "...", left + hx + 11, top + hy + 196, 358, 1, 5);
		mm.label(c, box(hx + 65, hy + 210, 123, 29, 0x2200218), tr("OK"), left, top, true, present && !missions.empty());
		mm.label(c, box(hx + 195, hy + 210, 123, 29, 0x2200218), tr("Cancel"), left, top, false);
		if (!present) {  // in the band at the right
			const std::string where = e.expansion ? "broodwar" : "starcraft";
			band_note = tr("Copy campaign.mpq to ux0:data/StarDroid/, or the INSTALL.EXE of the %1 CD to ux0:data/StarDroid/%2/, to play these missions.",
				{e.expansion ? "Brood War" : "StarCraft", where});
		}
	}

	// ---- the local network
	int net_cursor = 0, lobby_cursor = 0;

	int open_network_row(int row) {
		if (row == 0) {
			network = true;
			go(kCustom);
			return kNothing;
		}
		return row - 1 < int(games.size()) ? kJoin - (row - 1) : kNothing;
	}

public:
	// The game the steps describe, for the host to open: every other seat waits for a player.
	vita_net::Lobby network_lobby() const {
		vita_net::Lobby l;
		const auto* m = chosen_map();
		if (!m) return l;
		l.map = m->name;
		l.starts = m->starts;
		l.expansion = options.expansion || m->expansion ? 1 : 0;
		l.game_type = type_of(*m);
		l.level = options.level;
		l.seats.resize(size_t(seat_count(*m)));
		for (size_t k = 0; k < l.seats.size(); ++k) {
			if (k) l.seats[k].kind = vita_net::kOpen;
			l.seats[k].team = std::min(options.teams[k], team_count(int(l.seats.size())));
		}
		l.seats[0].race = options.race;
		return l;
	}
	void open_lobby() {
		go(kLobby);
		lobby_cursor = lobby_me < 0 ? 0 : lobby_me;
	}
	// Back to the network's games, or for the host who changes its mind to the rules.
	void leave_lobby(const std::string& why, bool to_rules = false) {
		lobby = nullptr;
		lobby_map = nullptr;
		go(to_rules ? kRules : kNetwork);
		notice = why;
	}

private:
	// "Create Game", then the games heard on the network.
	void draw_network(Canvas& c) {
		using vita_text::tr;
		const int rows = std::min(kReplayRows, 1 + int(games.size()));
		net_cursor = std::max(0, std::min(net_cursor, rows - 1));
		panel(c, kListX - 16, kPanelY, kListW + 32, panel_height(kReplayRows));
		nl.large.draw(c, tr("Local Network"), left + kListX, top + kPanelY + 10, kListW, 1, 2);
		for (int i = 0; i != rows; ++i) {
			const bool chosen = i == net_cursor;
			const int y = list_row(i);
			if (chosen) select_bar(c, kListX - 8, y, kListW + 16, kRow);
			if (i == 0) {
				nl.dialogue.draw(c, tr("Create Game"), left + kListX, top + y + 3, kListW, 0, chosen ? 4 : 3);
				continue;
			}
			const vita_net::Found& g = games[size_t(i - 1)];
			nl.dialogue.draw(c, fitted(nl.dialogue, g.name + "  -  " + g.map, kListW - 60), left + kListX, top + y + 3, kListW - 60, 0, chosen ? 4 : 2);
			nl.small.draw(c, std::to_string(g.humans) + " / " + std::to_string(g.humans + g.open), left + kListX, top + y + 6, kListW, 2, 2);
		}
		if (games.empty()) nl.small.draw(c, tr("Searching for games on the Wi-Fi network..."), left + kListX, top + list_row(1) + 8, kListW, 0, 2, 14);
		sign(kTriangleMark, kListX + 5, list_row(kReplayRows) + 8 + nl.small.height / 2, nl.line[0]);  // changes the name
		nl.small.draw(c, fitted(nl.small, net_line, kListW - 18), left + kListX + 18, top + list_row(kReplayRows) + 8, kListW - 18, 0, 2);
	}

	int first_replay() const {
		const int n = int(replays.size());
		return std::max(0, std::min(replay_cursor - kReplayRows / 2, n - kReplayRows));
	}

	// The replays, newest first: the map and the date of each, then what the chosen one holds.
	void draw_replays(Canvas& c) {
		using vita_text::tr;
		replay_cursor = std::max(0, std::min(replay_cursor, int(replays.size()) - 1));
		panel(c, kListX - 16, kPanelY, kListW + 32, panel_height(kReplayRows));
		nl.large.draw(c, tr("Load Replay"), left + kListX, top + kPanelY + 10, kListW, 1, 2);
		if (replays.empty()) {
			nl.dialogue.draw(c, tr("(no replay)"), left + kListX, top + list_row(0) + 3, kListW, 0, 5);
			nl.small.draw(c, tr("Games against the computer are kept here when you leave them."), left + kListX, top + list_row(1) + 8, kListW, 0, 2, 14);
			return;
		}
		const int first = first_replay();
		for (int i = first; i < int(replays.size()) && i < first + kReplayRows; ++i) {
			const auto& r = replays[size_t(i)];
			const bool chosen = i == replay_cursor;
			const int y = list_row(i - first);
			if (chosen) select_bar(c, kListX - 8, y, kListW + 16, kRow);
			// "2026-12-10 14h05 The Lost Temple": the map, then "10/12 14:05".
			std::string name = r.name, date;
			if (name.size() >= 16 && name[4] == '-' && name[7] == '-' && name[13] == 'h') {
				date = name.substr(8, 2) + "/" + name.substr(5, 2) + " " + name.substr(11, 2) + ":" + name.substr(14, 2);
				name = name.size() > 17 ? name.substr(17) : "";
			}
			nl.dialogue.draw(c, fitted(nl.dialogue, name, kListW - 110), left + kListX, top + y + 3, kListW - 110, 0, chosen ? 4 : 2);
			nl.small.draw(c, date, left + kListX, top + y + 6, kListW, 2, 2);
		}
		if (first > 0) nl.small.draw(c, "...", left + kListX + kListW - 12, top + kPanelY + 28, 12, 0, 2);
		if (first + kReplayRows < int(replays.size())) nl.small.draw(c, "...", left + kListX + kListW - 12, top + list_row(kReplayRows) - 6, 12, 0, 2);
		// The chosen one: its map, its length, its players.
		const auto& r = replays[size_t(replay_cursor)];
		const std::string key = r.path + "\t" + std::to_string(r.size);
		auto found = summaries.find(key);
		if (found == summaries.end() && replay_summary) found = summaries.emplace(key, replay_summary(r)).first;
		if (found == summaries.end()) return;
		const vita_replays::Summary& sum = found->second;
		const int y = list_row(kReplayRows) + 8;
		if (!sum.ok) {
			nl.small.draw(c, fitted(nl.small, sum.error, kListW), left + kListX, top + y, kListW, 0, 5);
			return;
		}
		nl.small.draw(c, fitted(nl.small, sum.map, kListW - 150), left + kListX, top + y, kListW - 150, 0, 4);
		nl.small.draw(c, tr("Length: %1", {sum.length()}), left + kListX, top + y, kListW, 2, 2);
		std::string players;
		for (const auto& p : sum.players) players += (players.empty() ? "" : ",  ") + race_name(p.first) + " " + p.second;
		nl.small.draw(c, players, left + kListX, top + y + 14, kListW, 0, 2, 14);
	}

	void draw_saves(Canvas& c) {
		using vita_text::tr;
		panel(c, kListX - 16, kPanelY, kListW + 32, panel_height(Saves::kSlots));
		nl.large.draw(c, tr("Saved games"), left + kListX, top + kPanelY + 10, kListW, 1, 2);
		for (int i = 0; i != Saves::kSlots; ++i) {
			const SaveInfo info = i < int(saved.size()) ? saved[size_t(i)] : SaveInfo();
			const bool chosen = i == slot;
			const int y = list_row(i);
			if (chosen) select_bar(c, kListX - 8, y, kListW + 16, kRow);
			const std::string name = std::to_string(i + 1) + ". " + (info.used ? info.title : !info.error.empty() ? info.error : tr("(empty)"));
			nl.dialogue.draw(c, fitted(nl.dialogue, name, kListW - 130), left + kListX, top + y + 3, kListW - 130, 0, !info.used ? 5 : chosen ? 4 : 2);
			if (info.used) nl.small.draw(c, info.game_time() + "   " + info.date(), left + kListX, top + y + 6, kListW, 2, 2);
		}
		nl.small.draw(c, tr("To save: START during the game, then Save."), left + kListX, top + list_row(Saves::kSlots) + 8, kListW, 0, 2, 14);
	}

	// A darker box with a frame, in 640x480 coordinates.
	// The original dialogs' see-through inside: what is behind, darker.
	void darken(Canvas& c, int x, int y, int w, int h) {
		const Style& l = look();
		for (int row = std::max(0, top + y); row < std::min(c.height, top + y + h); ++row)
			for (int col = std::max(0, left + x); col < std::min(c.width, left + x + w); ++col) {
				uint8_t& p = c.pixels[size_t(row) * c.pitch + col];
				p = l.dark[p];
			}
	}

	// Its corners are cut, like the frame's.
	void panel(Canvas& c, int x, int y, int w, int h, int kind = kPaneMark) {
		constexpr int kCut = 3;
		for (int i = 0; i != kCut; ++i) {
			darken(c, x + kCut - i, y + i, w - 2 * (kCut - i), 1);
			darken(c, x + kCut - i, y + h - 1 - i, w - 2 * (kCut - i), 1);
		}
		darken(c, x, y + kCut, w, h - 2 * kCut);
		mark(kind, x, y, w, h);
	}

	// The line chosen: a bar behind it.
	void select_bar(Canvas& c, int x, int y, int w, int h) {
		c.fill(left + x, top + y, w, h, look().bar);
		mark(kBarMark, x, y, w, h);
	}

	void mark(int kind, int x, int y, int w, int h, uint8_t color = 0) { marks.push_back({kind, left + x, top + y, w, h, color}); }

	// A pad button's sign, or an arrow, centred on x, y.
	void sign(int kind, int x, int y, uint8_t color) { mark(kind, x, y, 0, 0, color); }

	void draw_marks(Canvas& c) {
		const Style& l = look();
		for (const Mark& m : marks) {
			const int x = fit.screen_x(m.x), y = fit.screen_y(m.y);
			const int w = std::max(1, fit.screen_x(m.x + m.w) - x), h = std::max(1, fit.screen_y(m.y + m.h) - y);
			switch (m.kind) {
			case kPaneMark:
			case kOffMark:
			case kOnMark:
			case kHotMark:
				l.frame(c, m.kind == kOffMark ? kOffFrame : m.kind == kHotMark ? kLitFrame : m.kind == kOnMark ? kOnFrame : kPaneFrame, x, y, w, h);
				break;
			case kBarMark:  // a thread of light above and under, brighter at the left
				c.fill(x, y, w, 1, l.line[2]);
				c.fill(x, y + h - 1, w, 1, l.line[2]);
				c.fill(x, y, 3, h, l.line[0]);
				break;
			case kFillMark:
				c.fill(x, y, w, h, m.color);
				break;
			case kFrameMark:
				c.frame(x - 1, y - 1, w + 2, h + 2, m.color);
				break;
			default:
				Style::sign(c, m.kind - kCrossMark, x, y, m.color);  // in the order of Sign
			}
		}
	}

	// ---- the campaign

	void open_episode(int e) {
		episode = e;
		missions = episode_missions(kEpisodes[e]);
		mission = 0;
		if (progress)  // straight to the first mission not won yet
			for (int k = 0; k != int(missions.size()); ++k)
				if (!progress->completed(*missions[size_t(k)])) {
					mission = k;
					break;
				}
		screen = kMissions;
	}

	int start_mission() {
		if (mission < 0 || mission >= int(missions.size())) return kNothing;
		if (!archive_present(missions[size_t(mission)]->expansion)) return kNothing;
		return missions[size_t(mission)]->code;
	}

	// ---- a game created in three steps: its map, its rules, its players. A network game's
	// players come in its lobby, drawn like the third step. The map's picture stays at the
	// right; TRIANGLE shows it over the whole screen.

	enum Rule { kTypeRule, kLevelRule, kVersionRule };
	struct Tab {
		int filter;
		std::string text;
		int x, w;
	};
	// A player's line: who, a note under the name, the race, the team (0: none).
	struct SeatLine {
		std::string who, note, race;
		int team = 0, color = 2;
		bool editable = true;
	};

	static constexpr int kPaneY = 52, kPaneH = 376;  // both panes: the choices at the left, the map at the right
	static constexpr int kMainX = 20, kMainW = 348, kSideX = 378, kSideW = 242, kPictureW = 224;
	static constexpr int kTabsY = kPaneY + 8, kTabsH = 24;
	static constexpr int kMapTop = kPaneY + 40, kMapRow = 23, kMapRows = 14, kBarW = 22;
	static constexpr int kRuleTop = kPaneY + 14, kRuleRow = 44;
	static constexpr int kSeatTop = kPaneY + 10, kSeatRow = 38;
	static constexpr int kTeamX = kMainX + kMainW - 92, kRaceX = kMainX + 150;
	static constexpr int kButtonY = 436, kButtonH = 32;

	static GlueWidget step_box(int i) { return box(kMainX + i * 202, 12, 196, 30, 0); }
	static GlueWidget back_button() { return box(kMainX, kButtonY, 170, kButtonH, 0); }
	static GlueWidget next_button() { return box(kSideX, kButtonY, kSideW, kButtonH, 0); }
	static GlueWidget picture_box() { return box(kSideX + (kSideW - kPictureW) / 2, kPaneY + 9, kPictureW, kPictureW, 0); }

	// ---- the maps

	// StarCraft leaves Brood War's maps out; a network game chooses its version later.
	bool visible(const vita_maps::MapInfo& m) const { return network || options.expansion || !m.expansion; }

	// The maps this kind of game can play: the melee maps, and alone the scenarios made for
	// one player. The scenarios for several need other people, and the network's games are melees.
	std::vector<const vita_maps::MapInfo*> offered() const {
		std::vector<const vita_maps::MapInfo*> out;
		for (const auto* m : melee)
			if (visible(*m)) out.push_back(m);
		if (!network)
			for (const auto* m : scenarios)
				if (m->solo_scenario() && visible(*m)) out.push_back(m);
		return out;
	}

	static bool passes(const vita_maps::MapInfo& m, int filter) {
		return filter == kAllMaps || (filter == kScenarioMaps ? m.scenario : !m.scenario && m.start_count() == filter);
	}

	// "All", the numbers of players there are, "Scenarios".
	std::vector<Tab> tabs() const {
		std::vector<Tab> out;
		const auto all = offered();
		int x = kMainX + 26;
		for (int filter : {int(kAllMaps), 2, 3, 4, 5, 6, 7, 8, int(kScenarioMaps)}) {
			if (filter != kAllMaps && std::none_of(all.begin(), all.end(), [&](const vita_maps::MapInfo* m) { return passes(*m, filter); })) continue;
			const std::string text = filter == kAllMaps ? vita_text::tr("All maps") : filter == kScenarioMaps ? vita_text::tr("Scenarios") : std::to_string(filter);
			const int w = std::max(22, nl.small.measure(text) + 8);
			out.push_back({filter, text, x, w});
			x += w + 2;
		}
		return out;
	}

	static std::string lower(std::string s) {
		for (auto& ch : s) ch = char(tolower((unsigned char)ch));
		return s;
	}

	// The list of the tab chosen, by name; the map chosen before stays chosen.
	void rebuild() {
		const auto all = offered();
		for (;;) {
			listed.clear();
			for (const auto* m : all)
				if (passes(*m, options.map_filter)) listed.push_back(m);
			if (!listed.empty() || options.map_filter == kAllMaps) break;
			options.map_filter = kAllMaps;
		}
		std::stable_sort(listed.begin(), listed.end(), [](const vita_maps::MapInfo* a, const vita_maps::MapInfo* b) { return lower(a->name) < lower(b->name); });
		cursor = 0;
		for (size_t i = 0; i != listed.size(); ++i)
			if (listed[i]->path == map_path) cursor = int(i);
		first = cursor - kMapRows / 2;
		keep_visible();
	}

	void keep_visible() {
		if (cursor < first) first = cursor;
		if (cursor >= first + kMapRows) first = cursor - kMapRows + 1;
		first = std::max(0, std::min(first, int(listed.size()) - kMapRows));
	}

	void choose_map(int i) {
		cursor = std::max(0, std::min(i, int(listed.size()) - 1));
		if (const auto* m = chosen_map()) map_path = m->path;
		keep_visible();
	}

	void choose_tab(int filter) {
		options.map_filter = filter;
		options_changed();
		rebuild();
		choose_map(cursor);
	}

	int press_maps(unsigned pressed) {
		using namespace vita_controls;
		const int n = int(listed.size());
		if (pressed & kCircle) {
			back();
			return kNothing;
		}
		if (!n) return kNothing;
		if (pressed & (kL | kR)) {
			const auto t = tabs();
			int at = 0;
			for (int i = 0; i != int(t.size()); ++i)
				if (t[size_t(i)].filter == options.map_filter) at = i;
			choose_tab(t[size_t((at + (pressed & kR ? 1 : int(t.size()) - 1)) % int(t.size()))].filter);
			return kNothing;
		}
		if (pressed & kUp) choose_map((cursor + n - 1) % n);
		if (pressed & kDown) choose_map((cursor + 1) % n);
		if (pressed & kLeft) choose_map(cursor - kMapRows);
		if (pressed & kRight) choose_map(cursor + kMapRows);
		if (pressed & kTriangle) view_map();
		else if (pressed & (kCross | kStart)) next_from_maps();
		return kNothing;
	}

	void next_from_maps() {
		const auto* m = chosen_map();
		if (!m) return;
		map_path = options.map = m->path;
		options_changed();
		go(kRules);
	}

	// ---- the rules

	// The game types a map can have: two players only leave a duel.
	std::vector<int> types_of(const vita_maps::MapInfo& m) const {
		if (m.scenario) return {kMapSettings};
		if (m.start_count() <= 2) return {kOneOnOne};
		return {kMelee, kFreeForAll, kTeamGame, kOneOnOne};
	}

	int type_of(const vita_maps::MapInfo& m) const {
		const auto types = types_of(m);
		return std::find(types.begin(), types.end(), options.game_type) != types.end() ? options.game_type : types.front();
	}

	static const char* type_name(int type) {
		static const char* const kNames[] = {"Melee", "Free For All", "One on One", "Teams", "Use Map Settings"};
		return kNames[std::max(0, std::min(4, type))];
	}
	static const char* level_name(int level) { return level == 0 ? "Easy" : level == 1 ? "Normal" : "Hard"; }

	const char* type_help(int type) const {
		switch (type) {
		case kMelee: return network ? "Each player for himself; the computers are allied." : "The computers are allied against you.";
		case kFreeForAll: return "Everyone for himself, the computers too.";
		case kOneOnOne: return "A duel: two players only.";
		case kTeamGame: return "Each player is in a team; allies share what they see.";
		default: return "The map has its own rules, units and objectives.";
		}
	}

	std::vector<int> rules(const vita_maps::MapInfo& m) const {
		std::vector<int> out = {kTypeRule};
		if (!m.scenario) out.push_back(kLevelRule);
		if (network) out.push_back(kVersionRule);
		return out;
	}

	bool rule_editable(const vita_maps::MapInfo& m, int kind) const {
		return kind == kTypeRule ? types_of(m).size() > 1 : kind == kVersionRule ? !m.expansion : true;
	}

	static void cycle(int& value, const std::vector<int>& order, int step) {
		const auto at = std::find(order.begin(), order.end(), value);
		const int n = int(order.size()), i = at == order.end() ? 0 : int(at - order.begin());
		value = order[size_t((i + step + n * 4) % n)];
	}

	void change_rule(int kind, int step) {
		const auto* m = chosen_map();
		if (!m || !rule_editable(*m, kind)) return;
		if (kind == kTypeRule) {
			options.game_type = type_of(*m);
			cycle(options.game_type, types_of(*m), step);
		} else if (kind == kLevelRule) cycle(options.level, {0, 1, 2}, step);
		else options.expansion = !options.expansion;
		options_changed();
	}

	int next_from_rules() {
		if (network) return kHostGame;  // its players come in the lobby
		go(kPlayers);
		return kNothing;
	}

	int press_rules(unsigned pressed) {
		using namespace vita_controls;
		const auto* m = chosen_map();
		if (!m || pressed & kCircle) {
			back();
			return kNothing;
		}
		const auto list = rules(*m);
		const int n = int(list.size());
		rule = std::max(0, std::min(rule, n - 1));
		if (pressed & kUp) rule = (rule + n - 1) % n;
		if (pressed & kDown) rule = (rule + 1) % n;
		if (pressed & kRight) change_rule(list[size_t(rule)], 1);
		if (pressed & kLeft) change_rule(list[size_t(rule)], -1);
		if (pressed & kTriangle) view_map();
		else if (pressed & (kCross | kStart)) return next_from_rules();
		return kNothing;
	}

	// ---- the players, alone against the computer

	int seat_count(const vita_maps::MapInfo& m) const { return type_of(m) == kOneOnOne ? 2 : std::max(2, std::min(8, m.start_count())); }

	// A computer's choice in a duel: never closed.
	int computer(const vita_maps::MapInfo& m, int k) const {
		const int v = options.computers[k - 1];
		return v == kClosed && type_of(m) == kOneOnOne ? kRandom : v;
	}

	int team_count(int seats) const { return std::max(2, std::min(vita_net::Lobby::kMaxTeams, seats)); }

	std::vector<SeatLine> seat_lines() const {
		using vita_text::tr;
		std::vector<SeatLine> out;
		if (screen == kLobby) {
			if (!lobby) return out;
			for (size_t i = 0; i != lobby->seats.size(); ++i) {
				const vita_net::Seat& s = lobby->seats[i];
				const bool someone = s.kind == vita_net::kHuman || s.kind == vita_net::kComputer, mine = int(i) == lobby_me;
				SeatLine l;
				l.who = s.kind == vita_net::kOpen ? tr("Open") : s.kind == vita_net::kClosed ? tr("Closed") : s.kind == vita_net::kComputer ? tr("Computer") : s.name;
				if (s.kind == vita_net::kHuman) l.note = !s.map ? tr("receiving the map") : s.ready ? tr("ready") : tr("not ready yet");
				if (someone) l.race = race_name(s.race);
				if (lobby->team_game() && s.kind != vita_net::kClosed) l.team = s.team;
				l.color = mine ? 3 : someone ? 2 : 5;
				l.editable = mine || (lobby_host && s.kind != vita_net::kHuman);
				if (!someone && l.editable) l.race = "-";  // the arrows change it
				out.push_back(l);
			}
			return out;
		}
		const auto* m = chosen_map();
		if (!m) return out;
		SeatLine me;
		me.who = tr("You");
		me.color = 3;
		if (!m->scenario) {
			const bool team_game = type_of(*m) == kTeamGame;
			me.race = race_name(options.race);
			me.team = team_game ? options.teams[0] : 0;
			out.push_back(me);
			for (int k = 1; k < seat_count(*m); ++k) {
				const int v = computer(*m, k);
				SeatLine l;
				l.who = tr(v == kClosed ? "Closed" : "Computer");
				if (v != kClosed) l.race = race_name(v), l.team = team_game ? options.teams[k] : 0;
				else l.race = "-", l.color = 5;
				out.push_back(l);
			}
			return out;
		}
		// A map's own settings: its computers.
		const auto side_name = [&](int side) { return side <= 2 ? race_name(side) : race_name(kRandom); };
		const int human = m->human_slot();
		if (human < 0) return out;
		me.editable = m->sides[human] == 5;
		me.race = me.editable ? race_name(options.scenario_race) : side_name(m->sides[human]);
		out.push_back(me);
		for (int i = 0; i != 8; ++i)
			if (m->owners[i] == 5) {
				SeatLine l;
				l.who = tr("Computer");
				l.race = side_name(m->sides[i]);
				l.editable = false;
				out.push_back(l);
			}
		return out;
	}

	void change_player(int k, int step) {
		const auto* m = chosen_map();
		if (!m || k < 0) return;
		const std::vector<int> races = {kRandom, 0, 1, 2};
		if (m->scenario) {
			if (k != 0 || m->human_slot() < 0 || m->sides[m->human_slot()] != 5) return;
			cycle(options.scenario_race, races, step);
		} else if (k == 0) cycle(options.race, races, step);
		else if (k >= seat_count(*m)) return;
		else if (type_of(*m) == kOneOnOne) {
			options.computers[k - 1] = computer(*m, k);
			cycle(options.computers[k - 1], races, step);
		} else cycle(options.computers[k - 1], {kClosed, kRandom, 0, 1, 2}, step);
		notice.clear();
		options_changed();
	}

	void change_team(int k) {
		const auto* m = chosen_map();
		if (!m || type_of(*m) != kTeamGame || k < 0 || k >= seat_count(*m) || (k > 0 && computer(*m, k) == kClosed)) return;
		options.teams[k] = options.teams[k] % team_count(seat_count(*m)) + 1;
		notice.clear();
		options_changed();
	}

	int play() {
		const auto* m = chosen_map();
		if (!m) return kNothing;
		if (!m->scenario) {
			int computers = 0;
			unsigned teams = 1u << options.teams[0];
			for (int k = 1; k < seat_count(*m); ++k)
				if (computer(*m, k) != kClosed) ++computers, teams |= 1u << options.teams[k];
			if (!computers) {
				notice = vita_text::tr("Add at least one computer.");
				player = 1;
				return kNothing;
			}
			if (type_of(*m) == kTeamGame && !(teams & (teams - 1))) {
				notice = vita_text::tr("Put the players in at least two teams.");
				return kNothing;
			}
		}
		options.map = m->path;
		options_changed();
		return m->scenario ? kScenario : kQuickMatch;
	}

	int press_players(unsigned pressed) {
		using namespace vita_controls;
		if (!chosen_map() || pressed & kCircle) {
			back();
			return kNothing;
		}
		const int n = std::max(1, int(seat_lines().size()));
		player = std::max(0, std::min(player, n - 1));
		if (pressed & kUp) player = (player + n - 1) % n;
		if (pressed & kDown) player = (player + 1) % n;
		if (pressed & kRight) change_player(player, 1);
		if (pressed & kLeft) change_player(player, -1);
		if (pressed & kSquare) change_team(player);
		if (pressed & kTriangle) view_map();
		else if (pressed & (kCross | kStart)) return play();
		return kNothing;
	}

	int press_lobby(unsigned pressed) {
		using namespace vita_controls;
		if (!lobby) return kNothing;
		const int n = int(lobby->seats.size());
		if (!lobby_host) lobby_cursor = lobby_me;
		else if (n) {
			if (pressed & kUp) lobby_cursor = (lobby_cursor + n - 1) % n;
			if (pressed & kDown) lobby_cursor = (lobby_cursor + 1) % n;
		}
		if (lobby_cursor >= 0 && lobby_cursor < n) {
			if (pressed & kRight) seat_changed(lobby_cursor, 1);
			if (pressed & kLeft) seat_changed(lobby_cursor, -1);
			if (pressed & kSquare && lobby->team_game()) team_changed(lobby_cursor);
		}
		if (pressed & kTriangle) {
			view_map();
			return kNothing;
		}
		if (pressed & (kStart | kCross)) return lobby_host ? kLobbyStart : pressed & kCross ? kLobbyReady : kNothing;
		return pressed & kCircle ? kLobbyLeave : kNothing;
	}

	// ---- the touch screen on these steps

	int tap_creation(int lx, int ly) {
		using namespace vita_controls;
		if (back_button().contains(lx, ly)) return press(kCircle);
		if (next_button().contains(lx, ly)) return press(kCross);
		if (picture_box().contains(lx, ly)) {
			view_map();
			return kNothing;
		}
		if (screen != kLobby)
			for (int i = 0; i != 2; ++i)
				if (step_box(i).contains(lx, ly) && i < (screen == kRules ? 1 : screen == kPlayers ? 2 : 0)) {
					go(i == 0 ? kCustom : kRules);
					return kNothing;
				}
		if (screen == kCustom) {
			for (const auto& t : tabs())
				if (inside(lx, ly, t.x, kTabsY, t.w, kTabsH)) {
					choose_tab(t.filter);
					return kNothing;
				}
			if (inside(lx, ly, kMainX + kMainW - kBarW, kMapTop, kBarW, kMapRow * kMapRows)) {  // the bar: a page up or down
				choose_map(ly < kMapTop + kMapRow * kMapRows / 2 ? cursor - kMapRows : cursor + kMapRows);
				return kNothing;
			}
			for (int i = 0; i != kMapRows && first + i < int(listed.size()); ++i)
				if (inside(lx, ly, kMainX + 4, kMapTop + i * kMapRow, kMainW - kBarW - 4, kMapRow)) {
					const bool again = cursor == first + i;
					choose_map(first + i);
					if (again) next_from_maps();
					return kNothing;
				}
		} else if (screen == kRules) {
			if (const auto* m = chosen_map()) {
				const auto list = rules(*m);
				for (int i = 0; i != int(list.size()); ++i)
					if (inside(lx, ly, kMainX + 4, kRuleTop + i * kRuleRow, kMainW - 8, kRuleRow)) {
						rule = i;
						change_rule(list[size_t(i)], lx < kRaceX + 24 && lx >= kRaceX - 12 ? -1 : 1);
						return kNothing;
					}
			}
		} else {
			const auto lines = seat_lines();
			int& at = screen == kLobby ? lobby_cursor : player;
			for (int i = 0; i != int(lines.size()); ++i)
				if (inside(lx, ly, kMainX + 4, kSeatTop + i * kSeatRow, kMainW - 8, kSeatRow)) {
					if (screen == kLobby && !lobby_host && i != lobby_me) return kNothing;
					const bool again = at == i;
					at = i;
					if (lines[size_t(i)].team && lx >= kTeamX - 6) screen == kLobby ? team_changed(i) : change_team(i);
					else if (again || lx >= kRaceX) screen == kLobby ? seat_changed(i, 1) : change_player(i, 1);
					return kNothing;
				}
		}
		return kNothing;
	}

	// ---- the map's picture

	// The map of the screen: the one chosen, or the lobby's once it is known.
	const vita_maps::MapInfo* shown_map() const { return screen == kLobby || (screen == kMapView && view_from == kLobby) ? lobby_map : chosen_map(); }

	void view_map() {
		if (!shown_map()) return;
		view_from = screen;
		screen = kMapView;
	}

	// The picture of `m` in the middle of a box of the screen, read when the list has rested on
	// it for `delay` ms; false while it is not there.
	bool show_picture(const vita_maps::MapInfo& m, int x, int y, int w, int h, double delay) {
		const std::string key = m.path + "\t" + std::to_string(m.size);
		if (key != picture_key) {
			if (key != picture_wanted) {
				picture_wanted = key;
				picture_since = now_ms;
			}
			if (now_ms - picture_since < delay) return false;
			picture = vita_maps::Picture();
			if (read_picture && !read_picture(m.path, picture)) picture = vita_maps::Picture();
			picture_key = key;
			shown.w = shown.h = 0;
		}
		if (!picture) return false;
		const int by_width = w * picture.height / picture.width;
		const int pw = by_width <= h ? w : std::max(1, h * picture.width / picture.height), ph = by_width <= h ? std::max(1, by_width) : h;
		shown.visible = true;
		shown.x = x + (w - pw) / 2;
		shown.y = y + (h - ph) / 2;
		if (shown.w == pw && shown.h == ph) return true;
		shown.w = pw;
		shown.h = ph;
		shown.pixels = vita_maps::scaled(picture, pw, ph);
		++shown.revision;
		// Where the players start: yellow; with the map's own settings, you in green, the computers in red.
		const int r = std::max(3, std::max(pw, ph) / 70);
		for (const auto& s : picture.starts) {
			const int owner = m.owners[s.slot & 7];
			if (m.scenario && owner != 5 && owner != 6) continue;
			const uint32_t color = !m.scenario ? vita_maps::rgb(252, 228, 64) : owner == 6 ? vita_maps::rgb(64, 232, 72) : vita_maps::rgb(244, 56, 48);
			const int cx = s.x * pw / picture.width, cy = s.y * ph / picture.height;
			for (int dy = -r - 1; dy <= r + 1; ++dy)
				for (int dx = -r - 1; dx <= r + 1; ++dx) {
					if (cx + dx < 0 || cy + dy < 0 || cx + dx >= pw || cy + dy >= ph) continue;
					const bool edge = std::abs(dx) > r || std::abs(dy) > r;
					shown.pixels[size_t(cy + dy) * pw + size_t(cx + dx)] = edge ? vita_maps::rgb(0, 0, 0) : color;
				}
		}
		return true;
	}

	static std::string map_facts(const vita_maps::MapInfo& m) {
		using vita_text::tr;
		static const char* const kTilesets[8] = {"Badlands", "Space", "Installation", "Ashworld", "Jungle", "Desert", "Ice", "Twilight"};
		return (m.players() == 1 ? tr("1 player") : tr("%1 players", {std::to_string(m.players())})) + "     " + std::to_string(m.width) + " x " +
			std::to_string(m.height) + "     " + (m.tileset >= 0 ? tr(kTilesets[m.tileset & 7]) : std::string()) + (m.expansion ? "     Brood War" : "");
	}

	void draw_view(const Canvas& screen_canvas) {
		const auto* m = shown_map();
		if (!m) {
			screen = view_from;
			return;
		}
		const int band = fit.band_width() + 4;
		show_picture(*m, band, 0, screen_canvas.width - 2 * band, screen_canvas.height, 0);
		band_note = m->name + "     " + map_facts(*m) + "     " +
			vita_text::tr(m->scenario ? "Green: you. Red: the computers." : "Yellow: where the players start.");
	}

	// ---- drawing the steps

	// With the sign of the pad's button that does the same.
	void draw_button(Canvas& c, const GlueWidget& w, const std::string& text, bool enabled, bool main) {
		constexpr int kSign = 20;
		panel(c, w.x, w.y, w.w, w.h, !enabled ? kOffMark : main ? kHotMark : kOnMark);
		const std::string t = fitted(nl.large, text, w.w - 24 - kSign);
		const int width = nl.large.measure(t), x = w.x + (w.w - width - kSign) / 2;
		if (enabled) sign(main ? kCrossMark : kCircleMark, x + 5, w.y + w.h / 2, nl.line[main ? 0 : 1]);
		nl.large.draw(c, t, left + x + kSign, top + w.y + (w.h - nl.large.height) / 2, width + 4, 0, !enabled ? 5 : main ? 4 : 2);
	}

	// The steps at the top, the panes, the two buttons.
	void draw_step(Canvas& c, int step, const std::string& back_text, const std::string& next_text, bool next) {
		using vita_text::tr;
		static const char* const kSteps[3] = {"Map", "Game", "Players"};
		fit.wide_background(nl.background, nl.wpe).draw(c, left, top);
		for (int i = 0; i != 3; ++i) {
			const GlueWidget w = step_box(i);
			panel(c, w.x, w.y, w.w, w.h, i == step ? kHotMark : i < step ? kOnMark : kOffMark);
			nl.large.draw(c, std::to_string(i + 1) + ". " + tr(kSteps[i]), left + w.x, top + w.y + (w.h - nl.large.height) / 2, w.w, 1, i == step ? 4 : i < step ? 2 : 5);
		}
		panel(c, kMainX, kPaneY, kMainW, kPaneH);
		panel(c, kSideX, kPaneY, kSideW, kPaneH);
		draw_button(c, back_button(), back_text, true, false);
		draw_button(c, next_button(), next_text, next, true);
	}

	// The right pane: the map's picture, its name and what it is, then `more` with the room left.
	void draw_side(Canvas& c, const vita_maps::MapInfo* m, const std::string& name, const std::string& more, double delay) {
		const GlueWidget b = picture_box();
		c.fill(left + b.x, top + b.y, b.w, b.h, nl.black);
		mark(kFrameMark, b.x, b.y, b.w, b.h, nl.line[2]);
		if (m) {
			const int x0 = fit.screen_x(b.x), y0 = fit.screen_y(b.y);
			if (!show_picture(*m, x0, y0, fit.screen_x(b.x + b.w) - x0, fit.screen_y(b.y + b.h) - y0, delay))
				nl.small.draw(c, "...", left + b.x, top + b.y + b.h / 2 - 6, b.w, 1, 5);
		}
		const int x = left + b.x;
		int y = top + b.y + b.h + 8;
		const auto names = nl.dialogue.lines(name, b.w);
		for (size_t i = 0; i != names.size() && i != 2; ++i, y += nl.dialogue.height + 1) nl.dialogue.draw(c, names[i], x, y, b.w, 0, 4);
		y += 2;
		if (m) {
			std::string facts = map_facts(*m);  // on as few lines as they take
			for (size_t at; (at = facts.find("     ")) != std::string::npos;) facts.replace(at, 5, ",  ");
			sign(kTriangleMark, b.x + b.w - 6, y - top + nl.small.height / 2, nl.line[0]);  // the whole screen
			y = nl.small.draw(c, facts, x, y, b.w - 16, 0, 3, 13) + 4;
		}
		const int bottom = top + kPaneY + kPaneH - 6;
		if (!more.empty())
			for (const auto& line : nl.small.lines(more, b.w)) {
				if (y + 12 > bottom) break;
				nl.small.draw(c, line, x, y, b.w, 0, 2);
				y += 13;
			}
	}

	void draw_maps(Canvas& c) {
		using vita_text::tr;
		const auto* m = chosen_map();
		draw_step(c, 0, tr("Back"), tr("Next"), m != nullptr);
		const auto all_tabs = tabs();
		if (all_tabs.size() > 1) {  // the pad's buttons that change it
			nl.small.draw(c, "L", left + kMainX + 14, top + kTabsY + (kTabsH - nl.small.height) / 2, 10, 0, 5);
			nl.small.draw(c, "R", left + all_tabs.back().x + all_tabs.back().w + 4, top + kTabsY + (kTabsH - nl.small.height) / 2, 10, 0, 5);
		}
		for (const auto& t : all_tabs) {
			const bool chosen = t.filter == options.map_filter;
			if (chosen) {
				c.fill(left + t.x, top + kTabsY, t.w, kTabsH, nl.bar);
				mark(kFillMark, t.x, kTabsY + kTabsH - 2, t.w, 2, nl.line[0]);
			}
			nl.small.draw(c, t.text, left + t.x, top + kTabsY + (kTabsH - nl.small.height) / 2, t.w, 1, chosen ? 4 : 2);
		}
		const int w = kMainW - kBarW - 18;
		for (int i = 0; i != kMapRows && first + i < int(listed.size()); ++i) {
			const auto& row = *listed[size_t(first + i)];
			const bool chosen = first + i == cursor;
			const int y = kMapTop + i * kMapRow;
			if (chosen) select_bar(c, kMainX + 6, y, kMainW - kBarW - 6, kMapRow);
			nl.dialogue.draw(c, fitted(nl.dialogue, row.name, w - 34), left + kMainX + 14, top + y + (kMapRow - nl.dialogue.height) / 2, w - 34, 0, chosen ? 4 : 2);
			nl.small.draw(c, std::to_string(row.players()), left + kMainX + 14, top + y + (kMapRow - nl.small.height) / 2, w - 6, 2, chosen ? 4 : 3);
		}
		const int n = int(listed.size()), h = kMapRow * kMapRows;
		if (n > kMapRows) {  // where the rows shown are in the list
			const int x = kMainX + kMainW - 16, size = std::max(18, h * kMapRows / n);
			mark(kFillMark, x + 1, kMapTop, 2, h, nl.line[3]);
			mark(kFillMark, x, kMapTop + (h - size) * first / (n - kMapRows), 4, size, nl.line[1]);
		}
		if (!own_maps) band_note = tr("Copy the game's Maps folder to ux0:data/StarDroid/maps/ to play its maps.");
		draw_side(c, m, m ? m->name : "", m ? m->description : "", 250);
	}

	void draw_rules(Canvas& c) {
		using vita_text::tr;
		const auto* m = chosen_map();
		draw_step(c, 1, tr("Back"), tr(network ? "Create the lobby" : "Next"), m != nullptr);
		if (!m) return;
		const auto list = rules(*m);
		rule = std::max(0, std::min(rule, int(list.size()) - 1));
		for (int i = 0; i != int(list.size()); ++i) {
			const int kind = list[size_t(i)], y = kRuleTop + i * kRuleRow;
			const bool chosen = i == rule, editable = rule_editable(*m, kind);
			const std::string label = tr(kind == kTypeRule ? "Game Type" : kind == kLevelRule ? "Difficulty" : "Version");
			const std::string value = kind == kTypeRule ? tr(type_name(type_of(*m))) : kind == kLevelRule ? tr(level_name(options.level))
				: std::string(options.expansion || m->expansion ? "Brood War" : "StarCraft");
			if (chosen) select_bar(c, kMainX + 6, y, kMainW - 12, kRuleRow - 4);
			nl.small.draw(c, label, left + kMainX + 14, top + y + (kRuleRow - 4 - nl.small.height) / 2, kRaceX - kMainX - 16, 0, 3);
			draw_choice(c, kRaceX, y, kMainX + kMainW - 14 - kRaceX, kRuleRow - 4, value, chosen, editable);
		}
		const int y = kRuleTop + int(list.size()) * kRuleRow + 10;
		nl.dialogue.draw(c, tr(type_help(type_of(*m))), left + kMainX + 14, top + y, kMainW - 28, 0, 2, 18);
		draw_side(c, m, m->name, m->description, 0);
	}

	// A value between two arrows when it can change.
	void draw_choice(Canvas& c, int x, int y, int w, int h, const std::string& value, bool chosen, bool editable) {
		const int ty = top + y + (h - nl.dialogue.height) / 2, color = chosen && editable ? 4 : editable ? 2 : 5;
		if (editable) {
			sign(kLeftMark, x + 5, y + h / 2, nl.line[chosen ? 0 : 1]);
			sign(kRightMark, x + w - 6, y + h / 2, nl.line[chosen ? 0 : 1]);
		}
		nl.dialogue.draw(c, fitted(nl.dialogue, value, w - 30), left + x + 15, ty, w - 30, 1, color);
	}

	void draw_seats(Canvas& c, const std::vector<SeatLine>& lines, int at) {
		using vita_text::tr;
		const bool teams = std::any_of(lines.begin(), lines.end(), [](const SeatLine& l) { return l.team != 0; });  // their column
		for (int i = 0; i != int(lines.size()) && i != 8; ++i) {
			const SeatLine& l = lines[size_t(i)];
			const bool chosen = i == at;
			const int y = kSeatTop + i * kSeatRow, h = kSeatRow - 4, middle = top + y + (h - nl.dialogue.height) / 2;
			if (chosen) select_bar(c, kMainX + 6, y, kMainW - 12, h);
			const int x = left + kMainX + 14, w = kRaceX - kMainX - 18;
			nl.dialogue.draw(c, fitted(nl.dialogue, l.who, w), x, l.note.empty() ? middle : top + y + 2, w, 0, l.color);
			if (!l.note.empty()) nl.small.draw(c, fitted(nl.small, l.note, w), x, top + y + h - nl.small.height - 2, w, 0, chosen ? 2 : 5);
			const int right = teams ? kTeamX - 14 : kMainX + kMainW - 14;
			if (!l.race.empty()) draw_choice(c, kRaceX, y, right - kRaceX, h, l.race, chosen, l.editable);
			if (l.team) nl.dialogue.draw(c, tr("Team %1", {std::to_string(l.team)}), left + kTeamX + 12, middle, kMainX + kMainW - 12 - kTeamX - 12, 0, chosen && l.editable ? 4 : 3);
			if (l.team && chosen && l.editable) sign(kSquareMark, kTeamX + 1, y + h / 2, nl.line[0]);
		}
	}

	std::string rules_summary(int type, int level, bool expansion, bool scenario) const {
		using vita_text::tr;
		return tr(type_name(type)) + "\n" + (scenario ? std::string() : tr("Difficulty") + " : " + tr(level_name(level)) + "\n") + (expansion ? "Brood War" : "StarCraft");
	}

	void draw_players(Canvas& c) {
		using vita_text::tr;
		const auto* m = chosen_map();
		draw_step(c, 2, tr("Back"), tr("Start the game"), m != nullptr);
		if (!m) return;
		const auto lines = seat_lines();
		player = std::max(0, std::min(player, int(lines.size()) - 1));
		draw_seats(c, lines, player);
		draw_side(c, m, m->name, rules_summary(type_of(*m), options.level, options.expansion || m->expansion, m->scenario), 0);
	}

	// The players' seats: who, which race, whether the map has arrived.
	void draw_lobby(Canvas& c) {
		using vita_text::tr;
		const bool mine = lobby && lobby_me >= 0 && lobby_me < int(lobby->seats.size());
		draw_step(c, 2, tr("Leave"), tr(lobby_host ? "Start the game" : mine && lobby->seats[size_t(lobby_me)].ready ? "Not ready" : "Ready"), lobby_can_go);
		if (!lobby) return;
		const auto lines = seat_lines();
		lobby_cursor = std::max(0, std::min(lobby_cursor, int(lines.size()) - 1));
		draw_seats(c, lines, lobby_cursor);
		nl.small.draw(c, lobby_status, left + kMainX + 14, top + kSeatTop + 8 * kSeatRow + 10, kMainW - 28, 0, 4, 14);
		draw_side(c, lobby_map, lobby->map, rules_summary(lobby->game_type, lobby->level, lobby->expansion != 0, false), 0);
	}
};

}  // namespace vita_campaign
