#pragma once
// Faster versions of the engine's per-pixel loops, for the Vita's Cortex-A9.
// They produce exactly the same pixels (vita/tests/host_smoke.cpp compares them).
// vita/prepare.py makes the generated ui.h call them.
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>
#ifdef __ARM_NEON
#include <arm_neon.h>
#endif
#include "timers.h"
#include "workers.h"

#define VITA_FAST_DRAW 1

namespace vita_fast {

// One 32x32 terrain tile, clipped like the original draw_tile. Bitmaps are stored
// little-endian, so a row of eight pixels is a plain eight byte copy.
template<typename tileset_T>
inline void draw_tile(tileset_T& img, size_t megatile_index, uint8_t* dst, size_t pitch,
		size_t offset_x, size_t offset_y, size_t width, size_t height) {
	static_assert(__BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__, "tile bitmaps are little-endian");
	const auto* images = &img.vx4.at(megatile_index).images[0];
	auto bitmap = [&](size_t image_index) {
		auto& entry = img.vr4.at(image_index / 2);
		return reinterpret_cast<const uint8_t*>(
			(image_index & 1) ? entry.inverted_bitmap.data() : entry.bitmap.data());
	};
	if (offset_x == 0 && offset_y == 0 && width == 32 && height == 32) {
		// Whole rows of 32 pixels, so each destination cache line is filled at once.
		for (size_t ty = 0; ty != 32; ty += 8, images += 4) {
			const uint8_t* const a = bitmap(images[0]);
			const uint8_t* const b = bitmap(images[1]);
			const uint8_t* const c = bitmap(images[2]);
			const uint8_t* const d = bitmap(images[3]);
			if (ty != 24)
				for (int i = 4; i != 8; ++i) {
					const uint8_t* ahead = bitmap(images[i]);
					__builtin_prefetch(ahead);
					__builtin_prefetch(ahead + 32);
				}
			uint8_t* out = dst + ty * pitch;
			for (size_t y = 0; y != 64; y += 8, out += pitch) {
#ifdef __ARM_NEON
				vst1q_u8(out, vcombine_u8(vld1_u8(a + y), vld1_u8(b + y)));
				vst1q_u8(out + 16, vcombine_u8(vld1_u8(c + y), vld1_u8(d + y)));
#else
				memcpy(out, a + y, 8);
				memcpy(out + 8, b + y, 8);
				memcpy(out + 16, c + y, 8);
				memcpy(out + 24, d + y, 8);
#endif
			}
		}
		return;
	}
	for (size_t ty = 0; ty != 32; ty += 8) {
		for (size_t tx = 0; tx != 32; tx += 8) {
			const uint8_t* src = bitmap(*images++);
			const size_t x0 = std::max(tx, offset_x), x1 = std::min(tx + 8, width);
			if (x0 >= x1) continue;
			const size_t y0 = std::max(ty, offset_y), y1 = std::min(ty + 8, height);
			for (size_t y = y0; y < y1; ++y)
				memcpy(dst + y * pitch + x0, src + (y - ty) * 8 + (x0 - tx), x1 - x0);
		}
	}
}

// Value shared by the 256 entries of the darkest table, or -1.
inline int uniform_level(const uint8_t* table) {
	for (int i = 1; i != 256; ++i) if (table[i] != table[0]) return -1;
	return table[0];
}

// row[i] = table[row[i]]. Four pixels per memory access: the Cortex-A9 only does one
// per cycle.
inline void remap(uint8_t* row, int count, const uint8_t* table) {
	int i = 0;
	for (; i + 4 <= count; i += 4) {
		uint32_t v;
		memcpy(&v, row + i, 4);
		v = uint32_t(table[v & 255]) | uint32_t(table[v >> 8 & 255]) << 8
			| uint32_t(table[v >> 16 & 255]) << 16 | uint32_t(table[v >> 24]) << 24;
		memcpy(row + i, &v, 4);
	}
	for (; i != count; ++i) row[i] = table[row[i]];
}

// One row of fog. The original interpolates four corners per pixel; along a row the
// level is linear inside each 32 pixel cell, so it only needs one addition, and the
// large lit or unexplored areas need none.
inline void fog_row(uint8_t* row, int width, int origin_x, int base_tx, int grid_width,
		const uint8_t* g0, const uint8_t* g1, int fy, const uint8_t* dark, int black) {
	for (int sx = 0; sx < width;) {
		const int mx = origin_x + sx;
		const int fx = mx & 31;
		const int run = std::min(32 - fx, width - sx);
		const int gx = std::max(0, std::min((mx >> 5) - base_tx, grid_width - 2));
		const int left = g0[gx] * (32 - fy) + g1[gx] * fy;
		const int right = g0[gx + 1] * (32 - fy) + g1[gx + 1] * fy;
		uint8_t* out = row + sx;
		if (left == right) {
			const int level = left >> 5;
			if (level == 0 && black >= 0) memset(out, black, size_t(run));
			else if (level < 31) remap(out, run, dark + 256 * level);
		} else {
			const int slope = right - left;
			int value = left * 32 + slope * fx;
			for (int i = 0; i != run; ++i, value += slope) {
				const int level = value >> 10;
				if (level < 31) out[i] = dark[256 * level + out[i]];
			}
		}
		sx += run;
	}
}

// The sprites pass in horizontal bands, one call per band on any core (prepare.py
// band_sprites). Each band draws every sprite in order, clipped to its rows, so the
// pixels are those of a single pass, and a band skips the sprites outside its rows.
// Band 0 is the whole screen, for other callers.
constexpr int kBands = 8;
inline bool band_sprites = true;  // false: one pass on one core, to compare
struct Band {
	int top = 0, bottom = 0;
	uintptr_t lo = 0, hi = UINTPTR_MAX;  // its rows in the canvas
	std::vector<uint8_t> cloak, warp;    // draw_image's scratch buffers
	bool owns(const uint8_t* p) const { return uintptr_t(p) >= lo && uintptr_t(p) < hi; }
};

// Equal heights: cutting where the sprites' pixels weigh the same was slower (PC bench,
// 8 bands: span 0.206 ms instead of 0.190), the dynamic sharing already balances them.
inline void set_bands(Band* bands, uint8_t* data, size_t pitch, int height) {
	for (int i = 1; i <= kBands; ++i) {
		bands[i].top = height * (i - 1) / kBands;
		bands[i].bottom = height * i / kBands;
		bands[i].lo = uintptr_t(data + size_t(bands[i].top) * pitch);
		bands[i].hi = uintptr_t(data + size_t(bands[i].bottom) * pitch);
	}
}

// Health bars clip themselves to the screen in a way that is not exact for a cut
// through the middle of a bar, so they keep it and only the band's rows are written.
inline void band_memset(const Band& band, uint8_t* p, int c, size_t n) {
	if (band.owns(p)) memset(p, c, n);
}

// 256 opaque RGBA entries from a tileset .wpe palette.
inline void build_palette(uint32_t* lut, const uint8_t* wpe) {
	for (int i = 0; i != 256; ++i, wpe += 4)
		lut[i] = uint32_t(wpe[0]) | uint32_t(wpe[1]) << 8 | uint32_t(wpe[2]) << 16 | 0xff000000u;
}

// Copy to video memory, which the CPU writes uncached: every store is a bus transfer, so
// they must be as wide as possible (4 byte stores made a frame take 19.8 ms instead of 11.6).
inline void copy_to_video(uint8_t* dst, const uint8_t* src, size_t bytes) {
#ifdef __ARM_NEON
	for (; bytes >= 64; bytes -= 64)
		__asm__ volatile("pld [%0, #192]\n\tvldmia %0!, {d0-d7}\n\tvstmia %1!, {d0-d7}"
			: "+r"(src), "+r"(dst) : : "d0", "d1", "d2", "d3", "d4", "d5", "d6", "d7", "memory");
#endif
	memcpy(dst, src, bytes);
}

// The indexed canvas as it is, for a paletted texture.
inline void upload_indexed(uint8_t* dst, size_t dst_pitch, const uint8_t* src, size_t src_pitch,
		int width, int height) {
	parallel_rows(height, 16, [&](int from, int to) {
		for (int y = from; y != to; ++y)
			copy_to_video(dst + size_t(y) * dst_pitch, src + size_t(y) * src_pitch, size_t(width));
	});
}

// upload_indexed on the two other cores while the caller goes on (workers.h launch):
// the game steps that follow a frame leave the canvas alone. join() before the canvas
// is drawn again or the texture shown. The object must stay alive until then.
inline bool async_upload = true;  // false: the host waits at once, to compare
struct IndexedUpload {
	static constexpr int kRows = 16;
	uint8_t* dst = nullptr;
	const uint8_t* src = nullptr;
	size_t dst_pitch = 0, src_pitch = 0;
	int width = 0, height = 0;

	void operator()(int i) const {
		const int to = std::min(height, (i + 1) * kRows);
		for (int y = i * kRows; y < to; ++y)
			copy_to_video(dst + size_t(y) * dst_pitch, src + size_t(y) * src_pitch, size_t(width));
	}

	void start(uint8_t* to, size_t to_pitch, const uint8_t* from, size_t from_pitch, int w, int h) {
		dst = to;
		dst_pitch = to_pitch;
		src = from;
		src_pitch = from_pitch;
		width = w;
		height = h;
		launch((h + kRows - 1) / kRows, *this);
	}
};

// No NEON here: it would have to load values just stored by the integer unit, which
// stalls the Cortex-A9.
inline void expand_rows(uint32_t* dst, size_t dst_pixels, const uint8_t* src, size_t src_pitch,
		int width, int from, int to, const uint32_t* lut) {
	dst += size_t(from) * dst_pixels;
	src += size_t(from) * src_pitch;
	for (int y = from; y != to; ++y, dst += dst_pixels, src += src_pitch) {
		int x = 0;
		for (; x + 8 <= width; x += 8) {
			uint32_t v, w;
			memcpy(&v, src + x, 4);
			memcpy(&w, src + x + 4, 4);
#ifdef __ARM_NEON
			if (!(x & 31)) __builtin_prefetch(src + x + 96);
#endif
			uint32_t* out = dst + x;
			out[0] = lut[v & 255];
			out[1] = lut[v >> 8 & 255];
			out[2] = lut[v >> 16 & 255];
			out[3] = lut[v >> 24];
			out[4] = lut[w & 255];
			out[5] = lut[w >> 8 & 255];
			out[6] = lut[w >> 16 & 255];
			out[7] = lut[w >> 24];
		}
		for (; x != width; ++x) dst[x] = lut[src[x]];
	}
}

inline void expand(uint32_t* dst, size_t dst_pixels, const uint8_t* src, size_t src_pitch,
		int width, int height, const uint32_t* lut) {
	parallel_rows(height, 16, [&](int from, int to) {
		constexpr int kChunk = 960;
		alignas(64) uint32_t row[kChunk];
		for (int y = from; y != to; ++y)
			for (int x = 0; x < width; x += kChunk) {
				const int count = std::min(kChunk, width - x);
				expand_rows(row, 0, src + size_t(y) * src_pitch + x, 0, count, 0, 1, lut);
				copy_to_video(reinterpret_cast<uint8_t*>(dst + size_t(y) * dst_pixels + x),
					reinterpret_cast<const uint8_t*>(row), size_t(count) * 4);
			}
	});
}

}  // namespace vita_fast
