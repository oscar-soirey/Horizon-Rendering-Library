// HRL Vulkan renderer - surfaces hit by rays: geometry, material and light of
// the hit point. Shared by the ray traced global illumination and reflections.
// Needs lighting.glsl with HRL_RAY_QUERY.
#ifndef HRL_RAY_COMMON_GLSL
#define HRL_RAY_COMMON_GLSL

#define RT_GEOMETRY_IN_POOL 1u // the triangles are in the vertex and index pools

struct RayHit
{
	vec3 position;
	vec3 normal;      // shading normal, facing the ray
	vec3 diffuse;
	vec3 F0;
	float roughness;
	vec3 emissive;
	float distance;
};

// To be called first by the shaders that trace rays, and used in their result
// (it is 1). Mesa lavapipe 25 reads a null descriptor when the bindless textures
// are first sampled inside a ray query loop that no invocation is running;
// a read before any branch avoids it.
float TouchTextures() { return textureLod(uTextures[0], vec2(0.5), 0.0).a; }

// ---- Random numbers ------------------------------------------------------------
uint gRandomState;
void SeedRandom(ivec2 pixel, uint frame, uint salt)
{
	gRandomState = uint(pixel.x) * 1973u + uint(pixel.y) * 9277u + frame * 26699u + salt * 7919u;
}
float Random()
{
	gRandomState = gRandomState * 747796405u + 2891336453u;
	uint w = ((gRandomState >> ((gRandomState >> 28u) + 4u)) ^ gRandomState) * 277803737u;
	return float((w >> 22u) ^ w) * (1.0 / 4294967296.0);
}
// Low discrepancy over the frames, decorrelated between the pixels.
vec2 PixelSequence(ivec2 pixel, uint frame, uint salt)
{
	SeedRandom(pixel, 0u, salt);
	vec2 offset = vec2(Random(), Random());
	return fract(offset + float(frame % 1024u) * vec2(0.7548776662, 0.5698402910));
}
void Basis(vec3 n, out vec3 t, out vec3 b)
{
	float s = n.z >= 0.0 ? 1.0 : -1.0;
	float a = -1.0 / (s + n.z), c = n.x * n.y * a;
	t = vec3(1.0 + s * n.x * n.x * a, s * c, -s * n.x);
	b = vec3(c, s + n.y * n.y * a, -n.y);
}
vec3 CosineDirection(vec3 n, vec2 xi)
{
	vec3 t, b;
	Basis(n, t, b);
	float r = sqrt(xi.x), phi = 6.2831853 * xi.y;
	return normalize(t * (r * cos(phi)) + b * (r * sin(phi)) + n * sqrt(max(1.0 - xi.x, 0.0)));
}
float Luminance(vec3 c) { return dot(c, vec3(0.2126, 0.7152, 0.0722)); }

// Light arriving from outside the scene.
vec3 SkyRadiance(vec3 dir, float lod)
{
	vec3 sky = vec3(0.0);
	if ((uView.counts.y & VIEW_FLAG_IBL) != 0u) sky = textureLod(uPrefiltered, dir, lod).rgb * uView.envParams.y;
	for (uint i = 0u; i < uView.counts.x; ++i)
		if (int(lights[i].position.w) == LIGHT_SKY) sky += lights[i].color.rgb;
	return sky;
}

vec3 PoolPosition(uint v) { v *= 14u; return vec3(rtVertices[v], rtVertices[v + 1u], rtVertices[v + 2u]); }
vec3 PoolNormal(uint v) { v = v * 14u + 3u; return vec3(rtVertices[v], rtVertices[v + 1u], rtVertices[v + 2u]); }

// Closest surface along a ray. `spread`: angle of the cone the ray stands for (texture level).
bool TraceSurface(vec3 origin, vec3 dir, float tMax, float spread, out RayHit hit)
{
	rayQueryEXT rq;
	rayQueryInitializeEXT(rq, uTlas, gl_RayFlagsNoneEXT, 0xFF, origin, 0.0, dir, tMax);
	while (rayQueryProceedEXT(rq))
	{
		if (rayQueryGetIntersectionTypeEXT(rq, false) != gl_RayQueryCandidateIntersectionTriangleEXT) continue;
		RtGeometry g = rtGeometries[rayQueryGetIntersectionInstanceCustomIndexEXT(rq, false)];
		if (g.material == 0xFFFFFFFFu || (g.flags & RT_GEOMETRY_IN_POOL) == 0u) { rayQueryConfirmIntersectionEXT(rq); continue; }
		uint base = g.firstIndex + uint(rayQueryGetIntersectionPrimitiveIndexEXT(rq, false)) * 3u;
		vec2 b = rayQueryGetIntersectionBarycentricsEXT(rq, false);
		vec2 uv = RtVertexUV(uint(int(rtIndices[base]) + g.vertexOffset)) * (1.0 - b.x - b.y) +
			RtVertexUV(uint(int(rtIndices[base + 1u]) + g.vertexOffset)) * b.x +
			RtVertexUV(uint(int(rtIndices[base + 2u]) + g.vertexOffset)) * b.y;
		Material mat = materials[g.material];
		uv *= mat.detail.w;
		float albedoAlpha = textureLod(uTextures[nonuniformEXT(mat.tex0.x * 2u + 1u)], uv, 0.0).a;
		if (MaterialAlphaLod(mat, uv, albedoAlpha) >= 0.5) rayQueryConfirmIntersectionEXT(rq);
	}
	if (rayQueryGetIntersectionTypeEXT(rq, true) == gl_RayQueryCommittedIntersectionNoneEXT) return false;

	hit.distance = rayQueryGetIntersectionTEXT(rq, true);
	hit.position = origin + dir * hit.distance;
	hit.normal = -dir;
	hit.diffuse = vec3(0.5);
	hit.F0 = vec3(0.04);
	hit.roughness = 1.0;
	hit.emissive = vec3(0.0);
	RtGeometry g = rtGeometries[rayQueryGetIntersectionInstanceCustomIndexEXT(rq, true)];
	if (g.material == 0xFFFFFFFFu) return true;
	Material mat = materials[g.material];
	vec2 uv = vec2(0.5);
	float lod = 20.0; // geometry without attributes (landscapes): mean colour of the material
	if ((g.flags & RT_GEOMETRY_IN_POOL) != 0u)
	{
		uint base = g.firstIndex + uint(rayQueryGetIntersectionPrimitiveIndexEXT(rq, true)) * 3u;
		vec2 b = rayQueryGetIntersectionBarycentricsEXT(rq, true);
		uint i0 = uint(int(rtIndices[base]) + g.vertexOffset), i1 = uint(int(rtIndices[base + 1u]) + g.vertexOffset),
			i2 = uint(int(rtIndices[base + 2u]) + g.vertexOffset);
		vec2 uv0 = RtVertexUV(i0), uv1 = RtVertexUV(i1), uv2 = RtVertexUV(i2);
		uv = (uv0 * (1.0 - b.x - b.y) + uv1 * b.x + uv2 * b.y) * mat.detail.w;
		vec3 n = PoolNormal(i0) * (1.0 - b.x - b.y) + PoolNormal(i1) * b.x + PoolNormal(i2) * b.y;
		mat3 toObject = mat3(rayQueryGetIntersectionWorldToObjectEXT(rq, true));
		mat3 toWorld = mat3(rayQueryGetIntersectionObjectToWorldEXT(rq, true));
		vec3 p0 = PoolPosition(i0);
		vec3 geometric = cross(toWorld * (PoolPosition(i1) - p0), toWorld * (PoolPosition(i2) - p0));
		float worldArea = length(geometric);
		geometric /= max(worldArea, 1e-12);
		n = n * toObject; // transpose of the inverse
		hit.normal = dot(n, n) > 1e-12 ? normalize(n) : geometric;
		if (dot(geometric, dir) > 0.0) hit.normal = -hit.normal;
		if (dot(hit.normal, dir) > 0.0) hit.normal = dot(geometric, dir) > 0.0 ? -geometric : geometric;
		// Texture level of the footprint of the cone on the triangle.
		vec2 e1 = (uv1 - uv0) * mat.detail.w, e2 = (uv2 - uv0) * mat.detail.w;
		vec2 size = vec2(textureSize(uTextures[nonuniformEXT(mat.tex0.x * 2u + 1u)], 0));
		float texels = abs(e1.x * e2.y - e1.y * e2.x) * size.x * size.y;
		float width = max(hit.distance * spread, 1e-5);
		lod = max(0.5 * log2(max(texels, 1e-12) / max(worldArea, 1e-12)) + log2(width), 0.0);
	}
	else hit.normal = dir.y < 0.0 ? vec3(0.0, 1.0, 0.0) : vec3(0.0, -1.0, 0.0);
	vec3 baseColor = textureLod(uTextures[nonuniformEXT(mat.tex0.x * 2u + 1u)], uv, lod).rgb * mat.baseColor.rgb;
	float metallic = clamp(MaterialMetallic(mat, textureLod(uTextures[nonuniformEXT(mat.tex0.w * 2u)], uv, lod)), 0.0, 1.0);
	hit.roughness = clamp(MaterialRoughness(mat, textureLod(uTextures[nonuniformEXT(mat.tex0.z * 2u)], uv, lod)), 0.045, 1.0);
	hit.diffuse = baseColor * (1.0 - metallic);
	hit.F0 = mix(vec3(0.04), baseColor, metallic);
	hit.emissive = mat.emissive.rgb * textureLod(uTextures[nonuniformEXT(mat.tex1.w * 2u + 1u)], uv, lod).rgb;
	return true;
}

// Direct light leaving a hit point, seen as a diffuse surface: every
// directional light, and one of the others chosen by its contribution.
vec3 DirectAtHit(RayHit hit, vec3 origin)
{
	vec3 diffuse = hit.diffuse + hit.F0 * 0.5; // rough metals still reflect the light
	vec3 result = vec3(0.0);
	float total = 0.0, chosenWeight = 0.0;
	int chosen = -1;
	for (uint i = 0u; i < uView.counts.x; ++i)
	{
		Light light = lights[i];
		int type = int(light.position.w);
		if (type == LIGHT_SKY) continue;
		if (type == LIGHT_DIRECTIONAL)
		{
			vec3 L = normalize(-light.direction.xyz);
			float NdotL = dot(hit.normal, L);
			if (NdotL <= 0.0) continue;
			float shadow = light.color.a > -0.5 ? mix(1.0, TraceShadow(origin, L, 1e4), clamp(light.spot.z, 0.0, 1.0)) : 1.0;
			result += light.color.rgb * NdotL * shadow;
			continue;
		}
		vec3 toLight = light.position.xyz - hit.position;
		float dist = length(toLight);
		vec3 L = toLight / max(dist, 1e-4);
		float w = max(dot(hit.normal, L), 0.0) / (1.0 + light.direction.w * dist * dist);
		if (type == LIGHT_SPOT) w *= smoothstep(light.spot.y, light.spot.x, dot(L, normalize(-light.direction.xyz)));
		w *= Luminance(light.color.rgb);
		if (w <= 1e-6) continue;
		total += w;
		if (Random() * total <= w) { chosen = int(i); chosenWeight = w; }
	}
	if (chosen >= 0)
	{
		Light light = lights[chosen];
		vec3 toLight = light.position.xyz - hit.position;
		float dist = length(toLight);
		float shadow = light.color.a > -0.5 ? mix(1.0, TraceShadow(origin, toLight / dist, dist), clamp(light.spot.z, 0.0, 1.0)) : 1.0;
		result += light.color.rgb / max(Luminance(light.color.rgb), 1e-6) * total * shadow;
	}
	return diffuse * result / PI;
}

// Origin of a ray leaving a surface: pushed out of its own triangle.
vec3 RayOrigin(vec3 position, vec3 normal)
{
	return position + normal * (0.0015 + 0.0015 * length(position - uView.camPos.xyz));
}

// ---- Diffuse light of the previous frame, where the point was visible --------------
layout(set = 2, binding = 3) uniform sampler2D uPreviousGI;   // rgb irradiance / pi, a : frames accumulated
layout(set = 2, binding = 4) uniform sampler2D uPreviousGeometry; // xy : octahedral normal, z : view depth
bool PreviousIrradiance(vec3 position, vec3 normal, vec4 rect, vec2 rcpSize, out vec3 irradiance)
{
	irradiance = vec3(0.0);
	vec4 clip = uView.prevViewProj * vec4(position, 1.0);
	if (clip.w <= 1e-3) return false;
	vec2 uv = clip.xy / clip.w * vec2(0.5, -0.5) + 0.5;
	if (any(lessThan(uv, vec2(0.0))) || any(greaterThan(uv, vec2(1.0)))) return false;
	uv = (rect.xy + uv * rect.zw) * rcpSize;
	vec4 g = textureLod(uPreviousGeometry, uv, 0.0);
	if (g.z <= 0.0 || abs(g.z - clip.w) > 0.02 * clip.w || dot(OctDecode(g.xy), normal) < 0.7) return false;
	vec4 gi = textureLod(uPreviousGI, uv, 0.0);
	irradiance = gi.rgb;
	return gi.a > 3.0;
}

#endif
