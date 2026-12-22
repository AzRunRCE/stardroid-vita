// The game's own interface art, read from the player's archives and drawn into the
// indexed canvas: PCX, GRP, FNT (encrypted in the classic data), BIN dialogs, TBL.
// Port of the Android NativeArt and ClassicFontCipher; needs native/runtime.cpp.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

namespace vita_art {

using Bytes = std::vector<uint8_t>;

inline int u16(const Bytes& b, size_t p) { return p + 2 <= b.size() ? b[p] | b[p + 1] << 8 : 0; }
inline uint32_t u32(const Bytes& b, size_t p) { return uint32_t(u16(b, p)) | uint32_t(u16(b, p + 2)) << 16; }

// A file of the archives ("game/tconsole.pcx"), or empty.
inline Bytes read(const std::string& name) {
	std::string path = name;
	for (auto& c : path) if (c == '/') c = '\\';
	auto data = read_asset(-1, path);
	return Bytes(data.begin(), data.end());
}

inline Bytes require(const std::string& name) {
	Bytes b = read(name);
	if (b.empty()) throw std::runtime_error("Missing game file " + name);
	return b;
}

// The indexed canvas: one byte per pixel, game palette.
struct Canvas {
	uint8_t* pixels;
	int pitch, width, height;

	void fill(int x, int y, int w, int h, uint8_t color) {
		const int x0 = std::max(0, x), y0 = std::max(0, y), x1 = std::min(width, x + w), y1 = std::min(height, y + h);
		for (int row = y0; row < y1; ++row) memset(pixels + size_t(row) * pitch + x0, color, size_t(std::max(0, x1 - x0)));
	}

	void frame(int x, int y, int w, int h, uint8_t color) {
		fill(x, y, w, 1, color);
		fill(x, y + h - 1, w, 1, color);
		fill(x, y, 1, h, color);
		fill(x + w - 1, y, 1, h, color);
	}
};

// Pixels with a mask: `solid` is 0 where the canvas shows through.
struct Image {
	int width = 0, height = 0;
	std::vector<uint8_t> pixels, solid;

	explicit operator bool() const { return width > 0; }

	void resize(int w, int h) {
		width = w;
		height = h;
		pixels.assign(size_t(w) * h, 0);
		solid.assign(size_t(w) * h, 0);
	}

	// Draws columns [from_x, to_x) of rows [from_y, to_y) of the image at x, y. The screen
	// edges are cut once per row, and four pixels at a time are copied or skipped when
	// all four are solid or all see-through: the Vita spent a third of the console here.
	void draw(Canvas& c, int x, int y, int from_x = 0, int from_y = 0, int to_x = 1 << 20, int to_y = 1 << 20) const {
		to_x = std::min(to_x, width);
		to_y = std::min(to_y, height);
		const int shift = x - from_x;  // dx = sx + shift
		const int sx0 = std::max({0, from_x, -shift}), sx1 = std::min(to_x, c.width - shift);
		if (sx0 >= sx1) return;
		for (int sy = std::max(0, from_y); sy < to_y; ++sy) {
			const int dy = y + sy - from_y;
			if (dy < 0 || dy >= c.height) continue;
			const uint8_t* src = pixels.data() + size_t(sy) * width;
			const uint8_t* mask = solid.data() + size_t(sy) * width;
			uint8_t* dst = c.pixels + size_t(dy) * c.pitch + shift;
			int sx = sx0;
			for (; sx + 4 <= sx1; sx += 4) {
				uint32_t m;
				memcpy(&m, mask + sx, 4);
				if (m == 0) continue;
				if ((m & 0x000000ff) && (m & 0x0000ff00) && (m & 0x00ff0000) && (m & 0xff000000)) {
					memcpy(dst + sx, src + sx, 4);
					continue;
				}
				for (int k = sx; k != sx + 4; ++k) if (mask[k]) dst[k] = src[k];
			}
			for (; sx < sx1; ++sx) if (mask[sx]) dst[sx] = src[sx];
		}
	}

	// The same pixels mirrored left to right.
	Image mirrored() const {
		Image out;
		out.resize(width, height);
		for (int y = 0; y != height; ++y)
			for (int x = 0; x != width; ++x) {
				out.pixels[size_t(y) * width + x] = pixels[size_t(y) * width + width - 1 - x];
				out.solid[size_t(y) * width + x] = solid[size_t(y) * width + width - 1 - x];
			}
		return out;
	}
};

// Nearest colour of the game palette (the tileset's WPE, 4 bytes an entry).
inline uint8_t nearest(const uint8_t* wpe, int r, int g, int b) {
	int best = 0, distance = 1 << 30;
	for (int i = 1; i != 256; ++i) {
		const int dr = wpe[i * 4] - r, dg = wpe[i * 4 + 1] - g, db = wpe[i * 4 + 2] - b;
		const int d = dr * dr * 3 + dg * dg * 4 + db * db * 2;
		if (d < distance) {
			distance = d;
			best = i;
		}
	}
	return uint8_t(best);
}

struct Pcx {
	int width = 0, height = 0, stride = 0;
	std::vector<uint8_t> pixels;  // stride * height
	uint8_t palette[768] = {};

	explicit Pcx(const Bytes& b) {
		if (b.size() < 897 || b[0] != 10 || b[3] != 8 || b[65] != 1) throw std::runtime_error("Invalid PCX");
		width = u16(b, 8) - u16(b, 4) + 1;
		height = u16(b, 10) - u16(b, 6) + 1;
		stride = u16(b, 66);
		if (width < 1 || height < 1 || width > 2048 || height > 2048 || stride < width) throw std::runtime_error("Invalid PCX size");
		memcpy(palette, b.data() + b.size() - 768, 768);
		pixels.assign(size_t(stride) * height, 0);
		size_t p = 128, o = 0;
		while (o < pixels.size()) {
			if (p >= b.size() - 769) throw std::runtime_error("Truncated PCX");
			int v = b[p++];
			size_t n = 1;
			if ((v & 192) == 192) {
				n = size_t(v & 63);
				v = b[p++];
			}
			if (n == 0 || o + n > pixels.size()) throw std::runtime_error("Invalid PCX run");
			memset(pixels.data() + o, v, n);
			o += n;
		}
	}

	// Indices of the game palette: those whose colour differs are matched to the nearest.
	// Index 0 is see-through when `transparent`.
	Image image(const uint8_t* wpe, bool transparent) const {
		uint8_t remap[256];
		for (int i = 0; i != 256; ++i) {
			const int r = palette[i * 3], g = palette[i * 3 + 1], b = palette[i * 3 + 2];
			const bool same = std::abs(r - wpe[i * 4]) + std::abs(g - wpe[i * 4 + 1]) + std::abs(b - wpe[i * 4 + 2]) <= 6;
			remap[i] = same ? uint8_t(i) : nearest(wpe, r, g, b);
		}
		Image out;
		out.resize(width, height);
		for (int y = 0; y != height; ++y)
			for (int x = 0; x != width; ++x) {
				const uint8_t i = pixels[size_t(y) * stride + x];
				out.pixels[size_t(y) * width + x] = remap[i];
				out.solid[size_t(y) * width + x] = !(transparent && i == 0);
			}
		return out;
	}
};

// A GRP frame. `raw`: uncompressed rows (dialog art, icons.grp), where index 0 is see-through.
// `remap` changes the colours (unit colour ramps), `centered` uses the whole GRP size.
inline Image grp(const Bytes& b, int id, const uint8_t* remap = nullptr, bool raw = false, bool centered = false) {
	Image out;
	if (b.size() < 6 || id < 0 || id >= u16(b, 0)) return out;
	const size_t at = 6 + size_t(id) * 8;
	if (at + 8 > b.size()) return out;
	const int w = b[at + 2], h = b[at + 3];
	const size_t base = u32(b, at + 4);
	const int cw = centered ? u16(b, 2) : w, ch = centered ? u16(b, 4) : h;
	if (w == 0 || h == 0 || w > cw || h > ch || cw > 1024 || ch > 768 || base >= b.size()) return out;
	const int ox = (cw - w) / 2, oy = (ch - h) / 2;  // like Android: centred, not the frame offsets
	out.resize(cw, ch);
	const auto put = [&](int x, int y, uint8_t v) {
		const size_t i = size_t(y + oy) * cw + x + ox;
		if (x + ox < cw && y + oy < ch) {
			out.pixels[i] = remap ? remap[v] : v;
			out.solid[i] = 1;
		}
	};
	if (raw) {
		if (base + size_t(w) * h > b.size()) return Image();
		for (int y = 0; y != h; ++y)
			for (int x = 0; x != w; ++x)
				if (uint8_t v = b[base + size_t(y) * w + x]) put(x, y, v);
		return out;
	}
	if (base + size_t(h) * 2 > b.size()) return Image();
	for (int y = 0; y != h; ++y) {
		size_t p = base + size_t(u16(b, base + size_t(y) * 2));
		int x = 0;
		while (x < w) {
			if (p >= b.size()) return Image();
			const int v = b[p++];
			if (v & 128) {
				x += v & 127;
				continue;
			}
			const int n = v & 64 ? v & 63 : v;
			if (n == 0 || x + n > w) return Image();
			if (v & 64) {
				if (p >= b.size()) return Image();
				const uint8_t repeat = b[p++];
				for (int k = 0; k != n; ++k) put(x++, y, repeat);
			} else {
				if (p + size_t(n) > b.size()) return Image();
				for (int k = 0; k != n; ++k) put(x++, y, b[p++]);
			}
		}
	}
	return out;
}

inline std::vector<std::string> tbl(const Bytes& b) {
	std::vector<std::string> out;
	if (b.size() < 2) return out;
	const int count = u16(b, 0);
	for (int i = 0; i != count; ++i) {
		size_t p = size_t(u16(b, 2 + size_t(i) * 2)), e = p;
		while (e < b.size() && b[e]) ++e;
		out.emplace_back(p < b.size() ? std::string(b.begin() + long(p), b.begin() + long(e)) : std::string());
	}
	return out;
}

// A BIN dialog: the positions of the original controls.
struct Widget {
	int id = 0, x = 0, y = 0, w = 0, h = 0;
};

struct Dialog {
	std::vector<Widget> widgets;

	explicit Dialog(const Bytes& b) {
		size_t p = u32(b, 66);
		for (int guard = 0; p > 0 && guard != 512; ++guard) {
			if (p + 86 > b.size()) throw std::runtime_error("Invalid dialog");
			Widget w;
			w.x = u16(b, p + 4);
			w.y = u16(b, p + 6);
			w.w = u16(b, p + 12);
			w.h = u16(b, p + 14);
			w.id = u16(b, p + 32);
			widgets.push_back(w);
			p = u32(b, p);
		}
		if (widgets.empty()) throw std::runtime_error("Empty dialog");
	}

	const Widget* get(int id) const {
		for (auto& w : widgets) if (w.id == id) return &w;
		return nullptr;
	}
};

// ---- the classic installer's encrypted FONT envelope (ClassicFontCipher.java)

namespace cipher {

inline bool plain(const Bytes& d) { return d.size() >= 8 && d[0] == 'F' && d[1] == 'O' && d[2] == 'N' && d[3] == 'T'; }

inline bool wrapped(const Bytes& d) {
	if (d.size() < 72 || d.size() > 1024 * 1024 || (d.size() - 8) % 64 != 0) return false;
	const int tail = d[d.size() - 3];
	return d[d.size() - 4] == 0 && tail <= 64 && int(d.size()) - 72 + tail > 0;
}

inline int32_t word(const uint8_t* p) { return int32_t(uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24); }

// Arithmetic right shift on purpose, like the original: not a true rotation.
inline int32_t rotate(int32_t n, int bits) { return int32_t(uint32_t(n) << bits) | (n >> (32 - bits)); }

// SHA-0 schedule, see the Java version.
inline void compress(int32_t* state, const uint8_t* input) {
	int32_t s[80];
	for (int i = 0; i != 16; ++i) s[i] = word(input + i * 4);
	for (int i = 16; i != 80; ++i) s[i] = s[i - 3] ^ s[i - 8] ^ s[i - 14] ^ s[i - 16];
	uint32_t a = uint32_t(state[0]), b = uint32_t(state[1]), c = uint32_t(state[2]), d = uint32_t(state[3]), e = uint32_t(state[4]);
	for (int i = 0; i != 80; ++i) {
		uint32_t mix, k;
		if (i < 20) { mix = (b & c) | (~b & d); k = 0x5a827999; }
		else if (i < 40) { mix = b ^ c ^ d; k = 0x6ed9eba1; }
		else if (i < 60) { mix = (b & c) | (b & d) | (c & d); k = 0x8f1bbcdc; }
		else { mix = b ^ c ^ d; k = 0xca62c1d6; }
		const uint32_t next = uint32_t(rotate(int32_t(a), 5)) + mix + e + k + uint32_t(s[i]);
		e = d; d = c; c = uint32_t(rotate(int32_t(b), 30)); b = a; a = next;
	}
	state[0] = int32_t(uint32_t(state[0]) + a); state[1] = int32_t(uint32_t(state[1]) + b);
	state[2] = int32_t(uint32_t(state[2]) + c); state[3] = int32_t(uint32_t(state[3]) + d);
	state[4] = int32_t(uint32_t(state[4]) + e);
}

inline int multiply(int a, int b) {
	return int(((a == 0 ? 65536LL : a) * (b == 0 ? 65536LL : b)) % 65537) & 65535;
}

inline int inverse(int value) {
	long long result = 1, base = value == 0 ? 65536 : value;
	for (int e = 65535; e != 0; e >>= 1) {
		if (e & 1) result = result * base % 65537;
		base = base * base % 65537;
	}
	return int(result) & 65535;
}

inline void decrypt_block(const uint8_t* in, uint8_t* out, const int* keys, const int* inv) {
	const uint32_t w0 = uint32_t(word(in)), w1 = uint32_t(word(in + 4));
	int a = multiply(int(w0 & 65535), inv[48]);
	int b = (int(w1 & 65535) - keys[50]) & 65535;
	int c = (int(w0 >> 16) - keys[49]) & 65535;
	int d = multiply(int(w1 >> 16), inv[51]);
	for (int at = 42; at >= 0; at -= 6) {
		const int first = multiply(a ^ b, keys[at + 4]);
		const int second = multiply(((c ^ d) + first) & 65535, keys[at + 5]);
		const int sum = (first + second) & 65535;
		const int next_b = ((c ^ sum) - keys[at + 1]) & 65535;
		const int next_c = ((b ^ second) - keys[at + 2]) & 65535;
		a = multiply(a ^ second, inv[at]);
		d = multiply(d ^ sum, inv[at + 3]);
		b = next_b;
		c = next_c;
	}
	const int v[4] = {a, b, c, d};
	for (int i = 0; i != 4; ++i) {
		out[i * 2] = uint8_t(v[i]);
		out[i * 2 + 1] = uint8_t(v[i] >> 8);
	}
}

inline Bytes unwrap(const Bytes& encoded, const std::string& password, bool font) {
	static const int32_t kInitial[5] = {0x67452301, int32_t(0xefcdab89), int32_t(0x98badcfe), 0x10325476, int32_t(0xc3d2e1f0)};
	uint8_t seed[112], repeated[64];
	Bytes clear(encoded.size() - 8);
	for (int i = 0; i != 64; ++i) repeated[i] = uint8_t(password[size_t(i) % password.size()]);
	int32_t digest[5];
	memcpy(digest, kInitial, sizeof(digest));
	compress(digest, repeated);
	uint32_t random = 0x4fa7;
	for (int i = 0; i != 112; ++i) {
		random = random * 214013u + 2531011u;
		seed[i] = uint8_t((random >> 16) ^ uint32_t(digest[i % 20 / 4] >> (i % 4 * 8)));
	}
	int keys[52], inv[52] = {};
	for (int i = 0; i != 8; ++i) keys[i] = seed[i * 2] | seed[i * 2 + 1] << 8;
	for (int i = 8; i != 52; ++i) {
		const int lane = i % 8;
		const int left = lane < 7 ? i - 7 : i - 15, right = lane < 6 ? i - 6 : i - 14;
		keys[i] = (keys[left] << 9 | keys[right] >> 7) & 65535;
	}
	for (int i = 0; i < 52; i += 6) {
		inv[i] = inverse(keys[i]);
		if (i + 3 < 52) inv[i + 3] = inverse(keys[i + 3]);
	}
	int32_t state[5];
	memcpy(state, kInitial, sizeof(state));
	compress(state, seed + 48);
	for (size_t offset = 0; offset < clear.size(); offset += 64) {
		if (offset % 512 == 0)
			for (size_t block = offset; block < offset + 64; block += 8) decrypt_block(&encoded[block], &clear[block], keys, inv);
		else memcpy(&clear[offset], &encoded[offset], 64);
		for (int i = 0; i != 64; ++i) {
			const int at = (63 - i) % 20;
			clear[offset + size_t(i)] = uint8_t(clear[offset + size_t(i)] - uint8_t(state[at / 4] >> (at % 4 * 8)));
		}
		if (font && offset == 0 && !plain(clear)) throw std::runtime_error("Font cannot be decoded");
		if (offset % 1024 == 0) compress(state, &clear[offset]);
	}
	if (word(&encoded[clear.size()]) != state[0]) throw std::runtime_error("Font checksum mismatch");
	clear.resize(clear.size() - 64 + encoded[encoded.size() - 3]);
	return clear;
}

// `gid`: font/font.gid of the same data.
inline Bytes decode(const Bytes& data, const Bytes& gid) {
	if (plain(data)) return data;
	if (!wrapped(data) || !wrapped(gid) || gid.size() > 4096) throw std::runtime_error("Unsupported font data");
	std::string fixed;
	uint32_t state = 0x150b;
	while (fixed.size() < 19) {
		state = state * 214013u + 2531011u;
		if (const char next = char(state >> 16)) fixed += next;
	}
	const Bytes identity = unwrap(gid, fixed, false);
	size_t end = 0;
	while (end < identity.size() && identity[end]) {
		if (identity[end] < 32 || identity[end] > 126 || end >= 63) throw std::runtime_error("Invalid font metadata");
		++end;
	}
	if (end == 0 || end == identity.size()) throw std::runtime_error("Invalid font metadata");
	return unwrap(data, std::string(identity.begin(), identity.begin() + long(end)), true);
}

}  // namespace cipher

// ---- text

// A FONT with the colour ramps of tfontgam.pcx. Strings are the data's bytes; codes
// below 32 change the colour (1: back to the default) like in the original.
class Font {
	Bytes data;
	const Pcx* tint = nullptr;
	const uint8_t* wpe = nullptr;
	int low = 0, high = 0;

	static std::pair<int, int> ramp(int c) {
		switch (c) {
		case 3: return {0, 1}; case 4: return {0, 2}; case 5: return {0, 3}; case 6: return {0, 4};
		case 7: return {0, 5}; case 8: return {1, 0}; case 11: return {0, 6}; case 14: return {1, 1};
		case 15: return {1, 2}; case 16: return {1, 3}; case 17: return {1, 4}; case 20: return {0, 7};
		case 21: return {1, 5}; case 22: return {1, 6}; case 23: return {1, 7}; case 24: return {2, 0};
		case 25: return {2, 1}; case 27: return {2, 2}; case 28: return {2, 3}; case 29: return {2, 4};
		case 30: return {2, 5}; case 31: return {2, 7}; default: return {0, 0};
		}
	}

	size_t glyph_at(int code) const {
		if (code < low || code > high) return 0;
		const size_t p = u32(data, 8 + size_t(code - low) * 4);
		return p + 4 <= data.size() ? p : 0;
	}

public:
	int height = 0, spacing = 0;
	uint8_t shadow = 0;  // when set, every pixel of this colour (drop shadows)

	Font() = default;
	Font(Bytes bytes, const Pcx& colors, const uint8_t* palette, int extra_spacing)
		: data(std::move(bytes)), tint(&colors), wpe(palette), spacing(extra_spacing) {
		if (!cipher::plain(data)) throw std::runtime_error("Invalid FONT");
		low = data[4];
		high = data[5];
		height = data[7];
		if (high < low || height < 1 || height > 64 || 8 + 4 * size_t(high - low + 1) > data.size()) throw std::runtime_error("Invalid FONT");
	}

	explicit operator bool() const { return !data.empty(); }

	int advance(int c) const {
		if (c == ' ') return data[6] / 2;
		if (c == '\t') return data[6] * 2;
		if (c < 32) return 0;
		const size_t p = glyph_at(c);
		return p ? data[p] + data[p + 2] + spacing : 0;
	}

	int measure(const std::string& s) const {
		int w = 0;
		for (unsigned char c : s) w += advance(c);
		return w;
	}

	// Word wrap to `width` pixels (0: no wrap); '\n' always breaks.
	std::vector<std::string> lines(const std::string& s, int width) const {
		std::vector<std::string> out;
		out.resize(wrap(s, width, out));
		return out;
	}

	// lines(), written over the first strings of `out`, whose memory is kept; returns how many.
	// The console draws its texts every frame: the Vita's allocator is slow. One thread only.
	size_t wrap(const std::string& s, int width, std::vector<std::string>& out) const {
		static std::string line, word;
		line.clear();
		word.clear();
		size_t n = 0;
		const auto emit = [&] {
			if (n == out.size()) out.emplace_back();
			out[n++] = line;
		};
		int x = 0;
		const auto flush_word = [&] {
			const int w = measure(word);
			if (width > 0 && x > 0 && x + w > width) {
				while (!line.empty() && line.back() == ' ') line.pop_back();
				emit();
				line.clear();
				x = 0;
			}
			line += word;
			x += w;
			word.clear();
		};
		for (char c : s) {
			if (c == '\r') continue;
			if (c == '\n') {
				flush_word();
				emit();
				line.clear();
				x = 0;
				continue;
			}
			word += c;
			if (c == ' ') flush_word();
		}
		flush_word();
		while (!line.empty() && line.back() == ' ') line.pop_back();
		emit();
		return n;
	}

	void glyph(Canvas& canvas, int code, int color, int left, int top) const {
		const size_t at = glyph_at(code);
		if (!at) return;
		size_t p = at;
		const int w = data[p], h = data[p + 1], ox = data[p + 2], oy = data[p + 3];
		p += 4;
		if (w == 0 || w > 64 || h > 64 || oy + h > height) return;
		const auto r = ramp(color);
		int n = 0;
		while (n < w * h && p < data.size()) {
			const int b = data[p++];
			n += b >> 3;
			if (n >= w * h) break;
			if (const int col = b & 7) {
				const size_t ti = size_t(r.first) * size_t(tint->stride) + size_t(r.second) * 8 + size_t(col);
				const uint8_t index = ti < tint->pixels.size() ? tint->pixels[ti] : 0;
				const uint8_t* rgb = wpe + index * 4;
				const bool clear = index == 0 || (rgb[0] >= 248 && rgb[1] == 0 && rgb[2] >= 248);
				const int x = left + n % w + ox, y = top + n / w + oy;
				if (!clear && x >= 0 && y >= 0 && x < canvas.width && y < canvas.height)
					canvas.pixels[size_t(y) * canvas.pitch + x] = shadow ? shadow : index;
				++n;
			}
		}
	}

	// align: 0 left, 1 centre, 2 right inside `width`. Returns the y after the text.
	int draw(Canvas& canvas, const std::string& s, int left, int top, int width = 0, int align = 0,
			int color = 2, int line_height = 0) const {
		int current = color;
		bool hidden = false;
		static std::vector<std::string> wrapped;  // its strings keep their memory from text to text
		const size_t count = wrap(s, width, wrapped);
		for (size_t i = 0; i != count; ++i) {
			const std::string& line = wrapped[i];
			int a = line.find('\x13') != std::string::npos ? 1 : line.find('\x12') != std::string::npos ? 2 : align;
			int x = left + (a == 1 ? (width - measure(line)) / 2 : a == 2 ? width - measure(line) : 0);
			for (unsigned char code : line) {
				if (code < 32) {
					if (code == 1) {
						current = color;
						hidden = false;
					} else if (code == 9) x += advance(code);
					else if (code == 12) hidden = true;
					else if (code != 18 && code != 19) {
						current = code;
						hidden = false;
					}
					continue;
				}
				if (!hidden) glyph(canvas, code, current, x, top);
				x += advance(code);
			}
			top += line_height > 0 ? std::max(line_height, height + 1) : height;
		}
		return top;
	}
};

}  // namespace vita_art
