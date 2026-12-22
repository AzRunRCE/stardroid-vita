// PC smoke test for the Vita host's engine calls: same resolution, same match,
// no window. Build it for 32 bits to share the console's data sizes.
//   host_smoke DATA_DIR MAP TICKS OUTPUT.ppm
#include "../../native/runtime.cpp"
#include <chrono>
#include <fstream>
#ifdef _WIN32
#include <psapi.h>
#endif

// FNV-1a over every frame drawn, to compare drawing code. "direct" reads the indexed
// canvas like the Vita host; otherwise the engine's own RGBA framebuffer is used.
static uint64_t image_hash = 14695981039346656037ull;
static std::vector<uint32_t> direct_image;
static bool direct = false;

static const uint8_t* picture() {
#ifdef VITA_FAST_DRAW
	if (direct) {
		uint32_t lut[256];
		vita_fast::build_palette(lut, g_ui->tileset_img.wpe.data());
		auto& canvas = *g_ui->indexed_surface;
		direct_image.resize(size_t(canvas.w) * canvas.h);
		vita_fast::expand(direct_image.data(), canvas.w, static_cast<const uint8_t*>(canvas.lock()),
			canvas.pitch, canvas.w, canvas.h, lut);
		canvas.unlock();
		return reinterpret_cast<const uint8_t*>(direct_image.data());
	}
#endif
	return openbw_framebuffer();
}

static void draw(double now) {
	openbw_render(now);
	const uint8_t* p = picture();
	for (size_t i = 0, n = size_t(960) * 544 * 4; i != n; ++i) image_hash = (image_hash ^ p[i]) * 1099511628211ull;
}

int main(int argc, char** argv) {
	try {
		if (argc < 5) throw std::runtime_error("usage: host_smoke DATA_DIR MAP TICKS OUTPUT.ppm [direct] [compare]");
		bool compare = false;
		for (int i = 5; i < argc; ++i) {
			if (std::string(argv[i]) == "direct") direct = true;
			if (std::string(argv[i]) == "compare") compare = true;
		}
		const std::string data = argv[1];
		const int width = 960, height = 544, ticks = atoi(argv[3]);
		open_archive(0, data + "/StarDat.mpq");
		open_archive(1, data + "/BrooDat.mpq");
		open_archive(2, data + "/Patch_rt.mpq");
		open_archive(3, argv[2]);
		close_game();
		openbw_init_race_ai(width, height, 1, custom_bot_slot, custom_ai_race);
		openbw_set_external_cursor(1);
		openbw_mouse_move(-100, -100);
#ifdef VITA_FAST_DRAW
		g_ui->host_reads_indexed = direct;
#endif
		printf("POINTER_BITS %d\n", int(sizeof(void*) * 8));
		printf("START checksum=%u resources=%s\n", openbw_checksum(), openbw_resources());
		// Tap the first worker, then the ground: exercises selection, orders and sounds.
		auto worker = [&]() -> bwgame::unit_t* {
			for (auto* u : bwgame::ptr(g_ui->st.player_units[0])) if (u && !g_ui->ut_building(u)) return u;
			return nullptr;
		};
		openbw_render(0);
		if (auto* u = worker()) {
			const auto at = u->sprite->position;
			command(4, at.x - g_ui->screen_pos.x, at.y - g_ui->screen_pos.y, 0, 0);
			openbw_render(42);
			printf("SELECTED type=%d\n", openbw_selected_type());
			command(4, at.x - g_ui->screen_pos.x + 160, at.y - g_ui->screen_pos.y + 120, 0, 0);
			for (int i = 0; i < 96; ++i) { native_step(); if (i % 6 == 0) openbw_render(84 + i * 42.); }
			const auto now = u->sprite->position;
			printf("MOVED %d,%d CLIPS %zu\n", now.x - at.x, now.y - at.y, naudio::clips.size());
		}
		using clock = std::chrono::steady_clock;
		double step = 0, worst = 0, render = 0;
		int renders = 0;
		for (int i = 0; i < ticks; ++i) {
			auto begin = clock::now();
			native_step();
			double ms = std::chrono::duration<double, std::milli>(clock::now() - begin).count();
			step += ms;
			worst = std::max(worst, ms);
			if (i % 6 == 0) {
				begin = clock::now();
				openbw_render(i * 42.);
				render += std::chrono::duration<double, std::milli>(clock::now() - begin).count();
				++renders;
				// Sweep the camera over the whole map, odd offsets included.
				if (compare) {
					command(3, i / 240 % 2 ? -53 : 53, i / 960 % 2 ? -29 : 29, 0, 0);
					draw(i * 42.);
				}
			}
			if (i % 2400 == 2399)
				printf("AT frame=%d checksum=%u outcome=%d\n", openbw_frame(), openbw_checksum(), openbw_outcome());
		}
		draw(ticks * 42.);
		if (g_campaign && !g_campaign->ai_error.empty()) throw std::runtime_error(g_campaign->ai_error.c_str());
		int units[2] = {};
		for (int p = 0; p < 2; ++p)
			for (auto* u : bwgame::ptr(g_ui->st.player_units[p])) if (u) ++units[p];
		const uint8_t* pixels = picture();
		std::ofstream out(argv[4], std::ios::binary);
		out << "P6\n" << width << " " << height << "\n255\n";
		for (int i = 0; i < width * height; ++i) out.write(reinterpret_cast<const char*>(pixels) + i * 4, 3);
		std::vector<int16_t> samples(48000 * 2);
		naudio::mix(samples.data(), 48000, 48000);
		size_t pcm = 0;
		for (auto& clip : naudio::clips) if (clip) pcm += clip->pcm.size() * sizeof(clip->pcm[0]);
		printf("END frame=%d outcome=%d units=%d/%d checksum=%u\n", openbw_frame(), openbw_outcome(),
			units[0], units[1], openbw_checksum());
		printf("IMAGES %016llx%s\n", (unsigned long long)image_hash, direct ? " (direct)" : "");
		printf("TIME step=%.3fms worst=%.3fms render=%.3fms clips=%zu pcm=%zuKB\n", step / std::max(1, ticks),
			worst, render / std::max(1, renders), naudio::clips.size(), pcm / 1024);
#ifdef _WIN32
		PROCESS_MEMORY_COUNTERS memory = {};
		// Commit charge: mapped archives are excluded, like on the console.
		if (GetProcessMemoryInfo(GetCurrentProcess(), &memory, sizeof(memory)))
			printf("MEMORY peak=%uKB now=%uKB\n", unsigned(memory.PeakPagefileUsage / 1024), unsigned(memory.PagefileUsage / 1024));
#endif
		auto saved = save_game();
		const unsigned before = openbw_checksum();
		for (int i = 0; i < 48; ++i) native_step();
		const unsigned later = openbw_checksum();
		restore_game(saved);
		printf("SAVE bytes=%zu restored=%s\n", saved.size(), openbw_checksum() == before ? "same" : "DIFFERENT");
		for (int i = 0; i < 48; ++i) native_step();
		printf("REPLAYED %s\n", openbw_checksum() == later ? "same" : "DIFFERENT");
		close_game();
		return 0;
	} catch (const std::exception& error) {
		fprintf(stderr, "ERROR %s\n", error.what());
		return 1;
	}
}
