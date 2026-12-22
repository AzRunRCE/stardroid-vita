#pragma once
// PS Vita pad and front touch screen, translated into the engine's own input. The scheme
// follows StarDroid's Android gamepad and touch defaults, adapted to the Vita's buttons.
// Included after native/runtime.cpp; no SDL here, so tests/controls_test.cpp can drive it.
#include "selection.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>

namespace vita_controls {

using Commands = bwgame::play_ui;

enum Button : unsigned {
	kCross = 1, kCircle = 2, kSquare = 4, kTriangle = 8, kL = 16, kR = 32,
	kUp = 64, kRight = 128, kDown = 256, kLeft = 512, kStart = 1024, kSelect = 2048
};

struct Pad {
	float lx = 0, ly = 0, rx = 0, ry = 0;  // -1 to 1
	unsigned held = 0;
};

// Rescaled outside the dead zone; the cubic blend keeps small movements precise.
inline float axis(float value) {
	const float dead = .18f;
	float v = std::min(1.f, std::fabs(value));
	if (v <= dead) return 0;
	v = (v - dead) / (1 - dead);
	return std::copysign(v * (.5f + .5f * v * v), value);
}

// Pushed to the end, a stick speeds up: from 1 to 1 + kBoost times in kBoostSeconds.
struct Boost {
	static constexpr float kBoost = .75f, kBoostSeconds = .35f;
	float level = 0;  // 0 to 1
	float operator()(float sx, float sy, float seconds) {
		if (sx * sx + sy * sy > .85f * .85f) level = std::min(1.f, level + seconds / kBoostSeconds);
		else level = 0;
		return 1 + kBoost * level;
	}
};

class Controls {
	static constexpr float kPointerSpeed = 1000, kCameraSpeed = 1300;  // pixels per second, before the boost
	Boost pointer_boost, camera_boost;
	static constexpr double kDoubleClickMs = 350, kHoldMs = 180;
	static constexpr int kDragPixels = 12;
	// CROSS held without moving: after kRingMs a circle grows around the pointer.
	static constexpr double kRingMs = 300;
	static constexpr float kRingFrom = 24, kRingTo = 200, kRingSpeed = 240;  // pixels, and per second
	static constexpr int kBoxPixels = 6;  // moved further, CROSS held draws a box
	static constexpr int kShiftScancode = 225, kLastAlertScancode = 44;

	int width, height;
	float x, y, camera_x = 0, camera_y = 0;
	unsigned previous = 0;
	bool pointer = false, select_used = false, dragging = false;
	bool pad_used = false;  // a button was pressed since the last touch
	// CROSS down on the battlefield, not known yet for a click, a circle or a box.
	enum Hold { kFree, kPressed, kRing } hold = kFree;
	int hold_x = 0, hold_y = 0;
	double hold_at = 0;
	bool boxing = false;              // the box being drawn comes from a hold
	float ring_radius = 0;
	bool ring_caught = false;
	Picks::Ids ring_before;           // the selection when the circle began
	Picks::Ids army_taken, army_now;  // R + square: those had since the first press, those of the last one
	bwgame::unit_id last_worker{};
	double last_click = -1e9;
	int clicks = 1, click_x = 0, click_y = 0;
	int card_type = -1, card_menu = -1;

	enum TouchMode { kNone, kWaiting, kPan, kSelectBox, kMinimap, kPlace, kPanel };
	TouchMode touch = kNone;
	long long finger = 0;
	int touch_x = 0, touch_y = 0, start_x = 0, start_y = 0;
	double touch_at = 0, last_tap = -1e9;
	int tap_x = 0, tap_y = 0;

	void pan(float dx, float dy) {
		camera_x += dx;
		camera_y += dy;
		const int px = int(camera_x), py = int(camera_y);
		camera_x -= px;
		camera_y -= py;
		if (px || py) command(3, px, py, 0, 0);
	}

	void hide_pointer() {
		pointer = false;
		openbw_mouse_move(-100, -100);
	}

	void left(bool down, int at_x, int at_y, int count) { openbw_mouse_button(down, 1, at_x, at_y, count); }

	// The command of that kind in the current card, whatever the data's hotkeys are.
	bool run(Commands::cmd_act act) {
		g_ui->refresh_card();
		for (size_t i = 0; i != g_ui->card.size(); ++i)
			if (g_ui->card[i].act == act) return run_slot(int(i));
		return false;
	}

	bool pending() const { return g_ui->pending_build || g_ui->targeting || g_ui->menu != 0; }

	// A command waits for a place or a target (a building, a move, a rally point...): the cross
	// gives it at the pointer, R held or not.
	bool aiming() const { return g_ui->pending_build || g_ui->targeting; }

	void cancel() {
		if (hold != kFree) {
			if (hold == kRing) restore();
			hold = kFree;
		} else if (dragging) {
			dragging = false;
			openbw_touch_cancel();
		} else if (pending()) command(2, 27, 41, 0, 0);
	}

	void follow_card() {
		const auto* selected = g_ui->primary_selected();
		const int type = selected ? int(selected->unit_type->id) : -1;
		if (type != card_type || g_ui->menu != card_menu) slot = 0;
		card_type = type;
		card_menu = g_ui->menu;
		slot = std::max(0, std::min(slot, kCardSlots - 1));
	}

	// ---- selecting (selection.h)

	// On the screen, and neither the console nor the minimap.
	bool battlefield(int at_x, int at_y) const {
		return at_x >= 0 && at_y >= 0 && at_x < width && at_y < height && !on_minimap(at_x, at_y) && !(panel_covers && panel_covers(at_x, at_y));
	}

	bool on_minimap(int at_x, int at_y) const {
		const auto map = g_ui->get_minimap_area();
		return at_x >= map.from.x && at_x < map.to.x && at_y >= map.from.y && at_y < map.to.y;
	}

	void restore() {
		if (ring_caught) Picks::select(ring_before, {});
		ring_caught = false;
	}

	// The engine's click, on the unit under the pointer or on the nearest one.
	void click(int at_x, int at_y, int count, bool shift) {
		auto* u = Picks::locked() ? nullptr : Picks::near(at_x, at_y);
		if (u && g_ui->select_get_unit_at(g_ui->screen_to_map(at_x, at_y)) != u
				&& !Picks::spot(u, [this](int sx, int sy) { return battlefield(sx, sy); }, at_x, at_y)) {
			// Behind others, or under the console: no click reaches it.
			const bool had = g_ui->current_selection_is_selected(u);
			if (shift && had) g_ui->current_selection_remove(u);
			else Picks::select(shift ? g_ui->current_selection : Picks::Ids(), {u});
			g_ui->on_selection(false);
			return;
		}
		left(true, at_x, at_y, count);
		left(false, at_x, at_y, count);
	}

	// CROSS held on the battlefield: moved, a box from where it was pressed; still, a circle
	// whose units are selected as it grows; released before either, a click.
	void follow_hold(bool released, bool shift, double now, float seconds) {
		const int at_x = int(x), at_y = int(y);
		if (released) {
			const bool caught = hold == kRing && ring_caught;
			hold = kFree;
			ring_caught = false;
			if (caught) g_ui->on_selection(false);
			else click(at_x, at_y, clicks, shift);
			return;
		}
		if (std::abs(at_x - hold_x) > kBoxPixels || std::abs(at_y - hold_y) > kBoxPixels) {
			cancel();
			dragging = boxing = true;
			left(true, hold_x, hold_y, 1);
			openbw_mouse_move(at_x, at_y);
			return;
		}
		if (hold == kPressed && now - hold_at >= kRingMs) {
			hold = kRing;
			ring_caught = false;
			ring_radius = kRingFrom;
			ring_before = g_ui->current_selection;
		}
		if (hold != kRing) return;
		// It stops once it holds the twelve units a selection can have.
		if (!ring_caught || g_ui->current_selection.size() < Picks::kMost) ring_radius = std::min(kRingTo, ring_radius + kRingSpeed * seconds);
		const auto units = Picks::around(at_x, at_y, int(ring_radius));
		if (units.empty()) return restore();
		g_ui->menu = 0;
		Picks::select(shift ? ring_before : Picks::Ids(), units);
		ring_caught = true;
	}

	// The fighters on the screen; again, the twelve next ones.
	void take_army() {
		auto units = Picks::army([this](int at_x, int at_y) { return battlefield(at_x, at_y); });
		if (units.empty()) return;
		const auto has = [](const Picks::Ids& ids, bwgame::unit_id id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); };
		for (auto id : g_ui->current_selection)
			if (!has(army_now, id)) army_taken.clear();  // something else was chosen since
		std::vector<bwgame::unit_t*> next;
		for (auto* u : units) if (!has(army_taken, g_ui->get_unit_id(u))) next.push_back(u);
		if (next.empty()) {  // everyone was had: from the first again
			army_taken.clear();
			next = units;
		}
		if (next.size() > Picks::kMost) next.resize(Picks::kMost);
		Picks::select({}, next);
		g_ui->on_selection(false);
		army_now = g_ui->current_selection;
		for (auto id : army_now) army_taken.push_back(id);
	}

	void next_worker() {
		auto* u = Picks::idle_worker(last_worker);
		no_worker = !u;
		if (!u) return;
		last_worker = g_ui->get_unit_id(u);
		Picks::select({}, {u});
		g_ui->on_selection(false);
		g_ui->center_on(u->sprite->position);
	}

	// R held: the D-pad moves a frame over the console's command card; the cross runs its command.
	void card_buttons(unsigned pressed) {
		const auto move = [&](int to) { if (to >= 0 && to < kCardSlots) slot = to; };
		if (pressed & kLeft && slot % kCardColumns) move(slot - 1);
		if (pressed & kRight && slot % kCardColumns != kCardColumns - 1) move(slot + 1);
		if (pressed & kUp) move(slot - kCardColumns);
		if (pressed & kDown) move(slot + kCardColumns);
		if (pressed & kCross && panel_slot) panel_slot(slot);
		if (pressed & kCircle || (pressed & kTriangle && pending())) cancel();
		else if (pressed & kTriangle) next_worker();
		if (pressed & kSquare) take_army();
	}

	void game_buttons(unsigned pressed, bool shift, double now) {
		const int at_x = int(x), at_y = int(y);
		// On the console the pointer presses its buttons instead of the battlefield.
		if (pressed & (kCross | kCircle) && panel_covers && panel_covers(at_x, at_y)) {
			if (pressed & kCross && panel_press) panel_press(at_x, at_y);
			pressed &= ~unsigned(kCross | kCircle);
		}
		if (pressed & kCross) {
			const bool again = now - last_click < kDoubleClickMs
				&& std::abs(at_x - click_x) < 16 && std::abs(at_y - click_y) < 16;
			clicks = again && clicks == 1 ? 2 : 1;
			last_click = now;
			click_x = at_x;
			click_y = at_y;
			if (aiming() || on_minimap(at_x, at_y)) {  // a place, a target, the camera: at once
				dragging = true;
				boxing = false;
				left(true, at_x, at_y, clicks);
			} else {
				hold = kPressed;
				hold_x = at_x;
				hold_y = at_y;
				hold_at = now;
			}
		}
		if (pressed & kCircle) {
			openbw_mouse_button(1, 3, at_x, at_y, 1);
			openbw_mouse_button(0, 3, at_x, at_y, 1);
		}
		if (pressed & kSquare) run(shift ? Commands::C_HOLD : Commands::C_ATTACK);
		if (pressed & kTriangle) {
			if (shift) run(Commands::C_STOP);
			else cancel();
		}
		static const unsigned groups[4] = {kUp, kRight, kDown, kLeft};
		for (int i = 0; i != 4; ++i) if (pressed & groups[i]) command(25, i + 1, shift, 0, 0);
	}

public:
	static constexpr int kCardColumns = 3, kCardSlots = 9;

	bool paused = false, quit = false, counter = false;
	bool battle = false;  // SELECT + square: a test battle is wanted (battle.h)
	bool no_worker = false;  // R + triangle found none: for the host to say
	bool card_open = false;
	int slot = 0;
	// The console drawn by the host (vita/src/hud/hud.h): whether it is under a point,
	// a press on it, and the command in one of its nine card slots.
	std::function<bool(int x, int y)> panel_covers, panel_press;
	std::function<bool(int slot)> panel_slot;

	Controls(int w, int h) : width(w), height(h), x(w / 2.f), y(h / 2.f) {}

	int pointer_x() const { return int(x); }
	int pointer_y() const { return int(y); }
	bool pointer_shown() const { return pointer; }
	int ring() const { return hold == kRing ? int(ring_radius) : 0; }  // the selection circle's radius

	// The selection circle, above the battlefield and under the console.
	template <class Canvas>
	void draw_ring(Canvas& c, uint8_t color, uint8_t shadow) const {
		const auto dot = [&](int px, int py, uint8_t ink) {
			if (px >= 0 && py >= 0 && px < c.width && py < c.height) c.pixels[size_t(py) * c.pitch + px] = ink;
		};
		const auto circle = [&](int r, uint8_t ink) {
			for (int dx = r, dy = 0, error = 1 - r; dx >= dy; ++dy) {
				for (int k = 0; k != 8; ++k) {
					const int a = k & 1 ? dx : dy, b = k & 1 ? dy : dx;
					dot(int(x) + (k & 2 ? a : -a), int(y) + (k & 4 ? b : -b), ink);
				}
				if (error < 0) error += 2 * dy + 3;
				else error += 2 * (dy - dx--) + 5;
			}
		};
		circle(ring() + 1, shadow);
		circle(ring(), color);
	}

	// A new match: the engine forgot everything. held: the buttons already down, which
	// press nothing until released.
	void begin(unsigned held = 0) {
		previous = held;
		command(26, 1, 0, 0, 0);  // this class scrolls at the screen edges
		openbw_set_external_cursor(0);
		hide_pointer();
		x = width / 2.f;
		y = height / 2.f;
		paused = card_open = dragging = no_worker = false;
		hold = kFree;
		army_taken.clear();
		army_now.clear();
		last_worker = {};
		touch = kNone;
		pointer_boost = camera_boost = Boost();
	}

	bool run_slot(int index) {
		if (index < 0 || index >= int(g_ui->card.size())) return false;
		openbw_command_button(index, g_ui->command_token(g_ui->card[size_t(index)]));
		return true;
	}

	void set_paused(bool on) {
		paused = on;
		command(6, on, 0, 0, 0);
		std::lock_guard<std::mutex> lock(naudio::mutex);
		naudio::paused = on;
	}

	void advance(const Pad& pad, double milliseconds, double now) {
		const unsigned pressed = pad.held & ~previous, released = previous & ~pad.held;
		previous = pad.held;
		const float seconds = float(std::max(0., std::min(100., milliseconds)) / 1000);

		// SELECT combines with other buttons; alone it goes to the last alert.
		if (pressed & kSelect) select_used = false;
		if (pad.held & kSelect && pressed & ~unsigned(kSelect)) {
			select_used = true;
			if (pad.held & kStart) quit = true;
			else if (pressed & kTriangle) counter = !counter;
			else if (pressed & kSquare && !paused) battle = true;
		}
		if (released & kSelect && !select_used && !paused) command(2, 0, kLastAlertScancode, 0, 0);
		const bool combined = pad.held & kSelect;
		if (pressed & kStart && !combined) set_paused(!paused);

		const float pointer_gain = pointer_boost(pad.lx, pad.ly, seconds), camera_gain = camera_boost(pad.rx, pad.ry, seconds);
		// The pointer is slower on a unit, a little less so when the stick is pushed to the end.
		const float grip = !pointer || paused || dragging || hold != kFree || !Picks::over_unit(int(x), int(y)) ? 1.f
			: pad.lx * pad.lx + pad.ly * pad.ly > .85f * .85f ? .8f : .55f;
		const float px = axis(pad.lx) * pointer_gain * grip, py = axis(pad.ly) * pointer_gain * grip;
		pan(axis(pad.rx) * camera_gain * kCameraSpeed * seconds, axis(pad.ry) * camera_gain * kCameraSpeed * seconds);
		if (px != 0 || py != 0 || pressed & (kCross | kCircle)) pointer = true;
		if (pointer) {
			// What the screen edge stops moves the camera instead.
			const float to_x = x + px * kPointerSpeed * seconds, to_y = y + py * kPointerSpeed * seconds;
			x = std::max(0.f, std::min(float(width - 1), to_x));
			y = std::max(0.f, std::min(float(height - 1), to_y));
			if (!dragging) pan(to_x - x, to_y - y);
			openbw_mouse_move(int(x), int(y));
		}

		if ((pressed | released) & kL) openbw_key(pad.held & kL ? 1 : 0, 0, kShiftScancode);
		if (pressed) pad_used = true;
		// R holds the card open, except while a command waits for its place or target: the card's
		// frame goes away and the cross gives it on the battlefield. It comes back after, R still held.
		const bool aim = aiming();
		card_open = pad.held & kR && !paused && !combined && !dragging && hold == kFree && !aim;
		follow_card();
		// Chosen with the pad, the building or the target follows the pointer: show it where it was.
		if (aim && pad_used && !pointer && touch == kNone && !paused) {
			pointer = true;
			openbw_mouse_move(int(x), int(y));
		}
		if ((dragging || hold != kFree) && paused) cancel();
		if (dragging && released & kCross) {
			dragging = false;
			const int w = std::abs(int(x) - hold_x), h = std::abs(int(y) - hold_y);
			if (boxing && std::min(w, h) <= 4 && std::max(w, h) <= 24) {  // no box for the engine: the stick slipped
				openbw_touch_cancel();
				click(hold_x, hold_y, clicks, pad.held & kL);
			} else left(false, int(x), int(y), clicks);
		}
		if (hold != kFree) follow_hold(released & kCross, pad.held & kL, now, seconds);
		if (card_open) card_buttons(pressed);
		else if (!paused && !combined) {
			// R held while aiming: the d-pad stays off the control groups.
			const unsigned dpad = kUp | kRight | kDown | kLeft;
			game_buttons(pad.held & kR ? pressed & ~dpad : pressed, pad.held & kL, now);
		}
		advance_touch(now);
	}

	// ---- front touch screen, one finger: tap to select or order, drag to move the camera,
	// hold then drag to draw a selection box.

	void finger_down(long long id, int at_x, int at_y, double now) {
		if (touch != kNone) return;
		pad_used = false;
		finger = id;
		touch_x = start_x = at_x;
		touch_y = start_y = at_y;
		touch_at = now;
		if (dragging || hold != kFree) cancel();
		const auto map = g_ui->get_minimap_area();
		hide_pointer();
		if (at_x >= map.from.x && at_x < map.to.x && at_y >= map.from.y && at_y < map.to.y && !g_ui->targeting) {
			touch = kMinimap;
			left(true, at_x, at_y, 1);
		} else if (panel_covers && panel_covers(at_x, at_y)) {
			touch = kPanel;
		} else if (g_ui->pending_build) {
			touch = kPlace;
			openbw_mouse_move(at_x, at_y);
		} else touch = kWaiting;
	}

	void finger_move(long long id, int at_x, int at_y) {
		if (touch == kNone || id != finger) return;
		const int dx = at_x - touch_x, dy = at_y - touch_y;
		touch_x = at_x;
		touch_y = at_y;
		switch (touch) {
		case kWaiting:
			if (std::abs(at_x - start_x) < kDragPixels && std::abs(at_y - start_y) < kDragPixels) break;
			touch = kPan;
			command(3, start_x - at_x, start_y - at_y, 0, 0);
			break;
		case kPan: command(3, -dx, -dy, 0, 0); break;
		case kSelectBox: case kMinimap: case kPlace: openbw_mouse_move(at_x, at_y); break;
		default: break;
		}
	}

	void advance_touch(double now) {
		if (touch != kWaiting || now - touch_at < kHoldMs || paused) return;
		touch = kSelectBox;
		openbw_mouse_move(start_x, start_y);
		left(true, start_x, start_y, 1);
	}

	void finger_up(long long id, int at_x, int at_y, double now) {
		if (touch == kNone || id != finger) return;
		finger_move(id, at_x, at_y);
		const TouchMode mode = touch;
		touch = kNone;
		switch (mode) {
		case kWaiting: {
			const bool twice = now - last_tap < kDoubleClickMs
				&& std::abs(at_x - tap_x) < 24 && std::abs(at_y - tap_y) < 24;
			last_tap = twice ? -1e9 : now;
			tap_x = at_x;
			tap_y = at_y;
			if (!paused) command(4, at_x, at_y, twice, 0);
			break;
		}
		case kSelectBox: case kMinimap: left(false, at_x, at_y, 1); break;
		case kPlace:
			left(true, at_x, at_y, 1);
			left(false, at_x, at_y, 1);
			break;
		case kPanel: if (panel_press && !paused) panel_press(at_x, at_y); return;
		default: break;
		}
		hide_pointer();
	}
};

}  // namespace vita_controls
