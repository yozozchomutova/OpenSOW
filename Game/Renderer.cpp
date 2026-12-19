// Renderer.cpp - Vulkan 2D renderer (see Renderer.h)
#include "SowCommon.h"
#include "Renderer.h"
#include "Surface.h"
#include "Sprites.h"
#include "TextUi.h"
#include "Font.h"
#include <volk.h>
#include <SDL3/SDL_vulkan.h>
#include <algorithm>
#include <climits>
#include <cmath>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include "RendererShaders.inc"                       // SPIR-V, built from Shaders/

// Hybrid laptops (Windows): ask the NVIDIA / AMD drivers for the dedicated GPU
#ifdef _WIN32
extern "C" {
__declspec(dllexport) DWORD NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif

namespace Gfx {

// Image memory comes from big blocks (drivers limit the number of allocations)
struct MemBlock { VkDeviceMemory mem; uint32_t type; std::vector<std::pair<VkDeviceSize, VkDeviceSize>> free; };
struct Alloc { MemBlock* block = nullptr; VkDeviceSize off = 0, size = 0; };

struct Texture
{
    VkImage img = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkDescriptorSet set = VK_NULL_HANDLE;
    int pool = -1;
    Alloc mem;
    int w = 0, h = 0;
    unsigned gen = 0;                                // device generation it belongs to
    bool ready = false;                              // has pixels, in shader-read layout
};

struct Vertex { float x, y, u, v; Color c; };
enum { STENCIL_OFF, STENCIL_TEST, STENCIL_WRITE, STENCIL_KINDS };   // pipeline per kind
struct Stencil { BYTE kind, cmp, write, ref; };
inline bool operator==(const Stencil& a, const Stencil& b) { return !memcmp(&a, &b, sizeof a); }
struct Instance { float rect[4], uv[4]; Color c; float extra[4]; };   // sprite_inst.vert
struct ShaderFrame { float seconds = 0, zoom = 1, x = 0, y = 0; float params[SHADER_PARAMS] = {}; };
struct Push { float xf[4]; ShaderFrame frame; };
static_assert(sizeof(Push) <= 128, "more than every GPU supports");
enum Layer : BYTE { LAYER_SCENE, LAYER_LIGHT, LAYER_WARP };
struct Batch { Texture* tex; Blend blend; Stencil st; UINT first, count; Shader* shader; int frame; bool instanced, glow; Layer layer; };
struct Target { Texture* tex = nullptr; VkFramebuffer fb = VK_NULL_HANDLE; };
struct DepthImage { VkImage img = VK_NULL_HANDLE; VkImageView view = VK_NULL_HANDLE; Alloc mem; };
struct Buffer { VkBuffer buf = VK_NULL_HANDLE; VkDeviceMemory mem = VK_NULL_HANDLE; void* map = nullptr; VkDeviceSize cap = 0; };
struct Upload { Texture* t; std::vector<BYTE> px; int rowBytes; };   // rows tightly packed
struct Capture { Texture* src; Texture* dst; };
struct DescPool { VkDescriptorPool pool; int used; };

// Pipelines are made on first use, for every device again
struct Shader
{
    std::vector<uint32_t> vert, frag;                // empty = built-in
    float params[SHADER_PARAMS] = {};
    unsigned gen = 0;
    bool failed = false;
    VkShaderModule vs = VK_NULL_HANDLE, fs = VK_NULL_HANDLE;
    VkPipeline pipes[2][STENCIL_KINDS + 1][BLEND_COUNT] = {};   // [instanced][stencil kind or FLOAT_PASS]
};

static const VkDeviceSize kBlockSize = 32 << 20;
static const int kPoolSets = 1024;
static const VkFormat kSceneFormat = VK_FORMAT_B8G8R8A8_UNORM;
static const VkFormat kFloatFormat = VK_FORMAT_R16G16B16A16_SFLOAT;   // light, glow and warp maps
enum { FLOAT_PASS = STENCIL_KINDS, BLEND_MULADD = BLEND_COUNT };      // MULADD: dst + dst * src

static VkInstance               s_inst;
static VkDebugUtilsMessengerEXT s_messenger;
static VkPhysicalDevice         s_gpu;
static VkDevice                 s_dev;
static VkQueue                  s_queue;
static uint32_t                 s_queueFamily;
static VkSurfaceKHR             s_surface;
static VkSwapchainKHR           s_swap;
static VkFormat                 s_swapFormat;
static VkExtent2D               s_swapExtent;
static bool                     s_swapVsync, s_swapDirty;
static std::vector<VkImageView>   s_swapViews;
static std::vector<VkFramebuffer> s_swapFbs;
static std::vector<VkSemaphore>   s_renderDone;    // per swapchain image
static VkSemaphore              s_acquired;
static VkFence                  s_frameFence;
static VkCommandPool            s_cmdPool;
static VkCommandBuffer          s_cmd;
static VkRenderPass             s_scenePass, s_swapPass;
static VkPipeline               s_scenePipes[STENCIL_KINDS][BLEND_COUNT], s_swapPipes[BLEND_COUNT];
static VkFormat                 s_stencilFormat;
static DepthImage               s_stencil;           // scene masks
static VkDescriptorSetLayout    s_setLayout;
static VkPipelineLayout         s_pipeLayout;
static VkShaderModule           s_vs, s_fs, s_instVs;
static VkSampler                s_sampler;
static VkPhysicalDeviceMemoryProperties s_memProps;
static std::vector<DescPool>  s_pools;
static std::vector<MemBlock*> s_blocks;
static Buffer s_vb, s_ib, s_staging;
static SDL_Window* s_window;
static unsigned s_gen = 1;
static bool s_failed, s_lastVsynced;
static std::string s_adapterName;
static Texture* s_scene;                             // game-resolution frame, scaled at Present
static VkFramebuffer s_sceneFb;
static UINT s_overlayFrom = UINT_MAX;                // first overlay batch
static float s_scale = 1.f;                          // SetWorldScale

// Battlefield effects: made on first use
static Target s_world, s_lightMap, s_warpMap, s_glowMap, s_blur[2];
static VkRenderPass     s_floatPass;
static VkPipelineLayout s_postLayout;                // three textures
static VkShaderModule   s_lightMapFs, s_blurFs, s_postFs;
static VkPipeline       s_floatPipes[BLEND_COUNT], s_lightMul, s_lightAdd, s_blurPipe, s_postPipe;
static bool s_fxFailed;
static UINT s_lightAt = UINT_MAX, s_worldEnd = UINT_MAX;   // batch indices
static float s_bloom;
static bool s_glowOn;
static std::vector<Glow> s_glows;

static std::vector<Vertex> s_verts;
static std::vector<Batch>  s_batches;
static std::vector<Instance> s_instances;
static std::vector<ShaderFrame> s_frames;            // shader inputs used by the queued batches
static ShaderFrame s_frame;
static Shader* s_shader;                             // UseShader
static std::unordered_set<Shader*> s_shaders;
static Stencil s_test = { STENCIL_OFF, 0, 0, 0 };    // MaskTest
struct SurfaceTex { Texture* tex = nullptr; bool pending = false; };

static Texture* s_white;
static std::unordered_map<SowFrame, Texture*>    s_sprites, s_masks, s_shapes;
static std::unordered_map<SowFrame, std::vector<RECT>> s_maskRects;   // StampMask geometry
static std::unordered_map<SowFrame, Glow> s_frameGlows;
static std::unordered_map<SowFrame, Texture*> s_smokes, s_contacts;
static std::unordered_map<std::string, Texture*> s_texts;
static std::unordered_map<const SowSurface*, SurfaceTex> s_surfaces;   // uploaded at Present
static std::unordered_set<Texture*> s_live;          // textures holding GPU objects
static std::vector<Texture*> s_garbage, s_garbageInFlight;   // freed, destroyed when the GPU is done
static std::vector<Upload>  s_uploads;               // recorded at Present
static std::vector<Capture> s_captures;

static bool Ok(VkResult r) { return r == VK_SUCCESS; }

// ---------------------------------------------------------------------------
// Memory
// ---------------------------------------------------------------------------

static int MemoryType(uint32_t bits, VkMemoryPropertyFlags props)
{
    for (uint32_t i = 0; i < s_memProps.memoryTypeCount; ++i)
        if ((bits & (1u << i)) && (s_memProps.memoryTypes[i].propertyFlags & props) == props) return (int)i;
    return -1;
}

// First fit in the block's free list (offset, size; sorted)
static bool TakeRange(MemBlock* b, const VkMemoryRequirements& rq, Alloc& a)
{
    auto& f = b->free;
    for (size_t i = 0; i < f.size(); ++i) {
        const VkDeviceSize off = f[i].first, end = off + f[i].second;
        const VkDeviceSize at = (off + rq.alignment - 1) / rq.alignment * rq.alignment;
        if (at + rq.size > end) continue;
        f.erase(f.begin() + i);
        if (at + rq.size < end) f.insert(f.begin() + i, { at + rq.size, end - at - rq.size });
        if (at > off) f.insert(f.begin() + i, { off, at - off });
        a.block = b; a.off = at; a.size = rq.size;
        return true;
    }
    return false;
}

static void ReleaseMemory(Alloc& a)
{
    if (!a.block) return;
    auto& f = a.block->free;
    auto it = std::lower_bound(f.begin(), f.end(), std::make_pair(a.off, (VkDeviceSize)0));
    it = f.insert(it, { a.off, a.size });
    if (it + 1 != f.end() && it->first + it->second == (it + 1)->first) {
        it->second += (it + 1)->second;
        f.erase(it + 1);
    }
    if (it != f.begin() && (it - 1)->first + (it - 1)->second == it->first) {
        (it - 1)->second += it->second;
        f.erase(it);
    }
    a = Alloc();
}

static bool BindImageMemory(VkImage img, Alloc& a)
{
    VkMemoryRequirements rq;
    vkGetImageMemoryRequirements(s_dev, img, &rq);
    int type = MemoryType(rq.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (type < 0) type = MemoryType(rq.memoryTypeBits, 0);
    if (type < 0) return false;
    bool found = false;
    for (MemBlock* b : s_blocks)
        if (b->type == (uint32_t)type && TakeRange(b, rq, a)) { found = true; break; }
    if (!found) {
        VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
        ai.allocationSize = max(kBlockSize, rq.size);
        ai.memoryTypeIndex = (uint32_t)type;
        VkDeviceMemory mem;
        if (!Ok(vkAllocateMemory(s_dev, &ai, NULL, &mem))) return false;
        MemBlock* b = new MemBlock{ mem, (uint32_t)type, { { 0, ai.allocationSize } } };
        s_blocks.push_back(b);
        if (!TakeRange(b, rq, a)) return false;
    }
    return Ok(vkBindImageMemory(s_dev, img, a.block->mem, a.off));
}

static void FreeBuffer(Buffer& b)
{
    vkDestroyBuffer(s_dev, b.buf, NULL);
    vkFreeMemory(s_dev, b.mem, NULL);
    b = Buffer();
}

// Mapped host buffer of at least size bytes; only called while the GPU is not using it
static bool EnsureBuffer(Buffer& b, VkDeviceSize size, VkBufferUsageFlags usage)
{
    if (b.buf && size <= b.cap && !(b.cap > (64 << 20) && size * 4 < b.cap)) return true;
    FreeBuffer(b);
    const VkDeviceSize cap = max(size + size / 2, (VkDeviceSize)(64 << 10));
    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
    bi.size = cap;
    bi.usage = usage;
    bi.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (!Ok(vkCreateBuffer(s_dev, &bi, NULL, &b.buf))) { b.buf = VK_NULL_HANDLE; return false; }
    VkMemoryRequirements rq;
    vkGetBufferMemoryRequirements(s_dev, b.buf, &rq);
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
    const int type = MemoryType(rq.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    ai.allocationSize = rq.size;
    ai.memoryTypeIndex = (uint32_t)type;
    if (type < 0 || !Ok(vkAllocateMemory(s_dev, &ai, NULL, &b.mem)) ||
        !Ok(vkBindBufferMemory(s_dev, b.buf, b.mem, 0)) || !Ok(vkMapMemory(s_dev, b.mem, 0, VK_WHOLE_SIZE, 0, &b.map))) {
        FreeBuffer(b);
        return false;
    }
    b.cap = cap;
    return true;
}

// ---------------------------------------------------------------------------
// Textures (GPU side)
// ---------------------------------------------------------------------------

static bool AllocSet(Texture* t)
{
    int p = (int)s_pools.size() - 1;
    if (p < 0 || s_pools[p].used >= kPoolSets) {
        for (p = 0; p < (int)s_pools.size() && s_pools[p].used >= kPoolSets; ++p) {}
        if (p == (int)s_pools.size()) {
            VkDescriptorPoolSize ps = { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, (uint32_t)kPoolSets };
            VkDescriptorPoolCreateInfo pi = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
            pi.flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT;
            pi.maxSets = kPoolSets;
            pi.poolSizeCount = 1;
            pi.pPoolSizes = &ps;
            VkDescriptorPool pool;
            if (!Ok(vkCreateDescriptorPool(s_dev, &pi, NULL, &pool))) return false;
            s_pools.push_back({ pool, 0 });
        }
    }
    VkDescriptorSetAllocateInfo ai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
    ai.descriptorPool = s_pools[p].pool;
    ai.descriptorSetCount = 1;
    ai.pSetLayouts = &s_setLayout;
    if (!Ok(vkAllocateDescriptorSets(s_dev, &ai, &t->set))) { t->set = VK_NULL_HANDLE; return false; }
    t->pool = p;
    ++s_pools[p].used;
    return true;
}

static void DestroyGpu(Texture* t)
{
    if (s_dev) {
        if (t->set) {
            vkFreeDescriptorSets(s_dev, s_pools[t->pool].pool, 1, &t->set);
            --s_pools[t->pool].used;
        }
        vkDestroyImageView(s_dev, t->view, NULL);
        vkDestroyImage(s_dev, t->img, NULL);
        ReleaseMemory(t->mem);
    }
    t->set = VK_NULL_HANDLE;
    t->view = VK_NULL_HANDLE;
    t->img = VK_NULL_HANDLE;
    t->mem = Alloc();
    t->pool = -1;
    t->ready = false;
}

static void DestroyAll(std::vector<Texture*>& v)
{
    for (Texture* t : v) { DestroyGpu(t); delete t; }
    v.clear();
}

// Sampled image with its descriptor set, no pixels yet
static Texture* NewImage(int w, int h, VkFormat fmt, VkImageUsageFlags usage)
{
    if (!s_dev || w <= 0 || h <= 0) return nullptr;
    Texture* t = new Texture;
    t->w = w; t->h = h; t->gen = s_gen;
    VkImageCreateInfo ii = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
    ii.imageType = VK_IMAGE_TYPE_2D;
    ii.format = fmt;
    ii.extent = { (uint32_t)w, (uint32_t)h, 1 };
    ii.mipLevels = 1;
    ii.arrayLayers = 1;
    ii.samples = VK_SAMPLE_COUNT_1_BIT;
    ii.tiling = VK_IMAGE_TILING_OPTIMAL;
    ii.usage = usage | VK_IMAGE_USAGE_SAMPLED_BIT;
    ii.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ii.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    bool ok = Ok(vkCreateImage(s_dev, &ii, NULL, &t->img)) && BindImageMemory(t->img, t->mem);
    if (ok) {
        VkImageViewCreateInfo vi = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
        vi.image = t->img;
        vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vi.format = fmt;
        vi.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        ok = Ok(vkCreateImageView(s_dev, &vi, NULL, &t->view)) && AllocSet(t);
    }
    if (!ok) {
        DestroyGpu(t);
        delete t;
        return nullptr;
    }
    VkDescriptorImageInfo di = { s_sampler, t->view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL };
    VkWriteDescriptorSet wr = { VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET };
    wr.dstSet = t->set;
    wr.descriptorCount = 1;
    wr.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    wr.pImageInfo = &di;
    vkUpdateDescriptorSets(s_dev, 1, &wr, 0, NULL);
    s_live.insert(t);
    return t;
}

static VkImageMemoryBarrier Barrier(VkImage img, VkImageLayout from, VkImageLayout to, VkAccessFlags src, VkAccessFlags dst)
{
    VkImageMemoryBarrier b = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
    b.srcAccessMask = src;
    b.dstAccessMask = dst;
    b.oldLayout = from;
    b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = img;
    b.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
    return b;
}

// ---------------------------------------------------------------------------
// Device
// ---------------------------------------------------------------------------

template <class Map> static void DeleteAll(Map& m)
{
    for (auto& it : m) FreeTexture(it.second);
    m.clear();
}

static void ClearCaches()
{
    DeleteAll(s_sprites);
    DeleteAll(s_masks);
    DeleteAll(s_shapes);
    DeleteAll(s_texts);
    for (auto& it : s_surfaces) FreeTexture(it.second.tex);
    s_surfaces.clear();
    FreeTexture(s_white);
    FreeTexture(s_scene);
}

static void DestroySwapViews()
{
    for (VkFramebuffer f : s_swapFbs) vkDestroyFramebuffer(s_dev, f, NULL);
    for (VkImageView v : s_swapViews) vkDestroyImageView(s_dev, v, NULL);
    for (VkSemaphore s : s_renderDone) vkDestroySemaphore(s_dev, s, NULL);
    s_swapFbs.clear();
    s_swapViews.clear();
    s_renderDone.clear();
}

static void DestroyPipes(VkPipeline* p, int n = BLEND_COUNT)
{
    for (int i = 0; i < n; ++i) { vkDestroyPipeline(s_dev, p[i], NULL); p[i] = VK_NULL_HANDLE; }
}

static Shader s_builtIn;                             // instanced draws without a custom shader

// The GPU must not be using it
static void DestroyShaderGpu(Shader& s)
{
    if (s_dev && s.gen == s_gen) {
        DestroyPipes(&s.pipes[0][0][0], 2 * (STENCIL_KINDS + 1) * BLEND_COUNT);
        vkDestroyShaderModule(s_dev, s.vs, NULL);
        vkDestroyShaderModule(s_dev, s.fs, NULL);
    }
    memset(s.pipes, 0, sizeof s.pipes);
    s.vs = s.fs = VK_NULL_HANDLE;
    s.gen = 0;
    s.failed = false;
}

static void DestroyStencil()
{
    if (s_dev) {
        vkDestroyImageView(s_dev, s_stencil.view, NULL);
        vkDestroyImage(s_dev, s_stencil.img, NULL);
        ReleaseMemory(s_stencil.mem);
    }
    s_stencil = DepthImage();
}

// The GPU must be done with them
static void DestroyTargets()
{
    for (Target* t : { &s_world, &s_lightMap, &s_warpMap, &s_glowMap, &s_blur[0], &s_blur[1] }) {
        if (s_dev) vkDestroyFramebuffer(s_dev, t->fb, NULL);
        t->fb = VK_NULL_HANDLE;
        FreeTexture(t->tex);
    }
}

static void DestroyFx()
{
    if (s_dev) {
        DestroyPipes(s_floatPipes);
        for (VkPipeline* p : { &s_lightMul, &s_lightAdd, &s_blurPipe, &s_postPipe }) DestroyPipes(p, 1);
        for (VkShaderModule m : { s_lightMapFs, s_blurFs, s_postFs }) vkDestroyShaderModule(s_dev, m, NULL);
        vkDestroyPipelineLayout(s_dev, s_postLayout, NULL);
        vkDestroyRenderPass(s_dev, s_floatPass, NULL);
    }
    s_lightMapFs = s_blurFs = s_postFs = VK_NULL_HANDLE;
    s_postLayout = VK_NULL_HANDLE;
    s_floatPass = VK_NULL_HANDLE;
    s_fxFailed = false;
}

static void ResetFrameFx()
{
    s_lightAt = s_worldEnd = UINT_MAX;
    s_bloom = 0.f;
    s_glowOn = false;
    s_glows.clear();
}

static void DestroySwapPass()
{
    DestroyPipes(s_swapPipes);
    vkDestroyRenderPass(s_dev, s_swapPass, NULL);
    s_swapPass = VK_NULL_HANDLE;
    s_swapFormat = VK_FORMAT_UNDEFINED;
}

void Shutdown()
{
    s_verts.clear();
    s_batches.clear();
    s_instances.clear();
    s_frames.clear();
    s_shader = nullptr;
    s_overlayFrom = UINT_MAX;
    ResetFrameFx();
    s_test = { STENCIL_OFF, 0, 0, 0 };
    s_uploads.clear();
    s_captures.clear();
    if (s_dev) {
        vkDeviceWaitIdle(s_dev);
        vkDestroyFramebuffer(s_dev, s_sceneFb, NULL);
    }
    s_sceneFb = VK_NULL_HANDLE;
    DestroyTargets();
    DestroyFx();
    DestroyStencil();
    ClearCaches();
    DestroyAll(s_garbage);
    DestroyAll(s_garbageInFlight);
    for (Texture* t : s_live) DestroyGpu(t);         // the game's own: invalid from now on
    s_live.clear();

    if (s_dev) {
        DestroySwapViews();
        DestroySwapPass();
        vkDestroySwapchainKHR(s_dev, s_swap, NULL);
        DestroyPipes(&s_scenePipes[0][0], STENCIL_KINDS * BLEND_COUNT);
        for (Shader* s : s_shaders) DestroyShaderGpu(*s);
        DestroyShaderGpu(s_builtIn);
        vkDestroyRenderPass(s_dev, s_scenePass, NULL);
        vkDestroyPipelineLayout(s_dev, s_pipeLayout, NULL);
        vkDestroyDescriptorSetLayout(s_dev, s_setLayout, NULL);
        vkDestroyShaderModule(s_dev, s_vs, NULL);
        vkDestroyShaderModule(s_dev, s_fs, NULL);
        vkDestroyShaderModule(s_dev, s_instVs, NULL);
        vkDestroySampler(s_dev, s_sampler, NULL);
        for (DescPool& p : s_pools) vkDestroyDescriptorPool(s_dev, p.pool, NULL);
        for (MemBlock* b : s_blocks) { vkFreeMemory(s_dev, b->mem, NULL); delete b; }
        FreeBuffer(s_vb);
        FreeBuffer(s_ib);
        FreeBuffer(s_staging);
        vkDestroyCommandPool(s_dev, s_cmdPool, NULL);
        vkDestroyFence(s_dev, s_frameFence, NULL);
        vkDestroySemaphore(s_dev, s_acquired, NULL);
        vkDestroyDevice(s_dev, NULL);
    }
    s_pools.clear();
    s_blocks.clear();
    s_swap = VK_NULL_HANDLE;
    s_scenePass = VK_NULL_HANDLE;
    s_pipeLayout = VK_NULL_HANDLE;
    s_setLayout = VK_NULL_HANDLE;
    s_vs = s_fs = s_instVs = VK_NULL_HANDLE;
    s_sampler = VK_NULL_HANDLE;
    s_cmdPool = VK_NULL_HANDLE;
    s_cmd = VK_NULL_HANDLE;
    s_frameFence = VK_NULL_HANDLE;
    s_acquired = VK_NULL_HANDLE;
    s_dev = VK_NULL_HANDLE;
    s_queue = VK_NULL_HANDLE;
    s_gpu = VK_NULL_HANDLE;
    s_swapExtent = {};
    s_swapDirty = false;
    if (s_inst) {
        vkDestroySurfaceKHR(s_inst, s_surface, NULL);
        if (s_messenger) vkDestroyDebugUtilsMessengerEXT(s_inst, s_messenger, NULL);
        vkDestroyInstance(s_inst, NULL);
    }
    s_surface = VK_NULL_HANDLE;
    s_messenger = VK_NULL_HANDLE;
    s_inst = VK_NULL_HANDLE;
    ++s_gen;
}

#ifdef _DEBUG
static VKAPI_ATTR VkBool32 VKAPI_CALL OnValidation(VkDebugUtilsMessageSeverityFlagBitsEXT sev,
    VkDebugUtilsMessageTypeFlagsEXT, const VkDebugUtilsMessengerCallbackDataEXT* d, void*)
{
    SowLog("Vulkan %s: %s", sev >= VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT ? "error" : "warning", d->pMessage);
    return VK_FALSE;
}

static bool HasLayer(const char* name)
{
    uint32_t n = 0;
    vkEnumerateInstanceLayerProperties(&n, NULL);
    std::vector<VkLayerProperties> layers(n);
    vkEnumerateInstanceLayerProperties(&n, layers.data());
    for (uint32_t i = 0; i < n; ++i)
        if (!strcmp(layers[i].layerName, name)) return true;
    return false;
}
#endif

static bool HasInstanceExt(const char* name)
{
    uint32_t n = 0;
    vkEnumerateInstanceExtensionProperties(NULL, &n, NULL);
    std::vector<VkExtensionProperties> exts(n);
    vkEnumerateInstanceExtensionProperties(NULL, &n, exts.data());
    for (uint32_t i = 0; i < n; ++i)
        if (!strcmp(exts[i].extensionName, name)) return true;
    return false;
}

// Loader (comes with the GPU driver; MoltenVK on macOS), found by SDL, and instance
static bool CreateInstance()
{
    if (s_inst) return true;
    static const bool s_loader = SDL_Vulkan_LoadLibrary(NULL) &&
        (volkInitializeCustom((PFN_vkGetInstanceProcAddr)SDL_Vulkan_GetVkGetInstanceProcAddr()), true);
    if (!s_loader) return false;
    std::vector<const char*> exts;
    Uint32 nSdl = 0;
    if (const char* const* sdlExts = SDL_Vulkan_GetInstanceExtensions(&nSdl))   // surface extensions of this OS
        exts.assign(sdlExts, sdlExts + nSdl);
    VkInstanceCreateFlags flags = 0;
#ifdef VK_KHR_portability_enumeration
    if (HasInstanceExt(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME)) {   // MoltenVK
        exts.push_back(VK_KHR_PORTABILITY_ENUMERATION_EXTENSION_NAME);
        flags |= VK_INSTANCE_CREATE_ENUMERATE_PORTABILITY_BIT_KHR;
    }
#endif
    std::vector<const char*> layers;
#ifdef _DEBUG
    if (HasLayer("VK_LAYER_KHRONOS_validation")) {   // Vulkan SDK installed
        layers.push_back("VK_LAYER_KHRONOS_validation");
        exts.push_back(VK_EXT_DEBUG_UTILS_EXTENSION_NAME);
    }
#endif
    VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO };
    app.pApplicationName = "OpenSOW";
    app.pEngineName = "OpenSOW";
    app.apiVersion = VK_API_VERSION_1_0;
    VkInstanceCreateInfo ci = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
    ci.flags = flags;
    ci.pApplicationInfo = &app;
    ci.enabledLayerCount = (uint32_t)layers.size();
    ci.ppEnabledLayerNames = layers.data();
    ci.enabledExtensionCount = (uint32_t)exts.size();
    ci.ppEnabledExtensionNames = exts.data();
    if (!Ok(vkCreateInstance(&ci, NULL, &s_inst))) { s_inst = VK_NULL_HANDLE; return false; }
    volkLoadInstance(s_inst);
#ifdef _DEBUG
    if (!layers.empty()) {
        VkDebugUtilsMessengerCreateInfoEXT mi = { VK_STRUCTURE_TYPE_DEBUG_UTILS_MESSENGER_CREATE_INFO_EXT };
        mi.messageSeverity = VK_DEBUG_UTILS_MESSAGE_SEVERITY_WARNING_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_SEVERITY_ERROR_BIT_EXT;
        mi.messageType = VK_DEBUG_UTILS_MESSAGE_TYPE_GENERAL_BIT_EXT | VK_DEBUG_UTILS_MESSAGE_TYPE_VALIDATION_BIT_EXT |
                         VK_DEBUG_UTILS_MESSAGE_TYPE_PERFORMANCE_BIT_EXT;
        mi.pfnUserCallback = OnValidation;
        if (!Ok(vkCreateDebugUtilsMessengerEXT(s_inst, &mi, NULL, &s_messenger))) s_messenger = VK_NULL_HANDLE;
    }
#endif
    return true;
}

// Vulkan devices: discrete first, then integrated, virtual, other, software
static std::vector<VkPhysicalDevice> HardwareGpus()
{
    std::vector<VkPhysicalDevice> out;
    if (!CreateInstance()) return out;
    uint32_t n = 0;
    vkEnumeratePhysicalDevices(s_inst, &n, NULL);
    std::vector<VkPhysicalDevice> all(n);
    vkEnumeratePhysicalDevices(s_inst, &n, all.data());
    all.resize(n);
    static const VkPhysicalDeviceType kOrder[] = { VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU,
        VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU, VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU, VK_PHYSICAL_DEVICE_TYPE_OTHER,
        VK_PHYSICAL_DEVICE_TYPE_CPU };                // software (lavapipe, VMs) last
    for (VkPhysicalDeviceType type : kOrder)
        for (VkPhysicalDevice g : all) {
            VkPhysicalDeviceProperties p;
            vkGetPhysicalDeviceProperties(g, &p);
            if (p.deviceType == type) out.push_back(g);
        }
    return out;
}

static std::string GpuName(VkPhysicalDevice g)
{
    VkPhysicalDeviceProperties p;
    vkGetPhysicalDeviceProperties(g, &p);
    return p.deviceName;
}

std::vector<std::string> Adapters()
{
    std::vector<std::string> names;
    for (VkPhysicalDevice g : HardwareGpus()) {
        const std::string n = GpuName(g);
        if (std::find(names.begin(), names.end(), n) == names.end()) names.push_back(n);
    }
    return names;
}

void SetAdapter(const char* name) { s_adapterName = name ? name : ""; }

// Swapchain support and a graphics queue that presents to the window
static bool PickQueue(VkPhysicalDevice g)
{
    uint32_t n = 0;
    vkEnumerateDeviceExtensionProperties(g, NULL, &n, NULL);
    std::vector<VkExtensionProperties> exts(n);
    vkEnumerateDeviceExtensionProperties(g, NULL, &n, exts.data());
    bool swap = false;
    for (uint32_t i = 0; i < n; ++i)
        if (!strcmp(exts[i].extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME)) swap = true;
    if (!swap) return false;
    vkGetPhysicalDeviceQueueFamilyProperties(g, &n, NULL);
    std::vector<VkQueueFamilyProperties> fams(n);
    vkGetPhysicalDeviceQueueFamilyProperties(g, &n, fams.data());
    for (uint32_t i = 0; i < n; ++i) {
        VkBool32 present = VK_FALSE;
        vkGetPhysicalDeviceSurfaceSupportKHR(g, i, s_surface, &present);
        if ((fams[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) && present) { s_queueFamily = i; return true; }
    }
    return false;
}

// stencil: a cleared stencil attachment, not stored (VK_FORMAT_UNDEFINED = none)
static VkRenderPass CreatePass(VkFormat fmt, VkImageLayout finalLayout, bool sampledAfter, VkFormat stencil = VK_FORMAT_UNDEFINED)
{
    VkAttachmentDescription at[2] = {};
    at[0].format = fmt;
    at[0].samples = VK_SAMPLE_COUNT_1_BIT;
    at[0].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    at[0].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    at[0].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    at[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    at[0].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    at[0].finalLayout = finalLayout;
    at[1].format = stencil;
    at[1].samples = VK_SAMPLE_COUNT_1_BIT;
    at[1].loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    at[1].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    at[1].stencilLoadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    at[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    at[1].initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    at[1].finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
    const bool hasStencil = stencil != VK_FORMAT_UNDEFINED;
    VkAttachmentReference ref = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkAttachmentReference dsRef = { 1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL };
    VkSubpassDescription sp = {};
    sp.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sp.colorAttachmentCount = 1;
    sp.pColorAttachments = &ref;
    sp.pDepthStencilAttachment = hasStencil ? &dsRef : NULL;
    const VkPipelineStageFlags tests = hasStencil ?
        VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT : 0;
    VkSubpassDependency dep[2] = {};
    dep[0].srcSubpass = VK_SUBPASS_EXTERNAL;         // earlier sampling / acquire before writing
    dep[0].dstSubpass = 0;
    dep[0].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | tests;
    dep[0].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | (hasStencil ? VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT : 0);
    dep[0].dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | tests;
    dep[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
        (hasStencil ? VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT : 0);
    dep[1].srcSubpass = 0;                           // writes before later sampling
    dep[1].dstSubpass = VK_SUBPASS_EXTERNAL;
    dep[1].srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    dep[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    dep[1].dstStageMask = sampledAfter ? VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT : VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT;
    dep[1].dstAccessMask = sampledAfter ? VK_ACCESS_SHADER_READ_BIT : 0;
    VkRenderPassCreateInfo ri = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO };
    ri.attachmentCount = hasStencil ? 2 : 1;
    ri.pAttachments = at;
    ri.subpassCount = 1;
    ri.pSubpasses = &sp;
    ri.dependencyCount = 2;
    ri.pDependencies = dep;
    VkRenderPass pass;
    return Ok(vkCreateRenderPass(s_dev, &ri, NULL, &pass)) ? pass : VK_NULL_HANDLE;
}

// stencil = STENCIL_* kind, -1 for a pass without stencil
static VkPipeline CreatePipeline(VkRenderPass pass, int stencil, int blend, VkShaderModule vs, VkShaderModule fs, bool instanced,
                                 VkPipelineLayout layout = VK_NULL_HANDLE)
{
    VkPipelineShaderStageCreateInfo st[2] = { { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO },
                                              { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO } };
    st[0].stage = VK_SHADER_STAGE_VERTEX_BIT;   st[0].module = vs; st[0].pName = "main";
    st[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT; st[1].module = fs; st[1].pName = "main";
    const VkVertexInputBindingDescription bind[2] = { { 0, sizeof(Vertex), VK_VERTEX_INPUT_RATE_VERTEX },
                                                      { 1, sizeof(Instance), VK_VERTEX_INPUT_RATE_INSTANCE } };
    const VkVertexInputAttributeDescription attr[3] = {
        { 0, 0, VK_FORMAT_R32G32_SFLOAT, 0 },
        { 1, 0, VK_FORMAT_R32G32_SFLOAT, 8 },
        { 2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 16 } };
    VkVertexInputAttributeDescription inst[4];
    for (uint32_t i = 0; i < 4; ++i) inst[i] = { i, 1, VK_FORMAT_R32G32B32A32_SFLOAT, i * 16 };
    VkPipelineVertexInputStateCreateInfo vin = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    vin.vertexBindingDescriptionCount = 1;
    vin.pVertexBindingDescriptions = &bind[instanced];
    vin.vertexAttributeDescriptionCount = instanced ? 4 : 3;
    vin.pVertexAttributeDescriptions = instanced ? inst : attr;
    VkPipelineInputAssemblyStateCreateInfo ia = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo vp = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
    vp.viewportCount = 1;
    vp.scissorCount = 1;
    VkPipelineRasterizationStateCreateInfo rs = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode = VK_CULL_MODE_NONE;
    rs.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rs.lineWidth = 1.f;
    VkPipelineMultisampleStateCreateInfo ms = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendAttachmentState ba = {};
    VkPipelineColorBlendStateCreateInfo cb = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
    cb.attachmentCount = 1;
    cb.pAttachments = &ba;
    // masks and reference are set per batch
    const VkDynamicState dyn[5] = { VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_STENCIL_COMPARE_MASK,
                                    VK_DYNAMIC_STATE_STENCIL_WRITE_MASK, VK_DYNAMIC_STATE_STENCIL_REFERENCE };
    VkPipelineDynamicStateCreateInfo ds = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO };
    ds.dynamicStateCount = stencil < 0 ? 2 : 5;
    ds.pDynamicStates = dyn;
    VkStencilOpState so = {};
    so.failOp = so.depthFailOp = VK_STENCIL_OP_KEEP;
    so.passOp = stencil == STENCIL_WRITE ? VK_STENCIL_OP_REPLACE : VK_STENCIL_OP_KEEP;
    so.compareOp = stencil == STENCIL_TEST ? VK_COMPARE_OP_EQUAL : VK_COMPARE_OP_ALWAYS;
    VkPipelineDepthStencilStateCreateInfo dss = { VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO };
    dss.stencilTestEnable = stencil > STENCIL_OFF;
    dss.front = dss.back = so;
    dss.maxDepthBounds = 1.f;
    VkGraphicsPipelineCreateInfo pi = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
    pi.stageCount = 2;
    pi.pStages = st;
    pi.pVertexInputState = &vin;
    pi.pInputAssemblyState = &ia;
    pi.pViewportState = &vp;
    pi.pRasterizationState = &rs;
    pi.pMultisampleState = &ms;
    pi.pColorBlendState = &cb;
    pi.pDepthStencilState = stencil < 0 ? NULL : &dss;
    pi.pDynamicState = &ds;
    pi.layout = layout ? layout : s_pipeLayout;
    pi.renderPass = pass;
    ba.blendEnable = blend != BLEND_OPAQUE;
    ba.srcColorBlendFactor = ba.srcAlphaBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
    ba.dstColorBlendFactor = ba.dstAlphaBlendFactor = blend >= BLEND_ADD ? VK_BLEND_FACTOR_ONE : VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
    if (blend == BLEND_MULADD) {
        ba.srcColorBlendFactor = VK_BLEND_FACTOR_DST_COLOR;
        ba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ZERO;
    }
    ba.colorBlendOp = blend == BLEND_SUB ? VK_BLEND_OP_REVERSE_SUBTRACT : VK_BLEND_OP_ADD;
    ba.alphaBlendOp = VK_BLEND_OP_ADD;
    ba.colorWriteMask = stencil == STENCIL_WRITE ? 0 :       // stamps touch the stencil only
        VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    VkPipeline p = VK_NULL_HANDLE;
    return Ok(vkCreateGraphicsPipelines(s_dev, VK_NULL_HANDLE, 1, &pi, NULL, &p)) ? p : VK_NULL_HANDLE;
}

// One pipeline per blend mode with the built-in shaders
static bool CreatePipelines(VkRenderPass pass, VkPipeline* out, int stencil = -1)
{
    for (int i = 0; i < BLEND_COUNT; ++i)
        if (!(out[i] = CreatePipeline(pass, stencil, i, s_vs, s_fs, false))) return false;
    return true;
}

static VkShaderModule CreateModule(const uint32_t* code, size_t bytes)
{
    VkShaderModuleCreateInfo mi = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };
    mi.codeSize = bytes;
    mi.pCode = code;
    VkShaderModule m = VK_NULL_HANDLE;
    return Ok(vkCreateShaderModule(s_dev, &mi, NULL, &m)) ? m : VK_NULL_HANDLE;
}

// ---------------------------------------------------------------------------
// Custom shaders
// ---------------------------------------------------------------------------

// Pipeline of a batch, stencil = its kind or FLOAT_PASS; null = it can't be made
static VkPipeline ShaderPipe(Shader& s, bool instanced, int stencil, int blend)
{
    if (s.gen != s_gen) {                            // first use on this device
        DestroyShaderGpu(s);
        s.gen = s_gen;
        if (!s.vert.empty()) s.failed |= !(s.vs = CreateModule(s.vert.data(), s.vert.size() * 4));
        if (!s.frag.empty()) s.failed |= !(s.fs = CreateModule(s.frag.data(), s.frag.size() * 4));
    }
    if (s.failed) return VK_NULL_HANDLE;
    VkPipeline& p = s.pipes[instanced][stencil][blend];
    if (!p) {
        const bool scene = stencil != FLOAT_PASS;
        p = CreatePipeline(scene ? s_scenePass : s_floatPass, scene ? stencil : -1, blend, s.vs ? s.vs : instanced ? s_instVs : s_vs, s.fs ? s.fs : s_fs, instanced);
        if (!p) { s.failed = true; SowLog("Shader: cannot create a pipeline"); }
    }
    return p;
}

Shader* CreateShader(const void* vert, size_t vertBytes, const void* frag, size_t fragBytes)
{
    Shader* s = new Shader;
    auto copy = [](std::vector<uint32_t>& out, const void* code, size_t bytes) {
        if (!code || !bytes) return true;
        out.resize(bytes / 4);
        memcpy(out.data(), code, out.size() * 4);
        return bytes % 4 == 0 && out.size() > 5 && out[0] == 0x07230203;
    };
    if (!copy(s->vert, vert, vertBytes) || !copy(s->frag, frag, fragBytes)) { delete s; return nullptr; }
    s_shaders.insert(s);
    return s;
}

void FreeShader(Shader*& s)
{
    if (!s) return;
    if (s_dev && s->gen == s_gen) vkDeviceWaitIdle(s_dev);
    for (size_t i = s_batches.size(); i-- > 0;)      // queued draws fall back to the built-in one
        if (s_batches[i].shader == s) s_batches[i].shader = nullptr;
    if (s_shader == s) s_shader = nullptr;
    DestroyShaderGpu(*s);
    s_shaders.erase(s);
    delete s;
    s = nullptr;
}

void SetShaderParams(Shader* s, const float* values, int count)
{
    if (!s) return;
    for (int i = 0; i < SHADER_PARAMS; ++i) s->params[i] = i < count ? values[i] : 0.f;
}

void UseShader(Shader* s) { s_shader = s; }

void SetShaderFrame(float seconds, float mapX, float mapY)
{
    s_frame.seconds = seconds;
    s_frame.x = mapX;
    s_frame.y = mapY;
}

static bool CreateDevice(SDL_Window* window)
{
    if (!CreateInstance()) return false;
    if (!SDL_Vulkan_CreateSurface(window, s_inst, NULL, &s_surface)) {
        SowLog("SDL_Vulkan_CreateSurface failed: %s", SDL_GetError());
        s_surface = VK_NULL_HANDLE;
        return false;
    }

    // the chosen GPU, else the first that can present
    std::vector<VkPhysicalDevice> gpus = HardwareGpus();
    std::stable_partition(gpus.begin(), gpus.end(), [](VkPhysicalDevice g) { return GpuName(g) == s_adapterName; });
    for (VkPhysicalDevice g : gpus)
        if (PickQueue(g)) { s_gpu = g; break; }
    if (!s_gpu) return false;

    const float prio = 1.f;
    VkDeviceQueueCreateInfo qi = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO };
    qi.queueFamilyIndex = s_queueFamily;
    qi.queueCount = 1;
    qi.pQueuePriorities = &prio;
    std::vector<const char*> devExts = { VK_KHR_SWAPCHAIN_EXTENSION_NAME };
    {
        uint32_t n = 0;
        vkEnumerateDeviceExtensionProperties(s_gpu, NULL, &n, NULL);
        std::vector<VkExtensionProperties> avail(n);
        vkEnumerateDeviceExtensionProperties(s_gpu, NULL, &n, avail.data());
        for (uint32_t i = 0; i < n; ++i)
            if (!strcmp(avail[i].extensionName, "VK_KHR_portability_subset"))   // required when present (MoltenVK)
                devExts.push_back("VK_KHR_portability_subset");
    }
    VkDeviceCreateInfo di = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
    di.queueCreateInfoCount = 1;
    di.pQueueCreateInfos = &qi;
    di.enabledExtensionCount = (uint32_t)devExts.size();
    di.ppEnabledExtensionNames = devExts.data();
    if (!Ok(vkCreateDevice(s_gpu, &di, NULL, &s_dev))) { s_dev = VK_NULL_HANDLE; return false; }
    volkLoadDevice(s_dev);
    vkGetDeviceQueue(s_dev, s_queueFamily, 0, &s_queue);
    vkGetPhysicalDeviceMemoryProperties(s_gpu, &s_memProps);
    VkPhysicalDeviceProperties props;
    vkGetPhysicalDeviceProperties(s_gpu, &props);
    SowLog("Vulkan ready: %s, API %u.%u.%u", props.deviceName, VK_API_VERSION_MAJOR(props.apiVersion),
           VK_API_VERSION_MINOR(props.apiVersion), VK_API_VERSION_PATCH(props.apiVersion));

    VkSemaphoreCreateInfo semi = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
    VkFenceCreateInfo fi = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    fi.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    VkCommandPoolCreateInfo cpi = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
    cpi.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    cpi.queueFamilyIndex = s_queueFamily;
    if (!Ok(vkCreateSemaphore(s_dev, &semi, NULL, &s_acquired)) || !Ok(vkCreateFence(s_dev, &fi, NULL, &s_frameFence)) ||
        !Ok(vkCreateCommandPool(s_dev, &cpi, NULL, &s_cmdPool)))
        return false;
    VkCommandBufferAllocateInfo cai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
    cai.commandPool = s_cmdPool;
    cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cai.commandBufferCount = 1;
    if (!Ok(vkAllocateCommandBuffers(s_dev, &cai, &s_cmd))) return false;

    VkSamplerCreateInfo smp = { VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO };
    smp.magFilter = smp.minFilter = VK_FILTER_NEAREST;   // crisp pixels
    smp.mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    smp.addressModeU = smp.addressModeV = smp.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    if (!Ok(vkCreateSampler(s_dev, &smp, NULL, &s_sampler))) return false;

    const VkDescriptorSetLayoutBinding bind = { 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL };
    VkDescriptorSetLayoutCreateInfo sli = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
    sli.bindingCount = 1;
    sli.pBindings = &bind;
    const VkPushConstantRange pcr = { VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(Push) };
    VkPipelineLayoutCreateInfo pli = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    pli.setLayoutCount = 1;
    pli.pSetLayouts = &s_setLayout;
    pli.pushConstantRangeCount = 1;
    pli.pPushConstantRanges = &pcr;
    if (!Ok(vkCreateDescriptorSetLayout(s_dev, &sli, NULL, &s_setLayout)) ||
        !Ok(vkCreatePipelineLayout(s_dev, &pli, NULL, &s_pipeLayout)) ||
        !(s_vs = CreateModule(kSpriteVert, sizeof kSpriteVert)) || !(s_fs = CreateModule(kSpriteFrag, sizeof kSpriteFrag)) ||
        !(s_instVs = CreateModule(kSpriteInstVert, sizeof kSpriteInstVert)))
        return false;

    // stencil for the scene masks: the smallest format the GPU renders to
    s_stencilFormat = VK_FORMAT_UNDEFINED;
    for (VkFormat f : { VK_FORMAT_S8_UINT, VK_FORMAT_D24_UNORM_S8_UINT, VK_FORMAT_D32_SFLOAT_S8_UINT, VK_FORMAT_D16_UNORM_S8_UINT }) {
        VkFormatProperties fp;
        vkGetPhysicalDeviceFormatProperties(s_gpu, f, &fp);
        if (fp.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) { s_stencilFormat = f; break; }
    }
    if (s_stencilFormat == VK_FORMAT_UNDEFINED) return false;
    s_scenePass = CreatePass(kSceneFormat, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, true, s_stencilFormat);
    if (!s_scenePass) return false;
    for (int k = 0; k < STENCIL_KINDS; ++k)
        if (!CreatePipelines(s_scenePass, s_scenePipes[k], k)) return false;

    const DWORD white = 0xFFFFFFFF;
    s_white = CreateTextureBGRA(&white, 1, 1);
    s_window = window;
    return s_white != nullptr;
}

bool Init(SDL_Window* window)
{
    if (s_failed) return false;
    if (s_dev && s_window == window) return true;
    Shutdown();
    if (window && (SDL_GetWindowFlags(window) & SDL_WINDOW_VULKAN) && CreateDevice(window)) return true;
    Shutdown();
    s_failed = true;
    SowLog("Vulkan unavailable, using the SDL window surface");
    return false;
}

// Recreates the device after a loss
bool Ready()
{
    if (!s_dev && !s_failed && s_window) Init(s_window);
    return s_dev != VK_NULL_HANDLE;
}
bool LastVsynced() { return s_lastVsynced; }

// Refresh of the window's monitor, re-queried every 128 calls
int SyncIntervalFor60(SDL_Window* window)
{
    static SDL_Window* s_qWindow;
    static unsigned s_calls;
    static int s_interval;
    if (window == s_qWindow && (++s_calls & 127)) return s_interval;
    s_qWindow = window; s_calls = 1; s_interval = 0;
    const SDL_DisplayMode* dm = SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window));
    if (dm && dm->refresh_rate > 1.f) {
        const int hz = (int)SDL_roundf(dm->refresh_rate);
        // below 60 Hz vsync would slow the game down
        if (hz >= 57) s_interval = hz <= 63 ? 1 : 2;
    }
    return s_interval;
}

// ---------------------------------------------------------------------------
// Swapchain
// ---------------------------------------------------------------------------

static VkPresentModeKHR PresentMode(bool vsync)
{
    if (vsync) return VK_PRESENT_MODE_FIFO_KHR;
    uint32_t n = 0;
    vkGetPhysicalDeviceSurfacePresentModesKHR(s_gpu, s_surface, &n, NULL);
    std::vector<VkPresentModeKHR> modes(n);
    vkGetPhysicalDeviceSurfacePresentModesKHR(s_gpu, s_surface, &n, modes.data());
    modes.resize(n);
    for (VkPresentModeKHR m : { VK_PRESENT_MODE_MAILBOX_KHR, VK_PRESENT_MODE_IMMEDIATE_KHR })
        if (std::find(modes.begin(), modes.end(), m) != modes.end()) return m;
    return VK_PRESENT_MODE_FIFO_KHR;
}

static VkSurfaceFormatKHR SurfaceFormat()
{
    uint32_t n = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(s_gpu, s_surface, &n, NULL);
    std::vector<VkSurfaceFormatKHR> fmts(n);
    vkGetPhysicalDeviceSurfaceFormatsKHR(s_gpu, s_surface, &n, fmts.data());
    fmts.resize(n);
    for (VkFormat want : { VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM })
        for (const VkSurfaceFormatKHR& f : fmts)
            if (f.format == want) return f;
    if (fmts.empty() || fmts[0].format == VK_FORMAT_UNDEFINED)
        return { VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR };
    return fmts[0];
}

// 0 = ready, 1 = no window area (skip the frame), -1 = failed
static int EnsureSwapchain(int cw, int ch, bool vsync)
{
    VkSurfaceCapabilitiesKHR caps;
    if (!Ok(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(s_gpu, s_surface, &caps))) return -1;
    VkExtent2D ext = caps.currentExtent;
    if (ext.width == UINT32_MAX) {                   // the swapchain decides
        ext.width = (uint32_t)min(max((uint32_t)cw, caps.minImageExtent.width), caps.maxImageExtent.width);
        ext.height = (uint32_t)min(max((uint32_t)ch, caps.minImageExtent.height), caps.maxImageExtent.height);
    }
    if (ext.width == 0 || ext.height == 0) return 1;
    if (s_swap && !s_swapDirty && vsync == s_swapVsync &&
        ext.width == s_swapExtent.width && ext.height == s_swapExtent.height) return 0;

    vkDeviceWaitIdle(s_dev);
    DestroySwapViews();
    const VkSurfaceFormatKHR fmt = SurfaceFormat();
    const VkPresentModeKHR mode = PresentMode(vsync);
    uint32_t count = max(caps.minImageCount, mode == VK_PRESENT_MODE_MAILBOX_KHR ? 3u : 2u);
    if (caps.maxImageCount && count > caps.maxImageCount) count = caps.maxImageCount;
    VkSwapchainCreateInfoKHR ci = { VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR };
    ci.surface = s_surface;
    ci.minImageCount = count;
    ci.imageFormat = fmt.format;
    ci.imageColorSpace = fmt.colorSpace;
    ci.imageExtent = ext;
    ci.imageArrayLayers = 1;
    ci.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    ci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ci.preTransform = (caps.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR) ?
                      VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR : caps.currentTransform;
    ci.compositeAlpha = (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR) ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR :
                        (VkCompositeAlphaFlagBitsKHR)(caps.supportedCompositeAlpha & (~caps.supportedCompositeAlpha + 1));
    ci.presentMode = mode;
    ci.clipped = VK_TRUE;
    ci.oldSwapchain = s_swap;
    VkSwapchainKHR sw = VK_NULL_HANDLE;
    const VkResult r = vkCreateSwapchainKHR(s_dev, &ci, NULL, &sw);
    vkDestroySwapchainKHR(s_dev, s_swap, NULL);
    s_swap = Ok(r) ? sw : VK_NULL_HANDLE;
    if (!s_swap) return -1;

    if (fmt.format != s_swapFormat) {
        DestroySwapPass();
        s_swapPass = CreatePass(fmt.format, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, false);
        if (!s_swapPass || !CreatePipelines(s_swapPass, s_swapPipes)) return -1;
        s_swapFormat = fmt.format;
    }

    uint32_t n = 0;
    vkGetSwapchainImagesKHR(s_dev, s_swap, &n, NULL);
    std::vector<VkImage> images(n);
    vkGetSwapchainImagesKHR(s_dev, s_swap, &n, images.data());
    for (uint32_t i = 0; i < n; ++i) {
        VkImageViewCreateInfo vi = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
        vi.image = images[i];
        vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
        vi.format = fmt.format;
        vi.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
        VkImageView view;
        if (!Ok(vkCreateImageView(s_dev, &vi, NULL, &view))) return -1;
        s_swapViews.push_back(view);
        VkFramebufferCreateInfo fi = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };
        fi.renderPass = s_swapPass;
        fi.attachmentCount = 1;
        fi.pAttachments = &view;
        fi.width = ext.width;
        fi.height = ext.height;
        fi.layers = 1;
        VkFramebuffer fb;
        if (!Ok(vkCreateFramebuffer(s_dev, &fi, NULL, &fb))) return -1;
        s_swapFbs.push_back(fb);
        VkSemaphoreCreateInfo semi = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
        VkSemaphore sem;
        if (!Ok(vkCreateSemaphore(s_dev, &semi, NULL, &sem))) return -1;
        s_renderDone.push_back(sem);
    }
    s_swapExtent = ext;
    s_swapVsync = vsync;
    s_swapDirty = false;
    return 0;
}

// ---------------------------------------------------------------------------
// Textures
// ---------------------------------------------------------------------------

// Pixels copied now, uploaded at the next Present
static Texture* NewTexture(int w, int h, VkFormat fmt, int bpp, const void* px, int pitch)
{
    Texture* t = NewImage(w, h, fmt, VK_IMAGE_USAGE_TRANSFER_DST_BIT);
    if (t && px) {
        Upload u = { t, std::vector<BYTE>((size_t)w * h * bpp), w * bpp };
        for (int y = 0; y < h; ++y)
            memcpy(&u.px[(size_t)y * u.rowBytes], (const BYTE*)px + (size_t)y * pitch, u.rowBytes);
        s_uploads.push_back(std::move(u));
    }
    return t;
}

Texture* CreateTexture(const SowSurface* s)
{
    return s ? CreateTexture565(s->Bits(), s->Width(), s->Height(), s->Pitch()) : nullptr;
}

Texture* CreateTexture565(const WORD* px, int w, int h, int pitchBytes)
{
    return NewTexture(w, h, VK_FORMAT_R5G6B5_UNORM_PACK16, 2, px, pitchBytes);
}

Texture* CreateTextureBGRA(const DWORD* px, int w, int h)
{
    return NewTexture(w, h, VK_FORMAT_B8G8R8A8_UNORM, 4, px, w * 4);
}

// GPU objects live until the frames using them are done
void FreeTexture(Texture*& t)
{
    if (!t) return;
    if (s_live.erase(t)) s_garbage.push_back(t);
    else delete t;
    t = nullptr;
}

bool IsValid(const Texture* t) { return t && t->gen == s_gen && s_dev; }
int  Width(const Texture* t)   { return t ? t->w : 0; }
int  Height(const Texture* t)  { return t ? t->h : 0; }

static DWORD Rgb565ToBgra(WORD p)
{
    DWORD r = (p >> 11) & 31, g = (p >> 5) & 63, b = p & 31;
    return 0xFF000000 | ((r << 3 | r >> 2) << 16) | ((g << 2 | g >> 4) << 8) | (b << 3 | b >> 2);
}

Color Rgb565(WORD c)
{
    return { ((c >> 11) & 31) / 31.f, ((c >> 5) & 63) / 63.f, (c & 31) / 31.f, 1.f };
}

// RLE frame (format in Sprites.h) -> BGRA, skipped runs transparent.
// FRAME_MASK carries no pixel data, FRAME_SHAPE ignores it: copied runs become white.
enum { FRAME_SPRITE, FRAME_MASK, FRAME_SHAPE, FRAME_SMOKE, FRAME_CONTACT };
static std::vector<DWORD> FramePixels(SowFrame f, int mode, int& w, int& h)
{
    const bool white = mode == FRAME_MASK || mode == FRAME_SHAPE, data = mode != FRAME_MASK;
    const SowFrameHeader* hd = (const SowFrameHeader*)f;
    w = (WORD)hd->w + 1; h = (WORD)hd->h;
    std::vector<DWORD> px((size_t)w * h, 0);
    const WORD* d = (const WORD*)f;
    const WORD* rowOfs = (const WORD*)(f + 0x10);
    for (int y = 0; y < h; ++y) {
        DWORD i = (DWORD)rowOfs[y * 2] | ((DWORD)rowOfs[y * 2 + 1] << 16);
        int segs = d[i], type = d[i + 1], x = 0;
        i += 2;
        for (int s = 0; s < segs && type <= 1; ++s, type ^= 1) {
            const int n = (short)d[i++];
            if (type == 0) { x += n; continue; }
            for (int k = 0; k < n; ++k)
                if ((unsigned)(x + k) < (unsigned)w)
                    px[(size_t)y * w + x + k] = white ? 0xFFFFFFFF : Rgb565ToBgra(d[i + k]);
            if (data) i += n;
            x += n;
        }
    }
    return px;
}

// The lower outline of a picture as a blurred black band, CONTACT_PAD pixels larger on every side
enum { CONTACT_PAD = 12 };
static std::vector<DWORD> ContactPixels(const std::vector<DWORD>& px, int& w, int& h)
{
    const int W = w + 2 * CONTACT_PAD, H = h + 2 * CONTACT_PAD;
    std::vector<int> low(w, -1);                     // lowest pixel of each column
    int base = 0;
    for (int x = 0; x < w; ++x)
        for (int y = h - 1; y >= 0; --y)
            if (px[(size_t)y * w + x] >> 24) { low[x] = y; base = max(base, y); break; }
    std::vector<float> a((size_t)W * H, 0.f), b(a.size());
    for (int x = 0; x < w; ++x) {
        if (low[x] < 0) continue;
        const float weight = min(1.f, 2.f * (1.f - (base - low[x]) / (0.6f * h)));   // high parts hang in the air
        for (int y = max(0, low[x] - 8); weight > 0.f && y <= low[x] + 5; ++y)
            a[(size_t)(y + CONTACT_PAD) * W + x + CONTACT_PAD] = weight;
    }
    auto blur = [&](int step, int count, int lines, int lineStep) {
        const int r = 3;
        for (int l = 0; l < lines; ++l)
            for (int i = 0; i < count; ++i) {
                float sum = 0.f;
                for (int k = max(0, i - r); k <= min(count - 1, i + r); ++k) sum += a[(size_t)l * lineStep + (size_t)k * step];
                b[(size_t)l * lineStep + (size_t)i * step] = sum / (2 * r + 1);
            }
        a.swap(b);
    };
    for (int pass = 0; pass < 2; ++pass) { blur(1, W, H, W); blur(W, H, W, 1); }
    std::vector<DWORD> out(a.size());
    for (size_t i = 0; i < a.size(); ++i) out[i] = (DWORD)(a[i] * 255.f + 0.5f) << 24;
    w = W; h = H;
    return out;
}

static Texture* DecodeFrame(SowFrame f, int mode)
{
    int w, h;
    std::vector<DWORD> px = FramePixels(f, mode, w, h);
    if (mode == FRAME_SMOKE)
        for (DWORD& c : px) c = max(max((c >> 16) & 255, (c >> 8) & 255), c & 255) << 24 | 0xFFFFFF;
    if (mode == FRAME_CONTACT) px = ContactPixels(px, w, h);
    return CreateTextureBGRA(px.data(), w, h);
}

// Middle (from the hotspot), size and average color of a frame's lit pixels; radius 0 = dark
static const Glow& FrameGlow(SowFrame f)
{
    auto it = s_frameGlows.find(f);
    if (it != s_frameGlows.end()) return it->second;
    Glow& g = s_frameGlows[f] = Glow{};
    int w, h;
    const std::vector<DWORD> px = FramePixels(f, FRAME_SPRITE, w, h);
    double sx = 0, sy = 0, total = 0, rgb[3] = {};
    int lit = 0;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const DWORD c = px[(size_t)y * w + x];
            const int r = (c >> 16) & 255, gr = (c >> 8) & 255, b = c & 255, v = max(r, max(gr, b));
            if (v < 48) continue;
            ++lit;
            total += v; sx += (x + .5) * v; sy += (y + .5) * v;
            rgb[0] += r; rgb[1] += gr; rgb[2] += b;
        }
    if (!lit) return g;
    const SowFrameHeader* hd = (const SowFrameHeader*)f;
    g.x = (float)(sx / total) - hd->hotX;
    g.y = (float)(sy / total) - hd->hotY;
    g.radius = sqrtf(lit / 3.14159265f);
    const double k = 1.0 / (255.0 * lit);
    g.color = { (float)(rgb[0] * k), (float)(rgb[1] * k), (float)(rgb[2] * k), 1.f };
    return g;
}

static Texture* CachedFrame(std::unordered_map<SowFrame, Texture*>& cache, SowFrame f, int mode)
{
    if (!f || !s_dev) return nullptr;
    auto it = cache.find(f);
    if (it != cache.end()) return it->second;
    return cache[f] = DecodeFrame(f, mode);
}

Texture* SpriteTexture(SowFrame f) { return CachedFrame(s_sprites, f, FRAME_SPRITE); }
Texture* MaskTexture(SowFrame f)   { return CachedFrame(s_masks, f, FRAME_MASK); }
Texture* ShapeTexture(SowFrame f)  { return CachedFrame(s_shapes, f, FRAME_SHAPE); }

void ForgetSprites()
{
    DeleteAll(s_sprites);
    DeleteAll(s_masks);
    DeleteAll(s_shapes);
    DeleteAll(s_smokes);
    DeleteAll(s_contacts);
    s_maskRects.clear();
    s_frameGlows.clear();
}

// Copy runs of a pixel-less frame as rectangles; equal runs of following rows are merged
static const std::vector<RECT>& MaskRects(SowFrame f)
{
    auto it = s_maskRects.find(f);
    if (it != s_maskRects.end()) return it->second;
    std::vector<RECT>& out = s_maskRects[f];
    const SowFrameHeader* hd = (const SowFrameHeader*)f;
    const int h = (WORD)hd->h;
    const WORD* d = (const WORD*)f;
    const WORD* rowOfs = (const WORD*)(f + 0x10);
    std::vector<RECT> open, next;                    // rectangles reaching the previous row
    for (int y = 0; y < h; ++y) {
        DWORD i = (DWORD)rowOfs[y * 2] | ((DWORD)rowOfs[y * 2 + 1] << 16);
        int segs = d[i], type = d[i + 1], x = 0;
        i += 2;
        size_t j = 0;
        next.clear();
        for (int s = 0; s < segs && type <= 1; ++s, type ^= 1) {
            const int n = type ? max((int)(short)d[i], 0) : d[i];
            ++i;
            if (type == 1 && n > 0) {
                while (j < open.size() && open[j].left < x) out.push_back(open[j++]);
                if (j < open.size() && open[j].left == x && open[j].right == x + n) {
                    next.push_back(open[j++]);
                    next.back().bottom = y + 1;
                } else
                    next.push_back(RECT{ x, y, x + n, y + 1 });
            }
            x += n;
        }
        out.insert(out.end(), open.begin() + j, open.end());
        open.swap(next);
    }
    out.insert(out.end(), open.begin(), open.end());
    return out;
}

void ForgetSurface(const SowSurface* s)
{
    auto it = s_surfaces.find(s);
    if (it == s_surfaces.end()) return;
    FreeTexture(it->second.tex);
    s_surfaces.erase(it);
}

// ---------------------------------------------------------------------------
// Text: glyphs rasterised by stb_truetype (Font.h), optional glow by chamfer distance
// ---------------------------------------------------------------------------

SIZE TextSize(const char* text, SowFont* font, int charExtra)
{
    return text ? Font_TextSize(font, text, charExtra) : SIZE{};
}

SIZE TextSizeW(const wchar_t* text, SowFont* font, int charExtra)
{
    return text ? Font_TextSize32(font, Font_UnicodeW(text), charExtra) : SIZE{};
}

static Texture* BuildText(const std::u32string& text, SowFont* font, int charExtra, COLORREF color,
                          COLORREF glow, int W, float glowAlpha)
{
    int mw = 0, mh = 0;
    const std::vector<BYTE> cov = Font_Coverage(font, text, charExtra, W, mw, mh);
    const size_t n = (size_t)mw * mh;

    // distance from the glyphs in 1/3 px (3/4 chamfer), only when glowing
    std::vector<int> dist;
    if (W > 0) {
        dist.resize(n);
        for (size_t i = 0; i < n; ++i) dist[i] = cov[i] ? 0 : 1 << 28;
        auto relax = [&](int x, int y, int dx, int dy, int c) {
            int nx = x + dx, ny = y + dy;
            if (nx >= 0 && nx < mw && ny >= 0 && ny < mh)
                dist[(size_t)y * mw + x] = min(dist[(size_t)y * mw + x], dist[(size_t)ny * mw + nx] + c);
        };
        for (int y = 0; y < mh; ++y)
            for (int x = 0; x < mw; ++x) {
                relax(x, y, -1, 0, 3); relax(x, y, 0, -1, 3); relax(x, y, -1, -1, 4); relax(x, y, 1, -1, 4);
            }
        for (int y = mh - 1; y >= 0; --y)
            for (int x = mw - 1; x >= 0; --x) {
                relax(x, y, 1, 0, 3); relax(x, y, 0, 1, 3); relax(x, y, 1, 1, 4); relax(x, y, -1, 1, 4);
            }
    }

    std::vector<DWORD> m(n);
    const float tr = GetRValue(color), tg = GetGValue(color), tb = GetBValue(color);
    const float gr = GetRValue(glow), gg = GetGValue(glow), gb = GetBValue(glow);
    for (size_t i = 0; i < n; ++i) {
        const float c = cov[i] / 255.f;
        const float ga = W > 0 ? glowAlpha * max(0.f, 1.f - dist[i] / (3.f * W)) * (1.f - c) : 0.f;
        const float a = c + ga;
        if (a <= 0.f) { m[i] = 0; continue; }
        const DWORD r = (DWORD)((tr * c + gr * ga) / a), g = (DWORD)((tg * c + gg * ga) / a),
                    b = (DWORD)((tb * c + gb * ga) / a);
        m[i] = (DWORD)(min(a, 1.f) * 255.f) << 24 | r << 16 | g << 8 | b;
    }
    return CreateTextureBGRA(m.data(), mw, mh);
}

static Texture* CachedText(const std::u32string& text, SowFont* font, int charExtra, COLORREF color = RGB(255, 255, 255),
                           COLORREF glow = 0, int W = 0, float glowAlpha = 0.f)
{
    if (!s_dev || !font || text.empty()) return nullptr;
    char key[96];
    snprintf(key, sizeof key, "%p|%d|%06lx|%06lx|%d|%.3f|", (void*)font, charExtra, (unsigned long)color,
             (unsigned long)glow, W, glowAlpha);
    std::string k = std::string(key) + std::string((const char*)text.data(), text.size() * sizeof(char32_t));
    auto it = s_texts.find(k);
    if (it != s_texts.end()) return it->second;
    if (s_texts.size() > 1024) DeleteAll(s_texts);   // typed text grows the cache; reset when full
    return s_texts[k] = BuildText(text, font, charExtra, color, glow, W, glowAlpha);
}

static void TextAt32(int x, int y, const std::u32string& text, SowFont* font, Color c)
{
    Texture* t = CachedText(text, font, 0);
    if (t) Draw(t, RECT{ x, y, x + t->w, y + t->h }, nullptr, c);
}

void TextAtW(int x, int y, const wchar_t* text, SowFont* font, Color c)
{
    if (text) TextAt32(x, y, Font_UnicodeW(text), font, c);
}

void TextAt(int x, int y, const char* text, SowFont* font, Color c)
{
    if (text) TextAt32(x, y, Font_Unicode(text), font, c);
}

static void PlaceText(Texture* t, const RECT& r, int margin, UINT align, Color tint)
{
    if (!t) return;
    int x = (r.left + r.right - t->w) / 2;
    if (align & DT_RIGHT)          x = r.right - t->w + margin;
    else if (!(align & DT_CENTER)) x = r.left - margin;
    const int y = (r.top + r.bottom - t->h) / 2;
    Draw(t, RECT{ x, y, x + t->w, y + t->h }, nullptr, tint);
}

void Text(const char* text, const RECT& r, int fontH, COLORREF color, UINT align, float alpha, int charExtra)
{
    if (!text) return;
    SowFont* font = TextUi_Font(fontH);
    const std::string s = (align & DT_END_ELLIPSIS) ? Font_Ellipsis(font, text, r.right - r.left, charExtra) : text;
    PlaceText(CachedText(Font_Unicode(s.c_str()), font, charExtra), r, 0, align, Rgb(color, alpha));
}

void GlowText(const char* text, const RECT& r, int fontH, COLORREF color, COLORREF glow,
              int glowW, float glowAlpha, int charExtra, float alpha)
{
    if (!text) return;
    PlaceText(CachedText(Font_Unicode(text), TextUi_Font(fontH), charExtra, color, glow, glowW, glowAlpha), r, glowW,
              DT_CENTER, Color{ 1, 1, 1, alpha });
}

// ---------------------------------------------------------------------------
// Draw queue
// ---------------------------------------------------------------------------

bool HasDraws() { return !s_batches.empty(); }

// Six vertices (or one instance) already pushed at the end of s_verts / s_instances join the queue
static void Queue(Texture* t, Blend blend, const Stencil& st, bool instanced = false, Layer layer = LAYER_SCENE)
{
    const UINT n = instanced ? 1 : 6;
    int frame = -1;
    if (s_shader) {                                  // its inputs now; equal ones are shared
        ShaderFrame f = s_frame;
        f.zoom = s_scale;
        memcpy(f.params, s_shader->params, sizeof f.params);
        if (s_frames.empty() || memcmp(&s_frames.back(), &f, sizeof f)) s_frames.push_back(f);
        frame = (int)s_frames.size() - 1;
    }
    const bool glow = s_glowOn && blend == BLEND_ADD && !s_shader;
    const size_t at = s_batches.size();
    if (at && at != s_overlayFrom && at != s_lightAt && at != s_worldEnd) {
        Batch& b = s_batches.back();
        if (b.tex == t && b.blend == blend && b.st == st && b.shader == s_shader && b.frame == frame && b.instanced == instanced &&
            b.glow == glow && b.layer == layer) {
            b.count += n;
            return;
        }
    }
    const UINT first = (UINT)(instanced ? s_instances.size() : s_verts.size()) - n;
    s_batches.push_back({ t, blend, st, first, n, s_shader, frame, instanced, glow, layer });
}

static void PushQuad(float x0, float y0, float x1, float y1, float u0, float v0, float u1, float v1, Color c)
{
    x0 *= s_scale; y0 *= s_scale; x1 *= s_scale; y1 *= s_scale;
    s_verts.insert(s_verts.end(), {
        { x0, y0, u0, v0, c }, { x1, y0, u1, v0, c }, { x0, y1, u0, v1, c },
        { x0, y1, u0, v1, c }, { x1, y0, u1, v0, c }, { x1, y1, u1, v1, c } });
}

void Draw(Texture* t, const RECT& d, const RECT* src, Color c, Blend blend)
{
    if (!IsValid(t)) return;
    RECT s = src ? *src : RECT{ 0, 0, t->w, t->h };
    PushQuad((float)d.left, (float)d.top, (float)d.right, (float)d.bottom,
             (float)s.left / t->w, (float)s.top / t->h, (float)s.right / t->w, (float)s.bottom / t->h, c);
    Queue(t, blend, s_test);
}

void DrawQuad(float x0, float y0, float x1, float y1, Color c)
{
    if (!IsValid(s_white)) return;
    PushQuad(x0, y0, x1, y1, 0, 0, 1, 1, c);
    Queue(s_white, BLEND_ALPHA, s_test);
}

void DrawInstance(Texture* t, const RECT& d, const RECT& s, Color c, float topShift, float random)
{
    if (!IsValid(t)) return;
    const float k = s_scale, w = (float)t->w, h = (float)t->h;
    s_instances.push_back({ { d.left * k, d.top * k, d.right * k, d.bottom * k },
                            { s.left / w, s.top / h, s.right / w, s.bottom / h }, c, { topShift * k, random, 0, 0 } });
    Queue(t, BLEND_ALPHA, s_test, true);
}

void Line(int x0, int y0, int x1, int y1, Color c, float width, Blend b)
{
    if (!IsValid(s_white)) return;
    float dx = (float)(x1 - x0), dy = (float)(y1 - y0);
    const float len = sqrtf(dx * dx + dy * dy);
    if (len > 0.f) { dx /= len; dy /= len; } else dx = 1.f;
    // half a pixel past both ends, width across
    const float ax = x0 + .5f - dx * .5f, ay = y0 + .5f - dy * .5f;
    const float bx = x1 + .5f + dx * .5f, by = y1 + .5f + dy * .5f;
    const float nx = -dy * width * .5f, ny = dx * width * .5f, k = s_scale;
    s_verts.insert(s_verts.end(), {
        { (ax + nx) * k, (ay + ny) * k, 0, 0, c }, { (bx + nx) * k, (by + ny) * k, 0, 0, c }, { (ax - nx) * k, (ay - ny) * k, 0, 0, c },
        { (ax - nx) * k, (ay - ny) * k, 0, 0, c }, { (bx + nx) * k, (by + ny) * k, 0, 0, c }, { (bx - nx) * k, (by - ny) * k, 0, 0, c } });
    Queue(s_white, b, s_test);
}

void MaskTest(int bits, int value)
{
    s_test = bits ? Stencil{ STENCIL_TEST, (BYTE)bits, 0, (BYTE)value } : Stencil{ STENCIL_OFF, 0, 0, 0 };
}

void StampMask(SowFrame f, int left, int top, int bits, bool set)
{
    if (!f || !bits || !IsValid(s_white)) return;
    const Stencil st = { STENCIL_WRITE, 0, (BYTE)bits, (BYTE)(set ? bits : 0) };
    for (const RECT& r : MaskRects(f)) {
        PushQuad((float)(left + r.left), (float)(top + r.top), (float)(left + r.right), (float)(top + r.bottom), 0, 0, 0, 0, White);
        Queue(s_white, BLEND_OPAQUE, st);
    }
}

void Fill(const RECT& dst, Color c, Blend b) { Draw(s_white, dst, nullptr, c, b); }

void SetGlow(bool on) { s_glowOn = on; }
const std::vector<Glow>& Glows() { return s_glows; }
void SetBloom(float strength) { s_bloom = max(0.f, strength); }
void LightPoint() { s_lightAt = (UINT)s_batches.size(); }
void EndWorld() { s_worldEnd = (UINT)s_batches.size(); }

// Built-in effect shaders, one quad each into the light or warp map
enum { FX_LIGHT, FX_SHOCK, FX_HAZE, FX_COUNT };
static void DrawFx(int fx, float x, float y, float rx, float ry, Color c)
{
    static Shader* s_fx[FX_COUNT];
    if (!IsValid(s_white) || rx <= 0.f || ry <= 0.f) return;
    if (!s_fx[FX_LIGHT]) {
        s_fx[FX_LIGHT] = CreateShader(nullptr, 0, kLightFrag, sizeof kLightFrag);
        s_fx[FX_SHOCK] = CreateShader(nullptr, 0, kShockFrag, sizeof kShockFrag);
        s_fx[FX_HAZE]  = CreateShader(nullptr, 0, kHazeFrag, sizeof kHazeFrag);
    }
    Shader* const before = s_shader;
    s_shader = s_fx[fx];
    PushQuad(x - rx, y - ry, x + rx, y + ry, 0, 0, 1, 1, c);
    Queue(s_white, BLEND_ADD, Stencil{ STENCIL_OFF, 0, 0, 0 }, false, fx == FX_LIGHT ? LAYER_LIGHT : LAYER_WARP);
    s_shader = before;
}

void DrawLight(float x, float y, float rx, float ry, Color c) { DrawFx(FX_LIGHT, x, y, rx, ry, Color{ c.r, c.g, c.b, 1.f }); }
void DrawShock(float x, float y, float rx, float ry, float push)
{
    DrawFx(FX_SHOCK, x, y, rx, ry, Color{ push * s_scale, rx > 0.f ? ry / rx : 1.f, 0.f, 1.f });
}
void DrawHaze(float x, float y, float rx, float ry, float wobble) { DrawFx(FX_HAZE, x, y, rx, ry, Color{ wobble * s_scale, 0.f, 0.f, 1.f }); }

static void DrawFrame(Texture* t, SowFrame f, int left, int top, Color tint, Blend b)
{
    if (t) Draw(t, RECT{ left, top, left + t->w, top + t->h }, nullptr, tint, b);
}

void DrawSprite(SowFrame f, int x, int y, Color tint, Blend b)
{
    if (!f) return;
    const SowFrameHeader* hd = (const SowFrameHeader*)f;
    DrawFrame(SpriteTexture(f), f, x - hd->hotX, y - hd->hotY, tint, b);
    if (!s_glowOn || b != BLEND_ADD) return;
    const Glow& g = FrameGlow(f);
    if (g.radius > 0.f)
        s_glows.push_back({ x + g.x, y + g.y, g.radius, { g.color.r * tint.r, g.color.g * tint.g, g.color.b * tint.b, 1.f } });
}

static void DrawScaled(Texture* t, SowFrame f, float x, float y, float scale, Color tint, Blend b)
{
    if (!IsValid(t)) return;
    const SowFrameHeader* hd = (const SowFrameHeader*)f;
    const float x0 = x - hd->hotX * scale, y0 = y - hd->hotY * scale;
    PushQuad(x0, y0, x0 + t->w * scale, y0 + t->h * scale, 0, 0, 1, 1, tint);
    Queue(t, b, s_test);
}

void DrawSpriteScaled(SowFrame f, float x, float y, float scale, Color tint, Blend b)
{
    DrawScaled(SpriteTexture(f), f, x, y, scale, tint, b);
}

void DrawSmoke(SowFrame f, float x, float y, float scale, Color c)
{
    DrawScaled(CachedFrame(s_smokes, f, FRAME_SMOKE), f, x, y, scale, c, BLEND_ALPHA);
}

void DrawContactShadow(SowFrame f, int x, int y, float alpha)
{
    Texture* t = CachedFrame(s_contacts, f, FRAME_CONTACT);
    if (!IsValid(t)) return;
    const SowFrameHeader* hd = (const SowFrameHeader*)f;
    const int left = x - hd->hotX - CONTACT_PAD, top = y - hd->hotY - CONTACT_PAD;
    Draw(t, RECT{ left, top, left + t->w, top + t->h }, nullptr, Color{ 1, 1, 1, alpha });
}

void DrawMask(SowFrame f, int left, int top, Color c, Blend b)
{
    DrawFrame(MaskTexture(f), f, left, top, c, b);
}

void DrawShape(SowFrame f, int x, int y, Color c, Blend b)
{
    if (!f) return;
    const SowFrameHeader* hd = (const SowFrameHeader*)f;
    DrawFrame(ShapeTexture(f), f, x - hd->hotX, y - hd->hotY, c, b);
}

void DrawSurface(const SowSurface* s, const RECT* dst, Blend b)
{
    if (!s || !s_dev) return;
    SurfaceTex& st = s_surfaces[s];
    if (!IsValid(st.tex) || st.tex->w != s->Width() || st.tex->h != s->Height()) {
        FreeTexture(st.tex);
        st.tex = NewImage(s->Width(), s->Height(), VK_FORMAT_R5G6B5_UNORM_PACK16, VK_IMAGE_USAGE_TRANSFER_DST_BIT);
    }
    st.pending = true;
    Draw(st.tex, dst ? *dst : RECT{ 0, 0, s->Width(), s->Height() }, nullptr, White, b);
}

void DrawImage(Texture* t, const RECT& dst, bool cover, Color tint)
{
    if (!IsValid(t)) return;
    RECT src = { 0, 0, t->w, t->h };
    const int dw = dst.right - dst.left, dh = dst.bottom - dst.top;
    if (cover && dw > 0 && dh > 0) {
        if ((long long)t->w * dh > (long long)t->h * dw) {   // wider: crop the sides
            const int w = (int)((long long)t->h * dw / dh);
            src.left = (t->w - w) / 2; src.right = src.left + w;
        } else {                                      // taller: crop top and bottom
            const int h = (int)((long long)t->w * dh / dw);
            src.top = (t->h - h) / 2; src.bottom = src.top + h;
        }
    }
    Draw(t, dst, &src, tint, BLEND_OPAQUE);
}

void Scanlines(int first, Color c, Blend b)
{
    for (int y = first; y < g_screenH; y += 2) Fill(RECT{ 0, y, g_screenW, y + 1 }, c, b);
}

void SetWorldScale(float s) { s_scale = s > 0.f ? s : 1.f; }

void BeginOverlay()
{
    s_scale = 1.f;
    if (s_overlayFrom == UINT_MAX) s_overlayFrom = (UINT)s_batches.size();
}

// Copied from the last presented scene at the next Present
Texture* CaptureScene()
{
    if (!IsValid(s_scene) || !s_scene->ready) return nullptr;
    Texture* t = NewImage(s_scene->w, s_scene->h, kSceneFormat, VK_IMAGE_USAGE_TRANSFER_DST_BIT);
    if (t) s_captures.push_back({ s_scene, t });
    return t;
}

// One-off copy of the scene into a host buffer, waited for
bool ReadScene(std::vector<WORD>& px, int& w, int& h)
{
    if (!IsValid(s_scene) || !s_scene->ready) return false;
    if (!Ok(vkWaitForFences(s_dev, 1, &s_frameFence, VK_TRUE, UINT64_MAX))) return false;
    w = s_scene->w; h = s_scene->h;
    Buffer rb;
    if (!EnsureBuffer(rb, (VkDeviceSize)w * h * 4, VK_BUFFER_USAGE_TRANSFER_DST_BIT)) return false;
    vkResetCommandBuffer(s_cmd, 0);
    VkCommandBufferBeginInfo cbi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    cbi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(s_cmd, &cbi);
    const VkImageMemoryBarrier pre = Barrier(s_scene->img, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT);
    vkCmdPipelineBarrier(s_cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         0, 0, NULL, 0, NULL, 1, &pre);
    VkBufferImageCopy reg = {};
    reg.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
    reg.imageExtent = { (uint32_t)w, (uint32_t)h, 1 };
    vkCmdCopyImageToBuffer(s_cmd, s_scene->img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, rb.buf, 1, &reg);
    const VkImageMemoryBarrier post = Barrier(s_scene->img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_SHADER_READ_BIT);
    VkBufferMemoryBarrier host = { VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER };
    host.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    host.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    host.srcQueueFamilyIndex = host.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    host.buffer = rb.buf;
    host.size = VK_WHOLE_SIZE;
    vkCmdPipelineBarrier(s_cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                         VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_HOST_BIT,
                         0, 0, NULL, 1, &host, 1, &post);
    vkEndCommandBuffer(s_cmd);
    VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO };
    si.commandBufferCount = 1;
    si.pCommandBuffers = &s_cmd;
    vkResetFences(s_dev, 1, &s_frameFence);
    const bool ok = Ok(vkQueueSubmit(s_queue, 1, &si, s_frameFence)) &&
                    Ok(vkWaitForFences(s_dev, 1, &s_frameFence, VK_TRUE, UINT64_MAX));
    if (ok) {
        px.resize((size_t)w * h);
        const DWORD* src = (const DWORD*)rb.map;     // BGRA
        for (size_t i = 0; i < px.size(); ++i) {
            const DWORD c = src[i];
            px[i] = (WORD)(((c >> 8) & 0xF800) | ((c >> 5) & 0x07E0) | ((c >> 3) & 0x001F));
        }
    }
    FreeBuffer(rb);
    if (!ok) Shutdown();                             // device lost: recreated at the next Present
    return ok;
}

// ---------------------------------------------------------------------------
// Present
// ---------------------------------------------------------------------------

// The scene masks' stencil image
static bool CreateStencil(int w, int h)
{
    VkImageCreateInfo ii = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
    ii.imageType = VK_IMAGE_TYPE_2D;
    ii.format = s_stencilFormat;
    ii.extent = { (uint32_t)w, (uint32_t)h, 1 };
    ii.mipLevels = 1;
    ii.arrayLayers = 1;
    ii.samples = VK_SAMPLE_COUNT_1_BIT;
    ii.tiling = VK_IMAGE_TILING_OPTIMAL;
    ii.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    ii.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ii.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (!Ok(vkCreateImage(s_dev, &ii, NULL, &s_stencil.img))) { s_stencil.img = VK_NULL_HANDLE; return false; }
    if (!BindImageMemory(s_stencil.img, s_stencil.mem)) return false;
    VkImageViewCreateInfo vi = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
    vi.image = s_stencil.img;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = s_stencilFormat;
    vi.subresourceRange = { (VkImageAspectFlags)(s_stencilFormat == VK_FORMAT_S8_UINT ? VK_IMAGE_ASPECT_STENCIL_BIT :
                            VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT), 0, 1, 0, 1 };
    if (!Ok(vkCreateImageView(s_dev, &vi, NULL, &s_stencil.view))) { s_stencil.view = VK_NULL_HANDLE; return false; }
    return true;
}

// The scene pass also gets the stencil
static VkFramebuffer CreateFramebuffer(VkRenderPass pass, const Texture* t)
{
    const VkImageView views[2] = { t->view, s_stencil.view };
    VkFramebufferCreateInfo fi = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };
    fi.renderPass = pass;
    fi.attachmentCount = pass == s_scenePass ? 2 : 1;
    fi.pAttachments = views;
    fi.width = (uint32_t)t->w;
    fi.height = (uint32_t)t->h;
    fi.layers = 1;
    VkFramebuffer fb = VK_NULL_HANDLE;
    return Ok(vkCreateFramebuffer(s_dev, &fi, NULL, &fb)) ? fb : VK_NULL_HANDLE;
}

static bool EnsureScene(int w, int h)
{
    if (IsValid(s_scene) && s_sceneFb && s_scene->w == w && s_scene->h == h) return true;
    vkDestroyFramebuffer(s_dev, s_sceneFb, NULL);    // previous frame is done
    s_sceneFb = VK_NULL_HANDLE;
    FreeTexture(s_scene);
    DestroyTargets();                                // the world's one shares the stencil
    DestroyStencil();
    s_scene = NewImage(w, h, kSceneFormat, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT);
    if (!s_scene) return false;
    if (!CreateStencil(w, h)) {
        DestroyStencil();
        FreeTexture(s_scene);
        return false;
    }
    if (!(s_sceneFb = CreateFramebuffer(s_scenePass, s_scene))) {
        FreeTexture(s_scene);
        return false;
    }
    return true;
}

// w x h pixels in a format, with its framebuffer
static bool EnsureTarget(Target& t, int w, int h, VkFormat fmt, VkRenderPass pass)
{
    if (IsValid(t.tex) && t.fb) return true;
    FreeTexture(t.tex);
    t.tex = NewImage(max(1, w), max(1, h), fmt, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT);
    return t.tex && (t.fb = CreateFramebuffer(pass, t.tex));
}

// Everything the battlefield effects need at this scene size
static bool EnsureFx(int w, int h)
{
    if (s_fxFailed) return false;
    if (!s_floatPass) {
        const VkDescriptorSetLayout sets[3] = { s_setLayout, s_setLayout, s_setLayout };
        const VkPushConstantRange pcr = { VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(Push) };
        VkPipelineLayoutCreateInfo pli = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
        pli.setLayoutCount = 3;
        pli.pSetLayouts = sets;
        pli.pushConstantRangeCount = 1;
        pli.pPushConstantRanges = &pcr;
        const bool ok = (s_floatPass = CreatePass(kFloatFormat, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, true)) &&
            Ok(vkCreatePipelineLayout(s_dev, &pli, NULL, &s_postLayout)) &&
            (s_lightMapFs = CreateModule(kLightMapFrag, sizeof kLightMapFrag)) &&
            (s_blurFs = CreateModule(kBlurFrag, sizeof kBlurFrag)) && (s_postFs = CreateModule(kPostFrag, sizeof kPostFrag)) &&
            CreatePipelines(s_floatPass, s_floatPipes) &&
            (s_lightMul = CreatePipeline(s_scenePass, STENCIL_OFF, BLEND_MULADD, s_vs, s_lightMapFs, false)) &&
            (s_lightAdd = CreatePipeline(s_scenePass, STENCIL_OFF, BLEND_ADD, s_vs, s_lightMapFs, false)) &&
            (s_blurPipe = CreatePipeline(s_floatPass, -1, BLEND_OPAQUE, s_vs, s_blurFs, false)) &&
            (s_postPipe = CreatePipeline(s_scenePass, STENCIL_OFF, BLEND_OPAQUE, s_vs, s_postFs, false, s_postLayout));
        if (!ok) {
            SowLog("Battlefield effects unavailable on this GPU");
            s_fxFailed = true;
            return false;
        }
    }
    const int hw = (w + 1) / 2, hh = (h + 1) / 2, qw = (w + 3) / 4, qh = (h + 3) / 4;
    if (EnsureTarget(s_world, w, h, kSceneFormat, s_scenePass) && EnsureTarget(s_lightMap, hw, hh, kFloatFormat, s_floatPass) &&
        EnsureTarget(s_warpMap, hw, hh, kFloatFormat, s_floatPass) && EnsureTarget(s_glowMap, hw, hh, kFloatFormat, s_floatPass) &&
        EnsureTarget(s_blur[0], qw, qh, kFloatFormat, s_floatPass) && EnsureTarget(s_blur[1], qw, qh, kFloatFormat, s_floatPass))
        return true;
    s_fxFailed = true;
    return false;
}

// Queued texture pixels and drawn surfaces, through one staging buffer
static void RecordUploads()
{
    struct Copy { Texture* t; VkDeviceSize off; const BYTE* src; size_t pitch; int rowBytes; };
    std::vector<Copy> copies;
    VkDeviceSize size = 0;
    auto add = [&](Texture* t, const BYTE* src, size_t pitch, int rowBytes) {
        copies.push_back({ t, size, src, pitch, rowBytes });
        size += ((VkDeviceSize)rowBytes * t->h + 15) & ~(VkDeviceSize)15;
    };
    for (auto& it : s_surfaces) {
        SurfaceTex& st = it.second;
        if (!st.pending || !IsValid(st.tex)) continue;
        st.pending = false;
        add(st.tex, (const BYTE*)it.first->Bits(), (size_t)it.first->Pitch(), st.tex->w * 2);
    }
    for (Upload& u : s_uploads) add(u.t, u.px.data(), (size_t)u.rowBytes, u.rowBytes);
    if (copies.empty() || !EnsureBuffer(s_staging, size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT)) return;

    std::vector<VkImageMemoryBarrier> pre, post;
    for (const Copy& c : copies) {
        BYTE* d = (BYTE*)s_staging.map + c.off;
        for (int y = 0; y < c.t->h; ++y) memcpy(d + (size_t)y * c.rowBytes, c.src + y * c.pitch, c.rowBytes);
        pre.push_back(Barrier(c.t->img, c.t->ready ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED,
                              VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT));
        post.push_back(Barrier(c.t->img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                               VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT));
    }
    vkCmdPipelineBarrier(s_cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                         VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, (uint32_t)pre.size(), pre.data());
    for (const Copy& c : copies) {
        VkBufferImageCopy reg = {};
        reg.bufferOffset = c.off;
        reg.imageSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
        reg.imageExtent = { (uint32_t)c.t->w, (uint32_t)c.t->h, 1 };
        vkCmdCopyBufferToImage(s_cmd, s_staging.buf, c.t->img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &reg);
        c.t->ready = true;
    }
    vkCmdPipelineBarrier(s_cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                         0, 0, NULL, 0, NULL, (uint32_t)post.size(), post.data());
    s_uploads.clear();
}

static void RecordCaptures()
{
    for (const Capture& c : s_captures) {
        if (!c.src->ready || !c.src->img || !c.dst->img) continue;
        const VkImageMemoryBarrier pre[2] = {
            Barrier(c.src->img, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                    VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT),
            Barrier(c.dst->img, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT) };
        vkCmdPipelineBarrier(s_cmd, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                             VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, NULL, 0, NULL, 2, pre);
        VkImageCopy reg = {};
        reg.srcSubresource = reg.dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 };
        reg.extent = { (uint32_t)c.dst->w, (uint32_t)c.dst->h, 1 };
        vkCmdCopyImage(s_cmd, c.src->img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                       c.dst->img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &reg);
        const VkImageMemoryBarrier post[2] = {
            Barrier(c.src->img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_SHADER_READ_BIT),
            Barrier(c.dst->img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
                    VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT) };
        vkCmdPipelineBarrier(s_cmd, VK_PIPELINE_STAGE_TRANSFER_BIT,
                             VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                             0, 0, NULL, 0, NULL, 2, post);
        c.dst->ready = true;
    }
    s_captures.clear();
}

static void BeginPass(VkRenderPass pass, VkFramebuffer fb, VkExtent2D ext)
{
    VkClearValue clear[2] = {};                      // black, stencil 0
    clear[0].color.float32[3] = 1.f;
    VkRenderPassBeginInfo bi = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };
    bi.renderPass = pass;
    bi.framebuffer = fb;
    bi.renderArea.extent = ext;
    bi.clearValueCount = pass == s_scenePass ? 2 : 1;
    bi.pClearValues = clear;
    vkCmdBeginRenderPass(s_cmd, &bi, VK_SUBPASS_CONTENTS_INLINE);
}

static void SetViewport(float x, float y, float w, float h, VkExtent2D fb)
{
    const VkViewport vp = { x, y, max(w, 1.f), max(h, 1.f), 0.f, 1.f };
    const VkRect2D sc = { { 0, 0 }, fb };
    vkCmdSetViewport(s_cmd, 0, 1, &vp);
    vkCmdSetScissor(s_cmd, 0, 1, &sc);
}

// SCENE: the stencil kinds' pipelines and masks. GLOW, LIGHT, WARP: one of the float maps
enum DrawTo { TO_SCENE, TO_SWAP, TO_GLOW, TO_LIGHT, TO_WARP };
static void DrawBatches(size_t from, size_t to, DrawTo target)
{
    const bool scene = target == TO_SCENE, map = target >= TO_GLOW;
    const Layer layer = target == TO_LIGHT ? LAYER_LIGHT : target == TO_WARP ? LAYER_WARP : LAYER_SCENE;
    VkPipeline bound = VK_NULL_HANDLE;
    int cmp = -1, write = -1, ref = -1, frame = -1;
    for (size_t i = from; i < to; ++i) {
        const Batch& b = s_batches[i];
        if (!b.tex->ready || b.layer != layer || (target == TO_GLOW && !b.glow)) continue;
        if (!scene && b.instanced) continue;         // not supported there
        VkPipeline p = scene ? s_scenePipes[b.st.kind][b.blend] : map ? s_floatPipes[b.blend] : s_swapPipes[b.blend];
        if (map && b.shader && !(p = ShaderPipe(*b.shader, false, FLOAT_PASS, b.blend))) continue;
        if (scene && b.shader) {
            if (VkPipeline q = ShaderPipe(*b.shader, b.instanced, b.st.kind, b.blend)) p = q;
            else if (!b.instanced) continue;         // broken shader: an effect is left out, sprites stay
            else p = ShaderPipe(s_builtIn, true, b.st.kind, b.blend);
        } else if (b.instanced)
            p = ShaderPipe(s_builtIn, true, b.st.kind, b.blend);
        if (!p) continue;
        if (b.frame >= 0 && b.frame != frame)
            vkCmdPushConstants(s_cmd, s_pipeLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                               offsetof(Push, frame), sizeof(ShaderFrame), &s_frames[frame = b.frame]);
        if (p != bound) {
            vkCmdBindPipeline(s_cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
            bound = p;
        }
        if (scene) {
            const VkStencilFaceFlags face = VK_STENCIL_FACE_FRONT_AND_BACK;
            if (b.st.cmp != cmp)     vkCmdSetStencilCompareMask(s_cmd, face, cmp = b.st.cmp);
            if (b.st.write != write) vkCmdSetStencilWriteMask(s_cmd, face, write = b.st.write);
            if (b.st.ref != ref)     vkCmdSetStencilReference(s_cmd, face, ref = b.st.ref);
        }
        vkCmdBindDescriptorSets(s_cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_pipeLayout, 0, 1, &b.tex->set, 0, NULL);
        if (b.instanced) vkCmdDraw(s_cmd, 4 * 6, b.count, 0, b.first);   // 4 stacked quads, see sprite_inst.vert
        else             vkCmdDraw(s_cmd, b.count, 1, b.first, 0);
    }
}

// Whole-target quad with up to three textures
static void DrawPost(VkPipeline p, UINT firstVertex, const Texture* a, const Texture* b = nullptr, const Texture* c = nullptr)
{
    const VkDescriptorSet sets[3] = { a->set, b ? b->set : VK_NULL_HANDLE, c ? c->set : VK_NULL_HANDLE };
    vkCmdBindPipeline(s_cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, p);
    vkCmdBindDescriptorSets(s_cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, b ? s_postLayout : s_pipeLayout, 0, b ? 3 : 1, sets, 0, NULL);
    vkCmdDraw(s_cmd, 6, 1, firstVertex, 0);
}

// Starts drawing into a target, viewport = all of it
static void BeginTarget(const Target& t, VkRenderPass pass)
{
    const VkExtent2D ext = { (uint32_t)t.tex->w, (uint32_t)t.tex->h };
    BeginPass(pass, t.fb, ext);
    SetViewport(0, 0, (float)ext.width, (float)ext.height, ext);
    t.tex->ready = true;
}

// Device lost: everything is recreated on the next Present
static bool Lost()
{
    SowLog("Vulkan device lost, recreating");
    Shutdown();
    return true;
}

bool Present(const RECT& client, const RECT& dst, int w, int h, int syncInterval)
{
    s_lastVsynced = false;
    struct Clear
    {
        ~Clear()
        {
            s_verts.clear();
            s_instances.clear();
            s_frames.clear();
            s_batches.clear();
            s_overlayFrom = UINT_MAX;
            ResetFrameFx();
            s_scale = 1.f;
            s_shader = nullptr;
            MaskTest(0, 0);
        }
    } clearQueue;
    if (!s_dev && (!s_window || !Init(s_window))) return false;
    const int cw = client.right - client.left, ch = client.bottom - client.top;
    if (cw <= 0 || ch <= 0) return true;             // minimised

    // one frame in flight: the previous one is done after this
    if (!Ok(vkWaitForFences(s_dev, 1, &s_frameFence, VK_TRUE, UINT64_MAX))) return Lost();
    DestroyAll(s_garbageInFlight);

    // vsync = FIFO; faster displays are paced to 60 by the game's timer
    const int sc = EnsureSwapchain(cw, ch, syncInterval > 0);
    if (sc == 1) return true;
    if (sc < 0) { Shutdown(); s_failed = true; return false; }
    uint32_t image = 0;
    VkResult r = vkAcquireNextImageKHR(s_dev, s_swap, UINT64_MAX, s_acquired, VK_NULL_HANDLE, &image);
    if (r == VK_ERROR_OUT_OF_DATE_KHR) { s_swapDirty = true; return true; }
    if (r == VK_SUBOPTIMAL_KHR) s_swapDirty = true;
    else if (!Ok(r)) return Lost();

    // from here on the frame is always submitted (the acquire semaphore is signalled)
    vkResetCommandBuffer(s_cmd, 0);
    VkCommandBufferBeginInfo cbi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    cbi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vkBeginCommandBuffer(s_cmd, &cbi);
    RecordUploads();
    RecordCaptures();

    // the scene quad after the queue
    const UINT blit = (UINT)s_verts.size();
    const float fw = (float)w, fh = (float)h;
    auto fullQuad = [&](Color c) {                   // c = input of the post shaders
        s_verts.insert(s_verts.end(), {
            { 0, 0, 0, 0, c }, { fw, 0, 1, 0, c }, { 0, fh, 0, 1, c },
            { 0, fh, 0, 1, c }, { fw, 0, 1, 0, c }, { fw, fh, 1, 1, c } });
        return (UINT)s_verts.size() - 6;
    };
    fullQuad(White);

    // battlefield effects used this frame
    const size_t sceneEnd = min((size_t)s_overlayFrom, s_batches.size());
    const size_t worldEnd = min((size_t)s_worldEnd, sceneEnd), lightAt = min((size_t)s_lightAt, worldEnd);
    bool light = false, warp = false, glow = false;
    if (s_worldEnd != UINT_MAX)
        for (size_t i = 0; i < worldEnd; ++i) {
            const Batch& b = s_batches[i];
            light |= b.layer == LAYER_LIGHT;
            warp  |= b.layer == LAYER_WARP;
            glow  |= b.glow && s_bloom > 0.f;
        }
    UINT lightAdd = 0, blurX = 0, blurY = 0, wideX = 0, wideY = 0, post = 0;
    if (light) lightAdd = fullQuad(Gray(0.07f));
    if (glow) {
        blurX = fullQuad(Color{ 1, 0, 0, 1 });       // tight, then a wider one
        blurY = fullQuad(Color{ 0, 1, 0, 1 });
        wideX = fullQuad(Color{ 2, 0, 0, 1 });
        wideY = fullQuad(Color{ 0, 2, 0, 1 });
    }
    if (glow || warp) post = fullQuad(Color{ glow ? s_bloom : 0.f, warp ? 1.f : 0.f, 0, 1 });

    if (w > 0 && h > 0 && EnsureScene(w, h) &&
        EnsureBuffer(s_vb, s_verts.size() * sizeof(Vertex), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT) &&
        EnsureBuffer(s_ib, s_instances.size() * sizeof(Instance), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT)) {
        memcpy(s_vb.map, s_verts.data(), s_verts.size() * sizeof(Vertex));
        if (!s_instances.empty()) memcpy(s_ib.map, s_instances.data(), s_instances.size() * sizeof(Instance));
        const Push push = { { 2.f / w, 2.f / h, -1.f, -1.f }, ShaderFrame() };   // game pixels to clip space
        const VkBuffer vbs[2] = { s_vb.buf, s_ib.buf };
        const VkDeviceSize zero[2] = {};
        vkCmdBindVertexBuffers(s_cmd, 0, 2, vbs, zero);
        vkCmdPushConstants(s_cmd, s_pipeLayout, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof push, &push);

        // 1. the queue at game resolution
        const Target sceneTarget = { s_scene, s_sceneFb };
        if ((light || warp || glow) && !EnsureFx(w, h)) light = warp = glow = false;
        if (light) {
            BeginTarget(s_lightMap, s_floatPass);
            DrawBatches(0, worldEnd, TO_LIGHT);
            vkCmdEndRenderPass(s_cmd);
        }
        if (warp) {
            BeginTarget(s_warpMap, s_floatPass);
            DrawBatches(0, worldEnd, TO_WARP);
            vkCmdEndRenderPass(s_cmd);
        }
        if (glow) {
            BeginTarget(s_glowMap, s_floatPass);
            DrawBatches(0, worldEnd, TO_GLOW);
            vkCmdEndRenderPass(s_cmd);
            const Texture* from = s_glowMap.tex;
            int to = 0;
            for (UINT quad : { blurX, blurY, wideX, wideY }) {
                BeginTarget(s_blur[to], s_floatPass);
                DrawPost(s_blurPipe, quad, from);
                vkCmdEndRenderPass(s_cmd);
                from = s_blur[to].tex;
                to ^= 1;
            }
        }
        BeginTarget(glow || warp ? s_world : sceneTarget, s_scenePass);
        if (light) {
            DrawBatches(0, lightAt, TO_SCENE);
            DrawPost(s_lightMul, blit, s_lightMap.tex);
            DrawPost(s_lightAdd, lightAdd, s_lightMap.tex);
            DrawBatches(lightAt, worldEnd, TO_SCENE);
        } else
            DrawBatches(0, worldEnd, TO_SCENE);
        if (glow || warp) {
            vkCmdEndRenderPass(s_cmd);
            BeginTarget(sceneTarget, s_scenePass);
            DrawPost(s_postPipe, post, s_world.tex, glow ? s_blur[1].tex : s_white, warp ? s_warpMap.tex : s_white);
        }
        DrawBatches(worldEnd, sceneEnd, TO_SCENE);
        vkCmdEndRenderPass(s_cmd);

        // 2. scaled into the window, then the overlay
        BeginPass(s_swapPass, s_swapFbs[image], s_swapExtent);
        SetViewport((float)dst.left, (float)dst.top, (float)(dst.right - dst.left), (float)(dst.bottom - dst.top), s_swapExtent);
        vkCmdBindPipeline(s_cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_swapPipes[BLEND_OPAQUE]);
        vkCmdBindDescriptorSets(s_cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, s_pipeLayout, 0, 1, &s_scene->set, 0, NULL);
        vkCmdDraw(s_cmd, 6, 1, blit, 0);
        DrawBatches(sceneEnd, s_batches.size(), TO_SWAP);
        vkCmdEndRenderPass(s_cmd);
    } else {
        BeginPass(s_swapPass, s_swapFbs[image], s_swapExtent);   // black
        vkCmdEndRenderPass(s_cmd);
    }
    vkEndCommandBuffer(s_cmd);

    const VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO };
    si.waitSemaphoreCount = 1;
    si.pWaitSemaphores = &s_acquired;
    si.pWaitDstStageMask = &waitStage;
    si.commandBufferCount = 1;
    si.pCommandBuffers = &s_cmd;
    si.signalSemaphoreCount = 1;
    si.pSignalSemaphores = &s_renderDone[image];
    vkResetFences(s_dev, 1, &s_frameFence);
    if (!Ok(vkQueueSubmit(s_queue, 1, &si, s_frameFence))) return Lost();
    s_garbageInFlight.insert(s_garbageInFlight.end(), s_garbage.begin(), s_garbage.end());
    s_garbage.clear();

    VkPresentInfoKHR pi = { VK_STRUCTURE_TYPE_PRESENT_INFO_KHR };
    pi.waitSemaphoreCount = 1;
    pi.pWaitSemaphores = &s_renderDone[image];
    pi.swapchainCount = 1;
    pi.pSwapchains = &s_swap;
    pi.pImageIndices = &image;
    r = vkQueuePresentKHR(s_queue, &pi);
    if (r == VK_SUBOPTIMAL_KHR || r == VK_ERROR_OUT_OF_DATE_KHR) s_swapDirty = true;
    else if (!Ok(r)) return Lost();
    s_lastVsynced = syncInterval == 1 && Ok(r);      // one tick per shown frame only at 60 Hz
    return true;
}

} // namespace Gfx
