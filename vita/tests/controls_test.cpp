// PC test of the Vita controls: the pad and the touch screen play a real match.
//   controls_test DATA_DIR MAP OUTPUT_PREFIX [LANGUAGE]
// Writes OUTPUT_PREFIX-card.ppm, the panels over the game (-pause.ppm, -help.ppm...) and
// -sound.wav for inspection.
#include "../../native/runtime.cpp"
#include "../src/battle.h"
#include "../src/controls.h"
#include "../src/hud/hud.h"
#include "panel_picture.h"
#include <chrono>
#include <fstream>

using namespace vita_controls;

static constexpr int kW = 960, kH = 544;
static Controls controls(kW, kH);
static double now = 1000;
static int failures = 0, frames = 0;
static std::vector<int16_t> sound;
static vita_hud::Hud* hud = nullptr;

static void check(bool ok, const std::string& what) {
	printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
	if (!ok) ++failures;
}

// The console over the engine's frame, as main.cpp does.
static void draw_console() {
	if (!hud) return;
	auto& surface = *g_ui->indexed_surface;
	vita_art::Canvas canvas{static_cast<uint8_t*>(surface.lock()), int(surface.pitch), kW, kH};
	surface.unlock();
	if (controls.ring()) controls.draw_ring(canvas, vita_art::nearest(g_ui->tileset_img.wpe.data(), 24, 252, 16), vita_art::nearest(g_ui->tileset_img.wpe.data(), 0, 0, 0));
	hud->highlighted = controls.card_open ? controls.slot : -1;
	hud->draw(canvas, now);
	if (controls.pointer_shown()) g_ui->draw_bw_cursor(canvas.pixels, size_t(canvas.pitch));
}

// One displayed frame at 60 Hz; the game advances at its own pace.
static void frame(const Pad& pad = {}) {
	now += 1000 / 60.;
	controls.advance(pad, 1000 / 60., now);
	static double pending = 0;
	pending += 1000 / 60.;
	if (controls.paused) pending = 0;
	for (; pending >= 42; pending -= 42) native_step();
	openbw_render(now);
	draw_console();
	sound.resize(sound.size() + 800 * 2);
	naudio::mix(sound.data() + sound.size() - 800 * 2, 800, 48000);
	++frames;
}

static void wait(int count, Pad pad = {}) { while (count--) frame(pad); }

static void press(unsigned buttons, unsigned with = 0) {
	Pad pad;
	pad.held = with;
	frame(pad);
	pad.held = with | buttons;
	wait(3, pad);
	pad.held = with;
	frame(pad);
	frame();
}

// Pushes the stick until the pointer is there.
static void point(int x, int y, unsigned held = 0) {
	for (int i = 0; i != 600; ++i) {
		const int dx = x - controls.pointer_x(), dy = y - controls.pointer_y();
		if (std::abs(dx) <= 1 && std::abs(dy) <= 1) break;
		Pad pad;
		const auto push = [](int d) { return d == 0 ? 0.f : std::copysign(std::min(1.f, .2f + std::abs(d) / 120.f), float(d)); };
		pad.lx = push(dx);
		pad.ly = push(dy);
		pad.held = held;
		frame(pad);
	}
	Pad pad;
	pad.held = held;
	frame(pad);
}

static bwgame::xy on_screen(const bwgame::unit_t* u) { return u->sprite->position - g_ui->screen_pos; }

static bwgame::unit_t* first(bwgame::UnitTypes type) {
	for (auto* u : bwgame::ptr(g_ui->st.player_units[g_ui->my_player]))
		if (u && g_ui->unit_is(u, type)) return u;
	return nullptr;
}

static int count(bwgame::UnitTypes type) {
	int n = 0;
	for (auto* u : bwgame::ptr(g_ui->st.player_units[g_ui->my_player])) if (u && g_ui->unit_is(u, type)) ++n;
	return n;
}

static void point_at(const bwgame::unit_t* u, unsigned held = 0) { point(on_screen(u).x, on_screen(u).y, held); }

static bool selected(const bwgame::unit_t* u) {
	return std::find(g_ui->current_selection.begin(), g_ui->current_selection.end(), g_ui->get_unit_id(u)) != g_ui->current_selection.end();
}

// R held, D-pad to the command, cross; R still held after when keep.
static bool choose(int act, int type = -1, bool keep = false) {
	Pad pad;
	pad.held = kR;
	wait(2, pad);
	int wanted = -1;
	for (size_t i = 0; i != g_ui->card.size(); ++i)
		if (int(g_ui->card[i].act) == act && (type < 0 || int(g_ui->card[i].ut) == type)) wanted = hud->slot_for(int(i));
	if (wanted < 0) { frame(); return false; }
	for (int i = 0; i != 20 && controls.slot != wanted; ++i) {
		const int row = wanted / 3 - controls.slot / 3, column = wanted % 3 - controls.slot % 3;
		pad.held = kR | (row > 0 ? kDown : row < 0 ? kUp : column > 0 ? kRight : kLeft);
		frame(pad);
		pad.held = kR;
		frame(pad);
	}
	const bool there = controls.slot == wanted;
	pad.held = kR | kCross;
	frame(pad);
	pad.held = kR;
	frame(pad);
	if (keep) frame(pad);
	else frame();
	return there;
}

// The panels over the frame just drawn, console included.
static void save_panels(const std::string& path, std::initializer_list<const vita_panels::Card*> cards, int light = 100) {
	auto& surface = *g_ui->indexed_surface;
	PanelPicture picture(static_cast<const uint8_t*>(surface.lock()), size_t(surface.pitch), kW, kH, g_ui->tileset_img.wpe.data(), light);
	surface.unlock();
	for (const auto* card : cards) picture.draw(*card);
	picture.save(path);
}

static void save_wav(const std::string& path) {
	std::ofstream out(path, std::ios::binary);
	const auto u32 = [&](uint32_t v) { out.write(reinterpret_cast<const char*>(&v), 4); };
	const auto u16 = [&](uint16_t v) { out.write(reinterpret_cast<const char*>(&v), 2); };
	const uint32_t bytes = uint32_t(sound.size() * 2);
	out << "RIFF"; u32(36 + bytes); out << "WAVEfmt "; u32(16); u16(1); u16(2); u32(48000); u32(48000 * 4); u16(4); u16(16);
	out << "data"; u32(bytes);
	out.write(reinterpret_cast<const char*>(sound.data()), bytes);
}

static double loudness(size_t from) {
	double sum = 0;
	for (size_t i = from; i < sound.size(); ++i) sum += double(sound[i]) * sound[i];
	return sound.size() > from ? std::sqrt(sum / double(sound.size() - from)) : 0;
}

int main(int argc, char** argv) {
	try {
		if (argc < 4) throw std::runtime_error("usage: controls_test DATA_DIR MAP OUTPUT_PREFIX");
		const std::string data = argv[1], prefix = argv[3];
		open_archive(0, data + "/StarDat.mpq");
		open_archive(1, data + "/BrooDat.mpq");
		open_archive(2, data + "/Patch_rt.mpq");
		open_archive(3, argv[2]);
		close_game();
		openbw_init_race_ai(kW, kH, 1, custom_bot_slot, custom_ai_race);
		vita_hud::Hud console(kW, kH);
		console.load(int(g_ui->my_race));
		hud = &console;
		if (argc > 4) vita_text::language() = atoi(argv[4]);
		vita_campaign::Style blue;
		blue.load_blue();
		vita_panels::Panels panels(blue, kW, kH);
		controls.panel_covers = [](int x, int y) { return hud->covers(x, y); };
		controls.panel_press = [](int x, int y) { return hud->press(x, y); };
		controls.panel_slot = [](int slot) { return hud->run_slot(slot); };
		controls.begin();
		using bwgame::UnitTypes;
		wait(10);
		check(!controls.pointer_shown(), "pointer hidden until the stick moves");

		// ---- pad
		auto* scv = first(UnitTypes::Terran_SCV);
		point_at(scv);
		check(controls.pointer_shown() && g_ui->mouse_x == controls.pointer_x(), "stick moves the pointer");
		press(kCross);
		for (int i = 0; i != 5 && !selected(scv); ++i) { point_at(scv); press(kCross); }
		check(selected(scv), "cross selects the unit under the pointer");
		const size_t heard = sound.size();
		wait(30);
		check(loudness(heard > 9600 ? heard - 9600 : 0) > 20, "a voice is heard");

		auto* center = first(UnitTypes::Terran_Command_Center);
		// Below the base, or beside it when the console is there.
		auto target = on_screen(center) + bwgame::xy(0, 160);
		if (target.y > hud->world_bottom() - 24) target = on_screen(center) + bwgame::xy(on_screen(center).x < kW / 2 ? 220 : -220, 0);
		point(target.x, target.y);
		const auto before = scv->sprite->position;
		press(kCircle);
		wait(240);
		check(scv->sprite->position != before && std::abs(on_screen(scv).x - target.x) < 24 && std::abs(on_screen(scv).y - target.y) < 24,
			"circle orders a move to the pointer");

		press(kUp, kL);
		check(g_ui->group_count(1) == 1, "L + up stores group 1");
		point_at(center);
		press(kCross);
		check(selected(center), "cross selects a building");
		press(kUp);
		check(selected(scv) && !selected(center), "up recalls group 1");

		press(kSquare);
		check(g_ui->targeting, "square starts an attack order");
		press(kTriangle);
		check(!g_ui->targeting, "triangle cancels it");
		point_at(scv);
		press(kCircle, kL);
		wait(2);
		check(!g_ui->key_shift(), "L is released");

		// Box selection around the workers of the mineral line.
		std::vector<bwgame::unit_t*> workers;
		for (auto* u : bwgame::ptr(g_ui->st.player_units[g_ui->my_player])) if (g_ui->unit_is(u, UnitTypes::Terran_SCV)) workers.push_back(u);
		bwgame::xy low(kW, kH), high(0, 0);
		for (auto* u : workers) {
			low = {std::min(low.x, on_screen(u).x), std::min(low.y, on_screen(u).y)};
			high = {std::max(high.x, on_screen(u).x), std::max(high.y, on_screen(u).y)};
		}
		point(std::max(2, low.x - 60), std::max(2, low.y - 60));
		Pad hold;
		hold.held = kCross;
		frame(hold);
		point(std::min(kW - 2, high.x + 60), std::min(kH - 2, high.y + 60), kCross);
		check(g_ui->is_drag_selecting, "holding cross draws a box");
		frame();
		frame();
		check(g_ui->current_selection.size() >= 3, "releasing it selects the units inside");
		auto* other = workers.back();
		point_at(scv);
		press(kCross);
		wait(40);
		for (int i = 0; i != 5 && !selected(scv); ++i) { point_at(scv); press(kCross); wait(40); }
		for (auto* u : workers) if (u != scv) { other = u; break; }
		for (int i = 0; i != 6 && !(selected(scv) && selected(other)); ++i) { point_at(other, kL); press(kCross, kL); wait(40); if (!selected(scv)) break; }
		check(selected(scv) && g_ui->current_selection.size() >= 2, "L + cross adds to the selection");

		point_at(scv);
		press(kCross);
		press(kCross);
		check(g_ui->current_selection.size() >= 3, "double cross selects the same type");
		frame();
		save_panels(prefix + "-group.ppm", {});
		wait(40);

		// ---- command list
		point_at(center);
		press(kCross);
		wait(40);
		const int minerals = int(g_ui->st.current_minerals[g_ui->my_player]);
		check(choose(Commands::C_TRAIN, int(UnitTypes::Terran_SCV)), "R + d-pad reaches the SCV command");
		wait(20);
		check(!center->build_queue.empty() && int(g_ui->st.current_minerals[g_ui->my_player]) < minerals + 50, "cross trains it");
		Pad open;
		open.held = kR;
		wait(2, open);
		save_panels(prefix + "-card.ppm", {});
		frame();

		openbw_debug_resources(1000, 1000);
		for (int i = 0; i != 5 && !selected(scv); ++i) { point_at(scv); press(kCross); wait(40); }
		check(choose(Commands::C_BUILDMENU), "the build menu opens");
		wait(2, open);
		check(g_ui->menu == 1 && controls.slot == 0, "its first entry is highlighted");
		save_panels(prefix + "-build.ppm", {});
		check(choose(Commands::C_BUILD, int(UnitTypes::Terran_Supply_Depot), true), "the supply depot is reachable");
		check(g_ui->pending_build != nullptr, "it waits for a place");
		check(!controls.card_open && controls.pointer_shown(), "R still held, the card steps aside and the pointer shows");
		bool placed = false;
		for (int dy = 128; dy <= 224 && !placed; dy += 32)
			for (int dx = -192; dx <= 192 && !placed; dx += 64) {
				const auto at = on_screen(center) + bwgame::xy(dx, dy);
				if (at.x < 8 || at.y < 8 || at.x > kW - 8 || at.y > hud->world_bottom() - 8) continue;
				if (!openbw_placement_valid(at.x, at.y)) continue;
				point(at.x, at.y, kR);
				press(kCross, kR);
				placed = g_ui->pending_build == nullptr;
			}
		check(placed, "cross places the building, R still held");
		wait(2, open);
		check(controls.card_open, "the card comes back while R is held");
		frame();
		wait(400);
		check(count(UnitTypes::Terran_Supply_Depot) == 1, "the worker builds it");

		// A building's targeted command: the rally point, given with the cross, R still held.
		point_at(center);
		press(kCross);
		for (int i = 0; i != 5 && !selected(center); ++i) { point_at(center); press(kCross); wait(20); }
		check(choose(Commands::C_RALLY, -1, true) && g_ui->targeting, "R + d-pad picks the rally point of the base");
		const auto rally = on_screen(center) + bwgame::xy(on_screen(center).x < kW / 2 ? 200 : -200, 0);
		point(rally.x, rally.y, kR);
		press(kCross, kR);
		check(!g_ui->targeting && center->building.rally.pos != center->sprite->position
			&& std::abs((center->building.rally.pos - g_ui->screen_pos).x - rally.x) <= 32
			&& std::abs((center->building.rally.pos - g_ui->screen_pos).y - rally.y) <= 32, "cross sets it at the pointer, R still held");
		frame();
		// Played without R as before: the triangle backs out of a target.
		check(choose(Commands::C_RALLY) && g_ui->targeting, "the rally point again, R released");
		press(kTriangle);
		check(!g_ui->targeting && selected(center), "triangle cancels it");

		// ---- touch
		center = first(UnitTypes::Terran_Command_Center);
		auto at = on_screen(center);
		controls.finger_down(7, at.x, at.y, now);
		frame();
		controls.finger_up(7, at.x, at.y, now);
		wait(2);
		check(selected(center) && !controls.pointer_shown(), "a tap selects and hides the pointer");
		auto camera = g_ui->screen_pos;
		controls.finger_down(8, 500, 250, now);
		for (int i = 1; i <= 10; ++i) { controls.finger_move(8, 500 - i * 8, 250 + i * 4); frame(); }
		controls.finger_up(8, 420, 290, now);
		frame();
		check(selected(center), "a drag keeps the selection");
		const auto moved = g_ui->screen_pos - camera;
		check(moved.x != 0 || moved.y != 0, "and moves the camera");
		printf("     camera moved by %d,%d\n", moved.x, moved.y);
		g_ui->screen_pos = camera;
		frame();
		low = {kW, kH};
		high = {0, 0};
		for (auto* u : workers) {
			low = {std::min(low.x, on_screen(u).x), std::min(low.y, on_screen(u).y)};
			high = {std::max(high.x, on_screen(u).x), std::max(high.y, on_screen(u).y)};
		}
		const auto bound = [](int v, int top) { return std::max(2, std::min(top - 2, v)); };
		controls.finger_down(9, bound(low.x - 60, kW), bound(low.y - 60, kH), now);
		wait(15);
		check(g_ui->is_drag_selecting, "holding a finger starts a box");
		controls.finger_move(9, bound(high.x + 60, kW), bound(high.y + 60, kH));
		frame();
		controls.finger_up(9, bound(high.x + 60, kW), bound(high.y + 60, kH), now);
		wait(2);
		check(g_ui->current_selection.size() >= 2, "lifting it selects the units inside");
		const auto map = g_ui->get_minimap_area();
		camera = g_ui->screen_pos;
		controls.finger_down(10, map.to.x - 6, map.to.y - 6, now);
		frame();
		controls.finger_up(10, map.to.x - 6, map.to.y - 6, now);
		wait(2);
		check(g_ui->screen_pos != camera, "the minimap moves the camera");
		const auto corner = g_ui->screen_pos;
		Pad look;
		look.rx = look.ry = -1;
		wait(30, look);
		check(g_ui->screen_pos.x < corner.x && g_ui->screen_pos.y < corner.y, "the right stick moves the camera");

		// Speed: the stick pushed to the end crosses the screen in well under a second; a slight
		// push still moves by a pixel or so per frame.
		{
			point(8, kH / 3);
			Pad full;
			full.lx = 1;
			int frames_taken = 0;
			while (controls.pointer_x() < kW - 9 && frames_taken < 200) { frame(full); ++frames_taken; }
			const int before = controls.pointer_x();
			point(kW / 2, kH / 3);
			const int from = controls.pointer_x();
			Pad slight;
			slight.lx = .25f;
			wait(30, slight);
			const int moved = controls.pointer_x() - from;
			printf("     stick: %d frames across the screen, %d px in 30 frames at a quarter push\n", frames_taken, moved);
			check(before >= kW - 9 && frames_taken <= 45 && moved >= 5 && moved <= 60, "the stick crosses the screen in 3/4 s, slight pushes stay precise");
		}

		// The edge of the screen scrolls.
		g_ui->screen_pos = {400, 400};
		Pad edge;
		edge.lx = 1;
		wait(150, edge);
		check(g_ui->screen_pos.x > 400 && controls.pointer_x() == kW - 1, "the pointer scrolls at the screen edge");

		// Touching a button of the console.
		g_ui->screen_pos = camera;
		frame();
		center = first(UnitTypes::Terran_Command_Center);
		at = on_screen(center);
		controls.finger_down(11, at.x, at.y, now);
		frame();
		controls.finger_up(11, at.x, at.y, now);
		wait(3, open);
		int train = -1;
		for (size_t i = 0; i != g_ui->card.size(); ++i) if (g_ui->card[i].ut == UnitTypes::Terran_SCV) train = int(i);
		const auto* button = hud->slot_hit(hud->slot_for(train));
		check(button && controls.panel_covers(button->x0 + 4, button->y0 + 4), "the console shows the SCV button");
		const int cell_x = button ? (button->x0 + button->x1) / 2 : 0, cell_y = button ? (button->y0 + button->y1) / 2 : 0;
		const size_t queued = center->build_queue.size();
		controls.finger_down(12, cell_x, cell_y, now);
		frame(open);
		controls.finger_up(12, cell_x, cell_y, now);
		wait(10, open);
		check(center->build_queue.size() > queued, "a touched command runs");
		frame();

		// ---- quick selection: 16 marines around the base's workers
		{
			g_ui->screen_pos = camera;
			frame();
			center = first(UnitTypes::Terran_Command_Center);
			const int side = on_screen(center).x < kW / 2 ? 1 : -1;
			const auto camp = center->sprite->position + bwgame::xy(side * 220, 0);
			std::vector<bwgame::unit_t*> marines;
			for (int i = 0; i != 16; ++i) {
				auto* u = g_ui->trigger_create_unit(g_ui->get_unit_type(UnitTypes::Terran_Marine), camp + bwgame::xy((i % 4 - 2) * 26, (i / 4 - 2) * 26), g_ui->my_player);
				if (u) marines.push_back(u);
			}
			wait(30);
			check(marines.size() == 16, "16 marines stand by the base");
			const auto chosen = [&] {
				int n = 0;
				for (auto* u : marines) n += selected(u);
				return n;
			};

			// The nearest unit: the pointer beside it, nothing under the pointer.
			auto* edge_one = *std::max_element(marines.begin(), marines.end(), [&](auto* a, auto* b) { return on_screen(a).x * side < on_screen(b).x * side; });
			const auto box = g_ui->sprite_clickable_bounds(edge_one->sprite);
			point((side > 0 ? box.to.x + 18 : box.from.x - 18) - g_ui->screen_pos.x, on_screen(edge_one).y);
			const auto pointed = g_ui->screen_to_map(controls.pointer_x(), controls.pointer_y());
			check(!g_ui->select_get_unit_at(pointed), "nothing is under the pointer, 18 pixels from a marine");
			press(kCross);
			check(g_ui->current_selection.size() == 1 && chosen() == 1, "cross takes the nearest one");
			point(controls.pointer_x() + side * 60, controls.pointer_y());
			press(kUp);
			const size_t kept = g_ui->current_selection.size();
			press(kCross);
			check(g_ui->current_selection.size() == kept, "and nobody further than 28 pixels");

			// The circle: twelve marines, no worker.
			point_at(marines[5]);
			Pad hold_cross;
			hold_cross.held = kCross;
			wait(12, hold_cross);
			check(!controls.ring() && !g_ui->is_drag_selecting, "cross held 0.2 s: not a circle yet");
			wait(14, hold_cross);
			const int early = chosen();
			wait(40, hold_cross);
			check(controls.ring() > 40 && controls.ring() < 190 && chosen() == 12 && early < 12, std::string("held longer, a circle grows until it has 12 marines, ")
				+ std::to_string(controls.ring()) + " pixels");
			save_panels(prefix + "-circle.ppm", {});
			frame();
			wait(3);
			check(!controls.ring() && chosen() == 12 && g_ui->current_selection.size() == 12, "released, they stay selected");
			point_at(scv);
			press(kUp);
			const auto before_ring = g_ui->current_selection;
			point_at(marines[5]);
			wait(40, hold_cross);
			check(chosen() > 1, "another circle");
			Pad slide = hold_cross;
			slide.lx = slide.ly = .6f;
			wait(8, slide);
			check(!controls.ring() && g_ui->is_drag_selecting && g_ui->current_selection == before_ring, "the stick makes it a box, the selection as before");
			press(kTriangle, kCross);
			frame();
			check(!g_ui->is_drag_selecting, "triangle drops the box");

			// The army: 12, the 4 others, the first ones again.
			press(kSquare, kR);
			const auto first_twelve = g_ui->current_selection;
			check(first_twelve.size() == 12 && chosen() == 12, "R + square takes 12 fighters of the screen");
			press(kSquare, kR);
			bool others = true;
			for (auto id : g_ui->current_selection) others &= std::find(first_twelve.begin(), first_twelve.end(), id) == first_twelve.end();
			check(chosen() == 4 && others, "again: the 4 others");
			press(kSquare, kR);
			check(g_ui->current_selection == first_twelve, "again: the first ones");
			const auto where = marines[0]->sprite->position;
			point(on_screen(center).x + side * 330, on_screen(center).y + 60);
			press(kCircle);
			wait(60);
			check(marines[0]->sprite->position != where || marines[5]->sprite->position != where, "and they obey");

			// Tanks and goliaths: their turrets are units of their own, never picked.
			{
				std::vector<bwgame::unit_t*> machines;
				const auto park = camp + bwgame::xy(side * 40, 60);
				for (int i = 0; i != 4; ++i)
					if (auto* u = g_ui->trigger_create_unit(g_ui->get_unit_type(i % 2 ? UnitTypes::Terran_Goliath : UnitTypes::Terran_Siege_Tank_Tank_Mode), park + bwgame::xy(i * side * 40, 0), g_ui->my_player)) machines.push_back(u);
				wait(10);
				int turrets = 0, taken = 0, picked = 0;
				for (auto* u : bwgame::ptr(g_ui->st.player_units[g_ui->my_player])) turrets += g_ui->ut_turret(u);
				for (int i = 0; i != 3; ++i) {
					press(kSquare, kR);
					for (auto id : g_ui->current_selection) {
						auto* u = g_ui->get_unit(id);
						taken += g_ui->ut_turret(u);
						picked += std::find(machines.begin(), machines.end(), u) != machines.end();
					}
				}
				const bwgame::xy at = on_screen(machines[0]);
				for (auto* u : Picks::around(at.x, at.y, 150)) taken += g_ui->ut_turret(u);
				if (auto* u = Picks::near(at.x, at.y)) taken += g_ui->ut_turret(u);
				check(machines.size() == 4 && turrets == 4 && picked >= 4 && !taken, "tanks and goliaths are taken, not their turrets: " + std::to_string(picked) + ", " + std::to_string(taken));
				for (auto* u : machines) g_ui->kill_unit(u);
				wait(30);
			}

			// The idle workers, in turn.
			for (auto* u : workers) if (!g_ui->unit_dying(u)) g_ui->set_unit_order(u, g_ui->get_order_type(bwgame::Orders::Harvest1), nullptr);
			int idle = 0;
			std::vector<bwgame::unit_t*> still;
			for (auto* u : workers) if (!g_ui->unit_dying(u) && still.size() < 2) still.push_back(u);
			for (auto* u : still) g_ui->set_unit_order(u, g_ui->get_order_type(bwgame::Orders::Stop));
			wait(6);
			g_ui->screen_pos = {0, 0};
			std::vector<bwgame::unit_t*> found;
			for (int i = 0; i != 6; ++i) {
				press(kTriangle, kR);
				if (g_ui->current_selection.size() != 1) continue;
				auto* u = g_ui->get_unit(g_ui->current_selection[0]);
				if (std::find(found.begin(), found.end(), u) == found.end()) found.push_back(u);
				const auto s = on_screen(u);
				idle += g_ui->ut_worker(u) && s.x >= 0 && s.y >= 0 && s.x < kW && s.y < hud->world_bottom();
			}
			check(idle == 6 && found.size() >= 2 && std::find(found.begin(), found.end(), still[0]) != found.end()
				&& std::find(found.begin(), found.end(), still[1]) != found.end(), "R + triangle goes from one idle worker to the next, in sight");
			check(!controls.no_worker, "and says nothing");
			g_ui->screen_pos = camera;
			for (auto* u : marines) if (!g_ui->unit_dying(u)) g_ui->kill_unit(u);
			wait(60);
		}

		// ---- worst-case arena (VITA_WORST_CASE build): 2 minutes of fighting
		{
			const auto home = g_ui->screen_pos;
			vita_battle::Arena arena;
			int made = 0, low = 1 << 30, high = 0;
			const int steps = 120 * 1000 / 42;
			for (int i = 0; i != steps; ++i) {
				made += arena.update(unsigned(i * 42), g_ui->my_player, custom_bot_slot);
				native_step();
				if (i * 42 >= 10000) {
					const int alive = vita_battle::fighters(g_ui->my_player) + vita_battle::fighters(custom_bot_slot);
					low = std::min(low, alive);
					high = std::max(high, alive);
				}
				if (i % 2) continue;
				openbw_render(now += 84);
				draw_console();
			}
			printf("     ARENA waves=%d made=%d fighters %d..%d outcome=%d\n", arena.waves, made, low, high, g_ui->outcome);
			check(arena.waves >= 3 && !g_ui->outcome, "the worst-case arena keeps a battle going for 2 minutes");
			check(low >= 60 && high <= 2 * 156, "the arena keeps 60 to 312 fighters");
			g_ui->screen_pos = home;  // the next battle is around the base again
		}

		// ---- test battle (step 6)
		{
			const int before = vita_battle::units();
			press(kSquare, kSelect);
			check(controls.battle && !controls.paused, "SELECT + square asks for a test battle");
			controls.battle = false;
			const int made = vita_battle::start(g_ui->my_player, custom_bot_slot);
			check(made >= 200, "the test battle puts about 208 units on screen");
			using clock = std::chrono::steady_clock;
			const auto ms = [](clock::time_point from) { return std::chrono::duration<double, std::milli>(clock::now() - from).count(); };
			double step_total = 0, step_worst = 0, draw_total = 0, draw_worst = 0;
			int peak_bullets = 0, draws = 0;
			const int steps = 30 * 1000 / 42;  // 30 s of game
			for (int i = 0; i != steps; ++i) {
				auto begin = clock::now();
				native_step();
				const double took = ms(begin);
				step_total += took;
				step_worst = std::max(step_worst, took);
				peak_bullets = std::max(peak_bullets, vita_battle::bullets());
				if (i % 2) continue;
				begin = clock::now();
				openbw_render(now += 84);
				draw_console();
				const double drew = ms(begin);
				draw_total += drew;
				draw_worst = std::max(draw_worst, drew);
				++draws;
				if (i == 200) {
					vita_panels::Sample sample;
					sample.fps = 60;
					sample.speed = 100;
					sample.units = vita_battle::units();
					vita_panels::Card counter, notice;
					panels.counter(counter, sample);
					panels.line(notice, vita_text::tr("Test battle: %1 units", {std::to_string(made)}), 48);
					save_panels(prefix + "-battle.ppm", {&counter, &notice});
				}
			}
			const int after = vita_battle::units();
			printf("     BATTLE made=%d units %d -> %d bullets peak=%d step avg=%.2f worst=%.2f ms render avg=%.2f worst=%.2f ms (PC) outcome=%d\n",
				made, before + made, after, peak_bullets, step_total / steps, step_worst, draw_total / draws, draw_worst, g_ui->outcome);
			check(after <= before + made * 3 / 4, "the armies fight: a quarter of the units die in 30 s");
		}

		// ---- system buttons
		press(kStart);
		check(controls.paused && g_ui->paused && naudio::paused, "START pauses");
		const int stopped = openbw_frame();
		const size_t silent = sound.size();
		wait(30);
		check(openbw_frame() == stopped && loudness(silent) == 0, "nothing moves and nothing is heard");
		{
			using vita_panels::Pause;
			Pause pause;
			Pause::Game game;
			pause.read_slots = [] {
				std::vector<vita_campaign::SaveInfo> list(8);
				for (int i = 0; i != 2; ++i) {
					list[size_t(i)].used = true;
					list[size_t(i)].title = i ? "Lost Temple" : "Wasteland";
					list[size_t(i)].frame = 9000 * (i + 1);
					list[size_t(i)].created = 202612221830;
				}
				return list;
			};
			pause.open();
			pause.draw(panels, game);
			save_panels(prefix + "-pause.ppm", {&pause.card}, 53);
			check(pause.press(0, game) == Pause::kNone && pause.press(kCircle, game) == Pause::kResume && pause.press(kCross, game) == Pause::kResume,
				"the pause: CROSS on its first line, or CIRCLE, goes on");
			pause.press(kDown, game);
			check(pause.press(kCross, game) == Pause::kNone && pause.saved.size() == 8, "the pause: the save slots");
			pause.draw(panels, game);
			save_panels(prefix + "-slots.ppm", {&pause.card}, 53);
			check(pause.press(kCross, game) == Pause::kSave + 2, "the pause: CROSS saves in the first free slot");
			pause.draw(panels, game);
			const auto zone = [&](int action) {
				for (const auto& z : pause.card.zones) if (z.action == action) return z;
				return vita_panels::Card::Zone{-9, -9, 0, 0, 0};
			};
			const auto touch = [&](int action) {
				const auto z = zone(action);
				const int got = pause.tap(z.x + z.w / 2, z.y + z.h / 2, game);
				pause.draw(panels, game);
				return got;
			};
			check(touch(Pause::kHelp) == Pause::kNone && zone(Pause::kBack).w, "the pause: a finger opens the buttons' help");
			save_panels(prefix + "-help.ppm", {&pause.card}, 53);
			check(touch(Pause::kBack) == Pause::kNone && zone(Pause::kLeave).w, "the pause: and goes back");
			check(touch(Pause::kSlots) == Pause::kNone && touch(Pause::kSlot + 5) == Pause::kNone && touch(Pause::kSlot + 5) == Pause::kSave + 5,
				"the pause: a slot touched twice is saved to");
			pause.draw(panels, game);
			check(touch(Pause::kLeave) == Pause::kLeave, "the pause: a finger leaves the game");
			pause.open();
			game.online = true;
			game.can_save = false;
			pause.draw(panels, game);
			check(!zone(Pause::kSlots).w, "the pause: no save in a network game");
			save_panels(prefix + "-online.ppm", {&pause.card}, 53);
			pause.press(kUp, game);
			check(pause.press(kCross, game) == Pause::kLeave, "the pause: UP goes to its last line");
			pause.open();
			game.online = false;
			game.replay = true;
			game.speed = 2;
			game.sight = vita_text::tr("everyone");
			pause.press(kDown, game);
			check(pause.press(kRight, game) == Pause::kSpeed, "a replay's pause: the speed");
			pause.draw(panels, game);
			vita_panels::Card status, notice;
			panels.line(status, vita_text::tr("Replay") + "    1:23 / 12:34    x2    " + game.sight, 8, 2, 330);
			panels.line(notice, vita_text::tr("Game saved in slot %1.", {"3"}), kH - 48);
			save_panels(prefix + "-replay.ppm", {&pause.card, &status, &notice}, 53);
			vita_panels::Card end, one;
			panels.choices(end, vita_text::tr("Victory"), "", "", {{vita_text::tr("Missions"), 2, vita_campaign::kCircleSign},
				{vita_text::tr("Next mission"), 1, vita_campaign::kCrossSign}}, 1, true);
			save_panels(prefix + "-victory.ppm", {&end});
			panels.choices(one, vita_text::tr("Local Network"), "", vita_text::tr("The connection to the host was lost."), {{vita_text::tr("Menu"), 1, vita_campaign::kCrossSign}}, 0, true);
			save_panels(prefix + "-lost.ppm", {&one});
			const int revision = one.revision;
			panels.choices(one, vita_text::tr("Local Network"), "", vita_text::tr("The connection to the host was lost."), {{vita_text::tr("Menu"), 1, vita_campaign::kCrossSign}}, 0, true);
			check(one.revision == revision, "a panel that says the same is not made again");
		}
		press(kStart);
		check(!controls.paused && !naudio::paused, "START resumes");
		check(!controls.counter, "no counter unless asked for");
		press(kTriangle, kSelect);
		check(controls.counter, "SELECT + triangle shows the counter");
		press(kSelect);
		check(!controls.quit, "SELECT alone does not quit");
		press(kStart, kSelect);
		check(controls.quit && !controls.paused, "SELECT + START quits without pausing");

		int peak = 0;
		for (auto v : sound) peak = std::max(peak, std::abs(int(v)));
		size_t clipped = 0;
		for (auto v : sound) clipped += std::abs(int(v)) >= 32766;
		printf("SOUND peak=%d rms=%.1f clipped=%zu/%zu clips=%zu\n", peak, loudness(0), clipped, sound.size(), naudio::clips.size());
		save_wav(prefix + "-sound.wav");
		printf("%d failure(s), %d frames\n", failures, frames);
		close_game();
		return failures != 0;
	} catch (const std::exception& error) {
		fprintf(stderr, "ERROR %s\n", error.what());
		return 1;
	}
}
