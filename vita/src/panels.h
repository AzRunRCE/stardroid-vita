#pragma once
// What is drawn over the game by the host, with the game's own fonts and the frames of our
// other screens (campaign/skin.h): the pause and its pages, the end of a game, the notices,
// a replay's status, the performance counter, the loading's caption. Each is a card: true
// colour pixels made again only when what it says changes. No SDL here.
#include "campaign/skin.h"
#include "campaign/saves.h"
#include "controls.h"
#include "text.h"
#include <functional>
#include <initializer_list>
#include <string>
#include <vector>

namespace vita_panels {

using vita_art::Canvas;
using vita_campaign::Style;

struct Card {
	struct Zone { int x, y, w, h, action; };
	int x = 0, y = 0, w = 0, h = 0, revision = 0;
	std::vector<uint32_t> pixels;  // red in the low byte, alpha in the high one
	std::vector<Zone> zones;       // what a finger can choose, on the screen
	std::string key;               // what it says: the same key, the same pixels

	bool contains(int px, int py) const { return px >= x && px < x + w && py >= y && py < y + h; }
	int hit(int px, int py) const {  // an action, or 0
		for (const Zone& z : zones)
			if (px >= z.x && px < z.x + z.w && py >= z.y && py < z.y + z.h) return z.action;
		return 0;
	}
};

struct Choice {
	std::string text;
	int action = 0;
	int sign = -1;  // the pad's button that does it, a vita_campaign::Sign
	bool enabled = true;
};

struct Sample {
	double fps = 0;
	double speed = 0;   // percent of the normal game speed
	double draw = 0;    // ms per frame
	double upload = 0;  // ms per frame
	int units = 0;      // alive on the map
};

class Panels {
public:
	Panels(const Style& look, int width, int height) : s(look), screen_w(width), screen_h(height) {
		for (int i = 0; i != 256; ++i)
			colors[i] = 0xff000000u | uint32_t(s.wpe[i * 4 + 2]) << 16 | uint32_t(s.wpe[i * 4 + 1]) << 8 | s.wpe[i * 4];
		// Two of the palette's entries no picture or text uses: its transparent magenta, and 0.
		for (int i = 1; i != 256; ++i)
			if (s.wpe[i * 4] >= 248 && s.wpe[i * 4 + 1] == 0 && s.wpe[i * 4 + 2] >= 248) glass = uint8_t(i);
		colors[0] = 0;
		colors[glass] = 0xe4180a06u;  // a dark blue, seen through
	}

	// A title, a text, then the choices: one under the other, or side by side (the last one the
	// main one). `note`: the text centred; otherwise under its own `label`.
	void choices(Card& out, const std::string& title, const std::string& label, const std::string& text, const std::vector<Choice>& list, int chosen,
			bool side_by_side = false) {
		std::string key = title + "\n" + label + "\n" + text + "\n" + std::to_string(chosen) + (side_by_side ? "s" : "u");
		for (const Choice& c : list) key += "\n" + c.text + (c.enabled ? "+" : "-");
		if (out.key == key) return;
		const int w = !label.empty() || side_by_side ? 440 : 340, inside = w - 2 * kPad;
		auto lines = text.empty() ? std::vector<std::string>() : s.small.lines(plain(text), inside);
		if (lines.size() > 14) {
			lines.resize(14);
			lines.back() += "...";
		}
		const int body = lines.empty() ? 0 : (label.empty() ? 0 : 22) + int(lines.size()) * 15 + 12;
		const int h = kTitle + body + (side_by_side ? kButton : int(list.size()) * (kButton + kGap) - kGap) + kPad;
		Canvas c = begin(w, h);
		out.zones.clear();
		const int left = (screen_w - w) / 2, top = std::max(4, (screen_h - h) / 2 - 24);
		pane(c, title);
		int y = kTitle;
		if (!lines.empty()) {
			if (!label.empty()) {
				s.dialogue.draw(c, label, kPad, y, inside, 0, 3);
				y += 22;
			}
			for (const auto& line : lines) {
				s.small.draw(c, line, kPad, y, inside, label.empty() ? 1 : 0, 2);
				y += 15;
			}
			y += 12;
		}
		const int n = int(list.size()), width = side_by_side ? (inside - (n - 1) * kGap) / std::max(1, n) : inside;
		for (int i = 0; i != n; ++i) {
			const Choice& choice = list[size_t(i)];
			const int bx = side_by_side ? kPad + i * (width + kGap) : kPad, by = side_by_side ? y : y + i * (kButton + kGap);
			button(c, bx, by, width, choice, i == chosen);
			if (choice.enabled) out.zones.push_back({left + bx, top + by, width, kButton, choice.action});
		}
		finish(out, left, top, w, h, key);
	}

	// The save slots; their actions are `first` + the slot.
	void slots(Card& out, const std::string& title, const std::vector<vita_campaign::SaveInfo>& list, int chosen, int first, const Choice& no, const Choice& yes) {
		std::string key = title + "\n" + std::to_string(chosen);
		for (const auto& info : list) key += "\n" + (info.used ? info.title + info.game_time() + info.date() : info.error);
		if (out.key == key) return;
		constexpr int kRow = 30;
		const int w = 600, inside = w - 2 * kPad, h = kTitle + int(list.size()) * kRow + 14 + kButton + kPad;
		Canvas c = begin(w, h);
		out.zones.clear();
		const int left = (screen_w - w) / 2, top = std::max(4, (screen_h - h) / 2 - 24);
		pane(c, title);
		for (int i = 0; i != int(list.size()); ++i) {
			const auto& info = list[size_t(i)];
			const int y = kTitle + i * kRow;
			if (i == chosen) bar(c, kPad - 8, y, inside + 16, kRow);
			const std::string name = std::to_string(i + 1) + ".  " + (info.used ? info.title : !info.error.empty() ? info.error : vita_text::tr("(empty)"));
			s.dialogue.draw(c, fitted(s.dialogue, name, inside - 160), kPad, y + (kRow - s.dialogue.height) / 2, inside - 160, 0, i == chosen ? 4 : info.used ? 2 : 5);
			if (info.used) s.small.draw(c, info.game_time() + "    " + info.date(), kPad, y + (kRow - s.small.height) / 2, inside, 2, i == chosen ? 4 : 2);
			out.zones.push_back({left + kPad - 8, top + y, inside + 16, kRow, first + i});
		}
		const int y = h - kPad - kButton, width = (inside - kGap) / 2;
		button(c, kPad, y, width, no, false);
		button(c, kPad + width + kGap, y, width, yes, true);
		out.zones.push_back({left + kPad, top + y, width, kButton, no.action});
		out.zones.push_back({left + kPad + width + kGap, top + y, width, kButton, yes.action});
		finish(out, left, top, w, h, key);
	}

	// The buttons and what they do: {x} {o} {s} {t} stand for the pad's signs, {a} for its arrows.
	static const std::vector<std::pair<const char*, const char*>>& help_lines() {
		static const std::vector<std::pair<const char*, const char*>> kLines = {
			{"Left stick", "Pointer; at the edge, camera"}, {"Right stick", "Camera"}, {"{x}", "Select; hold: circle, or box with the stick"},
			{"{o}", "Order"}, {"{s}", "Attack"}, {"{t}", "Cancel"}, {"R + {a}", "Choose a command"}, {"R + {s}", "Fighters on the screen, then the next ones"},
			{"R + {t}", "Next idle worker"}, {"{a}", "Groups 1 to 4"},
			{"L + {a}", "Store the group"}, {"L + {x}", "Add to the selection"}, {"L + {o}", "Queue the order"}, {"L + {s}", "Hold position"},
			{"L + {t}", "Stop"}, {"SELECT", "Last alert"}, {"SELECT + {t}", "Performance counter"}, {"SELECT + {s}", "Test battle"},
			{"SELECT + START", "Quit StarDroid"}, {"Touch", "Tap to choose, drag for the camera"}, {"", "Hold then drag to draw a box"}};
		return kLines;
	}
	static constexpr int kHelpWidth = 560, kHelpKeys = 170;  // the page, its first column
	int help_room() const { return kHelpWidth - 2 * kPad - kHelpKeys; }

	void help(Card& out, const std::string& title, const Choice& back) {
		const std::string key = title + "\n" + back.text;
		if (out.key == key) return;
		constexpr int kRow = 19;
		const auto& list = help_lines();
		const int w = kHelpWidth, h = kTitle + int(list.size()) * kRow + 12 + kButton + kPad;
		Canvas c = begin(w, h);
		out.zones.clear();
		const int left = (screen_w - w) / 2, top = std::max(4, (screen_h - h) / 2);
		pane(c, title);
		for (int i = 0; i != int(list.size()); ++i) {
			const int y = kTitle + i * kRow;
			keys(c, list[size_t(i)].first, kPad, y);
			s.dialogue.draw(c, vita_text::tr(list[size_t(i)].second), kPad + kHelpKeys, y, 0, 0, 2);
		}
		const int y = h - kPad - kButton, width = 200;
		button(c, (w - width) / 2, y, width, back, true);
		out.zones.push_back({left + (w - width) / 2, top + y, width, kButton, back.action});
		finish(out, left, top, w, h, key);
	}

	// A few words centred on the screen, from `y` down. `color` 2 blue grey, 4 white, 7 red.
	void line(Card& out, const std::string& text, int y, int color = 4, int least = 0) {
		const std::string key = text + "\n" + std::to_string(y) + " " + std::to_string(color);
		if (out.key == key) return;
		const auto lines = s.dialogue.lines(text, 640);
		int width = least;
		for (const auto& l : lines) width = std::max(width, s.dialogue.measure(l));
		const int w = width + 2 * kPad, h = std::max(32, int(lines.size()) * 18 + 16);
		Canvas c = begin(w, h);
		out.zones.clear();
		pane(c, "");
		for (size_t i = 0; i != lines.size(); ++i)
			s.dialogue.draw(c, lines[i], kPad, (h - int(lines.size()) * 18) / 2 + int(i) * 18 + (18 - s.dialogue.height) / 2, w - 2 * kPad, 1, color);
		finish(out, (screen_w - w) / 2, y, w, h, key);
	}

	// What loads, and its name, at the bottom of a picture.
	void caption(Card& out, const std::string& what, const std::string& name) {
		const std::string key = what + "\n" + name;
		if (out.key == key) return;
		const std::string big = name.empty() ? what : fitted(s.large, name, 640);
		const int w = std::max(280, std::max(s.large.measure(big), s.small.measure(what)) + 2 * kPad), h = name.empty() ? 44 : 60;
		Canvas c = begin(w, h);
		out.zones.clear();
		pane(c, "");
		s.large.draw(c, big, kPad, name.empty() ? (h - s.large.height) / 2 : 12, w - 2 * kPad, 1, 4);
		if (!name.empty()) s.small.draw(c, what, kPad, h - 12 - s.small.height, w - 2 * kPad, 1, 3);
		finish(out, (screen_w - w) / 2, screen_h - h - 28, w, h, key);
	}

	void counter(Card& out, const Sample& sample) {
		using vita_text::tr;
		char fps[16], speed[16], draw[16], upload[16];
		snprintf(fps, sizeof fps, "%.0f", sample.fps);
		snprintf(speed, sizeof speed, "%.0f", sample.speed);
		snprintf(draw, sizeof draw, "%.1f", sample.draw);
		snprintf(upload, sizeof upload, "%.1f", sample.upload);
		const std::string text = std::string(sample.fps >= 55 ? "\x04" : "\x07") + fps + " FPS\x01     " + (sample.speed >= 98 ? "" : "\x07")
			+ tr("Speed %1 %", {speed}) + "\x01     " + tr("Draw %1 ms", {draw}) + "     " + tr("Upload %1 ms", {upload}) + "     " + tr("%1 units", {std::to_string(sample.units)});
		if (out.key == text) return;
		const int w = std::max(430, s.small.measure(text) + 20), h = 24;  // the same width from second to second
		Canvas c = begin(w, h);
		out.zones.clear();
		c.fill(0, 0, w, h, glass);
		s.small.draw(c, text, 10, (h - s.small.height) / 2, w - 20, 0, 2);
		finish(out, 6, 6, w, h, text);
	}

private:
	static constexpr int kPad = 24, kTitle = 58, kButton = 34, kGap = 8;
	const Style& s;
	int screen_w, screen_h;
	uint8_t glass = 0;
	uint32_t colors[256];
	std::vector<uint8_t> page;

	Canvas begin(int w, int h) {
		page.assign(size_t(w) * h, 0);
		return Canvas{page.data(), w, w, h};
	}

	void finish(Card& out, int x, int y, int w, int h, const std::string& key) {
		out.x = x;
		out.y = y;
		out.w = w;
		out.h = h;
		out.key = key;
		++out.revision;
		out.pixels.resize(page.size());
		for (size_t i = 0; i != page.size(); ++i) out.pixels[i] = colors[page[i]];
	}

	void box(Canvas& c, int x, int y, int w, int h, uint8_t color) {  // its corners cut like the frames'
		constexpr int kCut = 3;
		for (int i = 0; i != kCut; ++i) {
			c.fill(x + kCut - i, y + i, w - 2 * (kCut - i), 1, color);
			c.fill(x + kCut - i, y + h - 1 - i, w - 2 * (kCut - i), 1, color);
		}
		c.fill(x, y + kCut, w, h - 2 * kCut, color);
	}

	void pane(Canvas& c, const std::string& title) {
		box(c, 0, 0, c.width, c.height, glass);
		s.frame(c, vita_campaign::kPaneFrame, 0, 0, c.width, c.height);
		if (title.empty()) return;
		s.large.draw(c, title, kPad, 18, c.width - 2 * kPad, 1, 4);
		c.fill(kPad, 18 + s.large.height + 7, c.width - 2 * kPad, 1, s.line[2]);
	}

	void bar(Canvas& c, int x, int y, int w, int h) {
		c.fill(x, y, w, h, s.bar);
		c.fill(x, y, w, 1, s.line[2]);
		c.fill(x, y + h - 1, w, 1, s.line[2]);
		c.fill(x, y, 3, h, s.line[0]);
	}

	void button(Canvas& c, int x, int y, int w, const Choice& choice, bool lit) {
		using namespace vita_campaign;
		s.frame(c, !choice.enabled ? kOffFrame : lit ? kLitFrame : kOnFrame, x, y, w, kButton);
		const int sign = choice.sign >= 0 ? 20 : 0;
		const std::string text = fitted(s.large, choice.text, w - 24 - sign);
		const int width = s.large.measure(text), at = x + (w - width - sign) / 2;
		if (sign) Style::sign(c, choice.sign, at + 5, y + kButton / 2, s.line[lit ? 0 : 1]);
		s.large.draw(c, text, at + sign, y + (kButton - s.large.height) / 2, 0, 0, !choice.enabled ? 5 : lit ? 4 : 2);
	}

	void keys(Canvas& c, const std::string& key, int x, int y) {
		using namespace vita_campaign;
		std::string text = key.find('{') == std::string::npos && !key.empty() ? vita_text::tr(key.c_str()) : key;
		while (!text.empty()) {
			const size_t at = text.find('{');
			const std::string before = text.substr(0, at);
			s.dialogue.draw(c, before, x, y, 0, 0, 3);
			x += s.dialogue.measure(before);
			if (at == std::string::npos || at + 2 >= text.size()) break;
			const char which = text[at + 1];
			text.erase(0, at + 3);
			if (which == 'a') {
				const std::string& arrows = vita_text::tr("Arrows");
				s.dialogue.draw(c, arrows, x, y, 0, 0, 3);
				x += s.dialogue.measure(arrows);
			} else {
				Style::sign(c, which == 'x' ? kCrossSign : which == 'o' ? kCircleSign : which == 's' ? kSquareSign : kTriangleSign, x + 6, y + s.dialogue.height / 2, s.line[0]);
				x += 14;
			}
		}
	}

	static std::string fitted(const vita_art::Font& font, std::string text, int width) {
		if (font.measure(text) <= width) return text;
		while (!text.empty() && font.measure(text + "...") > width) text.pop_back();
		return text + "...";
	}

	// A map's text without its colour codes, some of which these fonts do not have.
	static std::string plain(const std::string& text) {
		std::string out;
		for (char c : text)
			if (static_cast<unsigned char>(c) >= 32 || c == '\n') out += c;
		while (!out.empty() && (out.back() == '\n' || out.back() == ' ')) out.pop_back();
		return out;
	}
};

// The game's menu while it is paused: go on, save, the buttons' help, leave; in a replay its
// speed and its sight. The host does what press() and tap() return.
class Pause {
public:
	enum Action { kNone, kResume, kLeave, kSpeed, kSight, kSlots, kHelp, kBack, kConfirm, kSlot = 100 };  // kSave + slot: save there
	static constexpr int kSave = 200;

	struct Game {
		bool campaign = false;  // it has missions to go back to
		bool online = false, replay = false, can_save = true;
		int speed = 1;
		std::string sight, objectives;
	};

	Card card;
	std::vector<vita_campaign::SaveInfo> saved;
	std::function<std::vector<vita_campaign::SaveInfo>()> read_slots;

	void open() {
		page = kMenu;
		row = 0;
	}

	int press(unsigned pressed, const Game& game) {
		using namespace vita_controls;
		if (page == kButtons) return pressed & (kCross | kCircle) ? act(kBack) : kNone;
		if (page == kPlaces) {
			const int n = std::max(1, int(saved.size()));
			if (pressed & kUp) slot = (slot + n - 1) % n;
			if (pressed & kDown) slot = (slot + 1) % n;
			return pressed & kCross ? act(kConfirm) : pressed & kCircle ? act(kBack) : kNone;
		}
		const auto list = items(game);
		const int n = int(list.size());
		row = std::max(0, std::min(row, n - 1));
		if (pressed & kUp) row = (row + n - 1) % n;
		if (pressed & kDown) row = (row + 1) % n;
		const int action = list[size_t(row)].action;
		if (pressed & kCross || (pressed & (kLeft | kRight) && (action == kSpeed || action == kSight))) return act(action);
		return pressed & kCircle ? kResume : kNone;
	}

	int tap(int x, int y, const Game& game) {
		const int action = card.hit(x, y);
		if (page == kMenu) {
			const auto list = items(game);
			for (int i = 0; i != int(list.size()); ++i)
				if (list[size_t(i)].action == action) row = i;
		}
		if (action >= kSlot && action < kSave) {  // once to choose it, again to save there
			const bool again = slot == action - kSlot;
			slot = action - kSlot;
			return again ? act(kConfirm) : kNone;
		}
		return act(action);
	}

	void draw(Panels& panels, const Game& game) {
		using namespace vita_campaign;
		using vita_text::tr;
		if (page == kButtons) return panels.help(card, tr("Controls"), {tr("Back"), kBack, kCircleSign});
		if (page == kPlaces) return panels.slots(card, tr("Save"), saved, slot, kSlot, {tr("Cancel"), kBack, kCircleSign}, {tr("Save"), kConfirm, kCrossSign});
		const std::string note = game.online ? tr("The game goes on during the pause.") : "";
		panels.choices(card, tr("Pause"), game.objectives.empty() ? "" : tr("Objectives"), game.objectives.empty() ? note : game.objectives, items(game), row);
	}

private:
	enum Page { kMenu, kButtons, kPlaces } page = kMenu;
	int row = 0, slot = 0;

	std::vector<Choice> items(const Game& game) const {
		using vita_text::tr;
		std::vector<Choice> out = {{tr("Resume"), kResume}};
		if (game.replay) {
			out.push_back({tr("Speed: x%1", {std::to_string(game.speed)}), kSpeed});
			out.push_back({tr("View: %1", {game.sight}), kSight});
		} else if (game.can_save) out.push_back({tr("Save"), kSlots});
		out.push_back({tr("Controls"), kHelp});
		out.push_back({tr(game.campaign ? "Mission menu" : game.replay ? "Leave the replay" : "Leave the game"), kLeave});
		return out;
	}

	int act(int action) {
		switch (action) {
		case kHelp:
			page = kButtons;
			return kNone;
		case kBack:
			page = kMenu;
			return kNone;
		case kSlots:
			saved = read_slots ? read_slots() : std::vector<vita_campaign::SaveInfo>();
			page = kPlaces;
			slot = 0;
			while (slot + 1 < int(saved.size()) && saved[size_t(slot)].used) ++slot;  // the first free one
			if (saved.empty() || saved[size_t(slot)].used) slot = 0;
			return kNone;
		case kConfirm:
			open();
			return kSave + slot;
		}
		return action;
	}
};

}  // namespace vita_panels
