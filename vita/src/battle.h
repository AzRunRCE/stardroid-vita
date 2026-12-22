// A big fight on demand (SELECT + square), to measure the worst case for step 6:
// two armies appear on screen and attack each other; Arena keeps one going. Needs the
// engine (g_ui).
#pragma once

namespace vita_battle {

struct Squad {
	bwgame::UnitTypes type;
	int count;
};

// One army; the enemy gets the same. 104 units each, ground and air.
inline const Squad kArmy[] = {
	{bwgame::UnitTypes::Terran_Marine, 48},
	{bwgame::UnitTypes::Terran_Firebat, 16},
	{bwgame::UnitTypes::Terran_Goliath, 12},
	{bwgame::UnitTypes::Terran_Siege_Tank_Tank_Mode, 12},
	{bwgame::UnitTypes::Terran_Wraith, 16},
};

// One army, left (away -1) or right (away 1) of center, 12 units a column; it
// attack-moves to the other side. Returns the number of units made.
inline int army(int owner, int away, bwgame::xy center) {
	using namespace bwgame;
	auto& ui = *g_ui;
	constexpr int kRows = 12, kSpacing = 24, kGap = 120;
	int made = 0, i = 0;
	for (const auto& squad : kArmy)
		for (int n = 0; n != squad.count; ++n, ++i) {
			const xy at = center + xy(away * (kGap + i / kRows * kSpacing), (i % kRows - kRows / 2) * kSpacing);
			// Near a map edge or a cliff, nearer the centre.
			unit_t* u = nullptr;
			for (int tries = 0; !u && tries != 10; ++tries)
				u = ui.trigger_create_unit(ui.get_unit_type(squad.type), at - xy(away * tries * 48, 0), owner);
			if (!u) continue;
			++made;
			ui.set_unit_order(u, ui.get_order_type(Orders::AttackMove), center - xy(away * 2 * kGap, 0));
		}
	return made;
}

// The player's army on the left, the enemy's on the right.
inline int start(int player, int enemy, bwgame::xy center) {
	return army(player, -1, center) + army(enemy, 1, center);
}

// Around the screen centre (SELECT + square).
inline int start(int player, int enemy) {
	auto& ui = *g_ui;
	return start(player, enemy, ui.screen_pos + bwgame::xy(int(ui.view_width) / 2, int(ui.camera_height()) / 2));
}

// Test units of that player still alive.
inline int fighters(int owner) {
	int count = 0;
	for (auto* u : bwgame::ptr(g_ui->st.visible_units)) {
		if (g_ui->unit_dead(u) || u->owner != owner) continue;
		for (const auto& squad : kArmy)
			if (u->unit_type->id == squad.type) {
				++count;
				break;
			}
	}
	return count;
}

// The worst-case build (VITA_WORST_CASE) keeps a fight going for as long as the game
// runs. The first wave comes at first_at, in the middle of the map, and the camera goes
// there; a side down to half an army gets a new one, so each keeps 52 to 156 units.
// The game can no longer end: once a side was wiped out, the winner was declared and
// the game stopped (with the battle next to the base, the winners destroyed it).
struct Arena {
	static constexpr int kRefill = 52;
	unsigned first_at = 0, next_check = 0;
	bwgame::xy center;
	int waves = 0;

	// Called every frame (milliseconds); returns the units made by a new wave, or 0.
	int update(unsigned now, int player, int enemy) {
		if (now < first_at || now < next_check) return 0;
		next_check = now + 1000;
		auto& ui = *g_ui;
		if (!waves) {
			ui.competitive = false;  // no victory or defeat
			center = bwgame::xy(int(ui.game_st.map_width) / 2, int(ui.game_st.map_height) / 2);
			ui.center_on(center);
		}
		int made = 0;
		if (fighters(player) < kRefill) made += army(player, -1, center);
		if (fighters(enemy) < kRefill) made += army(enemy, 1, center);
		waves += made > 0;
		return made;
	}
};

// Units alive on the map and shots in flight, for the log.
inline int units() {
	int count = 0;
	for (auto* u : bwgame::ptr(g_ui->st.visible_units)) count += !g_ui->unit_dead(u);
	return count;
}

inline int bullets() {
	int count = 0;
	for (auto* b : bwgame::ptr(g_ui->st.active_bullets)) (void)b, ++count;
	return count;
}

}  // namespace vita_battle
