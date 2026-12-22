#pragma once
// A map seen from above, before it is played: its terrain in the true colours of its tileset
// (four pixels for each tile's side, each the mean of an 8x8 block), its mineral fields and
// geysers, and where the players start. From the map's scenario.chk and the tileset's files
// of the player's data. Included after hud/art.h.
#include "hud/art.h"
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace vita_maps {

// Pixels as the screen's textures want them: red in the low byte, then green, blue, alpha.
inline uint32_t rgb(int r, int g, int b) { return uint32_t(r) | uint32_t(g) << 8 | uint32_t(b) << 16 | 0xff000000u; }

struct Picture {
	static constexpr int kTile = 4;  // pixels of a tile's side
	int width = 0, height = 0;
	std::vector<uint32_t> pixels;
	struct Start {
		int slot, x, y;  // in the picture's pixels
	};
	std::vector<Start> starts;

	explicit operator bool() const { return width > 0; }
};

class PicturePainter {
public:
	// The picture of the map with this scenario.chk; false when it has no terrain to draw.
	bool paint(const std::vector<uint8_t>& chk, Picture& out) {
		const uint8_t *tiles = nullptr, *units = nullptr;
		size_t tiles_size = 0, units_size = 0;
		int w = 0, h = 0, era = -1;
		for (size_t at = 0; at + 8 <= chk.size();) {
			int32_t length;
			memcpy(&length, chk.data() + at + 4, 4);
			if (length < 0) break;
			const uint8_t* body = chk.data() + at + 8;
			const size_t n = std::min(size_t(length), chk.size() - at - 8);
			if (!memcmp(chk.data() + at, "DIM ", 4) && n >= 4) w = word(body), h = word(body + 2);
			else if (!memcmp(chk.data() + at, "ERA ", 4) && n >= 2) era = word(body) & 7;
			else if (!memcmp(chk.data() + at, "MTXM", 4)) tiles = body, tiles_size = n;
			else if (!memcmp(chk.data() + at, "UNIT", 4)) units = body, units_size = n;
			at += 8 + size_t(length);
		}
		out = Picture();
		if (!tiles || era < 0 || w < 1 || h < 1 || w > 256 || h > 256) return false;
		const Tileset& set = tileset(era);
		if (set.mini.empty()) return false;
		out.width = w * Picture::kTile;
		out.height = h * Picture::kTile;
		out.pixels.assign(size_t(out.width) * out.height, rgb(0, 0, 0));
		for (int ty = 0; ty != h; ++ty)
			for (int tx = 0; tx != w; ++tx) {
				const size_t i = (size_t(ty) * w + tx) * 2;
				if (i + 2 > tiles_size) continue;
				const int id = word(tiles + i);
				const size_t group = size_t(id >> 4 & 0x7ff) * 52 + 20 + size_t(id & 15) * 2;
				if (group + 2 > set.cv5.size()) continue;
				const size_t mega = size_t(word(set.cv5.data() + group)) * 32;
				if (mega + 32 > set.vx4.size()) continue;
				for (int k = 0; k != 16; ++k) {
					const size_t mini = size_t(word(set.vx4.data() + mega + size_t(k) * 2)) >> 1;
					if (mini < set.mini.size())
						out.pixels[size_t(ty * 4 + k / 4) * out.width + size_t(tx * 4 + k % 4)] = set.mini[mini];
				}
			}
		// What was placed on the map: the resources, the start locations.
		for (size_t u = 0; units && u + 36 <= units_size; u += 36) {
			const int x = word(units + u + 4) * Picture::kTile / 32, y = word(units + u + 6) * Picture::kTile / 32, type = word(units + u + 8);
			if (type >= 176 && type <= 178) box(out, x - 4, y - 2, 8, 4, rgb(92, 200, 244), rgb(24, 92, 148));        // minerals
			else if (type == 188) box(out, x - 7, y - 4, 14, 7, rgb(72, 208, 96), rgb(20, 100, 44));                  // a geyser
			else if (type == 214 && units[u + 16] < 8) out.starts.push_back({int(units[u + 16]), x, y});
		}
		return true;
	}

private:
	struct Tileset {
		bool read = false;
		std::vector<uint8_t> cv5, vx4;
		std::vector<uint32_t> mini;  // the mean colour of each 8x8 block
	};
	Tileset sets[8];

	static int word(const uint8_t* p) { return p[0] | p[1] << 8; }

	static void box(Picture& p, int x, int y, int w, int h, uint32_t light, uint32_t dark) {
		for (int row = std::max(0, y); row < std::min(p.height, y + h); ++row)
			for (int col = std::max(0, x); col < std::min(p.width, x + w); ++col)
				p.pixels[size_t(row) * p.width + col] = row == y + h - 1 || col == x + w - 1 ? dark : light;
	}

	const Tileset& tileset(int era) {
		Tileset& set = sets[era & 7];
		if (set.read) return set;
		set.read = true;
		static const char* const kNames[8] = {"badlands", "platform", "install", "ashworld", "jungle", "desert", "ice", "twilight"};
		const std::string base = std::string("tileset/") + kNames[era & 7];
		set.cv5 = vita_art::read(base + ".cv5");
		set.vx4 = vita_art::read(base + ".vx4");
		const auto vr4 = vita_art::read(base + ".vr4"), wpe = vita_art::read(base + ".wpe");
		if (wpe.size() < 1024) return set;
		set.mini.resize(vr4.size() / 64);
		for (size_t i = 0; i != set.mini.size(); ++i) {
			int sum[3] = {};
			for (size_t k = 0; k != 64; ++k) {
				const uint8_t* c = wpe.data() + size_t(vr4[i * 64 + k]) * 4;
				for (int j = 0; j != 3; ++j) sum[j] += c[j];
			}
			set.mini[i] = rgb(sum[0] / 64, sum[1] / 64, sum[2] / 64);
		}
		return set;
	}
};

// The picture at w x h: the mean of the pixels under each one when it shrinks, else between
// the nearest four.
inline std::vector<uint32_t> scaled(const Picture& p, int w, int h) {
	std::vector<uint32_t> out(size_t(std::max(0, w)) * size_t(std::max(0, h)));
	if (!p || out.empty()) return out;
	if (w < p.width || h < p.height) {
		for (int y = 0; y != h; ++y) {
			const int y0 = y * p.height / h, y1 = std::max(y0 + 1, (y + 1) * p.height / h);
			for (int x = 0; x != w; ++x) {
				const int x0 = x * p.width / w, x1 = std::max(x0 + 1, (x + 1) * p.width / w);
				uint32_t r = 0, g = 0, b = 0, n = 0;
				for (int sy = y0; sy != y1; ++sy)
					for (int sx = x0; sx != x1; ++sx, ++n) {
						const uint32_t c = p.pixels[size_t(sy) * p.width + sx];
						r += c & 255, g += c >> 8 & 255, b += c >> 16 & 255;
					}
				out[size_t(y) * w + x] = rgb(int(r / n), int(g / n), int(b / n));
			}
		}
		return out;
	}
	for (int y = 0; y != h; ++y) {
		const int fy = std::max(0, (2 * y + 1) * p.height * 128 / h - 128), y0 = std::min(fy >> 8, p.height - 1), y1 = std::min(y0 + 1, p.height - 1);
		for (int x = 0; x != w; ++x) {
			const int fx = std::max(0, (2 * x + 1) * p.width * 128 / w - 128), x0 = std::min(fx >> 8, p.width - 1), x1 = std::min(x0 + 1, p.width - 1);
			const uint32_t c[4] = {p.pixels[size_t(y0) * p.width + x0], p.pixels[size_t(y0) * p.width + x1], p.pixels[size_t(y1) * p.width + x0],
				p.pixels[size_t(y1) * p.width + x1]};
			const int u = fx & 255, v = fy & 255;
			int mix[3];
			for (int k = 0; k != 3; ++k) {
				const auto part = [&](int i) { return int(c[i] >> (8 * k) & 255); };
				mix[k] = ((part(0) * (256 - u) + part(1) * u) * (256 - v) + (part(2) * (256 - u) + part(3) * u) * v) >> 16;
			}
			out[size_t(y) * w + x] = rgb(mix[0], mix[1], mix[2]);
		}
	}
	return out;
}

}  // namespace vita_maps
