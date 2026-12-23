// Draws StarDroid Vita's own pictures: a round droid whose eye is a star, a planet, a nebula
// and the title. Everything is computed here, nothing is taken from a game or a library.
//   art OUTPUT_DIR   writes pic0.ppm, bg.ppm, startup.ppm and icon0.ppm (then vita/livearea.py)
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <thread>
#include <vector>

struct V { float x, y, z; };
static V operator+(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
static V operator-(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
static V operator*(V a, float k) { return {a.x * k, a.y * k, a.z * k}; }
static V operator*(V a, V b) { return {a.x * b.x, a.y * b.y, a.z * b.z}; }
static float dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static float length(V a) { return std::sqrt(dot(a, a)); }
static V unit(V a) { return a * (1 / length(a)); }
static float clamp(float v, float low = 0, float high = 1) { return std::max(low, std::min(high, v)); }
static float smooth(float a, float b, float v) { v = clamp((v - a) / (b - a)); return v * v * (3 - 2 * v); }
static V mix(V a, V b, float k) { return a * (1 - k) + b * k; }

// ---- noise
static float hash(int x, int y, int z) {
	uint32_t h = uint32_t(x) * 374761393u + uint32_t(y) * 668265263u + uint32_t(z) * 2147483647u;
	h = (h ^ (h >> 13)) * 1274126177u;
	h ^= h >> 16;
	return float(h & 0xffffff) / 0xffffff;
}
static float noise(V p) {
	const int x = int(std::floor(p.x)), y = int(std::floor(p.y)), z = int(std::floor(p.z));
	auto ease = [](float t) { return t * t * t * (t * (t * 6 - 15) + 10); };
	const float u = ease(p.x - x), v = ease(p.y - y), w = ease(p.z - z);
	auto side = [&](int k) {
		const float a = hash(x, y, k) * (1 - u) + hash(x + 1, y, k) * u, b = hash(x, y + 1, k) * (1 - u) + hash(x + 1, y + 1, k) * u;
		return a * (1 - v) + b * v;
	};
	return side(z) * (1 - w) + side(z + 1) * w;
}
static float cloud(V p, int octaves) {
	float sum = 0, k = .5f;
	for (int i = 0; i != octaves; ++i, k *= .5f) {
		sum += k * noise(p);
		p = V{p.x * 1.6f + p.y * 1.2f, p.y * 1.6f - p.x * 1.2f, p.z * 2} + V{7.3f, 1.7f, 4.1f};
	}
	return sum;
}

static const V kSun = unit({-.62f, .58f, .53f});

// ---- the sky: u, v in units of the picture's height, from its centre
static V sky(float u, float v, float pixel) {
	const V p{u * 1.7f + 3, v * 1.7f + 1, .5f};
	const float bend = cloud(p, 5), veil = cloud(p + V{bend * 2.2f, bend * 1.4f, 2}, 6), dust = cloud(V{p.x * 1.3f + veil * 1.5f, p.y * 1.3f, 9}, 6);
	const float band = std::exp(-std::pow((v - u * .42f - .05f) * 1.9f, 2.f));
	V c = mix({.006f, .010f, .026f}, {.012f, .028f, .060f}, clamp(.5f + v));
	c = c + V{.05f, .22f, .42f} * (std::pow(clamp(veil * 1.6f - .45f), 2.f) * band * 1.5f);
	c = c + V{.50f, .13f, .22f} * (std::pow(clamp(dust * 1.7f - .62f), 2.f) * band * 1.4f);
	c = c + V{.95f, .48f, .16f} * (std::pow(clamp(veil * dust * 3.2f - .70f), 2.f) * band * 1.2f);
	c = c * (1 - .55f * band * smooth(.52f, .72f, cloud(V{p.x * 2, p.y * 2 + 5, 3}, 5)));
	c = c * .55f;
	// Two sizes of stars, one per cell at most.
	for (int layer = 0; layer != 2; ++layer) {
		const float cell = layer ? .085f : .024f;
		const int cx = int(std::floor(u / cell)), cy = int(std::floor(v / cell));
		for (int y = cy - 1; y <= cy + 1; ++y)
			for (int x = cx - 1; x <= cx + 1; ++x) {
				const float light = hash(x, y, 11 + layer);
				if (light < (layer ? .84f : pixel > .004f ? .93f : .70f)) continue;
				const float dx = u - (x + .2f + .6f * hash(x, y, 21 + layer)) * cell, dy = v - (y + .2f + .6f * hash(x, y, 31 + layer)) * cell;
				const float r = std::max(pixel * .55f, layer ? .0016f : .0007f), d = (dx * dx + dy * dy) / (r * r);
				const float bright = (light - .69f) * (layer ? 5.5f : 2.4f);
				const V tint = mix({1, .82f, .62f}, {.66f, .82f, 1}, hash(x, y, 41));
				c = c + tint * (bright * (std::exp(-d) + (layer ? .035f / (1 + d * .12f) * std::exp(-d * .004f) : 0)));
			}
	}
	return c;
}

// ---- a planet over it
static void planet(V& c, float u, float v, float px, float py, float r) {
	const float x = (u - px) / r, y = (v - py) / r, d = std::sqrt(x * x + y * y);
	const V glow{.20f, .55f, 1};
	if (d < 1) {
		const V n{x, y, std::sqrt(1 - d * d)};
		const V q{n.x * .92f + n.y * .39f, n.y * .92f - n.x * .39f, n.z};
		const float warp = cloud(q * 2.1f + V{4, 4, 4}, 5);
		const float ground = cloud(V{q.x * 2.6f + warp * 1.6f, q.y * 4.2f + warp, q.z * 2.6f}, 7), clouds = cloud(V{q.x * 3 + warp * 2.4f, q.y * 6, q.z * 3 + 8}, 6);
		V land = mix({.035f, .075f, .12f}, {.30f, .20f, .14f}, smooth(.42f, .60f, ground));
		land = mix(land, {.62f, .42f, .26f}, smooth(.58f, .74f, ground));
		land = mix(land, {.75f, .82f, .90f}, .65f * smooth(.50f, .72f, clouds));
		const float day = dot(n, kSun), rim = std::pow(1 - n.z, 3.2f);
		c = land * (1.25f * smooth(-.10f, .75f, day)) + V{.004f, .008f, .018f};
		c = c + glow * (rim * 1.25f * smooth(-.35f, .55f, day));
		// Lights of the night side.
		const float town = cloud(q * 23.f, 3);
		c = c + V{1, .55f, .20f} * (.50f * smooth(.60f, .72f, town) * smooth(.44f, .56f, ground) * smooth(.02f, -.22f, day) * n.z);
	}
	const float out = std::max(0.f, d - 1), lit = smooth(-.75f, .7f, (x * kSun.x + y * kSun.y) / std::max(d, .001f));
	if (d >= 1) c = c + glow * ((.60f * std::exp(-out * 26) + .10f * std::exp(-out * 6)) * lit);
}

// ---- the droid: distances to its parts. Part: 0 shell, 1 dark metal, 2 trim, 3 glass
struct Hit { float d; int part; };
static float box(V p, V b, float r) {
	const V q{std::fabs(p.x) - b.x + r, std::fabs(p.y) - b.y + r, std::fabs(p.z) - b.z + r};
	return length({std::max(q.x, 0.f), std::max(q.y, 0.f), std::max(q.z, 0.f)}) + std::min(std::max({q.x, q.y, q.z}), 0.f) - r;
}
static float ring(V p, float r, float t) { const float a = std::sqrt(p.x * p.x + p.y * p.y) - r; return std::sqrt(a * a + p.z * p.z) - t; }
static float rod(V p, V a, V b, float r) {
	const V ab = b - a, ap = p - a;
	return length(ap - ab * clamp(dot(ap, ab) / dot(ab, ab))) - r;
}
static Hit droid(V p) {
	Hit h{1e9f, 0};
	const auto add = [&](float d, int part) { if (d < h.d) h = {d, part}; };
	const float ball = length(p) - 1, side = std::fabs(p.x), across = std::sqrt(p.x * p.x + p.y * p.y);
	// The shell: two halves, plates cut in them, a round hole for the eye.
	float shell = ball;
	shell = std::max(shell, .028f - std::fabs(p.y + .02f + (p.z > 0 ? 0 : 0)));
	shell = std::max(shell, .016f - std::fabs(side - .60f));
	shell = std::max(shell, .013f - std::fabs(length({p.x, p.y - 1.05f, p.z - .25f}) - .62f));
	if (p.z > 0) shell = std::max(shell, .60f - across);
	add(shell, 0);
	add(length(p) - .955f + (p.z > 0 ? .30f * smooth(.62f, .50f, across) : 0), 1);
	// The eye: a trim, a dark cone, the glass.
	if (p.z > 0) {
		add(ring(p - V{0, 0, .80f}, .595f, .062f), 2);
		add(ring(p - V{0, 0, .74f}, .47f, .035f), 1);
		add(length(p - V{0, 0, .10f}) - .76f, 3);
	}
	// Ears with a disc, and a fin behind each.
	const V m{side, p.y, p.z};
	const V e = m - V{1.0f, 0, 0};
	add(std::max(std::sqrt(e.y * e.y + e.z * e.z) - .36f, std::fabs(e.x) - .10f) - .02f, 1);
	add(std::max(std::sqrt(e.y * e.y + e.z * e.z) - .25f, std::fabs(e.x - .10f) - .06f) - .02f, 2);
	V f = m - V{1.32f, .30f, -.18f};
	f = {f.x * .82f + f.y * .57f, f.y * .82f - f.x * .57f, f.z};
	add(box(f, {.15f, .62f, .045f}, .03f), 0);
	add(box(f - V{0, .10f, .04f}, {.045f, .40f, .03f}, .02f), 1);
	add(rod(m, {.95f, .05f, -.1f}, {1.22f, .20f, -.18f}, .07f), 1);
	// The antenna.
	add(rod(p, {.34f, .86f, -.2f}, {.52f, 1.50f, -.34f}, .022f), 1);
	add(length(p - V{.52f, 1.50f, -.34f}) - .06f, 2);
	return h;
}

// Seen turned a little, x, y in units of its radius; alpha 0 beside it.
static V droid_light(float x, float y, float turn, float nod, float& alpha, float& eye) {
	const float ct = std::cos(turn), st = std::sin(turn), cn = std::cos(nod), sn = std::sin(nod);
	const auto turned = [&](V p) {
		p = {p.x, p.y * cn - p.z * sn, p.y * sn + p.z * cn};
		return V{p.x * ct - p.z * st, p.y, p.x * st + p.z * ct};
	};
	const V from = turned({0, 0, 7}), ray = unit(turned({x, y, 0}) - from), sun = turned(kSun), back = turned(unit({.75f, -.15f, -.65f}));
	alpha = eye = 0;
	float t = 4.6f;
	Hit h{};
	int step = 0;
	for (; step != 220 && t < 10; ++step) {
		h = droid(from + ray * t);
		if (h.d < .0008f) break;
		t += h.d * .7f;
	}
	if (t >= 10 || step == 220) return {0, 0, 0};
	alpha = 1;
	const V p = from + ray * t;
	const float s = .0015f;
	const V n = unit({droid(p + V{s, 0, 0}).d - droid(p - V{s, 0, 0}).d, droid(p + V{0, s, 0}).d - droid(p - V{0, s, 0}).d,
		droid(p + V{0, 0, s}).d - droid(p - V{0, 0, s}).d});
	float shade = 1, open = 0;
	for (float d = .03f; d < 3; ) {
		const float near = droid(p + n * .01f + sun * d).d;
		shade = std::min(shade, 9 * near / d);
		if (near < .001f) break;
		d += std::max(.02f, near);
	}
	shade = clamp(shade);
	for (int i = 1; i != 6; ++i) open += (i * .05f - droid(p + n * (i * .05f)).d) / float(1 << i);
	open = clamp(1 - 3.2f * open);
	const V half = unit(sun - ray), mirror = ray - n * (2 * dot(n, ray));
	const float face = std::max(0.f, -dot(n, ray)), day = std::max(0.f, dot(n, sun)) * shade, edge = std::pow(1 - face, 3.f);
	const float wear = cloud(p * 5.f, 5), scratch = smooth(.60f, .66f, cloud(p * 14.f, 4));
	V base{.62f, .67f, .74f};
	float gloss = 46, shine = .55f;
	if (h.part == 0) {
		base = mix({.58f, .63f, .70f}, {.40f, .45f, .52f}, wear);
		if (std::fabs(p.x) > .60f && std::fabs(p.x) < 1.02f) base = {.95f, .27f, .025f};  // painted sides
		base = mix(base, {.16f, .17f, .19f}, .55f * scratch);
	} else if (h.part == 1) base = {.075f, .085f, .105f}, gloss = 24, shine = .30f;
	else if (h.part == 2) base = {.85f, .52f, .18f}, gloss = 70, shine = .9f;
	V c = base * (V{1.25f, 1.12f, .95f} * (day * 1.5f) + V{.10f, .16f, .28f} * (open * (.75f + .35f * n.y)));
	c = c + V{1, .93f, .82f} * (shine * std::pow(std::max(0.f, dot(n, half)), gloss) * shade * 1.6f);
	c = c + V{.22f, .55f, 1} * (open * (.85f * std::pow(std::max(0.f, dot(n, back)), 1.5f) + .28f * edge));
	c = c + base * V{.35f, .55f, .85f} * (.35f * open * smooth(-.2f, .9f, mirror.y));
	if (h.part == 3) {
		// The glass: a star of light with four long points and four short ones.
		const float a = std::fabs(p.x), b = std::fabs(p.y), r = std::sqrt(p.x * p.x + p.y * p.y);
		const float ax = std::fabs(a - b) * .7071f, bx = (a + b) * .7071f;
		const float longs = std::pow(std::pow(a / .43f, .56f) + std::pow(b / .43f, .56f), 1 / .56f), shorts = std::pow(std::pow(ax / .23f, .62f) + std::pow(bx / .23f, .62f), 1 / .62f);
		const float star = std::min(longs, shorts), core = smooth(1.06f, .80f, star);
		c = V{.004f, .012f, .028f} + V{.03f, .20f, .42f} * (std::exp(-r * 4.2f) * 1.6f) + V{.02f, .10f, .20f} * (.6f * smooth(.012f, .0f, std::fabs(r - .39f)));
		c = c + mix({.10f, .62f, 1.15f}, {1.5f, 1.8f, 2.0f}, smooth(.95f, .15f, star)) * core;
		c = c + V{.9f, .95f, 1} * (.95f * std::pow(std::max(0.f, dot(n, half)), 260.f)) + V{.25f, .35f, .5f} * (.35f * std::pow(1 - face, 2.f) + .10f * smooth(.35f, .9f, mirror.y));
		eye = core;
	} else if (p.z > 0) {
		// Its light on the hole's sides.
		const float r = std::sqrt(p.x * p.x + p.y * p.y);
		c = c + V{.05f, .42f, .85f} * (.55f * smooth(.72f, .40f, r) * open);
	}
	return c;
}

// ---- the title: letters drawn with straight strokes on a grid 4 wide and 6 high
struct Stroke { float ax, ay, bx, by; };
static std::vector<Stroke> letters(const std::string& text, float gap, float& width) {
	std::vector<Stroke> out;
	float x = 0;
	for (char letter : text) {
		std::vector<std::vector<std::pair<float, float>>> lines;
		float w = 4;
		switch (letter) {
		case 'S': lines = {{{4, 6}, {1, 6}, {0, 5}, {0, 4}, {1, 3}, {3, 3}, {4, 2}, {4, 1}, {3, 0}, {0, 0}}}; break;
		case 'T': lines = {{{0, 6}, {4, 6}}, {{2, 6}, {2, 0}}}; break;
		case 'A': lines = {{{0, 0}, {0, 4}, {2, 6}, {4, 4}, {4, 0}}, {{0, 2}, {4, 2}}}; break;
		case 'R': lines = {{{0, 0}, {0, 6}, {3, 6}, {4, 5}, {4, 4}, {3, 3}, {0, 3}}, {{2, 3}, {4, 1}, {4, 0}}}; break;
		case 'D': lines = {{{0, 0}, {0, 6}, {3, 6}, {4, 5}, {4, 1}, {3, 0}, {0, 0}}}; break;
		case 'O': lines = {{{1, 0}, {0, 1}, {0, 5}, {1, 6}, {3, 6}, {4, 5}, {4, 1}, {3, 0}, {1, 0}}}; break;
		case 'I': lines = {{{0, 0}, {0, 6}}}; w = 0; break;
		case 'V': lines = {{{0, 6}, {0, 2}, {2, 0}, {4, 2}, {4, 6}}}; break;
		}
		for (const auto& line : lines)
			for (size_t i = 1; i < line.size(); ++i) out.push_back({x + line[i - 1].first, line[i - 1].second, x + line[i].first, line[i].second});
		x += w + gap;
	}
	width = x - gap;
	return out;
}
static float away(const std::vector<Stroke>& strokes, float x, float y) {
	float best = 1e9f;
	for (const auto& s : strokes) {
		const float dx = s.bx - s.ax, dy = s.by - s.ay, k = clamp(((x - s.ax) * dx + (y - s.ay) * dy) / (dx * dx + dy * dy));
		best = std::min(best, std::hypot(x - s.ax - dx * k, y - s.ay - dy * k));
	}
	return best;
}
// Centred on x, its foot at y, `high` tall; all in units of the picture's height.
static void title(V& c, float u, float v, const std::string& text, float x, float y, float high, float gap, float weight, V top, V foot) {
	float width = 0;
	const auto strokes = letters(text, gap, width);
	const float k = high / 6, gx = (u - x) / k + width / 2, gy = (v - y) / k;
	if (gx < -9 || gx > width + 9 || gy < -9 || gy > 15) return;
	const float d = away(strokes, gx, gy) - weight, edge = .10f;
	c = c * (1 - .70f * std::exp(-std::max(0.f, d) * .7f));
	c = c + V{.04f, .30f, .75f} * (.42f * std::exp(-std::max(0.f, d) * 1.1f));
	const float in = smooth(edge, -edge, d);
	V fill = mix(foot, top, smooth(0, 6, gy));
	fill = fill * (gy > 3 ? 1.f : .82f) + V{.6f, .7f, .8f} * (.7f * smooth(.24f, .0f, std::fabs(d + .12f)) * smooth(1, 6, gy));
	c = mix(c, fill, in);
}

struct Picture {
	const char* name;
	int w, h;
	float droid_x, droid_y, droid_r, turn, nod;
	float planet_x, planet_y, planet_r;
	float title_x, title_y, title_high;  // no title without a height
	float sky_x, sky_y, zoom;
};

static void draw(const Picture& p, const std::string& folder) {
	const int kSamples = p.w < 400 ? 5 : 3;
	std::vector<uint8_t> out(size_t(p.w) * p.h * 3);
	const auto row = [&](int y) {
		for (int x = 0; x != p.w; ++x) {
			V sum{0, 0, 0};
			for (int i = 0; i != kSamples * kSamples; ++i) {
				const float u = (x + (i % kSamples + .5f) / kSamples - p.w * .5f) / p.h, v = (p.h * .5f - y - (i / kSamples + .5f) / kSamples) / p.h;
				V c = sky((u + p.sky_x) * p.zoom, (v + p.sky_y) * p.zoom, p.zoom / p.h);
				if (p.planet_r > 0) planet(c, u, v, p.planet_x, p.planet_y, p.planet_r);
				const float dx = (u - p.droid_x) / p.droid_r, dy = (v - p.droid_y) / p.droid_r;
				float alpha = 0, eye = 0;
				if (std::fabs(dx) < 2.6f && std::fabs(dy) < 2.6f) {
					const V light = droid_light(dx, dy, p.turn, p.nod, alpha, eye);
					c = mix(c, light, alpha);
				}
				// The eye's glow, over everything.
				const float ex = dx - std::sin(p.turn) * .80f * -1, ey = dy + std::sin(p.nod) * .80f, er = std::sqrt(ex * ex + ey * ey);
				c = c + V{.04f, .30f, .62f} * (.50f * std::exp(-er * 3.6f)) + V{.25f, .55f, .9f} * (.30f * std::exp(-std::fabs(ey) * 42) * std::exp(-std::fabs(ex) * 1.5f));
				if (p.title_high > 0) {
					title(c, u, v, "STARDROID", p.title_x, p.title_y, p.title_high, 2.1f, .52f, {1.5f, 1.55f, 1.6f}, {.34f, .66f, 1.10f});
					title(c, u, v, "VITA", p.title_x, p.title_y - p.title_high * .72f, p.title_high * .36f, 6.5f, .50f, {1.6f, .85f, .26f}, {1.3f, .42f, .06f});
				}
				const float corner = u * u * .32f + v * v * .9f;
				c = c * (1 - .45f * clamp(corner));
				const auto film = [](float k) { k = std::max(0.f, k * .74f); return clamp((k * (2.51f * k + .03f)) / (k * (2.43f * k + .59f) + .14f)); };
				sum = sum + V{film(c.x), film(c.y), film(c.z)};
			}
			for (int k = 0; k != 3; ++k) {
				const float mean = (k == 0 ? sum.x : k == 1 ? sum.y : sum.z) / float(kSamples * kSamples);
				out[(size_t(y) * p.w + x) * 3 + k] = uint8_t(std::pow(mean, 1 / 2.2f) * 255 + .5f);
			}
		}
	};
	std::vector<std::thread> threads;
	const int count = std::max(1, int(std::thread::hardware_concurrency()) / 2);
	for (int t = 0; t != count; ++t) threads.emplace_back([&, t] { for (int y = t; y < p.h; y += count) row(y); });
	for (auto& t : threads) t.join();
	FILE* f = fopen((folder + "/" + p.name + ".ppm").c_str(), "wb");
	if (!f) throw 1;
	fprintf(f, "P6\n%d %d\n255\n", p.w, p.h);
	fwrite(out.data(), 1, out.size(), f);
	fclose(f);
}

int main(int argc, char** argv) {
	if (argc < 2) return 1;
	const Picture pictures[] = {
		// name, size; droid x y r turn nod; planet x y r; title x y high; sky x y zoom
		{"pic0", 960, 544, -.40f, -.13f, .215f, -.42f, .10f, .72f, -.46f, .62f, 0, .245f, .125f, 0, 0, 1},
		{"bg", 840, 500, -.56f, -.10f, .165f, -.50f, .10f, .70f, -.44f, .56f, 0, .275f, .120f, 0, 0, 1},
		{"startup", 280, 158, 0, -.05f, .33f, -.30f, .06f, .82f, -.62f, .62f, 0, 0, 0, .1f, .05f, .9f},
		{"icon0", 128, 128, 0, -.03f, .345f, -.24f, .06f, .36f, -.70f, .48f, 0, 0, 0, -.05f, .02f, .8f},
	};
	for (const auto& p : pictures) draw(p, argv[1]);
}
