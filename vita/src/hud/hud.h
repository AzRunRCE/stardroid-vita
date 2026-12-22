// The classic in-game console, drawn by the CPU into the indexed canvas after the
// engine's own frame: port of the Android NativeHud. The original layout is 640x480;
// on a wider or taller screen the console sits at the bottom and its middle is extended.
// Needs native/runtime.cpp and the tables prepare.py writes in native-engine/.
#pragma once
#include "art.h"
#include "portrait.h"
#include "../text.h"
#include "vita_commands.h"
#include <algorithm>
#include <iterator>
#include <map>
#include <memory>

namespace vita_hud {

using namespace vita_art;
using Fields = std::vector<std::string>;

inline Fields split(const std::string& s, char separator) {
	Fields out;
	size_t from = 0;
	for (;;) {
		const size_t at = s.find(separator, from);
		out.push_back(s.substr(from, at == std::string::npos ? std::string::npos : at - from));
		if (at == std::string::npos) return out;
		from = at + 1;
	}
}

// A text the engine gives every frame, split again only when it changes: the console
// allocated some 200 times a frame with a unit selected, and the Vita's allocator is slow.
struct Parsed {
	std::string text;
	Fields lines;              // split at the separator: never empty
	std::vector<Fields> rows;  // with '\n' as the separator, each line split at tabs
	bool valid = false;

	void read(const char* s, char separator) {
		if (valid && text == s) return;
		valid = true;
		text = s;
		lines = split(text, separator);
		rows.clear();
		if (separator == '\n')
			for (const auto& line : lines) rows.push_back(split(line, '\t'));
	}
};

inline int number(const Fields& a, size_t i, int fallback) {
	if (i >= a.size() || a[i].empty()) return fallback;
	char* end = nullptr;
	const long v = strtol(a[i].c_str(), &end, 10);
	return end && *end == 0 ? int(v) : fallback;
}

inline bool starts(const std::string& s, const char* prefix) { return s.rfind(prefix, 0) == 0; }

// Something on the console that a touch or the pointer can press.
struct Hit {
	int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
	std::shared_ptr<const Fields> command;  // a command of the card: shared, a copy allocates nothing
	int slot = -1, cancel = -1, select_unit = -1, unload = -1;
	bool more = false, terrain = false, menu = false;
	bool contains(int x, int y) const { return x >= x0 && x < x1 && y >= y0 && y < y1; }
	const Fields& fields() const {
		static const Fields none;
		return command ? *command : none;
	}
};

class Hud {
	static constexpr int kWorldBottom = 376, kConsoleTop = 300;  // in the 640x480 layout

	int width, height, extra, oy;  // added width; how far down the 640x480 layout is drawn
	int race = 1;
	const uint8_t* wpe = nullptr;
	std::unique_ptr<Pcx> font_colors, icon_tint;
	uint8_t tint_colors[256] = {};  // ticon.pcx's palette in game palette indices
	Font small, tiny, large, shadow_font;
	Image layer, overlay, progress_empty, progress_full;
	Portrait portrait;
	std::vector<std::vector<std::pair<int, int>>> spans;  // solid runs of each console row
	Bytes command_grp, frame_grp;
	std::unique_ptr<Dialog> production, command_layout;
	std::vector<std::string> names;
	Image resources[2], supply[3], dialog_buttons[5];
	std::map<int, Image> frames, icons;
	uint8_t black = 0, glass = 0, edge = 0, edge_dark = 0, light = 0, grey = 0;
	std::vector<Hit> hits;
	std::string previous_card;
	Parsed q_resources, q_card, q_details, q_wires, q_status, q_cargo, q_error;  // text_query 1, 0, 4, 3, 2, 14, 8
	std::vector<const Fields*> detail_rows;
	std::vector<std::string> error_lines;
	// The last card's command slots, made again when the card, unit type, mode or page changes.
	std::vector<Hit> bound;
	std::string bound_card;
	int bound_type = 0, bound_mode = 0, bound_page = 0;
	bool bound_valid = false;
	int hidden_key[6] = {}, hidden_row = 0;  // hidden_from's last answer
	bool hidden_valid = false;
	std::vector<uint8_t> minimap_saved;
	int error_number = -1;
	double error_until = 0;
	std::string error;

	int Y(int y) const { return y + oy; }  // a console row of the 640x480 layout, on screen

	const Image& frame(int id) {
		auto it = frames.find(id);
		if (it == frames.end()) it = frames.emplace(id, grp(frame_grp, id)).first;
		return it->second;
	}

	// A command icon in one of the ticon.pcx colour ramps (0 normal, 1 disabled, 2 active, 5 upgrade).
	// As on Android, its colours are those of ticon.pcx's own palette: the disabled ramp's greys
	// are other colours at the same indices of the game palette.
	const Image& icon(int id, int ramp) {
		static const Image none;
		if (id < 0) return none;
		const int key = id * 8 + ramp;
		auto it = icons.find(key);
		if (it == icons.end()) {
			uint8_t remap[256];
			memcpy(remap, tint_colors, 256);
			for (int i = 0; i != 16; ++i) {
				const size_t at = size_t(ramp) * 16 + size_t(i);
				if (at < icon_tint->pixels.size()) remap[i] = tint_colors[icon_tint->pixels[at]];
			}
			it = icons.emplace(key, grp(command_grp, id, remap, false, true)).first;
		}
		return it->second;
	}

	std::string string(int index, const char* fallback) const {
		return index >= 0 && index < int(names.size()) && !names[size_t(index)].empty() ? names[size_t(index)] : fallback;
	}

	static int lookup(const vita_commands::Named* table, size_t count, const std::string& name) {
		for (size_t i = 0; i != count; ++i) if (name == table[i].name) return table[i].value;
		return -1;
	}

	static int lookup(const vita_commands::Numbered* table, size_t count, int key) {
		for (size_t i = 0; i != count; ++i) if (table[i].key == key) return table[i].value;
		return -1;
	}

	void add(Hit hit) { hits.push_back(std::move(hit)); }

	Hit box(int x, int y, int w, int h) const {
		Hit hit;
		hit.x0 = x;
		hit.y0 = y;
		hit.x1 = x + w;
		hit.y1 = y + h;
		return hit;
	}

	// ---- the static console, built once: the 640 pixel original with its middle repeated
	void build_layer(const Image& console) {
		layer.resize(width, 480 - kConsoleTop);
		const auto copy = [&](int from_x, int to_x, int dest, bool mirror) {
			const int w = to_x - from_x;
			for (int y = 0; y != layer.height; ++y)
				for (int x = 0; x != w; ++x) {
					const int sx = from_x + (mirror ? w - 1 - x : x), d = dest + x;
					if (d < 0 || d >= width) continue;
					const size_t s = size_t(y + kConsoleTop) * console.width + sx, o = size_t(y) * width + d;
					layer.pixels[o] = console.pixels[s];
					layer.solid[o] = console.solid[s];
				}
		};
		copy(0, 216, 0, false);
		for (int offset = 0; offset < extra;) {
			const int pair = std::min(128, extra - offset), half = pair / 2;
			for (int x = 0; x != half; ++x) {
				const int sx = 216 + x * 64 / std::max(1, half);
				copy(sx, sx + 1, 216 + offset + x, false);
				copy(sx, sx + 1, 216 + offset + pair - 1 - x, false);
			}
			offset += pair;
		}
		copy(216, 640, 216 + extra, false);
		// The portrait's opening is black: behind the portrait, and when there is none.
		for (int y = 0; y != 56; ++y)
			for (int x = 0; x != 60; ++x) {
				const size_t o = size_t(410 - kConsoleTop + y) * width + 413 + extra + x;
				layer.pixels[o] = black;
				layer.solid[o] = 1;
			}
		spans.assign(size_t(layer.height), {});
		for (int y = 0; y != layer.height; ++y)
			for (int x = 0; x < width;) {
				if (!layer.solid[size_t(y) * width + x]) { ++x; continue; }
				const int start = x;
				while (x < width && layer.solid[size_t(y) * width + x]) ++x;
				spans[size_t(y)].push_back({start, x - start});
			}
	}

	// The first screen row from which the console hides every pixel down to the bottom: its
	// opaque pixels, and the minimap's box (map), which the engine fills and frames each frame.
	// The engine does not draw the world there (prepare.py stop_above_console): the console
	// draws nothing that reads what is under it.
	int hidden_from(const Canvas& c, bool map, int mx, int my, int mw, int mh) {
		const int key[6] = {map, mx, my, mw, mh, c.width};
		if (hidden_valid && std::equal(key, key + 6, hidden_key)) return hidden_row;
		int y = c.height;
		for (; y > 0; --y) {
			const int row = y - 1, ly = row - Y(kConsoleTop);
			if (ly < 0 || ly >= layer.height) break;
			const bool in_map = map && row >= my && row < my + mh;
			bool covered = true;
			for (int x = 0; x != c.width && covered; ++x)
				covered = (x < width && layer.solid[size_t(ly) * width + x]) || (in_map && x >= mx && x < mx + mw);
			if (!covered) break;
		}
		std::copy(key, key + 6, hidden_key);
		hidden_valid = true;
		hidden_row = y;
		return y;
	}

	void draw_layer(Canvas& c) {
		for (int y = 0; y != layer.height; ++y) {
			const int dy = Y(kConsoleTop) + y;
			if (dy < 0 || dy >= c.height) continue;
			uint8_t* dst = c.pixels + size_t(dy) * c.pitch;
			const uint8_t* src = layer.pixels.data() + size_t(y) * width;
			for (auto& run : spans[size_t(y)]) memcpy(dst + run.first, src + run.first, size_t(run.second));
		}
	}

	// ---- top right: minerals, gas, supply
	void draw_resources(Canvas& c) {
		q_resources.read(text_query(1), '\t');
		const Fields& resource = q_resources.lines;
		const int left = width - 204, top = 2;
		for (int i = 0; i != 2; ++i) {
			resources[i].draw(c, left + i * 68, top);
			small.draw(c, resource.size() > size_t(i) ? resource[size_t(i)] : "", left + 16 + i * 68, top, 50, 0, 7);
		}
		const int mask = number(resource, 4, 1 << race);
		const int order[3] = {race, (race + 1) % 3, (race + 2) % 3};
		int row = 0;
		for (int r : order) {
			if (!(mask & 1 << r)) continue;
			const int used = number(resource, size_t(5 + r * 2), number(resource, 2, 0));
			const int available = number(resource, size_t(6 + r * 2), number(resource, 3, 0));
			const int y = top + row++ * 18;
			supply[r].draw(c, left + 136, y);
			small.draw(c, std::to_string(used) + "/" + std::to_string(available), left + 152, y, 50, 0, used > available ? 6 : 7);
		}
	}

	static int health_color(const std::string& life) {
		const Fields hp = split(life, '/');
		if (hp.size() < 2) return 7;
		const int percent = number(hp, 0, 0) * 100 / std::max(1, number(hp, 1, 1));
		return percent > 66 ? 7 : percent >= 33 ? 3 : 6;
	}

	// ---- one or several selected units
	void draw_selection(Canvas& c, int type, const Fields& title, const Parsed& details) {
		const std::string& details_text = details.text;
		const Fields& wires = q_wires.lines;  // read by draw()  // one empty line when nothing is selected
		int count = 0;
		for (auto& w : wires) count += !w.empty();
		if (count == 0) return;
		const int box_size = value_query(6, 0);
		const float wire_x = 168 + extra * .4f;
		const int name_x = int(240 + extra * .6f);
		const int columns = (count + 1) / 2;
		const float gap = std::min(18.f, 3 + extra * .04f), group = columns * 33 + (columns - 1) * gap;
		const float start = extra > 0 ? 168 + (213 + extra - group) / 2 : 168;
		for (int i = 0; i != count; ++i) {
			const Fields& wire = q_wires.rows[size_t(i)];
			const int x = int(count == 1 ? wire_x : start + (i % columns) * (33 + gap));
			const int y = Y(count == 1 ? 388 : 396 + i / columns * 37);
			if (count > 1) frame(number(wire, 6, 13)).draw(c, x, y);
			if (g_ui->render_wireframe(size_t(i)) && g_ui->wire_indexed.size() == size_t(box_size * box_size))
				draw_indexed(c, g_ui->wire_indexed.data(), box_size, box_size, x, y);
			Hit hit = box(x, y, box_size, box_size);
			hit.select_unit = number(wire, 0, -1);
			add(hit);
		}
		if (count != 1) return;
		small.draw(c, type >= 0 && type < 228 ? string(type, title[0].c_str()) : title[0], name_x, Y(388), 152, 1, 2);
		const Fields& values = details.rows[0];  // the first line's fields
		std::string life = title.size() > 1 ? title[1] : "";
		if (starts(life, "HP ")) life = life.substr(3);
		const int color = health_color(life);
		life = std::string(1, char(color)) + life;
		if (!details_text.empty() && number(values, 1, -1) >= 0)
			life = "\x02" + values[1] + "/" + values[2] + " " + life;
		tiny.draw(c, life, int(200 + extra * .4f), Y(452), 0, 1, color);
		std::string second = title.size() > 2 ? title[2] : "";
		const bool amount = starts(second, "Gas") || starts(second, "Minerals");
		if (!details_text.empty() && !amount)
			second = number(values, 3, -1) >= 0 ? "\x10" + values[3] + "/" + values[4] : "";
		if (amount) {
			const size_t digits = second.find_first_of("0123456789");
			second = (starts(second, "Gas") ? "Vespene Gas: " : "Minerals: ") + (digits == std::string::npos ? "" : second.substr(digits));
			small.draw(c, second, name_x, Y(434), 152, 1, 2);
		} else tiny.draw(c, second, int(160 + extra * .4f), Y(464), 80, 1, 2);
		std::string status = title.size() > 3 ? title[3] : "";
		if (!details_text.empty() && number(values, 6, 0) != 0)
			status += (status.empty() ? "" : "\x02 - ") + std::string("\x03") + string(830, "Detector");
		if (!status.empty()) {
			const Font& font = small.measure(status) <= 152 ? small : tiny;
			while (status.size() > 3 && font.measure(status + "...") > 152) status.pop_back();
			if (font.measure(status) > 152) status += "...";
			font.draw(c, status, name_x, Y(403), 152, 1, 2);
		}
	}

	// Index 0 is see-through. Edges cut once per row; four transparent pixels skipped at once.
	void draw_indexed(Canvas& c, const uint8_t* pixels, int w, int h, int x, int y, int stride = 0) {
		if (!stride) stride = w;
		const int col0 = std::max(0, -x), col1 = std::min(w, c.width - x);
		if (col0 >= col1) return;
		for (int row = 0; row != h; ++row) {
			const int dy = y + row;
			if (dy < 0 || dy >= c.height) continue;
			const uint8_t* src = pixels + size_t(row) * stride;
			uint8_t* dst = c.pixels + size_t(dy) * c.pitch + x;
			int col = col0;
			for (; col + 4 <= col1; col += 4) {
				uint32_t v;
				memcpy(&v, src + col, 4);
				if (v == 0) continue;
				for (int k = col; k != col + 4; ++k) if (src[k]) dst[k] = src[k];
			}
			for (; col < col1; ++col) if (src[col]) dst[col] = src[col];
		}
	}

	// ---- what a building is making
	void draw_production(Canvas& c, const Fields& fields, int x, int y) {
		const int kind = value_query(3, 0), target = value_query(4, 0);
		const bool merging = kind == 5, morph = kind == 4 || merging;
		const int label = morph && target < 0 ? 65506 : 65521;
		const int bar = morph && target < 0 ? 13 : kind == 2 ? 14 : kind == 3 ? 16 : 7;
		const Widget* l = production->get(label);
		const Widget* b = production->get(bar);
		const int type = value_query(1, 0);
		int unit_race = value_query(5, 0);
		if (unit_race < 0 || unit_race > 2) unit_race = race;
		const int label_index = morph ? 798 + unit_race : kind == 2 || kind == 3 ? -1 : (type == 160 || type == 167 ? 770 : 773) + unit_race;
		const std::string title = merging ? "Summoning" : type == 36 || type == 59 || type == 97 ? "Morphing"
			: string(label_index, kind == 2 ? "Researching" : kind == 3 ? "Upgrading" : "Building");
		if (l) small.draw(c, title, x + l->x, y + l->y, l->w, 1, 2);
		if (b) {
			progress_empty.draw(c, x + b->x, y + b->y);
			const int percent = std::max(0, std::min(100, number(fields, 0, 0)));
			const int w = 2 + (progress_full.width - 4) * percent / 100;
			progress_full.draw(c, x + b->x, y + b->y, 0, 0, w, progress_full.height);
		}
		const int n = morph ? (target >= 0 ? 1 : 0) : kind == 1 ? 5 : 1;
		for (int i = 0; i != n; ++i) {
			const Widget* w = production->get(i + 2);
			if (!w) continue;
			frame(i == 0 || i == 4 ? 2 : 4).draw(c, x + w->x, y + w->y);
			const int id = i == 0 ? value_query(2, 0) : value_query(4, i);
			if (id >= 0) {
				icon(id, 0).draw(c, x + w->x, y + w->y + 1);
				if (kind == 1) tiny.draw(c, std::to_string(i + 1), x + w->x + 2, y + w->y + 2, 0, 0, i == 0 ? 3 : 2);
				Hit hit = box(x + w->x, y + w->y, w->w, w->h);
				hit.cancel = i;
				add(hit);
			} else if (kind == 1) {
				const Image& digit = frame(i + 6);
				digit.draw(c, x + w->x + 18 - digit.width / 2, y + w->y + 18 - digit.height / 2);
			}
		}
		if (kind == 1)
			if (const Widget* link = production->get(8)) frame(11).draw(c, x + link->x, y + link->y, 0, 0, link->w, link->h);
	}

	// ---- passengers of a transport
	void draw_cargo(Canvas& c, const Parsed& cargo) {
		size_t rows = cargo.lines.size();
		while (rows && cargo.lines[rows - 1].empty()) --rows;  // without the empty last lines
		if (!rows) return;
		const int capacity = number(cargo.rows[0], 6, 8);
		int four = capacity < 7 ? 20 : 18, two = capacity < 7 ? 22 : 21, one = capacity < 7 ? 27 : 25;
		for (int space : {4, 2, 1})
			for (size_t i = 0; i < std::min<size_t>(8, rows); ++i) {
				const Fields& data = cargo.rows[i];
				if (number(data, 4, 1) != space) continue;
				const Widget* w = production->get(space == 4 ? four : space == 2 ? two : one);
				four += space / 4;
				two += space / 2;
				one += space;
				if (!w) continue;
				const int x = int(138 + extra * .6f) + w->x, y = Y(388) + w->y;
				frame(number(data, 5, 13)).draw(c, x, y);
				const int ww = space == 4 ? 64 : 32, hh = space == 1 ? 32 : 64;
				if (g_ui->render_cargo_wireframe(i) && g_ui->wire_indexed.size() == 64 * 64)
					draw_indexed(c, g_ui->wire_indexed.data(), ww, hh, x + (w->w - ww) / 2, y + (w->h - hh) / 2, 64);
				Hit hit = box(x, y, w->w, w->h);
				hit.unload = number(data, 0, -1);
				add(hit);
			}
	}

	static int order(const std::string& s) { return s == "armor" ? 0 : s == "shield" ? 1 : s == "weapon" ? 2 : 3; }

	// ---- kills, weapons and armour, or supply for a supply provider
	void draw_details(Canvas& c, const Parsed& details) {
		const std::string& raw = details.text;
		if (raw.empty()) return;
		const Fields& lines = details.lines;
		const Fields& data = details.rows[0];
		const bool building = number(data, 5, 0) != 0, provides = number(data, 7, 0) > 0 && number(data, 11, 0) == 0;
		const int x = int(242 + extra * .6f);
		if (provides) {
			const int r = number(data, 10, race);
			const int ids[4] = {820 + r, 814 + r, 817 + r, 823 + r};
			const char* labels[4] = {"Used:", "Provided:", "Total:", "Max:"};
			const int values[4] = {number(data, 8, 0), number(data, 7, 0), number(data, 9, 0), 200};
			for (int i = 0; i != 4; ++i)
				tiny.draw(c, string(ids[i], labels[i]) + " " + std::to_string(values[i]), int(281 + extra * .6f), Y(418 + i * 14), 111, 1, 2);
		}
		const bool armed = raw.find("\nweapon\t") != std::string::npos || raw.find("\nammo\t") != std::string::npos;
		if (!building && !provides && armed)
			small.draw(c, "Kills: " + (data.empty() ? std::string("0") : data[0]), int(240 + extra * .6f), Y(418), 152, 1, 2);
		if (building && raw.find("\nweapon\t") == std::string::npos) return;
		std::vector<const Fields*>& rows = detail_rows;
		rows.clear();
		for (size_t i = 1; i < lines.size(); ++i) {
			if (lines[i].empty()) continue;
			const Fields& a = details.rows[i];
			if (building && a[0] == "armor") continue;
			rows.push_back(&a);
		}
		// Sorted in place, the same order as std::stable_sort, without its buffer.
		for (size_t k = 1; k < rows.size(); ++k) {
			const Fields* moving = rows[k];
			size_t j = k;
			for (; j > 0 && order((*moving)[0]) < order((*rows[j - 1])[0]); --j) rows[j] = rows[j - 1];
			rows[j] = moving;
		}
		int i = 0;
		for (const Fields* row : rows) {
			const Fields& a = *row;
			if (provides && a[0] != "armor") continue;
			if (i == 4) break;
			icon(number(a, 1, -1), 5).draw(c, x + i * 39, Y(440));
			frame(12).draw(c, x + i * 39, Y(439));
			tiny.draw(c, a.size() > 2 ? a[2] : "", x + i * 39 + 22, Y(466), 12, 2, 2);
			++i;
		}
	}

	// ---- the command card: the slot of every command, as in the original layout
	const std::vector<Hit>& bindings(const Parsed& card, int type, const std::string& title) {
		const int mode = value_query(0, 0);
		if (!bound_valid || bound_card != card.text || bound_type != type || bound_mode != mode || bound_page != page) {
			bound = make_bindings(card.lines, type, title);  // may set page back to 0
			bound_valid = true;
			bound_card = card.text;
			bound_type = type;
			bound_mode = mode;
			bound_page = page;
		}
		return bound;
	}

	std::vector<Hit> make_bindings(const Fields& lines, int type, const std::string& title) {
		std::string signature;
		for (size_t i = 1; i < lines.size(); ++i) signature += lines[i] + "\n";
		if (signature != previous_card) {
			page = 0;
			previous_card = signature;
		}
		std::vector<Fields> commands;
		const bool worker = type == 7 || type == 41 || type == 64;
		for (size_t i = 1; i < lines.size(); ++i) {
			Fields f = split(lines[i], '\t');
			if (f.size() < 3) continue;
			if (worker && (f[1] == "Patrol" || starts(f[1], "Hold"))) continue;
			commands.push_back(f);
		}
		const bool build = title == "Build" || title == "Advanced Build";
		if ((build || value_query(0, 0) == 2)
				&& std::none_of(commands.begin(), commands.end(), [](const Fields& a) { return a[0] == "\x1b"; }))
			commands.push_back({"\x1b", "Cancel", "1", "-1"});
		const int pages = commands.size() > 9 ? int(commands.size() + 7) / 8 : 1;
		bool used[9] = {};
		if (pages > 1) {
			const size_t from = size_t(page % pages) * 8;
			commands = std::vector<Fields>(commands.begin() + long(from), commands.begin() + long(std::min(from + 8, commands.size())));
			used[8] = true;
		}
		using namespace vita_commands;
		std::vector<int> positions(commands.size(), -1);
		for (size_t i = 0; i != commands.size(); ++i) {
			const Fields& f = commands[i];
			int slot = -1;
			if (pages == 1) {
				if (f[0] == "\x1b") slot = 8;
				else if (build) slot = lookup(kBuildSlots, std::size(kBuildSlots), number(f, 3, -1));
				else if (number(f, 11, -1) >= 0) slot = lookup(kUpgradeSlots, std::size(kUpgradeSlots), number(f, 11, -1));
				else if (number(f, 12, -1) >= 0) slot = lookup(kResearchSlots, std::size(kResearchSlots), number(f, 12, -1));
				else {
					slot = lookup(kSlots, std::size(kSlots), f[1]);
					if (f[1] == "Set Rally Point" && type >= 130 && type <= 133) slot = 1;
					if (slot < 0)
						for (auto& t : kTraining) if (t.type == type && t.unit == number(f, 3, -1)) slot = t.slot;
					slot = override_slot(type, f[1], slot);
				}
			}
			if (slot >= 0 && slot < 9 && !used[slot]) {
				positions[i] = slot;
				used[slot] = true;
			}
		}
		for (auto& p : positions)
			if (p < 0)
				for (int j = 0; j != 9; ++j)
					if (!used[j]) {
						p = j;
						used[j] = true;
						break;
					}
		std::vector<Hit> out;
		for (size_t i = 0; i != commands.size(); ++i) {
			if (positions[i] < 0) continue;
			Hit hit;
			hit.slot = positions[i];
			hit.command = std::make_shared<const Fields>(commands[i]);
			out.push_back(hit);
		}
		if (pages > 1) {
			Hit more;
			more.slot = 8;
			more.more = true;
			out.push_back(more);
		}
		return out;
	}

	// CommandSlots.java: positions one label-to-slot table cannot give.
	static int override_slot(int type, const std::string& label, int normal) {
		if (type == 116) {
			if (label == "Terran Covert Ops" || label == "Covert Ops") return 6;
			if (label == "Terran Physics Lab" || label == "Physics Lab") return 7;
		}
		const bool cloak = label == "Cloak" || label == "Decloak";
		if (type == 1 || type == 16 || type == 99 || type == 100 || type == 104) {
			if (cloak) return 6;
			if (label == "Lockdown") return 7;
		}
		if ((type == 46 || type == 52) && (label == "Burrow" || label == "Unburrow")) return 5;
		if (type == 51) {
			if (cloak) return 6;
			if (label == "Psionic Storm") return 8;
			if (label == "Ensnare") return 7;
			if (label == "Consume") return 5;
		}
		return normal;
	}

	Hit slot_box(int slot) const {
		const Widget* w = command_layout->get(slot + 1);
		if (!w) return box(0, 0, 0, 0);
		return box(width - 144 + w->x, Y(354 + w->y), w->w, w->h);
	}

	void draw_commands(Canvas& c, const Parsed& card, int type, const std::string& title) {
		for (Hit hit : bindings(card, type, title)) {
			const Hit button = slot_box(hit.slot);
			const int x = button.x0, y = button.y0;
			frame(0).draw(c, x, y);
			if (hit.more) tiny.draw(c, "More", x, y + 10, 36, 1, 3);
			else {
				const Fields& f = hit.fields();
				int id = number(f, 10, number(f, 3, -1));
				if (id < 0) id = lookup(vita_commands::kOrderIcons, std::size(vita_commands::kOrderIcons), f[1]);
				int builder = value_query(5, 0);
				if (builder < 0 || builder > 2) builder = race;
				static const int build_icons[3] = {257, 234, 272}, advanced_icons[3] = {258, 235, 273};
				if (f[1] == "Build") id = build_icons[builder];
				if (f[1] == "Advanced") id = advanced_icons[builder];
				const Image& image = icon(id, f[2] == "0" ? 1 : number(f, 9, 0) == 1 ? 2 : 0);
				if (image) image.draw(c, x, y);
				else tiny.draw(c, f[1], x + 2, y + 8, 34, 1, 3);
			}
			if (hit.slot == highlighted) {
				const bool disabled = !hit.more && hit.fields()[2] == "0";
				c.frame(x + 1, y + 1, 35, 35, disabled ? grey : light);
				c.frame(x, y, 37, 37, disabled ? grey : light);
			}
			hit.x0 = x;
			hit.y0 = y;
			hit.x1 = x + 36;
			hit.y1 = y + 34;
			add(hit);
		}
	}

	// ---- the description of the highlighted command, above the console on the right
	void draw_hint(Canvas& c, const Fields& f) {
		std::string label = f.size() > 1 ? f[1] : "";
		if (!f.empty() && f[0].size() == 1) {
			const unsigned char key = static_cast<unsigned char>(f[0][0]);
			if (key == 27) label += " [\x03" "Esc\x02]";
			else if (key >= 33 && key <= 126) label += std::string(" [\x03") + char(key >= 'a' && key <= 'z' ? key - 32 : key) + "\x02]";
		}
		struct Cost { int kind, amount; std::string text; };
		std::vector<Cost> costs;
		if (number(f, 4, 0) > 0) costs.push_back({0, number(f, 4, 0), ""});
		if (number(f, 5, 0) > 0) costs.push_back({1, number(f, 5, 0), ""});
		if (number(f, 13, 0) > 0) costs.push_back({3, number(f, 13, 0), " energy"});
		const int food = number(f, 14, 0);
		if (food > 0) costs.push_back({2, food, ""});
		std::vector<std::string> rows = small.lines(label, 244);
		std::vector<std::string> after;
		if (f.size() > 8 && !f[8].empty())
			for (auto& line : small.lines(f[8], 244)) after.push_back(line);
		std::string requirement = f.size() > 7 ? f[7] : "";
		if (requirement.empty()) {
			const int unit = lookup(vita_commands::kRequirementUnits, std::size(vita_commands::kRequirementUnits), number(f, 3, -1));
			if (unit >= 0) requirement = string(unit, "Technology");
			else for (auto& t : vita_commands::kRequirementTech) if (t.key == number(f, 3, -1)) requirement = t.name;
		}
		if (!requirement.empty())
			for (auto& line : small.lines("Requires " + requirement, 244)) after.push_back(line);
		const int line_height = std::max(15, small.height + 3), box_width = 260;
		const int count = int(rows.size() + (costs.empty() ? 0 : 1) + after.size());
		const int box_height = count * line_height + 14;
		const int bottom = Y(std::min(346, 480 - 126 - 8)), left = width - box_width - 8, top = bottom - box_height;
		c.fill(left, top, box_width, box_height, glass);
		c.frame(left, top, box_width, box_height, edge);
		c.frame(left + 1, top + 1, box_width - 2, box_height - 2, edge_dark);
		int y = top + 7;
		for (auto& row : rows) { small.draw(c, row, left + 8, y, 0, 0, 2); y += line_height; }
		if (!costs.empty()) {
			int x = left + 8;
			for (auto& cost : costs) {
				const Image* glyph = cost.kind == 0 ? &resources[0] : cost.kind == 1 ? &resources[1]
					: cost.kind == 2 ? &supply[std::max(0, std::min(2, number(f, 15, race)))] : nullptr;
				if (glyph) { glyph->draw(c, x, y - 2); x += 17; }
				std::string amount = cost.kind == 2 ? std::to_string(cost.amount / 2) + (cost.amount % 2 ? ".5" : "") : std::to_string(cost.amount);
				amount += cost.text;
				small.draw(c, amount, x, y, 0, 0, 2);
				x += small.measure(amount) + 14;
			}
			y += line_height;
		}
		for (auto& row : after) { small.draw(c, row, left + 8, y, 0, 0, 2); y += line_height; }
	}

	// ---- an engine message ("not enough minerals") above the console, for 3 s
	void draw_error(Canvas& c, double now) {
		q_error.read(text_query(8), '\t');
		const Fields& message = q_error.lines;
		const int id = number(message, 0, 0);
		if (id != error_number) {
			if (error_number != -1 && message.size() > 1 && !message[1].empty()) {
				error = message[1];
				error_until = now + 3000;
			}
			error_number = id;
		}
		if (now >= error_until || error.empty()) return;
		const int text_width = std::min(460, width - 80);
		const int lines = int(small.wrap(error, text_width, error_lines));
		const int top = Y(std::min(kWorldBottom - 12, 480 - 126 - 8)) - lines * 14;
		const int left = (width - text_width) / 2;
		shadow_font.draw(c, error, left + 1, top + 1, text_width, 1, 2, 14);
		small.draw(c, error, left, top, text_width, 1, 2, 14);
	}

	// ---- the campaign's texts (transmissions, Display Text Message) above the console, newest last
	void draw_campaign_text(Canvas& c, const std::string& text) {
		const int text_width = 624, line = 16;
		const int lines = int(small.wrap(text, text_width, error_lines));
		const int top = std::max(Y(120), Y(290) - lines * line), left = (width - text_width) / 2;
		shadow_font.draw(c, text, left + 1, top + 1, text_width, 0, 2, line);
		small.draw(c, text, left, top, text_width, 0, 2, line);
	}

	void press_hit(const Hit& hit) {
		if (hit.terrain) command(8, value_query(14, 0) == 0 ? 1 : 0, 0, 0, 0);
		else if (hit.menu) menu_requested = true;
		else if (hit.unload >= 0) command(24, hit.unload, 0, 0, 0);
		else if (hit.more) ++page;
		else if (hit.select_unit >= 0) command(14, hit.select_unit, 0, 0, 0);
		else if (hit.cancel >= 0) command(7, hit.cancel, 0, 0, 0);
		else if (!hit.fields().empty()) run(hit.fields());
	}

	static void run(const Fields& f) {
		if (f.size() >= 18) {
			const int index = number(f, 16, -1), token = number(f, 17, -1);
			if (index >= 0) command(35, index, token, 0, 0);
		} else if (!f.empty() && f[0] == "\x1b") command(2, 27, 41, 0, 0);
	}

public:
	int page = 0;
	int highlighted = -1;          // a command slot shown with a frame and its description
	bool paused = false;           // the game is paused: the portrait stops
	bool menu_requested = false;   // the MENU button was pressed
	// The campaign (vita/src/campaign/story.h): the unit speaking on the monitor, -1 for none;
	// its texts; the countdown of timed missions.
	int transmission_type = -1;
	bool transmission_talk = false;
	const std::string* campaign_text = nullptr;
	bool countdown = false;

	Hud(int screen_width, int screen_height)
		: width(screen_width), height(screen_height), extra(screen_width - 640), oy(screen_height - 480) {
		if (extra < 0 || oy < 0) throw std::runtime_error("The console needs 640x480 at least");
	}

	// Loads the art of the player's race; again for every match.
	void load(int player_race) {
		race = std::max(0, std::min(2, player_race));
		wpe = g_ui->tileset_img.wpe.data();
		portrait.load(wpe);
		const char letter = "ztp"[race];
		const std::string game = std::string("game/") + letter;
		black = nearest(wpe, 8, 8, 8);
		glass = nearest(wpe, 8, 16, 16);
		edge = race == 0 ? nearest(wpe, 0xe4, 0x3c, 0x3c) : race == 2 ? nearest(wpe, 0xf0, 0xcc, 0x48) : nearest(wpe, 0x40, 0x88, 0xff);
		edge_dark = race == 0 ? nearest(wpe, 0x58, 0x18, 0x18) : race == 2 ? nearest(wpe, 0x58, 0x48, 0x14) : nearest(wpe, 0x18, 0x34, 0x58);
		light = nearest(wpe, 0xee, 0xe5, 0xa2);
		grey = nearest(wpe, 0x74, 0x7b, 0x8a);
		build_layer(Pcx(require(game + "console.pcx")).image(wpe, true));
		overlay = Pcx(require(game + "conover.pcx")).image(wpe, true);
		progress_empty = Pcx(require(game + "pbrempt.pcx")).image(wpe, false);
		progress_full = Pcx(require(game + "pbrfull.pcx")).image(wpe, false);
		command_layout.reset(new Dialog(require(std::string("rez/statbtn") + letter + ".bin")));
		production.reset(new Dialog(require("rez/statdata.bin")));
		icon_tint.reset(new Pcx(require("unit/cmdbtns/ticon.pcx")));
		for (int k = 0; k != 256; ++k) {
			const uint8_t* rgb = icon_tint->palette + k * 3;
			const bool same = std::abs(rgb[0] - wpe[k * 4]) + std::abs(rgb[1] - wpe[k * 4 + 1]) + std::abs(rgb[2] - wpe[k * 4 + 2]) <= 6;
			tint_colors[k] = same ? uint8_t(k) : nearest(wpe, rgb[0], rgb[1], rgb[2]);
		}
		font_colors.reset(new Pcx(require("game/tfontgam.pcx")));
		const Bytes gid = read("font/font.gid");
		const auto font = [&](const char* size, int spacing) {
			return Font(cipher::decode(require(std::string("font/font") + size + ".fnt"), gid), *font_colors, wpe, spacing);
		};
		small = font("10", 0);
		tiny = font("8", 0);
		large = font("16", 1);
		shadow_font = small;
		shadow_font.shadow = black;
		command_grp = require("unit/cmdbtns/cmdicons.grp");
		frame_grp = require(std::string("unit/cmdbtns/") + letter + "cmdbtns.grp");
		const Bytes dialog = require(std::string("dlgs/") + (race == 0 ? "zerg" : race == 1 ? "terran" : "protoss") + ".grp");
		for (int i = 0; i != 5; ++i) dialog_buttons[i] = grp(dialog, i, nullptr, true);
		names = tbl(require("rez/stat_txt.tbl"));
		const Bytes icons_grp = require("game/icons.grp");
		resources[0] = grp(icons_grp, 0, nullptr, true);
		resources[1] = grp(icons_grp, 1 + race, nullptr, true);
		for (int i = 0; i != 3; ++i) supply[i] = grp(icons_grp, 4 + i, nullptr, true);
		frames.clear();
		icons.clear();
		previous_card.clear();
		bound_valid = false;
		hidden_valid = false;  // a new console layer
		error_number = -1;
		error.clear();
		page = 0;
		highlighted = -1;
		g_ui->wire_rgba_wanted = false;  // the console draws wire_indexed only
		g_ui->minimap_box_x = 6;
		g_ui->minimap_box_y = Y(347);
		command(21, height - Y(kWorldBottom), 0, 0, 0);  // the camera stops above the console
	}

	// The rows the world shows in, above the console.
	int world_bottom() const { return Y(kWorldBottom); }

	void draw(Canvas& c, double now) {
		hits.clear();
		// The engine drew the minimap in the console's box: keep it above the console.
		const auto map = g_ui->get_minimap_area();
		const int mx = map.from.x - 1, my = map.from.y - 1, mw = map.to.x - map.from.x + 2, mh = map.to.y - map.from.y + 2;
		const bool keep = mw > 2 && mh > 2 && mx >= 0 && my >= 0 && mx + mw <= c.width && my + mh <= c.height;
		g_ui->vita_drawn_height = hidden_from(c, keep && g_ui->draw_ui_elements, mx, my, mw, mh);  // for the next frames
		if (keep) {
			minimap_saved.resize(size_t(mw) * mh);
			for (int y = 0; y != mh; ++y) memcpy(&minimap_saved[size_t(y) * mw], c.pixels + size_t(my + y) * c.pitch + mx, size_t(mw));
		}
		draw_layer(c);
		if (keep)
			for (int y = 0; y != mh; ++y) memcpy(c.pixels + size_t(my + y) * c.pitch + mx, &minimap_saved[size_t(y) * mw], size_t(mw));

		// The portrait (NativeHud.draw): who speaks in a campaign transmission, a unit just made
		// while its voice plays, else the selection.
		const int type = value_query(1, 0), ready = value_query(30, 0);
		q_wires.read(text_query(3), '\n');
		if (transmission_type >= 0) {
			portrait.selection(-2 - transmission_type);
			portrait.target(transmission_type, transmission_talk);
		} else {
			portrait.selection(ready >= 0 ? -232 - ready : number(q_wires.rows[0], 0, -1));
			portrait.target(ready >= 0 ? ready : type, ready >= 0 || value_query(12, 0) != 0);
		}
		portrait.draw(c, 413 + extra, Y(410), now, paused);
		overlay.draw(c, 413 + extra, Y(410));

		dialog_buttons[0].draw(c, 410 + extra, Y(387));
		small.draw(c, "MENU", 410 + extra, Y(391), 65, 1, 3);
		Hit menu = box(width - 230, Y(387), 66, 21);
		menu.menu = true;
		add(menu);
		dialog_buttons[value_query(14, 0) ? 4 : 3].draw(c, 6, Y(323));
		Hit terrain = box(6, Y(322), 61, 22);
		terrain.terrain = true;
		add(terrain);

		draw_resources(c);
		q_card.read(text_query(0), '\n');
		q_details.read(text_query(4), '\n');
		const Fields& title = q_card.rows[0];  // the card's first line
		draw_selection(c, type, title, q_details);
		const int count = int(hits.size());  // the selection added its wireframes
		q_status.read(text_query(2), '\t');
		q_cargo.read(text_query(14), '\n');
		const bool one = count - 2 == 1;
		if (one && !q_status.text.empty()) draw_production(c, q_status.lines, int(138 + extra * .6f), Y(388));
		else if (one && !q_cargo.text.empty()) draw_cargo(c, q_cargo);
		else if (one) draw_details(c, q_details);
		draw_commands(c, q_card, type, title[0]);
		if (highlighted >= 0)
			for (auto& hit : hits)
				if (hit.slot == highlighted && !hit.more && hit.fields().size() >= 3) draw_hint(c, hit.fields());
		draw_error(c, now);
		if (campaign_text && !campaign_text->empty()) draw_campaign_text(c, *campaign_text);
		if (countdown) {
			const char* timer = text_query(7);
			if (strcmp(timer, "0:00") != 0) large.draw(c, timer, (width - 128) / 2, 3, 128, 1, 2);
		}
	}

	// Whether the console is under this point (its opaque parts, not the minimap).
	bool covers(int x, int y) const {
		const auto map = g_ui->get_minimap_area();
		if (x >= map.from.x && x < map.to.x && y >= map.from.y && y < map.to.y) return false;
		for (auto& hit : hits) if (hit.contains(x, y)) return true;
		const int ly = y - Y(kConsoleTop);
		if (ly < 0 || ly >= layer.height || x < 0 || x >= width) return false;
		return layer.solid[size_t(ly) * width + x] != 0;
	}

	// A touch or a click on the console. False when nothing is there.
	bool press(int x, int y) {
		for (auto& hit : hits)
			if (hit.contains(x, y)) {
				press_hit(hit);
				return true;
			}
		return false;
	}

	// Runs the command in that slot (0 to 8) of the card on screen.
	bool run_slot(int slot) {
		for (auto& hit : hits)
			if (hit.slot == slot) {
				press_hit(hit);
				return true;
			}
		return false;
	}

	// The button of a card slot on screen, or null.
	const Hit* slot_hit(int slot) const {
		for (auto& hit : hits) if (hit.slot == slot) return &hit;
		return nullptr;
	}

	// The slot showing g_ui->card[index], or -1.
	int slot_for(int index) const {
		for (auto& hit : hits) if (hit.fields().size() >= 18 && number(hit.fields(), 16, -1) == index) return hit.slot;
		return -1;
	}
};

}  // namespace vita_hud
