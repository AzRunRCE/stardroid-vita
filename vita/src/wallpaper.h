#pragma once
// The loading screens' wallpapers: the game's own pictures (the title, the victory and
// defeat screens of each race), read from the player's data and widened to the screen:
// 640x480 drawn 1.5 times, the width filling 960 pixels, 176 of the 720 lines left out.
#include "hud/art.h"
#include <memory>
#include <string>

namespace vita_wallpaper {

constexpr const char* kTitle = "glue/title/title.pcx";

// A race's picture (0 Zerg, 1 Terran, 2 Protoss): its victory or its defeat screen.
inline std::string for_race(int race, bool defeat) {
	const char letter = race == 0 ? 'z' : race == 2 ? 'p' : 't';
	return std::string("glue/pal") + letter + (defeat ? "d" : "v") + "/backgnd.pcx";
}

class Wallpaper {
public:
	uint8_t wpe[256 * 4] = {};  // its palette, as a tileset's WPE

	// Fills the canvas with `name`; false (canvas left as it was) when the data lacks it.
	bool draw(vita_art::Canvas& c, const std::string& name) {
		try {
			if (name != loaded) {
				picture.reset(new vita_art::Pcx(vita_art::require(name)));
				loaded = name;
				for (int i = 0; i != 256; ++i) {
					wpe[i * 4] = picture->palette[i * 3];
					wpe[i * 4 + 1] = picture->palette[i * 3 + 1];
					wpe[i * 4 + 2] = picture->palette[i * 3 + 2];
					wpe[i * 4 + 3] = 0;
				}
			}
		} catch (const std::exception&) {
			picture.reset();
			loaded.clear();
			return false;
		}
		const vita_art::Pcx& p = *picture;
		// The title keeps its logo at the top; the others lose as much at the top as at the bottom.
		const int scaled = p.height * c.width / p.width, cut = name == kTitle ? 0 : std::max(0, (scaled - c.height) / 2);
		for (int y = 0; y != c.height; ++y) {
			const int sy = std::min(p.height - 1, (y + cut) * p.width / c.width);
			const uint8_t* from = p.pixels.data() + size_t(sy) * p.stride;
			uint8_t* to = c.pixels + size_t(y) * c.pitch;
			for (int x = 0; x != c.width; ++x) to[x] = from[x * p.width / c.width];
		}
		return true;
	}

private:
	std::unique_ptr<vita_art::Pcx> picture;
	std::string loaded;
};

}  // namespace vita_wallpaper
