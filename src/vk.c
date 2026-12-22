// Vulkan sprite renderer (see vk.h). One pipeline: textured, vertex-coloured quads with XNA 3.1's
// alpha blending (src alpha, 1 - src alpha) and linear, clamped sampling. Textures stay in their
// .xnb formats (DXT1/3/5 as BC1/2/3, Color as B8G8R8A8) when the device samples them.
#include "vk.h"

#include <SDL3/SDL.h>
#include <SDL3/SDL_vulkan.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vulkan/vulkan.h>

#include "sprite_vert.h"   // build/shaders: glslangValidator --vn output
#include "sprite_frag.h"

enum { FRAMES = 2, MAX_QUADS = 32768, MAX_BATCHES = 8192, MAX_SETS = 1024, MAX_SWAP = 8 };

typedef struct { float x, y, u, v; uint32_t rgba; } Vertex;

typedef struct {
	VkImage image;
	VkDeviceMemory mem;
	VkImageView view;
	VkDescriptorSet set;
	int w, h;
	// dynamic textures
	uint8_t *pending;
	int dirty;
	VkBuffer staging[FRAMES];
	VkDeviceMemory staging_mem[FRAMES];
	void *staging_map[FRAMES];
	struct GpuTexLink *link;
} GpuTex;

typedef struct GpuTexLink { GpuTex *tex; struct GpuTexLink *next; } GpuTexLink;

typedef struct { GpuTex *tex; uint32_t first, count; } Batch;

static struct {
	SDL_Window *win;
	bool headless, vsync;
	VkInstance inst;
	VkPhysicalDevice phys;
	VkDevice dev;
	uint32_t qfam;
	VkQueue queue;
	VkSurfaceKHR surface;
	VkSwapchainKHR swap;
	VkFormat swap_fmt;
	VkExtent2D swap_ext;
	uint32_t swap_count;
	VkImage swap_img[MAX_SWAP];
	VkSemaphore render_done[MAX_SWAP];
	bool swap_stale;
	VkCommandPool pool;
	VkDescriptorPool dpool;
	VkDescriptorSetLayout dsl;
	VkPipelineLayout layout;
	VkPipeline pipe;
	VkRenderPass rpass;
	VkSampler sampler;
	VkImage target;
	VkDeviceMemory target_mem;
	VkImageView target_view;
	VkFramebuffer fb;
	VkBuffer index_buf;
	VkDeviceMemory index_mem;
	bool bc_ok;
	char device_name[256];
	struct {
		VkCommandBuffer cmd;
		VkFence fence;
		VkSemaphore acquired;
		VkBuffer vbuf;
		VkDeviceMemory vmem;
		Vertex *verts;
	} f[FRAMES];
	int cur;
	bool in_frame;
	uint32_t quads;
	Batch batch[MAX_BATCHES];
	int nbatch;
	GpuTex *dyn[8];
	int ndyn;
	GpuTexLink *all;   // every texture, for shutdown
} V;

static void track(GpuTex *g)
{
	GpuTexLink *l = malloc(sizeof *l);
	l->tex = g;
	l->next = V.all;
	V.all = l;
}

#define CHECK(x) do { VkResult r_ = (x); if (r_ != VK_SUCCESS) { fprintf(stderr, "vulkan: %s failed (%d)\n", #x, r_); return -1; } } while (0)

static uint32_t mem_type(uint32_t bits, VkMemoryPropertyFlags want)
{
	VkPhysicalDeviceMemoryProperties mp;
	vkGetPhysicalDeviceMemoryProperties(V.phys, &mp);
	for (uint32_t i = 0; i < mp.memoryTypeCount; i++)
		if ((bits >> i & 1) && (mp.memoryTypes[i].propertyFlags & want) == want) return i;
	return UINT32_MAX;
}

static int make_buffer(VkDeviceSize size, VkBufferUsageFlags usage, VkBuffer *buf, VkDeviceMemory *mem, void **map)
{
	VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = size, .usage = usage };
	CHECK(vkCreateBuffer(V.dev, &bi, NULL, buf));
	VkMemoryRequirements mr;
	vkGetBufferMemoryRequirements(V.dev, *buf, &mr);
	VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size,
		.memoryTypeIndex = mem_type(mr.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) };
	CHECK(vkAllocateMemory(V.dev, &ai, NULL, mem));
	CHECK(vkBindBufferMemory(V.dev, *buf, *mem, 0));
	if (map) CHECK(vkMapMemory(V.dev, *mem, 0, size, 0, map));
	return 0;
}

static int make_image(int w, int h, int levels, VkFormat fmt, VkImageUsageFlags usage, VkImage *img, VkDeviceMemory *mem, VkImageView *view)
{
	VkImageCreateInfo ii = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = fmt,
		.extent = { (uint32_t)w, (uint32_t)h, 1 }, .mipLevels = (uint32_t)levels, .arrayLayers = 1,
		.samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL, .usage = usage,
		.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED };
	CHECK(vkCreateImage(V.dev, &ii, NULL, img));
	VkMemoryRequirements mr;
	vkGetImageMemoryRequirements(V.dev, *img, &mr);
	VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = mr.size,
		.memoryTypeIndex = mem_type(mr.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) };
	if (ai.memoryTypeIndex == UINT32_MAX) ai.memoryTypeIndex = mem_type(mr.memoryTypeBits, 0);
	CHECK(vkAllocateMemory(V.dev, &ai, NULL, mem));
	CHECK(vkBindImageMemory(V.dev, *img, *mem, 0));
	VkImageViewCreateInfo vi = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = *img, .viewType = VK_IMAGE_VIEW_TYPE_2D,
		.format = fmt, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, (uint32_t)levels, 0, 1 } };
	CHECK(vkCreateImageView(V.dev, &vi, NULL, view));
	return 0;
}

static void barrier(VkCommandBuffer cmd, VkImage img, int levels, VkImageLayout from, VkImageLayout to,
	VkAccessFlags src_a, VkAccessFlags dst_a, VkPipelineStageFlags src_s, VkPipelineStageFlags dst_s)
{
	VkImageMemoryBarrier b = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .srcAccessMask = src_a, .dstAccessMask = dst_a,
		.oldLayout = from, .newLayout = to, .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
		.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = img,
		.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, (uint32_t)levels, 0, 1 } };
	vkCmdPipelineBarrier(cmd, src_s, dst_s, 0, 0, NULL, 0, NULL, 1, &b);
}

static VkCommandBuffer one_shot_begin(void)
{
	VkCommandBufferAllocateInfo ai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = V.pool,
		.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
	VkCommandBuffer cmd;
	vkAllocateCommandBuffers(V.dev, &ai, &cmd);
	VkCommandBufferBeginInfo bi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
	vkBeginCommandBuffer(cmd, &bi);
	return cmd;
}

static void one_shot_end(VkCommandBuffer cmd)
{
	vkEndCommandBuffer(cmd);
	VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cmd };
	vkQueueSubmit(V.queue, 1, &si, VK_NULL_HANDLE);
	vkQueueWaitIdle(V.queue);
	vkFreeCommandBuffers(V.dev, V.pool, 1, &cmd);
}

static VkDescriptorSet make_set(VkImageView view)
{
	VkDescriptorSetAllocateInfo ai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = V.dpool,
		.descriptorSetCount = 1, .pSetLayouts = &V.dsl };
	VkDescriptorSet set;
	if (vkAllocateDescriptorSets(V.dev, &ai, &set) != VK_SUCCESS) return VK_NULL_HANDLE;
	VkDescriptorImageInfo ii = { V.sampler, view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
	VkWriteDescriptorSet w = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = set, .descriptorCount = 1,
		.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ii };
	vkUpdateDescriptorSets(V.dev, 1, &w, 0, NULL);
	return set;
}

static size_t level_size(int fmt, int w, int h)
{
	if (fmt == XNB_COLOR) return (size_t)w * h * 4;
	size_t bw = (size_t)((w + 3) / 4), bh = (size_t)((h + 3) / 4);
	return bw * bh * (fmt == XNB_DXT1 ? 8 : 16);
}

void vk_upload(Tex *t)
{
	if (!V.dev || t->gpu || t->dynamic) return;
	const XnbTexture *x = &t->xnb;
	GpuTex *g = calloc(1, sizeof *g);
	g->w = t->w;
	g->h = t->h;
	VkFormat fmt = x->format == XNB_DXT1 ? VK_FORMAT_BC1_RGBA_UNORM_BLOCK : x->format == XNB_DXT3 ? VK_FORMAT_BC2_UNORM_BLOCK
		: x->format == XNB_DXT5 ? VK_FORMAT_BC3_UNORM_BLOCK : VK_FORMAT_B8G8R8A8_UNORM;
	int levels = x->levels;
	uint8_t *decoded = NULL;
	if (x->format != XNB_COLOR && !V.bc_ok) {
		decoded = xnb_texture_rgba(x);   // no BC sampling: level 0 as RGBA
		fmt = VK_FORMAT_R8G8B8A8_UNORM;
		levels = 1;
	}
	make_image(g->w, g->h, levels, fmt, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, &g->image, &g->mem, &g->view);
	size_t total = 0;
	for (int l = 0; l < levels; l++) total += decoded ? (size_t)g->w * g->h * 4 : x->size[l];
	VkBuffer sb;
	VkDeviceMemory sm;
	void *map;
	make_buffer(total ? total : 4, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, &sb, &sm, &map);
	VkCommandBuffer cmd = one_shot_begin();
	barrier(cmd, g->image, levels, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0,
		VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
	size_t off = 0;
	for (int l = 0; l < levels; l++) {
		int lw = g->w >> l, lh = g->h >> l;
		if (lw < 1) lw = 1;
		if (lh < 1) lh = 1;
		size_t n = decoded ? (size_t)g->w * g->h * 4 : x->size[l];
		size_t want = decoded ? n : level_size(x->format, lw, lh);
		memcpy((uint8_t *)map + off, decoded ? decoded : x->data[l], n < want ? n : want);
		VkBufferImageCopy c = { .bufferOffset = off, .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, (uint32_t)l, 0, 1 },
			.imageExtent = { (uint32_t)lw, (uint32_t)lh, 1 } };
		vkCmdCopyBufferToImage(cmd, sb, g->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
		off += n;
	}
	barrier(cmd, g->image, levels, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
		VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
	one_shot_end(cmd);
	vkDestroyBuffer(V.dev, sb, NULL);
	vkFreeMemory(V.dev, sm, NULL);
	free(decoded);
	g->set = make_set(g->view);
	track(g);
	t->gpu = g;
}

void vk_dynamic(Tex *t)
{
	if (!V.dev || t->gpu) return;
	GpuTex *g = calloc(1, sizeof *g);
	g->w = t->w;
	g->h = t->h;
	make_image(g->w, g->h, 1, VK_FORMAT_B8G8R8A8_UNORM, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, &g->image, &g->mem, &g->view);
	for (int i = 0; i < FRAMES; i++)
		make_buffer((VkDeviceSize)g->w * g->h * 4, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, &g->staging[i], &g->staging_mem[i], &g->staging_map[i]);
	g->pending = calloc((size_t)g->w * g->h, 4);
	VkCommandBuffer cmd = one_shot_begin();
	barrier(cmd, g->image, 1, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, 0, VK_ACCESS_SHADER_READ_BIT,
		VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
	one_shot_end(cmd);
	g->set = make_set(g->view);
	if (V.ndyn < 8) V.dyn[V.ndyn++] = g;
	track(g);
	t->gpu = g;
}

void vk_dynamic_set(Tex *t, const uint8_t *bgra)
{
	if (!t->gpu) vk_dynamic(t);
	GpuTex *g = t->gpu;
	if (!g) return;
	memcpy(g->pending, bgra, (size_t)g->w * g->h * 4);
	g->dirty = 1;   // copied into the image at the start of the next frame
}

// --- setup ---

static VkShaderModule shader(const uint32_t *code, size_t size)
{
	VkShaderModuleCreateInfo ci = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = size, .pCode = code };
	VkShaderModule m = VK_NULL_HANDLE;
	vkCreateShaderModule(V.dev, &ci, NULL, &m);
	return m;
}

static int make_swapchain(void)
{
	VkSurfaceCapabilitiesKHR caps;
	CHECK(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(V.phys, V.surface, &caps));
	uint32_t n = 0;
	vkGetPhysicalDeviceSurfaceFormatsKHR(V.phys, V.surface, &n, NULL);
	VkSurfaceFormatKHR fmts[64];
	if (n > 64) n = 64;
	vkGetPhysicalDeviceSurfaceFormatsKHR(V.phys, V.surface, &n, fmts);
	VkSurfaceFormatKHR pick = fmts[0];
	for (uint32_t i = 0; i < n; i++)   // the game is in gamma space: a UNORM swapchain, no sRGB encode
		if (fmts[i].format == VK_FORMAT_B8G8R8A8_UNORM || fmts[i].format == VK_FORMAT_R8G8B8A8_UNORM) { pick = fmts[i]; break; }
	VkExtent2D ext = caps.currentExtent;
	if (ext.width == UINT32_MAX) {
		int w, h;
		SDL_GetWindowSizeInPixels(V.win, &w, &h);
		ext.width = (uint32_t)w;
		ext.height = (uint32_t)h;
	}
	if (!ext.width || !ext.height) return 1;   // minimised: try later
	uint32_t count = caps.minImageCount + 1;
	if (caps.maxImageCount && count > caps.maxImageCount) count = caps.maxImageCount;
	VkPresentModeKHR mode = VK_PRESENT_MODE_FIFO_KHR;
	if (!V.vsync) {
		uint32_t pm = 0;
		VkPresentModeKHR modes[16];
		vkGetPhysicalDeviceSurfacePresentModesKHR(V.phys, V.surface, &pm, NULL);
		if (pm > 16) pm = 16;
		vkGetPhysicalDeviceSurfacePresentModesKHR(V.phys, V.surface, &pm, modes);
		for (uint32_t i = 0; i < pm; i++) if (modes[i] == VK_PRESENT_MODE_MAILBOX_KHR) mode = modes[i];
		for (uint32_t i = 0; i < pm && mode == VK_PRESENT_MODE_FIFO_KHR; i++) if (modes[i] == VK_PRESENT_MODE_IMMEDIATE_KHR) mode = modes[i];
	}
	VkSwapchainKHR old = V.swap;
	VkSwapchainCreateInfoKHR ci = { VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR, .surface = V.surface, .minImageCount = count,
		.imageFormat = pick.format, .imageColorSpace = pick.colorSpace, .imageExtent = ext, .imageArrayLayers = 1,
		.imageUsage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT,
		.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE, .preTransform = caps.currentTransform,
		.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR, .presentMode = mode, .clipped = VK_TRUE, .oldSwapchain = old };
	CHECK(vkCreateSwapchainKHR(V.dev, &ci, NULL, &V.swap));
	if (old) vkDestroySwapchainKHR(V.dev, old, NULL);
	V.swap_fmt = pick.format;
	V.swap_ext = ext;
	V.swap_count = MAX_SWAP;
	vkGetSwapchainImagesKHR(V.dev, V.swap, &V.swap_count, V.swap_img);
	for (uint32_t i = 0; i < V.swap_count; i++) {
		if (V.render_done[i]) continue;
		VkSemaphoreCreateInfo si = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
		vkCreateSemaphore(V.dev, &si, NULL, &V.render_done[i]);
	}
	V.swap_stale = false;
	return 0;
}

int vk_init(SDL_Window *win, bool vsync, char *err, size_t errlen)
{
	memset(&V, 0, sizeof V);
	V.win = win;
	V.headless = !win;
	V.vsync = vsync;
	const char *exts[16];
	uint32_t next = 0;
	if (win) {
		Uint32 n = 0;
		const char *const *se = SDL_Vulkan_GetInstanceExtensions(&n);
		for (Uint32 i = 0; i < n && next < 16; i++) exts[next++] = se[i];
	}
	VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "Don't Be Nervous Talking To Girls",
		.pEngineName = "dbntg-native", .apiVersion = VK_API_VERSION_1_1 };
	VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app,
		.enabledExtensionCount = next, .ppEnabledExtensionNames = exts };
	if (vkCreateInstance(&ici, NULL, &V.inst) != VK_SUCCESS) { snprintf(err, errlen, "no Vulkan driver"); return -1; }
	if (win && !SDL_Vulkan_CreateSurface(win, V.inst, NULL, &V.surface)) { snprintf(err, errlen, "no Vulkan surface: %s", SDL_GetError()); return -1; }
	uint32_t np = 0;
	vkEnumeratePhysicalDevices(V.inst, &np, NULL);
	VkPhysicalDevice devs[16];
	if (np > 16) np = 16;
	vkEnumeratePhysicalDevices(V.inst, &np, devs);
	// Prefer a device that can present; among them a discrete GPU, then an integrated one.
	int best = -1, best_score = -1;
	for (uint32_t i = 0; i < np; i++) {
		uint32_t nq = 0;
		vkGetPhysicalDeviceQueueFamilyProperties(devs[i], &nq, NULL);
		VkQueueFamilyProperties qp[16];
		if (nq > 16) nq = 16;
		vkGetPhysicalDeviceQueueFamilyProperties(devs[i], &nq, qp);
		for (uint32_t q = 0; q < nq; q++) {
			if (!(qp[q].queueFlags & VK_QUEUE_GRAPHICS_BIT)) continue;
			VkBool32 present = VK_TRUE;
			if (V.surface) vkGetPhysicalDeviceSurfaceSupportKHR(devs[i], q, V.surface, &present);
			if (!present) continue;
			VkPhysicalDeviceProperties pr;
			vkGetPhysicalDeviceProperties(devs[i], &pr);
			int score = pr.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU ? 3 : pr.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU ? 2 : 1;
			if (score > best_score) { best_score = score; best = (int)i; V.qfam = q; }
			break;
		}
	}
	if (best < 0) { snprintf(err, errlen, "no Vulkan device can draw here"); return -1; }
	V.phys = devs[best];
	VkPhysicalDeviceProperties pr;
	vkGetPhysicalDeviceProperties(V.phys, &pr);
	snprintf(V.device_name, sizeof V.device_name, "%s", pr.deviceName);
	VkPhysicalDeviceFeatures feat;
	vkGetPhysicalDeviceFeatures(V.phys, &feat);
	V.bc_ok = feat.textureCompressionBC;
	float prio = 1.0f;
	VkDeviceQueueCreateInfo qi = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = V.qfam, .queueCount = 1, .pQueuePriorities = &prio };
	const char *dexts[] = { VK_KHR_SWAPCHAIN_EXTENSION_NAME };
	VkPhysicalDeviceFeatures en = { .textureCompressionBC = V.bc_ok };
	VkDeviceCreateInfo dci = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &qi,
		.enabledExtensionCount = V.headless ? 0 : 1, .ppEnabledExtensionNames = dexts, .pEnabledFeatures = &en };
	if (vkCreateDevice(V.phys, &dci, NULL, &V.dev) != VK_SUCCESS) { snprintf(err, errlen, "Vulkan device creation failed"); return -1; }
	vkGetDeviceQueue(V.dev, V.qfam, 0, &V.queue);

	VkCommandPoolCreateInfo pci = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, .queueFamilyIndex = V.qfam };
	CHECK(vkCreateCommandPool(V.dev, &pci, NULL, &V.pool));
	VkDescriptorPoolSize ps = { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, MAX_SETS };
	VkDescriptorPoolCreateInfo dpi = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = MAX_SETS, .poolSizeCount = 1, .pPoolSizes = &ps };
	CHECK(vkCreateDescriptorPool(V.dev, &dpi, NULL, &V.dpool));
	VkDescriptorSetLayoutBinding b = { 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL };
	VkDescriptorSetLayoutCreateInfo dli = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 1, .pBindings = &b };
	CHECK(vkCreateDescriptorSetLayout(V.dev, &dli, NULL, &V.dsl));
	VkPushConstantRange pcr = { VK_SHADER_STAGE_VERTEX_BIT, 0, 8 };
	VkPipelineLayoutCreateInfo pli = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &V.dsl,
		.pushConstantRangeCount = 1, .pPushConstantRanges = &pcr };
	CHECK(vkCreatePipelineLayout(V.dev, &pli, NULL, &V.layout));
	VkSamplerCreateInfo sci = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .magFilter = VK_FILTER_LINEAR, .minFilter = VK_FILTER_LINEAR,
		.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR, .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
		.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
		.maxLod = VK_LOD_CLAMP_NONE };
	CHECK(vkCreateSampler(V.dev, &sci, NULL, &V.sampler));

	// The game's 1280x720 image and its render pass.
	VkAttachmentDescription att = { 0, VK_FORMAT_R8G8B8A8_UNORM, VK_SAMPLE_COUNT_1_BIT, VK_ATTACHMENT_LOAD_OP_CLEAR,
		VK_ATTACHMENT_STORE_OP_STORE, VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_DONT_CARE,
		VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL };
	VkAttachmentReference ref = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
	VkSubpassDescription sub = { 0, VK_PIPELINE_BIND_POINT_GRAPHICS, .colorAttachmentCount = 1, .pColorAttachments = &ref };
	VkSubpassDependency dep = { VK_SUBPASS_EXTERNAL, 0, VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
		VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, 0 };
	VkRenderPassCreateInfo rpi = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, .attachmentCount = 1, .pAttachments = &att,
		.subpassCount = 1, .pSubpasses = &sub, .dependencyCount = 1, .pDependencies = &dep };
	CHECK(vkCreateRenderPass(V.dev, &rpi, NULL, &V.rpass));
	if (make_image(VK_GAME_W, VK_GAME_H, 1, VK_FORMAT_R8G8B8A8_UNORM, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
		&V.target, &V.target_mem, &V.target_view)) { snprintf(err, errlen, "can't make the render target"); return -1; }
	VkFramebufferCreateInfo fbi = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, .renderPass = V.rpass, .attachmentCount = 1,
		.pAttachments = &V.target_view, .width = VK_GAME_W, .height = VK_GAME_H, .layers = 1 };
	CHECK(vkCreateFramebuffer(V.dev, &fbi, NULL, &V.fb));

	// The pipeline.
	VkShaderModule vs = shader(sprite_vert_spv, sizeof sprite_vert_spv), fs = shader(sprite_frag_spv, sizeof sprite_frag_spv);
	VkPipelineShaderStageCreateInfo st[2] = {
		{ VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = vs, .pName = "main" },
		{ VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = fs, .pName = "main" } };
	VkVertexInputBindingDescription vb = { 0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX };
	VkVertexInputAttributeDescription va[3] = { { 0, 0, VK_FORMAT_R32G32_SFLOAT, 0 }, { 1, 0, VK_FORMAT_R32G32_SFLOAT, 8 },
		{ 2, 0, VK_FORMAT_R8G8B8A8_UNORM, 16 } };
	VkPipelineVertexInputStateCreateInfo vis = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO, .vertexBindingDescriptionCount = 1,
		.pVertexBindingDescriptions = &vb, .vertexAttributeDescriptionCount = 3, .pVertexAttributeDescriptions = va };
	VkPipelineInputAssemblyStateCreateInfo ias = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST };
	VkPipelineViewportStateCreateInfo vps = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .scissorCount = 1 };
	VkPipelineRasterizationStateCreateInfo rs = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .polygonMode = VK_POLYGON_MODE_FILL,
		.cullMode = VK_CULL_MODE_NONE, .lineWidth = 1.0f };
	VkPipelineMultisampleStateCreateInfo ms = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT };
	VkPipelineColorBlendAttachmentState blend = { VK_TRUE, VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, VK_BLEND_OP_ADD,
		VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, VK_BLEND_OP_ADD, 0xF };
	VkPipelineColorBlendStateCreateInfo cbs = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 1, .pAttachments = &blend };
	VkDynamicState dyn[2] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR };
	VkPipelineDynamicStateCreateInfo ds = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, .dynamicStateCount = 2, .pDynamicStates = dyn };
	VkGraphicsPipelineCreateInfo gpi = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .stageCount = 2, .pStages = st,
		.pVertexInputState = &vis, .pInputAssemblyState = &ias, .pViewportState = &vps, .pRasterizationState = &rs,
		.pMultisampleState = &ms, .pColorBlendState = &cbs, .pDynamicState = &ds, .layout = V.layout, .renderPass = V.rpass };
	CHECK(vkCreateGraphicsPipelines(V.dev, VK_NULL_HANDLE, 1, &gpi, NULL, &V.pipe));
	vkDestroyShaderModule(V.dev, vs, NULL);
	vkDestroyShaderModule(V.dev, fs, NULL);

	// Quads share one index buffer; each frame has its own vertex buffer.
	uint32_t *idx;
	if (make_buffer((VkDeviceSize)MAX_QUADS * 6 * 4, VK_BUFFER_USAGE_INDEX_BUFFER_BIT, &V.index_buf, &V.index_mem, (void **)&idx)) return -1;
	for (uint32_t q = 0; q < MAX_QUADS; q++) {
		uint32_t b0 = q * 4;
		uint32_t *o = idx + q * 6;
		o[0] = b0; o[1] = b0 + 1; o[2] = b0 + 2; o[3] = b0 + 1; o[4] = b0 + 3; o[5] = b0 + 2;
	}
	for (int i = 0; i < FRAMES; i++) {
		VkCommandBufferAllocateInfo ai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = V.pool,
			.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1 };
		CHECK(vkAllocateCommandBuffers(V.dev, &ai, &V.f[i].cmd));
		VkFenceCreateInfo fi = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, .flags = VK_FENCE_CREATE_SIGNALED_BIT };
		CHECK(vkCreateFence(V.dev, &fi, NULL, &V.f[i].fence));
		VkSemaphoreCreateInfo si = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
		CHECK(vkCreateSemaphore(V.dev, &si, NULL, &V.f[i].acquired));
		if (make_buffer((VkDeviceSize)MAX_QUADS * 4 * sizeof(Vertex), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, &V.f[i].vbuf, &V.f[i].vmem, (void **)&V.f[i].verts)) return -1;
	}
	if (!V.headless && make_swapchain() < 0) { snprintf(err, errlen, "can't make the swapchain"); return -1; }
	return 0;
}

const char *vk_device_name(void) { return V.device_name; }
void vk_window_resized(void) { V.swap_stale = true; }
void vk_set_vsync(bool on) { if (V.vsync != on) { V.vsync = on; V.swap_stale = true; } }

void vk_shutdown(void)
{
	if (!V.dev) return;
	vkDeviceWaitIdle(V.dev);
	VkDevice d = V.dev;
	for (GpuTexLink *l = V.all, *n; l; l = n) {
		GpuTex *g = l->tex;
		vkDestroyImageView(d, g->view, NULL);
		vkDestroyImage(d, g->image, NULL);
		vkFreeMemory(d, g->mem, NULL);
		for (int i = 0; i < FRAMES; i++) {
			if (g->staging[i]) vkDestroyBuffer(d, g->staging[i], NULL);
			if (g->staging_mem[i]) vkFreeMemory(d, g->staging_mem[i], NULL);
		}
		free(g->pending);
		free(g);
		n = l->next;
		free(l);
	}
	for (int i = 0; i < FRAMES; i++) {
		vkDestroyFence(d, V.f[i].fence, NULL);
		vkDestroySemaphore(d, V.f[i].acquired, NULL);
		vkDestroyBuffer(d, V.f[i].vbuf, NULL);
		vkFreeMemory(d, V.f[i].vmem, NULL);
	}
	for (uint32_t i = 0; i < MAX_SWAP; i++) if (V.render_done[i]) vkDestroySemaphore(d, V.render_done[i], NULL);
	vkDestroyBuffer(d, V.index_buf, NULL);
	vkFreeMemory(d, V.index_mem, NULL);
	vkDestroyPipeline(d, V.pipe, NULL);
	vkDestroyFramebuffer(d, V.fb, NULL);
	vkDestroyImageView(d, V.target_view, NULL);
	vkDestroyImage(d, V.target, NULL);
	vkFreeMemory(d, V.target_mem, NULL);
	vkDestroyRenderPass(d, V.rpass, NULL);
	vkDestroySampler(d, V.sampler, NULL);
	vkDestroyPipelineLayout(d, V.layout, NULL);
	vkDestroyDescriptorSetLayout(d, V.dsl, NULL);
	vkDestroyDescriptorPool(d, V.dpool, NULL);   // frees the sets
	vkDestroyCommandPool(d, V.pool, NULL);       // frees the command buffers
	if (V.swap) vkDestroySwapchainKHR(d, V.swap, NULL);
	vkDestroyDevice(d, NULL);
	if (V.surface) SDL_Vulkan_DestroySurface(V.inst, V.surface, NULL);
	vkDestroyInstance(V.inst, NULL);
	memset(&V, 0, sizeof V);
}

// --- frames ---

static void frame_begin(Color clear)
{
	if (V.in_frame) return;
	VkCommandBuffer cmd = V.f[V.cur].cmd;
	vkWaitForFences(V.dev, 1, &V.f[V.cur].fence, VK_TRUE, UINT64_MAX);
	vkResetCommandBuffer(cmd, 0);
	VkCommandBufferBeginInfo bi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT };
	vkBeginCommandBuffer(cmd, &bi);
	for (int i = 0; i < V.ndyn; i++) {
		GpuTex *g = V.dyn[i];
		if (!g->dirty) continue;
		g->dirty--;
		memcpy(g->staging_map[V.cur], g->pending, (size_t)g->w * g->h * 4);
		barrier(cmd, g->image, 1, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_ACCESS_SHADER_READ_BIT,
			VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
		VkBufferImageCopy c = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageExtent = { (uint32_t)g->w, (uint32_t)g->h, 1 } };
		vkCmdCopyBufferToImage(cmd, g->staging[V.cur], g->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
		barrier(cmd, g->image, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT,
			VK_ACCESS_SHADER_READ_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT);
	}
	VkClearValue cv = { .color = { { clear.r / 255.0f, clear.g / 255.0f, clear.b / 255.0f, clear.a / 255.0f } } };
	VkRenderPassBeginInfo rbi = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, .renderPass = V.rpass, .framebuffer = V.fb,
		.renderArea = { { 0, 0 }, { VK_GAME_W, VK_GAME_H } }, .clearValueCount = 1, .pClearValues = &cv };
	vkCmdBeginRenderPass(cmd, &rbi, VK_SUBPASS_CONTENTS_INLINE);
	VkViewport vp = { 0, 0, VK_GAME_W, VK_GAME_H, 0, 1 };
	VkRect2D sc = { { 0, 0 }, { VK_GAME_W, VK_GAME_H } };
	vkCmdSetViewport(cmd, 0, 1, &vp);
	vkCmdSetScissor(cmd, 0, 1, &sc);
	vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, V.pipe);
	float push[2] = { 2.0f / VK_GAME_W, 2.0f / VK_GAME_H };
	vkCmdPushConstants(cmd, V.layout, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof push, push);
	VkDeviceSize zero = 0;
	vkCmdBindVertexBuffers(cmd, 0, 1, &V.f[V.cur].vbuf, &zero);
	vkCmdBindIndexBuffer(cmd, V.index_buf, 0, VK_INDEX_TYPE_UINT32);
	V.quads = 0;
	V.nbatch = 0;
	V.in_frame = true;
}

static void flush(void)
{
	VkCommandBuffer cmd = V.f[V.cur].cmd;
	for (int i = 0; i < V.nbatch; i++) {
		Batch *b = &V.batch[i];
		vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, V.layout, 0, 1, &b->tex->set, 0, NULL);
		vkCmdDrawIndexed(cmd, b->count * 6, 1, b->first * 6, 0, 0);
	}
	V.nbatch = 0;
}

static uint32_t pack(Color c) { return (uint32_t)c.r | (uint32_t)c.g << 8 | (uint32_t)c.b << 16 | (uint32_t)c.a << 24; }

static void quad(GpuTex *g, Vec2 pos, Rect src, Color c, float rot, Vec2 origin, Vec2 scale, int fx)
{
	if (!V.in_frame) frame_begin(rgba(0, 0, 0, 255));
	if (!g || V.quads >= MAX_QUADS) return;
	if (V.nbatch == MAX_BATCHES) flush();
	Batch *last = V.nbatch ? &V.batch[V.nbatch - 1] : NULL;
	if (last && last->tex == g && last->first + last->count == V.quads) last->count++;
	else V.batch[V.nbatch++] = (Batch){ g, V.quads, 1 };
	float s = sinf(rot), co = cosf(rot);
	float u0 = (float)src.x / (float)g->w, v0 = (float)src.y / (float)g->h;
	float u1 = (float)(src.x + src.w) / (float)g->w, v1 = (float)(src.y + src.h) / (float)g->h;
	if (fx & 1) { float t = u0; u0 = u1; u1 = t; }
	if (fx & 2) { float t = v0; v0 = v1; v1 = t; }
	Vertex *v = V.f[V.cur].verts + V.quads * 4;
	uint32_t col = pack(c);
	for (int k = 0; k < 4; k++) {
		float cx = (float)(k & 1), cy = (float)(k >> 1);
		float lx = (cx * (float)src.w - origin.x) * scale.x, ly = (cy * (float)src.h - origin.y) * scale.y;
		v[k].x = pos.x + lx * co - ly * s;
		v[k].y = pos.y + lx * s + ly * co;
		v[k].u = cx ? u1 : u0;
		v[k].v = cy ? v1 : v0;
		v[k].rgba = col;
	}
	V.quads++;
}

static void r_clear(Color c) { frame_begin(c); }
static void r_begin(void) {}
static void r_end(void) {}

static void r_sprite(Tex *t, Vec2 pos, Rect src, Color c, float rot, Vec2 origin, Vec2 scale, int fx)
{
	if (!t->gpu) { if (t->dynamic) vk_dynamic(t); else vk_upload(t); }
	quad(t->gpu, pos, src, c, rot, origin, scale, fx);
}

// DrawString as XNA/FNA lay it out: each glyph is a sprite from the font sheet whose origin moves
// by the pen position plus the glyph's cropping offset.
static void r_text(Font *f, const char *text, Vec2 pos, Color c, float rot, Vec2 origin, Vec2 scale, int fx)
{
	Tex *t = &f->tex;
	if (!t->gpu) vk_upload(t);
	float cx = 0.0f, cy = 0.0f;
	bool first = true;
	for (const char *s = text; *s;) {
		uint32_t ch = utf8_next(&s);
		if (ch == '\r') continue;
		if (ch == '\n') { cx = 0.0f; cy += (float)f->xnb.line_spacing; first = true; continue; }
		int i = font_glyph(f, ch);
		if (i < 0) continue;
		const float *k = f->xnb.kern[i];
		if (first) { cx += fabsf(k[0]); first = false; }
		else cx += f->xnb.spacing + k[0];
		XnbRect g = f->xnb.glyph[i], cr = f->xnb.crop[i];
		Rect src = { g.x, g.y, g.w, g.h };
		quad(t->gpu, pos, src, c, rot, vec2(origin.x - (cx + (float)cr.x), origin.y - (cy + (float)cr.y)), scale, fx);
		cx += k[1] + k[2];
	}
}

const SpriteRenderer vk_renderer = { r_clear, r_begin, r_end, r_sprite, r_text };

void vk_frame_end(void)
{
	if (!V.in_frame) frame_begin(rgba(0, 0, 0, 255));
	flush();
	VkCommandBuffer cmd = V.f[V.cur].cmd;
	vkCmdEndRenderPass(cmd);   // the target is now TRANSFER_SRC
	uint32_t img = UINT32_MAX;
	VkSemaphore wait = VK_NULL_HANDLE;
	if (!V.headless) {
		if (V.swap_stale) { vkDeviceWaitIdle(V.dev); make_swapchain(); }
		VkResult r = V.swap_stale ? VK_ERROR_OUT_OF_DATE_KHR
			: vkAcquireNextImageKHR(V.dev, V.swap, UINT64_MAX, V.f[V.cur].acquired, VK_NULL_HANDLE, &img);
		if (r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR) {
			if (r == VK_SUBOPTIMAL_KHR) V.swap_stale = true;
			wait = V.f[V.cur].acquired;
			VkImage si = V.swap_img[img];
			barrier(cmd, si, 1, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT,
				VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
			VkClearColorValue black = { { 0, 0, 0, 1 } };
			VkImageSubresourceRange range = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
			vkCmdClearColorImage(cmd, si, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &black, 1, &range);
			// Fit 16:9 in the window, centred (black bars where the shapes differ).
			int32_t ww = (int32_t)V.swap_ext.width, wh = (int32_t)V.swap_ext.height;
			int32_t dw = ww, dh = ww * VK_GAME_H / VK_GAME_W;
			if (dh > wh) { dh = wh; dw = wh * VK_GAME_W / VK_GAME_H; }
			int32_t dx = (ww - dw) / 2, dy = (wh - dh) / 2;
			VkImageBlit bl = { { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, { { 0, 0, 0 }, { VK_GAME_W, VK_GAME_H, 1 } },
				{ VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, { { dx, dy, 0 }, { dx + dw, dy + dh, 1 } } };
			vkCmdBlitImage(cmd, V.target, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, si, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &bl, VK_FILTER_LINEAR);
			barrier(cmd, si, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_ACCESS_TRANSFER_WRITE_BIT, 0,
				VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
		} else {
			V.swap_stale = true;
			img = UINT32_MAX;
		}
	}
	vkEndCommandBuffer(cmd);
	VkPipelineStageFlags ws = VK_PIPELINE_STAGE_TRANSFER_BIT;
	VkSemaphore signal = img != UINT32_MAX ? V.render_done[img] : VK_NULL_HANDLE;
	VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO, .waitSemaphoreCount = wait ? 1 : 0, .pWaitSemaphores = &wait,
		.pWaitDstStageMask = &ws, .commandBufferCount = 1, .pCommandBuffers = &cmd,
		.signalSemaphoreCount = signal ? 1 : 0, .pSignalSemaphores = &signal };
	vkResetFences(V.dev, 1, &V.f[V.cur].fence);
	vkQueueSubmit(V.queue, 1, &si, V.f[V.cur].fence);
	if (img != UINT32_MAX) {
		VkPresentInfoKHR pi = { VK_STRUCTURE_TYPE_PRESENT_INFO_KHR, .waitSemaphoreCount = 1, .pWaitSemaphores = &signal,
			.swapchainCount = 1, .pSwapchains = &V.swap, .pImageIndices = &img };
		VkResult r = vkQueuePresentKHR(V.queue, &pi);
		if (r == VK_ERROR_OUT_OF_DATE_KHR || r == VK_SUBOPTIMAL_KHR) V.swap_stale = true;
	}
	V.cur = (V.cur + 1) % FRAMES;
	V.in_frame = false;
}

int vk_read_frame(uint8_t *rgba)
{
	vkDeviceWaitIdle(V.dev);
	VkBuffer b;
	VkDeviceMemory m;
	void *map;
	if (make_buffer((VkDeviceSize)VK_GAME_W * VK_GAME_H * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT, &b, &m, &map)) return -1;
	VkCommandBuffer cmd = one_shot_begin();
	VkBufferImageCopy c = { .imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .imageExtent = { VK_GAME_W, VK_GAME_H, 1 } };
	vkCmdCopyImageToBuffer(cmd, V.target, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, b, 1, &c);
	one_shot_end(cmd);
	memcpy(rgba, map, (size_t)VK_GAME_W * VK_GAME_H * 4);
	vkDestroyBuffer(V.dev, b, NULL);
	vkFreeMemory(V.dev, m, NULL);
	return 0;
}
