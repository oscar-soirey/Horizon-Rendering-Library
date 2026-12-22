// HRL example "Heaven": procedural geometry. Everything is smooth: tubes
// follow curves with parallel transported frames, ends are rounded, normals
// are those of the analytic surfaces.
#pragma once

#include <hrl.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

namespace geo
{
constexpr float kPi = 3.14159265358979f;

struct V3
{
	float x = 0.f, y = 0.f, z = 0.f;
	V3() = default;
	V3(float a, float b, float c) : x(a), y(b), z(c) {}
	V3 operator+(const V3& o) const { return {x + o.x, y + o.y, z + o.z}; }
	V3 operator-(const V3& o) const { return {x - o.x, y - o.y, z - o.z}; }
	V3 operator*(float s) const { return {x * s, y * s, z * s}; }
	V3 operator-() const { return {-x, -y, -z}; }
	V3& operator+=(const V3& o) { x += o.x; y += o.y; z += o.z; return *this; }
};
inline float Dot(const V3& a, const V3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 Cross(const V3& a, const V3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float Length(const V3& a) { return std::sqrt(Dot(a, a)); }
inline V3 Normalize(const V3& a) { const float l = Length(a); return l > 1e-8f ? a * (1.f / l) : V3(0.f, 1.f, 0.f); }
inline V3 Lerp(const V3& a, const V3& b, float t) { return a + (b - a) * t; }

// Small deterministic generator (the scene is the same on every run).
struct Rng
{
	uint32_t s;
	explicit Rng(uint32_t seed) : s(seed * 2654435761u + 1u) {}
	uint32_t Next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
	float Uniform() { return (float)(Next() & 0xFFFFFF) / 16777215.f; }
	float Range(float a, float b) { return a + (b - a) * Uniform(); }
	V3 Direction()
	{
		const float z = Range(-1.f, 1.f), a = Range(0.f, 2.f * kPi), r = std::sqrt(1.f - z * z);
		return {r * std::cos(a), z, r * std::sin(a)};
	}
};

// Smooth value noise for the shapes (not the shading).
inline float Hash3(int x, int y, int z)
{
	uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + (uint32_t)z * 2147483647u;
	h = (h ^ (h >> 13)) * 1274126177u;
	return (float)((h ^ (h >> 16)) & 0xFFFF) / 65535.f;
}
inline float Noise3(float x, float y, float z)
{
	const int ix = (int)std::floor(x), iy = (int)std::floor(y), iz = (int)std::floor(z);
	float fx = x - ix, fy = y - iy, fz = z - iz;
	fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy); fz = fz * fz * (3 - 2 * fz);
	auto l = [](float a, float b, float t) { return a + (b - a) * t; };
	return l(l(l(Hash3(ix, iy, iz), Hash3(ix + 1, iy, iz), fx), l(Hash3(ix, iy + 1, iz), Hash3(ix + 1, iy + 1, iz), fx), fy),
		l(l(Hash3(ix, iy, iz + 1), Hash3(ix + 1, iy, iz + 1), fx), l(Hash3(ix, iy + 1, iz + 1), Hash3(ix + 1, iy + 1, iz + 1), fx), fy), fz);
}

struct Mesh
{
	std::vector<HRL_Vertex3D> vertices;
	std::vector<HRL_uint> indices;

	HRL_uint Add(const V3& p, const V3& n, float u, float v, const V3& t)
	{
		HRL_Vertex3D r{};
		r.position[0] = p.x; r.position[1] = p.y; r.position[2] = p.z;
		r.normal[0] = n.x; r.normal[1] = n.y; r.normal[2] = n.z;
		r.uv[0] = u; r.uv[1] = v;
		r.tangent[0] = t.x; r.tangent[1] = t.y; r.tangent[2] = t.z;
		const V3 b = Cross(n, t);
		r.bitangent[0] = b.x; r.bitangent[1] = b.y; r.bitangent[2] = b.z;
		vertices.push_back(r);
		return (HRL_uint)vertices.size() - 1;
	}
	void Tri(HRL_uint a, HRL_uint b, HRL_uint c) { indices.insert(indices.end(), {a, b, c}); }
	void Append(const Mesh& o)
	{
		const HRL_uint base = (HRL_uint)vertices.size();
		vertices.insert(vertices.end(), o.vertices.begin(), o.vertices.end());
		for (HRL_uint i : o.indices) indices.push_back(base + i);
	}
	// Every vertex gets this u (birds: 0.5 on the body, the wing flap leaves it still).
	void SetU(float u) { for (HRL_Vertex3D& v : vertices) v.uv[0] = u; }
};

// Ellipsoid, counter-clockwise from outside.
inline Mesh Ellipsoid(const V3& c, const V3& r, int rings = 16, int sectors = 24)
{
	Mesh m;
	for (int i = 0; i <= rings; ++i)
	{
		const float v = (float)i / rings, th = v * kPi;
		for (int j = 0; j <= sectors; ++j)
		{
			const float u = (float)j / sectors, ph = u * 2.f * kPi;
			const V3 s(std::sin(th) * std::cos(ph), std::cos(th), std::sin(th) * std::sin(ph));
			const V3 n = Normalize(V3(s.x / r.x, s.y / r.y, s.z / r.z));
			m.Add(c + V3(s.x * r.x, s.y * r.y, s.z * r.z), n, u, v, V3(-std::sin(ph), 0.f, std::cos(ph)));
		}
	}
	for (int i = 0; i < rings; ++i)
		for (int j = 0; j < sectors; ++j)
		{
			const HRL_uint a = (HRL_uint)(i * (sectors + 1) + j), b = a + (HRL_uint)sectors + 1;
			m.Tri(a, a + 1, b);
			m.Tri(a + 1, b + 1, b);
		}
	return m;
}

// Tube along a polyline, radius per point, rounded ends (hemispheres).
inline Mesh Tube(const std::vector<V3>& pts, const std::vector<float>& radii, int sides, bool roundStart = true, bool roundEnd = true)
{
	Mesh m;
	const size_t n = pts.size();
	if (n < 2) return m;
	std::vector<V3> tangents(n);
	for (size_t i = 0; i < n; ++i)
		tangents[i] = Normalize(pts[std::min(i + 1, n - 1)] - pts[i > 0 ? i - 1 : 0]);
	// Parallel transport: no twist along the curve.
	V3 normal = Normalize(Cross(tangents[0], std::fabs(tangents[0].y) < 0.9f ? V3(0, 1, 0) : V3(1, 0, 0)));
	std::vector<V3> normals(n);
	normals[0] = normal;
	for (size_t i = 1; i < n; ++i)
	{
		const V3 t = tangents[i];
		normal = Normalize(normal - t * Dot(normal, t));
		normals[i] = normal;
	}
	float length = 0.f;
	for (size_t i = 0; i < n; ++i)
	{
		if (i) length += Length(pts[i] - pts[i - 1]);
		const V3 t = tangents[i], a = normals[i], b = Cross(t, a);
		for (int s = 0; s <= sides; ++s)
		{
			const float ang = (float)s / sides * 2.f * kPi;
			const V3 dir = a * std::cos(ang) + b * std::sin(ang);
			m.Add(pts[i] + dir * radii[i], dir, (float)s / sides, length, t);
		}
	}
	for (size_t i = 0; i + 1 < n; ++i)
		for (int s = 0; s < sides; ++s)
		{
			const HRL_uint a = (HRL_uint)(i * (sides + 1) + s), b = a + (HRL_uint)sides + 1;
			m.Tri(a, a + 1, b);
			m.Tri(a + 1, b + 1, b);
		}
	auto cap = [&](size_t i, float sign)
	{
		const int rings = std::max(3, sides / 3);
		const V3 t = tangents[i] * sign, a = normals[i], b = Cross(tangents[i], a);
		const HRL_uint base = (HRL_uint)m.vertices.size();
		for (int r = 1; r <= rings; ++r)
		{
			const float phi = (float)r / rings * kPi * 0.5f;
			for (int s = 0; s <= sides; ++s)
			{
				const float ang = (float)s / sides * 2.f * kPi;
				const V3 dir = Normalize((a * std::cos(ang) + b * std::sin(ang)) * std::cos(phi) + t * std::sin(phi));
				m.Add(pts[i] + dir * radii[i], dir, (float)s / sides, length, tangents[i]);
			}
		}
		const HRL_uint ring0 = (HRL_uint)(i * (sides + 1));
		for (int r = 0; r < rings; ++r)
			for (int s = 0; s < sides; ++s)
			{
				const HRL_uint a0 = r == 0 ? ring0 + (HRL_uint)s : base + (HRL_uint)((r - 1) * (sides + 1) + s);
				const HRL_uint b0 = base + (HRL_uint)(r * (sides + 1) + s);
				if (sign > 0.f) { m.Tri(a0, a0 + 1, b0); m.Tri(a0 + 1, b0 + 1, b0); }
				else { m.Tri(a0, b0, a0 + 1); m.Tri(a0 + 1, b0, b0 + 1); }
			}
	};
	if (roundStart) cap(0, -1.f);
	if (roundEnd) cap(n - 1, 1.f);
	return m;
}

// Height field of `size` metres, `res` x `res` quads, centred on the origin.
inline Mesh Terrain(float size, int res, const std::function<float(float, float)>& height)
{
	Mesh m;
	const float step = size / res, e = step * 0.5f;
	for (int j = 0; j <= res; ++j)
		for (int i = 0; i <= res; ++i)
		{
			const float x = -size * 0.5f + i * step, z = -size * 0.5f + j * step;
			const float hx = height(x + e, z) - height(x - e, z), hz = height(x, z + e) - height(x, z - e);
			const V3 n = Normalize(V3(-hx, 2.f * e, -hz));
			m.Add(V3(x, height(x, z), z), n, x, -z, V3(1, 0, 0));
		}
	for (int j = 0; j < res; ++j)
		for (int i = 0; i < res; ++i)
		{
			const HRL_uint a = (HRL_uint)(j * (res + 1) + i), b = a + (HRL_uint)res + 1;
			m.Tri(a, b, a + 1);
			m.Tri(a + 1, b, b + 1);
		}
	return m;
}

// Normals of a displaced surface, averaged at each position.
inline void SmoothNormals(Mesh& m, size_t firstVertex, size_t firstIndex)
{
	std::vector<V3> n(m.vertices.size() - firstVertex);
	auto at = [&](HRL_uint i) { const float* p = m.vertices[i].position; return V3(p[0], p[1], p[2]); };
	for (size_t i = firstIndex; i + 2 < m.indices.size(); i += 3)
	{
		const HRL_uint a = m.indices[i], b = m.indices[i + 1], c = m.indices[i + 2];
		const V3 f = Cross(at(b) - at(a), at(c) - at(a));
		for (HRL_uint k : {a, b, c}) n[k - firstVertex] += f;
	}
	for (size_t i = 0; i < n.size(); ++i)
	{
		HRL_Vertex3D& v = m.vertices[firstVertex + i];
		const V3 k = Normalize(n[i]), t(v.tangent[0], v.tangent[1], v.tangent[2]), u = Normalize(t - k * Dot(t, k)), w = Cross(k, u);
		for (int c = 0; c < 3; ++c)
		{
			v.normal[c] = c == 0 ? k.x : (c == 1 ? k.y : k.z);
			v.tangent[c] = c == 0 ? u.x : (c == 1 ? u.y : u.z);
			v.bitangent[c] = c == 0 ? w.x : (c == 1 ? w.y : w.z);
		}
	}
}

// Limb of a tree: a tube whose section is fluted, swollen by knots and flared at
// the foot. Texture coordinates in metres (bark goes along the limb).
inline void Limb(Mesh& out, const std::vector<V3>& pts, const std::vector<float>& radii, int sides, float seed, float gnarl, float flare)
{
	const size_t n = pts.size(), firstVertex = out.vertices.size(), firstIndex = out.indices.size();
	V3 normal;
	float length = seed;
	const float around = std::max(1.f, std::round(2.f * kPi * radii[0] / 0.9f)) * 0.9f;
	for (size_t i = 0; i < n; ++i)
	{
		const V3 t = Normalize(pts[std::min(i + 1, n - 1)] - pts[i > 0 ? i - 1 : 0]);
		normal = i == 0 ? Normalize(Cross(t, std::fabs(t.y) < 0.9f ? V3(0, 1, 0) : V3(1, 0, 0))) : Normalize(normal - t * Dot(normal, t));
		const V3 a = normal, b = Cross(t, a);
		if (i) length += Length(pts[i] - pts[i - 1]);
		const float foot = flare > 0.f ? std::exp(-(length - seed) * 1.6f / flare) : 0.f;
		for (int s = 0; s <= sides; ++s)
		{
			const float ang = (float)(s % sides) / sides * 2.f * kPi, c = std::cos(ang), q = std::sin(ang);
			const float twist = (length - seed) * 0.35f;
			const float flutes = Noise3(std::cos(ang + twist) * 2.2f + seed, std::sin(ang + twist) * 2.2f, length * 0.35f) - 0.5f;
			const float knots = Noise3(c * 1.3f + seed * 3.f, q * 1.3f, length * 2.1f) - 0.5f;
			const float buttress = foot * (0.5f + 0.9f * std::pow(std::fabs(std::sin(ang * 2.5f + seed)), 1.5f));
			const float r = radii[i] * (1.f + gnarl * (0.75f * flutes + 0.5f * knots) + buttress);
			out.Add(pts[i] + (a * c + b * q) * r, a * c + b * q, (float)s / sides * around, length, b * c - a * q);
		}
	}
	for (size_t i = 0; i + 1 < n; ++i)
		for (int s = 0; s < sides; ++s)
		{
			const HRL_uint a = (HRL_uint)(firstVertex + i * (size_t)(sides + 1)) + (HRL_uint)s, b = a + (HRL_uint)sides + 1;
			out.Tri(a, a + 1, b);
			out.Tri(a + 1, b + 1, b);
		}
	SmoothNormals(out, firstVertex, firstIndex);
	// The two sides of the seam share their normal.
	for (size_t i = 0; i < n; ++i)
	{
		HRL_Vertex3D &x = out.vertices[firstVertex + i * (size_t)(sides + 1)], &y = out.vertices[firstVertex + i * (size_t)(sides + 1) + (size_t)sides];
		const V3 k = Normalize(V3(x.normal[0] + y.normal[0], x.normal[1] + y.normal[1], x.normal[2] + y.normal[2]));
		x.normal[0] = y.normal[0] = k.x; x.normal[1] = y.normal[1] = k.y; x.normal[2] = y.normal[2] = k.z;
	}
}

// A crooked branch: points bent by noise, twigs along it (recursive). Every limb ends in a point.
inline void Branch(Mesh& out, V3 start, V3 dir, float length, float radius, int depth, int maxDepth, Rng& rng,
	std::vector<std::pair<V3, V3>>* tips = nullptr)
{
	const int segments = depth == 0 ? 26 : std::max(4, 15 - depth * 3);
	std::vector<V3> pts;
	std::vector<float> radii;
	V3 p = start, d = Normalize(dir);
	const float seed = rng.Range(0.f, 100.f), bend = depth == 0 ? 0.24f : 0.5f;
	for (int i = 0; i <= segments; ++i)
	{
		const float t = (float)i / segments;
		pts.push_back(p);
		radii.push_back(std::max(0.0025f, radius * std::pow(1.f - t, depth == 0 ? 0.62f : 0.8f)));
		const float f = t * (depth == 0 ? 5.f : 4.f);
		const V3 wander(Noise3(seed + f, 0.f, 1.f) - 0.5f, Noise3(seed, f, 2.f) - 0.5f, Noise3(1.f, seed, f) - 0.5f);
		d = Normalize(d + wander * bend + V3(0.f, depth == 0 ? 0.05f : (depth > 2 ? -0.04f : 0.05f), 0.f));
		p += d * (length / segments);
	}
	Limb(out, pts, radii, depth == 0 ? 28 : std::max(4, 14 - depth * 4), seed, depth == 0 ? 0.55f : 0.4f, depth == 0 ? radius * 3.f : 0.f);
	if (tips && depth >= 2) tips->push_back({pts.back(), d});
	if (depth >= maxDepth) return;
	const int children = depth == 0 ? 8 + (int)(rng.Uniform() * 4.f) : (depth == 1 ? 5 : 4);
	for (int c = 0; c < children; ++c)
	{
		const float at = depth == 0 ? 0.32f + 0.62f * ((float)c + rng.Uniform()) / children : rng.Range(0.2f, 0.95f);
		const size_t idx = std::min(pts.size() - 2, (size_t)(at * segments));
		const V3 along = Normalize(pts[idx + 1] - pts[idx]);
		const V3 side = Normalize(Cross(along, rng.Direction()));
		const V3 cd = Normalize(along * rng.Range(0.3f, 0.8f) + side + V3(0.f, rng.Range(-0.05f, 0.4f), 0.f));
		Branch(out, pts[idx], cd, length * (1.15f - at * 0.6f) * rng.Range(0.42f, 0.62f), std::min(radii[idx] * 0.8f, radius * rng.Range(0.3f, 0.5f)), depth + 1, maxDepth, rng, tips);
	}
}

// A dead tree with its roots; `tips` receives the ends of the small branches.
inline Mesh Tree(Rng& rng, float height, std::vector<std::pair<V3, V3>>* tips = nullptr)
{
	Mesh m;
	const float radius = height * rng.Range(0.024f, 0.036f);
	Branch(m, V3(0.f, -0.35f, 0.f), V3(rng.Range(-0.14f, 0.14f), 1.f, rng.Range(-0.14f, 0.14f)), height, radius, 0, 3, rng, tips);
	const int roots = 5 + (int)(rng.Uniform() * 3.f);
	for (int r = 0; r < roots; ++r)
	{
		const float a = (float)r / roots * 2.f * kPi + rng.Range(-0.35f, 0.35f), reach = radius * rng.Range(5.f, 9.f), seed = rng.Range(0.f, 50.f);
		std::vector<V3> pts;
		std::vector<float> radii;
		for (int i = 0; i <= 12; ++i)
		{
			const float t = (float)i / 12.f, turn = a + (Noise3(seed + t * 3.f, 0.f, 0.f) - 0.5f) * 1.2f * t;
			pts.push_back(V3(std::cos(turn) * (0.3f * radius + t * reach), radius * 1.5f * std::pow(1.f - t, 2.5f) - t * t * 0.28f, std::sin(turn) * (0.3f * radius + t * reach)));
			radii.push_back(radius * (0.55f * (1.f - t) + 0.05f));
		}
		Limb(m, pts, radii, 12, seed, 0.6f, 0.f);
	}
	return m;
}

// Vines hanging from a branch tip: a slack curve swaying under its own weight.
inline Mesh Vine(const V3& top, float length, Rng& rng)
{
	std::vector<V3> pts;
	std::vector<float> radii;
	const V3 drift(rng.Range(-0.3f, 0.3f), 0.f, rng.Range(-0.3f, 0.3f));
	for (int i = 0; i <= 14; ++i)
	{
		const float t = (float)i / 14.f;
		pts.push_back(top + V3(0.f, -length * t, 0.f) + drift * std::sin(t * kPi));
		radii.push_back(0.007f + 0.005f * std::sin(t * 23.f + rng.Range(0.f, 6.f)) * std::sin(t * kPi));
	}
	return Tube(pts, radii, 5);
}

// Hooded watcher in a heavy cloth that trails on the ground. Faces +Z.
inline Mesh Figure(float height, Rng& rng, bool spear = false)
{
	Mesh m;
	const float s = height / 2.2f, seed = rng.Range(0.f, 60.f), lean = rng.Range(-0.05f, 0.05f);
	// Half width and half depth of the silhouette, from the hem to the hood.
	struct Ring { float y, w, d, z; };
	const Ring rings[] = {{-0.08f, 0.60f, 0.56f, -0.10f}, {0.10f, 0.47f, 0.43f, -0.06f}, {0.45f, 0.37f, 0.33f, -0.02f}, {0.90f, 0.30f, 0.26f, 0.f}, {1.25f, 0.27f, 0.22f, 0.f},
		{1.50f, 0.29f, 0.20f, 0.f}, {1.66f, 0.27f, 0.18f, 0.01f}, {1.75f, 0.19f, 0.16f, 0.03f}, {1.83f, 0.145f, 0.16f, 0.05f}, {1.95f, 0.155f, 0.19f, 0.06f},
		{2.07f, 0.135f, 0.18f, 0.05f}, {2.16f, 0.085f, 0.13f, 0.01f}, {2.21f, 0.03f, 0.05f, -0.04f}, {2.22f, 0.002f, 0.002f, -0.05f}};
	const int count = (int)(sizeof(rings) / sizeof(rings[0])), steps = 5, sides = 72, rows = (count - 1) * steps;
	for (int i = 0; i <= rows; ++i)
	{
		const int k = std::min(i / steps, count - 2);
		float t = (float)(i - k * steps) / steps;
		const Ring &a = rings[k], &b = rings[k + 1];
		const float y = a.y + (b.y - a.y) * t;
		t = t * t * (3.f - 2.f * t);
		const float w = a.w + (b.w - a.w) * t, d = a.d + (b.d - a.d) * t, z = a.z + (b.z - a.z) * t;
		const float drape = std::max(0.f, 1.f - y / 1.7f); // the folds open towards the hem
		for (int j = 0; j <= sides; ++j)
		{
			const float ang = (float)(j % sides) / sides * 2.f * kPi, c = std::cos(ang), q = std::sin(ang);
			const float wide = Noise3(c * 2.6f + seed, q * 2.6f, y * 0.7f) - 0.5f, fine = Noise3(c * 6.f + seed, q * 6.f, y * 1.1f) - 0.5f;
			float r = 1.f + drape * (0.5f * wide + 0.34f * fine) + 0.1f * wide;
			float py = y;
			if (i == 0) py -= 0.12f * fine; // torn hem
			// The hood is open in front: a deep hollow, no face.
			const float front = std::max(0.f, q), face = std::exp(-std::pow((y - 1.94f) / 0.085f, 2.f)) * std::pow(front, 5.f);
			r *= 1.f - 0.85f * face;
			m.Add(V3(c * w * r + lean * y, py, q * d * r + z) * s, V3(c, 0.f, q), (float)j / sides * 2.f, y, V3(-q, 0.f, c));
		}
	}
	for (int i = 0; i < rows; ++i)
		for (int j = 0; j < sides; ++j)
		{
			const HRL_uint a = (HRL_uint)(i * (sides + 1) + j), b = a + (HRL_uint)sides + 1;
			m.Tri(a, b, a + 1);
			m.Tri(a + 1, b, b + 1);
		}
	SmoothNormals(m, 0, 0);
	// Sleeves, hanging or raised on the staff.
	auto sleeve = [&](std::vector<V3> pts, float r0, float r1)
	{
		std::vector<float> radii;
		for (size_t i = 0; i < pts.size(); ++i) radii.push_back((r0 + (r1 - r0) * (float)i / (float)(pts.size() - 1)) * s);
		for (V3& p : pts) p = p * s;
		Limb(m, pts, radii, 20, rng.Range(0.f, 30.f), 0.55f, 0.f);
	};
	sleeve({V3(-0.22f, 1.58f, 0.f), V3(-0.3f, 1.36f, 0.04f), V3(-0.3f, 1.14f, 0.12f), V3(-0.22f, 0.98f, 0.22f)}, 0.075f, 0.12f);
	if (spear)
	{
		sleeve({V3(0.22f, 1.58f, 0.f), V3(0.33f, 1.42f, 0.08f), V3(0.38f, 1.34f, 0.2f), V3(0.4f, 1.32f, 0.27f)}, 0.075f, 0.11f);
		std::vector<V3> staff;
		std::vector<float> radii;
		for (int i = 0; i <= 14; ++i)
		{
			const float t = (float)i / 14.f;
			staff.push_back(V3(0.4f + 0.05f * (Noise3(seed, t * 5.f, 0.f) - 0.5f), 2.75f * t - 0.05f, 0.31f + 0.05f * (Noise3(seed, 0.f, t * 5.f) - 0.5f)) * s);
			radii.push_back((0.02f - 0.008f * t) * s);
		}
		Limb(m, staff, radii, 9, seed, 0.6f, 0.f);
	}
	else sleeve({V3(0.22f, 1.58f, 0.f), V3(0.3f, 1.36f, 0.04f), V3(0.29f, 1.14f, 0.12f), V3(0.2f, 0.97f, 0.22f)}, 0.075f, 0.12f);
	return m;
}

// Feather in the plane of `along` and `side`: a pointed blade, `u` for the wing flap.
inline void Feather(Mesh& m, const V3& root, const V3& along, const V3& side, float length, float width, float u0, float u1)
{
	const V3 up = Normalize(Cross(along, side));
	const HRL_uint base = (HRL_uint)m.vertices.size();
	const int seg = 5;
	for (int i = 0; i <= seg; ++i)
	{
		const float t = (float)i / seg, w = width * std::pow(std::max(0.f, 1.f - t * t), 0.5f) * (0.55f + 0.45f * std::min(1.f, t * 3.f));
		const V3 c = root + along * (length * t) - up * (0.05f * length * t * t);
		m.Add(c - side * w, up, u0 + (u1 - u0) * t, 0.f, side);
		m.Add(c + side * w, up, u0 + (u1 - u0) * t, 1.f, side);
	}
	for (int i = 0; i < seg; ++i)
	{
		const HRL_uint a = base + (HRL_uint)i * 2;
		m.Tri(a, a + 1, a + 2);
		m.Tri(a + 1, a + 3, a + 2);
	}
}

// A crow (two sided material). Wings spread, with separate flight feathers and their span in u
// (0.5 at the body); `perched`: wings folded on the back, standing on its legs.
inline Mesh Bird(float span = 0.9f, bool perched = false)
{
	Mesh body;
	// Body, neck, head and beak in one surface, from the tail to the tip of the beak.
	struct Ring { float z, y, w, h; };
	const Ring rings[] = {{-0.20f, 0.000f, 0.004f, 0.004f}, {-0.17f, 0.f, 0.028f, 0.02f}, {-0.09f, -0.004f, 0.055f, 0.048f}, {0.f, -0.008f, 0.066f, 0.062f}, {0.07f, 0.002f, 0.055f, 0.055f},
		{0.115f, 0.022f, 0.038f, 0.040f}, {0.15f, 0.036f, 0.037f, 0.038f}, {0.185f, 0.036f, 0.028f, 0.028f}, {0.205f, 0.030f, 0.014f, 0.016f}, {0.235f, 0.026f, 0.009f, 0.012f}, {0.268f, 0.016f, 0.001f, 0.002f}};
	const int count = (int)(sizeof(rings) / sizeof(rings[0])), sides = 16;
	for (int i = 0; i < count; ++i)
		for (int j = 0; j <= sides; ++j)
		{
			const float a = (float)(j % sides) / sides * 2.f * kPi;
			body.Add(V3(std::cos(a) * rings[i].w, rings[i].y + std::sin(a) * rings[i].h, rings[i].z), V3(std::cos(a), std::sin(a), 0.f), 0.5f, 0.f, V3(-std::sin(a), std::cos(a), 0.f));
		}
	for (int i = 0; i + 1 < count; ++i)
		for (int j = 0; j < sides; ++j)
		{
			const HRL_uint a = (HRL_uint)(i * (sides + 1) + j), b = a + (HRL_uint)sides + 1;
			body.Tri(a, a + 1, b);
			body.Tri(a + 1, b + 1, b);
		}
	SmoothNormals(body, 0, 0);
	for (int f = -3; f <= 3; ++f) // tail
	{
		const float a = (perched ? 0.05f : 0.11f) * (float)f;
		Feather(body, V3(0.006f * (float)f, 0.002f * (float)(3 - std::abs(f)), -0.13f), Normalize(V3(std::sin(a), 0.f, -std::cos(a))), Normalize(V3(std::cos(a), 0.f, std::sin(a))),
			0.21f - 0.008f * (float)std::abs(f), 0.018f, 0.5f, 0.5f);
	}
	for (int side = -1; side <= 1; side += 2)
	{
		const float sx = (float)side;
		if (perched)
		{
			for (int f = 0; f < 7; ++f)
			{
				const float t = (float)f / 6.f;
				Feather(body, V3(sx * (0.058f - 0.012f * t), 0.045f - 0.05f * t, 0.07f - 0.05f * t), Normalize(V3(-sx * 0.13f, -0.04f + 0.03f * t, -1.f)), V3(sx * 0.35f, -0.94f, 0.f), 0.30f - 0.09f * t, 0.026f, 0.5f, 0.5f);
			}
			const V3 hip(sx * 0.028f, -0.05f, -0.01f), foot(sx * 0.034f, -0.15f, 0.02f);
			body.Append(Tube({hip, Lerp(hip, foot, 0.5f) + V3(0.f, 0.f, -0.015f), foot}, {0.012f, 0.006f, 0.005f}, 6));
			for (int toe = -1; toe <= 1; ++toe) body.Append(Tube({foot, foot + V3(0.02f * (float)toe, -0.004f, 0.045f)}, {0.005f, 0.003f}, 5));
			continue;
		}
		const float half = span * 0.5f;
		auto u = [&](float x) { return 0.5f + 0.5f * sx * std::min(1.f, x / half); };
		// Arm, then coverts and flight feathers along it.
		body.Append(Tube({V3(sx * 0.03f, 0.02f, 0.05f), V3(sx * half * 0.4f, 0.03f, 0.085f), V3(sx * half * 0.68f, 0.025f, 0.05f)}, {0.022f, 0.014f, 0.006f}, 8));
		for (size_t v = body.vertices.size(); v-- > 0;)
		{
			HRL_Vertex3D& p = body.vertices[v];
			if (p.position[0] * sx > 0.08f && p.uv[0] <= 1.f) p.uv[0] = u(p.position[0] * sx);
		}
		for (int row = 0; row < 2; ++row)
			for (int f = 0; f < 17; ++f)
			{
				const float t = (float)f / 16.f, x = half * (0.08f + 0.60f * std::min(1.f, t * 1.35f));
				const float fan = std::max(0.f, (t - 0.45f) / 0.55f) * 1.32f; // primaries open like fingers
				const V3 along = Normalize(V3(sx * std::sin(fan), 0.f, -std::cos(fan)));
				const float l = (0.155f + 0.17f * std::max(0.f, t - 0.35f)) * (row ? 0.5f : 1.f) * span / 0.9f;
				Feather(body, V3(sx * x, 0.026f + 0.006f * (float)row, 0.075f - 0.05f * std::max(0.f, t - 0.6f)), along, Normalize(V3(std::cos(fan), 0.f, sx * std::sin(fan))) * sx,
					l, 0.0175f, u(x), u(x + std::sin(fan) * l));
			}
	}
	return body;
}

// Dream catcher: ring, spiral web, beads and hanging feathers. Hangs from (0, 0, 0).
inline Mesh DreamCatcher(float radius)
{
	Mesh m;
	std::vector<V3> ring;
	std::vector<float> rr;
	for (int i = 0; i <= 48; ++i)
	{
		const float a = (float)i / 48.f * 2.f * kPi;
		ring.push_back(V3(std::cos(a) * radius, -0.25f - radius + std::sin(a) * radius, 0.f));
		rr.push_back(radius * 0.05f);
	}
	m.Append(Tube(ring, rr, 6, false, false));
	std::vector<V3> spiral;
	std::vector<float> sr;
	for (int i = 0; i <= 160; ++i)
	{
		const float t = (float)i / 160.f, a = t * 2.f * kPi * 4.5f, r = radius * (0.95f - 0.85f * t);
		spiral.push_back(V3(std::cos(a) * r, -0.25f - radius + std::sin(a) * r, 0.f));
		sr.push_back(radius * 0.012f);
	}
	m.Append(Tube(spiral, sr, 4));
	m.Append(Tube({V3(0, 0, 0), V3(0, -0.25f, 0)}, {0.006f, 0.006f}, 4));
	for (int f = -1; f <= 1; ++f)
	{
		const V3 top(f * radius * 0.6f, -0.25f - radius - std::sqrt(std::max(0.f, radius * radius - (f * radius * 0.6f) * (f * radius * 0.6f))), 0.f);
		const float len = 0.18f + 0.06f * (f == 0);
		m.Append(Tube({top, top + V3(0, -len, 0)}, {0.004f, 0.004f}, 4));
		m.Append(Ellipsoid(top + V3(0, -len * 0.45f, 0), V3(0.012f, 0.012f, 0.012f), 5, 6));
		m.Append(Ellipsoid(top + V3(0, -len - 0.08f, 0), V3(0.022f, 0.09f, 0.006f), 6, 8));
	}
	return m;
}
} // namespace geo
