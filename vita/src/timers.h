#pragma once
// Time spent in each drawing pass and in the main parts of a game step, when the host
// provides a clock. vita/prepare.py puts the timers in the generated engine.
#include <cstdint>

namespace vita_fast {

enum {
	kPassTiles, kPassSprites, kPassFog, kPassOverlays, kPassMinimap, kPassHud,
	kSimUnits, kSimShortPath, kSimBullets, kSimThingies, kSimTriggers,
	kBandWork, kBandSpan,
	kPasses
};
inline uint64_t (*pass_clock)() = nullptr;
inline uint64_t pass_time[kPasses] = {};

struct PassTimer {
	int pass;
	uint64_t begin = pass_clock ? pass_clock() : 0;
	explicit PassTimer(int p) : pass(p) {}
	~PassTimer() { if (pass_clock) pass_time[pass] += pass_clock() - begin; }
};

// Inside a game step the short paths alone are timed hundreds of times: off unless
// the host measures (the worst-case build).
inline bool time_steps = false;

struct StepTimer {
	int pass;
	bool on = time_steps && pass_clock;
	uint64_t begin = on ? pass_clock() : 0;
	explicit StepTimer(int p) : pass(p) {}
	~StepTimer() { if (on) pass_time[pass] += pass_clock() - begin; }
};

// The bands of the sprites pass (fast_draw.h), with the same switch: kBandWork adds
// up the time of every band, kBandSpan what three cores taking them in order need.
// Close to a third of the work: the bands share it well.
inline uint64_t band_time[64];

struct BandTimer {
	int band;
	bool on = time_steps && pass_clock;
	uint64_t begin = on ? pass_clock() : 0;
	explicit BandTimer(int b) : band(b) {}
	~BandTimer() { if (on) band_time[band] = pass_clock() - begin; }
};

inline void add_band_times(int bands) {
	if (!time_steps || !pass_clock) return;
	uint64_t cores[3] = {};
	for (int i = 0; i != bands; ++i) {
		uint64_t* first = cores;
		for (auto& core : cores) if (core < *first) first = &core;
		*first += band_time[i];
		pass_time[kBandWork] += band_time[i];
	}
	uint64_t span = 0;
	for (auto core : cores) if (core > span) span = core;
	pass_time[kBandSpan] += span;
}

}  // namespace vita_fast
