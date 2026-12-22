// PS Vita host: opens the player's own MPQ files, shows the mission menu (the campaign
// from the CDs' archives, or a quick match against the original AI), the briefing, then
// steps, draws and mixes the game.
//
// The engine is included as one translation unit, exactly like tests/native_*.cpp.
#include "../../native/runtime.cpp"
#include "battle.h"
#include "controls.h"
#include "panels.h"
#include "hud/hud.h"
#include "campaign/briefing.h"
#include "campaign/menu.h"
#include "campaign/missions.h"
#include "music_archive.h"
#include "custom_game.h"
#include "replays.h"
#include "net/net_game.h"
#include "wallpaper.h"

#include <SDL.h>
#include <psp2/gxm.h>
#include <psp2/io/fcntl.h>
#include <psp2/io/stat.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/power.h>
#include <psp2/rtc.h>
#include <psp2/apputil.h>
#include <psp2/common_dialog.h>
#include <psp2/ime_dialog.h>
#include <psp2/system_param.h>
#include <atomic>
#include <cstdarg>
#include <malloc.h>

// Engine code keeps large objects on the stack; the host tests use 16 MB.
extern "C" {
unsigned int sceUserMainThreadStackSize = 8 * 1024 * 1024;
int _newlib_heap_size_user = 224 * 1024 * 1024;
}

namespace {

constexpr int kWidth = 960;
constexpr int kHeight = 544;
constexpr Uint32 kStepMs = 42;        // "fastest" game speed
constexpr int kMaxStepsPerFrame = 3;  // never spiral when the CPU cannot follow
constexpr int kAudioRate = 48000;
constexpr int kMixBlock = 128;
// The player's MPQ files and optional map; the log goes there too.
const std::string kData = "ux0:data/StarDroid/";

// Each line is opened, written and closed: nothing is lost when the player closes
// the application from the home screen instead of quitting.
void log_line(const char* format, ...) __attribute__((format(printf, 1, 2)));
void log_line(const char* format, ...) {
	static bool started = false;
	char text[512];
	va_list arguments;
	va_start(arguments, format);
	int length = vsnprintf(text, sizeof(text) - 1, format, arguments);
	va_end(arguments);
	if (length < 0) return;
	length = std::min(length, int(sizeof(text)) - 2);
	text[length++] = '\n';
	SceUID file = sceIoOpen((kData + "log.txt").c_str(),
		SCE_O_WRONLY | SCE_O_CREAT | (started ? SCE_O_APPEND : SCE_O_TRUNC), 0666);
	if (file < 0) return;
	sceIoWrite(file, text, SceSize(length));
	sceIoClose(file);
	started = true;
}

bool file_exists(const std::string& path) {
	SceIoStat stat;
	return sceIoGetstat(path.c_str(), &stat) >= 0;
}

// First existing candidate, or an empty string.
std::string find_file(std::initializer_list<const char*> names) {
	for (const char* name : names)
		if (file_exists(kData + name)) return kData + name;
	return "";
}

std::string require_file(std::initializer_list<const char*> names) {
	std::string path = find_file(names);
	if (!path.empty()) {
		log_line("DATA %s", path.c_str());
		return path;
	}
	throw std::runtime_error(std::string("Missing file: ") + *names.begin()
		+ "\nCopy it to " + kData);
}

// Time spent mixing, for the log.
std::atomic<unsigned> mix_calls{0}, mix_us{0}, mix_worst_us{0};
std::atomic<int> audio_cores{0};  // the mixer's cores when SDL started it
std::atomic<vita_music::Player*> g_music{nullptr};  // null without its thread

// The music for a screen: the same request as the one playing goes on.
void music_play(const std::vector<std::string>& tracks, bool expansion, bool repeat) {
	if (vita_music::Player* music = g_music.load()) music->play(tracks, expansion, repeat);
}

// Mixed by short blocks: the mixer holds the lock that starting a sound needs.
void SDLCALL audio_callback(void*, Uint8* stream, int bytes) {
	if (!audio_cores) {
		// Started from the game's thread, it may share its core (the first): give it the
		// two cores of the helpers instead, which wait most of the time.
		const SceUID self = sceKernelGetThreadId();
		audio_cores = std::max(1, sceKernelGetThreadCpuAffinityMask(self));
		sceKernelChangeThreadCpuAffinityMask(self, SCE_KERNEL_CPU_MASK_USER_1 | SCE_KERNEL_CPU_MASK_USER_2);
	}
	const Uint64 begin = SDL_GetPerformanceCounter();
	int16_t* out = reinterpret_cast<int16_t*>(stream);
	vita_music::Player* music = g_music.load();
	for (int left = bytes / 4; left > 0; left -= kMixBlock, out += kMixBlock * 2) {
		naudio::mix(out, std::min(left, kMixBlock), kAudioRate);
		if (music) music->mix(out, std::min(left, kMixBlock), kAudioRate, naudio::music);
	}
	const unsigned us = unsigned((SDL_GetPerformanceCounter() - begin) * 1000000 / SDL_GetPerformanceFrequency());
	++mix_calls;
	mix_us += us;
	if (us > mix_worst_us) mix_worst_us = us;
}

void open_data() {
	open_archive(0, require_file({"STARDAT.MPQ", "StarDat.mpq"}));
	open_archive(1, require_file({"BROODAT.MPQ", "BrooDat.mpq"}));
	open_archive(2, require_file({"patch_rt.mpq", "Patch_rt.mpq", "PATCH_RT.MPQ"}));
}

// The campaign's files: campaign.mpq (vita/campaign_mpq.py, both CDs' missions), else the
// archive of the CD, its INSTALL.EXE (the MPQ is inside) or StarCraft.mpq / BroodWar.mpq.
std::string campaign_archive(bool expansion) {
	return expansion ? find_file({"campaign.mpq", "broodwar/INSTALL.EXE", "BroodWar.mpq", "BROODWAR.MPQ"})
		: find_file({"campaign.mpq", "starcraft/INSTALL.EXE", "StarCraft.mpq", "STARCRAFT.MPQ"});
}

// The music's archives: music.mpq (vita/music_mpq.py), else the CDs' (campaign.mpq has none).
vita_music::Archives music_archives() {
	return {find_file({"music.mpq", "MUSIC.MPQ"}), find_file({"starcraft/INSTALL.EXE", "StarCraft.mpq", "STARCRAFT.MPQ"}),
		find_file({"broodwar/INSTALL.EXE", "BroodWar.mpq", "BROODWAR.MPQ"})};
}

void check_framebuffer() {
	if (openbw_framebuffer_width() != kWidth || openbw_framebuffer_height() != kHeight)
		throw std::runtime_error("Unexpected framebuffer size");
	g_ui->host_reads_indexed = true;  // show_frame() converts the canvas itself
}

// The language of the host's screens: the player's choice (settings.txt), else the
// console's own language when the host speaks it, else English.
// settings.txt: key=value lines, the language (once chosen) and the menus' choices
// (StarCraft or Brood War, the custom game's settings, slots, folder and last map).
const std::string kSettings = kData + "settings.txt";
bool g_language_chosen = false;

std::vector<std::pair<std::string, std::string>> read_settings() {
	std::vector<std::pair<std::string, std::string>> out;
	if (FILE* f = fopen(kSettings.c_str(), "r")) {
		char line[1024] = {};
		while (fgets(line, sizeof(line), f)) {
			std::string text = line;
			while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
			const size_t equal = text.find('=');
			if (equal != std::string::npos) out.push_back({text.substr(0, equal), text.substr(equal + 1)});
		}
		fclose(f);
	}
	return out;
}

void read_options(vita_campaign::Menu::Options& o) {
	using Menu = vita_campaign::Menu;
	int opponents = -1, computer_race = Menu::kRandom;  // the settings of before the custom game's slots
	bool slots = false;
	for (const auto& setting : read_settings()) {
		const int n = atoi(setting.second.c_str());
		auto set = [&](const char* key, int& value, int low, int high) {
			if (setting.first == key) value = std::max(low, std::min(high, n));
		};
		set("expansion", o.expansion, 0, 1);
		set("race", o.race, 0, 3);
		set("level", o.level, 0, 2);
		set("game_type", o.game_type, 0, Menu::kTeamGame);
		set("map_filter", o.map_filter, 0, 8);
		set("scenario_race", o.scenario_race, 0, 3);
		set("opponents", opponents, 1, 7);
		set("computer_race", computer_race, 0, 3);
		if (setting.first == "computers") {
			slots = true;
			const char* p = setting.second.c_str();
			for (int k = 0; k != Menu::kComputers && *p; ++k) {
				char* end = nullptr;
				o.computers[k] = std::max(Menu::kClosed, std::min(Menu::kRandom, int(strtol(p, &end, 10))));
				p = end && end != p ? end : p + 1;
				if (*p == ',') ++p;
			}
		}
		if (setting.first == "teams")  // "12121212"
			for (size_t k = 0; k <= size_t(Menu::kComputers) && k < setting.second.size(); ++k)
				o.teams[k] = std::max(1, std::min(vita_net::Lobby::kMaxTeams, setting.second[k] - '0'));
		if (setting.first == "map" || (setting.first == "melee_map" && o.map.empty())) o.map = setting.second;
	}
	if (!slots && opponents > 0)
		for (int k = 0; k != Menu::kComputers; ++k) o.computers[k] = k < opponents ? computer_race : Menu::kClosed;
}

void write_settings(const vita_campaign::Menu::Options& o) {
	const std::string temporary = kSettings + ".new";
	if (FILE* f = fopen(temporary.c_str(), "w")) {
		if (g_language_chosen) fprintf(f, "language=%s\n", vita_text::kCodes[vita_text::language()]);
		fprintf(f, "expansion=%d\nrace=%d\nlevel=%d\ngame_type=%d\nscenario_race=%d\ncomputers=", o.expansion, o.race, o.level, o.game_type,
			o.scenario_race);
		for (int k = 0; k != vita_campaign::Menu::kComputers; ++k) fprintf(f, "%s%d", k ? "," : "", o.computers[k]);
		fprintf(f, "\nteams=");
		for (int team : o.teams) fprintf(f, "%d", team);
		fprintf(f, "\nmap_filter=%d\nmap=%s\n", o.map_filter, o.map.c_str());
		fclose(f);
		remove(kSettings.c_str());
		rename(temporary.c_str(), kSettings.c_str());
	}
}

void choose_language() {
	for (const auto& setting : read_settings())
		if (setting.first == "language") {
			const int chosen = vita_text::language_from_code(setting.second);
			if (chosen >= 0) {
				vita_text::language() = chosen;
				g_language_chosen = true;
				log_line("LANGUAGE %s (chosen)", vita_text::kCodes[chosen]);
				return;
			}
		}
	SceAppUtilInitParam init = {};
	SceAppUtilBootParam boot = {};
	sceAppUtilInit(&init, &boot);  // may say it is already done
	int system = SCE_SYSTEM_PARAM_LANG_ENGLISH_US;
	sceAppUtilSystemParamGetInt(SCE_SYSTEM_PARAM_ID_LANG, &system);
	vita_text::language() = system == SCE_SYSTEM_PARAM_LANG_FRENCH ? vita_text::kFrench
		: system == SCE_SYSTEM_PARAM_LANG_GERMAN ? vita_text::kGerman
		: system == SCE_SYSTEM_PARAM_LANG_SPANISH ? vita_text::kSpanish : vita_text::kEnglish;
	log_line("LANGUAGE %s (console %d)", vita_text::kCodes[vita_text::language()], system);
}

// The keyboard's texts are UTF-16; the host's, Windows-1252 (its first 256 code points are
// Latin-1's, the letters that matter here).
static void utf16_of(const std::string& cp1252, uint16_t* out, size_t size) {
	size_t n = 0;
	for (unsigned char c : cp1252)
		if (n + 1 < size) out[n++] = c;
	out[n] = 0;
}

static std::string utf8_of(const uint16_t* s) {
	std::string out;
	for (; *s; ++s) {
		uint32_t c = *s;
		if (c >= 0xD800 && c < 0xDC00 && s[1] >= 0xDC00 && s[1] < 0xE000) c = 0x10000 + ((c - 0xD800) << 10) + (*++s - 0xDC00);
		if (c < 0x80) out += char(c);
		else if (c < 0x800) out += char(0xC0 | c >> 6), out += char(0x80 | (c & 63));
		else if (c < 0x10000) out += char(0xE0 | c >> 12), out += char(0x80 | (c >> 6 & 63)), out += char(0x80 | (c & 63));
		else out += char(0xF0 | c >> 18), out += char(0x80 | (c >> 12 & 63)), out += char(0x80 | (c >> 6 & 63)), out += char(0x80 | (c & 63));
	}
	return out;
}

// The console's user name, for the other players of a network game.
static std::string console_name() {
	SceAppUtilInitParam init = {};
	SceAppUtilBootParam boot = {};
	sceAppUtilInit(&init, &boot);  // may say it is already done
	char name[SCE_SYSTEM_PARAM_USERNAME_MAXSIZE] = {};
	if (sceAppUtilSystemParamGetString(SCE_SYSTEM_PARAM_ID_USERNAME, reinterpret_cast<SceChar8*>(name), sizeof name) < 0 || !name[0]) return "Vita";
	return vita_text::cp1252(name).substr(0, 24);
}


// The local time as YYYYMMDDhhmm, for the saved games.
int64_t local_stamp() {
	SceDateTime t = {};
	if (sceRtcGetCurrentClockLocalTime(&t) < 0) return 0;
	return ((((int64_t(t.year) * 100 + t.month) * 100 + t.day) * 100 + t.hour) * 100) + t.minute;
}

// A map's scenario.chk, read in a slot of its own (a game may hold slot 3); empty when
// the map cannot be read.
constexpr int kMapSlot = 10;

std::vector<uint8_t> read_map(const std::string& path) {
	std::vector<uint8_t> chk;
	try {
		open_archive(kMapSlot, path);
		const auto data = read_asset(kMapSlot, "staredit\\scenario.chk");
		chk.assign(data.begin(), data.end());
	} catch (const std::exception& error) {
		log_line("MAP %s: %s", path.c_str(), error.what());
	}
	return chk;
}

vita_maps::MapInfo map_info(const std::string& path) {
	const std::vector<uint8_t> chk = read_map(path);
	open_archive(kMapSlot, "");
	vita_maps::MapInfo info = vita_maps::parse_chk(chk.data(), chk.size());
	info.path = path;
	const size_t slash = path.find_last_of("/:");
	if (info.name.empty()) info.name = path.substr(slash == std::string::npos ? 0 : slash + 1);
	return info;
}

// The old quick match's map (saved games before the map lists): the player's, else Weave.
std::string quick_match_map() {
	std::string map = find_file({"map.scx", "map.scm"});
	return map.empty() ? "app0:map.scx" : map;
}

void start_quick_match(const std::string& map) {
	log_line("MAP %s", map.c_str());
	close_game();
	open_archive(3, map);
	// Terran human in slot 0 against a Terran computer in slot 1.
	openbw_init_race_ai(kWidth, kHeight, 1, custom_bot_slot, custom_ai_race);
	check_framebuffer();
}

void start_mission(const vita_campaign::Mission& mission) {
	const std::string archive = campaign_archive(mission.expansion);
	if (archive.empty()) throw std::runtime_error("Missing INSTALL.EXE of the CD");
	log_line("MISSION %d %s from %s", mission.code, mission.title, archive.c_str());
	close_game();
	open_archive(3, archive);
	openbw_init_campaign(kWidth, kHeight, mission.code);
	check_framebuffer();
}

// The missions' titles in the language of the CDs' archives, read from their maps when the
// archives change (once, normally), kept in titles.txt. A slot of its own: a game may still hold
// slot 3.
void read_titles(const std::string (&found)[2]) {
	constexpr int kTitleSlot = 9;
	const Uint32 start = SDL_GetTicks();
	std::string keys[2];
	for (int e = 0; e != 2; ++e) {
		struct stat st;
		keys[e] = found[e].empty() ? "-" : found[e] + "\t" + std::to_string(stat(found[e].c_str(), &st) == 0 ? (unsigned long long)st.st_size : 0ull);
	}
	static bool cached = false;
	if (!cached && vita_campaign::titles().load(kData + "titles.txt", found, keys)) {
		cached = true;
		log_line("TITLES %u from titles.txt in %u ms", unsigned(vita_campaign::titles().count()), unsigned(SDL_GetTicks() - start));
		return;
	}
	cached = true;
	std::string opened;
	const bool read = vita_campaign::titles().refresh(found, [&](const vita_campaign::Mission& m) {
		std::vector<uint8_t> chk;
		try {
			if (found[m.expansion] != opened) {
				open_archive(kTitleSlot, found[m.expansion]);
				opened = found[m.expansion];
			}
			const auto data = read_asset(kTitleSlot, std::string(m.prefix) + "staredit/scenario.chk");
			chk.assign(data.begin(), data.end());
		} catch (const std::exception& error) {
			log_line("TITLES %d: %s", m.code, error.what());
		}
		return chk;
	});
	if (!read) return;
	open_archive(kTitleSlot, "");
	vita_campaign::titles().save(kData + "titles.txt", keys);
	log_line("TITLES %u from the maps in %u ms", unsigned(vita_campaign::titles().count()), unsigned(SDL_GetTicks() - start));
}

// Timings summed over a period.
struct Stats {
	Uint32 since = SDL_GetTicks();
	double step = 0, worst_step = 0, draw = 0, worst_draw = 0, upload = 0, present = 0;
	int steps = 0, frames = 0;
	Uint32 dropped = 0;  // game time given up because the CPU could not follow

	void add_step(double took) {
		step += took;
		worst_step = std::max(worst_step, took);
		++steps;
	}

	void add_frame(double draw_ms, double upload_ms, double present_ms) {
		draw += draw_ms;
		worst_draw = std::max(worst_draw, draw_ms);
		upload += upload_ms;
		present += present_ms;
		++frames;
	}

	// For the step 6 go/no-go decision, every 5 s.
	void log() {
		const Uint32 now = SDL_GetTicks();
		if (now - since < 5000) return;
		const struct mallinfo heap = mallinfo();
		const int f = std::max(1, frames);
		const auto pass = [&](int p) { return vita_fast::pass_time[p] * 1000.0 / SDL_GetPerformanceFrequency() / f; };
		log_line("PERF frame=%d fps=%.1f steps=%.1f/s step=%.2f worst=%.2f draw=%.2f worst=%.2f (tiles=%.2f sprites=%.2f fog=%.2f overlays=%.2f minimap=%.2f hud=%.2f) upload=%.2f present=%.2f ms units=%d bullets=%d heap=%uKB",
			openbw_frame(), frames * 1000.0 / (now - since), steps * 1000.0 / (now - since),
			steps ? step / steps : 0.0, worst_step, draw / f, worst_draw,
			pass(vita_fast::kPassTiles), pass(vita_fast::kPassSprites), pass(vita_fast::kPassFog),
			pass(vita_fast::kPassOverlays), pass(vita_fast::kPassMinimap), pass(vita_fast::kPassHud),
			upload / f, present / f, vita_battle::units(), vita_battle::bullets(), unsigned(heap.uordblks) / 1024);
		const unsigned calls = std::max(1u, mix_calls.exchange(0));
		int voices = 0;
		{
			std::lock_guard<std::mutex> lock(naudio::mutex);
			for (auto& voice : naudio::voices) voices += bool(voice.clip);
		}
		log_line("SOUND calls=%u mix=%.2f worst=%.2f ms voices=%d clips=%u", calls, mix_us.exchange(0) / 1000.0 / calls,
			mix_worst_us.exchange(0) / 1000.0, voices, unsigned(naudio::clips.size()));
		// Per game step: units includes path (the short paths around other units).
		const int s = std::max(1, steps);
		const auto sim = [&](int p) { return vita_fast::pass_time[p] * 1000.0 / SDL_GetPerformanceFrequency() / s; };
		// bands, per frame: the time of every band of sprites added up, and what three cores need.
		if (vita_fast::time_steps) log_line("SIM units=%.2f path=%.2f bullets=%.2f thingies=%.2f triggers=%.2f ms bands work=%.2f span=%.2f ms async=%d audio_cores=%x",
			sim(vita_fast::kSimUnits), sim(vita_fast::kSimShortPath), sim(vita_fast::kSimBullets),
			sim(vita_fast::kSimThingies), sim(vita_fast::kSimTriggers),
			pass(vita_fast::kBandWork), pass(vita_fast::kBandSpan), int(vita_fast::async_upload), audio_cores.load());
		std::fill(std::begin(vita_fast::pass_time), std::end(vita_fast::pass_time), 0);
#ifdef VITA_WORST_CASE
		// The upload overlapped with the steps or waited for at once, 15 s each: both in the same log.
		if (++windows % 3 == 0) vita_fast::async_upload = !vita_fast::async_upload;
#endif
		const int kept = windows;
		*this = Stats();
		windows = kept;
	}
	int windows = 0;
};

// A card of panels.h on the GPU: its texture is filled again when the card changes.
struct CardTexture {
	SDL_Texture* texture = nullptr;
	int width = 0, height = 0, revision = 0;

	CardTexture() = default;
	CardTexture(const CardTexture&) = delete;
	CardTexture& operator=(const CardTexture&) = delete;
	~CardTexture() { if (texture) SDL_DestroyTexture(texture); }

	void draw(SDL_Renderer* renderer, const vita_panels::Card& card) {
		if (card.w <= 0 || card.h <= 0) return;
		if (!texture || card.w > width || card.h > height) {
			if (texture) SDL_DestroyTexture(texture);
			width = std::max(width, (card.w + 63) & ~63);
			height = std::max(height, (card.h + 15) & ~15);
			texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, width, height);
			if (!texture) throw std::runtime_error(SDL_GetError());
			SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
			SDL_SetTextureScaleMode(texture, SDL_ScaleModeNearest);
			revision = 0;
		}
		const SDL_Rect from = {0, 0, card.w, card.h}, to = {card.x, card.y, card.w, card.h};
		if (revision != card.revision) {
			SDL_UpdateTexture(texture, &from, card.pixels.data(), card.w * 4);
			revision = card.revision;
		}
		SDL_RenderCopy(renderer, texture, &from, &to);
	}
};

// Everything drawn above the game picture.
struct Overlay {
	// What the end of a game, of a replay or of the network's connection asks.
	enum Answer { kNothing, kMain, kOther };

	SDL_Renderer* renderer;
	std::unique_ptr<vita_panels::Panels> panels;  // once the menu has read its fonts
	vita_panels::Pause pause;
	vita_panels::Pause::Game game;  // what the pause offers
	vita_panels::Card end;          // the panel of an end; its zones answer to the fingers
	bool ended = false;             // it is shown
	Stats stats;
	std::string replay_status;      // a replay's line at the top: time, speed, view

	explicit Overlay(SDL_Renderer* r) : renderer(r) { SDL_SetRenderDrawBlendMode(renderer, SDL_BLENDMODE_BLEND); }

	void notify(const std::string& text, Uint32 ms) {
		notice = text;
		notice_until = SDL_GetTicks() + ms;
	}

	// An end: its title, a line under it, the choice of CROSS and that of CIRCLE if there is one.
	void ask(const std::string& title, const std::string& text, const std::string& main, const std::string& other = "") {
		std::vector<vita_panels::Choice> list;
		if (!other.empty()) list.push_back({other, kOther, vita_campaign::kCircleSign});
		list.push_back({main, kMain, vita_campaign::kCrossSign});
		panels->choices(end, title, "", text, list, int(list.size()) - 1, true);
		ended = true;
	}

	void show(const vita_controls::Controls& controls) {
		measure();
		if (g_ui->is_drag_selecting && (std::abs(g_ui->drag_select_to_x - g_ui->drag_select_from_x) > 4
				|| std::abs(g_ui->drag_select_to_y - g_ui->drag_select_from_y) > 4)) {
			const int x0 = g_ui->drag_select_from_x, y0 = g_ui->drag_select_from_y, x1 = g_ui->drag_select_to_x, y1 = g_ui->drag_select_to_y;
			const SDL_Rect rect = {std::min(x0, x1), std::min(y0, y1), std::abs(x1 - x0) + 1, std::abs(y1 - y0) + 1};
			SDL_SetRenderDrawColor(renderer, 24, 252, 16, 255);  // the original's
			SDL_RenderDrawRect(renderer, &rect);
		}
		if (controls.paused) {
			SDL_SetRenderDrawColor(renderer, 0, 0, 0, 120);
			SDL_RenderFillRect(renderer, nullptr);
		}
		if (controls.counter && measured) {
			panels->counter(counter_card, sample);
			counter_texture.draw(renderer, counter_card);
		}
		if (!replay_status.empty()) {
			panels->line(status_card, replay_status, 8, 2, 330);
			status_texture.draw(renderer, status_card);
		}
		if (controls.paused) {
			pause.draw(*panels, game);
			pause_texture.draw(renderer, pause.card);
		} else if (ended) end_texture.draw(renderer, end);
		if (SDL_GetTicks() < notice_until) {
			// Under the pause's panel, or at the top.
			panels->line(notice_card, notice, controls.paused ? kHeight - 48 : 48);
			notice_texture.draw(renderer, notice_card);
		}
	}

	// Over a loading's picture.
	void caption(const std::string& what, const std::string& name) {
		panels->caption(caption_card, what, name);
		caption_texture.draw(renderer, caption_card);
	}

private:
	vita_panels::Sample sample;
	bool measured = false;
	std::string notice;
	Uint32 notice_until = 0;
	vita_panels::Card counter_card, status_card, notice_card, caption_card;
	CardTexture counter_texture, status_texture, notice_texture, caption_texture, pause_texture, end_texture;

	void measure() {
		const Uint32 elapsed = SDL_GetTicks() - stats.since;
		if (elapsed < 1000) return;
		const double f = std::max(1, stats.frames);
		sample.fps = stats.frames * 1000.0 / elapsed;
		sample.speed = 100.0 * (elapsed - std::min(elapsed, stats.dropped)) / elapsed;
		sample.draw = stats.draw / f;
		sample.upload = stats.upload / f;
		sample.units = vita_battle::units();
		measured = true;
		stats = Stats();
	}
};

// The GPU texture behind an SDL texture, or null. SDL offers no paletted textures, so this
// looks into its structures; anything unexpected is refused.
SceGxmTexture* gxm_texture(SDL_Texture* texture) {
	int marker = 0;
	SDL_SetTextureUserData(texture, &marker);
	const bool known = reinterpret_cast<void**>(texture)[21] == &marker;  // the field after driverdata
	SDL_SetTextureUserData(texture, nullptr);
	void** driver = known ? static_cast<void**>(reinterpret_cast<void**>(texture)[20]) : nullptr;
	SceGxmTexture* gxm = driver ? static_cast<SceGxmTexture*>(driver[0]) : nullptr;
	void* pixels = nullptr;
	int pitch = 0;
	if (!gxm || SDL_LockTexture(texture, nullptr, &pixels, &pitch) < 0) return nullptr;
	SDL_UnlockTexture(texture);
	const bool expected = sceGxmTextureGetData(gxm) == pixels && pitch == kWidth * 4
		&& sceGxmTextureGetFormat(gxm) == SCE_GXM_TEXTURE_FORMAT_A8B8G8R8
		&& sceGxmTextureGetWidth(gxm) == kWidth && sceGxmTextureGetHeight(gxm) == kHeight;
	return expected ? gxm : nullptr;
}

// Three textures in turn, so the CPU never writes the one the GPU is showing.
struct Screen {
	std::array<SDL_Texture*, 3> textures{};
	std::array<uint8_t*, 3> indexed{};  // pixels of the paletted textures
	size_t current = 0;
	std::array<uint32_t*, 3> palettes{};  // the paletted textures' palettes, after their pixels
	std::array<int, 3> palette_version{};
	uint32_t palette[256] = {};
	int version = 1;  // of `palette`; each texture takes it when it is filled
	bool paletted = true;

	explicit Screen(SDL_Renderer* renderer) {
		for (size_t i = 0; i != textures.size(); ++i) {
			textures[i] = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888,
				SDL_TEXTUREACCESS_STREAMING, kWidth, kHeight);
			if (!textures[i]) throw std::runtime_error(SDL_GetError());
		}
		for (size_t i = 0; i != textures.size() && paletted; ++i) paletted = use_palette(i);
		// Never a mix: start again from plain textures.
		if (!paletted) for (auto& texture : textures) {
			SDL_DestroyTexture(texture);
			texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888,
				SDL_TEXTUREACCESS_STREAMING, kWidth, kHeight);
			if (!texture) throw std::runtime_error(SDL_GetError());
		}
		log_line("UPLOAD %s", paletted ? "palette" : "rgba");
	}
	~Screen() {
		try { vita_fast::join(); } catch (...) {}  // no texture freed under a copy
		for (auto* texture : textures) if (texture) SDL_DestroyTexture(texture);
	}

	// One byte per pixel instead of four: the GPU looks the colours up. The palette goes
	// in the memory this frees, after the pixels.
	bool use_palette(size_t i) {
		SceGxmTexture* gxm = gxm_texture(textures[i]);
		if (!gxm) return false;
		auto* pixels = static_cast<uint8_t*>(sceGxmTextureGetData(gxm));
		const uintptr_t after = (reinterpret_cast<uintptr_t>(pixels) + kWidth * kHeight + 63) & ~uintptr_t(63);
		memset(pixels, 0, kWidth * kHeight);
		memcpy(reinterpret_cast<void*>(after), palette, sizeof(palette));
		palettes[i] = reinterpret_cast<uint32_t*>(after);
		const SceGxmTexture saved = *gxm;
		if (sceGxmTextureInitLinear(gxm, pixels, SCE_GXM_TEXTURE_FORMAT_P8_ABGR, kWidth, kHeight, 0) < 0
			|| sceGxmTextureSetPalette(gxm, reinterpret_cast<void*>(after)) < 0) {
			*gxm = saved;
			return false;
		}
		sceGxmTextureSetMinFilter(gxm, SCE_GXM_TEXTURE_FILTER_POINT);
		sceGxmTextureSetMagFilter(gxm, SCE_GXM_TEXTURE_FILTER_POINT);
		indexed[i] = pixels;
		return true;
	}

	// Copies the canvas to the next texture; take() gives it. The paletted copy goes on
	// the two other cores while this one runs the next game steps (async_upload), so the
	// frame is shown after them: up to one batch of steps later.
	vita_fast::IndexedUpload copy;
	SDL_Texture* filled = nullptr;

	// The colours of the next frames: a tileset's WPE, or a menu's palette in that form.
	void set_palette(const uint8_t* wpe) {
		vita_fast::join();  // no copy reads the old one
		vita_fast::build_palette(palette, wpe);
		++version;
	}

	// The game's canvas.
	void fill() {
		auto& canvas = *g_ui->indexed_surface;
		if (canvas.w != kWidth || canvas.h != kHeight) throw std::runtime_error("Unexpected canvas size");
		const auto* source = static_cast<const uint8_t*>(canvas.lock());
		canvas.unlock();
		fill(source, size_t(canvas.pitch));
	}

	void fill(const uint8_t* source, size_t source_pitch) {
		SDL_Texture* texture = textures[current = (current + 1) % textures.size()];
		filled = texture;
		if (paletted) {
			if (palette_version[current] != version) {  // this texture is not on screen
				memcpy(palettes[current], palette, sizeof(palette));
				palette_version[current] = version;
			}
			copy.start(indexed[current], kWidth, source, source_pitch, kWidth, kHeight);
			if (!vita_fast::async_upload) vita_fast::join();
			return;
		}
		void* pixels = nullptr;
		int pitch = 0;
		if (SDL_LockTexture(texture, nullptr, &pixels, &pitch) < 0) throw std::runtime_error(SDL_GetError());
		vita_fast::expand(static_cast<uint32_t*>(pixels), size_t(pitch) / 4,
			source, source_pitch, kWidth, kHeight, palette);
		SDL_UnlockTexture(texture);
	}

	// The last texture filled, once its copy is over; null if none since the last call.
	SDL_Texture* take() {
		vita_fast::join();
		SDL_Texture* texture = filled;
		filled = nullptr;
		return texture;
	}
};

vita_controls::Pad read_pad(SDL_GameController* pad) {
	using namespace vita_controls;
	Pad out;
	if (!pad) return out;
	const auto axis = [&](SDL_GameControllerAxis which) { return SDL_GameControllerGetAxis(pad, which) / 32767.f; };
	out.lx = axis(SDL_CONTROLLER_AXIS_LEFTX);
	out.ly = axis(SDL_CONTROLLER_AXIS_LEFTY);
	out.rx = axis(SDL_CONTROLLER_AXIS_RIGHTX);
	out.ry = axis(SDL_CONTROLLER_AXIS_RIGHTY);
	static const struct { SDL_GameControllerButton from; Button to; } buttons[] = {
		{SDL_CONTROLLER_BUTTON_A, kCross}, {SDL_CONTROLLER_BUTTON_B, kCircle},
		{SDL_CONTROLLER_BUTTON_X, kSquare}, {SDL_CONTROLLER_BUTTON_Y, kTriangle},
		{SDL_CONTROLLER_BUTTON_LEFTSHOULDER, kL}, {SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, kR},
		{SDL_CONTROLLER_BUTTON_DPAD_UP, kUp}, {SDL_CONTROLLER_BUTTON_DPAD_RIGHT, kRight},
		{SDL_CONTROLLER_BUTTON_DPAD_DOWN, kDown}, {SDL_CONTROLLER_BUTTON_DPAD_LEFT, kLeft},
		{SDL_CONTROLLER_BUTTON_START, kStart}, {SDL_CONTROLLER_BUTTON_BACK, kSelect}};
	for (auto& button : buttons) if (SDL_GameControllerGetButton(pad, button.from)) out.held |= button.to;
	if (axis(SDL_CONTROLLER_AXIS_TRIGGERLEFT) > .5f) out.held |= kL;
	if (axis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT) > .5f) out.held |= kR;
	return out;
}

// How a game ended for the host.
enum class End { kQuit, kMenu, kNext, kRetry };

// The pad and the front touch screen for the menu and the briefing.
struct Input {
	unsigned held = 0, pressed = 0;
	std::vector<std::pair<int, int>> taps;  // fingers lifted this frame
	bool quit = false;

	void read(SDL_GameController* pad) {
		taps.clear();
		SDL_Event event;
		while (SDL_PollEvent(&event)) {
			if (event.type == SDL_QUIT) quit = true;
			if (event.type == SDL_FINGERUP && event.tfinger.touchId == SDL_GetTouchDevice(0))
				taps.emplace_back(std::max(0, std::min(kWidth - 1, int(event.tfinger.x * kWidth))),
					std::max(0, std::min(kHeight - 1, int(event.tfinger.y * kHeight))));
		}
		const unsigned now = read_pad(pad).held;
		pressed = now & ~held;
		held = now;
		if (held & vita_controls::kSelect && pressed & vita_controls::kStart) quit = true;
	}
};

class App {
	SDL_Renderer* renderer;
	SDL_GameController* pad;
	Screen screen;
	Overlay overlay;
	vita_campaign::Progress progress{kData + "campaign.txt"};
	vita_campaign::Menu menu;
	std::vector<uint8_t> page = std::vector<uint8_t>(size_t(kWidth) * kHeight);  // the menu's and briefing's canvas
	Input input;
	bool archives[2] = {};  // the CDs' archives, looked for when the menu opens
	vita_campaign::Saves saves{kData + "saves/"};
	const std::string replay_folder = kData + "replays/";
	// The local multiplayer: the games heard, the game joined or hosted, its lockstep.
	vita_net::Finder finder;
	vita_net::Session net;
	vita_net::Session* network = nullptr;  // the game being played is this one
	vita_net::Lockstep lockstep;
	int dismiss_seat = -1;  // the player the host may send away, and when it was first asked
	Uint32 dismiss_at = 0;
	vita_maps::MapInfo lobby_info;  // the lobby's map: the host's file, or the one received
	std::string player_name = "Vita";
	Uint32 net_checked = 0;
	// What a save of the game being played needs to start it again.
	struct Current {
		int mission = 0;  // 0: the quick match or a scenario
		std::string title, map;
		std::string setup;     // vita_custom: "skirmish ..." or "scenario ..."; empty for the old quick match
		bool expansion = true; // Brood War's music
	} current;
	// The maps of the quick match and the scenarios: maps/ (cached in maps.txt), then Weave
	// and the old map.scx.
	vita_maps::Catalog catalog;
	std::vector<vita_maps::MapInfo> packaged;
	bool maps_read = false;
	vita_maps::MapInfo scenario_map;  // the scenario being played

	void read_maps() {
		const Uint32 start = SDL_GetTicks();
		if (!maps_read) loading(vita_text::tr("Reading the maps"));
		catalog.scan(kData + "maps/", kData + "maps.txt", read_map);
		open_archive(kMapSlot, "");
		packaged.clear();
		for (const std::string& path : {std::string("app0:map.scx"), find_file({"map.scx", "map.scm"})}) {
			if (path.empty()) continue;
			vita_maps::MapInfo info = map_info(path);
			info.folder = "";
			if (info.melee()) packaged.push_back(info);
		}
		menu.melee.clear();
		for (const auto& m : packaged) menu.melee.push_back(&m);
		for (const auto* m : catalog.melee()) menu.melee.push_back(m);
		menu.scenarios = catalog.scenarios();
		menu.own_maps = !catalog.maps.empty();
		menu.lists_changed();
		log_line("MAPS %u files, %u melee, %u scenarios, %d read, %u ms", unsigned(catalog.maps.size()), unsigned(menu.melee.size()),
			unsigned(menu.scenarios.size()), catalog.read_count, unsigned(SDL_GetTicks() - start));
		maps_read = true;
	}

	// The scenario a won one names next (Set Next Scenario), in its folder.
	const vita_maps::MapInfo* next_scenario(const vita_maps::MapInfo& map, const std::string& next) const {
		const std::string base = next.substr(next.find_last_of('/') + 1);
		if (base.empty()) return nullptr;
		for (const auto* m : catalog.scenarios()) {
			const std::string file = vita_maps::lower(m->path.substr(m->path.find_last_of('/') + 1));
			if (m->folder == map.folder && m->path != map.path && (file == base || file.substr(0, file.size() - 4) == base)) return m;
		}
		return nullptr;
	}

	// A game left from its pause leaves the mixer paused.
	static void resume_audio() {
		std::lock_guard<std::mutex> lock(naudio::mutex);
		naudio::paused = false;
	}

	vita_art::Canvas page_canvas() { return vita_art::Canvas{page.data(), kWidth, kWidth, kHeight}; }

	// `picture`: the menu's, drawn over the page in its own colours.
	void present_page(const vita_campaign::Menu::Shown* picture = nullptr) {
		screen.fill(page.data(), kWidth);
		if (SDL_Texture* texture = screen.take()) {
			SDL_RenderCopy(renderer, texture, nullptr, nullptr);
			if (picture && picture->visible) draw_picture(*picture);
			SDL_RenderPresent(renderer);
		}
	}

	SDL_Texture* picture_texture = nullptr;
	int picture_revision = 0;

	void draw_picture(const vita_campaign::Menu::Shown& p) {
		if (picture_revision != p.revision) {
			picture_revision = p.revision;
			if (picture_texture) SDL_DestroyTexture(picture_texture);
			picture_texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, p.w, p.h);
			if (picture_texture) SDL_UpdateTexture(picture_texture, nullptr, p.pixels.data(), p.w * 4);
			else log_line("ERROR picture %dx%d: %s", p.w, p.h, SDL_GetError());
		}
		const SDL_Rect where = {p.x, p.y, p.w, p.h};
		if (picture_texture) SDL_RenderCopy(renderer, picture_texture, nullptr, &where);
	}

	vita_maps::PicturePainter painter;

	bool read_picture(const std::string& path, vita_maps::Picture& out) {
		const Uint32 start = SDL_GetTicks();
		const std::vector<uint8_t> chk = read_map(path);
		open_archive(kMapSlot, "");
		const bool drawn = painter.paint(chk, out);
		log_line("PICTURE %s %s, %u ms", path.substr(path.find_last_of("/:") + 1).c_str(), drawn ? "drawn" : "NOT DRAWN", unsigned(SDL_GetTicks() - start));
		return drawn;
	}

	// A loading screen: a picture of the game (wallpaper.h) under `what` and the name of
	// what loads. Black when the data lacks the picture.
	vita_wallpaper::Wallpaper wallpaper;

	void loading(const std::string& what, const std::string& picture = vita_wallpaper::kTitle, const std::string& name = "") {
		SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
		SDL_RenderClear(renderer);
		auto canvas = page_canvas();
		if (wallpaper.draw(canvas, picture)) {
			screen.set_palette(wallpaper.wpe);
			screen.fill(page.data(), kWidth);
			if (SDL_Texture* texture = screen.take()) SDL_RenderCopy(renderer, texture, nullptr, nullptr);
		}
		overlay.caption(what, name);
		SDL_RenderPresent(renderer);
	}

	// A race's picture, its victory or its defeat in turn.
	std::string race_picture(int race) { return vita_wallpaper::for_race(race, ++loads % 2 == 0); }
	int loads = 0;

	// The menu: a mission's code, kQuickMatch, kScenario, a saved game, or 0 to quit.
	int choose() {
		resume_audio();
		music_play(vita_music::title_tracks(), false, true);
		read_maps();
		const uint8_t* palette = menu.palette();
		screen.set_palette(palette);
		input.held = read_pad(pad).held;  // a button held from the game presses nothing here
		const std::string found[2] = {campaign_archive(false), campaign_archive(true)};
		archives[0] = !found[0].empty();
		archives[1] = !found[1].empty();
		read_titles(found);
		menu.saved = saves.list();
		menu.replays = vita_replays::list(replay_folder);
		while (true) {
			input.read(pad);
			if (input.quit) return 0;
			int chosen = menu.press(input.pressed);
			for (auto& tap : input.taps)
				if (!chosen) chosen = menu.tap(tap.first, tap.second);
			if (chosen == vita_campaign::Menu::kQuit) return 0;
			if (chosen == vita_campaign::Menu::kEditName) {
				edit_name();
				continue;
			}
			if (chosen) {
				menu.notice.clear();
				return chosen;
			}
			if (menu.palette() != palette) screen.set_palette(palette = menu.palette());  // the screens have two
			listen_for_games();
			auto canvas = page_canvas();
			menu.draw(canvas, SDL_GetTicks());
			present_page(&menu.shown);
		}
	}

	// The briefing of the mission just loaded: kNext to play it.
	End brief(vita_campaign::Story& story, const vita_campaign::Mission& mission) {
		return brief(story, vita_campaign::mission_title(mission), mission.race, mission.expansion, mission.code == 50);
	}

	End brief(vita_campaign::Story& story, const std::string& title, int race, bool expansion, bool tutorial) {
		vita_campaign::Briefing briefing;
		briefing.load(race, tutorial, kWidth, kHeight);
		screen.set_palette(briefing.palette());
		resume_audio();
		music_play(vita_music::ready_room(race), expansion, true);
		story.replay();
		input.held = read_pad(pad).held;
		Uint32 last = SDL_GetTicks();
		while (true) {
			input.read(pad);
			if (input.quit) return End::kQuit;
			const Uint32 now = SDL_GetTicks();
			story.tick(std::min<Uint32>(100, now - last));
			last = now;
			int action = vita_campaign::Briefing::kNothing;
			using namespace vita_controls;
			if (input.pressed & (kCross | kStart)) action = vita_campaign::Briefing::kStart;
			else if (input.pressed & kCircle) action = vita_campaign::Briefing::kCancel;
			else if (input.pressed & kTriangle) action = vita_campaign::Briefing::kReplay;
			for (auto& tap : input.taps)
				if (!action) action = briefing.hit(tap.first, tap.second);
			switch (action) {
			case vita_campaign::Briefing::kStart: return End::kNext;
			case vita_campaign::Briefing::kCancel: naudio::stop(vita_campaign::kVoiceChannel); return End::kMenu;
			case vita_campaign::Briefing::kReplay: story.replay(); break;
			case vita_campaign::Briefing::kSkip: naudio::stop(vita_campaign::kVoiceChannel); return End::kRetry;  // the tutorial is skipped
			}
			auto canvas = page_canvas();
			briefing.draw(canvas, story, title, now, false);
			present_page();
		}
	}

	// The game being played, in a slot.
	void save_game_to(int slot, const vita_campaign::Story* story) {
		vita_campaign::SavedGame game;
		game.info.mission = current.mission;
		game.info.race = int(g_ui->my_race);
		game.info.frame = value_query(8, 0);
		game.info.created = local_stamp();
		game.info.title = current.title;
		game.info.map = current.map;
		game.info.setup = current.setup;
		if (story) game.story = story->save();
		game.state = save_game();
		saves.write(slot, game);
		log_line("SAVE slot=%d mission=%d frame=%d bytes=%u", slot + 1, game.info.mission, game.info.frame, unsigned(game.state.size()));
	}

	// A game until it is left: `story` for a campaign mission, null for the quick match.
	// resumed: loaded from a save, which already set the story. replay: a replay played back
	// (native_replay): the same controls look around; the pause changes its speed and whose
	// sight is shown.
	End play(vita_campaign::Story* story, bool resumed = false, bool replay = false) {
		vita_controls::Controls controls(kWidth, kHeight);
		vita_hud::Hud hud(kWidth, kHeight);
		hud.load(int(g_ui->my_race));
		screen.set_palette(g_ui->tileset_img.wpe.data());
		const uint8_t ring_color = vita_art::nearest(g_ui->tileset_img.wpe.data(), 24, 252, 16), ring_shadow = vita_art::nearest(g_ui->tileset_img.wpe.data(), 0, 0, 0);
		if (story) {
			if (!resumed) story->enter_mission();
			hud.campaign_text = &story->message;
			hud.countdown = true;
		}
		controls.panel_covers = [&](int x, int y) { return hud.covers(x, y); };
		controls.panel_press = [&](int x, int y) { return hud.press(x, y); };
		controls.panel_slot = [&](int slot) { return hud.run_slot(slot); };
		controls.begin(read_pad(pad).held);  // CROSS still held from the briefing clicks nothing
		const double ms = 1000.0 / SDL_GetPerformanceFrequency();
		Stats stats;
		Uint32 last = SDL_GetTicks(), pending = 0;
		unsigned previous = read_pad(pad).held;
		bool was_paused = false;
		long long card_finger = -1;  // a finger down on a panel: it chooses there when it is lifted
		std::vector<std::pair<int, int>> taps;
		if (resumed) {  // the player looks before the game goes on
			controls.set_paused(true);
			overlay.notify(vita_text::tr("Game loaded."), 4000);
		}
		const int enemy = custom_bot_slot >= 0 ? custom_bot_slot : 1;
		// The race's three themes, then its victory or defeat once the game is decided.
		const int race = int(g_ui->my_race);
		const bool expansion = current.expansion;
		music_play(vita_music::battle(race), expansion, true);
		bool ending_played = false;
		overlay.ended = false;
		overlay.replay_status.clear();
		int speed = 1;  // a replay's: 1, 2, 4 or 8 times the game's
		const bool online = network != nullptr;
		overlay.game = {};
		overlay.game.campaign = story && current.mission != 0;
		overlay.game.online = online;
		overlay.game.replay = replay;
		Uint32 waiting_since = 0, net_report = last;
		size_t news_seen = online ? network->news.size() : 0;
#ifdef VITA_WORST_CASE
		vita_battle::Arena arena;  // the worst-case build keeps a test battle going by itself
		arena.first_at = last + 3000;
		vita_fast::time_steps = true;
#endif
		while (!controls.quit) {
			SDL_Event event;
			taps.clear();
			while (SDL_PollEvent(&event)) {
				if (event.type == SDL_QUIT) controls.quit = true;
				// Device 0 is the front panel; the rear one must not click.
				if ((event.type == SDL_FINGERDOWN || event.type == SDL_FINGERMOTION || event.type == SDL_FINGERUP)
					&& event.tfinger.touchId == SDL_GetTouchDevice(0)) {
					const int x = std::max(0, std::min(kWidth - 1, int(event.tfinger.x * kWidth)));
					const int y = std::max(0, std::min(kHeight - 1, int(event.tfinger.y * kHeight)));
					const vita_panels::Card* card = controls.paused ? &overlay.pause.card : overlay.ended ? &overlay.end : nullptr;
					if (event.type == SDL_FINGERDOWN && card && card->contains(x, y)) card_finger = event.tfinger.fingerId;
					else if (event.tfinger.fingerId == card_finger) {
						if (event.type != SDL_FINGERUP) continue;
						card_finger = -1;
						if (card) taps.emplace_back(x, y);
					} else if (event.type == SDL_FINGERDOWN) controls.finger_down(event.tfinger.fingerId, x, y, SDL_GetTicks());
					else if (event.type == SDL_FINGERMOTION) controls.finger_move(event.tfinger.fingerId, x, y);
					else controls.finger_up(event.tfinger.fingerId, x, y, SDL_GetTicks());
				}
			}
			Uint32 now = SDL_GetTicks();
			pending += (now - last) * (replay ? speed : 1);
			const vita_controls::Pad state = read_pad(pad);
			const unsigned pressed = state.held & ~previous;
			previous = state.held;
			controls.advance(state, now - last, now);
			// Left from the pause, or after the end.
			using namespace vita_controls;
			const int outcome = value_query(7, 0);
			if (outcome && !ending_played) {
				music_play(vita_music::ending(race, outcome == 1), expansion, false);
				ending_played = true;
			}
			if (online) {
				network->poll(now);
				for (; news_seen < network->news.size(); ++news_seen) {
					const std::string& n = network->news[news_seen];
					if (n.empty() || n[0] == '!') continue;
					overlay.notify(vita_text::tr(n[0] == '+' ? "%1 joined the game." : "%1 left the game.", {n.substr(1)}), 4000);
				}
			}
			// What an end asks: the connection lost, a replay over, a game won or lost.
			const bool cut_off = online && network->state == vita_net::Session::kEnded;
			const bool replay_over = replay && value_query(8, 0) >= native_replay::playing.frames;
			if (cut_off && controls.paused) controls.set_paused(false);  // nothing left to pause
			overlay.ended = false;
			if (cut_off) overlay.ask(vita_text::tr("Local Network"), vita_text::tr(network->error.c_str()), vita_text::tr("Menu"));
			else if (replay_over) overlay.ask(vita_text::tr("End of the replay"), "", vita_text::tr("Menu"));
			else if (outcome && !replay) {
				const std::string& title = vita_text::tr(outcome == 1 ? "Victory" : "Defeat");
				// A scenario won leads to the one its map names, if it is there.
				const bool goes_on = outcome != 1 || !story || current.mission != 0 || next_scenario(scenario_map, story->next) != nullptr;
				if (!story || !goes_on) overlay.ask(title, "", vita_text::tr("Menu"));
				else overlay.ask(title, "", vita_text::tr(outcome == 1 ? "Next mission" : "Retry"), vita_text::tr(current.mission ? "Missions" : "Menu"));
			}
			if (controls.paused) {
				if (!was_paused) overlay.pause.open();
				overlay.game.can_save = !outcome && !online && !replay;
				overlay.game.speed = speed;
				if (replay) overlay.game.sight = replay_sight();
				if (story) overlay.game.objectives = story->objectives;
				using vita_panels::Pause;
				int action = state.held & kSelect ? int(Pause::kNone) : overlay.pause.press(pressed, overlay.game);
				for (const auto& t : taps)
					if (!action) action = overlay.pause.tap(t.first, t.second, overlay.game);
				if (action == Pause::kResume) controls.set_paused(false);
				else if (action == Pause::kLeave) return End::kMenu;
				else if (action == Pause::kSpeed) speed = speed >= 8 ? 1 : speed * 2;
				else if (action == Pause::kSight) next_view();
				else if (action >= Pause::kSave) {
					const int slot = action - Pause::kSave;
					try {
						save_game_to(slot, story);
						overlay.notify(vita_text::tr("Game saved in slot %1.", {std::to_string(slot + 1)}), 4000);
					} catch (const std::exception& error) {
						log_line("ERROR save: %s", error.what());
						overlay.notify(vita_text::tr("Save failed: ") + error.what(), 4000);
					}
				}
			} else if (overlay.ended) {
				int answer = pressed & kCross ? Overlay::kMain : pressed & kCircle && overlay.end.zones.size() > 1 ? Overlay::kOther : Overlay::kNothing;
				for (const auto& t : taps)
					if (!answer) answer = overlay.end.hit(t.first, t.second);
				if (answer == Overlay::kOther) return End::kMenu;
				if (answer) return overlay.end.zones.size() < 2 ? End::kMenu : outcome == 1 ? End::kNext : End::kRetry;
			}
			was_paused = controls.paused;
			if (replay) overlay.replay_status = replay_status(speed);
#ifdef VITA_WORST_CASE
			if (!story && !controls.paused && !g_ui->outcome)
				if (const int made = arena.update(now, g_ui->my_player, enemy)) {
					log_line("BATTLE wave=%d made=%d units=%d", arena.waves, made, vita_battle::units());
					overlay.notify(vita_text::tr("Wave %1: %2 units", {std::to_string(arena.waves), std::to_string(made)}), 3000);
				}
#endif
			if (controls.no_worker) {
				controls.no_worker = false;
				overlay.notify(vita_text::tr("No idle worker."), 1500);
			}
			if (controls.battle) {
				controls.battle = false;
				if (!story && !replay && !online) {
					g_ui->rep_on = false;  // units made outside the commands: no replay of this game
					const int made = vita_battle::start(g_ui->my_player, enemy);
					log_line("BATTLE made=%d units=%d", made, vita_battle::units());
					overlay.notify(vita_text::tr("Test battle: %1 units", {std::to_string(made)}), 3000);
				}
			}
			last = now;
			if (controls.paused && !online) pending = 0;
			int steps = 0;
			bool waiting = false;
			for (; pending >= kStepMs && steps < kMaxStepsPerFrame * (replay ? speed : 1); ++steps, pending -= kStepMs) {
				Uint64 begin = SDL_GetPerformanceCounter();
				if (!online) native_step();
				else if (!lockstep.frame(*network, now)) {
					waiting = true;  // a turn not here yet: the others' commands
					pending = std::min<Uint32>(pending, kStepMs);  // the time waited is lost, not caught up in a jolt
					break;
				}
				double took = (SDL_GetPerformanceCounter() - begin) * ms;
				stats.add_step(took);
				overlay.stats.add_step(took);
			}
			if (steps == kMaxStepsPerFrame * (replay ? speed : 1)) {
				overlay.stats.dropped += pending;
				pending = 0;
			}
			if (story && !controls.paused) story->poll();
			if (online && waiting && network->state == vita_net::Session::kPlaying) {
				if (!waiting_since) waiting_since = now;
				if (now - waiting_since > 800) {
					const std::string who = network->waiting_for(int(g_ui->st.current_frame / 4));
					overlay.notify(vita_text::tr("Waiting for %1", {who == "host" ? vita_text::tr("the host") : who}), 300);
				}
			} else if (steps) {
				waiting_since = 0;
			}
			if (online && now - net_report >= 10000) {
				net_report = now;
				log_line("NET frame=%d lead=%d (max %d) waits=%u waited=%ums ping=%u ms (max %u)", int(g_ui->st.current_frame), lockstep.lead,
					lockstep.lead_max, lockstep.waits, lockstep.waited_ms, network->ping_last, network->ping_max);
				lockstep.waits = lockstep.waited_ms = 0;
				lockstep.lead_max = lockstep.lead;
				network->reset_ping();
			}

			// The frame drawn last time, copied while the steps ran.
			const Uint64 t0 = SDL_GetPerformanceCounter();
			SDL_Texture* texture = screen.take();
			const Uint64 t1 = SDL_GetPerformanceCounter();
			if (texture) {
				SDL_RenderCopy(renderer, texture, nullptr, nullptr);
				overlay.show(controls);
				SDL_RenderPresent(renderer);
			}
			const Uint64 t2 = SDL_GetPerformanceCounter();
			openbw_render(now);
			{
				vita_fast::PassTimer timer(vita_fast::kPassHud);
				auto& surface = *g_ui->indexed_surface;
				vita_art::Canvas canvas{static_cast<uint8_t*>(surface.lock()), int(surface.pitch), kWidth, kHeight};
				surface.unlock();
				if (controls.ring()) controls.draw_ring(canvas, ring_color, ring_shadow);
				hud.highlighted = controls.card_open ? controls.slot : -1;
				hud.paused = controls.paused;
				if (story) {
					hud.transmission_type = story->speaker();
					hud.transmission_talk = vita_campaign::voice_playing();
				}
				hud.draw(canvas, now);
				if (controls.pointer_shown() && !controls.paused) g_ui->draw_bw_cursor(canvas.pixels, size_t(canvas.pitch));  // above the console
				if (hud.menu_requested) {
					hud.menu_requested = false;
					controls.set_paused(true);
				}
			}
			const Uint64 t3 = SDL_GetPerformanceCounter();
			screen.fill();
			const Uint64 t4 = SDL_GetPerformanceCounter();
			// upload: what the copy cost this core, the wait included.
			const double draw = (t3 - t2) * ms, upload = (t1 - t0 + t4 - t3) * ms, present = (t2 - t1) * ms;
			stats.add_frame(draw, upload, present);
			overlay.stats.add_frame(draw, upload, present);
			stats.log();
		}
		return End::kQuit;
	}

	// A campaign mission from its briefing to its end, then the next one; back to the menu.
	// saved: a game of `mission` to go on with, without the briefing.
	bool campaign(const vita_campaign::Mission* mission, vita_campaign::SavedGame* saved = nullptr) {
		while (mission) {
			loading(vita_text::tr("Loading"), race_picture(mission->race), vita_campaign::mission_title(*mission));
			std::unique_ptr<vita_campaign::Story> story;
			try {
				start_mission(*mission);
				story.reset(new vita_campaign::Story(openbw_campaign_chk(), size_t(openbw_campaign_chk_len()), mission->player));
				if (saved) {
					restore_game(saved->state);
					story->restore(saved->story);
				}
			} catch (const std::exception& error) {
				log_line("ERROR mission %d: %s", mission->code, error.what());
				close_game();
				menu.notice = vita_text::tr(saved ? "Saved game could not be loaded: " : "Mission could not be loaded: ") + error.what();
				return true;
			}
			current = Current{mission->code, vita_campaign::mission_title(*mission), "", "", mission->expansion};
			End end = End::kNext;
			const bool resumed = saved != nullptr;
			saved = nullptr;
			if (!resumed) end = brief(*story, *mission);
			if (end == End::kRetry && mission->code == 50) {  // Skip Tutorial
				progress.complete(*mission);
				mission = vita_campaign::next_mission(*mission, "");
				continue;
			}
			if (end == End::kNext) end = play(story.get(), resumed);
			if (end == End::kQuit) return false;
			if (end == End::kMenu) break;
			if (end == End::kNext) {
				progress.complete(*mission);
				log_line("VICTORY %d next=%s", mission->code, story->next.c_str());
				mission = vita_campaign::next_mission(*mission, story->next);
			}
			// kRetry: the same mission again
		}
		close_game();
		naudio::stop(vita_campaign::kVoiceChannel);
		return true;
	}

	// A melee against the computer on `map` with the custom game's choices. False to quit.
	bool skirmish(const vita_maps::MapInfo& map) {
		const auto& o = menu.options;
		const auto plan = vita_custom::plan_custom(map, o.race, o.computers, o.level, menu.game_type(), o.teams, o.expansion != 0,
			uint32_t(SDL_GetTicks()) ^ uint32_t(local_stamp()));
		loading(vita_text::tr("Loading"), race_picture(plan.race), map.name);
		try {
			log_line("SKIRMISH %s %s", map.path.c_str(), plan.encode().c_str());
			vita_custom::start_skirmish(kWidth, kHeight, map.path, plan);
			check_framebuffer();
		} catch (const std::exception& error) {
			log_line("ERROR skirmish: %s", error.what());
			close_game();
			menu.notice = vita_text::tr("Map could not be loaded: ") + error.what();
			return true;
		}
		current = Current{0, map.name, map.path, plan.encode(), true};
		const End end = play(nullptr);
		keep_replay(map.name);
		close_game();
		return end != End::kQuit;
	}

	// The game being left, as a replay in replays/, when it was recorded from its start and
	// lasted half a minute.
	void keep_replay(const std::string& map) {
		if (!g_ui || !g_ui->rep_on || native_replay::is_active() || value_query(8, 0) < 24 * 30) return;
		try {
			const std::vector<uint8_t> bytes = native_replay::save();
			if (bytes.empty()) return;
			const std::string name = vita_replays::file_name(map, local_stamp());
			const bool written = vita_replays::write(replay_folder, name, bytes);
			log_line("REPLAY %s %s, %u bytes", written ? "kept" : "NOT WRITTEN", name.c_str(), unsigned(bytes.size()));
		} catch (const std::exception& error) {
			log_line("ERROR replay: %s", error.what());
		}
	}

	// A replay from the menu's list, played back until it is left. False to quit.
	bool watch(const vita_replays::Replay& r) {
		loading(vita_text::tr("Loading"), race_picture(1), r.name);
		try {
			const std::vector<uint8_t> bytes = vita_replays::read(r.path);
			if (bytes.empty()) throw std::runtime_error("unreadable file");
			native_replay::open(bytes.data(), bytes.size());
			openbw_resize(kWidth, kHeight);
			check_framebuffer();
			log_line("WATCH %s, %d frames", r.name.c_str(), native_replay::playing.frames);
		} catch (const std::exception& error) {
			log_line("ERROR replay %s: %s", r.path.c_str(), error.what());
			close_game();
			menu.notice = vita_text::tr("Replay could not be played: ") + error.what();
			return true;
		}
		current = Current{0, r.name, "", "", native_replay::playing.expansion};
		const End end = play(nullptr, false, true);
		close_game();
		return end != End::kQuit;
	}

	// ---- the local multiplayer
	// The console's keyboard for the player's name, then kept in name.txt.
	void edit_name() {
		static uint16_t title[96], initial[32], typed[SCE_IME_DIALOG_MAX_TEXT_LENGTH + 1];
		utf16_of(vita_text::tr("Your name in network games"), title, 96);
		utf16_of(player_name, initial, 17);
		std::memset(typed, 0, sizeof typed);
		SceImeDialogParam param;
		sceImeDialogParamInit(&param);
		param.supportedLanguages = 0x0001FFFF;
		param.languagesForced = SCE_FALSE;
		param.type = 0;  // the default keyboard
		param.title = title;
		param.maxTextLength = 16;
		param.initialText = initial;
		param.inputTextBuffer = typed;
		const int opened = sceImeDialogInit(&param);
		if (opened < 0) {
			log_line("ERROR keyboard: 0x%08x", unsigned(opened));
			menu.notice = vita_text::tr("The keyboard could not open.");
			return;
		}
		// The menu stays behind; SDL's present draws the keyboard over it.
		while (sceImeDialogGetStatus() == SCE_COMMON_DIALOG_STATUS_RUNNING) {
			input.read(pad);  // the keyboard has the buttons: none reach the menu
			auto canvas = page_canvas();
			menu.draw(canvas, SDL_GetTicks());
			present_page(&menu.shown);
		}
		SceImeDialogResult result;
		std::memset(&result, 0, sizeof result);
		sceImeDialogGetResult(&result);
		sceImeDialogTerm();
		input.held = read_pad(pad).held;  // CROSS held from the keyboard presses nothing
		if (result.button != SCE_IME_DIALOG_BUTTON_ENTER) return;
		std::string name = utf8_of(typed);
		for (char& c : name)
			if (c == '\t' || c == '\n' || c == '\r') c = ' ';
		while (!name.empty() && name.back() == ' ') name.pop_back();
		while (!name.empty() && name.front() == ' ') name.erase(0, 1);
		if (name.empty()) return;
		player_name = vita_text::cp1252(name.c_str()).substr(0, 24);
		const std::vector<uint8_t> line(name.begin(), name.end());
		if (!vita_replays::write(kData, "name.txt", line)) log_line("ERROR cannot write name.txt");
		net_checked = 0;  // the screen's line again
		log_line("NAME %s (typed)", player_name.c_str());
	}

	// On the network's screen: the network started, the games heard; elsewhere, nothing heard.
	void listen_for_games() {
		using vita_campaign::Menu;
		const bool shown = menu.current() == Menu::kNetwork || menu.network;
		if (!shown) {
			finder.close();
			net_checked = 0;
			return;
		}
		const Uint32 now = SDL_GetTicks();
		if (!net_checked || now - net_checked > 3000) {
			net_checked = now;
			std::string why, address, broadcast;
			if (!vita_net::network_up(why)) {
				finder.close();
				menu.games.clear();
				menu.net_line = why == "Wi-Fi" ? vita_text::tr("Connect the console to a Wi-Fi network.") : vita_text::tr("The network could not start: ") + why;
				return;
			}
			vita_net::local_address(address, broadcast);
			menu.net_line = vita_text::tr("Name: %1", {player_name}) + "     " + vita_text::tr("Your address: %1", {address});
			if (!finder.open()) menu.net_line = vita_text::tr("The network could not start: ") + finder.error;
		}
		if (finder.poll(now)) menu.games = finder.games;
	}

	// The steps made a game: it waits for its players in the lobby.
	bool host_game() {
		const vita_maps::MapInfo* m = menu.chosen_map();
		if (!m) return true;
		const std::vector<uint8_t> bytes = vita_replays::read(m->path);
		std::string why;
		net.signature = vita_net::data_signature();
		if (bytes.empty() || !net.create(player_name, menu.network_lobby(), bytes, why)) {
			log_line("ERROR host %s: %s", m->path.c_str(), why.c_str());
			menu.notice = vita_text::tr("Could not create the game: ") + (bytes.empty() ? m->path : why);
			return true;
		}
		log_line("HOST %s, %u bytes, type %d, %u seats", m->name.c_str(), unsigned(bytes.size()), net.lobby.game_type, unsigned(net.lobby.seats.size()));
		finder.close();
		lobby_info = *m;
		return lobby_loop(m->path);
	}

	bool join_game(const vita_net::Found& g) {
		loading(vita_text::tr("Connecting"), vita_wallpaper::kTitle, g.name + "  -  " + g.map);
		std::string why;
		net.signature = vita_net::data_signature();
		if (!net.join(g.address, g.port, player_name, why)) {
			log_line("ERROR join %s: %s", g.address.c_str(), why.c_str());
			menu.notice = vita_text::tr("Could not join the game: ") + why;
			return true;
		}
		log_line("JOIN %s:%d %s", g.address.c_str(), g.port, g.map.c_str());
		finder.close();
		return lobby_loop("");
	}

	// The arrows on a seat: the host opens, closes or gives it to a computer; each player
	// chooses a race.
	void change_seat(int seat, int step) {
		using namespace vita_net;
		if (seat < 0 || seat >= int(net.lobby.seats.size())) return;
		const auto turn = [&](int value, int count) { return (value + step + count * 4) % count; };
		const Seat& s = net.lobby.seats[size_t(seat)];
		if (seat == net.me) {
			net.set_race(turn(s.race, 4));
			return;
		}
		if (!net.hosting) return;
		if (s.kind == kHuman) {  // sent away, but only when asked twice
			const Uint32 now = SDL_GetTicks();
			if (seat != dismiss_seat || now - dismiss_at > 4000) {
				dismiss_seat = seat;
				dismiss_at = now;
				menu.notice = vita_text::tr("Again to send %1 away.", {s.name});
				return;
			}
			dismiss_seat = -1;
			menu.notice.clear();
		}
		// Open, closed, then a computer: random, Zerg, Terran, Protoss.
		const int at = s.kind == kOpen ? 0 : s.kind == kClosed ? 1 : s.kind == kComputer ? 2 + (s.race + 1) % 4 : -1;
		const int next = at < 0 ? 0 : turn(at, 6);
		net.set_seat(seat, next == 0 ? kOpen : next == 1 ? kClosed : kComputer, next < 2 ? 3 : (next + 2) % 4);
	}

	// The lobby until the game starts (then played) or is left. False to quit.
	bool lobby_loop(const std::string& host_map) {
		using vita_campaign::Menu;
		menu.lobby = &net.lobby;
		menu.lobby_host = net.hosting;
		menu.lobby_me = net.me;
		menu.lobby_map = net.hosting ? &lobby_info : nullptr;
		menu.seat_changed = [this](int seat, int step) { change_seat(seat, step); };
		menu.team_changed = [this](int seat) {
			if (seat >= 0 && seat < int(net.lobby.seats.size()))
				net.set_team(seat, net.lobby.seats[size_t(seat)].team % std::max(2, std::min(vita_net::Lobby::kMaxTeams, int(net.lobby.seats.size()))) + 1);
		};
		menu.open_lobby();
		const uint8_t* palette = menu.palette();
		screen.set_palette(palette);
		size_t news_seen = 0;
		while (true) {
			input.read(pad);
			if (input.quit) {
				net.close();
				return false;
			}
			const Uint32 now = SDL_GetTicks();
			net.poll(now);
			menu.lobby_me = net.me;
			if (net.state == vita_net::Session::kEnded) {
				log_line("LOBBY ended: %s", net.error.c_str());
				menu.leave_lobby(vita_text::tr(net.error.c_str()));
				net.close();
				return true;
			}
			if (net.state == vita_net::Session::kPlaying) {
				const bool go_on = play_network(host_map);
				menu.leave_lobby(menu.notice);
				return go_on;
			}
			for (; news_seen < net.news.size(); ++news_seen) {
				const std::string& n = net.news[news_seen];
				if (!n.empty() && n[0] != '!') menu.notice = vita_text::tr(n[0] == '+' ? "%1 joined the game." : "%1 left the game.", {n.substr(1)});
			}
			using vita_text::tr;
			const vita_net::Seat* mine = net.me >= 0 && net.me < int(net.lobby.seats.size()) ? &net.lobby.seats[size_t(net.me)] : nullptr;
			if (net.hosting)
				menu.lobby_status = net.lobby.count(vita_net::kOpen) ? tr("Waiting for players.")
					: !net.maps_received() ? tr("A player is still receiving the map.")
					: !net.everyone_ready() ? tr("Waiting for the players to be ready.") : tr("Everyone is ready: START begins.");
			else
				menu.lobby_status = !mine || !mine->map ? tr("Receiving the map.")
					: !mine->ready ? tr("Choose your race, then CROSS when you are ready.") : tr("Ready. Waiting for the host to begin.");
			menu.lobby_can_go = net.hosting ? net.players() >= 2 && net.everyone_ready() : mine && mine->map;
			if (!net.hosting && mine && mine->map && !menu.lobby_map) {  // the map has arrived: a file for its picture, then for the engine
				const std::string path = kData + "net/map.scx";
				if (vita_replays::write(kData + "net/", "map.scx", net.map)) {
					lobby_info = map_info(path);
					lobby_info.size = uint32_t(net.lobby.map_hash);  // tells two games' maps apart
					menu.lobby_map = &lobby_info;
				}
			}
			int chosen = menu.press(input.pressed);
			for (auto& tap : input.taps)
				if (!chosen) chosen = menu.tap(tap.first, tap.second);
			if (chosen == Menu::kLobbyLeave) {
				const bool to_rules = net.hosting;
				net.close();
				menu.leave_lobby("", to_rules);
				return true;
			}
			if (chosen == Menu::kLobbyReady && mine) net.set_ready(!mine->ready);
			if (chosen == Menu::kLobbyStart) {
				std::string why;
				if (!net.start(now ^ uint32_t(sceKernelGetProcessTimeLow()), why)) menu.notice = tr(why.c_str());
			}
			if (menu.palette() != palette) screen.set_palette(palette = menu.palette());
			auto canvas = page_canvas();
			menu.draw(canvas, now);
			present_page(&menu.shown);
		}
	}

	// The lobby's game, played in lockstep with the others. False to quit.
	bool play_network(std::string path) {
		const vita_net::Seat& mine = net.lobby.seats.at(size_t(net.me));
		loading(vita_text::tr("Loading"), race_picture(mine.race), net.lobby.map);
		try {
			if (!net.hosting) {  // the map received: a file for the engine
				if (!vita_replays::write(kData + "net/", "map.scx", net.map)) throw std::runtime_error("cannot write " + kData + "net/map.scx");
				path = kData + "net/map.scx";
			}
			vita_net::start_game(kWidth, kHeight, path, net.lobby, net.me);
			check_framebuffer();
		} catch (const std::exception& error) {
			log_line("ERROR network game: %s", error.what());
			net.close();
			close_game();
			menu.notice = error.what();
			return true;
		}
		log_line("NETWORK game %s, seat %d, player %d, %s", net.lobby.map.c_str(), net.me, g_ui->my_player, net.hosting ? "host" : "client");
		current = Current{0, net.lobby.map, path, "", net.lobby.expansion != 0};
		network = &net;
		lockstep = vita_net::Lockstep();
		const End end = play(nullptr);
		network = nullptr;
		if (net.state == vita_net::Session::kEnded) log_line("NETWORK ended: %s", net.error.c_str());
		keep_replay(net.lobby.map);
		close_game();
		net.close();
		menu.notice.clear();
		return end != End::kQuit;
	}

	// The replay's sight: everyone's, then each player's in turn.
	void next_view() {
		int view = native_replay::viewpoint;
		for (int k = 0; k != 9; ++k) {
			view = view >= 7 ? -1 : view + 1;
			if (view < 0) break;
			const int c = native_replay::playing.controllers[size_t(view)];
			if (c == bwgame::player_t::controller_occupied || c == bwgame::player_t::controller_computer_game) break;
		}
		native_replay::set_view(view);
	}

	static std::string replay_sight() {
		const int view = native_replay::viewpoint;
		return view < 0 ? vita_text::tr("everyone") : native_replay::playing.names[size_t(view)];
	}

	// "Replay   1:23 / 12:34   x2   everyone".
	static std::string replay_status(int speed) {
		const auto clock = [](int frames) {
			const int seconds = int(int64_t(frames) * 42 / 1000);
			char text[16];
			snprintf(text, sizeof text, "%d:%02d", seconds / 60, seconds % 60);
			return std::string(text);
		};
		return vita_text::tr("Replay") + "    " + clock(value_query(8, 0)) + " / " + clock(native_replay::playing.frames) + "    x"
			+ std::to_string(speed) + "    " + replay_sight();
	}

	// A scenario from its briefing to its end, then the one its map names next (Set Next
	// Scenario) when it is in the same folder; back to the menu. saved: a game of it to go
	// on with, without the briefing. False to quit.
	bool scenario(vita_maps::MapInfo map, vita_campaign::SavedGame* saved = nullptr) {
		while (true) {
			std::unique_ptr<vita_campaign::Story> story;
			vita_custom::Scenario setup;
			const uint32_t seed = uint32_t(SDL_GetTicks()) ^ uint32_t(local_stamp());
			const bool known = saved ? vita_custom::Scenario::decode(saved->info.setup, setup) : true;
			if (!saved) setup.race = vita_custom::scenario_race(map, menu.options.scenario_race, seed);
			loading(vita_text::tr("Loading"), race_picture(setup.race), map.name);
			try {
				if (!known) throw std::runtime_error("unknown scenario");
				log_line("SCENARIO %s slot=%d %s", map.path.c_str(), map.human_slot(), setup.encode().c_str());
				vita_custom::start_scenario(kWidth, kHeight, map, setup, seed);
				check_framebuffer();
				story.reset(new vita_campaign::Story(openbw_campaign_chk(), size_t(openbw_campaign_chk_len()), g_ui->my_player));
				if (saved) {
					restore_game(saved->state);
					story->restore(saved->story);
				}
			} catch (const std::exception& error) {
				log_line("ERROR scenario %s: %s", map.path.c_str(), error.what());
				close_game();
				menu.notice = vita_text::tr(saved ? "Saved game could not be loaded: " : "Map could not be loaded: ") + error.what();
				return true;
			}
			scenario_map = map;
			current = Current{0, map.name, map.path, setup.encode(), map.expansion};
			End end = End::kNext;
			const bool resumed = saved != nullptr;
			saved = nullptr;
			if (!resumed && !story->actions.empty()) end = brief(*story, map.name, setup.race, map.expansion, false);
			if (end == End::kNext) end = play(story.get(), resumed);
			if (end == End::kQuit) return false;
			if (end == End::kMenu) break;
			if (end == End::kNext) {
				const vita_maps::MapInfo* next = next_scenario(map, story->next);
				log_line("VICTORY %s next=%s", map.path.c_str(), next ? next->path.c_str() : story->next.c_str());
				if (!next) break;
				map = *next;
			}
			// kRetry: the same scenario again
		}
		close_game();
		naudio::stop(vita_campaign::kVoiceChannel);
		return true;
	}

	// A saved game: the same game started again, then its snapshot. False to quit.
	bool load(int slot) {
		vita_campaign::SavedGame game;
		try {
			if (!saves.read(slot, game)) return true;
		} catch (const std::exception& error) {
			menu.notice = vita_text::tr("Unreadable saved game: ") + error.what();
			return true;
		}
		log_line("LOAD slot=%d mission=%d frame=%d", slot + 1, game.info.mission, game.info.frame);
		if (game.info.mission > 0) {
			const vita_campaign::Mission* mission = vita_campaign::find_mission(game.info.mission);
			if (!mission) {
				menu.notice = vita_text::tr("Unknown mission in the saved game");
				return true;
			}
			return campaign(mission, &game);
		}
		vita_custom::Scenario scenario_setup;
		if (vita_custom::Scenario::decode(game.info.setup, scenario_setup)) {
			const vita_maps::MapInfo map = map_info(game.info.map);
			if (!map.playable_scenario()) {
				menu.notice = vita_text::tr("Saved game could not be loaded: ") + game.info.map;
				return true;
			}
			return scenario(map, &game);
		}
		loading(vita_text::tr("Loading"), race_picture(game.info.race), game.info.title);
		try {
			current = Current{0, game.info.title, game.info.map, game.info.setup, true};
			vita_custom::Skirmish plan;
			if (vita_custom::Skirmish::decode(game.info.setup, plan)) {
				vita_custom::start_skirmish(kWidth, kHeight, game.info.map, plan);
				check_framebuffer();
			} else start_quick_match(game.info.map);  // a save from before the map lists
			restore_game(game.state);
		} catch (const std::exception& error) {
			log_line("ERROR load: %s", error.what());
			close_game();
			menu.notice = vita_text::tr("Saved game could not be loaded: ") + error.what();
			return true;
		}
		const End end = play(nullptr, true);
		close_game();
		return end != End::kQuit;
	}

public:
	App(SDL_Renderer* r, SDL_GameController* p) : renderer(r), pad(p), screen(r), overlay(r) {
		menu.progress = &progress;
		menu.archive_present = [this](bool expansion) { return archives[expansion]; };
		read_options(menu.options);
		menu.language_changed = [this](int) {
			g_language_chosen = true;
			write_settings(menu.options);
		};
		menu.options_changed = [this] { write_settings(menu.options); };
		menu.replay_summary = [](const vita_replays::Replay& r) {
			vita_replays::Summary s;
			try {
				const std::vector<uint8_t> bytes = vita_replays::read(r.path);
				if (bytes.empty()) throw std::runtime_error("unreadable file");
				s = vita_replays::summary(native_replay::info(bytes.data(), bytes.size()));
			} catch (const std::exception& error) {
				s.error = error.what();
			}
			return s;
		};
		menu.read_picture = [this](const std::string& path, vita_maps::Picture& out) { return read_picture(path, out); };
		menu.load(kWidth, kHeight);
		overlay.panels.reset(new vita_panels::Panels(menu.blue(), kWidth, kHeight));
		overlay.pause.read_slots = [this] { return saves.list(); };
	}

	void run() {
		player_name = console_name();
		if (FILE* f = fopen((kData + "name.txt").c_str(), "r")) {  // a name of one's own, for the network
			char line[64] = {};
			if (fgets(line, sizeof line, f)) {
				std::string name = line;
				while (!name.empty() && (name.back() == '\n' || name.back() == '\r' || name.back() == ' ')) name.pop_back();
				if (name.size() >= 3 && uint8_t(name[0]) == 0xEF && uint8_t(name[1]) == 0xBB && uint8_t(name[2]) == 0xBF) name.erase(0, 3);
				if (!name.empty()) player_name = vita_text::cp1252(name.c_str()).substr(0, 24);
			}
			fclose(f);
		}
		log_line("NAME %s", player_name.c_str());
#ifdef VITA_WORST_CASE
		// The measuring build goes straight to its test battle.
		loading(vita_text::tr("Loading"));
		start_quick_match(quick_match_map());
		play(nullptr);
		return;
#endif
		while (true) {
			const int chosen = choose();
			if (!chosen) return;
			if (chosen == vita_campaign::Menu::kQuickMatch || chosen == vita_campaign::Menu::kScenario) {
				const vita_maps::MapInfo* map = menu.chosen_map();
				if (map && !(chosen == vita_campaign::Menu::kQuickMatch ? skirmish(*map) : scenario(*map))) return;
				continue;
			}
			if (chosen == vita_campaign::Menu::kHostGame) {
				if (!host_game()) return;
				continue;
			}
			if (chosen <= vita_campaign::Menu::kJoin) {
				const size_t i = size_t(vita_campaign::Menu::kJoin - chosen);
				if (i < menu.games.size() && !join_game(menu.games[i])) return;
				continue;
			}
			if (chosen <= vita_campaign::Menu::kReplay) {
				const size_t i = size_t(vita_campaign::Menu::kReplay - chosen);
				if (i < menu.replays.size() && !watch(menu.replays[i])) return;
				continue;
			}
			if (chosen <= vita_campaign::Menu::kLoad) {
				if (!load(vita_campaign::Menu::kLoad - chosen)) return;
				continue;
			}
			if (!campaign(vita_campaign::find_mission(chosen))) return;
		}
	}
};

}  // namespace

int main(int, char**) {
	sceIoMkdir("ux0:data", 0777);
	sceIoMkdir("ux0:data/StarDroid", 0777);
	freopen("ux0:data/StarDroid/engine.txt", "w", stdout);  // the engine's own messages
	log_line("START StarDroid Vita, %s", __DATE__ " " __TIME__);
	// The helpers of workers.h use the two other cores.
	sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(), SCE_KERNEL_CPU_MASK_USER_0);
	vita_fast::pass_clock = [] { return uint64_t(SDL_GetPerformanceCounter()); };
	scePowerSetArmClockFrequency(444);
	scePowerSetBusClockFrequency(222);
	scePowerSetGpuClockFrequency(222);

	if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMECONTROLLER) < 0) {
		log_line("ERROR SDL_Init: %s", SDL_GetError());
		sceKernelExitProcess(1);
	}
	SDL_Window* window = SDL_CreateWindow("StarDroid Vita", 0, 0, kWidth, kHeight, SDL_WINDOW_SHOWN);
	SDL_Renderer* renderer = window ? SDL_CreateRenderer(window, -1, SDL_RENDERER_PRESENTVSYNC) : nullptr;
	SDL_GameController* pad = SDL_NumJoysticks() > 0 ? SDL_GameControllerOpen(0) : nullptr;
	SDL_AudioDeviceID audio = 0;
	std::unique_ptr<vita_music::Player> music;
	try {
		if (!renderer) throw std::runtime_error(SDL_GetError());
		// A plain blue screen proves the toolchain and SDL2 before any game data loads.
		SDL_SetRenderDrawColor(renderer, 16, 32, 96, 255);
		SDL_RenderClear(renderer);
		SDL_RenderPresent(renderer);
		open_data();
		choose_language();
		SDL_AudioSpec want = {};
		want.freq = kAudioRate;
		want.format = AUDIO_S16SYS;
		want.channels = 2;
		want.samples = 1024;
		want.callback = audio_callback;
		SDL_AudioSpec got = {};
		audio = SDL_OpenAudioDevice(nullptr, 0, &want, &got, 0);
		if (audio) log_line("AUDIO %s rate=%d channels=%d samples=%d", SDL_GetCurrentAudioDriver(), got.freq,
			got.channels, got.samples);
		if (audio) SDL_PauseAudioDevice(audio, 0);
		else log_line("WARNING no audio: %s", SDL_GetError());
		if (audio) {
			// Read on the cores of the helpers and the mixer, which wait most of the time.
			const vita_music::Archives where = music_archives();
			log_line("MUSIC music.mpq=%s CDs=%s", where[0].empty() ? "absent" : "found",
				where[1].empty() && where[2].empty() ? "absent" : "found");
			try {
				music.reset(new vita_music::Player(vita_music::archive_opener(music_archives),
					[](const std::string& text) { log_line("%s", text.c_str()); },
					[] { sceKernelChangeThreadCpuAffinityMask(sceKernelGetThreadId(), SCE_KERNEL_CPU_MASK_USER_1 | SCE_KERNEL_CPU_MASK_USER_2); }));
				g_music = music.get();
			} catch (const std::exception& error) {
				log_line("WARNING no music: %s", error.what());
			}
		}
		App(renderer, pad).run();
	} catch (const std::exception& error) {
		log_line("ERROR %s", error.what());
		SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "StarDroid Vita", error.what(), window);
	}
	log_line("STOP");
	if (audio) SDL_CloseAudioDevice(audio);
	g_music = nullptr;
	music.reset();  // its thread may be reading its archive slot
	close_game();
	for (int i = 0; i < 11; ++i) { readers[i].reset(); archives[i].close(); }
	SDL_Quit();
	sceKernelExitProcess(0);
	return 0;
}
