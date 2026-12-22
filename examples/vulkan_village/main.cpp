// HRL example: a Mediterranean fishing village around a cove, with scanned
// materials (lime wash, clay tiles, cobbles, dry stone) and scanned objects.
// See examples/common/example_app.hpp for the options and the controls.
//
//   * about 300 houses with real openings, louvred shutters, balconies, gutters (houses.hpp);
//   * materials aged by run time surface functions: rain, bare stones, lichen (materials.hpp);
//   * a sea that shows its bottom and mirrors the village (ray traced reflections);
//   * trees, rocks and flower pots: scans drawn as foliage (GPU culling, LODs, impostors).
//
//   python examples/fetch_assets.py       (once: downloads the models)
//   hrl_vulkan_village [--view 1..5]
#include "houses.hpp"
#include "materials.hpp"

using namespace example;
using namespace village;


namespace
{
struct View { float x, y, z, pitch, yaw; };
View LookAt(V3 eye, V3 target)
{
	const V3 d = Normalize(target - eye);
	return {eye.x, eye.y, eye.z, std::asin(d.y) * 180.f / village::kPi, std::atan2(d.z, d.x) * 180.f / village::kPi};
}
constexpr int kViewCount = 5;
View Viewpoint(int i)
{
	switch (i)
	{
	case 2: return LookAt({-20.f, 5.f, 8.f}, {8.f, 7.f, -34.f});     // above the water, from the west
	case 3: return LookAt({8.7f, 3.0f, -0.6f}, {-3.f, 6.2f, -34.f});  // end of the pier
	case 4: return LookAt({4.6f, 2.95f, -22.4f}, {-7.5f, 3.9f, -33.f}); // on the piazza
	case 5: return LookAt({62.f, 46.f, 74.f}, {-6.f, 8.f, -34.f});   // high above the bay
	default: return LookAt({-6.f, 3.2f, 34.f}, {1.f, 12.f, -36.f});  // from the sea
	}
}

// The walls are made of separate faces, already few: no automatic LOD.
HRL_id AddMesh(HRL_id scene, const village::MeshData& mesh, HRL_id material)
{
	const HRL_id id = HRL_CreateMesh3D(scene, mesh.vertices.data(), mesh.vertices.size(), mesh.indices.data(), mesh.indices.size());
	HRL_SetMeshMaterial(id, material);
	HRL_SetMeshLODAutomatic(id, HRL_FALSE);
	return id;
}

void AddMeshes(HRL_id scene, const MeshSet& set, Materials& mats)
{
	for (const auto& [key, mesh] : set.parts)
		if (!mesh.indices.empty()) AddMesh(scene, mesh, mats.Get(key / P_COUNT, key % P_COUNT));
}

int BlockOf(float x, float z) { return std::clamp((int)((ToPolar(x, z).theta / village::kPi + 1.f) * 4.f), 0, 7); }

// Rows of houses along the contour lines, facing the cove.
void BuildVillage(World& w)
{
	uint32_t seed = 1000;
	auto house = [&](const Frame& f, const HouseParams& hp)
	{
		BuildHouse(w, w.blocks[BlockOf(f.origin.x, f.origin.z)], f, hp, seed * 31u);
		++w.houses;
	};
	for (int row = 0; row < 10; ++row)
	{
		const float d = 6.f + (float)row * 8.6f, maxDeg = VillageEdgeDeg(d);
		float theta = -maxDeg * village::kPi / 180.f + Hash2(row, 7) * 0.02f;
		while (theta < maxDeg * village::kPi / 180.f)
		{
			Rng r(seed++);
			const float width = r.R(4.4f, 7.4f), gap = r.P(0.12f) ? r.R(1.8f, 3.f) : r.R(0.f, 0.25f);
			const float dTheta = (width + gap) / (ShoreRadius(theta) + d), tc = theta + dTheta * 0.5f;
			theta += dTheta;
			const float deg = tc * 180.f / village::kPi, dd = d + r.R(-1.2f, 1.2f);
			V3 front = FromPolar(tc, dd);
			if (InPiazza(front.x, front.z, 2.f) || (BeachMask(deg) > 0.2f && dd < 22.f) || VillageMask(deg) < 0.6f) continue;
			// Towards the middle of the cove, a little towards the open sea.
			const float fx = kCoveX - front.x, fz = kCoveZ + 30.f - front.z, a = r.R(-0.08f, 0.08f);
			front.y = TerrainHeight(front.x, front.z);
			if (front.y < 0.6f) continue;
			house(Frame::Facing(front, fx * std::cos(a) - fz * std::sin(a), fx * std::sin(a) + fz * std::cos(a)),
				{width, r.R(5.5f, 9.f), r.R(7.5f, 14.5f) + (r.P(0.15f) ? 3.f : 0.f) + (row == 0 ? 2.f : 0.f)});
		}
	}
	// Around the piazza, at its level (they hide the slope behind it).
	auto line = [&](float x0, float z0, float x1, float z1, float fx, float fz)
	{
		const float len = std::sqrt((x1 - x0) * (x1 - x0) + (z1 - z0) * (z1 - z0));
		for (float t = 0.f; t < len - 3.f;)
		{
			Rng r(seed++);
			const float width = std::min(r.R(4.5f, 6.5f), len - t), c = (t + width * 0.5f) / len;
			house(Frame::Facing({x0 + (x1 - x0) * c, kPiazzaY, z0 + (z1 - z0) * c}, fx, fz), {width, r.R(8.f, 10.f), r.R(12.f, 16.f)});
			t += width;
		}
	};
	line(kPiazzaX0, kPiazzaZ0, kPiazzaX1, kPiazzaZ0, 0.f, 1.f);
	line(kPiazzaX0, kPiazzaZ1 - 1.f, kPiazzaX0, kPiazzaZ0 + 0.2f, 1.f, 0.f);
	line(kPiazzaX1, kPiazzaZ0 + 0.2f, kPiazzaX1, kPiazzaZ1 - 1.f, -1.f, 0.f);

	// The bell tower: openings on its four sides.
	const V3 p{-22.f, TerrainHeight(-22.f, -48.f), -48.f};
	MeshSet& set = w.blocks[BlockOf(p.x, p.z)];
	for (int s = 0; s < 4; ++s)
	{
		const float a = (float)s * village::kPi * 0.5f + 0.1f;
		Frame f = Frame::Facing(p, std::sin(a), std::cos(a));
		f.origin = f.Point({0.f, 0.f, 2.2f});
		Builder b{set, f};
		std::vector<Opening> holes = {{-0.35f, 9.f, 0.35f, 10.6f}, {-0.35f, 14.f, 0.35f, 15.6f}, {-1.45f, 19.4f, -0.2f, 22.6f}, {0.2f, 19.4f, 1.45f, 22.6f}};
		Wall(b, -2.2f, -6.f, 2.2f, 24.f, holes, 0.45f, S_PLASTER, P_CREAM);
		for (const Opening& o : holes)
		{
			b.Quad({o.x0, o.y0, -0.45f}, {o.x1, o.y0, -0.45f}, {o.x1, o.y1, -0.45f}, {o.x0, o.y1, -0.45f}, {0, 0, 1}, S_IRON);
			b.Box({o.x0 - 0.1f, o.y0 - 0.1f, -0.1f}, {o.x1 + 0.1f, o.y0, 0.1f}, S_TRIM, P_NONE, F_ALL);
			if (o.y0 > 18.f)
				for (float y = o.y0 + 0.1f; y < o.y1; y += 0.16f) b.Quad({o.x0, y, -0.12f}, {o.x1, y, -0.12f}, {o.x1, y + 0.1f, -0.3f}, {o.x0, y + 0.1f, -0.3f}, {0, 1, 1}, S_PAINT, P_BROWN);
		}
		for (float y : {12.4f, 18.f, 23.6f}) b.Box({-2.35f, y, -0.3f}, {2.35f, y + 0.3f, 0.15f}, S_TRIM, P_WHITE, F_ALL);
		const V3 tri[3] = {{-2.5f, 23.9f, 0.3f}, {2.5f, 23.9f, 0.3f}, {0.f, 27.6f, -2.2f}};
		b.Poly(tri, 3, {0.f, 1.f, 1.f}, S_ROOF, P_TILE);
	}
	Builder b{set, Frame{}};
	b.Lathe(p + V3{0.f, 27.4f, 0.f}, {{0.f, 0.f}, {0.16f, 0.1f}, {0.2f, 0.26f}, {0.12f, 0.42f}, {0.f, 0.46f}}, 12, S_IRON);
	b.Bar(p + V3{0.f, 27.8f, 0.f}, p + V3{0.f, 28.8f, 0.f}, 0.03f, 6, S_IRON);
	b.Bar(p + V3{-0.3f, 28.5f, 0.f}, p + V3{0.3f, 28.5f, 0.f}, 0.03f, 6, S_IRON);
}

void Parasol(MeshSet& set, V3 base, int paint, float radius = 1.35f)
{
	Builder b{set, Frame{}};
	b.Lathe(base, {{0.f, 0.06f}, {0.26f, 0.06f}, {0.26f, 0.f}}, 16, S_TRIM);
	b.Bar(base, base + V3{0.f, 2.62f, 0.f}, 0.022f, 8, S_WOOD);
	const int sides = 8;
	auto at = [&](int k, float r, float y) { const float a = (float)k / sides * 2.f * village::kPi; return base + V3{std::cos(a) * r, y, std::sin(a) * r}; };
	for (int k = 0; k < sides; ++k)
	{
		const V3 out = at(k, 1.f, 0.f) + at(k + 1, 1.f, 0.f) - base * 2.f;
		const float edge = 2.12f, mid = 2.42f; // the cloth is tight between the ribs
		const V3 cap[3] = {base + V3{0.f, 2.6f, 0.f}, at(k, radius * 0.5f, mid), at(k + 1, radius * 0.5f, mid)};
		b.Poly(cap, 3, out + V3{0.f, 3.f, 0.f}, S_CLOTH, paint);
		b.Quad(at(k, radius * 0.5f, mid), at(k + 1, radius * 0.5f, mid), at(k + 1, radius, edge), at(k, radius, edge), out + V3{0.f, 3.f, 0.f}, S_CLOTH, paint);
		b.Quad(at(k, radius, edge), at(k + 1, radius, edge), at(k + 1, radius, edge - 0.16f), at(k, radius, edge - 0.16f), out, S_CLOTH, paint);
		b.Bar(at(k, radius, edge - 0.01f), at(k, radius * 0.5f, mid - 0.01f), 0.007f, 4, S_WOOD);
	}
}

void BuildHarbour(World& w, MeshSet& set)
{
	Builder b{set, Frame{}};
	// Piazza, quay and pier: cobbles, dry stone walls, a kerb of cut stones.
	b.Box({kPiazzaX0, -4.f, kPiazzaZ0 - 3.f}, {kPiazzaX1, kPiazzaY, kPiazzaZ1}, S_STONE, P_NONE, F_FRONT | F_LEFT | F_RIGHT);
	b.Box({kPiazzaX0, -4.f, kPiazzaZ0 - 3.f}, {kPiazzaX1, kPiazzaY, kPiazzaZ1}, S_PAVING, P_NONE, F_TOP);
	b.Box({6.f, -4.f, kPiazzaZ1}, {10.f, kPiazzaY, 4.f}, S_STONE, P_NONE, F_FRONT | F_LEFT | F_RIGHT);
	b.Box({6.f, -4.f, kPiazzaZ1}, {10.f, kPiazzaY, 4.f}, S_PAVING, P_NONE, F_TOP);
	auto kerb = [&](V3 a, V3 c) { b.Box(a, c, S_TRIM, P_NONE, F_ALL); };
	kerb({kPiazzaX0, kPiazzaY - 0.2f, kPiazzaZ1 - 0.4f}, {6.f, kPiazzaY + 0.04f, kPiazzaZ1 + 0.06f});
	kerb({10.f, kPiazzaY - 0.2f, kPiazzaZ1 - 0.4f}, {kPiazzaX1, kPiazzaY + 0.04f, kPiazzaZ1 + 0.06f});
	kerb({5.94f, kPiazzaY - 0.2f, kPiazzaZ1}, {6.36f, kPiazzaY + 0.04f, 4.06f});
	kerb({9.64f, kPiazzaY - 0.2f, kPiazzaZ1}, {10.06f, kPiazzaY + 0.04f, 4.06f});
	kerb({6.36f, kPiazzaY - 0.2f, 3.64f}, {9.64f, kPiazzaY + 0.04f, 4.06f});
	const std::vector<std::pair<float, float>> bollard = {{0.2f, 0.f}, {0.2f, 0.05f}, {0.12f, 0.08f}, {0.105f, 0.36f}, {0.17f, 0.42f}, {0.18f, 0.49f}, {0.1f, 0.55f}, {0.f, 0.56f}};
	for (float x : {-12.f, -6.f, 0.f}) b.Lathe({x, kPiazzaY + 0.04f, kPiazzaZ1 - 0.2f}, bollard, 14, S_IRON);
	for (float z : {-14.f, -7.f, 0.f}) b.Lathe({9.85f, kPiazzaY + 0.04f, z}, bollard, 14, S_IRON);
	for (int i = 0; i < 7; ++i) // steps down to the water
		b.Box({-15.5f + (float)i * 0.4f, -2.f, kPiazzaZ1 + 0.06f}, {-15.1f + (float)i * 0.4f, kPiazzaY - (float)i * 0.24f, kPiazzaZ1 + 1.3f}, S_TRIM);
	// Fountain.
	const V3 f{0.f, kPiazzaY, -27.f};
	b.Lathe(f, {{2.6f, 0.f}, {2.6f, 0.14f}, {2.3f, 0.14f}, {2.24f, 0.2f}, {2.2f, 0.5f}, {2.32f, 0.56f}, {2.32f, 0.64f}, {2.0f, 0.64f}, {1.96f, 0.1f}, {0.f, 0.1f}}, 48, S_TRIM);
	b.Lathe(f, {{1.97f, 0.52f}, {0.f, 0.52f}}, 48, S_GLASS, P_ROOM);
	b.Lathe(f, {{0.34f, 0.1f}, {0.34f, 0.62f}, {0.2f, 0.7f}, {0.15f, 1.0f}, {0.22f, 1.18f}, {0.5f, 1.26f}, {0.85f, 1.42f}, {0.88f, 1.5f}, {0.8f, 1.5f}, {0.5f, 1.4f}, {0.14f, 1.4f},
		{0.11f, 1.75f}, {0.17f, 1.85f}, {0.36f, 1.95f}, {0.4f, 2.02f}, {0.1f, 1.98f}, {0.07f, 2.2f}, {0.12f, 2.3f}, {0.f, 2.42f}}, 40, S_TRIM);
	b.Lathe(f, {{0.8f, 1.47f}, {0.f, 1.47f}}, 32, S_GLASS, P_ROOM);
	// Cafe.
	const Frame world{};
	const int cloths[] = {P_CLOTH_SAND, P_CLOTH_WHITE, P_CLOTH_SAND, P_CLOTH_RED};
	for (int i = 0; i < 5; ++i)
	{
		const V3 t{-12.f + (float)i * 2.7f, kPiazzaY, -30.6f + (float)(i % 2) * 1.5f};
		w.Add(PR_TABLE, world, t, (float)i * 71.f);
		if (i % 2 == 0) Parasol(set, t + V3{0.75f, 0.f, -0.75f}, cloths[i % 4]);
	}
	for (const V3 p : {V3{-9.f, 0.f, -21.5f}, V3{3.5f, 0.f, -21.5f}, V3{6.6f, 0.f, -11.f}, V3{6.6f, 0.f, 1.f}, V3{13.5f, 0.f, -23.f}, V3{-14.f, 0.f, -25.f}})
		w.Add(PR_LAMP, world, {p.x, kPiazzaY, p.z}, 90.f);
	for (const V3 p : {V3{9.1f, 0.f, -18.2f}, V3{9.2f, 0.f, -17.3f}, V3{8.4f, 0.f, -17.9f}, V3{-13.4f, 0.f, -21.6f}, V3{-12.7f, 0.f, -21.9f}}) w.Add(PR_BARREL, world, {p.x, kPiazzaY, p.z}, p.x * 80.f);
	for (const V3 p : {V3{9.0f, 0.f, -4.2f}, V3{9.1f, 0.f, -3.6f}, V3{1.8f, 0.f, -21.2f}, V3{2.8f, 0.f, -21.4f}, V3{9.2f, 0.f, -11.f}}) w.Add(PR_CRATE, world, {p.x, kPiazzaY, p.z}, p.z * 13.f);
	w.Add(PR_CRATE, world, {9.05f, kPiazzaY + 0.33f, -3.9f}, 12.f);
	Rng r(5);
	for (float a = 0.f; a < 6.2f; a += 0.785f) w.Add(PR_POT, world, f + V3{std::cos(a) * 3.0f, 0.f, std::sin(a) * 3.0f}, r.R(0.f, 360.f), r.R(0.7f, 0.95f));
	for (float x : {-15.f, -10.f, -5.f, 5.f, 10.f, 15.f}) w.Add(PR_POT, world, {x, kPiazzaY, kPiazzaZ0 + 0.5f}, r.R(0.f, 360.f), r.R(0.9f, 1.2f));

	// Quays along the first row of houses.
	const float step = 1.6f * village::kPi / 180.f;
	for (float th = -66.f * village::kPi / 180.f; th < 66.f * village::kPi / 180.f; th += step)
	{
		const float tc = th + step * 0.5f;
		if (BeachMask(tc * 180.f / village::kPi) > 0.05f) continue;
		const V3 p = FromPolar(th, -0.6f), q = FromPolar(th + step, -0.6f), s = FromPolar(th + step, 7.5f), t = FromPolar(th, 7.5f), mid = FromPolar(tc, 3.f);
		if (InPiazza(mid.x, mid.z, 1.5f)) continue;
		const V3 ref = FromPolar(tc, 6.f), up{0.f, TerrainHeight(ref.x, ref.z) - 0.06f, 0.f}, down{0.f, -3.f, 0.f}, out = V3{kCoveX, 0.f, kCoveZ} - mid;
		b.Quad(p + up, q + up, s + up, t + up, {0, 1, 0}, S_PAVING);
		b.Quad(p + down, q + down, q + up, p + up, out, S_STONE);
		b.Quad(p + down, t + down, t + up, p + up, p - q, S_STONE);
		b.Quad(q + down, s + down, s + up, q + up, q - p, S_STONE);
	}
	// The beach.
	const int colours[] = {P_CLOTH_RED, P_CLOTH_BLUE, P_CLOTH_SAND, P_CLOTH_GREEN, P_CLOTH_WHITE};
	for (int i = 0; i < 9; ++i)
	{
		const V3 at = FromPolar(r.R(24.f, 42.f) * village::kPi / 180.f, r.R(7.f, 16.f));
		const float y = TerrainHeight(at.x, at.z);
		Parasol(set, {at.x, y - 0.1f, at.z}, colours[i % 5]);
	}
}

// Rowing boat along +X: a clinker hull with an inside, ribs, benches and oars.
void BuildBoat(MeshSet& set, float L, float B, int hull, uint32_t seed)
{
	Rng r(seed);
	Builder b{set, Frame{}};
	const int stations = 22, strakes = 7;
	auto half = [&](float t) { return B * 0.5f * std::pow(std::max(0.f, std::sin(village::kPi * (0.14f + 0.86f * t))), 0.6f); };
	auto sheer = [&](float t) { const float e = 2.f * t - 1.f; return 0.36f + 0.2f * e * e + 0.12f * std::max(0.f, e); };
	auto point = [&](float t, float a, float inset) // a: 0 rail, 1 keel
	{
		const float phi = a * village::kPi * 0.5f, keel = 0.62f * (0.6f + 0.4f * std::sin(village::kPi * t));
		return V3{(t - 0.5f) * L, sheer(t) - (keel - inset) * std::pow(std::max(0.f, std::sin(phi)), 0.8f), std::max(0.f, half(t) - inset) * std::pow(std::max(0.f, std::cos(phi)), 0.75f)};
	};
	auto surface = [&](float side, float inset, int surf, int paint, bool clinker)
	{
		village::MeshData& m = set.Part(surf, paint);
		for (int j = 0; j < strakes; ++j)
		{
			const HRL_uint base = (HRL_uint)m.vertices.size();
			for (int i = 0; i <= stations; ++i)
				for (int e = 0; e < 2; ++e)
				{
					const float t = (float)i / stations, a = (float)(j + e) / strakes, d = 0.01f;
					V3 p = point(t, a, inset), pt = point(std::min(1.f, t + d), a, inset) - point(std::max(0.f, t - d), a, inset),
						pa = point(t, std::min(1.f, a + d), inset) - point(t, std::max(0.f, a - d), inset);
					V3 n = Normalize(Cross(pt, pa) * -1.f);
					if (n.z < 0.f || (std::abs(n.z) < 1e-4f && n.y > 0.f)) n = -n;
					if (inset > 0.f) n = -n;
					if (clinker && e == 1) p = p + n * 0.014f; // each strake covers the next one
					p.z *= side; n.z *= side; pt.z *= side;
					m.vertices.push_back(MakeVertex(p, n, t * L, a * 1.1f, Normalize(pt)));
				}
			for (int i = 0; i < stations; ++i)
			{
				const HRL_uint q = base + (HRL_uint)i * 2;
				const bool flip = (side < 0.f) != (inset > 0.f);
				if (flip) m.indices.insert(m.indices.end(), {q, q + 2, q + 1, q + 1, q + 2, q + 3});
				else m.indices.insert(m.indices.end(), {q, q + 1, q + 2, q + 1, q + 3, q + 2});
			}
		}
	};
	const int inside = r.P(0.5f) ? P_BOAT_WHITE : P_NONE;
	const int rail = r.P(0.5f) ? P_NONE : (hull == P_BOAT_WHITE ? P_BOAT_BLUE : P_BOAT_WHITE);
	for (float side : {-1.f, 1.f})
	{
		surface(side, 0.f, S_PAINT, hull, true);
		surface(side, 0.035f, inside == P_NONE ? S_WOOD : S_PAINT, inside, false);
		for (int i = 0; i < stations; ++i)
		{
			V3 p = point((float)i / stations, 0.f, 0.015f), q = point((float)(i + 1) / stations, 0.f, 0.015f);
			p.z *= side; q.z *= side;
			b.Bar(p + V3{0.f, 0.01f, 0.f}, q + V3{0.f, 0.01f, 0.f}, 0.036f, 8, rail == P_NONE ? S_WOOD : S_PAINT, rail);
		}
		for (float t = 0.14f; t < 0.92f; t += 0.075f)
			for (int k = 0; k < 6; ++k)
			{
				V3 p = point(t, (float)k / 6.f, 0.05f), q = point(t, (float)(k + 1) / 6.f, 0.05f);
				p.z *= side; q.z *= side;
				b.Bar(p, q, 0.016f, 5, S_WOOD);
			}
		if (r.P(0.7f))
		{
			b.Bar({-L * 0.3f, sheer(0.5f) + 0.02f, side * 0.22f}, {L * 0.26f, sheer(0.5f) + 0.1f, side * 0.34f}, 0.02f, 7, S_WOOD);
			b.Box({L * 0.26f, sheer(0.5f) + 0.085f, side * 0.34f - 0.07f}, {L * 0.26f + 0.6f, sheer(0.5f) + 0.105f, side * 0.34f + 0.07f}, S_WOOD, P_NONE, F_ALL);
		}
	}
	for (float t : {0.24f, 0.5f, 0.74f})
	{
		const float x = (t - 0.5f) * L, y = sheer(t) - 0.17f, w = half(t) * 0.97f - 0.04f;
		b.Box({x - 0.13f, y - 0.03f, -w}, {x + 0.13f, y, w}, S_WOOD, P_NONE, F_ALL, true);
	}
	b.Box({-L * 0.34f, -0.13f, -B * 0.2f}, {L * 0.32f, -0.11f, B * 0.2f}, S_WOOD); // floor boards
}

struct Boat { std::vector<HRL_id> meshes; float x, y, z, phase, amplitude; };
std::vector<Boat> BuildBoats(HRL_id scene, Materials& mats)
{
	std::vector<Boat> floating;
	const int hulls[] = {P_BOAT_WHITE, P_BOAT_BLUE, P_BOAT_WHITE, P_BOAT_RED, P_BOAT_GREEN, P_BOAT_YELLOW, P_BOAT_BLUE};
	uint32_t seed = 9;
	auto add = [&](float x, float y, float z, float yaw, bool afloat)
	{
		Rng r(seed);
		MeshSet set;
		BuildBoat(set, r.R(4.f, 5.4f), r.R(1.5f, 1.8f), hulls[seed % 7], seed);
		++seed;
		const float a = yaw * village::kPi / 180.f, c = std::cos(a), s = std::sin(a);
		Boat boat{{}, x, y, z, r.R(0.f, 6.28f), r.R(0.6f, 1.f)};
		for (auto& [key, mesh] : set.parts)
		{
			for (HRL_Vertex3D& v : mesh.vertices)
				for (float* p : {v.position, v.normal, v.tangent, v.bitangent}) { const float px = p[0], pz = p[2]; p[0] = px * c - pz * s; p[2] = px * s + pz * c; }
			const HRL_id id = AddMesh(scene, mesh, mats.Get(key / P_COUNT, key % P_COUNT));
			HRL_SetMeshLocation(id, x, y, z);
			if (!afloat) HRL_SetMeshRotation(id, 3.f, 0.f, 9.f);
			boat.meshes.push_back(id);
		}
		if (afloat) floating.push_back(boat);
	};
	const V3 spots[] = {{3.9f, 90.f, -12.f}, {12.2f, 80.f, -10.f}, {3.6f, 95.f, -3.f}, {13.f, 100.f, -1.f}, {-6.f, 10.f, -17.6f}, {-11.f, -5.f, -16.8f}, {0.2f, 170.f, -17.4f},
		{-3.f, 60.f, 9.f}, {18.f, 140.f, 12.f}, {-16.f, 30.f, 4.f}, {-15.f, 118.f, 22.f}};
	for (const V3& s : spots) add(s.x, 0.02f, s.z, s.y, true); // y holds the yaw
	for (int i = 0; i < 4; ++i)
	{
		const float th = (27.f + (float)i * 4.f) * village::kPi / 180.f;
		const V3 p = FromPolar(th, 4.f + (float)(i % 2) * 2.f);
		add(p.x, TerrainHeight(p.x, p.z) + 0.3f, p.z, -th * 180.f / village::kPi + 90.f + (float)i * 9.f, false);
	}
	return floating;
}

HRL_FoliageInstance Instance(float x, float y, float z, float yaw, float scale, float pitch = 0.f, float roll = 0.f)
{
	HRL_FoliageInstance i{};
	i.position[0] = x; i.position[1] = y; i.position[2] = z;
	i.rotation[0] = pitch; i.rotation[1] = yaw; i.rotation[2] = roll;
	i.scale = scale;
	return i;
}
using Instances = std::vector<HRL_FoliageInstance>;
void Fill(HRL_id foliage, const Instances& list, float draw, float lod, float impostor, float wind)
{
	HRL_SetFoliageDrawDistance(foliage, draw);
	HRL_SetFoliageLODDistance(foliage, lod);
	HRL_SetFoliageImpostorDistance(foliage, impostor);
	HRL_SetFoliageWindResponse(foliage, wind);
	HRL_AddFoliageInstances(foliage, list.data(), list.size());
}

// The objects of the streets: one instanced kind per scan.
void PlaceProps(HRL_id scene, const World& w)
{
	struct Kind { PropKind kind; const char* model; int leaves; float draw, wind; };
	const Kind kinds[] = {{PR_POT, "potted_plant_01", 3, 70.f, 0.1f}, {PR_PLANTER, "planter_box_01", -1, 90.f, 0.f}, {PR_FLOWERS, "shrub_04", 0, 90.f, 0.1f},
		{PR_TABLE, "outdoor_table_chair_set_01", -1, 120.f, 0.f}, {PR_LAMP, "street_lamp_01", -1, 220.f, 0.f}, {PR_BARREL, "wine_barrel_01", -1, 120.f, 0.f},
		{PR_CRATE, "wooden_crate_01", -1, 120.f, 0.f}};
	for (const Kind& k : kinds)
	{
		HRL_GLTFModel* model = LoadModel(k.model);
		if (!model) continue;
		if (k.leaves >= 0) SetLeafMaterial(model, k.model, (size_t)k.leaves, 0.5f);
		Instances list;
		for (const Prop& p : w.props[k.kind]) list.push_back(Instance(p.at.x, p.at.y, p.at.z, p.yaw, p.scale));
		Fill(FoliageFromModel(scene, model), list, k.draw, 7.f, 0.f, k.wind);
		HRL_FreeGLTF(model);
	}
	if (HRL_GLTFModel* model = LoadModel("lifebuoy")) // on the wall of the pier
	{
		PlaceModel(scene, model, 5.9f, 0.85f, -8.f, -90.f);
		HRL_FreeGLTF(model);
	}
}

size_t BuildRocks(HRL_id scene)
{
	Rng r(4242);
	Instances kinds[4];
	size_t count = 0;
	auto place = [&](float theta, float d, float size)
	{
		const V3 p = FromPolar(theta, d);
		if (InPiazza(p.x, p.z, 3.f) || (p.x > 4.f && p.x < 12.f && p.z > -22.f && p.z < 6.f)) return;
		const float ground = std::max(TerrainHeight(p.x, p.z), -1.6f);
		kinds[r.I(4)].push_back(Instance(p.x, ground - size * 0.28f, p.z, r.R(0.f, 360.f), size, r.R(-18.f, 18.f), r.R(-18.f, 18.f)));
		++count;
	};
	for (float deg = -128.f; deg <= 128.f; deg += r.R(0.9f, 1.9f))
	{
		if (BeachMask(deg) > 0.1f) continue;
		const float th = deg * village::kPi / 180.f, side = Smooth(60.f, 95.f, std::abs(deg));
		place(th, r.R(-2.5f, 0.4f), r.R(1.2f, 2.2f) * (1.f + side));
		if (r.P(0.7f)) place(th + r.R(-0.01f, 0.01f), r.R(-4.5f, -1.5f), r.R(0.8f, 1.7f) * (1.f + side * 0.7f));
		if (side > 0.1f && r.P(0.8f)) place(th, r.R(1.f, 7.f), r.R(1.6f, 3.6f) * (1.f + side));
	}
	for (int i = 0; i < 110; ++i) // headlands
		place((r.P(0.5f) ? 1.f : -1.f) * r.R(82.f, 135.f) * village::kPi / 180.f, r.R(-4.f, 16.f), r.R(2.f, 5.5f));
	const char* names[4] = {"namaqualand_boulder_03", "namaqualand_boulder_05", "namaqualand_boulder_06", "boulder_01"};
	const float unit[4] = {0.8f, 1.6f, 1.6f, 1.1f}; // scans of different sizes
	for (int k = 0; k < 4; ++k)
		if (HRL_GLTFModel* model = LoadModel(names[k]))
		{
			HRL_GLTFPrimitive p;
			if (HRL_GetGLTFPrimitive(model, 0, &p)) HRL_MaterialSetVec3(p.material, "TintColor", 0.95f, 0.98f, 1.02f);
			for (HRL_FoliageInstance& i : kinds[k]) i.scale *= unit[k];
			Fill(FoliageFromModel(scene, model), kinds[k], 600.f, 14.f, 0.f, 0.f);
			HRL_FreeGLTF(model);
		}
	return count;
}

// Holm oaks and scrub (macchia) on the hills.
size_t BuildTrees(HRL_id scene)
{
	Instances trees, scrub;
	const float half = kLandSize * 0.5f - 4.f, cell = 4.6f;
	for (float z = kLandCenterZ - half; z < kLandCenterZ + half; z += cell)
		for (float x = -half; x < half; x += cell)
		{
			const int ix = (int)std::floor(x / cell), iz = (int)std::floor(z / cell);
			const float jx = x + (Hash2(ix, iz * 3) - 0.5f) * cell, jz = z + (Hash2(ix * 5, iz) - 0.5f) * cell;
			const float h = TerrainHeight(jx, jz);
			if (h < 2.5f) continue;
			const Polar p = ToPolar(jx, jz);
			const float deg = p.theta * 180.f / village::kPi, roll = Hash2(ix * 13, iz * 17), size = Hash2(iz, ix);
			const bool inVillage = std::abs(deg) < VillageEdgeDeg(p.d) + 2.f && p.d > -2.f && p.d < 90.f;
			if (inVillage || (BeachMask(deg) > 0.1f && p.d < 28.f) || TerrainNormal(jx, jz).y < 0.7f) continue;
			const float forest = ForestDensity(jx, jz);
			if (roll < 0.08f + 0.88f * forest) trees.push_back(Instance(jx, h - 0.2f, jz, roll * 2520.f, 1.7f + 1.4f * size));
			else if (p.r < 260.f && size < 0.6f) scrub.push_back(Instance(jx, h - 0.05f, jz, roll * 2520.f, 0.8f + 1.3f * size));
		}
	if (HRL_GLTFModel* model = LoadModel("island_tree_02"))
	{
		SetLeafMaterial(model, "island_tree_02", 1, 0.5f);
		Fill(FoliageFromModel(scene, model), trees, 900.f, 9.f, 30.f, 0.3f);
		HRL_FreeGLTF(model);
	}
	if (HRL_GLTFModel* model = LoadModel("shrub_02"))
	{
		SetLeafMaterial(model, "shrub_02", 0, 0.5f);
		Fill(FoliageFromModel(scene, model, "shrub_02_a"), scrub, 260.f, 12.f, 40.f, 0.3f);
		HRL_FreeGLTF(model);
	}
	return trees.size() + scrub.size();
}

// Flat: the waves are in the normals, so the rays start exactly on the surface.
void BuildSea(HRL_id scene, HRL_id material)
{
	MeshSet set;
	const float edge = 6000.f;
	Builder{set, Frame{}}.Quad({-edge, 0, -edge}, {edge, 0, -edge}, {edge, 0, edge}, {-edge, 0, edge}, {0, 1, 0}, 0, 0);
	AddMesh(scene, set.Part(0, 0), material);
}

void Build(App& app, int view)
{
	CreateScene(app, "kloofendal_48d_partly_cloudy_puresky", 48.f);
	HRL_SetCameraNearPlane(app.camera.id, 0.1f);
	HRL_SetCameraFarPlane(app.camera.id, 6000.f);
	app.speed = 5.f;
	// The afternoon sun, from the sea and the left. The sky turns with it.
	const float sunYaw = -52.f;
	HRL_SetSkySphereRotation(app.scene, 0.f, sunYaw - 38.f, 0.f);
	const HRL_id sun = HRL_CreateLight(app.scene, HRL_DIRECTIONAL_LIGHT);
	HRL_SetLightRotation(sun, -34.f, sunYaw, 0.f);
	HRL_SetLightColor(sun, 1.f, 0.89f, 0.73f);
	HRL_SetLightIntensity(sun, 13.f);
	HRL_SetLightCastShadows(sun, HRL_TRUE);
	HRL_SetLightShadowResolution(sun, 4096);
	HRL_Vulkan_SetShadowDistance(220.f);
	HRL_SetFogEnabled(app.scene, HRL_TRUE);
	HRL_SetFogMode(app.scene, HRL_FOG_EXPONENTIAL);
	HRL_SetFogColor(app.scene, 0.36f, 0.46f, 0.60f);
	HRL_SetFogDensity(app.scene, 0.0009f);
	HRL_SetAmbientOcclusionEnabled(app.scene, HRL_TRUE);

	Materials mats;
	mats.Create();
	std::vector<float> heights((size_t)kLandSamples * kLandSamples);
	for (int j = 0; j < kLandSamples; ++j)
		for (int i = 0; i < kLandSamples; ++i)
			heights[(size_t)j * kLandSamples + (size_t)i] = TerrainHeight(((float)i / (float)(kLandSamples - 1) - 0.5f) * kLandSize,
				((float)j / (float)(kLandSamples - 1) - 0.5f) * kLandSize + kLandCenterZ);
	const HRL_id land = HRL_CreateLandscapeFromHeights(app.scene, heights.data(), (HRL_uint)kLandSamples, (HRL_uint)kLandSamples);
	HRL_SetLandscapeSize(land, kLandSize, kLandSize);
	HRL_SetLandscapePosition(land, 0.f, 0.f, kLandCenterZ);
	HRL_SetLandscapeUVScale(land, kLandSize / 3.f, kLandSize / 3.f);
	HRL_SetLandscapeMaterial(land, GroundMaterial(mats));
	BuildSea(app.scene, SeaMaterial(mats));

	World world;
	BuildVillage(world);
	MeshSet harbour;
	BuildHarbour(world, harbour);
	size_t triangles = 0;
	for (const MeshSet& b : world.blocks)
	{
		AddMeshes(app.scene, b, mats);
		for (const auto& part : b.parts) triangles += part.second.indices.size() / 3;
	}
	AddMeshes(app.scene, harbour, mats);
	const std::vector<Boat> boats = BuildBoats(app.scene, mats);
	PlaceProps(app.scene, world);
	const size_t rocks = BuildRocks(app.scene), plants = BuildTrees(app.scene);
	HRL_SetWind(app.scene, 1.f, 0.3f, 0.3f, 0.5f);
	std::printf("houses %zu (%.1f M triangles), rocks %zu, trees and shrubs %zu\n", world.houses, (double)triangles / 1e6, rocks, plants);

	const View v = Viewpoint(view);
	app.camera.x = v.x; app.camera.y = v.y; app.camera.z = v.z; app.camera.pitch = v.pitch; app.camera.yaw = v.yaw;
	app.update = [boats, time = 0.f](float dt) mutable
	{
		time += dt;
		for (const Boat& b : boats) // they bob and roll on the waves
		{
			const float t = time * 1.3f + b.phase;
			for (HRL_id mesh : b.meshes)
			{
				HRL_SetMeshLocation(mesh, b.x, b.y + 0.04f * std::sin(t) * b.amplitude, b.z);
				HRL_SetMeshRotation(mesh, 1.6f * std::sin(t * 0.8f + 1.f) * b.amplitude, 0.f, 2.4f * std::sin(t * 0.9f) * b.amplitude);
			}
		}
	};

	HRL_MaterialSetInt(app.post, "autoExposure", 1);
	HRL_MaterialSetInt(app.post, "toneMapper", 1); // AgX
	HRL_MaterialSetFloat(app.post, "exposure", 0.75f);
	HRL_MaterialSetFloat(app.post, "saturation", 1.14f);
	HRL_MaterialSetFloat(app.post, "contrast", 1.12f);
	HRL_MaterialSetFloat(app.post, "bloomStrength", 0.35f);
	HRL_MaterialSetFloat(app.post, "sharpenStrength", 0.3f);
}
} // namespace

int main(int argc, char** argv)
{
	int view = 1;
	std::vector<char*> args; // --view is an option of this example only
	for (int i = 0; i < argc; ++i)
	{
		if (std::string(argv[i]) == "--view" && i + 1 < argc) view = std::clamp(std::atoi(argv[++i]), 1, kViewCount);
		else args.push_back(argv[i]);
	}
	return Run((int)args.size(), args.data(), "HRL Vulkan - Village", [view](App& app) { Build(app, view); });
}
