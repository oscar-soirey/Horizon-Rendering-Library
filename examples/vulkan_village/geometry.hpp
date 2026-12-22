// HRL example "Village": vectors, noise and the mesh builder. Every face carries
// texture coordinates in metres, so the scanned materials keep their real size.
#ifndef HRL_VILLAGE_GEOMETRY_HPP
#define HRL_VILLAGE_GEOMETRY_HPP

#include <hrl.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <vector>

namespace village
{
constexpr float kPi = 3.14159265358979f;

struct V3
{
	float x = 0.f, y = 0.f, z = 0.f;
};
inline V3 operator+(V3 a, V3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V3 operator-(V3 a, V3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3 operator-(V3 a) { return {-a.x, -a.y, -a.z}; }
inline V3 operator*(V3 a, float s) { return {a.x * s, a.y * s, a.z * s}; }
inline float Dot(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 Cross(V3 a, V3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float Length(V3 a) { return std::sqrt(Dot(a, a)); }
inline V3 Normalize(V3 a)
{
	const float l = Length(a);
	return l > 1e-8f ? a * (1.f / l) : V3{0.f, 1.f, 0.f};
}
inline float Clamp(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
inline float Mix(float a, float b, float t) { return a + (b - a) * t; }
inline float Smooth(float e0, float e1, float x)
{
	const float t = Clamp((x - e0) / (e1 - e0), 0.f, 1.f);
	return t * t * (3.f - 2.f * t);
}

inline uint32_t Hash(uint32_t x)
{
	x ^= x >> 16; x *= 0x7feb352du; x ^= x >> 15; x *= 0x846ca68bu; x ^= x >> 16;
	return x;
}
inline float Hash2(int x, int y) { return (float)(Hash((uint32_t)x * 73856093u ^ (uint32_t)y * 19349663u) & 0xFFFFFF) / 16777215.f; }

struct Rng
{
	uint32_t s;
	explicit Rng(uint32_t seed) : s(Hash(seed * 2654435761u + 1u)) {}
	float F() { s = Hash(s + 0x9e3779b9u); return (float)(s & 0xFFFFFF) / 16777215.f; }
	float R(float a, float b) { return a + (b - a) * F(); }
	int I(int n) { return std::min(n - 1, (int)(F() * (float)n)); }
	bool P(float p) { return F() < p; }
};

inline float ValueNoise(float x, float y)
{
	const int ix = (int)std::floor(x), iy = (int)std::floor(y);
	float fx = x - (float)ix, fy = y - (float)iy;
	fx = fx * fx * (3.f - 2.f * fx);
	fy = fy * fy * (3.f - 2.f * fy);
	const float a = Hash2(ix, iy), b = Hash2(ix + 1, iy), c = Hash2(ix, iy + 1), d = Hash2(ix + 1, iy + 1);
	return a + (b - a) * fx + (c - a) * fy + (a - b - c + d) * fx * fy;
}

inline float Fbm(float x, float y, int octaves)
{
	float sum = 0.f, amplitude = 0.5f;
	for (int o = 0; o < octaves; ++o)
	{
		sum += amplitude * ValueNoise(x, y);
		x = x * 2.03f + 17.f;
		y = y * 2.03f - 9.f;
		amplitude *= 0.5f;
	}
	return sum;
}

// ---- Materials ----
// A face has a surface (the scanned texture) and a paint. Faces are gathered by
// pair: one mesh and one material each (materials.hpp).
enum Surface { S_PLASTER, S_ROOF, S_STONE, S_PAVING, S_TRIM, S_PAINT, S_WOOD, S_GLASS, S_IRON, S_CLOTH, S_COUNT };
struct Paint { float r, g, b; }; // linear reflectance
enum PaintId
{
	// Facades: lime washes
	P_OCHRE, P_GOLD, P_STRAW, P_ORANGE, P_TERRACOTTA, P_RED, P_SALMON, P_PINK, P_PEACH, P_CREAM, P_WHITE, P_SAGE,
	// Shutters and doors
	P_GREEN, P_DARK_GREEN, P_TEAL, P_BROWN, P_BLUE_GREY,
	// Roofs: tint over the scanned tiles
	P_TILE, P_TILE_OLD, P_TILE_PALE,
	// Cloth and boats
	P_CLOTH_WHITE, P_CLOTH_BLUE, P_CLOTH_RED, P_CLOTH_GREEN, P_CLOTH_SAND, P_BOAT_WHITE, P_BOAT_BLUE, P_BOAT_RED, P_BOAT_GREEN, P_BOAT_YELLOW,
	// Glass: dark rooms, curtains
	P_ROOM, P_CURTAIN,
	P_NONE, // the texture as scanned
	P_COUNT
};
constexpr Paint kPaints[P_COUNT] = {
	{0.56f, 0.33f, 0.11f}, {0.62f, 0.41f, 0.16f}, {0.66f, 0.52f, 0.28f}, {0.55f, 0.24f, 0.09f}, {0.42f, 0.15f, 0.08f}, {0.30f, 0.08f, 0.055f},
	{0.58f, 0.28f, 0.18f}, {0.60f, 0.35f, 0.27f}, {0.64f, 0.40f, 0.23f}, {0.64f, 0.55f, 0.40f}, {0.68f, 0.64f, 0.56f}, {0.36f, 0.38f, 0.24f},
	{0.035f, 0.105f, 0.045f}, {0.018f, 0.055f, 0.030f}, {0.04f, 0.13f, 0.115f}, {0.10f, 0.045f, 0.022f}, {0.10f, 0.15f, 0.19f},
	{1.f, 1.f, 1.f}, {0.78f, 0.80f, 0.80f}, {1.18f, 1.25f, 1.3f},
	{0.68f, 0.66f, 0.62f}, {0.08f, 0.15f, 0.30f}, {0.38f, 0.045f, 0.035f}, {0.05f, 0.17f, 0.09f}, {0.55f, 0.42f, 0.26f},
	{0.66f, 0.65f, 0.61f}, {0.035f, 0.115f, 0.27f}, {0.36f, 0.045f, 0.03f}, {0.035f, 0.17f, 0.11f}, {0.58f, 0.36f, 0.07f},
	{0.012f, 0.013f, 0.015f}, {0.30f, 0.27f, 0.22f}, {1.f, 1.f, 1.f}};

struct MeshData
{
	std::vector<HRL_Vertex3D> vertices;
	std::vector<HRL_uint> indices;
};
struct MeshSet
{
	std::map<int, MeshData> parts;
	MeshData& Part(int surface, int paint) { return parts[surface * P_COUNT + paint]; }
};

inline HRL_Vertex3D MakeVertex(V3 p, V3 n, float u, float v, V3 t)
{
	HRL_Vertex3D r{};
	r.position[0] = p.x; r.position[1] = p.y; r.position[2] = p.z;
	r.normal[0] = n.x; r.normal[1] = n.y; r.normal[2] = n.z;
	r.uv[0] = u; r.uv[1] = v;
	r.tangent[0] = t.x; r.tangent[1] = t.y; r.tangent[2] = t.z;
	const V3 b = Cross(n, t);
	r.bitangent[0] = b.x; r.bitangent[1] = b.y; r.bitangent[2] = b.z;
	return r;
}

// Local frame of a building: x along the facade, y up, z out of the facade.
struct Frame
{
	V3 origin;
	float c = 1.f, s = 0.f; // cos / sin of the yaw that turns +z into the facing direction

	static Frame Facing(V3 origin, float fx, float fz)
	{
		const float l = std::sqrt(fx * fx + fz * fz);
		Frame f;
		f.origin = origin;
		f.s = fx / l;
		f.c = fz / l;
		return f;
	}
	float Yaw() const { return std::atan2(s, c) * 180.f / kPi; }
	V3 Dir(V3 l) const { return {l.x * c + l.z * s, l.y, -l.x * s + l.z * c}; }
	V3 Point(V3 l) const { return origin + Dir(l); }
};

enum Face { F_FRONT = 1, F_BACK = 2, F_RIGHT = 4, F_LEFT = 8, F_TOP = 16, F_BOTTOM = 32, F_ALL = 63, F_OPEN = 31 };

struct Builder
{
	MeshSet& set;
	Frame f;

	// Convex planar polygon (local coordinates); `hint` points out of the face.
	// Texture axes: horizontal along the face, and up the wall or up the slope.
	void Poly(const V3* local, int count, V3 hint, int surface, int paint = P_NONE, bool turned = false)
	{
		V3 p[8], n;
		for (int k = 0; k < count; ++k) p[k] = local[k];
		for (int k = 0; k < count; ++k)
		{
			const V3 a = p[k], b = p[(k + 1) % count];
			n.x += (a.y - b.y) * (a.z + b.z);
			n.y += (a.z - b.z) * (a.x + b.x);
			n.z += (a.x - b.x) * (a.y + b.y);
		}
		if (Length(n) < 1e-9f) return;
		n = Normalize(n);
		if (Dot(n, hint) < 0.f) { std::reverse(p, p + count); n = -n; }
		V3 u = std::abs(n.y) > 0.995f ? V3{1.f, 0.f, 0.f} : Normalize(Cross(V3{0.f, 1.f, 0.f}, n));
		if (turned) u = Normalize(Cross(n, u));
		const V3 v = Cross(n, u);
		// Not the same piece of texture on every house.
		const float ou = std::fmod(std::abs(f.origin.x) * 3.7f, 7.f), ov = std::fmod(std::abs(f.origin.z) * 2.3f, 7.f);
		MeshData& m = set.Part(surface, paint);
		const HRL_uint base = (HRL_uint)m.vertices.size();
		for (int k = 0; k < count; ++k)
			m.vertices.push_back(MakeVertex(f.Point(p[k]), f.Dir(n), Dot(p[k], u) + ou, Dot(p[k], v) + ov, f.Dir(u)));
		for (int k = 1; k + 1 < count; ++k) m.indices.insert(m.indices.end(), {base, base + (HRL_uint)k, base + (HRL_uint)k + 1});
	}
	void Quad(V3 a, V3 b, V3 c, V3 d, V3 hint, int surface, int paint = P_NONE, bool turned = false)
	{
		const V3 p[4] = {a, b, c, d};
		Poly(p, 4, hint, surface, paint, turned);
	}
	void Box(V3 mn, V3 mx, int surface, int paint = P_NONE, int faces = F_OPEN, bool turned = false)
	{
		if (faces & F_FRONT) Quad({mn.x, mn.y, mx.z}, {mx.x, mn.y, mx.z}, {mx.x, mx.y, mx.z}, {mn.x, mx.y, mx.z}, {0, 0, 1}, surface, paint, turned);
		if (faces & F_BACK) Quad({mn.x, mn.y, mn.z}, {mx.x, mn.y, mn.z}, {mx.x, mx.y, mn.z}, {mn.x, mx.y, mn.z}, {0, 0, -1}, surface, paint, turned);
		if (faces & F_RIGHT) Quad({mx.x, mn.y, mn.z}, {mx.x, mn.y, mx.z}, {mx.x, mx.y, mx.z}, {mx.x, mx.y, mn.z}, {1, 0, 0}, surface, paint, turned);
		if (faces & F_LEFT) Quad({mn.x, mn.y, mn.z}, {mn.x, mn.y, mx.z}, {mn.x, mx.y, mx.z}, {mn.x, mx.y, mn.z}, {-1, 0, 0}, surface, paint, turned);
		if (faces & F_TOP) Quad({mn.x, mx.y, mn.z}, {mx.x, mx.y, mn.z}, {mx.x, mx.y, mx.z}, {mn.x, mx.y, mx.z}, {0, 1, 0}, surface, paint, turned);
		if (faces & F_BOTTOM) Quad({mn.x, mn.y, mn.z}, {mx.x, mn.y, mn.z}, {mx.x, mn.y, mx.z}, {mn.x, mn.y, mx.z}, {0, -1, 0}, surface, paint, turned);
	}
	// Quad with a thickness below it (roof panes, awnings).
	void Slab(V3 a, V3 b, V3 c, V3 d, float thickness, int surface, int paint, int sideSurface, int sidePaint)
	{
		const V3 down{0.f, -thickness, 0.f}, center = (a + b + c + d) * 0.25f, top[4] = {a, b, c, d};
		Quad(a, b, c, d, {0, 1, 0}, surface, paint);
		Quad(a + down, b + down, c + down, d + down, {0, -1, 0}, sideSurface, sidePaint);
		for (int k = 0; k < 4; ++k)
		{
			const V3 p = top[k], q = top[(k + 1) % 4];
			Quad(p, q, q + down, p + down, (p + q) * 0.5f - center, sideSurface, sidePaint);
		}
	}
	// Smooth solid of revolution around a vertical axis: (radius, height) from the bottom up.
	void Lathe(V3 base, const std::vector<std::pair<float, float>>& profile, int sides, int surface, int paint = P_NONE)
	{
		MeshData& m = set.Part(surface, paint);
		const HRL_uint first = (HRL_uint)m.vertices.size();
		const size_t count = profile.size();
		float length = 0.f;
		// Each segment has its own two rings: the edges of the profile stay sharp.
		for (size_t i = 0; i + 1 < count; ++i)
		{
			const float r0 = profile[i].first, y0 = profile[i].second, r1 = profile[i + 1].first, y1 = profile[i + 1].second;
			const float l = std::max(1e-5f, std::sqrt((r1 - r0) * (r1 - r0) + (y1 - y0) * (y1 - y0)));
			const float around = 2.f * kPi * std::max(r0, r1);
			for (int e = 0; e < 2; ++e)
				for (int s = 0; s <= sides; ++s)
				{
					const float a = (float)s / (float)sides * 2.f * kPi, c = std::cos(a), n = std::sin(a);
					const float r = e ? r1 : r0, y = e ? y1 : y0;
					const V3 normal{c * (y1 - y0) / l, -(r1 - r0) / l, n * (y1 - y0) / l};
					m.vertices.push_back(MakeVertex(f.Point(base + V3{c * r, y, n * r}), f.Dir(normal), -(float)s / (float)sides * around,
						length + (e ? l : 0.f), f.Dir({n, 0.f, -c})));
				}
			length += l;
			const HRL_uint ring = first + (HRL_uint)(i * 2 * (size_t)(sides + 1));
			for (int s = 0; s < sides; ++s)
			{
				const HRL_uint a = ring + (HRL_uint)s, b = a + (HRL_uint)sides + 1;
				m.indices.insert(m.indices.end(), {a, b, a + 1, a + 1, b, b + 1});
			}
		}
	}
	// Round bar between two points (railings, clothes lines, gutters).
	void Bar(V3 a, V3 b, float radius, int sides, int surface, int paint = P_NONE)
	{
		const V3 d = Normalize(b - a);
		const V3 x = Normalize(Cross(d, std::abs(d.y) < 0.9f ? V3{0, 1, 0} : V3{1, 0, 0})), y = Cross(d, x);
		const float l = Length(b - a);
		MeshData& m = set.Part(surface, paint);
		const HRL_uint base = (HRL_uint)m.vertices.size();
		for (int s = 0; s <= sides; ++s)
		{
			const float t = (float)s / (float)sides * 2.f * kPi;
			const V3 n = x * std::cos(t) + y * std::sin(t);
			for (int e = 0; e < 2; ++e)
				m.vertices.push_back(MakeVertex(f.Point((e ? b : a) + n * radius), f.Dir(n), e ? l : 0.f, t * radius, f.Dir(d)));
		}
		for (int s = 0; s < sides; ++s)
		{
			const HRL_uint i = base + (HRL_uint)s * 2;
			m.indices.insert(m.indices.end(), {i, i + 2, i + 1, i + 1, i + 2, i + 3});
		}
	}
};
} // namespace village

#endif
