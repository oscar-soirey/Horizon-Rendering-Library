// HRL example "Village": scanned materials with the ageing of the buildings
// (run time surface functions), the ground, and the sea.
#ifndef HRL_VILLAGE_MATERIALS_HPP
#define HRL_VILLAGE_MATERIALS_HPP

#include "../common/example_app.hpp"
#include "terrain.hpp"

namespace village
{
inline const char* kNoise = R"(
float Hash21(vec2 p) { vec3 p3 = fract(vec3(p.xyx) * 0.1031); p3 += dot(p3, p3.yzx + 33.33); return fract((p3.x + p3.y) * p3.z); }
float Noise(vec2 p)
{
	vec2 i = floor(p), f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	return mix(mix(Hash21(i), Hash21(i + vec2(1.0, 0.0)), f.x), mix(Hash21(i + vec2(0.0, 1.0)), Hash21(i + vec2(1.0, 1.0)), f.x), f.y);
}
float Fbm(vec2 p)
{
	float s = 0.0, a = 0.5;
	for (int k = 0; k < 4; ++k) { s += a * Noise(p); p = p * 2.03 + vec2(17.0, -9.0); a *= 0.5; }
	return s;
}
)";

// Lime wash: uneven, washed by the rain, fallen in places (the stones show).
inline const char* kPlasterSurface = R"(
uniform sampler2D Stones;
uniform float Wear = 0.62;

void Surface(HRL_SurfaceInput i, inout HRL_Surface s)
{
	vec3 n = i.normal;
	vec2 w = abs(n.y) > 0.7 ? i.worldPosition.xz : vec2(dot(i.worldPosition.xz, normalize(vec2(-n.z, n.x) + 1e-5)), i.worldPosition.y);
	float blotches = Fbm(w * 0.55), fine = Fbm(w * 3.1 + 5.0);
	s.baseColor *= 0.80 + 0.34 * blotches + 0.10 * fine;
	// Rain: vertical streaks, darker and greyer.
	float streaks = smoothstep(0.45, 0.85, Noise(vec2(w.x * 3.3, w.y * 0.16)) * 0.75 + 0.35 * blotches);
	float grey = dot(s.baseColor, vec3(0.3, 0.55, 0.15));
	s.baseColor = mix(s.baseColor, vec3(grey) * vec3(0.72, 0.68, 0.62), 0.38 * streaks);
	float bare = smoothstep(Wear, Wear + 0.025, Fbm(w * 0.42 + 31.0) * 0.8 + fine * 0.2);
	if (bare > 0.0)
	{
		vec3 stones = HRL_SRGBToLinear(texture(Stones, w * 0.45).rgb);
		s.baseColor = mix(s.baseColor, stones * 1.25, bare);
		s.roughness = mix(s.roughness, 0.92, bare);
	}
}
)";

// Clay tiles: rows of different firings, lichen.
inline const char* kRoofSurface = R"(
void Surface(HRL_SurfaceInput i, inout HRL_Surface s)
{
	float patches = Fbm(i.worldPosition.xz * 0.5), fine = Fbm(i.worldPosition.xz * 3.7);
	s.baseColor *= 0.72 + 0.5 * patches;
	float grey = dot(s.baseColor, vec3(0.3, 0.55, 0.15));
	s.baseColor = mix(s.baseColor, vec3(grey) * vec3(1.15, 1.0, 0.82), 0.25 + 0.35 * smoothstep(0.35, 0.65, patches));
	s.baseColor = mix(s.baseColor, vec3(0.13, 0.125, 0.075), 0.55 * smoothstep(0.52, 0.68, fine * 0.7 + patches * 0.4));
}
)";

// Ground of the cove: dry grass (built-in textures), cliffs, sand, paving. Mask: r sand, g rock, b paving.
inline const char* kGroundSurface = R"(
uniform sampler2D Mask;
uniform sampler2D Rock;
uniform sampler2D RockNormal;
uniform sampler2D Sand;
uniform sampler2D SandNormal;
uniform sampler2D Paving;
uniform sampler2D PavingNormal;
uniform vec4 MaskRect = vec4(0.0, 0.0, 1.0, 1.0);

vec3 Bent(vec3 n, vec3 m, float k) { m = m * 2.0 - 1.0; return normalize(n + vec3(m.x, 0.0, -m.y) * k); }

void Surface(HRL_SurfaceInput i, inout HRL_Surface s)
{
	vec2 p = i.worldPosition.xz;
	vec3 mask = texture(Mask, (p - MaskRect.xy) / MaskRect.zw).rgb;
	float large = Fbm(p * 0.045), middle = Fbm(p * 0.35 + 9.0);
	// Grass: green in the hollows, straw where it is dry.
	s.baseColor *= mix(vec3(0.62, 0.80, 0.50), vec3(1.05, 0.92, 0.62), smoothstep(0.3, 0.65, large)) * (0.7 + 0.6 * middle);
	vec3 base = s.normal;
	float rock = smoothstep(0.35, 0.65, mask.g + (middle - 0.47) * 0.8);
	if (rock > 0.0)
	{
		vec2 uv = p * 0.07;
		vec3 c = HRL_SRGBToLinear(texture(Rock, uv).rgb) * (0.9 + 0.7 * large);
		s.baseColor = mix(s.baseColor, mix(c, vec3(dot(c, vec3(0.33))), 0.35) * 1.5, rock);
		s.normal = normalize(mix(s.normal, Bent(base, texture(RockNormal, uv).rgb, 0.9), rock));
	}
	float paving = smoothstep(0.35, 0.65, mask.b + (middle - 0.47) * 0.4);
	if (paving > 0.0)
	{
		vec3 c = HRL_SRGBToLinear(texture(Paving, p * 0.45).rgb) * vec3(0.9, 0.84, 0.76);
		s.baseColor = mix(s.baseColor, c * (0.75 + 0.4 * middle), paving);
		s.normal = normalize(mix(s.normal, Bent(base, texture(PavingNormal, p * 0.45).rgb, 0.8), paving));
	}
	float sand = smoothstep(0.35, 0.65, mask.r + (middle - 0.47) * 0.25);
	if (sand > 0.0)
	{
		vec3 c = HRL_SRGBToLinear(texture(Sand, p * 0.4).rgb) * vec3(1.55, 1.5, 1.45);
		s.baseColor = mix(s.baseColor, c * (0.85 + 0.3 * large), sand);
		s.normal = normalize(mix(s.normal, Bent(base, texture(SandNormal, p * 0.4).rgb, 0.6), sand));
		s.roughness = mix(s.roughness, 0.9, sand);
	}
	// Wet along the water.
	float wet = 1.0 - smoothstep(0.05, 0.35 + 0.25 * middle, i.worldPosition.y);
	s.baseColor *= mix(1.0, 0.42, wet);
	s.roughness = mix(s.roughness, 0.25, wet);
}
)";

// The sea. Opaque: the bottom is computed under the surface (depth of the cove,
// refraction, absorption), so it receives the ray traced reflections of the village.
inline const char* kSeaSurface = R"(
uniform sampler2D Depth;
uniform sampler2D Sand;
uniform vec4 DepthRect = vec4(-384.0, -424.0, 768.0, 768.0);

float DepthAt(vec2 p)
{
	vec2 uv = (p - DepthRect.xy) / DepthRect.zw;
	if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) return 14.0;
	return textureLod(Depth, uv, 0.0).r * 14.0;
}

void Surface(HRL_SurfaceInput i, inout HRL_Surface s)
{
	vec2 p = i.worldPosition.xz;
	float t = i.time;
	// Wind waves: 14 directions around the wind, from 9 m to 20 cm. The waves smaller
	// than a pixel widen the highlight instead of flickering.
	float footprint = max(length(dFdx(p)), length(dFdy(p)));
	float calm = 0.45 + 0.55 * smoothstep(0.25, 0.7, Fbm(p * 0.035 + t * 0.01)); // gusts
	vec2 slope = vec2(0.0);
	float lost = 0.0, length_ = 9.0, angle = 0.6;
	vec2 warp = vec2(Noise(p * 0.13), Noise(p * 0.13 + 40.0)) * 3.0;
	for (int k = 0; k < 14; ++k)
	{
		angle += 2.399;
		float a = 0.9 + 1.15 * sin(angle);
		vec2 d = vec2(cos(a), sin(a));
		float w = 6.2831853 / length_;
		float steep = 0.040 * calm;
		float seen = 1.0 - smoothstep(0.12, 0.5, footprint / length_);
		float phase = dot(p + warp * length_ * 0.35, d) * w + t * sqrt(9.81 * w) * 0.8 + float(k) * 1.7;
		slope += d * cos(phase) * steep * seen;
		lost += steep * steep * 0.5 * (1.0 - seen * seen);
		length_ *= 0.752;
	}
	vec3 n = normalize(vec3(-slope.x, 1.0, -slope.y));
	vec3 V = i.viewDirection;

	// Bottom seen through the surface.
	float depth = DepthAt(p);
	vec3 R = refract(-V, n, 1.0 / 1.33);
	float path = depth / max(-R.y, 0.35);
	vec2 bottom = p + R.xz * path;
	depth = min(depth, DepthAt(bottom) + 0.4);
	path = depth / max(-R.y, 0.35);
	vec3 sand = HRL_SRGBToLinear(texture(Sand, bottom * 0.25).rgb) * vec3(1.5, 1.45, 1.35);
	sand *= mix(1.0, 0.25, smoothstep(0.5, 0.62, Fbm(bottom * 0.12)) * smoothstep(1.0, 3.0, depth)); // sea grass
	vec2 q = bottom * 1.3;
	float caustics = pow(1.0 - abs(Noise(q + t * 0.35) - Noise(q * 1.23 - t * 0.31 + 7.0)), 9.0);
	sand *= 0.8 + 0.9 * caustics * exp(-depth * 0.35);
	vec3 through = exp(-vec3(0.42, 0.125, 0.105) * (path + depth));
	vec3 colour = sand * through + vec3(0.004, 0.024, 0.036) * (1.0 - through);

	// Foam where the waves reach the shore.
	float swash = depth + (Fbm(p * 1.4 + t * 0.12) - 0.5) * 0.5 - 0.10 * sin(t * 0.9 + p.x * 0.2 + p.y * 0.13);
	float lace = smoothstep(0.42, 0.62, Fbm(p * 4.5 - t * 0.15));
	float foam = smoothstep(0.38, 0.02, swash) * mix(lace, 1.0, smoothstep(0.16, 0.0, swash)) * 0.85;
	s.baseColor = mix(colour, vec3(0.72, 0.75, 0.74), foam);
	s.normal = normalize(mix(n, vec3(0.0, 1.0, 0.0), foam * 0.7));
	s.roughness = mix(clamp(sqrt(sqrt(0.0009 + 2.0 * lost)) * 0.45, 0.04, 0.32), 0.8, foam);
	s.metallic = 0.0;
	s.specular = 0.25; // reflectance of water: 2 %
}
)";

inline HRL_id CompileSurface(const std::string& surface)
{
	const std::string source = kNoise + surface;
	return HRL_CreateShader(nullptr, 0, source.c_str(), source.size());
}

// Picture of a function of the position on the landscape.
template <class F>
HRL_id LandTexture(int size, F colour)
{
	std::vector<unsigned char> rgba((size_t)size * size * 4);
	for (int py = 0; py < size; ++py)
		for (int px = 0; px < size; ++px)
		{
			// The first row is the top of the picture (v = 1): the far +Z edge.
			const float x = ((float)px / (float)(size - 1) - 0.5f) * kLandSize;
			const float z = (0.5f - (float)py / (float)(size - 1)) * kLandSize + kLandCenterZ;
			float c[3] = {};
			colour(x, z, c);
			unsigned char* p = &rgba[((size_t)py * size + px) * 4];
			for (int k = 0; k < 3; ++k) p[k] = (unsigned char)(Clamp(c[k], 0.f, 1.f) * 255.f);
			p[3] = 255;
		}
	return HRL_CreateTextureFromPixels(rgba.data(), size, size);
}

struct Materials
{
	HRL_id plasterShader = 0, roofShader = 0, stones = 0;
	std::map<int, HRL_id> made;
	struct Maps { HRL_id diffuse, normal, arm; };
	std::map<std::string, Maps> maps;

	void Create()
	{
		plasterShader = CompileSurface(kPlasterSurface);
		roofShader = CompileSurface(kRoofSurface);
		stones = Load("rustic_stone_wall_02").diffuse;
	}
	const Maps& Load(const std::string& name)
	{
		const auto it = maps.find(name);
		if (it != maps.end()) return it->second;
		const std::string base = "textures/" + name + "/";
		return maps[name] = {example::LoadTexture(base + "diff.jpg"), example::LoadTexture(base + "nor_gl.jpg"), example::LoadTexture(base + "arm.jpg")};
	}
	// `metres`: size of the texture on the wall. The maps are shared by the paints.
	HRL_id Scanned(HRL_id shader, const std::string& name, float metres, Paint tint, float normalStrength = 1.f)
	{
		const Maps& t = Load(name);
		const HRL_id m = HRL_CreateMaterial(shader);
		HRL_MaterialSetTexture(m, HRL_T_ALBEDO, t.diffuse);
		HRL_MaterialSetTexture(m, HRL_T_NORMAL, t.normal);
		HRL_MaterialSetTexture(m, HRL_T_AMBIENT_OCCLUSION, t.arm);
		HRL_MaterialSetTexture(m, HRL_T_ROUGHNESS, t.arm);
		HRL_MaterialSetTexture(m, HRL_T_METALLIC, t.arm);
		HRL_MaterialSetInt(m, HRL_MATERIAL_PARAM_PACKED_ORM, 1);
		HRL_MaterialSetFloat(m, HRL_MATERIAL_PARAM_UV_SCALE, 1.f / metres);
		HRL_MaterialSetFloat(m, HRL_MATERIAL_PARAM_NORMAL_STRENGTH, normalStrength);
		HRL_MaterialSetVec3(m, "TintColor", tint.r, tint.g, tint.b);
		return m;
	}
	// Paint over a scan: the scan keeps its relief, its mean colour becomes the paint.
	static Paint Over(Paint paint, Paint mean) { return {paint.r / mean.r, paint.g / mean.g, paint.b / mean.b}; }

	HRL_id Get(int surface, int paint)
	{
		HRL_id& m = made[surface * P_COUNT + paint];
		if (m) return m;
		const Paint c = kPaints[paint];
		const Paint plaster{0.407f, 0.366f, 0.351f}, planks{0.120f, 0.074f, 0.044f}, linen{0.286f, 0.409f, 0.615f};
		switch (surface)
		{
		case S_PLASTER:
			m = Scanned(plasterShader, "painted_plaster_wall", 2.2f, Over(c, plaster), 1.3f);
			HRL_MaterialSetTexture(m, "Stones", stones);
			break;
		case S_ROOF:
			m = paint == P_TILE_PALE ? Scanned(roofShader, "roof_09", 2.4f, c, 1.2f) : Scanned(roofShader, "clay_roof_tiles_02", 2.0f, c, 1.2f);
			break;
		case S_STONE: m = Scanned(HRL_MESH_3D_SHADER, "rustic_stone_wall_02", 2.4f, {1.15f, 1.15f, 1.15f}); break;
		case S_PAVING: m = Scanned(HRL_MESH_3D_SHADER, "cobblestone_floor_08", 2.2f, {0.9f, 0.85f, 0.78f}); break;
		case S_TRIM:
			m = paint == P_NONE ? Scanned(HRL_MESH_3D_SHADER, "white_sandstone_blocks_02", 1.8f, {0.95f, 0.95f, 0.95f})
				: Scanned(HRL_MESH_3D_SHADER, "painted_plaster_wall", 1.4f, Over(c, plaster));
			break;
		case S_PAINT: // old oil paint on boards
			m = Scanned(HRL_MESH_3D_SHADER, "weathered_brown_planks", 1.3f, Over(c, planks), 0.55f);
			HRL_MaterialSetFloat(m, HRL_MATERIAL_PARAM_ROUGHNESS_FACTOR, 0.72f);
			break;
		case S_WOOD: m = Scanned(HRL_MESH_3D_SHADER, "weathered_brown_planks", 1.3f, {1.5f, 1.45f, 1.4f}); break;
		case S_CLOTH:
			m = Scanned(HRL_MESH_3D_SHADER, "rough_linen", 0.5f, Over(c, linen));
			HRL_MaterialSetBool(m, HRL_MATERIAL_PARAM_TWO_SIDED, HRL_TRUE);
			HRL_MaterialSetFloat(m, HRL_MATERIAL_PARAM_TRANSMISSION, 0.35f);
			break;
		case S_GLASS: m = example::ColorMaterial(c.r, c.g, c.b, 0.05f); break;
		default: m = example::ColorMaterial(0.022f, 0.023f, 0.025f, 0.48f); break; // painted iron
		}
		return m;
	}
};

inline HRL_id GroundMaterial(Materials& mats)
{
	const HRL_id m = mats.Scanned(CompileSurface(kGroundSurface), "forrest_ground_01", 1.f, {0.62f, 0.68f, 0.55f});
	auto bind = [&](const char* name, const char* scan)
	{
		HRL_MaterialSetTexture(m, name, mats.Load(scan).diffuse);
		HRL_MaterialSetTexture(m, (std::string(name) + "Normal").c_str(), mats.Load(scan).normal);
	};
	bind("Rock", "aerial_rocks_02");
	bind("Sand", "coast_sand_01");
	bind("Paving", "cobblestone_floor_08");
	HRL_MaterialSetTexture(m, "Mask", LandTexture(1536, [](float x, float z, float* c)
	{
		const float h = TerrainHeight(x, z);
		const Polar p = ToPolar(x, z);
		const float deg = p.theta * 180.f / kPi, slope = std::acos(Clamp(TerrainNormal(x, z).y, 0.f, 1.f)) * 180.f / kPi;
		const float edge = VillageEdgeDeg(p.d);
		c[0] = std::max(Smooth(0.9f, 0.3f, h), BeachMask(deg) * Smooth(24.f, 18.f, p.d));
		c[1] = std::max(Smooth(36.f, 54.f, slope), Smooth(4.f, 1.5f, h) * Smooth(70.f, 80.f, std::abs(deg)));
		c[2] = Smooth(edge + 2.f, edge - 2.f, std::abs(deg)) * Smooth(92.f, 84.f, p.d);
	}));
	HRL_MaterialSetVec4(m, "MaskRect", -kLandSize * 0.5f, kLandCenterZ - kLandSize * 0.5f, kLandSize, kLandSize);
	return m;
}

inline HRL_id SeaMaterial(Materials& mats)
{
	const HRL_id m = HRL_CreateMaterial(CompileSurface(kSeaSurface));
	HRL_MaterialSetVec3(m, "TintColor", 0.01f, 0.05f, 0.065f); // seen by the rays
	HRL_MaterialSetInt(m, "RoughnessUseValue", 1);
	HRL_MaterialSetFloat(m, "RoughnessValue", 0.1f);
	HRL_MaterialSetInt(m, "MetallicUseValue", 1);
	HRL_MaterialSetFloat(m, "MetallicValue", 0.f);
	HRL_MaterialSetTexture(m, "Sand", mats.Load("coast_sand_01").diffuse);
	HRL_MaterialSetTexture(m, "Depth", LandTexture(1024, [](float x, float z, float* c)
	{
		c[0] = -TerrainHeight(x, z) / 14.f;
		// The quay and the pier are vertical walls: the water is deep against them.
		if (InPiazza(x, z, 0.5f) || (x > 5.5f && x < 10.5f && z > -20.f && z < 4.5f)) c[0] = std::max(c[0], 0.2f);
		c[1] = c[2] = c[0];
	}));
	HRL_MaterialSetVec4(m, "DepthRect", -kLandSize * 0.5f, kLandCenterZ - kLandSize * 0.5f, kLandSize, kLandSize);
	return m;
}
} // namespace village

#endif
