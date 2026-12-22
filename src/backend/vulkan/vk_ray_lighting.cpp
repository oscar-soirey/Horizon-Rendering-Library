// HRL native Vulkan backend - ray traced indirect light (hardware ray queries).
//
// Per viewport, from the depth and the G-buffer:
//   global illumination : one path per pixel at half resolution (ray_gi.frag),
//   reflections         : one ray per smooth pixel at full resolution (ray_reflections.frag),
// each accumulated over the frames with reprojection (ray_temporal.frag), then
// filtered along the surfaces (ray_filter.frag). indirect.frag shades the
// surfaces with the results. The accumulated light is also what the next frame
// reads at the hit points on screen, which gives every further bounce.
#include "vk_renderer_internal.h"

namespace hrlvk
{
namespace
{
struct RayPush { glm::vec4 rect, size, params; };
constexpr uint32_t kDiffuseIterations = 4;    // steps 1, 2, 4, 8 at half resolution
constexpr uint32_t kReflectionIterations = 3;
constexpr float kDiffuseFrames = 40.f, kReflectionFrames = 24.f;

bool EnsureImage(Image& image, uint32_t w, uint32_t h, const char* name, bool& recreated)
{
	if (image && image.extent.width == w && image.extent.height == h) return true;
	Dev().DestroyImage(image);
	ImageDesc d;
	d.format = kHdrFormat;
	d.width = w;
	d.height = h;
	d.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
	recreated = true;
	return Dev().CreateImage(d, image, name);
}
} // namespace

void DestroyRayHistory(RayHistory& h)
{
	for (Image* i : {&h.diffuse[0], &h.diffuse[1], &h.reflection[0], &h.reflection[1], &h.geometry[0], &h.geometry[1]}) Dev().DestroyImage(*i);
	h = RayHistory{};
}

RayFrame BeginRayLighting(FrameGraph& graph, SceneGPU& gpu, bool diffuse, bool reflections)
{
	RayFrame f;
	RayHistory& h = gpu.rays;
	if (!diffuse && !reflections)
	{
		if (h.geometry[0]) DestroyRayHistory(h);
		return f;
	}
	const uint32_t w = gpu.width, hgt = gpu.height, hw = (w + 1) / 2, hh = (hgt + 1) / 2;
	bool recreated = false, ok = true;
	for (uint32_t i = 0; i < 2; ++i)
	{
		ok = ok && EnsureImage(h.geometry[i], hw, hh, "ray geometry", recreated);
		if (diffuse) ok = ok && EnsureImage(h.diffuse[i], hw, hh, "ray diffuse light", recreated);
		if (reflections) ok = ok && EnsureImage(h.reflection[i], w, hgt, "ray reflections", recreated);
	}
	if (!ok) { DestroyRayHistory(h); return f; }
	// Images that did not exist, or frames skipped: start again.
	const bool valid = h.valid && !recreated && h.lastFrame + 1 == Dev().FrameNumber() && h.hasDiffuse == diffuse && h.hasReflections == reflections;
	f.historyValid = valid;
	const uint32_t previous = h.index, current = h.index ^ 1u;
	f.geometry = graph.Import(h.geometry[current]);
	f.previousGeometry = graph.Import(h.geometry[previous]);
	if (diffuse) { f.diffuseHistory = graph.Import(h.diffuse[current]); f.previousDiffuse = graph.Import(h.diffuse[previous]); }
	if (reflections) { f.reflectionHistory = graph.Import(h.reflection[current]); f.previousReflection = graph.Import(h.reflection[previous]); }
	if (!valid)
	{
		auto& clear = graph.AddPass("ray history clear", nullptr).Color(f.previousGeometry, VK_ATTACHMENT_LOAD_OP_CLEAR);
		if (diffuse) clear.Color(f.previousDiffuse, VK_ATTACHMENT_LOAD_OP_CLEAR);
		if (reflections) graph.AddPass("ray history clear", nullptr).Color(f.previousReflection, VK_ATTACHMENT_LOAD_OP_CLEAR);
	}
	auto transient = [&](uint32_t tw, uint32_t th, const char* name)
	{
		ImageDesc d;
		d.format = kHdrFormat;
		d.width = tw;
		d.height = th;
		d.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
		return graph.CreateTransient(d, name);
	};
	if (diffuse)
		for (FrameGraph::Handle& t : f.diffuseWork) { t = transient(hw, hh, "ray diffuse work"); if (!graph.GetImage(t).handle) return RayFrame{}; }
	if (reflections)
		for (FrameGraph::Handle& t : f.reflectionWork) { t = transient(w, hgt, "ray reflection work"); if (!graph.GetImage(t).handle) return RayFrame{}; }
	f.diffuse = diffuse;
	f.reflections = reflections;
	h.index = current;
	h.valid = true;
	h.hasDiffuse = diffuse;
	h.hasReflections = reflections;
	h.lastFrame = Dev().FrameNumber();
	return f;
}

RayLight AddRayLighting(FrameGraph& graph, SceneGPU& gpu, const RayFrame& f, const RayViewInput& in, bool firstViewport)
{
	RayLight out;
	if (!f.diffuse && !f.reflections) return out;
	const VkAttachmentLoadOp load = firstViewport ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD;
	const float frame = (float)(Dev().FrameNumber() % 65536u);
	RayPush push{glm::vec4(in.x, in.y, in.w, in.h),
		glm::vec4(1.f / (float)gpu.width, 1.f / (float)gpu.height, frame, f.historyValid ? 1.f : 0.f), glm::vec4(0.f)};
	const HRL_VulkanRenderSettings& settings = R.settings;

	// Fullscreen pass over the viewport. inputs[2..5] are bindings 2 to 5 of the ray set (0 : none).
	auto addPass = [&](const char* name, VkPipeline pipeline, FrameGraph::Handle target, bool half,
		std::initializer_list<FrameGraph::Handle> inputs, const glm::vec4& params, VkAttachmentLoadOp loadOp)
	{
		VkDescriptorSet set = AllocFrameSet(R.raySetLayout);
		if (!set) return;
		VkDescriptorImageInfo infos[6];
		VkWriteDescriptorSet writes[6]{};
		uint32_t count = 0, binding = 2;
		auto bind = [&](uint32_t b, VkImageView view, VkSampler sampler)
		{
			infos[count] = {sampler, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
			writes[count] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
			writes[count].dstSet = set;
			writes[count].dstBinding = b;
			writes[count].descriptorCount = 1;
			writes[count].descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
			writes[count].pImageInfo = &infos[count];
			++count;
		};
		bind(0, gpu.depth.view, R.pointClamp);
		bind(1, graph.GetImage(in.normal).view, R.pointClamp);
		for (FrameGraph::Handle h : inputs)
		{
			// Light of the previous frame: linear; geometry: exact texels.
			if (h) bind(binding, graph.GetImage(h).view, binding == 3 ? R.linearClamp : R.pointClamp);
			++binding;
		}
		vkUpdateDescriptorSets(Dev().device, count, writes, 0, nullptr);
		RayPush p = push;
		p.params = params;
		const float s = half ? 0.5f : 1.f;
		// Every texel whose pixel is in the viewport.
		const float x0 = std::ceil(in.x * s), y0 = std::ceil(in.y * s), x1 = std::ceil((in.x + in.w) * s), y1 = std::ceil((in.y + in.h) * s);
		const VkDescriptorSet viewSet = in.viewSet;
		auto& pass = graph.AddPass(name, [=](VkCommandBuffer c)
		{
			const VkViewport vp{x0, y0, x1 - x0, y1 - y0, 0.f, 1.f};
			const VkRect2D scissor{{(int32_t)x0, (int32_t)y0}, {(uint32_t)(x1 - x0), (uint32_t)(y1 - y0)}};
			vkCmdSetViewport(c, 0, 1, &vp);
			vkCmdSetScissor(c, 0, 1, &scissor);
			vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);
			const VkDescriptorSet sets[3] = {viewSet, R.bindlessSet, set};
			vkCmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_GRAPHICS, R.rayLayout, 0, 3, sets, 0, nullptr);
			vkCmdPushConstants(c, R.rayLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(p), &p);
			vkCmdDraw(c, 3, 1, 0, 0);
		});
		pass.Use(in.depth, Access::Sampled).Use(in.normal, Access::Sampled).Use(in.shadows, Access::Sampled).Use(in.pointShadows, Access::Sampled);
		if (in.media[0]) pass.Use(in.media[0], Access::Sampled).Use(in.media[1], Access::Sampled);
		for (FrameGraph::Handle h : inputs) if (h) pass.Use(h, Access::Sampled);
		pass.Color(target, loadOp);
	};
	addPass("ray geometry", R.rayGeometryPipeline, f.geometry, true, {}, glm::vec4(0.f), load);

	auto accumulate = [&](bool reflection, FrameGraph::Handle raw, FrameGraph::Handle spare, FrameGraph::Handle history, FrameGraph::Handle previous)
	{
		addPass(reflection ? "reflection accumulation" : "gi accumulation", reflection ? R.rayTemporalReflectionPipeline : R.rayTemporalPipeline,
			history, !reflection, {raw, previous, f.previousGeometry, in.motion},
			glm::vec4(reflection ? kReflectionFrames : kDiffuseFrames, 0.f, 0.f, 0.f), load);
		FrameGraph::Handle source = history, target = spare, other = raw;
		const uint32_t iterations = reflection ? kReflectionIterations : kDiffuseIterations;
		for (uint32_t i = 0; i < iterations; ++i)
		{
			addPass(reflection ? "reflection filter" : "gi filter", reflection ? R.rayFilterReflectionPipeline : R.rayFilterPipeline,
				target, !reflection, {source, 0, f.geometry}, glm::vec4((float)(1u << i), settings.reflection_max_roughness, 0.f, 0.f),
				VK_ATTACHMENT_LOAD_OP_LOAD);
			source = target;
			std::swap(target, other);
		}
		return source;
	};
	const float maxRadiance = 64.f;
	if (f.diffuse)
	{
		addPass("ray traced gi", R.rayGIPipeline, f.diffuseWork[0], true, {0, f.previousDiffuse, f.previousGeometry},
			glm::vec4((float)std::clamp(settings.gi_bounces, 1, 4), maxRadiance, 0.f, 0.f), VK_ATTACHMENT_LOAD_OP_LOAD);
		out.diffuse = accumulate(false, f.diffuseWork[0], f.diffuseWork[1], f.diffuseHistory, f.previousDiffuse);
	}
	if (f.reflections)
	{
		const FrameGraph::Handle known = f.diffuse ? f.previousDiffuse : f.previousGeometry;
		RayPush saved = push;
		if (!f.diffuse) push.size.w = 0.f; // no light of the previous frame to read
		addPass("ray traced reflections", R.rayReflectionPipeline, f.reflectionWork[0], false, {0, known, f.previousGeometry},
			glm::vec4(settings.reflection_max_roughness, maxRadiance, 0.f, 0.f), VK_ATTACHMENT_LOAD_OP_LOAD);
		push = saved;
		out.reflection = accumulate(true, f.reflectionWork[0], f.reflectionWork[1], f.reflectionHistory, f.previousReflection);
	}
	out.geometry = f.geometry;
	return out;
}
} // namespace hrlvk
