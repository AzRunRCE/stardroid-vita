#pragma once
// The look of our own screens (the lists, a game's three steps, the pause and the notices in
// the game): the palette and fonts of the original's multiplayer screens, and the frames of
// their buttons (glue/palnl/dlg.grp), stretched to any size.
#include "glue.h"
#include <algorithm>

namespace vita_campaign {

// A button that cannot be pressed, one that can, the one lit; and lit with half the light,
// for the panes.
enum FrameKind { kOffFrame, kOnFrame, kLitFrame, kPaneFrame };
// The pad's buttons, and two arrows.
enum Sign { kCrossSign, kCircleSign, kTriangleSign, kSquareSign, kLeftSign, kRightSign };

struct Style : GluePalette {
	uint8_t dark[256] = {}, dim[256] = {};  // each colour with a quarter, and less than half, of its light
	uint8_t bar = 0;                        // behind the line chosen
	uint8_t highlight = 0, grey = 0;
	uint8_t line[4] = {};                   // the thin lines' colours, from the brightest
	Image dialog[9];                        // the original dialogs' frame
	Image button[4][3];                     // by FrameKind: left, middle, right

	// `light`: the colour of the thin lines, `behind`: of the bar.
	void load(const std::string& name, const int (&light)[3], const int (&behind)[3]) {
		GluePalette::load(name);
		for (int i = 0; i != 256; ++i) {
			dark[i] = nearest(wpe, wpe[i * 4] / 4, wpe[i * 4 + 1] / 4, wpe[i * 4 + 2] / 4);
			dim[i] = nearest(wpe, wpe[i * 4] * 2 / 5, wpe[i * 4 + 1] * 2 / 5, wpe[i * 4 + 2] * 2 / 5);
		}
		highlight = nearest(wpe, 0x50, 0xd0, 0x50);
		grey = nearest(wpe, 0x90, 0x90, 0xa0);
		bar = nearest(wpe, behind[0], behind[1], behind[2]);
		for (int k = 0; k != 4; ++k) {
			static const int kLight[4] = {150, 100, 62, 38};  // %
			line[k] = nearest(wpe, std::min(255, light[0] * kLight[k] / 100), std::min(255, light[1] * kLight[k] / 100), std::min(255, light[2] * kLight[k] / 100));
		}
		const Bytes b = read("glue/" + name + "/dlg.grp");
		for (int i = 0; i != 9; ++i) dialog[i] = grp(b, 35 + i, nullptr, true);
		for (int i = 0; i != 9; ++i) button[i / 3][i % 3] = grp(b, 103 + i, nullptr, true);
		for (int i = 0; i != 3; ++i) {
			button[kPaneFrame][i] = button[kLitFrame][i];
			for (auto& p : button[kPaneFrame][i].pixels) p = nearest(wpe, wpe[p * 4] * 45 / 100, wpe[p * 4 + 1] * 45 / 100, wpe[p * 4 + 2] * 55 / 100);
		}
	}

	// The multiplayer screens' palette, its two greens made light blue (3) and white (4).
	void load_blue() {
		load("palnl", {40, 96, 220}, {38, 38, 110});
		for (int i = 0; i != 256; ++i)  // behind the texts: darker, a little blue
			dark[i] = nearest(wpe, wpe[i * 4] / 8, wpe[i * 4 + 1] / 8, 10 + wpe[i * 4 + 2] / 7);
		static const int kRamps[2][4][3] = {{{120, 190, 252}, {80, 128, 196}, {44, 72, 120}, {24, 28, 60}},
			{{255, 255, 255}, {198, 210, 236}, {124, 136, 176}, {48, 48, 68}}};
		for (int r = 0; r != 2; ++r)
			for (int k = 0; k != 4; ++k) {
				const size_t at = size_t(r + 1) * 8 + size_t(k) + 1;
				if (at < tint->pixels.size()) tint->pixels[at] = nearest(wpe, kRamps[r][k][0], kRamps[r][k][1], kRamps[r][k][2]);
			}
	}

	// Stretched from the pieces' middle.
	void frame(Canvas& c, int kind, int x, int y, int w, int h) const {
		const Image* p = button[kind];
		if (!p[0] || !p[1] || !p[2]) return c.frame(x, y, w, h, grey);
		const int half = p[0].height / 2, lw = p[0].width, rw = p[2].width;
		for (int row = 0; row != h; ++row) {
			const int from = row < half ? row : row >= h - half ? p[0].height - (h - row) : half;
			if (from < 0) continue;
			p[0].draw(c, x, y + row, 0, from, lw, from + 1);
			p[2].draw(c, x + w - rw, y + row, 0, from, rw, from + 1);
			const uint8_t* solid = p[1].solid.data() + size_t(from) * p[1].width;
			if (std::none_of(solid, solid + p[1].width, [](uint8_t v) { return v != 0; })) continue;
			for (int col = lw; col < w - rw; col += p[1].width) p[1].draw(c, x + col, y + row, 0, from, std::min(p[1].width, w - rw - col), from + 1);
		}
	}

	// Centred on x, y: 11 pixels.
	static void sign(Canvas& c, int which, int x, int y, uint8_t color) {
		static const char* const kSigns[6][11] = {
			{"##.......##", "###.....###", ".###...###.", "..###.###..", "...#####...", "....###....", "...#####...", "..###.###..", ".###...###.", "###.....###", "##.......##"},
			{"...#####...", "..#######..", ".###...###.", "###.....###", "##.......##", "##.......##", "##.......##", "###.....###", ".###...###.", "..#######..", "...#####..."},
			{".....#.....", "....###....", "....###....", "...##.##...", "...##.##...", "..##...##..", "..##...##..", ".##.....##.", ".##.....##.", "###########", "###########"},
			{"###########", "###########", "##.......##", "##.......##", "##.......##", "##.......##", "##.......##", "##.......##", "##.......##", "###########", "###########"},
			{"......#....", ".....##....", "....###....", "...####....", "..#####....", ".######....", "..#####....", "...####....", "....###....", ".....##....", "......#...."},
			{"....#......", "....##.....", "....###....", "....####...", "....#####..", "....######.", "....#####..", "....####...", "....###....", "....##.....", "....#......"},
		};
		for (int row = 0; row != 11; ++row)
			for (int col = 0; col != 11; ++col)
				if (kSigns[which][row][col] == '#') c.fill(x - 5 + col, y - 5 + row, 1, 1, color);
	}
};

}  // namespace vita_campaign
