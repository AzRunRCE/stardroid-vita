#pragma once
// The original menus' animated buttons: Smacker videos in a loop (glue/mainmenu/single.smk,
// glue/campaign/terr.smk...), and their "on" versions while the button is chosen. Decoded
// one frame at a time as they play (a few frames a second, one buffer each), drawn in the
// screen's palette: the nearest colour where an index differs. `see_through` leaves the
// black of the video out, for the "on" glow laid over the button.
#include "../hud/art.h"
#include "../../../vendor/libsmacker/smacker.h"
#include <cstring>
#include <string>
#include <vector>

namespace vita_campaign {

class GlueVideo {
public:
	GlueVideo() = default;
	GlueVideo(const GlueVideo&) = delete;
	GlueVideo& operator=(const GlueVideo&) = delete;
	~GlueVideo() { close(); }

	// False (nothing drawn) when the data lacks it or cannot be read.
	bool open(const std::string& path, const uint8_t* screen_wpe) {
		close();
		wpe = screen_wpe;
		const vita_art::Bytes bytes = vita_art::read(path);
		if (bytes.size() < 104 || (memcmp(bytes.data(), "SMK2", 4) && memcmp(bytes.data(), "SMK4", 4))) return false;
		handle = smk_open_memory(bytes.data(), (unsigned long)bytes.size());
		if (!handle) return false;
		unsigned long w = 0, h = 0;
		unsigned char scale = 0;
		double us = 66666;
		smk_info_video(handle, &w, &h, &scale);
		smk_info_all(handle, nullptr, &frames, &us);
		smk_enable_all(handle, SMK_VIDEO_TRACK);
		if (!frames || !w || !h || w > 640 || h > 480 || frames > 5000) {
			close();
			return false;
		}
		width = int(w);
		height = int(h);
		interval = std::max(1.0, us / 1000);
		pixels.assign(size_t(width) * height, 0);
		clear.assign(size_t(width) * height, 0);
		current = -1;
		return true;
	}

	void close() {
		if (handle) smk_close(handle);
		handle = nullptr;
		width = height = 0;
		current = -1;
	}

	bool ready() const { return handle != nullptr; }
	double length() const { return handle ? double(frames) * interval : 0; }  // ms, once through
	int w() const { return width; }
	int h() const { return height; }

	// The frame at `ms` since the start (the video loops), at x, y; through `shade` (a darker
	// palette index for each) when given.
	void draw(vita_art::Canvas& c, int x, int y, double ms, bool see_through = false, const uint8_t* shade = nullptr) {
		if (!handle) return;
		const long frame = long(std::max(0.0, ms) / interval) % long(frames);
		if (!seek(frame)) return;
		for (int row = 0; row != height; ++row) {
			const int dy = y + row;
			if (dy < 0 || dy >= c.height) continue;
			const uint8_t* src = pixels.data() + size_t(row) * width;
			const uint8_t* skip = clear.data() + size_t(row) * width;
			uint8_t* dst = c.pixels + size_t(dy) * c.pitch;
			for (int col = std::max(0, -x); col < width && x + col < c.width; ++col)
				if (!see_through || !skip[col]) dst[x + col] = shade ? shade[src[col]] : src[col];
		}
	}

private:
	smk handle = nullptr;
	const uint8_t* wpe = nullptr;
	int width = 0, height = 0;
	unsigned long frames = 0;
	double interval = 66;  // ms per frame
	long current = -1;     // the frame in `pixels`
	std::vector<uint8_t> pixels, clear;  // screen palette indices; whether each is black
	uint8_t palette[768] = {}, remap[256] = {};
	bool known[256] = {}, dark[256] = {};

	bool seek(long frame) {
		if (frame == current) return true;
		if (current < 0 || frame < current) {
			if (smk_first(handle) < 0) return false;
			current = 0;
		}
		while (current < frame) {
			if (smk_next(handle) < 0) return false;
			++current;
		}
		convert();
		return true;
	}

	void convert() {
		const unsigned char* p = smk_get_palette(handle);
		if (memcmp(p, palette, 768)) {
			memcpy(palette, p, 768);
			memset(known, 0, sizeof known);
		}
		const unsigned char* video = smk_get_video(handle);
		for (int i = 0; i != width * height; ++i) {
			const int k = video[i];
			if (!known[k]) {
				const int r = p[k * 3], g = p[k * 3 + 1], b = p[k * 3 + 2];
				const bool same = std::abs(r - wpe[k * 4]) + std::abs(g - wpe[k * 4 + 1]) + std::abs(b - wpe[k * 4 + 2]) <= 6;
				remap[k] = same ? uint8_t(k) : vita_art::nearest(wpe, r, g, b);
				dark[k] = r + g + b <= 24;
				known[k] = true;
			}
			pixels[size_t(i)] = remap[k];
			clear[size_t(i)] = dark[k];
		}
	}
};

}  // namespace vita_campaign
