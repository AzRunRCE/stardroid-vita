#pragma once
// The replays (.rep, as NativeReplays on Android): each game against the computer is kept when
// it is left, in ux0:data/StarDroid/replays/, named by its date and map ("2026-12-10 14h05 The
// Lost Temple.rep"), so the names sort from the oldest. The menu lists them newest first and
// plays one back with native/replay.h: the players' commands again over the same game, the
// computers' scripts run again. A replay holds its map; it needs the same game data.
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>
#ifdef __vita__
#include <psp2/io/dirent.h>
#include <psp2/io/stat.h>
#else
#include <dirent.h>
#include <sys/stat.h>
#ifdef _WIN32
#include <direct.h>
#endif
#endif

namespace vita_replays {

constexpr size_t kMaxBytes = 32u * 1024 * 1024;  // native_replay::MAX_FILE

struct Replay {
	std::string path, name;  // the whole path; the file's name without ".rep"
	uint32_t size = 0;
};

// What native_replay::info says of a replay, read.
struct Summary {
	bool ok = false;
	std::string error;     // when it cannot be played
	int frames = 0;
	bool expansion = true;
	std::string map;       // the map's name (cp1252)
	std::vector<std::pair<int, std::string>> players;  // race, name

	// "12:34", at the fastest speed (42 ms a frame).
	std::string length() const {
		const int seconds = int(int64_t(frames) * 42 / 1000);
		char text[16];
		snprintf(text, sizeof text, "%d:%02d", seconds / 60, seconds % 60);
		return text;
	}
};

// native_replay::info's text: frames, expansion, settings, map and title on the first line,
// then a line for each player: slot, race, name.
inline Summary summary(const std::string& info) {
	Summary s;
	std::vector<std::string> lines;
	for (size_t at = 0; at <= info.size();) {
		size_t end = info.find('\n', at);
		if (end == std::string::npos) end = info.size();
		lines.push_back(info.substr(at, end - at));
		at = end + 1;
	}
	const auto fields = [](const std::string& line) {
		std::vector<std::string> out;
		for (size_t at = 0; at <= line.size();) {
			size_t end = line.find('\t', at);
			if (end == std::string::npos) end = line.size();
			out.push_back(line.substr(at, end - at));
			at = end + 1;
		}
		return out;
	};
	const auto head = fields(lines[0]);
	if (head.size() < 4) {
		s.error = "unreadable";
		return s;
	}
	s.frames = atoi(head[0].c_str());
	s.expansion = head[1] == "1";
	s.map = head[3];
	for (size_t i = 1; i < lines.size(); ++i) {
		const auto f = fields(lines[i]);
		if (f.size() >= 3) s.players.push_back({atoi(f[1].c_str()), f[2]});
	}
	s.ok = true;
	return s;
}

// The file's name for a game on `map` at `stamp` (YYYYMMDDhhmm): what a folder of the console
// accepts, in ASCII.
inline std::string file_name(const std::string& map, int64_t stamp) {
	char date[32];
	snprintf(date, sizeof date, "%04d-%02d-%02d %02dh%02d", int(stamp / 100000000), int(stamp / 1000000 % 100), int(stamp / 10000 % 100),
		int(stamp / 100 % 100), int(stamp % 100));
	std::string name;
	for (unsigned char c : map) {
		if (c < 32 || c >= 127 || std::string("\\/:*?\"<>|").find(char(c)) != std::string::npos) c = c >= 0xc0 ? '_' : ' ';
		if (c == ' ' && (name.empty() || name.back() == ' ')) continue;
		name += char(c);
	}
	while (!name.empty() && (name.back() == ' ' || name.back() == '.')) name.pop_back();
	if (name.size() > 60) name.resize(60);
	return std::string(date) + (name.empty() ? "" : " " + name) + ".rep";
}

inline bool replay_file(const std::string& name) {
	if (name.size() <= 4) return false;
	std::string end = name.substr(name.size() - 4);
	for (char& c : end) c = char(tolower((unsigned char)c));
	return end == ".rep";
}

// The replays of `folder` (ending with '/'), newest first.
inline std::vector<Replay> list(const std::string& folder) {
	std::vector<Replay> out;
#ifdef __vita__
	const SceUID dir = sceIoDopen(folder.c_str());
	if (dir < 0) return out;
	SceIoDirent entry;
	while (sceIoDread(dir, &entry) > 0) {
		const std::string name = entry.d_name;
		if (SCE_S_ISDIR(entry.d_stat.st_mode) || !replay_file(name)) continue;
		out.push_back({folder + name, name.substr(0, name.size() - 4), uint32_t(entry.d_stat.st_size)});
	}
	sceIoDclose(dir);
#else
	DIR* dir = opendir(folder.c_str());
	if (!dir) return out;
	while (dirent* entry = readdir(dir)) {
		const std::string name = entry->d_name;
		struct stat st;
		if (!replay_file(name) || stat((folder + name).c_str(), &st) != 0 || S_ISDIR(st.st_mode)) continue;
		out.push_back({folder + name, name.substr(0, name.size() - 4), uint32_t(st.st_size)});
	}
	closedir(dir);
#endif
	out.erase(std::remove_if(out.begin(), out.end(), [](const Replay& r) { return r.size < 16 || r.size > kMaxBytes; }), out.end());
	std::sort(out.begin(), out.end(), [](const Replay& a, const Replay& b) { return a.name > b.name; });
	return out;
}

inline std::vector<uint8_t> read(const std::string& path) {
	std::vector<uint8_t> bytes;
	FILE* f = fopen(path.c_str(), "rb");
	if (!f) return bytes;
	uint8_t buffer[64 * 1024];
	for (size_t n; (n = fread(buffer, 1, sizeof buffer, f)) != 0 && bytes.size() <= kMaxBytes;) bytes.insert(bytes.end(), buffer, buffer + n);
	fclose(f);
	if (bytes.size() > kMaxBytes) bytes.clear();
	return bytes;
}

// Written whole or not at all; the folder made when missing. False when it failed.
inline bool write(const std::string& folder, const std::string& name, const std::vector<uint8_t>& bytes) {
	std::string dir = folder;
	if (!dir.empty() && dir.back() == '/') dir.pop_back();
#ifdef __vita__
	sceIoMkdir(dir.c_str(), 0777);
#elif defined(_WIN32)
	_mkdir(dir.c_str());
#else
	mkdir(dir.c_str(), 0777);
#endif
	const std::string path = folder + name, temporary = path + ".new";
	FILE* f = fopen(temporary.c_str(), "wb");
	if (!f) return false;
	const bool written = fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
	if (fclose(f) != 0 || !written) {
		remove(temporary.c_str());
		return false;
	}
	remove(path.c_str());
	return rename(temporary.c_str(), path.c_str()) == 0;
}

}  // namespace vita_replays
