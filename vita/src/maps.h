#pragma once
// The player's maps: every .scm/.scx under ux0:data/StarDroid/maps/ (the game's Maps folder,
// subfolders included). Melee maps make the quick match's list; maps with triggers of their
// own (Use Map Settings) make the scenarios'. Each map's scenario.chk is read once, then its
// summary is kept in maps.txt, by path and size.
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <utility>
#include <vector>
#ifdef __vita__
#include <psp2/io/dirent.h>
#include <psp2/io/stat.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#endif

namespace vita_maps {

struct MapInfo {
	std::string path;        // the whole path
	std::string folder;      // under the maps folder: "BroodWar/Ladder", "" at its root
	std::string name;        // the map's own name, else its file's
	uint32_t size = 0;       // the file's size: with the path, the key of the summary kept
	bool ok = false;         // its scenario.chk was read
	bool expansion = false;  // Brood War's (VER 205 or 206)
	bool scenario = false;   // triggers of its own: played with its settings
	int width = 0, height = 0;
	uint8_t owners[12] = {}; // OWNR: 5 computer, 6 human, 7 neutral...
	uint8_t sides[12] = {};  // SIDE: 0 Zerg, 1 Terran, 2 Protoss, 5 chosen, 6 random
	unsigned starts = 0;     // the slots with a start location, one bit each
	int tileset = -1;        // ERA: 0 badlands, 1 space, 2 installation, 3 ashworld, 4 jungle, 5 desert, 6 ice, 7 twilight
	std::string description; // its own words (SPRP), lines split by '\n'

	int start_count() const {
		int n = 0;
		for (int i = 0; i != 8; ++i) n += starts >> i & 1;
		return n;
	}
	int human_count() const {
		int n = 0;
		for (int i = 0; i != 8; ++i) n += owners[i] == 6;
		return n;
	}
	// The scenario's player: its first human slot.
	int human_slot() const {
		for (int i = 0; i != 8; ++i)
			if (owners[i] == 6) return i;
		return -1;
	}
	// The players the map was made for, as the "(4)" of its file name: its start locations,
	// a scenario's human players.
	int players() const { return scenario ? human_count() : start_count(); }
	int computer_count() const {
		int n = 0;
		for (int i = 0; i != 8; ++i) n += owners[i] == 5;
		return n;
	}
	bool melee() const { return ok && !scenario && start_count() >= 2; }
	bool playable_scenario() const { return ok && scenario && human_slot() >= 0; }
	// Made for one player: the others' slots would stay empty, and their triggers wait for them.
	bool solo_scenario() const { return playable_scenario() && human_count() == 1; }
};

// Trigger actions of the melee maps' triggers: none, victory, defeat, preserve trigger,
// set mission objectives, set resources, set next scenario, comment. Any other action, or
// a condition other than the melee ones, makes a scenario.
inline bool melee_action(int type) { return type <= 3 || type == 12 || type == 26 || type == 41 || type == 47; }
inline bool melee_condition(int type) {
	// none, command (2), bring (3), elapsed time (12), opponents (14), deaths (15), always (22), never (23)
	return type == 0 || type == 2 || type == 3 || type == 12 || type == 14 || type == 15 || type == 22 || type == 23;
}

// What the quick match and the scenarios need of a scenario.chk. The last section of a
// kind counts, as in the game; a section running past the end is cut there.
inline MapInfo parse_chk(const uint8_t* chk, size_t size) {
	MapInfo out;
	const uint8_t *str = nullptr, *trig = nullptr;
	size_t str_size = 0, trig_size = 0;
	bool str_wide = false;
	int name_index = 0, description_index = 0, version = 0;
	unsigned melee_starts = 0;
	for (size_t at = 0; at + 8 <= size;) {
		int32_t length;
		memcpy(&length, chk + at + 4, 4);
		if (length < 0) break;
		const uint8_t* body = chk + at + 8;
		const size_t n = std::min(size_t(length), size - at - 8);
		auto u16 = [&](size_t i) { return i + 2 <= n ? int(body[i] | body[i + 1] << 8) : 0; };
		if (!memcmp(chk + at, "VER ", 4)) version = u16(0);
		else if (!memcmp(chk + at, "OWNR", 4) && n >= 12) memcpy(out.owners, body, 12);
		else if (!memcmp(chk + at, "SIDE", 4) && n >= 12) memcpy(out.sides, body, 12);
		else if (!memcmp(chk + at, "DIM ", 4)) {
			out.width = u16(0);
			out.height = u16(2);
		} else if (!memcmp(chk + at, "SPRP", 4)) {
			name_index = u16(0);
			description_index = u16(2);
		} else if (!memcmp(chk + at, "ERA ", 4) && n >= 2)
			out.tileset = u16(0) & 7;
		else if (!memcmp(chk + at, "STR ", 4) || !memcmp(chk + at, "STRx", 4)) {
			str = body;
			str_size = n;
			str_wide = chk[at + 3] == 'x';
		} else if (!memcmp(chk + at, "TRIG", 4)) {
			trig = body;
			trig_size = n;
		} else if (!memcmp(chk + at, "UNIT", 4)) {
			melee_starts = 0;
			for (size_t u = 0; u + 36 <= n; u += 36)
				if ((body[u + 8] | body[u + 9] << 8) == 214 && body[u + 16] < 8) melee_starts |= 1u << body[u + 16];
		}
		at += 8 + size_t(length);
	}
	out.starts = melee_starts;
	out.expansion = version == 205 || version == 206;
	out.ok = version != 0 && out.width > 0 && out.height > 0;
	for (size_t t = 0; trig && t + 2400 <= trig_size && !out.scenario; t += 2400) {
		const uint8_t* trigger = trig + t;
		for (int c = 0; c != 16; ++c)
			if (!melee_condition(trigger[c * 20 + 15])) out.scenario = true;
		for (int a = 0; a != 64; ++a)
			if (!melee_action(trigger[320 + a * 32 + 26])) out.scenario = true;
	}
	// Computers, rescuable or neutral players placed by the map play only with its settings.
	for (int i = 0; i != 8; ++i)
		if (out.owners[i] == 3 || out.owners[i] == 5 || out.owners[i] == 7) out.scenario = true;
	// A string of STR: colours left out, the line breaks kept when `lines`.
	const auto string_at = [&](int number, bool lines) {
		std::string text;
		if (!str) return text;
		const size_t count = str_wide ? (str_size >= 4 ? str[0] | str[1] << 8 | str[2] << 16 | size_t(str[3]) << 24 : 0)
			: (str_size >= 2 ? size_t(str[0] | str[1] << 8) : 0);
		const size_t width = str_wide ? 4 : 2, index = size_t(number);
		if (index < 1 || index > count || (index + 1) * width > str_size) return text;
		size_t offset = 0;
		for (size_t k = 0; k != width; ++k) offset |= size_t(str[index * width + k]) << (8 * k);
		for (size_t i = offset; i < str_size && str[i]; ++i)
			if (str[i] >= 32) text += char(str[i]);
			else if (lines && str[i] == '\n') text += '\n';
		return text;
	};
	out.name = string_at(name_index, false);
	out.description = string_at(description_index, true);
	while (!out.description.empty() && (out.description.back() == ' ' || out.description.back() == '\n')) out.description.pop_back();
	while (!out.name.empty() && out.name.back() == ' ') out.name.pop_back();
	while (!out.name.empty() && out.name.front() == ' ') out.name.erase(0, 1);
	return out;
}

inline std::string lower(std::string s) {
	for (char& c : s) c = char(std::tolower((unsigned char)c));
	return s;
}

inline bool map_file(const std::string& name) {
	const std::string low = lower(name);
	return low.size() > 4 && (low.compare(low.size() - 4, 4, ".scm") == 0 || low.compare(low.size() - 4, 4, ".scx") == 0);
}

// The map files under `root` (ending with '/'), four folders deep at most.
inline void find_maps(const std::string& root, const std::string& folder, std::vector<MapInfo>& out, int depth = 0) {
	if (depth > 4 || out.size() >= 4000) return;
	const std::string here = root + folder;
	std::vector<std::pair<std::string, uint32_t>> files;
	std::vector<std::string> folders;
#ifdef __vita__
	const SceUID dir = sceIoDopen(here.c_str());
	if (dir < 0) return;
	SceIoDirent entry;
	while (sceIoDread(dir, &entry) > 0) {
		const std::string name = entry.d_name;
		if (name == "." || name == "..") continue;
		if (SCE_S_ISDIR(entry.d_stat.st_mode)) folders.push_back(name);
		else if (map_file(name)) files.push_back({name, uint32_t(entry.d_stat.st_size)});
	}
	sceIoDclose(dir);
#else
	DIR* dir = opendir(here.c_str());
	if (!dir) return;
	while (dirent* entry = readdir(dir)) {
		const std::string name = entry->d_name;
		if (name == "." || name == "..") continue;
		struct stat st;
		if (stat((here + name).c_str(), &st) != 0) continue;
		if (S_ISDIR(st.st_mode)) folders.push_back(name);
		else if (map_file(name)) files.push_back({name, uint32_t(st.st_size)});
	}
	closedir(dir);
#endif
	for (const auto& file : files) {
		MapInfo map;
		map.path = here + file.first;
		map.folder = folder.empty() ? "" : folder.substr(0, folder.size() - 1);
		map.name = file.first.substr(0, file.first.size() - 4);
		map.size = file.second;
		out.push_back(map);
	}
	for (const auto& name : folders) find_maps(root, folder + name + "/", out, depth + 1);
}

// Root first, then the folders; the maps by their names.
inline void sort_maps(std::vector<MapInfo>& maps) {
	std::stable_sort(maps.begin(), maps.end(), [](const MapInfo& a, const MapInfo& b) {
		if (a.folder != b.folder) return a.folder.empty() || (!b.folder.empty() && lower(a.folder) < lower(b.folder));
		return lower(a.name) < lower(b.name);
	});
}

inline std::string hex(const uint8_t* bytes, size_t n) {
	static const char digits[] = "0123456789abcdef";
	std::string s;
	for (size_t i = 0; i != n; ++i) {
		s += digits[bytes[i] >> 4];
		s += digits[bytes[i] & 15];
	}
	return s;
}

inline bool unhex(const std::string& s, uint8_t* bytes, size_t n) {
	if (s.size() != n * 2) return false;
	auto digit = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
	for (size_t i = 0; i != n; ++i) {
		const int high = digit(s[i * 2]), low = digit(s[i * 2 + 1]);
		if (high < 0 || low < 0) return false;
		bytes[i] = uint8_t(high << 4 | low);
	}
	return true;
}

// Every map of `root`, its summary from `cache` when the file did not change, else from
// `read` (its scenario.chk, empty when unreadable). The cache is written again when a map
// was read.
class Catalog {
public:
	using Reader = std::function<std::vector<uint8_t>(const std::string& path)>;
	std::vector<MapInfo> maps;
	int read_count = 0;  // the maps read this time, not taken from the cache

	void scan(const std::string& root, const std::string& cache, const Reader& read) {
		maps.clear();
		read_count = 0;
		find_maps(root, "", maps);
		std::vector<MapInfo> kept = load(cache);
		for (auto& map : maps) {
			auto found = std::find_if(kept.begin(), kept.end(), [&](const MapInfo& k) { return k.path == map.path && k.size == map.size; });
			if (found != kept.end()) {
				const std::string folder = map.folder;
				map = *found;
				map.folder = folder;
				continue;
			}
			const std::vector<uint8_t> chk = read(map.path);
			MapInfo info = parse_chk(chk.data(), chk.size());
			info.path = map.path;
			info.folder = map.folder;
			info.size = map.size;
			if (info.name.empty()) info.name = map.name;
			map = info;
			++read_count;
		}
		sort_maps(maps);
		if (read_count) save(cache);
	}

	std::vector<const MapInfo*> melee() const {
		std::vector<const MapInfo*> out;
		for (const auto& m : maps)
			if (m.melee()) out.push_back(&m);
		return out;
	}
	std::vector<const MapInfo*> scenarios() const {
		std::vector<const MapInfo*> out;
		for (const auto& m : maps)
			if (m.playable_scenario()) out.push_back(&m);
		return out;
	}

private:
	static constexpr const char* kHeader = "StarDroid maps 2";  // 2: with the tileset and the description

	static constexpr char kLineBreak = 31;  // a description's line break in maps.txt

	static std::vector<MapInfo> load(const std::string& cache) {
		std::vector<MapInfo> out;
		FILE* f = fopen(cache.c_str(), "rb");
		if (!f) return out;
		std::string text;
		char buffer[8192];
		for (size_t n; (n = fread(buffer, 1, sizeof(buffer), f)) > 0;) text.append(buffer, n);
		fclose(f);
		size_t at = text.find('\n');
		if (at == std::string::npos || text.compare(0, at, kHeader) != 0) return out;
		for (++at; at < text.size();) {
			size_t end = text.find('\n', at);
			if (end == std::string::npos) end = text.size();
			std::vector<std::string> field;
			for (size_t k = at; k <= end;) {
				size_t tab = text.find('\t', k);
				if (tab == std::string::npos || tab > end) tab = end;
				field.push_back(text.substr(k, tab - k));
				k = tab + 1;
			}
			at = end + 1;
			if (field.size() != 11) continue;
			MapInfo m;
			const unsigned flags = unsigned(strtoul(field[1].c_str(), nullptr, 10));
			m.size = uint32_t(strtoul(field[0].c_str(), nullptr, 10));
			m.ok = flags & 1;
			m.expansion = flags & 2;
			m.scenario = flags & 4;
			m.starts = unsigned(strtoul(field[2].c_str(), nullptr, 10));
			m.width = atoi(field[3].c_str());
			m.height = atoi(field[4].c_str());
			if (!unhex(field[5], m.owners, 12) || !unhex(field[6], m.sides, 12)) continue;
			m.name = field[7];
			m.path = field[8];
			m.tileset = atoi(field[9].c_str());
			m.description = field[10];
			for (char& c : m.description)
				if (c == kLineBreak) c = '\n';
			out.push_back(m);
		}
		return out;
	}

	void save(const std::string& cache) const {
		const std::string temporary = cache + ".new";
		FILE* f = fopen(temporary.c_str(), "wb");
		if (!f) return;
		fprintf(f, "%s\n", kHeader);
		for (const auto& m : maps) {
			std::string name = m.name, description = m.description;
			for (char& c : name)
				if (c == '\t' || c == '\n' || c == '\r') c = ' ';
			for (char& c : description)
				if (c == '\n') c = kLineBreak;
				else if (c == '\t' || c == '\r') c = ' ';
			fprintf(f, "%u\t%u\t%u\t%d\t%d\t%s\t%s\t%s\t%s\t%d\t%s\n", unsigned(m.size), unsigned(m.ok | m.expansion << 1 | m.scenario << 2),
				m.starts, m.width, m.height, hex(m.owners, 12).c_str(), hex(m.sides, 12).c_str(), name.c_str(), m.path.c_str(), m.tileset,
				description.c_str());
		}
		const bool written = fclose(f) == 0;
		remove(cache.c_str());
		if (written) rename(temporary.c_str(), cache.c_str());
	}
};

}  // namespace vita_maps
