// HRL example "Village": the cove. Shared by the landscape, the houses, the
// trees, the rocks and the depth of the water.
#ifndef HRL_VILLAGE_TERRAIN_HPP
#define HRL_VILLAGE_TERRAIN_HPP

#include "geometry.hpp"

namespace village
{
// Terrain: a cove open towards +Z, the village climbing the slope around it.
// Polar coordinates around the centre of the cove: angle 0 points inland (-Z).
// ---------------------------------------------------------------------------
constexpr float kCoveX = 0.f, kCoveZ = 20.f;
constexpr float kLandSize = 768.f, kLandCenterZ = -40.f;
constexpr int kLandSamples = 769;
// Piazza on the water front, in the middle of the village.
constexpr float kPiazzaX0 = -16.f, kPiazzaX1 = 16.f, kPiazzaZ0 = -34.f, kPiazzaZ1 = -20.f, kPiazzaY = 1.3f;

inline float ShoreRadius(float theta) { return 34.f + 5.f * std::sin(3.f * theta + 1.f) + 3.f * std::sin(7.f * theta + 2.3f); }

struct Polar
{
	float r, theta, d; // distance to the centre of the cove, angle (radians), distance inland from the shore
};
inline Polar ToPolar(float x, float z)
{
	const float dx = x - kCoveX, dz = z - kCoveZ;
	Polar p;
	p.r = std::sqrt(dx * dx + dz * dz);
	p.theta = std::atan2(dx, -dz);
	p.d = p.r - ShoreRadius(p.theta);
	return p;
}
inline V3 FromPolar(float theta, float d)
{
	const float r = ShoreRadius(theta) + d;
	return {kCoveX + std::sin(theta) * r, 0.f, kCoveZ - std::cos(theta) * r};
}

inline float VillageMask(float thetaDeg) { return Smooth(84.f, 62.f, std::abs(thetaDeg)); }
// Angle where the rows of houses end (the upper rows are a little narrower).
inline float VillageEdgeDeg(float d) { return 70.f - 1.5f * std::max(0.f, d - 6.f) / 8.6f; }
inline float BeachMask(float thetaDeg) { return Smooth(18.f, 25.f, thetaDeg) * Smooth(46.f, 39.f, thetaDeg); }

inline float TerrainHeight(float x, float z)
{
	const Polar p = ToPolar(x, z);
	const float deg = p.theta * 180.f / kPi, at = std::abs(deg);
	const float d = p.d;
	// Sea bed: shallow along the shore, about 9 m in the middle of the cove.
	const float seabed = std::max(-0.5f + d * 0.3f, -9.f) + (Fbm(x / 14.f, z / 14.f, 3) - 0.5f) * 0.8f;
	// Village slope, then the hills behind it.
	// Low along the water front (quays), then the slope of the houses.
	float village = d < 10.f ? 0.6f + d * 0.22f : 2.8f + (d - 10.f) * 0.42f;
	if (d > 90.f) village += (d - 90.f) * (d - 90.f) * 0.0012f + (d - 90.f) * 0.12f;
	// Steep green hills on the sides of the cove.
	const float hill = 0.8f + d * 0.52f - std::max(0.f, d - 70.f) * 0.26f;
	float land = Mix(hill, village, VillageMask(deg));
	// Bumps of the hills (not along the shore).
	land += (Fbm(x / 130.f + 7.f, z / 130.f, 5) - 0.45f) * 34.f * Smooth(30.f, 140.f, d);
	land += (Fbm(x / 25.f, z / 25.f, 3) - 0.5f) * 3.f * Smooth(5.f, 40.f, d);
	// Rounded summits on the far ridges (their silhouette against the sky).
	land += (Fbm(x / 45.f + 3.f, z / 45.f, 4) - 0.45f) * 26.f * Smooth(110.f, 240.f, d);
	// The hills go down near the edges of the landscape, so its border is never seen.
	const float edge = std::min(kLandSize * 0.5f - std::abs(x), kLandSize * 0.5f - std::abs(z - kLandCenterZ));
	land = Mix(std::min(land, 4.f), land, Smooth(8.f, 120.f, edge));
	// Gentle beach.
	const float beach = BeachMask(deg) * Smooth(26.f, 14.f, d);
	land = Mix(land, 0.25f + d * 0.11f, beach);
	float h = d < 0.f ? seabed : Mix(std::min(seabed, land), land, Smooth(0.f, 2.f, d));
	if (d < 0.f && beach > 0.f) h = Mix(h, std::max(-0.3f + d * 0.12f, -9.f), beach);
	// Open sea towards +Z: the headlands slope down into the water.
	const float open = Smooth(98.f, 140.f, at);
	const float deep = std::max(-7.f - std::max(0.f, p.r - 30.f) * 0.2f, -18.f) + (Fbm(x / 30.f, z / 30.f, 3) - 0.5f) * 2.f;
	h = Mix(h, std::min(h, deep), open);
	// Flat piazza.
	const float px = Smooth(kPiazzaX0 - 4.f, kPiazzaX0, x) * Smooth(kPiazzaX1 + 4.f, kPiazzaX1, x);
	const float pz = Smooth(kPiazzaZ0 - 5.f, kPiazzaZ0, z) * Smooth(kPiazzaZ1 + 0.5f, kPiazzaZ1 - 0.5f, z);
	h = Mix(h, kPiazzaY - 0.05f, px * pz);
	return h;
}

inline V3 TerrainNormal(float x, float z)
{
	const float e = 1.f;
	const float hx = TerrainHeight(x + e, z) - TerrainHeight(x - e, z);
	const float hz = TerrainHeight(x, z + e) - TerrainHeight(x, z - e);
	return Normalize({-hx / (2.f * e), 1.f, -hz / (2.f * e)});
}

// Where the woods of the hills are (shared by the trees and the ground colour).
inline float ForestDensity(float x, float z) { return Smooth(0.36f, 0.52f, Fbm(x / 70.f + 40.f, z / 70.f, 4)); }

inline bool InPiazza(float x, float z, float margin)
{
	return x > kPiazzaX0 - margin && x < kPiazzaX1 + margin && z > kPiazzaZ0 - margin && z < kPiazzaZ1 + margin;
}

} // namespace village

#endif
