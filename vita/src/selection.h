#pragma once
// What the pad selects beyond a click under the pointer: the unit nearest to it, those in a
// circle, the fighters on the screen, the next idle worker. Only the player's own selection
// changes here, as with a click: the engine sends it with the next order, so network games
// and replays see nothing new. Included after native/runtime.cpp.
#include <algorithm>
#include <climits>
#include <cmath>
#include <vector>

namespace vita_controls {

struct Picks {
	using unit_t = bwgame::unit_t;
	using xy = bwgame::xy;
	using Ids = bwgame::a_vector<bwgame::unit_id>;
	static constexpr int kReach = 28;  // pixels between the pointer and a unit it takes, as for a finger
	static constexpr size_t kMost = 12;  // the original's

	static bool locked() { return g_ui->paused || g_ui->campaign_control_lock; }
	static xy on_screen(const unit_t* u) { return u->sprite->position - g_ui->screen_pos; }

	static bool visible(const unit_t* u) {
		return u && u->sprite && !g_ui->unit_dying(u) && !g_ui->u_loaded(u) && g_ui->unit_can_be_selected(u);
	}
	static bool mine(const unit_t* u) { return !g_ui->spectator && u->owner == g_ui->my_player && visible(u); }

	static bool hatching(const unit_t* u) { return g_ui->unit_is(u, bwgame::UnitTypes::Zerg_Larva) || g_ui->unit_is_egg(u); }

	// What an army is made of: whoever attacks or casts. Not the workers, the transports,
	// the overlords, the observers or the mines.
	static bool fights(const unit_t* u) {
		using bwgame::UnitTypes;
		if (g_ui->ut_building(u) || g_ui->ut_worker(u) || hatching(u) || !g_ui->u_completed(u)) return false;
		if (g_ui->unit_is(u, UnitTypes::Terran_Vulture_Spider_Mine) || g_ui->unit_is(u, UnitTypes::Protoss_Interceptor)) return false;
		return g_ui->unit_can_attack(u) || g_ui->ut_has_energy(u) || g_ui->unit_is_carrier(u) || g_ui->unit_is_reaver(u);
	}

	static int distance(const unit_t* u, xy at) {  // from what can be clicked of it
		const auto b = g_ui->sprite_clickable_bounds(u->sprite);
		const int dx = std::max({b.from.x - at.x, 0, at.x - b.to.x}), dy = std::max({b.from.y - at.y, 0, at.y - b.to.y});
		return int(std::sqrt(float(dx * dx + dy * dy)));
	}

	// The unit a click there is for: the one under it, or the nearest within reach, the
	// player's own first, units before buildings.
	static unit_t* near(int x, int y) {
		const xy at = g_ui->screen_to_map(x, y);
		if (auto* exact = g_ui->select_get_unit_at(at)) return exact;
		unit_t* best = nullptr;
		int least = INT_MAX;
		for (auto* u : g_ui->find_units(g_ui->square_at(at, kReach + 16))) {
			if (!visible(u)) continue;
			const int d = distance(u, at);
			if (d > kReach) continue;
			const int score = d + (u->owner == g_ui->my_player ? 0 : u->owner == 11 ? 14 : 6) + (g_ui->ut_building(u) ? 8 : 0);
			if (score < least) {
				least = score;
				best = u;
			}
		}
		return best;
	}

	// Whether the pointer is over a unit worth slowing down for: a mobile one of a player,
	// not selected yet.
	static bool over_unit(int x, int y) {
		const xy at = g_ui->screen_to_map(x, y);
		for (auto* u : g_ui->find_units(g_ui->square_at(at, 16)))
			if (u->owner < 8 && !g_ui->ut_building(u) && visible(u) && distance(u, at) <= 4 && !g_ui->current_selection_is_selected(u)) return true;
		return false;
	}

	// A point of the screen where the engine's click finds that unit. `free`: not the console.
	template <class Free>
	static bool spot(unit_t* u, const Free& free, int& x, int& y) {
		const auto b = g_ui->sprite_clickable_bounds(u->sprite);
		for (int fy : {50, 35, 65, 20, 80})
			for (int fx : {50, 35, 65, 20, 80}) {
				const xy at = b.from + xy((b.to.x - b.from.x) * fx / 100, (b.to.y - b.from.y) * fy / 100);
				const xy s = at - g_ui->screen_pos;
				if (g_ui->select_get_unit_at(at) != u || !free(s.x, s.y)) continue;
				x = s.x;
				y = s.y;
				return true;
			}
		return false;
	}

	// `first` then `units`, up to twelve. Said and settled by g_ui->on_selection().
	static void select(const Ids& first, const std::vector<unit_t*>& units) {
		const Ids kept = first;  // it may be the selection itself
		g_ui->current_selection_clear();
		for (auto id : kept)
			if (auto* u = g_ui->get_unit(id)) g_ui->current_selection_add(u);
		for (auto* u : units)
			if (g_ui->current_selection.size() < kMost) g_ui->current_selection_add(u);
	}

	static void nearest_first(std::vector<unit_t*>& units, xy at) {
		const auto far = [&](const unit_t* u) {
			const xy d = u->sprite->position - at;
			return d.x * d.x + d.y * d.y;
		};
		std::stable_sort(units.begin(), units.end(), [&](const unit_t* a, const unit_t* b) { return far(a) < far(b); });
	}

	// The player's units in the circle, the nearest first: its fighters, or else its workers,
	// or else the others.
	static std::vector<unit_t*> around(int x, int y, int radius) {
		std::vector<unit_t*> kinds[3];
		if (locked()) return {};
		const xy at = g_ui->screen_to_map(x, y);
		for (auto* u : g_ui->find_units(g_ui->square_at(at, radius))) {
			if (!mine(u) || g_ui->ut_building(u)) continue;
			const xy d = u->sprite->position - at;
			if (d.x * d.x + d.y * d.y <= radius * radius) kinds[fights(u) ? 0 : g_ui->ut_worker(u) ? 1 : 2].push_back(u);
		}
		for (auto& units : kinds)
			if (!units.empty()) {
				nearest_first(units, at);
				return units;
			}
		return {};
	}

	// The fighters on the screen, from its middle out.
	template <class Free>
	static std::vector<unit_t*> army(const Free& free) {
		std::vector<unit_t*> units;
		if (locked()) return units;
		const xy from = g_ui->screen_pos, size(int(g_ui->view_width), int(g_ui->view_height));
		for (auto* u : g_ui->find_units({from, from + size})) {
			const xy s = on_screen(u);
			if (mine(u) && fights(u) && s.x >= 0 && s.y >= 0 && s.x < size.x && s.y < size.y && free(s.x, s.y)) units.push_back(u);
		}
		nearest_first(units, from + xy(size.x / 2, int(g_ui->camera_height()) / 2));
		return units;
	}

	// The worker without work that follows `after`, or the first; null if all are busy.
	static unit_t* idle_worker(bwgame::unit_id after) {
		if (locked()) return nullptr;
		std::vector<unit_t*> idle;
		for (auto* u : bwgame::ptr(g_ui->st.player_units[g_ui->my_player])) {
			if (!u || !mine(u) || !g_ui->ut_worker(u) || !g_ui->u_completed(u) || g_ui->u_burrowed(u)) continue;
			const auto order = u->order_type->id;
			if (order == bwgame::Orders::PlayerGuard || order == bwgame::Orders::Guard || order == bwgame::Orders::Stop || u->order_type == u->unit_type->human_ai_idle)
				if (u->order_queue.empty()) idle.push_back(u);
		}
		if (idle.empty()) return nullptr;
		const auto index = [](const unit_t* u) { return g_ui->get_unit_id(u).raw_value; };
		std::sort(idle.begin(), idle.end(), [&](const unit_t* a, const unit_t* b) { return index(a) < index(b); });
		for (auto* u : idle)
			if (index(u) > after.raw_value) return u;
		return idle.front();
	}
};

}  // namespace vita_controls
