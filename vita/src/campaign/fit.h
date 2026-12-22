#pragma once
// The original's 640x480 screens (menus, briefings) on the Vita's 960x544: drawn in a canvas
// of their own, then enlarged to the screen's height (725x544, each pixel the nearest one)
// between two bands: the screen's background picture enlarged to the screen's width, blurred
// and darker, or the screen's black. The helps and the notices go in the bands.
#include "../hud/art.h"
#include <algorithm>
#include <cstring>
#include <string>
#include <vector>

namespace vita_campaign {

class GlueFit {
public:
	static constexpr int kWidth = 640, kHeight = 480;  // the original screens

	// The screen's size: where the enlarged screen goes.
	void layout(int screen_width, int screen_height) {
		if (screen_width == width && screen_height == height) return;
		width = screen_width;
		height = screen_height;
		scaled = std::min(width, (kWidth * height + kHeight / 2) / kHeight);
		x0 = (width - scaled) / 2;
		xmap.resize(size_t(scaled));
		ymap.resize(size_t(height));
		for (int x = 0; x != scaled; ++x) xmap[size_t(x)] = std::min(kWidth - 1, (2 * x + 1) * kWidth / (2 * scaled));
		for (int y = 0; y != height; ++y) ymap[size_t(y)] = std::min(kHeight - 1, (2 * y + 1) * kHeight / (2 * height));
		backdrop_of = wide_of = nullptr;
	}

	// The original screen's canvas: draw there, in 640x480 coordinates.
	vita_art::Canvas canvas() {
		pixels.resize(size_t(kWidth) * kHeight);
		return vita_art::Canvas{pixels.data(), kWidth, kWidth, kHeight};
	}

	// The picture over the whole screen instead, without bands: the part of it behind the
	// original screen, for its canvas. present() with `wide` then puts the sides.
	const vita_art::Image& wide_background(const vita_art::Image& picture, const uint8_t* wpe) {
		if (&picture == wide_of || !picture || scaled <= 0) return wide_middle;
		wide_of = &picture;
		wide.assign(size_t(width) * height, 0);
		std::vector<int16_t> cache(32768, -1);  // the nearest colour of each 5 bits a channel
		// Bilinear, in 1/256 of a pixel, centred.
		const int step = std::min(256 * picture.width / width, 256 * picture.height / height);
		const int left = (256 * picture.width - step * width) / 2, top = (256 * picture.height - step * height) / 2;
		for (int y = 0; y != height; ++y) {
			const int py = std::max(0, top + y * step + step / 2 - 128), iy = std::min(picture.height - 1, py >> 8), fy = py & 255;
			const uint8_t* rows[2] = {picture.pixels.data() + size_t(iy) * picture.width, picture.pixels.data() + size_t(std::min(picture.height - 1, iy + 1)) * picture.width};
			for (int x = 0; x != width; ++x) {
				const int px = std::max(0, left + x * step + step / 2 - 128), ix = std::min(picture.width - 1, px >> 8), jx = std::min(picture.width - 1, ix + 1), fx = px & 255;
				const uint8_t *a = wpe + rows[0][ix] * 4, *b = wpe + rows[0][jx] * 4, *d = wpe + rows[1][ix] * 4, *e = wpe + rows[1][jx] * 4;
				int rgb[3];
				for (int k = 0; k != 3; ++k) rgb[k] = ((a[k] * (256 - fx) + b[k] * fx) * (256 - fy) + (d[k] * (256 - fx) + e[k] * fx) * fy) >> 16;
				int16_t& n = cache[size_t(rgb[0] >> 3 << 10 | rgb[1] >> 3 << 5 | rgb[2] >> 3)];
				if (n < 0) n = vita_art::nearest(wpe, rgb[0], rgb[1], rgb[2]);
				wide[size_t(y) * width + x] = uint8_t(n);
			}
		}
		wide_middle.resize(kWidth, kHeight);
		wide_middle.solid.assign(wide_middle.solid.size(), 1);
		for (int y = 0; y != kHeight; ++y)
			for (int x = 0; x != kWidth; ++x)
				wide_middle.pixels[size_t(y) * kWidth + x] = wide[size_t(std::min(height - 1, screen_y(y))) * width + std::min(width - 1, screen_x(x))];
		return wide_middle;
	}

	// The enlarged screen and its bands on `c`, the screen. `backdrop`: the picture behind the
	// screen (null: `black` bands), in the colours of `wpe`; `wide_sides`: wide_background's
	// instead.
	void present(vita_art::Canvas& c, const vita_art::Image* backdrop, const uint8_t* wpe, uint8_t black, bool wide_sides = false) {
		layout(c.width, c.height);
		wide_sides = wide_sides && wide.size() == size_t(width) * height;
		const bool picture = wide_sides || (backdrop && *backdrop && wpe);
		if (picture && !wide_sides) make_backdrop(*backdrop, wpe);
		for (int y = 0; y != height; ++y) {
			uint8_t* dst = c.pixels + size_t(y) * c.pitch;
			if (picture) {
				const uint8_t* band = (wide_sides ? wide : bands).data() + size_t(y) * width;
				memcpy(dst, band, size_t(x0));
				memcpy(dst + x0 + scaled, band + x0 + scaled, size_t(width - x0 - scaled));
			} else {
				memset(dst, black, size_t(x0));
				memset(dst + x0 + scaled, black, size_t(width - x0 - scaled));
			}
			const uint8_t* src = pixels.data() + size_t(ymap[size_t(y)]) * kWidth;
			uint8_t* out = dst + x0;
			for (int x = 0; x != scaled; ++x) out[x] = src[xmap[size_t(x)]];
		}
	}

	// A text in a band, its items (parted by five spaces, as the helps) one under the other,
	// each cut to the band's width: from the top or up from the bottom.
	void band_text(vita_art::Canvas& c, const vita_art::Font& font, const std::string& text, bool right_band, bool bottom, int color) const {
		if (text.empty() || x0 < 24) return;
		const int margin = 6, w = x0 - 2 * margin, line = font.height + 3;
		std::vector<std::string> lines;
		for (size_t at = 0; at <= text.size();) {
			size_t end = text.find("     ", at);
			if (end == std::string::npos) end = text.size();
			std::string item = text.substr(at, end - at);
			while (!item.empty() && item.front() == ' ') item.erase(0, 1);
			if (!item.empty())
				for (const auto& l : font.lines(item, w)) lines.push_back(l);
			at = end + 5;
		}
		const int x = right_band ? x0 + scaled + margin : margin;
		int y = bottom ? height - margin - int(lines.size()) * line : margin;
		for (const auto& l : lines) {
			font.draw(c, l, x, y, w, 0, color);
			y += line;
		}
	}

	// From the screen to the original screen, and back.
	int glue_x(int x) const { return scaled > 0 ? (x - x0) * kWidth / scaled : x; }
	int glue_y(int y) const { return height > 0 ? y * kHeight / height : y; }
	int screen_x(int x) const { return x0 + (2 * x + 1) * scaled / (2 * kWidth); }
	int screen_y(int y) const { return (2 * y + 1) * height / (2 * kHeight); }
	int band_width() const { return x0; }

private:
	int width = 0, height = 0, scaled = 0, x0 = 0;
	std::vector<int> xmap, ymap;
	std::vector<uint8_t> pixels;
	// The bands: the backdrop over the whole screen (only its sides are read), made again
	// when the picture or its colours change.
	std::vector<uint8_t> bands;
	std::vector<uint8_t> wide;  // wide_background's picture, the screen's size
	vita_art::Image wide_middle;
	const vita_art::Image* wide_of = nullptr;
	const vita_art::Image* backdrop_of = nullptr;
	const uint8_t* wpe_of = nullptr;
	std::vector<int16_t> nearest;  // 5 bits a channel: the nearest colour of `wpe_of`, -1 until needed

	void make_backdrop(const vita_art::Image& picture, const uint8_t* wpe) {
		if (&picture == backdrop_of && wpe == wpe_of) return;
		if (wpe != wpe_of || nearest.empty()) nearest.assign(32768, -1);
		backdrop_of = &picture;
		wpe_of = wpe;
		// The picture in 8x8 blocks, their mean colour, then blurred twice (3x3).
		constexpr int kCell = 8;
		const int gw = std::max(1, picture.width / kCell), gh = std::max(1, picture.height / kCell);
		std::vector<float> grid(size_t(gw) * gh * 3, 0.f), tmp;
		for (int gy = 0; gy != gh; ++gy)
			for (int gx = 0; gx != gw; ++gx) {
				float sum[3] = {0, 0, 0};
				for (int y = gy * kCell; y != gy * kCell + kCell; ++y)
					for (int x = gx * kCell; x != gx * kCell + kCell; ++x) {
						const size_t i = size_t(y) * picture.width + x;
						if (!picture.solid[i]) continue;
						const uint8_t* rgb = wpe + picture.pixels[i] * 4;
						for (int k = 0; k != 3; ++k) sum[k] += rgb[k];
					}
				for (int k = 0; k != 3; ++k) grid[(size_t(gy) * gw + gx) * 3 + k] = sum[k] / (kCell * kCell);
			}
		for (int pass = 0; pass != 2; ++pass) {
			tmp = grid;
			for (int gy = 0; gy != gh; ++gy)
				for (int gx = 0; gx != gw; ++gx)
					for (int k = 0; k != 3; ++k) {
						float sum = 0;
						int n = 0;
						for (int dy = -1; dy <= 1; ++dy)
							for (int dx = -1; dx <= 1; ++dx) {
								const int x = gx + dx, y = gy + dy;
								if (x < 0 || y < 0 || x >= gw || y >= gh) continue;
								sum += tmp[(size_t(y) * gw + x) * 3 + k];
								++n;
							}
						grid[(size_t(gy) * gw + gx) * 3 + k] = sum / float(n);
					}
		}
		// The bands: the picture enlarged to cover the screen, a third of its light.
		bands.assign(size_t(width) * height, 0);
		const float scale = float(width) / float(picture.width), shift = (float(picture.height) * scale - float(height)) / 2;
		for (int y = 0; y != height; ++y)
			for (int x = 0; x != width; ++x) {
				if (x >= x0 && x < x0 + scaled) continue;
				const float px = (float(x) + .5f) / scale / kCell - .5f, py = (float(y) + .5f + shift) / scale / kCell - .5f;
				const int ix = std::max(0, std::min(gw - 1, int(px))), iy = std::max(0, std::min(gh - 1, int(py)));
				const int jx = std::min(gw - 1, ix + 1), jy = std::min(gh - 1, iy + 1);
				const float fx = std::max(0.f, std::min(1.f, px - float(ix))), fy = std::max(0.f, std::min(1.f, py - float(iy)));
				int rgb[3];
				for (int k = 0; k != 3; ++k) {
					const float a = grid[(size_t(iy) * gw + ix) * 3 + k], b = grid[(size_t(iy) * gw + jx) * 3 + k];
					const float c = grid[(size_t(jy) * gw + ix) * 3 + k], d = grid[(size_t(jy) * gw + jx) * 3 + k];
					const float v = (a + (b - a) * fx) * (1 - fy) + (c + (d - c) * fx) * fy;
					rgb[k] = std::max(0, std::min(31, int(v * .35f * 31.f / 255.f + .5f)));
				}
				int16_t& n = nearest[size_t(rgb[0] << 10 | rgb[1] << 5 | rgb[2])];
				if (n < 0) n = vita_art::nearest(wpe, rgb[0] * 255 / 31, rgb[1] * 255 / 31, rgb[2] * 255 / 31);
				bands[size_t(y) * width + x] = uint8_t(n);
			}
	}
};

}  // namespace vita_campaign
