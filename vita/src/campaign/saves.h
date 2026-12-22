#pragma once
// Saved games: six slots in DIR/slot<N>.sav. Each file holds what is needed to start the
// same game again (the mission, or the map and its setup), the campaign's story (story.h)
// and the engine's snapshot (native/save_state.h), which replaces the live state once the
// game is started again. Port of NativeSaves.java, in a simpler file of our own.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>
#include "../text.h"
#ifdef __vita__
#include <psp2/io/stat.h>
#elif defined(_WIN32)
#include <direct.h>
#else
#include <sys/stat.h>
#endif

namespace vita_campaign {

// Little-endian fields one after another.
struct SaveWriter {
	std::vector<uint8_t> bytes;
	void u32(uint32_t v) { for (int k = 0; k != 4; ++k) bytes.push_back(uint8_t(v >> (8 * k))); }
	void i32(int v) { u32(uint32_t(v)); }
	void i64(int64_t v) { u32(uint32_t(uint64_t(v))); u32(uint32_t(uint64_t(v) >> 32)); }
	void f64(double v) {
		uint64_t n;
		memcpy(&n, &v, 8);
		i64(int64_t(n));
	}
	void blob(const void* data, size_t n) {
		u32(uint32_t(n));
		bytes.insert(bytes.end(), static_cast<const uint8_t*>(data), static_cast<const uint8_t*>(data) + n);
	}
	void str(const std::string& s) { blob(s.data(), s.size()); }
};

struct SaveReader {
	const uint8_t* data;
	size_t size, pos = 0;
	SaveReader(const uint8_t* d, size_t n) : data(d), size(n) {}
	void need(size_t n) const {
		if (n > size - pos) throw std::runtime_error(vita_text::tr("Damaged saved game"));
	}
	uint32_t u32() {
		need(4);
		uint32_t v = 0;
		for (int k = 0; k != 4; ++k) v |= uint32_t(data[pos++]) << (8 * k);
		return v;
	}
	int i32() { return int(u32()); }
	int64_t i64() {
		const uint64_t low = u32();
		return int64_t(low | uint64_t(u32()) << 32);
	}
	double f64() {
		const uint64_t n = uint64_t(i64());
		double v;
		memcpy(&v, &n, 8);
		return v;
	}
	std::vector<uint8_t> blob(size_t limit = 64u << 20) {
		const size_t n = u32();
		if (n > limit) throw std::runtime_error(vita_text::tr("Damaged saved game"));
		need(n);
		std::vector<uint8_t> v(data + pos, data + pos + n);
		pos += n;
		return v;
	}
	std::string str() {
		const auto v = blob(4096);
		return std::string(v.begin(), v.end());
	}
};

struct SaveInfo {
	bool used = false;
	std::string error;      // a file there that cannot be read
	int mission = 0;        // its code; 0: the quick match or a scenario
	int race = 1;
	int frame = 0;          // game time: frame * 42 ms
	int64_t created = 0;    // local time, YYYYMMDDhhmm
	std::string title, map; // map: the quick match's or the scenario's map file
	std::string setup;      // how it was started (custom_game.h); empty in version 1

	// "12:34" of game time.
	std::string game_time() const {
		const int seconds = int(int64_t(frame) * 42 / 1000);
		char text[16];
		snprintf(text, sizeof(text), "%d:%02d", seconds / 60, seconds % 60);
		return text;
	}
	// "06/12 20:41".
	std::string date() const {
		char text[24];
		snprintf(text, sizeof(text), "%02d/%02d %02d:%02d", int(created / 10000 % 100), int(created / 1000000 % 100),
			int(created / 100 % 100), int(created % 100));
		return text;
	}
};

struct SavedGame {
	SaveInfo info;
	std::vector<uint8_t> story, state;
};

class Saves {
public:
	static constexpr int kSlots = 6;

	explicit Saves(std::string directory) : dir(std::move(directory)) {}

	std::string path(int slot) const { return dir + "slot" + std::to_string(slot + 1) + ".sav"; }

	// The slots' headers, for the lists.
	std::vector<SaveInfo> list() const {
		std::vector<SaveInfo> result(kSlots);
		for (int i = 0; i != kSlots; ++i) {
			try {
				SavedGame game;
				if (read(i, game)) result[size_t(i)] = game.info;
			} catch (const std::exception& error) {
				result[size_t(i)].error = error.what();
			}
		}
		return result;
	}

	// False when the slot is empty; throws when its file is damaged.
	bool read(int slot, SavedGame& game) const {
		FILE* f = fopen(path(slot).c_str(), "rb");
		if (!f) return false;
		std::vector<uint8_t> bytes;
		uint8_t buffer[65536];
		for (size_t n; (n = fread(buffer, 1, sizeof(buffer), f)) > 0;) {
			bytes.insert(bytes.end(), buffer, buffer + n);
			if (bytes.size() > (80u << 20)) break;
		}
		fclose(f);
		if (bytes.size() < 16 || memcmp(bytes.data(), kMagic, 8) != 0) throw std::runtime_error(vita_text::tr("Not a saved game"));
		const size_t body = bytes.size() - 8;
		uint64_t stored = 0;
		for (int k = 0; k != 8; ++k) stored |= uint64_t(bytes[body + size_t(k)]) << (8 * k);
		if (stored != hash(bytes.data(), body)) throw std::runtime_error(vita_text::tr("Damaged saved game"));
		SaveReader r(bytes.data() + 8, body - 8);
		const uint32_t version = r.u32();
		if (version != 1 && version != kVersion) throw std::runtime_error(vita_text::tr("Unknown saved game version"));
		SaveInfo& info = game.info;
		info.used = true;
		info.mission = r.i32();
		info.race = r.i32();
		info.frame = r.i32();
		info.created = r.i64();
		info.title = r.str();
		info.map = r.str();
		if (version >= 2) info.setup = r.str();
		game.story = r.blob();
		game.state = r.blob();
		return true;
	}

	// Written aside then renamed: a slot is never left half written.
	void write(int slot, const SavedGame& game) const {
		make_directory();
		SaveWriter w;
		w.bytes.assign(kMagic, kMagic + 8);
		w.u32(kVersion);
		w.i32(game.info.mission);
		w.i32(game.info.race);
		w.i32(game.info.frame);
		w.i64(game.info.created);
		w.str(game.info.title);
		w.str(game.info.map);
		w.str(game.info.setup);
		w.blob(game.story.data(), game.story.size());
		w.blob(game.state.data(), game.state.size());
		const uint64_t sum = hash(w.bytes.data(), w.bytes.size());
		for (int k = 0; k != 8; ++k) w.bytes.push_back(uint8_t(sum >> (8 * k)));
		const std::string target = path(slot), temporary = target + ".new";
		FILE* f = fopen(temporary.c_str(), "wb");
		if (!f) throw std::runtime_error(vita_text::tr("Cannot write ") + temporary);
		const bool written = fwrite(w.bytes.data(), 1, w.bytes.size(), f) == w.bytes.size();
		if (fclose(f) != 0 || !written) {
			remove(temporary.c_str());
			throw std::runtime_error(vita_text::tr("Memory card full?"));
		}
		remove(target.c_str());  // rename() does not replace a file on every system
		if (rename(temporary.c_str(), target.c_str()) != 0) throw std::runtime_error(vita_text::tr("Cannot write ") + target);
	}

private:
	static constexpr char kMagic[9] = "SDVSAVE1";
	static constexpr uint32_t kVersion = 2;  // 2: the setup
	std::string dir;

	static uint64_t hash(const uint8_t* data, size_t n) {
		uint64_t h = 14695981039346656037ull;
		for (size_t i = 0; i != n; ++i) h = (h ^ data[i]) * 1099511628211ull;
		return h;
	}

	void make_directory() const {
		std::string folder = dir;
		if (!folder.empty() && folder.back() == '/') folder.pop_back();
#ifdef __vita__
		sceIoMkdir(folder.c_str(), 0777);
#elif defined(_WIN32)
		_mkdir(folder.c_str());
#else
		mkdir(folder.c_str(), 0777);
#endif
	}
};

}  // namespace vita_campaign
