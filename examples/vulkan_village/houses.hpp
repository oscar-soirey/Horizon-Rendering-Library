// HRL example "Village": the houses. Walls have real openings (windows and doors
// sit 20 cm deep in them), shutters have slats, roofs have gutters.
#ifndef HRL_VILLAGE_HOUSES_HPP
#define HRL_VILLAGE_HOUSES_HPP

#include "terrain.hpp"

namespace village
{
// Scanned objects to place, by kind (main.cpp).
enum PropKind { PR_POT, PR_PLANTER, PR_FLOWERS, PR_TABLE, PR_LAMP, PR_BARREL, PR_CRATE, PR_COUNT };
struct Prop { V3 at; float yaw, scale; };
struct World
{
	MeshSet blocks[8];                 // the village, by angle around the cove: each one can be culled
	std::vector<Prop> props[PR_COUNT];
	size_t houses = 0;
	void Add(PropKind kind, const Frame& f, V3 local, float yaw = 0.f, float scale = 1.f) { props[kind].push_back({f.Point(local), f.Yaw() + yaw, scale}); }
};

struct Opening { float x0, y0, x1, y1; };

template <size_t N> int Pick(Rng& r, const int (&a)[N]) { return a[r.I((int)N)]; }

// Wall in the plane z = 0 with holes, and the sides of the holes.
inline void Wall(Builder& b, float x0, float y0, float x1, float y1, const std::vector<Opening>& holes, float reveal, int surface, int paint)
{
	std::vector<float> xs = {x0, x1}, ys = {y0, y1};
	for (const Opening& o : holes)
	{
		xs.insert(xs.end(), {o.x0, o.x1});
		ys.insert(ys.end(), {o.y0, o.y1});
	}
	auto tidy = [](std::vector<float>& v)
	{
		std::sort(v.begin(), v.end());
		v.erase(std::unique(v.begin(), v.end(), [](float a, float c) { return c - a < 1e-3f; }), v.end());
	};
	tidy(xs);
	tidy(ys);
	for (size_t j = 0; j + 1 < ys.size(); ++j)
		for (size_t i = 0; i + 1 < xs.size(); ++i)
		{
			const float cx = (xs[i] + xs[i + 1]) * 0.5f, cy = (ys[j] + ys[j + 1]) * 0.5f;
			bool open = false;
			for (const Opening& o : holes) open |= cx > o.x0 && cx < o.x1 && cy > o.y0 && cy < o.y1;
			if (!open) b.Quad({xs[i], ys[j], 0.f}, {xs[i + 1], ys[j], 0.f}, {xs[i + 1], ys[j + 1], 0.f}, {xs[i], ys[j + 1], 0.f}, {0, 0, 1}, surface, paint);
		}
	for (const Opening& o : holes)
	{
		const float d = -reveal;
		b.Quad({o.x0, o.y0, 0.f}, {o.x0, o.y0, d}, {o.x0, o.y1, d}, {o.x0, o.y1, 0.f}, {1, 0, 0}, surface, paint);
		b.Quad({o.x1, o.y0, 0.f}, {o.x1, o.y0, d}, {o.x1, o.y1, d}, {o.x1, o.y1, 0.f}, {-1, 0, 0}, surface, paint);
		b.Quad({o.x0, o.y1, 0.f}, {o.x0, o.y1, d}, {o.x1, o.y1, d}, {o.x1, o.y1, 0.f}, {0, -1, 0}, surface, paint);
		b.Quad({o.x0, o.y0, 0.f}, {o.x0, o.y0, d}, {o.x1, o.y0, d}, {o.x1, o.y0, 0.f}, {0, 1, 0}, surface, paint);
	}
}

// Leaf of a louvred shutter: a frame and inclined slats, in the plane z.
inline void Shutter(Builder& b, float x0, float x1, float y0, float y1, float z, int paint)
{
	const float w = 0.055f, t = 0.04f, middle = (y0 + y1) * 0.5f;
	b.Box({x0, y0, z}, {x0 + w, y1, z + t}, S_PAINT, paint, F_OPEN, true);
	b.Box({x1 - w, y0, z}, {x1, y1, z + t}, S_PAINT, paint, F_OPEN, true);
	for (float y : {y0, middle - w * 0.5f, y1 - w}) b.Box({x0 + w, y, z}, {x1 - w, y + w, z + t}, S_PAINT, paint, F_FRONT | F_TOP | F_BOTTOM);
	b.Quad({x0 + w, y0, z + 0.002f}, {x1 - w, y0, z + 0.002f}, {x1 - w, y1, z + 0.002f}, {x0 + w, y1, z + 0.002f}, {0, 0, 1}, S_PAINT, P_DARK_GREEN);
	for (float y = y0 + w; y < y1 - w - 0.02f; y += 0.062f)
	{
		if (y > middle - w * 1.2f && y < middle + w * 0.6f) continue;
		b.Quad({x0 + w, y, z + 0.034f}, {x1 - w, y, z + 0.034f}, {x1 - w, y + 0.05f, z + 0.006f}, {x0 + w, y + 0.05f, z + 0.006f}, {0, 0.4f, 1}, S_PAINT, paint);
	}
}

// Window in the opening `o`: casement with small panes, sill, shutters on the wall.
inline void Window(Builder& b, World& world, Rng& r, const Opening& o, int shutter, bool shutters, bool flowers)
{
	const float z = -0.17f, t = 0.05f, mx = (o.x0 + o.x1) * 0.5f;
	b.Quad({o.x0, o.y0, z}, {o.x1, o.y0, z}, {o.x1, o.y1, z}, {o.x0, o.y1, z}, {0, 0, 1}, S_GLASS, r.P(0.42f) ? P_CURTAIN : P_ROOM);
	const int frame = r.P(0.75f) ? P_CLOTH_WHITE : P_BROWN;
	b.Box({o.x0, o.y0, z}, {o.x0 + t, o.y1, z + 0.045f}, S_PAINT, frame, F_FRONT | F_RIGHT, true);
	b.Box({o.x1 - t, o.y0, z}, {o.x1, o.y1, z + 0.045f}, S_PAINT, frame, F_FRONT | F_LEFT, true);
	b.Box({mx - t * 0.7f, o.y0, z}, {mx + t * 0.7f, o.y1, z + 0.05f}, S_PAINT, frame, F_FRONT | F_LEFT | F_RIGHT, true);
	b.Box({o.x0, o.y1 - t, z}, {o.x1, o.y1, z + 0.045f}, S_PAINT, frame, F_FRONT | F_BOTTOM);
	b.Box({o.x0, o.y0, z}, {o.x1, o.y0 + t * 1.3f, z + 0.045f}, S_PAINT, frame, F_FRONT | F_TOP);
	const int panes = o.y1 - o.y0 > 1.8f ? 4 : 3;
	for (int k = 1; k < panes; ++k)
	{
		const float y = o.y0 + (o.y1 - o.y0) * (float)k / (float)panes;
		b.Box({o.x0, y - 0.012f, z}, {o.x1, y + 0.012f, z + 0.03f}, S_PAINT, frame, F_FRONT | F_TOP | F_BOTTOM);
	}
	b.Box({o.x0 - 0.12f, o.y0 - 0.07f, -0.17f}, {o.x1 + 0.12f, o.y0, 0.09f}, S_TRIM, P_NONE, F_ALL & ~F_BACK);
	if (shutters)
	{
		const float w = (o.x1 - o.x0) * 0.5f;
		const float state = r.F();
		if (state < 0.12f) // closed
		{
			Shutter(b, o.x0, mx - 0.005f, o.y0, o.y1, -0.05f, shutter);
			Shutter(b, mx + 0.005f, o.x1, o.y0, o.y1, -0.05f, shutter);
		}
		else
		{
			if (state < 0.2f) Shutter(b, o.x0, mx - 0.005f, o.y0, o.y1, -0.05f, shutter);
			else Shutter(b, o.x0 - w - 0.02f, o.x0 - 0.02f, o.y0, o.y1, 0.02f, shutter);
			Shutter(b, o.x1 + 0.02f, o.x1 + w + 0.02f, o.y0, o.y1, 0.02f, shutter);
		}
	}
	if (flowers)
	{
		world.Add(PR_PLANTER, b.f, {mx, o.y0, 0.05f}, 0.f, 0.55f);
		for (float dx : {-0.16f, 0.f, 0.16f}) world.Add(PR_FLOWERS, b.f, {mx + dx, o.y0 + 0.16f, 0.07f}, r.R(0.f, 360.f), r.R(1.3f, 1.9f));
	}
}

// Washing between two points in front of a wall: sheets that hang from a line.
inline void Laundry(Builder& b, Rng& r, float xa, float xb, float y)
{
	const float z = 0.42f;
	auto sag = [&](float x) { const float t = (x - xa) / (xb - xa); return y - 0.06f * 4.f * t * (1.f - t); };
	for (int k = 0; k < 6; ++k)
	{
		const float a = Mix(xa, xb, (float)k / 6.f), c = Mix(xa, xb, (float)(k + 1) / 6.f);
		b.Bar({a, sag(a), z}, {c, sag(c), z}, 0.004f, 4, S_IRON);
	}
	for (float x : {xa, xb}) b.Bar({x, y, 0.f}, {x, y, z}, 0.008f, 5, S_IRON);
	const int cloths[] = {P_CLOTH_WHITE, P_CLOTH_WHITE, P_CLOTH_WHITE, P_CLOTH_BLUE, P_CLOTH_SAND, P_CLOTH_WHITE};
	for (float x = xa + 0.08f; x < xb - 0.3f;)
	{
		const float w = std::min(r.R(0.28f, 0.75f), xb - 0.05f - x), h = r.R(0.45f, 0.95f), phase = r.R(0.f, 6.f);
		const int cloth = Pick(r, cloths);
		const int n = 5;
		for (int i = 0; i < n; ++i)
		{
			const float x0 = x + w * (float)i / n, x1 = x + w * (float)(i + 1) / n;
			auto fold = [&](float px) { return 0.03f * std::sin(px * 17.f + phase); };
			b.Quad({x0, sag(x0) - h, z + fold(x0)}, {x1, sag(x1) - h, z + fold(x1)}, {x1, sag(x1), z}, {x0, sag(x0), z}, {0, 0, 1}, S_CLOTH, cloth);
		}
		x += w + r.R(0.04f, 0.2f);
	}
}

inline void Balcony(Builder& b, World& world, Rng& r, float x, float y, float half)
{
	const float depth = 0.85f;
	b.Box({x - half, y - 0.13f, 0.f}, {x + half, y, depth}, S_TRIM, P_NONE, F_ALL & ~F_BACK);
	for (float s : {-0.75f, 0.75f}) b.Box({x + s * half - 0.06f, y - 0.42f, 0.f}, {x + s * half + 0.06f, y - 0.13f, depth * 0.55f}, S_TRIM, P_NONE, F_ALL & ~F_BACK);
	const float top = y + 0.98f, z = depth - 0.04f;
	b.Bar({x - half + 0.04f, top, z}, {x + half - 0.04f, top, z}, 0.018f, 6, S_IRON);
	b.Bar({x - half + 0.04f, y + 0.08f, z}, {x + half - 0.04f, y + 0.08f, z}, 0.01f, 5, S_IRON);
	for (float s : {-1.f, 1.f}) b.Bar({x + s * (half - 0.04f), top, 0.f}, {x + s * (half - 0.04f), top, z}, 0.018f, 6, S_IRON);
	for (float bx = x - half + 0.04f; bx < x + half; bx += 0.11f) b.Bar({bx, y, z}, {bx, top, z}, 0.007f, 4, S_IRON);
	for (float s : {-1.f, 1.f})
		for (float bz = 0.1f; bz < z - 0.05f; bz += 0.11f) b.Bar({x + s * (half - 0.04f), y, bz}, {x + s * (half - 0.04f), top, bz}, 0.007f, 4, S_IRON);
	if (r.P(0.7f)) world.Add(PR_POT, b.f, {x - half + 0.25f, y, 0.5f}, r.R(0.f, 360.f), r.R(0.6f, 0.85f));
	if (r.P(0.4f)) world.Add(PR_POT, b.f, {x + half - 0.25f, y, 0.45f}, r.R(0.f, 360.f), r.R(0.5f, 0.75f));
}

struct HouseParams { float width, depth, height; };

inline void BuildHouse(World& world, MeshSet& set, const Frame& frame, const HouseParams& hp, uint32_t seed)
{
	const int facades[] = {P_OCHRE, P_GOLD, P_STRAW, P_ORANGE, P_TERRACOTTA, P_RED, P_SALMON, P_PINK, P_PEACH, P_CREAM, P_WHITE, P_OCHRE, P_SALMON, P_PEACH,
		P_STRAW, P_CREAM, P_SAGE};
	const int shutterPaints[] = {P_GREEN, P_GREEN, P_DARK_GREEN, P_DARK_GREEN, P_TEAL, P_BROWN, P_BLUE_GREY};
	const int roofs[] = {P_TILE, P_TILE, P_TILE_OLD, P_TILE_OLD, P_TILE_PALE};
	Rng r(seed);
	Builder b{set, frame};
	const float W = hp.width, D = hp.depth, H = hp.height, hw = W * 0.5f;
	const int wall = Pick(r, facades), trim = r.P(0.6f) ? P_WHITE : (r.P(0.5f) ? P_CREAM : wall);
	const int shutter = Pick(r, shutterPaints), roof = Pick(r, roofs);

	// ---- Openings of the facade ----
	const int columns = std::max(1, (int)((W - 0.4f) / 1.95f));
	const float step = W / (float)columns, winHalf = std::min(0.45f, step * 0.21f);
	std::vector<float> xs;
	for (int c = 0; c < columns; ++c) xs.push_back(-hw + step * ((float)c + 0.5f));
	const int doorCol = r.I(columns), shopCol = columns >= 2 && r.P(0.35f) ? (doorCol + 1) % columns : -1;
	const int balconyCol = columns >= 2 && r.P(0.3f) ? r.I(columns) : -1;
	const float doorHalf = std::min(0.55f, step * 0.32f), shopHalf = std::min(1.15f, step * 0.42f);
	std::vector<Opening> holes, windows, grilles;
	Opening door{}, shop{}, french{};
	for (int c = 0; c < columns; ++c)
	{
		const float x = xs[(size_t)c];
		if (c == doorCol) holes.push_back(door = {x - doorHalf, 0.f, x + doorHalf, 2.45f});
		else if (c == shopCol) holes.push_back(shop = {x - shopHalf, 0.35f, x + shopHalf, 2.45f});
		else { grilles.push_back({x - winHalf * 0.8f, 1.05f, x + winHalf * 0.8f, 2.15f}); holes.push_back(grilles.back()); }
	}
	int floors = 0;
	for (float y = 3.3f; y + 2.6f <= H - 0.3f; y += 2.9f, ++floors)
		for (int c = 0; c < columns; ++c)
		{
			const float x = xs[(size_t)c];
			if (floors == 0 && c == balconyCol) { holes.push_back(french = {x - winHalf - 0.05f, y + 0.02f, x + winHalf + 0.05f, y + 2.2f}); continue; }
			windows.push_back({x - winHalf, y + 0.75f, x + winHalf, y + 2.15f});
			holes.push_back(windows.back());
		}

	// ---- Walls, buried a few metres (the ground slopes behind the house) ----
	const float soil = -7.f;
	Wall(b, -hw, 0.f, hw, H, holes, 0.2f, S_PLASTER, wall);
	b.Box({-hw, soil, -D}, {hw, 0.f, 0.f}, S_STONE, P_NONE, F_FRONT | F_BACK | F_LEFT | F_RIGHT);
	b.Box({-hw, 0.f, -D}, {hw, H, 0.f}, S_PLASTER, wall, F_BACK | F_LEFT | F_RIGHT);
	if (r.P(0.5f)) // stone base, cut at the door
	{
		const float top = r.R(0.45f, 0.95f);
		std::vector<float> cuts = {-hw - 0.03f, door.x0 - 0.17f, door.x1 + 0.17f, hw + 0.03f};
		for (int k = 0; k < 4; k += 2)
			if (cuts[(size_t)k + 1] > cuts[(size_t)k]) b.Box({cuts[(size_t)k], -0.5f, -0.02f}, {cuts[(size_t)k + 1], std::min(top, 0.95f) * (shopCol >= 0 ? 0.35f : 1.f), 0.04f}, S_STONE);
	}
	if (r.P(0.55f)) b.Box({-hw - 0.02f, 3.08f, -0.05f}, {hw + 0.02f, 3.22f, 0.07f}, S_TRIM, trim, F_ALL & ~F_BACK);
	if (r.P(0.35f)) // corner stones, alternately long and short
		for (int k = 0; k * 0.36f < H - 0.7f; ++k)
		{
			const float w = k % 2 ? 0.26f : 0.42f, y = (float)k * 0.36f;
			b.Box({-hw - 0.015f, y, -0.3f}, {-hw + w, y + 0.34f, 0.025f}, S_TRIM, trim);
			b.Box({hw - w, y, -0.3f}, {hw + 0.015f, y + 0.34f, 0.025f}, S_TRIM, trim);
		}

	// ---- Roof ----
	const float o = 0.38f, k = r.R(0.36f, 0.48f), th = 0.11f;
	const int roofType = r.F() < 0.1f ? 2 : (r.P(0.55f) ? 0 : 1);
	b.Box({-hw - 0.08f, H - 0.26f, -D - 0.08f}, {hw + 0.08f, H - 0.12f, 0.08f}, S_TRIM, trim, F_ALL);
	b.Box({-hw - 0.15f, H - 0.12f, -D - 0.15f}, {hw + 0.15f, H, 0.15f}, S_TRIM, trim, F_ALL);
	float ridgeTop = H;
	auto ridge = [&](V3 from, V3 to) // round tiles over the ridge
	{
		const float length = Length(to - from);
		const int n = std::max(1, (int)(length / 0.4f));
		for (int i = 0; i < n; ++i)
		{
			const V3 a = from + (to - from) * ((float)i / (float)n), c = from + (to - from) * ((float)(i + 1) / (float)n);
			b.Bar(a + V3{0.f, 0.012f * (float)(i % 2), 0.f}, c, 0.11f, 8, S_ROOF, roof);
		}
	};
	// The last tile of each row, seen from below along the eaves.
	auto eaves = [&](V3 from, V3 to, V3 up)
	{
		const float length = Length(to - from);
		const int n = (int)(length / 0.21f);
		for (int i = 0; i <= n; ++i)
		{
			const V3 a = from + (to - from) * ((float)i / (float)n);
			b.Bar(a - up * 0.05f, a + up * 0.32f, 0.075f, 6, S_ROOF, roof);
		}
	};
	auto gutter = [&](float x0, float x1, float z) { b.Bar({x0, H - 0.06f, z}, {x1, H - 0.06f, z}, 0.06f, 7, S_IRON); };
	if (roofType == 0) // ridge along the facade
	{
		const float R = H + (D * 0.5f + o) * k;
		ridgeTop = R;
		b.Slab({-hw - o, H, o}, {hw + o, H, o}, {hw + o, R, -D * 0.5f}, {-hw - o, R, -D * 0.5f}, th, S_ROOF, roof, S_WOOD, P_NONE);
		b.Slab({-hw - o, H, -D - o}, {hw + o, H, -D - o}, {hw + o, R, -D * 0.5f}, {-hw - o, R, -D * 0.5f}, th, S_ROOF, roof, S_WOOD, P_NONE);
		eaves({-hw - o, H, o}, {hw + o, H, o}, Normalize({0.f, k, -1.f}));
		for (float s : {-1.f, 1.f})
		{
			const V3 gable[5] = {{s * hw, H - 0.01f, 0.f}, {s * hw, H + o * k - th, 0.f}, {s * hw, R - th, -D * 0.5f}, {s * hw, H + o * k - th, -D}, {s * hw, H - 0.01f, -D}};
			b.Poly(gable, 5, {s, 0.f, 0.f}, S_PLASTER, wall);
		}
		ridge({-hw - o, R, -D * 0.5f}, {hw + o, R, -D * 0.5f});
		gutter(-hw - o, hw + o, o + 0.08f);
		const float px = r.P(0.5f) ? hw - 0.1f : -hw + 0.1f;
		b.Bar({px, H - 0.1f, o + 0.06f}, {px, H - 0.45f, 0.07f}, 0.04f, 6, S_IRON);
		b.Bar({px, 0.f, 0.07f}, {px, H - 0.45f, 0.07f}, 0.04f, 6, S_IRON);
	}
	else if (roofType == 1) // gable towards the sea
	{
		const float R = H + (hw + o) * k;
		ridgeTop = R;
		b.Slab({-hw - o, H, o}, {-hw - o, H, -D - o}, {0.f, R, -D - o}, {0.f, R, o}, th, S_ROOF, roof, S_WOOD, P_NONE);
		b.Slab({hw + o, H, o}, {hw + o, H, -D - o}, {0.f, R, -D - o}, {0.f, R, o}, th, S_ROOF, roof, S_WOOD, P_NONE);
		for (float s : {-1.f, 1.f}) eaves({s * (hw + o), H, o}, {s * (hw + o), H, -D - o}, Normalize({-s, k, 0.f}));
		for (float zz : {0.f, -D})
		{
			const V3 gable[5] = {{-hw, H - 0.01f, zz}, {-hw, H + o * k - th, zz}, {0.f, R - th, zz}, {hw, H + o * k - th, zz}, {hw, H - 0.01f, zz}};
			b.Poly(gable, 5, {0.f, 0.f, zz == 0.f ? 1.f : -1.f}, S_PLASTER, wall);
		}
		ridge({0.f, R, o}, {0.f, R, -D - o});
	}
	else // terrace
	{
		b.Box({-hw, H - 0.1f, -D}, {hw, H + 0.04f, 0.f}, S_PAVING, P_NONE, F_TOP);
		b.Box({-hw, H, -0.25f}, {hw, H + 0.95f, 0.f}, S_PLASTER, wall);
		b.Box({-hw, H, -D}, {-hw + 0.25f, H + 0.95f, -0.25f}, S_PLASTER, wall);
		b.Box({hw - 0.25f, H, -D}, {hw, H + 0.95f, -0.25f}, S_PLASTER, wall);
		for (float x : {-hw + 0.125f, hw - 0.125f}) b.Box({x - 0.17f, H + 0.95f, -D}, {x + 0.17f, H + 1.02f, -0.29f}, S_TRIM, P_NONE, F_ALL);
		b.Box({-hw - 0.045f, H + 0.95f, -0.29f}, {hw + 0.045f, H + 1.02f, 0.045f}, S_TRIM, P_NONE, F_ALL);
		for (int i = 0; i < 4; ++i) world.Add(PR_POT, frame, {r.R(-hw + 0.6f, hw - 0.6f), H + 0.04f, r.R(-D + 0.6f, -0.6f)}, r.R(0.f, 360.f), r.R(0.8f, 1.2f));
		ridgeTop = H + 1.f;
	}
	if (roofType != 2 && r.P(0.6f))
	{
		const float cx = roofType == 1 ? r.R(-hw, hw) * 0.4f : r.R(-hw + 0.6f, hw - 0.6f), cz = roofType == 0 ? -D * 0.5f - 0.6f : r.R(-D + 0.8f, -1.f);
		b.Box({cx - 0.28f, ridgeTop - 1.4f, cz - 0.28f}, {cx + 0.28f, ridgeTop + 0.6f, cz + 0.28f}, S_PLASTER, wall);
		b.Box({cx - 0.34f, ridgeTop + 0.6f, cz - 0.34f}, {cx + 0.34f, ridgeTop + 0.67f, cz + 0.34f}, S_TRIM, P_NONE, F_ALL);
		for (float s : {-0.13f, 0.13f}) b.Lathe({cx + s, ridgeTop + 0.67f, cz}, {{0.1f, 0.f}, {0.075f, 0.32f}, {0.09f, 0.34f}, {0.09f, 0.38f}, {0.f, 0.38f}}, 10, S_ROOF, roof);
	}
	if (r.P(0.3f)) // aerial
	{
		const V3 a{r.R(-hw + 0.5f, hw - 0.5f) * 0.4f, ridgeTop - 0.4f, -D * 0.5f};
		b.Bar(a, a + V3{0.f, 2.2f, 0.f}, 0.016f, 5, S_IRON);
		b.Bar(a + V3{-0.6f, 2.f, 0.f}, a + V3{0.6f, 2.f, 0.f}, 0.01f, 4, S_IRON);
		for (float x = -0.55f; x < 0.6f; x += 0.22f) b.Bar(a + V3{x, 2.f, -0.22f}, a + V3{x, 2.f, 0.22f}, 0.006f, 4, S_IRON);
	}

	// ---- Windows ----
	const bool washing = r.P(0.2f), flowers = r.P(0.35f);
	for (size_t i = 0; i < windows.size(); ++i)
	{
		const Opening& w = windows[i];
		Window(b, world, r, w, shutter, true, flowers && r.P(0.5f));
		if (washing && i + 1 < windows.size() && windows[i + 1].y0 == w.y0 && r.P(0.4f)) Laundry(b, r, w.x0, windows[i + 1].x1, w.y0 - 0.2f);
	}
	if (french.x1 > french.x0)
	{
		Window(b, world, r, french, shutter, true, false);
		Balcony(b, world, r, (french.x0 + french.x1) * 0.5f, french.y0 - 0.02f, winHalf + 0.65f);
	}
	for (const Opening& w : grilles)
	{
		Window(b, world, r, w, shutter, false, false);
		for (float x = w.x0 + 0.08f; x < w.x1; x += 0.12f) b.Bar({x, w.y0, -0.05f}, {x, w.y1, -0.05f}, 0.009f, 5, S_IRON);
		for (float y : {w.y0 + 0.3f, w.y1 - 0.3f}) b.Bar({w.x0, y, -0.05f}, {w.x1, y, -0.05f}, 0.009f, 5, S_IRON);
	}

	// ---- Door, shop ----
	auto surround = [&](const Opening& q, float w)
	{
		b.Box({q.x0 - w, q.y0, 0.f}, {q.x0, q.y1 + w, 0.05f}, S_TRIM, P_NONE, F_ALL & ~F_BACK);
		b.Box({q.x1, q.y0, 0.f}, {q.x1 + w, q.y1 + w, 0.05f}, S_TRIM, P_NONE, F_ALL & ~F_BACK);
		b.Box({q.x0, q.y1, 0.f}, {q.x1, q.y1 + w, 0.05f}, S_TRIM, P_NONE, F_ALL & ~F_BACK);
	};
	const int doorPaint = r.P(0.4f) ? P_NONE : (r.P(0.5f) ? P_BROWN : shutter);
	const int doorSurface = doorPaint == P_NONE ? S_WOOD : S_PAINT;
	surround(door, 0.16f);
	{
		const float z = -0.16f, mid = (door.x0 + door.x1) * 0.5f, transom = 2.08f;
		b.Quad({door.x0, 0.f, z}, {door.x1, 0.f, z}, {door.x1, transom, z}, {door.x0, transom, z}, {0, 0, 1}, doorSurface, doorPaint, true);
		b.Quad({door.x0, transom, z}, {door.x1, transom, z}, {door.x1, door.y1, z}, {door.x0, door.y1, z}, {0, 0, 1}, S_GLASS, P_ROOM);
		b.Box({door.x0, transom - 0.04f, z}, {door.x1, transom + 0.04f, z + 0.05f}, doorSurface, doorPaint);
		for (float s : {-1.f, 1.f})
			for (float y : {0.2f, 1.1f}) // raised panels
			{
				const float a = mid + s * 0.05f, c = mid + s * (doorHalf - 0.07f);
				b.Box({std::min(a, c), y, z}, {std::max(a, c), y + 0.78f, z + 0.025f}, doorSurface, doorPaint, F_OPEN | F_BOTTOM, true);
			}
		b.Bar({mid + 0.03f, 1.0f, z + 0.01f}, {mid + 0.03f, 1.0f, z + 0.07f}, 0.022f, 8, S_IRON);
		b.Box({door.x0 - 0.2f, -0.4f, -0.2f}, {door.x1 + 0.2f, 0.02f, 0.4f}, S_TRIM);
	}
	if (r.P(0.5f)) world.Add(PR_POT, frame, {door.x1 + 0.45f, 0.f, 0.32f}, r.R(0.f, 360.f), r.R(0.75f, 1.05f));
	if (shopCol >= 0)
	{
		const float z = -0.15f;
		b.Quad({shop.x0, shop.y0, z}, {shop.x1, shop.y0, z}, {shop.x1, shop.y1, z}, {shop.x0, shop.y1, z}, {0, 0, 1}, S_GLASS, P_ROOM);
		surround(shop, 0.1f);
		for (float x : {shop.x0, (shop.x0 + shop.x1) * 0.5f - 0.025f, shop.x1 - 0.05f}) b.Box({x, shop.y0, z}, {x + 0.05f, shop.y1, z + 0.06f}, S_PAINT, shutter, F_OPEN, true);
		const int awnings[] = {P_CLOTH_RED, P_CLOTH_GREEN, P_CLOTH_SAND, P_CLOTH_BLUE, P_CLOTH_WHITE};
		const int cloth = Pick(r, awnings);
		const float x0 = shop.x0 - 0.2f, x1 = shop.x1 + 0.2f, front = 1.25f, low = 2.45f;
		const int bands = std::max(3, (int)((x1 - x0) / 0.22f));
		for (int i = 0; i < bands; ++i) // striped canvas and its hanging edge
		{
			const float a = Mix(x0, x1, (float)i / (float)bands), c = Mix(x0, x1, (float)(i + 1) / (float)bands);
			const int paint = i % 2 ? P_CLOTH_WHITE : cloth;
			b.Quad({a, 3.0f, 0.f}, {c, 3.0f, 0.f}, {c, low, front}, {a, low, front}, {0, 1, 0.5f}, S_CLOTH, paint);
			b.Quad({a, low, front}, {c, low, front}, {c, low - 0.2f, front + 0.01f}, {a, low - 0.2f, front + 0.01f}, {0, 0, 1}, S_CLOTH, paint);
		}
		for (float x : {x0, x1}) b.Bar({x, 2.3f, 0.f}, {x, low, front}, 0.012f, 5, S_IRON);
		if (r.P(0.5f)) world.Add(PR_CRATE, frame, {shop.x0 + 0.3f, 0.f, 0.45f}, r.R(-15.f, 15.f), 1.f);
		if (r.P(0.4f)) world.Add(PR_BARREL, frame, {shop.x1 + 0.1f, 0.f, 0.5f}, r.R(0.f, 360.f), 1.f);
	}
}
} // namespace village

#endif
