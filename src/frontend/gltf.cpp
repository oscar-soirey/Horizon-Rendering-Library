// HRL frontend - glTF 2.0 import (.gltf + .bin + images, .glb).
//
// Static geometry and metallic-roughness materials. The node transforms are
// baked into the vertices: a model is a list of primitives in one space.
// Not read: animations, skins, morph targets, cameras, compressed geometry.
#include "frontend_internal.h"

#include <glm/gtc/quaternion.hpp>

#include <cctype>
#include <fstream>

struct HRL_GLTFModel
{
	struct Primitive
	{
		std::string name;
		std::vector<HRL_Vertex3D> vertices;
		std::vector<HRL_uint> indices;
		HRL_id material = HRL_INVALID_ID;
	};
	std::vector<Primitive> primitives;
	std::vector<HRL_id> materials, textures;
	glm::vec3 min{FLT_MAX}, max{-FLT_MAX};
};

namespace
{
using Json = nlohmann::json;

struct ImportError { std::string message; };
[[noreturn]] void Fail(const std::string& message) { throw ImportError{message}; }

bool ReadFile(const std::string& path, std::vector<unsigned char>& out)
{
	std::ifstream f(path, std::ios::binary | std::ios::ate);
	if (!f) return false;
	const std::streamoff size = f.tellg();
	if (size < 0) return false;
	out.resize((size_t)size);
	f.seekg(0);
	return size == 0 || (bool)f.read(reinterpret_cast<char*>(out.data()), size);
}

std::vector<unsigned char> DecodeBase64(const std::string& text, size_t begin)
{
	std::vector<unsigned char> out;
	uint32_t buffer = 0;
	int bits = 0;
	for (size_t i = begin; i < text.size(); ++i)
	{
		const char c = text[i];
		int v = -1;
		if (c >= 'A' && c <= 'Z') v = c - 'A';
		else if (c >= 'a' && c <= 'z') v = c - 'a' + 26;
		else if (c >= '0' && c <= '9') v = c - '0' + 52;
		else if (c == '+' || c == '-') v = 62;
		else if (c == '/' || c == '_') v = 63;
		else if (c == '=') break;
		if (v < 0) continue;
		buffer = (buffer << 6) | (uint32_t)v;
		bits += 6;
		if (bits >= 8) { bits -= 8; out.push_back((unsigned char)((buffer >> bits) & 0xFFu)); }
	}
	return out;
}

int HexDigit(char c)
{
	if (c >= '0' && c <= '9') return c - '0';
	c = (char)std::tolower((unsigned char)c);
	return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

class Importer
{
public:
	Importer(const std::string& path, HRL_GLTFModel& model) : model_(model)
	{
		const size_t slash = path.find_last_of("/\\");
		folder_ = slash == std::string::npos ? "" : path.substr(0, slash + 1);
		std::vector<unsigned char> file;
		if (!ReadFile(path, file)) Fail("cannot read " + path);
		if (file.size() >= 20 && std::memcmp(file.data(), "glTF", 4) == 0) ReadGlb(file);
		else json_ = Json::parse(file.begin(), file.end());
		const std::string version = json_.value("asset", Json::object()).value("version", std::string());
		if (version.empty() || version[0] != '2') Fail("glTF 2.0 expected");
		for (const Json& e : json_.value("extensionsRequired", Json::array()))
		{
			const std::string name = e.get<std::string>();
			if (name == "KHR_draco_mesh_compression" || name == "EXT_meshopt_compression" || name == "KHR_texture_basisu" ||
				name == "KHR_mesh_quantization")
				Fail("unsupported extension " + name);
		}
	}

	void Run()
	{
		LoadBuffers();
		const size_t materialCount = Array("materials").size();
		for (size_t i = 0; i < materialCount; ++i) model_.materials.push_back(LoadMaterial(Array("materials")[i]));
		const Json& scenes = Array("scenes");
		if (!scenes.empty())
			for (const Json& n : scenes.at(json_.value("scene", (size_t)0)).value("nodes", Json::array())) VisitNode(n.get<size_t>(), glm::mat4(1.f), 0);
		else
			for (size_t i = 0; i < Array("nodes").size(); ++i) VisitNode(i, glm::mat4(1.f), 0);
		if (model_.primitives.empty()) Fail("no triangle mesh in the file");
	}

private:
	const Json& Array(const char* name) const
	{
		static const Json empty = Json::array();
		auto it = json_.find(name);
		return it == json_.end() ? empty : *it;
	}

	void ReadGlb(const std::vector<unsigned char>& file)
	{
		size_t offset = 12;
		while (offset + 8 <= file.size())
		{
			uint32_t length = 0, type = 0;
			std::memcpy(&length, &file[offset], 4);
			std::memcpy(&type, &file[offset + 4], 4);
			offset += 8;
			if (length > file.size() - offset) Fail("truncated .glb");
			if (type == 0x4E4F534Au) json_ = Json::parse(file.begin() + (std::ptrdiff_t)offset, file.begin() + (std::ptrdiff_t)(offset + length));
			else if (type == 0x004E4942u && glb_.empty()) glb_.assign(file.begin() + (std::ptrdiff_t)offset, file.begin() + (std::ptrdiff_t)(offset + length));
			offset += (size_t(length) + 3u) & ~size_t(3);
		}
	}

	// Data URI, or a file next to the .gltf.
	std::vector<unsigned char> ReadUri(const std::string& uri)
	{
		if (uri.compare(0, 5, "data:") == 0)
		{
			const size_t comma = uri.find(',');
			if (comma == std::string::npos) Fail("invalid data URI");
			return DecodeBase64(uri, comma + 1);
		}
		std::string name;
		for (size_t i = 0; i < uri.size(); ++i)
			if (uri[i] == '%' && i + 2 < uri.size() && HexDigit(uri[i + 1]) >= 0 && HexDigit(uri[i + 2]) >= 0)
			{
				name += (char)(HexDigit(uri[i + 1]) * 16 + HexDigit(uri[i + 2]));
				i += 2;
			}
			else name += uri[i];
		// Only files of the folder of the model and its sub-folders.
		if (name.empty() || name[0] == '/' || name[0] == '\\' || name.find("..") != std::string::npos || name.find(':') != std::string::npos)
			Fail("invalid path " + name);
		std::vector<unsigned char> data;
		if (!ReadFile(folder_ + name, data)) Fail("cannot read " + folder_ + name);
		return data;
	}

	void LoadBuffers()
	{
		for (const Json& b : Array("buffers"))
			buffers_.push_back(b.contains("uri") ? ReadUri(b["uri"].get<std::string>()) : glb_);
	}

	struct Span { const unsigned char* data; size_t size, stride; };
	Span BufferView(size_t index) const
	{
		const Json& v = Array("bufferViews").at(index);
		const std::vector<unsigned char>& buffer = buffers_.at(v.at("buffer").get<size_t>());
		const size_t offset = v.value("byteOffset", (size_t)0), length = v.at("byteLength").get<size_t>();
		if (offset > buffer.size() || length > buffer.size() - offset) Fail("buffer view out of range");
		return {buffer.data() + offset, length, v.value("byteStride", (size_t)0)};
	}

	// Accessor converted to floats (`components` per element; normalised integers become 0..1 / -1..1).
	size_t ReadAccessor(size_t index, uint32_t components, std::vector<float>& out) const
	{
		const Json& a = Array("accessors").at(index);
		if (a.contains("sparse")) Fail("sparse accessors are not supported");
		static const std::unordered_map<std::string, uint32_t> counts = {{"SCALAR", 1}, {"VEC2", 2}, {"VEC3", 3}, {"VEC4", 4}};
		auto type = counts.find(a.at("type").get<std::string>());
		if (type == counts.end() || type->second < components) Fail("unexpected accessor type");
		const int ct = a.at("componentType").get<int>();
		const size_t size = ct == 5126 || ct == 5125 ? 4 : (ct == 5122 || ct == 5123 ? 2 : 1);
		const size_t count = a.at("count").get<size_t>(), offset = a.value("byteOffset", (size_t)0);
		const Span view = BufferView(a.at("bufferView").get<size_t>());
		const size_t element = size * type->second, stride = view.stride ? view.stride : element;
		if (count > (size_t(1) << 28) || (count && (offset + element > view.size || (view.size - offset - element) / stride + 1 < count)))
			Fail("accessor out of range");
		const bool normalized = a.value("normalized", false);
		out.resize(count * components);
		for (size_t i = 0; i < count; ++i)
			for (uint32_t c = 0; c < components; ++c)
			{
				const unsigned char* p = view.data + offset + i * stride + c * size;
				float v = 0.f;
				if (ct == 5126) std::memcpy(&v, p, 4);
				else if (ct == 5125) { uint32_t u; std::memcpy(&u, p, 4); v = (float)u; }
				else if (ct == 5123) { uint16_t u; std::memcpy(&u, p, 2); v = normalized ? (float)u / 65535.f : (float)u; }
				else if (ct == 5122) { int16_t u; std::memcpy(&u, p, 2); v = normalized ? std::max((float)u / 32767.f, -1.f) : (float)u; }
				else if (ct == 5121) v = normalized ? (float)*p / 255.f : (float)*p;
				else v = normalized ? std::max((float)(int8_t)*p / 127.f, -1.f) : (float)(int8_t)*p;
				out[i * components + c] = v;
			}
		return count;
	}

	std::vector<HRL_uint> ReadIndices(size_t index) const
	{
		const Json& a = Array("accessors").at(index);
		const int ct = a.at("componentType").get<int>();
		const size_t size = ct == 5125 ? 4 : (ct == 5123 ? 2 : 1);
		const size_t count = a.at("count").get<size_t>(), offset = a.value("byteOffset", (size_t)0);
		const Span view = BufferView(a.at("bufferView").get<size_t>());
		const size_t stride = view.stride ? view.stride : size;
		if (count && (offset + size > view.size || (view.size - offset - size) / stride + 1 < count)) Fail("indices out of range");
		std::vector<HRL_uint> out(count);
		for (size_t i = 0; i < count; ++i)
		{
			const unsigned char* p = view.data + offset + i * stride;
			if (size == 4) std::memcpy(&out[i], p, 4);
			else if (size == 2) { uint16_t v; std::memcpy(&v, p, 2); out[i] = v; }
			else out[i] = *p;
		}
		return out;
	}

	// HRL texture of a glTF texture reference, HRL_INVALID_ID when it has none.
	HRL_id Texture(const Json& parent, const char* name)
	{
		auto ref = parent.find(name);
		if (ref == parent.end()) return HRL_INVALID_ID;
		const Json& texture = Array("textures").at(ref->at("index").get<size_t>());
		if (!texture.contains("source")) return HRL_INVALID_ID;
		const size_t image = texture["source"].get<size_t>();
		auto known = images_.find(image);
		if (known != images_.end()) return known->second;
		const Json& source = Array("images").at(image);
		std::vector<unsigned char> bytes;
		if (source.contains("uri")) bytes = ReadUri(source["uri"].get<std::string>());
		else
		{
			const Span view = BufferView(source.at("bufferView").get<size_t>());
			bytes.assign(view.data, view.data + view.size);
		}
		// Decoded by the loading threads; the surfaces get it when it is ready.
		const HRL_id id = HRL_CreateTextureAsync(reinterpret_cast<const char*>(bytes.data()), bytes.size());
		images_.emplace(image, id);
		if (id != HRL_INVALID_ID) model_.textures.push_back(id);
		return id;
	}

	// KHR_texture_transform of the base colour, applied to the coordinates: the
	// maps of a material share them.
	static glm::mat3x2 TextureTransform(const Json& m)
	{
		const Json texture = m.value("pbrMetallicRoughness", Json::object()).value("baseColorTexture", Json::object());
		const Json t = texture.value("extensions", Json::object()).value("KHR_texture_transform", Json::object());
		const std::vector<float> offset = t.value("offset", std::vector<float>{0.f, 0.f}), scale = t.value("scale", std::vector<float>{1.f, 1.f});
		if (offset.size() != 2 || scale.size() != 2) return glm::mat3x2(1.f);
		const float r = t.value("rotation", 0.f), c = std::cos(r), s = std::sin(r);
		return glm::mat3x2(glm::vec2(c, -s) * scale[0], glm::vec2(s, c) * scale[1], glm::vec2(offset[0], offset[1]));
	}

	HRL_id LoadMaterial(const Json& m)
	{
		const HRL_id id = HRL_CreateMaterial(HRL_MESH_3D_SHADER);
		const Json pbr = m.value("pbrMetallicRoughness", Json::object());
		const std::vector<float> color = pbr.value("baseColorFactor", std::vector<float>{1.f, 1.f, 1.f, 1.f});
		if (color.size() == 4)
		{
			HRL_MaterialSetVec3(id, "TintColor", color[0], color[1], color[2]);
			HRL_MaterialSetFloat(id, "BaseColorAlpha", color[3]);
		}
		if (const HRL_id t = Texture(pbr, "baseColorTexture"); t != HRL_INVALID_ID) HRL_MaterialSetTexture(id, HRL_T_ALBEDO, t);
		const float roughness = pbr.value("roughnessFactor", 1.f), metallic = pbr.value("metallicFactor", 1.f);
		if (const HRL_id t = Texture(pbr, "metallicRoughnessTexture"); t != HRL_INVALID_ID)
		{
			HRL_MaterialSetTexture(id, HRL_T_ROUGHNESS, t);
			HRL_MaterialSetTexture(id, HRL_T_METALLIC, t);
			HRL_MaterialSetInt(id, HRL_MATERIAL_PARAM_PACKED_ORM, 1);
			HRL_MaterialSetFloat(id, HRL_MATERIAL_PARAM_ROUGHNESS_FACTOR, roughness);
			HRL_MaterialSetFloat(id, HRL_MATERIAL_PARAM_METALLIC_FACTOR, metallic);
		}
		else
		{
			HRL_MaterialSetInt(id, "RoughnessUseValue", 1);
			HRL_MaterialSetFloat(id, "RoughnessValue", roughness);
			HRL_MaterialSetInt(id, "MetallicUseValue", 1);
			HRL_MaterialSetFloat(id, "MetallicValue", metallic);
		}
		if (const HRL_id t = Texture(m, "normalTexture"); t != HRL_INVALID_ID)
		{
			HRL_MaterialSetTexture(id, HRL_T_NORMAL, t);
			HRL_MaterialSetFloat(id, HRL_MATERIAL_PARAM_NORMAL_STRENGTH, m["normalTexture"].value("scale", 1.f));
		}
		if (const HRL_id t = Texture(m, "occlusionTexture"); t != HRL_INVALID_ID) HRL_MaterialSetTexture(id, HRL_T_AMBIENT_OCCLUSION, t);

		const Json extensions = m.value("extensions", Json::object());
		const std::vector<float> emissive = m.value("emissiveFactor", std::vector<float>{0.f, 0.f, 0.f});
		const float strength = extensions.value("KHR_materials_emissive_strength", Json::object()).value("emissiveStrength", 1.f);
		if (emissive.size() == 3 && emissive[0] + emissive[1] + emissive[2] > 0.f)
		{
			HRL_MaterialSetEmissiveColor(id, emissive[0], emissive[1], emissive[2], strength);
			if (const HRL_id t = Texture(m, "emissiveTexture"); t != HRL_INVALID_ID) HRL_MaterialSetTexture(id, HRL_T_EMISSIVE, t);
		}
		if (extensions.contains("KHR_materials_clearcoat"))
		{
			const Json& coat = extensions["KHR_materials_clearcoat"];
			HRL_MaterialSetFloat(id, HRL_MATERIAL_PARAM_CLEAR_COAT, coat.value("clearcoatFactor", 0.f));
			HRL_MaterialSetFloat(id, HRL_MATERIAL_PARAM_CLEAR_COAT_ROUGHNESS, coat.value("clearcoatRoughnessFactor", 0.f));
		}
		if (extensions.contains("KHR_materials_diffuse_transmission"))
			HRL_MaterialSetFloat(id, HRL_MATERIAL_PARAM_TRANSMISSION, extensions["KHR_materials_diffuse_transmission"].value("diffuseTransmissionFactor", 0.f));

		const std::string alpha = m.value("alphaMode", std::string("OPAQUE"));
		const bool glass = extensions.contains("KHR_materials_transmission") &&
			extensions["KHR_materials_transmission"].value("transmissionFactor", 0.f) > 0.f;
		if (alpha == "MASK")
		{
			// HRL cuts at 0.5.
			HRL_MaterialSetInt(id, "OpacityUseValue", 1);
			HRL_MaterialSetFloat(id, "OpacityValue", 0.5f / std::max(m.value("alphaCutoff", 0.5f), 1e-3f));
		}
		else if (alpha == "BLEND" || glass)
		{
			HRL_MaterialSetBool(id, HRL_MATERIAL_PARAM_TRANSLUCENT, HRL_TRUE);
			if (glass)
			{
				HRL_MaterialSetInt(id, "OpacityUseValue", 1);
				HRL_MaterialSetFloat(id, "OpacityValue", 0.15f);
			}
		}
		if (m.value("doubleSided", false)) HRL_MaterialSetBool(id, HRL_MATERIAL_PARAM_TWO_SIDED, HRL_TRUE);
		return id;
	}

	void VisitNode(size_t index, const glm::mat4& parent, int depth)
	{
		if (depth > 64) Fail("node hierarchy too deep");
		const Json& n = Array("nodes").at(index);
		glm::mat4 local(1.f);
		if (n.contains("matrix"))
		{
			const std::vector<float> m = n["matrix"].get<std::vector<float>>();
			if (m.size() == 16) std::memcpy(&local[0][0], m.data(), sizeof(local));
		}
		else
		{
			const std::vector<float> t = n.value("translation", std::vector<float>{0.f, 0.f, 0.f});
			const std::vector<float> r = n.value("rotation", std::vector<float>{0.f, 0.f, 0.f, 1.f});
			const std::vector<float> s = n.value("scale", std::vector<float>{1.f, 1.f, 1.f});
			if (t.size() == 3 && r.size() == 4 && s.size() == 3)
				local = glm::translate(glm::mat4(1.f), glm::vec3(t[0], t[1], t[2])) * glm::mat4_cast(glm::quat(r[3], r[0], r[1], r[2])) *
					glm::scale(glm::mat4(1.f), glm::vec3(s[0], s[1], s[2]));
		}
		const glm::mat4 world = parent * local;
		if (n.contains("mesh"))
		{
			const Json& mesh = Array("meshes").at(n["mesh"].get<size_t>());
			const std::string name = n.value("name", mesh.value("name", std::string()));
			for (const Json& p : mesh.at("primitives")) AddPrimitive(p, world, name);
		}
		for (const Json& c : n.value("children", Json::array())) VisitNode(c.get<size_t>(), world, depth + 1);
	}

	void AddPrimitive(const Json& p, const glm::mat4& world, const std::string& name)
	{
		if (p.value("mode", 4) != 4) return; // triangles only
		const Json& attributes = p.at("attributes");
		if (!attributes.contains("POSITION")) return;
		std::vector<float> position, normal, uv, tangent;
		const size_t count = ReadAccessor(attributes["POSITION"].get<size_t>(), 3, position);
		if (!count) return;
		auto read = [&](const char* key, uint32_t components, std::vector<float>& out)
		{
			if (attributes.contains(key) && ReadAccessor(attributes[key].get<size_t>(), components, out) != count) out.clear();
		};
		read("NORMAL", 3, normal);
		read("TEXCOORD_0", 2, uv);
		read("TANGENT", 4, tangent);

		HRL_GLTFModel::Primitive out;
		out.name = name;
		if (p.contains("indices")) out.indices = ReadIndices(p["indices"].get<size_t>());
		else
		{
			out.indices.resize(count);
			for (size_t i = 0; i < count; ++i) out.indices[i] = (HRL_uint)i;
		}
		out.indices.resize(out.indices.size() / 3 * 3);
		for (HRL_uint i : out.indices)
			if (i >= count) Fail("vertex index out of range");
		const glm::mat3 linear(world);
		// A mirrored node reverses the winding of its triangles.
		const bool mirrored = glm::determinant(linear) < 0.f;
		if (mirrored)
			for (size_t i = 0; i + 2 < out.indices.size(); i += 3) std::swap(out.indices[i + 1], out.indices[i + 2]);
		const glm::mat3 normalMatrix = glm::transpose(glm::inverse(linear));

		std::vector<glm::vec3> P(count), N(count, glm::vec3(0.f)), T(count, glm::vec3(0.f)), B(count, glm::vec3(0.f));
		std::vector<glm::vec2> UV(count, glm::vec2(0.f));
		const glm::mat3x2 uvTransform = p.contains("material") ? TextureTransform(Array("materials").at(p["material"].get<size_t>())) : glm::mat3x2(1.f);
		for (size_t i = 0; i < count; ++i)
		{
			P[i] = glm::vec3(world * glm::vec4(position[i * 3], position[i * 3 + 1], position[i * 3 + 2], 1.f));
			// HRL textures start at the bottom row, glTF ones at the top.
			if (!uv.empty())
			{
				const glm::vec2 t = uvTransform * glm::vec3(uv[i * 2], uv[i * 2 + 1], 1.f);
				UV[i] = glm::vec2(t.x, 1.f - t.y);
			}
			if (!normal.empty()) N[i] = normalMatrix * glm::vec3(normal[i * 3], normal[i * 3 + 1], normal[i * 3 + 2]);
			model_.min = glm::min(model_.min, P[i]);
			model_.max = glm::max(model_.max, P[i]);
		}
		for (size_t i = 0; i + 2 < out.indices.size(); i += 3)
		{
			const HRL_uint a = out.indices[i], b = out.indices[i + 1], c = out.indices[i + 2];
			const glm::vec3 e1 = P[b] - P[a], e2 = P[c] - P[a];
			if (normal.empty()) { const glm::vec3 n = glm::cross(e1, e2); N[a] += n; N[b] += n; N[c] += n; }
			if (!tangent.empty()) continue;
			const glm::vec2 d1 = UV[b] - UV[a], d2 = UV[c] - UV[a];
			const float det = d1.x * d2.y - d2.x * d1.y;
			if (std::abs(det) < 1e-12f) continue;
			const glm::vec3 t = (e1 * d2.y - e2 * d1.y) / det, s = (e2 * d1.x - e1 * d2.x) / det;
			for (HRL_uint v : {a, b, c}) { T[v] += t; B[v] += s; }
		}
		out.vertices.resize(count);
		for (size_t i = 0; i < count; ++i)
		{
			const float length = glm::length(N[i]);
			const glm::vec3 n = length > 1e-12f ? N[i] / length : glm::vec3(0.f, 1.f, 0.f);
			glm::vec3 t = T[i], b = B[i];
			if (!tangent.empty())
			{
				t = linear * glm::vec3(tangent[i * 4], tangent[i * 4 + 1], tangent[i * 4 + 2]);
				b = glm::cross(n, t) * (tangent[i * 4 + 3] < 0.f ? -1.f : 1.f) * (mirrored ? -1.f : 1.f);
			}
			t -= n * glm::dot(n, t);
			t = glm::dot(t, t) > 1e-16f ? glm::normalize(t) : glm::vec3(0.f);
			b = glm::dot(b, b) > 1e-16f ? glm::normalize(b) : glm::vec3(0.f);
			HRL_Vertex3D& v = out.vertices[i];
			v = HRL_Vertex3D{};
			for (int c = 0; c < 3; ++c)
			{
				v.position[c] = P[i][c];
				v.normal[c] = n[c];
				v.tangent[c] = t[c];
				v.bitangent[c] = b[c];
			}
			v.uv[0] = UV[i].x;
			v.uv[1] = UV[i].y;
		}
		if (p.contains("material")) out.material = model_.materials.at(p["material"].get<size_t>());
		else
		{
			if (defaultMaterial_ == HRL_INVALID_ID) model_.materials.push_back(defaultMaterial_ = LoadMaterial(Json::object()));
			out.material = defaultMaterial_;
		}
		if (!out.indices.empty()) model_.primitives.push_back(std::move(out));
	}

	HRL_GLTFModel& model_;
	std::string folder_;
	Json json_;
	std::vector<unsigned char> glb_;
	std::vector<std::vector<unsigned char>> buffers_;
	std::unordered_map<size_t, HRL_id> images_;
	HRL_id defaultMaterial_ = HRL_INVALID_ID;
};
} // namespace

HRL_GLTFModel* HRL_LoadGLTF(const char* _path)
{
	if (!_path || !_path[0])
	{
		SetErrorCode(HRL_INVALID_VALUE, HRL_SEVERITY_ERROR, "HRL_LoadGLTF: invalid path");
		return nullptr;
	}
	auto model = std::make_unique<HRL_GLTFModel>();
	std::string error;
	try
	{
		Importer importer(_path, *model);
		importer.Run();
		return model.release();
	}
	catch (const ImportError& e) { error = e.message; }
	catch (const std::exception& e) { error = e.what(); }
	for (HRL_id m : model->materials) HRL_DeleteMaterial(m);
	for (HRL_id t : model->textures) HRL_DeleteTexture(t);
	SetErrorCode(HRL_INVALID_FILE_FORMAT, HRL_SEVERITY_ERROR, "HRL_LoadGLTF: " + error);
	return nullptr;
}

void HRL_FreeGLTF(HRL_GLTFModel* _model) { delete _model; }

size_t HRL_GetGLTFPrimitiveCount(const HRL_GLTFModel* _model) { return _model ? _model->primitives.size() : 0; }

int HRL_GetGLTFPrimitive(const HRL_GLTFModel* _model, size_t _index, HRL_GLTFPrimitive* _primitive)
{
	if (!_model || !_primitive || _index >= _model->primitives.size())
	{
		SetErrorCode(HRL_INVALID_VALUE, HRL_SEVERITY_ERROR, "HRL_GetGLTFPrimitive: invalid model or index");
		return HRL_FALSE;
	}
	const HRL_GLTFModel::Primitive& p = _model->primitives[_index];
	_primitive->name = p.name.c_str();
	_primitive->vertices = p.vertices.data();
	_primitive->vertex_count = p.vertices.size();
	_primitive->indices = p.indices.data();
	_primitive->index_count = p.indices.size();
	_primitive->material = p.material;
	return HRL_TRUE;
}

int HRL_GetGLTFBounds(const HRL_GLTFModel* _model, float* _min, float* _max)
{
	if (!_model || !_min || !_max) return HRL_FALSE;
	for (int c = 0; c < 3; ++c) { _min[c] = _model->min[c]; _max[c] = _model->max[c]; }
	return HRL_TRUE;
}

size_t HRL_CreateMeshesFromGLTF(const HRL_GLTFModel* _model, HRL_id _sceneid, HRL_id* _meshes, size_t _capacity)
{
	if (!_model) return 0;
	size_t created = 0;
	for (const HRL_GLTFModel::Primitive& p : _model->primitives)
	{
		const HRL_id mesh = HRL_CreateMesh3D(_sceneid, p.vertices.data(), p.vertices.size(), p.indices.data(), p.indices.size());
		if (mesh == HRL_INVALID_ID) continue;
		HRL_SetMeshMaterial(mesh, p.material);
		if (_meshes && created < _capacity) _meshes[created] = mesh;
		++created;
	}
	return created;
}
