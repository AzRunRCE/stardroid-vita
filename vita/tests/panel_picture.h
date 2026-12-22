#pragma once
// The screen as the host shows it, for the tests: an indexed canvas in its palette, darkened
// if needed, then the cards of panels.h over it; written as a PPM.
#include "../src/panels.h"
#include <fstream>

struct PanelPicture {
	int width, height;
	std::vector<uint8_t> rgb;

	PanelPicture(const uint8_t* pixels, size_t pitch, int w, int h, const uint8_t* wpe, int light = 100) : width(w), height(h), rgb(size_t(w) * h * 3) {
		for (int y = 0; y != h; ++y)
			for (int x = 0; x != w; ++x)
				for (int c = 0; c != 3; ++c) rgb[size_t(y * w + x) * 3 + size_t(c)] = uint8_t(wpe[pixels[size_t(y) * pitch + size_t(x)] * 4 + c] * light / 100);
	}

	void draw(const vita_panels::Card& card) {
		for (int y = 0; y != card.h; ++y)
			for (int x = 0; x != card.w; ++x) {
				const int px = card.x + x, py = card.y + y;
				if (px < 0 || py < 0 || px >= width || py >= height) continue;
				const uint32_t color = card.pixels[size_t(y) * card.w + x], alpha = color >> 24;
				for (int c = 0; c != 3; ++c) {
					uint8_t& v = rgb[size_t(py * width + px) * 3 + size_t(c)];
					v = uint8_t((v * (255 - alpha) + (color >> (8 * c) & 255) * alpha) / 255);
				}
			}
	}

	void save(const std::string& path) const {
		std::ofstream out(path, std::ios::binary);
		out << "P6\n" << width << " " << height << "\n255\n";
		out.write(reinterpret_cast<const char*>(rgb.data()), std::streamsize(rgb.size()));
	}
};
