#pragma once
// The original menu screens ("glue"): 640x480, with a palette of their own (glue/pal*/),
// drawn 1:1 in the middle of the Vita's screen. Their BIN dialogs place the pictures,
// texts and buttons; the fonts take the colours of the palette's tfont.pcx.
#include "../hud/art.h"
#include <memory>

namespace vita_campaign {

using namespace vita_art;

constexpr int kGlueWidth = 640, kGlueHeight = 480;

// A video of a control: its file and where, from the control's corner. Flags: 1 fades in,
// 2 dark while the control is not chosen, 4 in a loop, 8 only while it is chosen (the
// glow, with the caption in the data's language: glue/mainmenu/SingleOnFR.smk).
struct GlueSmk {
	std::string name;
	int x = 0, y = 0;
	unsigned flags = 0;
};

// A control of a BIN dialog, with what the console's Dialog leaves out.
struct GlueWidget {
	int id = 0, type = 0, x = 0, y = 0, w = 0, h = 0;
	int tx = 0, ty = 0, rw = 0, rh = 0;  // where the caption goes inside
	uint32_t flags = 0;
	std::string text;
	std::vector<GlueSmk> videos;  // in the order drawn
	bool contains(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
	// With flag 0x200 a caption starts with its hotkey: "sStart".
	std::string caption() const { return flags & 0x200 && !text.empty() ? text.substr(1) : text; }
};

inline std::vector<GlueWidget> glue_dialog(const Bytes& b) {
	std::vector<GlueWidget> out;
	const auto str = [&](size_t p) {
		std::string s;
		while (p && p < b.size() && b[p]) s += char(b[p++]);
		return s;
	};
	size_t p = u32(b, 66);
	for (int guard = 0; p > 0 && guard != 512; ++guard) {
		if (p + 86 > b.size()) throw std::runtime_error("Invalid dialog");
		GlueWidget w;
		w.x = u16(b, p + 4);
		w.y = u16(b, p + 6);
		w.w = u16(b, p + 12);
		w.h = u16(b, p + 14);
		w.text = str(u32(b, p + 20));
		w.flags = u32(b, p + 24);
		w.id = u16(b, p + 32);
		w.type = int(u32(b, p + 34));
		w.tx = u16(b, p + 70);
		w.ty = u16(b, p + 72);
		w.rw = u16(b, p + 74);
		w.rh = u16(b, p + 76);
		// Its videos: a chain of 30-byte entries (next, flags, file name, x, y).
		for (size_t q = u32(b, p + 66), n = 0; q > 0 && q + 30 <= b.size() && n != 8; q = u32(b, q), ++n) {
			GlueSmk v;
			v.flags = u16(b, q + 4);
			v.name = str(u32(b, q + 10));
			v.x = int16_t(u16(b, q + 18));
			v.y = int16_t(u16(b, q + 20));
			if (!v.name.empty()) w.videos.push_back(v);
		}
		out.push_back(w);
		p = u32(b, p);
	}
	return out;
}

// A glue palette (glue/<name>/) with its background and fonts.
struct GluePalette {
	uint8_t wpe[256 * 4] = {};  // like a tileset's WPE: the screen's palette and Pcx::image's
	Image background;
	std::unique_ptr<Pcx> tint;
	Font tiny, small, dialogue, large, button;
	uint8_t black = 0;

	void load(const std::string& name) {
		const std::string dir = "glue/" + name + "/";
		const Pcx bg(require(dir + "backgnd.pcx"));
		for (int i = 0; i != 256; ++i) {
			wpe[i * 4] = bg.palette[i * 3];
			wpe[i * 4 + 1] = bg.palette[i * 3 + 1];
			wpe[i * 4 + 2] = bg.palette[i * 3 + 2];
			wpe[i * 4 + 3] = 0;
		}
		background = bg.image(wpe, false);
		tint.reset(new Pcx(require(dir + "tfont.pcx")));
		const Bytes gid = read("font/font.gid");
		const auto font = [&](const char* size) {
			return Font(cipher::decode(require(std::string("font/font") + size + ".fnt"), gid), *tint, wpe, 1);
		};
		tiny = font("8");
		small = font("10");
		dialogue = font("14");
		large = font("16");
		button = read("font/font16x.fnt").empty() ? large : font("16x");
		black = nearest(wpe, 0, 0, 0);
	}

	// A widget's caption like the original (NativeGlue.labelCaption): its font, alignment and
	// colour from its flags. `hot`: the button under the pointer or chosen with the pad.
	void label(Canvas& c, const GlueWidget& w, const std::string& text, int left, int top, bool hot = false, bool enabled = true) const {
		const Font& font = w.flags & 0x4000 ? button : (w.flags & 0x800) || w.type == 14 ? large : w.flags & 0x400 ? small : tiny;
		const int width = std::max(1, (w.rw > 0 ? w.rw : w.w) - w.tx), height = std::max(1, (w.rh > 0 ? w.rh : w.h) - w.ty);
		const int align = w.flags & 0x200000 ? 1 : w.flags & 0x400000 ? 2 : 0;
		const int lines = int(font.lines(text, width).size()), text_height = lines * font.height;
		const int y = w.y + w.ty + (w.flags & 0x4000000 ? height - text_height : w.flags & 0x2000000 ? (height - text_height) / 2 : 0);
		font.draw(c, text, left + w.x + w.tx, top + y, width, align, enabled ? hot ? 4 : w.type == 14 ? 3 : 2 : 5);
	}
};

// The part of a canvas at x, y, w x h: drawing there stays inside.
inline Canvas clip(Canvas& c, int x, int y, int w, int h) {
	const int x0 = std::max(0, x), y0 = std::max(0, y);
	const int x1 = std::min(c.width, x + w), y1 = std::min(c.height, y + h);
	return Canvas{c.pixels + size_t(y0) * c.pitch + x0, c.pitch, std::max(0, x1 - x0), std::max(0, y1 - y0)};
}

}  // namespace vita_campaign
