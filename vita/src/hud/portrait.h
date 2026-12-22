#pragma once
// The unit portrait in the console's opening (60x56): port of NativePortrait.java. Idle
// videos chosen by the original weights, talking ones while the unit speaks, and the
// brief tuning noise when the selection changes. The videos are Smacker files with a
// palette of their own, made from the game palette's colours: they are drawn as game
// palette indices, the nearest colour where an index differs (by a level or two).
// In the briefing (`monitor`) every other row is darker, and the whole picture while the
// unit is silent, like the original communication monitor.
//
// A video is opened and each of its frames decoded once, as it plays the first time, and
// kept in game palette indices: a portrait changes video every second or so, which would
// mean opening and decoding again, several milliseconds on the Vita.
#include "art.h"
#include "../../../vendor/libsmacker/smacker.h"
#include <map>
#include <memory>

namespace vita_hud {

using namespace vita_art;

class Portrait {
	struct Clip {
		smk handle = nullptr;  // until every frame is decoded
		int width = 0, height = 0;
		unsigned long frames = 0, decoded = 0;  // frames [0, decoded) are in pixels
		double interval = 100;  // ms per frame
		std::vector<uint8_t> pixels;  // frames * width * height game palette indices
		uint8_t palette[768] = {}, remap[256] = {};
		bool known[256] = {};  // remap[i] computed for the current palette
		~Clip() { if (handle) smk_close(handle); }
	};

	const uint8_t* wpe = nullptr;
	Bytes data;  // arr/portdata.dat
	std::vector<std::string> names;  // arr/portdata.tbl
	std::map<std::string, std::unique_ptr<Clip>> clips;  // by file; null: missing or unreadable
	Clip* clip = nullptr;  // the one playing
	uint8_t greys[256] = {};  // the noise's greys, by level
	uint8_t dim[256] = {}, line[256] = {}, dim_line[256] = {};  // the monitor's shades of each colour
	uint32_t random = 0x2545f491;
	int type = -1, variant = -1, selected = -1;
	bool talking = false, new_selection = false;
	double elapsed = 0, last_time = -1, static_start = -1;

	double roll() {  // [0, 1)
		random ^= random << 13;
		random ^= random >> 17;
		random ^= random << 5;
		return (random >> 8) / double(1 << 24);
	}

	size_t count() const { return data.size() / 12; }

	// NativePortrait.weightedVariant: the four weights of the portrait.
	int weighted_variant(int id, double r) const {
		int total = 0;
		for (int i = 0; i != 4; ++i) total += data[(8 + size_t(i)) * count() + size_t(id)];
		double remaining = r * total;
		for (int i = 0; i != 4; ++i) {
			remaining -= data[(8 + size_t(i)) * count() + size_t(id)];
			if (remaining < 0) return i;
		}
		return 0;
	}

	Clip* open(const std::string& path) {
		auto it = clips.find(path);
		if (it != clips.end()) return it->second.get();
		if (clips.size() >= 24) {  // about 34 KB each: keep the one playing
			for (auto i = clips.begin(); i != clips.end();) i = i->second.get() == clip ? std::next(i) : clips.erase(i);
		}
		std::unique_ptr<Clip> c;
		const Bytes bytes = read(path);
		if (bytes.size() >= 104 && (!memcmp(bytes.data(), "SMK2", 4) || !memcmp(bytes.data(), "SMK4", 4))) {
			c = std::make_unique<Clip>();
			c->handle = smk_open_memory(bytes.data(), (unsigned long)bytes.size());  // copies what it keeps
			unsigned long w = 0, h = 0;
			unsigned char scale = 0;
			double us = 100000;
			if (c->handle) {
				smk_info_video(c->handle, &w, &h, &scale);
				smk_info_all(c->handle, nullptr, &c->frames, &us);
				smk_enable_all(c->handle, SMK_VIDEO_TRACK);
			}
			if (!c->handle || !c->frames || !w || !h || w > 256 || h > 256 || c->frames > 1000 || smk_first(c->handle) < 0) c.reset();
			else {
				c->width = int(w);
				c->height = int(h);
				c->interval = std::max(1.0, us / 1000);
				c->pixels.resize(size_t(c->frames) * w * h);
			}
		}
		return (clips[path] = std::move(c)).get();
	}

	Clip* find(int id, int choice, bool talk) {
		const int index = int(u32(data, (talk ? count() * 4 : 0) + size_t(id) * 4)) - 1;
		if (index < 0 || index >= int(names.size())) return nullptr;
		for (int i = choice; i >= 0; --i)
			if (Clip* c = open("portrait/" + names[size_t(index)] + std::to_string(i) + ".smk")) return c;
		return talk ? find(id, choice, false) : nullptr;
	}

	void next() {
		clip = nullptr;
		if (type < 0 || data.empty()) return;
		const int id = value_query(11, type);
		if (id < 0 || size_t(id) >= count()) return;
		int choice = 0;
		if (variant >= 0) {
			if (talking) {
				choice = roll() < .5 ? 0 : 1;
				if (choice >= variant) ++choice;
			} else choice = weighted_variant(id, roll());
		}
		clip = find(id, choice, talking);
		if (!clip) return;
		variant = choice;
		elapsed = 0;
	}

	// Decodes the clip's frames up to `frame`, in game palette indices.
	void decode(Clip& c, unsigned long frame) {
		while (c.handle && c.decoded <= frame) {
			if (c.decoded > 0 && smk_next(c.handle) < 0) {  // a broken frame: the last good one again
				for (unsigned long f = c.decoded; f != c.frames; ++f)
					memcpy(&c.pixels[f * c.width * c.height], &c.pixels[(c.decoded - 1) * c.width * c.height], size_t(c.width) * c.height);
				c.decoded = c.frames;
				break;
			}
			const unsigned char* p = smk_get_palette(c.handle);
			if (memcmp(p, c.palette, 768)) {
				memcpy(c.palette, p, 768);
				memset(c.known, 0, sizeof c.known);
			}
			const unsigned char* video = smk_get_video(c.handle);
			uint8_t* out = &c.pixels[c.decoded * c.width * c.height];
			for (int i = 0; i != c.width * c.height; ++i) {
				const int k = video[i];
				if (!c.known[k]) {
					const int r = p[k * 3], g = p[k * 3 + 1], b = p[k * 3 + 2];
					const bool same = std::abs(r - wpe[k * 4]) + std::abs(g - wpe[k * 4 + 1]) + std::abs(b - wpe[k * 4 + 2]) <= 6;
					c.remap[k] = same ? uint8_t(k) : nearest(wpe, r, g, b);
					c.known[k] = true;
				}
				out[i] = c.remap[k];
			}
			++c.decoded;
		}
		if (c.handle && c.decoded == c.frames) {
			smk_close(c.handle);
			c.handle = nullptr;
		}
	}

public:
	static constexpr int kWidth = 60, kHeight = 56;

	void load(const uint8_t* palette) {
		wpe = palette;
		data = read("arr/portdata.dat");
		const Bytes table = read("arr/portdata.tbl");
		names = table.empty() ? std::vector<std::string>() : tbl(table);
		clip = nullptr;
		clips.clear();
		type = variant = selected = -1;
		talking = new_selection = false;
		elapsed = 0;
		last_time = static_start = -1;
		for (int v = 0; v != 256; ++v) greys[v] = nearest(wpe, v, v, v);
		// Android lays black over the monitor: 97/255 while silent, 143/255 on every other row.
		const double silent = 1 - 97 / 255.0, row = 1 - 143 / 255.0;
		const auto shade = [&](int i, double f) { return nearest(wpe, int(wpe[i * 4] * f), int(wpe[i * 4 + 1] * f), int(wpe[i * 4 + 2] * f)); };
		for (int i = 0; i != 256; ++i) {
			dim[i] = shade(i, silent);
			line[i] = shade(i, row);
			dim_line[i] = shade(i, silent * row);
		}
	}

	// The selected unit (or a ready unit, as a negative number); -1 for none.
	void selection(int identity) {
		if (identity == selected) return;
		selected = identity;
		new_selection = identity != -1;
		static_start = -1;
	}

	void target(int unit_type, bool talk) {
		if (unit_type == type && talk == talking) return;
		type = unit_type;
		talking = talk;
		variant = -1;
		elapsed = 0;
		last_time = -1;
		next();
	}

	// Draws over the console's black opening; the rim (conover.pcx) goes on top. `scale` 2
	// doubles every pixel (the briefing's frames).
	void draw(Canvas& c, int x, int y, double now, bool paused, int scale = 1, bool monitor = false) {
		if (last_time >= 0 && !paused) elapsed += std::max(0.0, std::min(100.0, now - last_time));
		last_time = now;
		if (clip && elapsed >= clip->frames * clip->interval) next();
		if (!clip) return;
		const unsigned long frame = std::min(clip->frames - 1, (unsigned long)(elapsed / clip->interval));
		decode(*clip, frame);
		if (new_selection) {
			static_start = now;
			new_selection = false;
		}
		const uint8_t* pixels = &clip->pixels[std::min(frame, clip->decoded - 1) * clip->width * clip->height];
		const int w = std::min(clip->width, kWidth), h = std::min(clip->height, kHeight);
		if (scale != 1 || monitor) {
			draw_shaded(c, x, y, pixels, w, h, std::max(1, scale), monitor);
			return;
		}
		const int col0 = std::max(0, -x), col1 = std::min(w, c.width - x);
		// The monitor's tuning noise, 180 ms, per selected unit: Android lays greys over the
		// video, fading out; here a fading share of the pixels turns grey.
		const bool noise = static_start >= 0 && now - static_start < 180;
		const int alpha = noise ? int(220 * (1 - (now - static_start) / 180)) : 0;
		uint32_t seed = uint32_t(selected) ^ uint32_t(int(now / 32) * 1103515245);
		for (int row = 0; row != h && col0 < col1; ++row) {
			const int dy = y + row;
			if (dy < 0 || dy >= c.height) continue;
			uint8_t* dst = c.pixels + size_t(dy) * c.pitch + x;
			const uint8_t* src = pixels + size_t(row) * clip->width;
			memcpy(dst + col0, src + col0, size_t(col1 - col0));
			if (!noise) continue;
			for (int col = col0; col != col1; ++col) {
				seed ^= seed << 13;
				seed ^= seed >> 17;
				seed ^= seed << 5;
				if (int((seed >> 8) & 255) < alpha) dst[col] = greys[(seed & 3) == 0 ? 255 : (seed & 15) * 8];
			}
		}
	}

private:
	// Each pixel scale x scale, with the monitor's shades.
	void draw_shaded(Canvas& c, int x, int y, const uint8_t* pixels, int w, int h, int scale, bool monitor) {
		const uint8_t* odd = monitor ? (talking ? line : dim_line) : nullptr;  // every other row
		const uint8_t* even = monitor && !talking ? dim : nullptr;
		for (int row = 0; row != h * scale; ++row) {
			const int dy = y + row;
			if (dy < 0 || dy >= c.height) continue;
			const uint8_t* src = pixels + size_t(row / scale) * clip->width;
			const uint8_t* shade = row & 1 ? odd : even;
			uint8_t* dst = c.pixels + size_t(dy) * c.pitch;
			for (int col = std::max(0, -x); col < w * scale && x + col < c.width; ++col) {
				const uint8_t v = src[col / scale];
				dst[x + col] = shade ? shade[v] : v;
			}
		}
	}
};

}  // namespace vita_hud
