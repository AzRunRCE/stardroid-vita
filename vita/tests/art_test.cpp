// The loading screens' wallpapers (src/wallpaper.h) drawn from the player's data, and the
// title picture written whole for the LiveArea (vita/livearea.py).
// Usage: art_test DATA_DIR OUTPUT_DIR
// Writes OUTPUT_DIR/wall-title.ppm and wall-<race><v|d>.ppm (960x544, as on the Vita),
// with the loading's caption, and OUTPUT_DIR/title.ppm (the 640x480 picture itself).
#include "../../native/runtime.cpp"
#include "../src/wallpaper.h"
#include "panel_picture.h"
#include <cstdio>
#include <vector>

static int failures = 0;

static void check(bool ok, const std::string& what) {
	printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
	if (!ok) ++failures;
}

static void save_ppm(const std::string& path, const vita_art::Canvas& c, const uint8_t* wpe) {
	FILE* f = fopen(path.c_str(), "wb");
	if (!f) throw std::runtime_error("cannot write " + path);
	fprintf(f, "P6\n%d %d\n255\n", c.width, c.height);
	for (int y = 0; y != c.height; ++y)
		for (int x = 0; x != c.width; ++x) fwrite(wpe + c.pixels[size_t(y) * c.pitch + x] * 4, 1, 3, f);
	fclose(f);
}

int main(int argc, char** argv) {
	setvbuf(stdout, nullptr, _IONBF, 0);
	try {
		if (argc < 3) throw std::runtime_error("usage: art_test DATA_DIR OUTPUT_DIR");
		const std::string data = argv[1], out = argv[2];
		open_archive(0, data + "/StarDat.mpq");
		open_archive(1, data + "/BrooDat.mpq");
		open_archive(2, data + "/Patch_rt.mpq");

		constexpr int kWidth = 960, kHeight = 544;
		std::vector<uint8_t> page(size_t(kWidth) * kHeight, 0);
		vita_art::Canvas canvas{page.data(), kWidth, kWidth, kHeight};
		vita_wallpaper::Wallpaper wallpaper;
		vita_text::language() = vita_text::kFrench;
		vita_campaign::Style blue;
		blue.load_blue();
		vita_panels::Panels panels(blue, kWidth, kHeight);
		vita_panels::Card caption;

		struct Shot { std::string name, picture; };
		std::vector<Shot> shots = {{"title", vita_wallpaper::kTitle}};
		const char* races = "ztp";
		for (int race = 0; race != 3; ++race)
			for (int defeat = 0; defeat != 2; ++defeat)
				shots.push_back({std::string(1, races[race]) + (defeat ? "d" : "v"), vita_wallpaper::for_race(race, defeat != 0)});
		for (const auto& shot : shots) {
			std::fill(page.begin(), page.end(), uint8_t(0));
			const bool drawn = wallpaper.draw(canvas, shot.picture);
			check(drawn, "wallpaper " + shot.picture);
			if (!drawn) continue;
			int lit = 0;  // a picture, not a black page
			for (uint8_t i : page) lit += wallpaper.wpe[i * 4] + wallpaper.wpe[i * 4 + 1] + wallpaper.wpe[i * 4 + 2] > 60;
			check(lit > int(page.size() / 4), "  more than a quarter of it lit (" + std::to_string(lit * 100 / int(page.size())) + "%)");
			panels.caption(caption, vita_text::tr("Loading"), shot.name == "title" ? "" : "The Lost Temple");
			PanelPicture picture(page.data(), kWidth, kWidth, kHeight, wallpaper.wpe);
			picture.draw(caption);
			picture.save(out + "/wall-" + shot.name + ".ppm");
		}
		check(!wallpaper.draw(canvas, "glue/nothing/here.pcx"), "a missing picture draws nothing");
		check(wallpaper.draw(canvas, vita_wallpaper::kTitle), "  and the next one draws again");

		// The title, whole.
		const vita_art::Pcx title(vita_art::require(vita_wallpaper::kTitle));
		check(title.width == 640 && title.height == 480, "title 640x480");
		std::vector<uint8_t> wpe(1024);
		for (int i = 0; i != 256; ++i)
			for (int k = 0; k != 3; ++k) wpe[i * 4 + k] = title.palette[i * 3 + k];
		std::vector<uint8_t> pixels(title.pixels);
		save_ppm(out + "/title.ppm", vita_art::Canvas{pixels.data(), title.stride, title.width, title.height}, wpe.data());
	} catch (const std::exception& error) {
		printf("ERROR %s\n", error.what());
		return 2;
	}
	printf("%d failures\n", failures);
	return failures != 0;
}
