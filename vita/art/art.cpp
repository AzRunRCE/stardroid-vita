// Draws StarDroid Vita's own pictures: a combat droid in heavy armour whose visor is a star,
// facing a swarm on a burning world, and the title. Everything is computed here: nothing is
// taken from a game or a library.
//   art OUTPUT_DIR [SCALE]   writes pic0.ppm, bg.ppm, startup.ppm and icon0.ppm (then
//                            vita/livearea.py --own); a SCALE under 1 makes quick drafts
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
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

static V cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
static V turn_y(V p, float a) { const float c = std::cos(a), s = std::sin(a); return {p.x * c - p.z * s, p.y, p.x * s + p.z * c}; }
static V turn_x(V p, float a) { const float c = std::cos(a), s = std::sin(a); return {p.x, p.y * c - p.z * s, p.y * s + p.z * c}; }
static V turn_z(V p, float a) { const float c = std::cos(a), s = std::sin(a); return {p.x * c - p.y * s, p.x * s + p.y * c, p.z}; }

// The fires on the horizon light the scene from the right, the sky from the left and behind.
static const V kFire = unit({.80f, .34f, .42f}), kCold = unit({-.80f, .42f, -.30f});
static const float kGround = -1.5f;

// ---- shapes
enum Part { kArmour, kMetal, kPaint, kVisor, kLamp, kEarth, kChitin, kEye, kCrystal, kShip };
struct Hit { float d; Part part; };
static float box(V p, V b, float r) {
	const V q{std::fabs(p.x) - b.x + r, std::fabs(p.y) - b.y + r, std::fabs(p.z) - b.z + r};
	return length({std::max(q.x, 0.f), std::max(q.y, 0.f), std::max(q.z, 0.f)}) + std::min(std::max({q.x, q.y, q.z}), 0.f) - r;
}
static float egg(V p, V r) {
	const V a{p.x / r.x, p.y / r.y, p.z / r.z}, b{a.x / r.x, a.y / r.y, a.z / r.z};
	const float k = length(a);
	return k < 1e-4f ? -r.x : k * (k - 1) / length(b);
}
static float rod(V p, V a, V b, float ra, float rb) {
	const V ab = b - a, ap = p - a;
	const float k = clamp(dot(ap, ab) / dot(ab, ab));
	return length(ap - ab * k) - (ra + (rb - ra) * k);
}
static float melt(float a, float b, float k) { const float h = clamp(.5f + .5f * (b - a) / k); return b + (a - b) * h - k * h * (1 - h); }

// The droid, its head at the origin, looking towards +z.
static Hit droid(V p) {
	const float far = length(p - V{0, -1.1f, 0}) - 2.3f;
	if (far > .6f) return {far, kArmour};
	Hit h{1e9f, kArmour};
	const auto add = [&](float d, Part part) { if (d < h.d) h = {d, part}; };
	const float s = std::fabs(p.x);
	const V m{s, p.y, p.z};
	// Helmet: a skull with cut cheeks and brow, a crest, a jaw with vents, the visor's slit.
	float skull = egg(p - V{0, .04f, -.04f}, {.48f, .55f, .56f});
	skull = std::max(skull, dot(m, unit({.80f, -.10f, .60f})) - .465f);
	skull = std::max(skull, dot(p, unit({0, .62f, .78f})) - .500f);
	float jaw = box(turn_x(p - V{0, -.36f, .17f}, -.22f), {.30f - .10f * clamp(-.3f - p.y), .19f, .31f}, .05f);
	for (float x : {.0f, .085f, .17f}) jaw = std::max(jaw, .016f - std::max(std::fabs(s - x), std::max(p.y + .30f, .35f - p.z)));
	const float middle = .015f + .27f * s, tall = .078f - .075f * s;
	const float slit = std::max({std::fabs(p.y - middle) - tall, s - .43f, .05f - p.z});
	add(std::max(melt(skull, jaw, .05f), -slit), kArmour);
	add(egg(p - V{0, .04f, -.04f}, {.405f, .47f, .485f}), slit < .03f ? kVisor : kMetal);
	add(box(p - V{0, .47f, -.10f}, {.055f, .20f, .42f}, .03f), kPaint);
	add(box(p - V{0, .33f, .30f}, {.085f, .15f, .19f}, .03f), kArmour);
	{
		const V e = m - V{.47f, -.06f, -.06f};
		add(std::max(std::hypot(e.y, e.z) - .19f, std::fabs(e.x) - .075f) - .015f, kMetal);
		add(std::max(std::hypot(e.y, e.z) - .11f, std::fabs(e.x - .06f) - .06f) - .015f, kPaint);
	}
	add(rod(p, {-.55f, .02f, -.12f}, {-.66f, .95f, -.34f}, .020f, .011f), kMetal);
	add(rod(p, {-.55f, .02f, -.12f}, {-.585f, .30f, -.19f}, .045f, .035f), kMetal);
	// Neck and collar.
	add(std::max(std::hypot(p.x, p.z + .04f) - .27f + .025f * std::fabs(std::sin(p.y * 34)), std::fabs(p.y + .62f) - .28f), kMetal);
	{
		const V c = turn_x(p - V{0, -.80f, -.02f}, -.16f);
		const float a = std::hypot(c.x, c.z) - .56f;
		add(std::hypot(std::max(std::fabs(a) - .07f, 0.f), std::max(std::fabs(c.y) - .13f, 0.f)) - .035f, kArmour);
	}
	// Chest: a hull with a keel, a painted plate, a lamp; ribs under it.
	float hull = box(p - V{0, -1.36f, -.08f}, {.86f, .52f, .46f}, .14f);
	hull = std::max(hull, dot(m - V{0, -1.36f, 0}, unit({.42f, -.22f, .88f})) - .46f);
	hull = std::max(hull, .013f - std::max(std::fabs(s - .43f), -p.z));
	hull = std::max(hull, .013f - std::max(std::fabs(p.y + 1.62f - .35f * s), -p.z));
	add(hull, kArmour);
	add(box(turn_x(p - V{0, -1.22f, .36f}, .16f), {.25f - .16f * clamp(-1.10f - p.y), .27f, .10f}, .03f), kPaint);
	add(length(p - V{0, -1.17f, .45f}) - .085f, kLamp);
	add(box(p - V{0, -2.15f, -.05f}, {.50f, .46f, .32f}, .12f) + .02f * std::fabs(std::sin(p.y * 22)), kMetal);
	add(box(p - V{0, -2.35f, .24f}, {.24f, .40f, .10f}, .04f), kArmour);
	// Hips and thighs.
	add(box(p - V{0, -2.66f, -.05f}, {.60f, .17f, .36f}, .07f), kArmour);
	add(rod(m, {.36f, -2.70f, -.05f}, {.52f, -3.4f, .02f}, .20f, .20f), kMetal);
	{
		const V c = turn_z(m - V{.50f, -3.12f, .06f}, .16f);
		add(std::max(box(c, {.30f, .34f, .34f}, .06f), dot({std::fabs(c.x), c.y, std::fabs(c.z)}, unit({.70f, .10f, .70f})) - .385f), kArmour);
	}
	// Shoulders: three plates over each other, cut at an angle.
	{
		V c = turn_z(m - V{1.24f, -1.04f, -.05f}, .36f);
		for (int i = 0; i != 3; ++i) {
			const V q = c - V{.05f * i, .13f - .24f * i, 0};
			float plate = box(q, {.47f - .035f * i, .20f, .56f - .05f * i}, .07f);
			plate = std::max(plate, dot({q.x, q.y, std::fabs(q.z)}, unit({.45f, .55f, .70f})) - .50f + .02f * i);
			add(plate, i == 1 ? kPaint : kArmour);
		}
		add(length(c - V{-.02f, -.30f, 0}) - .36f, kMetal);
		add(std::max(std::hypot(c.x - .12f, c.y - .06f) - .075f, std::fabs(c.z - .47f) - .05f), kMetal);
	}
	// Arms.
	add(rod(m, {1.34f, -1.40f, -.05f}, {1.46f, -2.05f, .05f}, .22f, .20f), kMetal);
	{
		const V c = turn_z(m - V{1.50f, -2.40f, .16f}, .10f);
		float guard = box(c, {.27f + .07f * c.y, .46f, .31f + .08f * c.y}, .05f);
		guard = std::max(guard, dot({std::fabs(c.x), c.y, std::fabs(c.z)}, unit({.70f, .22f, .68f})) - .385f);
		add(std::max(guard, .014f - std::fabs(c.y - .16f)), kArmour);
		add(box(c, {.25f, .40f, .28f}, .05f), kMetal);
		add(box(c - V{0, -.08f, .28f}, {.075f, .18f, .06f}, .02f), kPaint);
	}
	// A cannon over one shoulder, engines behind.
	{
		const V c = turn_x(p - V{.93f, -.28f, -.30f}, -.06f);
		add(box(c - V{0, 0, -.18f}, {.19f, .20f, .46f}, .05f), kArmour);
		add(box(c - V{0, .17f, -.18f}, {.10f, .07f, .30f}, .03f), kPaint);
		const float r = std::hypot(std::fabs(c.x) - .085f, c.y);
		add(std::max(r - .068f, std::fabs(c.z - .55f) - .50f), kMetal);
		add(std::max(std::max(r - .092f, .048f - r), std::fabs(c.z - 1.00f) - .09f), kMetal);
	}
	add(box(m - V{.42f, -1.02f, -.70f}, {.24f, .62f, .26f}, .08f), kMetal);
	return h;
}

// One of the swarm: six arched legs, a spiked back, jaws; its feet at y 0, towards +z.
static Hit crawler(V p) {
	const float far = length(p - V{0, .8f, 0}) - 1.9f;
	if (far > .5f) return {far, kChitin};
	const V m{std::fabs(p.x), p.y, p.z};
	float d = egg(p - V{0, .92f, .05f}, {.36f, .30f, .52f});
	d = melt(d, egg(turn_x(p - V{0, 1.10f, -.80f}, -.30f), {.47f, .42f, .74f}), .12f);
	d = melt(d, egg(p - V{0, .82f, .66f}, {.27f, .20f, .30f}), .08f);
	for (int i = 0; i != 4; ++i) {
		const float z = .20f - .42f * i;
		d = melt(d, rod(p, {0, 1.16f + .10f * i, z}, {0, 1.56f + .13f * i, z - .34f}, .085f, .008f), .05f);
		d = melt(d, rod(m, {.24f, 1.10f + .07f * i, z - .05f}, {.50f, 1.40f + .07f * i, z - .34f}, .06f, .006f), .04f);
	}
	for (int i = 0; i != 3; ++i) {
		const float z = .42f - .42f * i, reach = z * 1.7f + .1f;
		d = std::min(d, rod(m, {.26f, .90f, z}, {.92f, 1.52f - .08f * i, reach}, .085f, .060f));
		d = std::min(d, rod(m, {.92f, 1.52f - .08f * i, reach}, {1.38f, 0, reach * 1.25f}, .075f, .010f));
	}
	d = std::min(d, rod(m, {.15f, .74f, .88f}, {.34f, .66f, 1.18f}, .060f, .045f));
	d = std::min(d, rod(m, {.34f, .66f, 1.18f}, {.07f, .58f, 1.46f}, .045f, .006f));
	Hit h{d, kChitin};
	for (V e : {V{.12f, .93f, .88f}, V{.20f, .87f, .82f}}) { const float eye = length(m - e) - .040f; if (eye < h.d) h = {eye, kEye}; }
	return h;
}

static float shard(V p, float tall, float r) {
	const float a = std::fabs(p.x), side = std::max(a * .866f + std::fabs(p.z) * .5f, std::fabs(p.z)) - r;
	return std::max({side, -p.y - .4f, (p.y - tall) * .50f + side * .86f});
}
static float crystals(V p, float size) {
	p = p * (1 / size);
	const float far = length(p - V{0, .6f, 0}) - 1.6f;
	if (far > .4f) return far * size;
	float d = shard(turn_z(p, .06f), 1.35f, .20f);
	d = std::min(d, shard(turn_z(p - V{.32f, 0, .10f}, .42f), .95f, .15f));
	d = std::min(d, shard(turn_z(p - V{-.34f, 0, .06f}, -.40f), 1.05f, .16f));
	d = std::min(d, shard(turn_x(p - V{.08f, 0, .34f}, -.50f), .75f, .13f));
	d = std::min(d, shard(turn_z(turn_x(p - V{-.10f, 0, .30f}, -.35f), -.75f), .60f, .10f));
	return d * size * .9f;
}

// A warship seen from below: a long keel, a raised stern, two side hulls.
static float ship(V p) {
	const float far = length(p) - 4.2f;
	if (far > 1) return far;
	const V m{p.x, p.y, std::fabs(p.z)};
	float d = box(p, {3.2f, .32f, .50f}, .10f);
	d = std::max(d, dot(p - V{3.2f, -.3f, 0}, unit({.55f, -.83f, 0})) - .15f);
	d = std::min(d, box(p - V{-2.0f, .52f, 0}, {.85f, .34f, .38f}, .06f));
	d = std::min(d, box(p - V{-1.7f, .98f, 0}, {.34f, .20f, .22f}, .04f));
	d = std::min(d, box(m - V{-1.7f, -.10f, .95f}, {1.30f, .22f, .22f}, .08f));
	d = std::min(d, box(m - V{-1.4f, -.05f, .62f}, {.35f, .10f, .40f}, .03f));
	d = std::min(d, box(p - V{1.2f, -.42f, 0}, {.60f, .16f, .20f}, .04f));
	d = std::min(d, rod(p, {-1.9f, 1.1f, 0}, {-2.1f, 1.9f, 0}, .05f, .01f));
	return d;
}

struct Thing { V at; float turn, size; };
static const Thing kSwarm[] = {
	{{2.75f, 0, -1.9f}, .55f, .98f}, {{5.3f, 0, -5.4f}, .75f, 1.05f}, {{1.75f, 0, -6.6f}, .30f, 1.0f}, {{4.1f, 0, -9.4f}, .35f, 1.1f},
	{{8.2f, 0, -10.4f}, .6f, 1.1f}, {{-.3f, 0, -13.5f}, -.1f, 1.1f}, {{2.6f, 0, -16.5f}, .2f, 1.15f}, {{6.6f, 0, -17.0f}, .4f, 1.2f}, {{11.4f, 0, -17.0f}, .6f, 1.2f},
};
static const Thing kShards[] = {{{.25f, -.10f, -2.9f}, .3f, 1.15f}, {{5.55f, -.10f, -3.0f}, 1.1f, 1.05f}, {{-6.2f, -.10f, -5.5f}, .7f, 1.2f}};
static const Thing kFleet[] = {{{.6f, 5.5f, -30}, 2.85f, .95f}, {{18.6f, 8.4f, -48}, 2.75f, 1.0f}, {{-5.0f, 9.6f, -62}, 2.9f, 1.0f}};
static const V kDroid{-2.02f, 2.36f, -.75f};
static const float kDroidTurn = .46f;

static float ground_height(float x, float z) {
	return kGround + .55f * (noise({x * .55f, 3, z * .55f}) - .5f) + .22f * (noise({x * 1.7f, 9, z * 1.7f}) - .5f);
}
static Hit scene(V p) {
	Hit h = droid(turn_y(p - kDroid, kDroidTurn));
	const auto add = [&](Hit o) { if (o.d < h.d) h = o; };
	if (p.y < 3.6f) {
		add({(p.y - (p.y < kGround + .8f ? ground_height(p.x, p.z) : kGround + .3f)) * .8f, kEarth});
		for (const auto& t : kSwarm) {
			const Hit c = crawler(turn_y(p - t.at - V{0, kGround - .05f, 0}, t.turn) * (1 / t.size));
			add({c.d * t.size, c.part});
		}
		for (const auto& t : kShards) add({crystals(turn_y(p - t.at - V{0, kGround, 0}, t.turn), t.size), kCrystal});
	} else add({p.y - 3.2f, kEarth});
	for (const auto& t : kFleet) add({ship(turn_y(p - t.at, t.turn) * (1 / t.size)) * t.size, kShip});
	return h;
}

// The air over the plain, far away: brighter towards the fires.
static V haze(V ray) { return mix({.075f, .034f, .040f}, {1.10f, .33f, .080f}, std::exp(-std::pow((ray.x - .24f) * 2.4f, 2.f))); }

// The fleet's shots: from, to.
static const V kShots[][2] = {{{.9f, 4.9f, -30}, {2.7f, -1.5f, -27}}, {{-.6f, 4.9f, -30}, {-1.3f, -1.5f, -27}}, {{18.2f, 7.4f, -48}, {15.0f, -1.5f, -42}}};

// ---- the sky, along a ray
static V sky(V ray, bool stars) {
	const float up = ray.y, east = ray.x / std::max(.2f, -ray.z);
	const float fire = std::exp(-std::pow((east - .42f) * 1.5f, 2.f));
	V c = mix({.010f, .016f, .040f}, {.004f, .006f, .018f}, smooth(.05f, .5f, up));
	// Stars and a veil of colour, high.
	const V q{ray.x * 3, ray.y * 3, 2};
	const float bend = cloud(q, 4), veil = cloud(q + V{bend * 2, bend, 3}, 5);
	c = c + V{.05f, .10f, .26f} * (std::pow(clamp(veil * 1.7f - .45f), 2.f) * 1.5f) + V{.26f, .06f, .10f} * (std::pow(clamp(bend * 1.8f - .62f), 2.f) * .9f);
	if (stars) {
		const float cell = .021f;
		const int cx = int(std::floor(ray.x / cell)), cy = int(std::floor(ray.y / cell));
		for (int y = cy - 1; y <= cy + 1; ++y)
			for (int x = cx - 1; x <= cx + 1; ++x) {
				const float light = hash(x, y, 11);
				if (light < .72f) continue;
				const float dx = ray.x - (x + .2f + .6f * hash(x, y, 21)) * cell, dy = ray.y - (y + .2f + .6f * hash(x, y, 31)) * cell;
				c = c + mix({1, .85f, .7f}, {.7f, .85f, 1}, hash(x, y, 41)) * ((light - .71f) * 3.2f * std::exp(-(dx * dx + dy * dy) / 8e-7f) * smooth(.10f, .30f, up));
			}
	}
	// A dead giant with its ring, lit from the fires' side.
	{
		const V to = unit({.330f, .080f, -1});
		const V right = unit(cross(to, {0, 1, 0})), above = cross(right, to);
		const float r = .088f, x = dot(ray, right) / r, y = dot(ray, above) / r, d = std::hypot(x, y);
		const float tx = x * .94f + y * .34f, ty = (y * .94f - x * .34f) / .24f, ring = std::hypot(tx, ty);
		if (dot(ray, to) > 0) {
			if (d < 1) {
				const V n{x, y, std::sqrt(1 - d * d)};
				const float bands = cloud({n.x * 1.5f + 3, n.y * 7 + cloud(n * 3.f + V{5, 5, 5}, 4) * 2.5f, n.z}, 5), day = smooth(-.15f, .9f, dot(n, unit({.72f, .52f, .25f})));
				c = mix({.16f, .070f, .050f}, {.62f, .34f, .20f}, smooth(.3f, .68f, bands)) * (.95f * day) + V{.006f, .008f, .016f};
				c = c + V{.9f, .42f, .16f} * (.40f * std::pow(1 - n.z, 3.f) * day);
			} else c = c + V{.75f, .32f, .14f} * (.16f * std::exp(-(d - 1) * 13) * smooth(-.6f, .8f, (x * .8f + y * .5f) / d));
			if (ring > 1.32f && ring < 2.25f && (d > 1 || ty < 0)) {
				const float grain = .35f + .65f * noise({ring * 26, 1, 1}), k = smooth(1.32f, 1.42f, ring) * smooth(2.25f, 2.05f, ring) * grain * (ring > 1.80f && ring < 1.87f ? .15f : 1);
				c = mix(c, V{.62f, .42f, .30f} * (.34f + .30f * smooth(-1, 1.5f, tx)), .75f * k);
			}
		}
	}
	// Smoke, lit from under by the fires, and their glow.
	const float low = std::exp(-std::max(0.f, up) * 7.5f);
	const V s{east * 2.4f, up * 6.5f, 5};
	const float roll = cloud(s, 5), smoke = smooth(.36f, .70f, cloud(s + V{roll * 2.4f, roll * 1.6f, 1}, 6)) * smooth(.46f, .06f, up);
	c = c + V{1.35f, .36f, .055f} * (std::exp(-std::max(0.f, up) * 11) * (.16f + 1.55f * fire)) + V{.30f, .05f, .045f} * (low * (.25f + .55f * fire));
	c = mix(c, V{.050f, .026f, .030f} + V{.90f, .25f, .055f} * (std::exp(-std::max(0.f, up) * 9) * (.10f + .80f * fire) * roll), .82f * smoke);
	// Far mountains.
	const float peak = .012f + .085f * std::pow(cloud({east * 3.1f + 2, 1, 1}, 6), 1.4f) + .02f * std::fabs(noise({east * 17, 1, 1}) - .5f);
	for (const V& f : {V{-.10f, .9f, .05f}, V{.25f, 1.3f, .075f}, V{.52f, .8f, .045f}, V{.80f, 1.0f, .06f}}) {  // east, strength, size
		const float x = (east - f.x) / f.z, y = (up - .02f) / (f.z * 1.15f), burst = std::exp(-(x * x + y * y) * (.75f + .9f * roll));
		c = c + V{2.6f, .95f, .22f} * (f.y * burst);
	}
	if (up < peak) c = mix(V{.040f, .018f, .022f}, haze(ray), smooth(peak * 1.05f, -.045f, up));
	return c;
}

static V shots(V from, V ray, float until) {
	V c{0, 0, 0};
	for (const auto& k : kShots) {
		// The nearest points of the ray and of the shot.
		const V line = k[1] - k[0], w = from - k[0];
		const float b = dot(ray, line), e = dot(line, line), f = dot(ray, w), g = dot(line, w), den = e - b * b;
		const float along = clamp((g - b * f) / den), t = dot(k[0] + line * along - from, ray);
		if (t > until) continue;
		const float d = length(from + ray * t - k[0] - line * along);
		c = c + V{.25f, .75f, 1.6f} * (.9f * std::exp(-d * 5.5f)) + V{2.4f, 3.0f, 3.4f} * std::exp(-d * d * 420);
		const float hit = length(from + ray * dot(k[1] + V{0, .7f, 0} - from, ray) - k[1] - V{0, .7f, 0});
		c = c + V{1.8f, 1.3f, .9f} * (1.1f * std::exp(-hit * 1.5f));
	}
	return c;
}

static V light(V from, V ray) {
	float t = .5f;
	Hit h{};
	int step = 0;
	for (; step != 260 && t < 62; ++step) {
		h = scene(from + ray * t);
		if (h.d < .0007f * t) break;
		t += h.d * .72f;
	}
	if (t >= 62 || step == 260) return sky(ray, true) + shots(from, ray, 1e9f);
	const V p = from + ray * t;
	const float s = .0006f * t;
	V n = unit({scene(p + V{s, 0, 0}).d - scene(p - V{s, 0, 0}).d, scene(p + V{0, s, 0}).d - scene(p - V{0, s, 0}).d, scene(p + V{0, 0, s}).d - scene(p - V{0, 0, s}).d});
	const V q = turn_y(p - kDroid, kDroidTurn);
	if (h.part == kEarth) n = unit(n + V{cloud(p * 5.f, 4) - .47f, 0, cloud(p * 5.f + V{9, 9, 9}, 4) - .47f} * 1.1f);
	const auto shadow = [&](V to) {
		float k = 1;
		for (float d = .04f; d < 7; ) {
			const float near = scene(p + n * .012f + to * d).d;
			k = std::min(k, 10 * near / d);
			if (near < .001f) return 0.f;
			d += std::max(.03f, near);
		}
		return clamp(k);
	};
	float open = 0;
	for (int i = 1; i != 6; ++i) open += (i * .055f - scene(p + n * (i * .055f)).d) / float(1 << i);
	open = clamp(1 - 3.0f * open);
	const float face = std::max(0.f, -dot(n, ray)), edge = std::pow(1 - face, 3.2f);
	const float fire = h.part == kShip ? std::max(0.f, dot(n, kFire)) : std::max(0.f, dot(n, kFire)) * shadow(kFire), cold = std::max(0.f, dot(n, kCold));
	const V mirror = ray - n * (2 * dot(n, ray)), half = unit(kFire - ray), half_cold = unit(kCold - ray);
	const float wear = cloud(q * 4.f + V{20, 20, 20}, 5), chips = smooth(.645f, .675f, cloud(q * 15.f + V{30, 30, 30}, 5));
	V base{.2f, .2f, .2f}, glow{0, 0, 0};
	float gloss = 30, shine = .4f;
	switch (h.part) {
	case kArmour: base = mix({.135f, .215f, .345f}, {.075f, .120f, .205f}, smooth(.3f, .65f, wear)); base = mix(base, {.30f, .31f, .33f}, .55f * chips); gloss = 38, shine = .75f; break;
	case kMetal: base = {.050f, .054f, .062f}; gloss = 26, shine = .55f; break;
	case kPaint: base = mix({.74f, .235f, .030f}, {.46f, .13f, .020f}, smooth(.35f, .65f, wear)); base = mix(base, {.17f, .17f, .18f}, .85f * chips); gloss = 34, shine = .45f; break;
	case kVisor: {
		const float k = std::exp(-std::fabs(q.x) * 4.5f);
		base = {.01f, .02f, .03f}; glow = V{.10f, .75f, 1.35f} * (1.0f + 1.4f * k) + V{1.2f, 1.2f, 1.1f} * (k * k); break;
	}
	case kLamp: base = {.02f, .05f, .08f}; glow = V{.20f, .95f, 1.6f} * (.8f + 1.2f * face * face); break;
	case kEarth: base = mix({.115f, .070f, .060f}, {.045f, .030f, .032f}, smooth(.35f, .62f, cloud(p * 1.3f + V{40, 40, 40}, 5))); gloss = 12, shine = .10f; break;
	case kChitin: base = mix({.105f, .040f, .055f}, {.035f, .016f, .028f}, smooth(.35f, .62f, cloud(p * 6.f + V{50, 50, 50}, 4))); gloss = 44, shine = .95f; break;
	case kEye: base = {.1f, .02f, .0f}; glow = {3.0f, .75f, .10f}; break;
	case kCrystal: base = {.05f, .22f, .42f}; glow = V{.035f, .26f, .62f} * (.40f + 1.5f * edge) + V{.10f, .42f, .80f} * (.35f * smooth(.45f, .7f, cloud(p * 5.f + V{60, 60, 60}, 4))); gloss = 90, shine = 1.8f; break;
	case kShip: base = {.10f, .10f, .115f}; base = base * (.6f + .8f * hash(int(std::floor(p.x * 3)), int(std::floor(p.y * 5)), 3)); gloss = 20, shine = .2f;
		if (hash(int(std::floor(p.x * 11)), int(std::floor(p.y * 13)), 7) > .955f) glow = {1.6f, 1.1f, .55f};
		break;
	}
	V c = base * (V{1.60f, .80f, .38f} * (fire * 2.9f) + V{.20f, .45f, 1.0f} * (cold * 3.0f * open) + V{.090f, .125f, .215f} * (open * (1.5f + .8f * n.y)) + V{.30f, .10f, .05f} * (open * .40f * clamp(.4f - n.y)));
	c = c + V{1.5f, .80f, .40f} * (shine * std::pow(std::max(0.f, dot(n, half)), gloss) * (fire > 0) * 1.3f);
	c = c + V{.45f, .75f, 1.3f} * (shine * std::pow(std::max(0.f, dot(n, half_cold)), gloss * .5f) * open * .9f);
	c = c + (V{1.0f, .38f, .12f} * smooth(.0f, .9f, mirror.x) + V{.16f, .32f, .72f} * smooth(.0f, .9f, -mirror.x)) * (edge * open * shine * .95f);
	// The crystals' and the visor's light on what is near them.
	for (const auto& k : kShards) { const V to = k.at + V{0, kGround + .5f, 0} - p; const float d = length(to); c = c + (base + V{.02f, .02f, .02f}) * V{.12f, .75f, 1.7f} * (1.4f * open * std::max(0.f, dot(n, to * (1 / d)) + .25f) / (1 + 5 * d * d)); }
	c = c + glow;
	// Smoke in the air, brighter towards the fires.
	const float fog = 1 - std::exp(-std::max(0.f, t - 7) * (h.part == kShip ? .017f : .050f));
	const V air = h.part == kShip ? sky(ray, false) : haze(ray);
	return mix(c, air, fog) + shots(from, ray, t);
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
	V from, to;
	float zoom;
	float title_x, title_y, title_high;  // in heights of the picture; no title without a height
	float flare;
};

static void draw(const Picture& p, const std::string& folder, float scale) {
	const int w = int(p.w * scale), h = int(p.h * scale), samples = scale < 1 ? 1 : p.w < 400 ? 5 : 3;
	const V ahead = unit(p.to - p.from), right = unit(cross(ahead, {0, 1, 0})), above = cross(right, ahead);
	const auto place = [&](V at) { const V d = at - p.from; const float z = dot(d, ahead); return V{dot(d, right) / z * p.zoom, dot(d, above) / z * p.zoom, z}; };
	const V visor = place(kDroid + turn_y({0, .02f, .52f}, -kDroidTurn)), lamp = place(kDroid + turn_y({0, -1.17f, .52f}, -kDroidTurn));
	std::vector<uint8_t> out(size_t(w) * h * 3);
	const auto row = [&](int y) {
		for (int x = 0; x != w; ++x) {
			V sum{0, 0, 0};
			for (int i = 0; i != samples * samples; ++i) {
				const float u = (x + (i % samples + .5f) / samples - w * .5f) / h, v = (h * .5f - y - (i / samples + .5f) / samples) / h;
				V c = light(p.from, unit(ahead * p.zoom + right * u + above * v));
				// Glow of the lamp and of the visor: a star with long arms.
				const float k = p.zoom / visor.z, ex = (u - visor.x) / k, ey = (v - visor.y) / k, er = std::hypot(ex, ey);
				c = c + V{.05f, .34f, .70f} * (.62f * std::exp(-er * 3.4f)) * p.flare;
				c = c + V{.35f, .75f, 1.15f} * ((1.15f * std::exp(-std::fabs(ey) * 46) * std::exp(-std::fabs(ex) * 2.3f) + .95f * std::exp(-std::fabs(ex) * 46) * std::exp(-std::fabs(ey) * 3.3f)) * p.flare);
				const float lr = std::hypot((u - lamp.x) / k, (v - lamp.y) / k);
				c = c + V{.05f, .34f, .70f} * (.30f * std::exp(-lr * 5.f));
				// Embers in the air.
				for (int layer = 0; layer != 2; ++layer) {
					const float cell = layer ? .13f : .075f;
					const int cx = int(std::floor(u / cell)), cy = int(std::floor(v / cell));
					if (hash(cx, cy, 71 + layer) > .62f) {
						const float dx = u - (cx + .25f + .5f * hash(cx, cy, 81 + layer)) * cell, dy = v - (cy + .25f + .5f * hash(cx, cy, 91 + layer)) * cell, a = dx * .8f + dy * .6f, b = dy * .8f - dx * .6f;
						c = c + V{1.7f, .58f, .12f} * (.75f * std::exp(-(a * a / (layer ? 1.7e-5f : 5e-6f) + b * b / (layer ? 3.2e-6f : 1.4e-6f))) * smooth(.45f, -.2f, v));
					}
				}
				if (p.title_high > 0) {
					title(c, u, v, "STARDROID", p.title_x, p.title_y, p.title_high, 2.1f, .56f, {3.0f, 3.2f, 3.5f}, {.50f, .72f, 1.05f});
					title(c, u, v, "VITA", p.title_x, p.title_y - p.title_high * .72f, p.title_high * .36f, 6.5f, .52f, {3.4f, 1.6f, .40f}, {2.6f, .75f, .10f});
				}
				c = c * (1 - .50f * clamp(u * u * .30f + v * v * .9f));
				const auto film = [](float e) { e = std::max(0.f, e * .50f); return clamp((e * (2.51f * e + .03f)) / (e * (2.43f * e + .59f) + .14f)); };
				sum = sum + V{film(c.x), film(c.y), film(c.z)};
			}
			for (int k = 0; k != 3; ++k) {
				const float mean = (k == 0 ? sum.x : k == 1 ? sum.y : sum.z) / float(samples * samples);
				out[(size_t(y) * w + x) * 3 + k] = uint8_t(std::pow(mean, 1 / 2.2f) * 255 + .5f);
			}
		}
	};
	std::vector<std::thread> threads;
	const int count = std::max(1, int(std::thread::hardware_concurrency()) / 2);
	for (int t = 0; t != count; ++t) threads.emplace_back([&, t] { for (int y = t; y < h; y += count) row(y); });
	for (auto& t : threads) t.join();
	FILE* f = fopen((folder + "/" + p.name + ".ppm").c_str(), "wb");
	if (!f) throw 1;
	fprintf(f, "P6\n%d %d\n255\n", w, h);
	fwrite(out.data(), 1, out.size(), f);
	fclose(f);
}

int main(int argc, char** argv) {
	if (argc < 2) return 1;
	const float scale = argc > 2 ? float(std::atof(argv[2])) : 1;
	const Picture pictures[] = {
		{"pic0", 960, 544, {0, 1.55f, 6.3f}, {0, 1.62f, 0}, 1.5f, .30f, .285f, .112f, 1},
		{"bg", 840, 500, {0, 1.55f, 6.5f}, {0, 1.66f, 0}, 1.5f, .28f, .300f, .106f, 1},
		{"startup", 280, 158, {-.55f, 1.75f, 5.4f}, {-.75f, 1.70f, 0}, 1.55f, 0, 0, 0, .9f},
		{"icon0", 128, 128, {-1.25f, 2.15f, 4.2f}, {-2.03f, 2.33f, -.75f}, 2.75f, 0, 0, 0, .75f},
	};
	for (const auto& p : pictures) draw(p, argv[1], p.w < 400 ? 1 : scale);
}
