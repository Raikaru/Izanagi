/* p4vk: instance, device, queue, descriptor layout, pipeline cache; memory (rings, buffer heap, device blocks); images; deferred destruction. */
#include "p4vk_int.h"
#include "p4vk_ir.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <time.h>
#endif

P4VkDev P4V;
P4VkStats P4S;

uint64_t p4vk_now_ns(void)
{
#ifdef _WIN32
    static LARGE_INTEGER f;
    LARGE_INTEGER c;

    if (f.QuadPart == 0) {
        QueryPerformanceFrequency(&f);
    }
    QueryPerformanceCounter(&c);
    return (uint64_t)((double)c.QuadPart * 1e9 / (double)f.QuadPart);
#else
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
#endif
}

#define CHK(x) do { VkResult r_ = (x); if (r_ != VK_SUCCESS) { fprintf(stderr, "p4vk: %s failed: %d (%s:%d)\n", #x, (int)r_, __FILE__, __LINE__); return 1; } } while (0)
#define CHKV(x) do { VkResult r_ = (x); if (r_ != VK_SUCCESS) { fprintf(stderr, "p4vk: %s failed: %d (%s:%d)\n", #x, (int)r_, __FILE__, __LINE__); abort(); } } while (0)

/* ---- memory types ---- */
uint32_t p4vk_find_mem(uint32_t bits, VkMemoryPropertyFlags want, VkMemoryPropertyFlags avoid)
{
    uint32_t i;

    for (i = 0; i < P4V.mem.memoryTypeCount; i++) {
        const VkMemoryPropertyFlags f = P4V.mem.memoryTypes[i].propertyFlags;

        if ((bits & (1u << i)) && (f & want) == want && !(f & avoid)) {
            return i;
        }
    }
    for (i = 0; i < P4V.mem.memoryTypeCount; i++) {
        if ((bits & (1u << i)) && (P4V.mem.memoryTypes[i].propertyFlags & want) == want) {
            return i;
        }
    }
    fprintf(stderr, "p4vk: no memory type for bits %x flags %x\n", bits, (unsigned)want);
    abort();
}

/* ---- rings: persistently mapped, bump allocated, reset when the frame that owns them is reused ---- */
void p4vk_ring_init(P4VkRing *r, VkDeviceSize cap, VkBufferUsageFlags usage)
{
    VkBufferCreateInfo bi = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    VkMemoryRequirements rq;
    VkMemoryAllocateInfo ai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    void *p;

    bi.size = cap;
    bi.usage = usage;
    bi.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    CHKV(vkCreateBuffer(P4V.dev, &bi, NULL, &r->buf));
    vkGetBufferMemoryRequirements(P4V.dev, r->buf, &rq);
    ai.allocationSize = rq.size;
    ai.memoryTypeIndex = p4vk_find_mem(rq.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, 0);
    CHKV(vkAllocateMemory(P4V.dev, &ai, NULL, &r->mem));
    CHKV(vkBindBufferMemory(P4V.dev, r->buf, r->mem, 0));
    CHKV(vkMapMemory(P4V.dev, r->mem, 0, VK_WHOLE_SIZE, 0, &p));
    r->ptr = (uint8_t *)p;
    r->cap = cap;
    r->top = r->high = 0;
}

void p4vk_ring_free(P4VkRing *r)
{
    if (r->buf != VK_NULL_HANDLE) {
        vkDestroyBuffer(P4V.dev, r->buf, NULL);
        vkFreeMemory(P4V.dev, r->mem, NULL);
    }
    memset(r, 0, sizeof *r);
}

int p4vk_ring_alloc(P4VkRing *r, VkDeviceSize n, VkDeviceSize align, VkDeviceSize *off)
{
    const VkDeviceSize o = (r->top + align - 1) / align * align;

    if (o + n > r->cap) {
        return 0;
    }
    r->top = o + n;
    if (r->top > r->high) {
        r->high = r->top;
    }
    *off = o;
    return 1;
}

/* ---- heaps: blocks of memory with a free list (GL buffer contents live in host-visible blocks, images in device-local ones) ---- */
static void heap_add_free(P4VkHeap *h, VkDeviceSize off, VkDeviceSize size)
{
    int lo = 0, hi, at;

    if (size == 0) {
        return;
    }
    hi = h->nFree;
    while (lo < hi) { /* the first range that starts at or after off (the list is sorted: a binary search, the free list gets long when a frame's vertex buffers come and go) */
        const int mid = (lo + hi) / 2;

        if (h->free[mid].off < off) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    at = lo;
    if (at > 0 && h->free[at - 1].off + h->free[at - 1].size == off) { /* joins the range before */
        h->free[at - 1].size += size;
        if (at < h->nFree && h->free[at - 1].off + h->free[at - 1].size == h->free[at].off) { /* and the one after */
            h->free[at - 1].size += h->free[at].size;
            memmove(&h->free[at], &h->free[at + 1], (size_t)(h->nFree - at - 1) * sizeof(P4VkHeapRange));
            h->nFree--;
        }
        return;
    }
    if (at < h->nFree && off + size == h->free[at].off) { /* joins the range after */
        h->free[at].off = off;
        h->free[at].size += size;
        return;
    }
    if (h->nFree == h->capFree) {
        h->capFree = h->capFree != 0 ? h->capFree * 2 : 16;
        h->free = (P4VkHeapRange *)realloc(h->free, (size_t)h->capFree * sizeof(P4VkHeapRange));
    }
    memmove(&h->free[at + 1], &h->free[at], (size_t)(h->nFree - at) * sizeof(P4VkHeapRange));
    h->free[at].off = off;
    h->free[at].size = size;
    h->nFree++;
}

static int heap_take(P4VkHeap *h, VkDeviceSize n, VkDeviceSize align, VkDeviceSize *off)
{
    int i;
    const VkDeviceSize mask = align - 1; /* alignments are powers of two */

    for (i = 0; i < h->nFree; i++) {
        const VkDeviceSize start = h->free[i].off, end = start + h->free[i].size;
        const VkDeviceSize o = (start + mask) & ~mask;

        if (o + n <= end) { /* cut the request out of the range: what is left before and after stays in the list (it cannot touch another range, so no merging) */
            const VkDeviceSize lead = o - start, trail = end - (o + n);

            if (lead == 0 && trail == 0) {
                memmove(&h->free[i], &h->free[i + 1], (size_t)(h->nFree - i - 1) * sizeof(P4VkHeapRange));
                h->nFree--;
            } else if (lead == 0) {
                h->free[i].off = o + n;
                h->free[i].size = trail;
            } else if (trail == 0) {
                h->free[i].size = lead;
            } else {
                if (h->nFree == h->capFree) {
                    h->capFree = h->capFree != 0 ? h->capFree * 2 : 16;
                    h->free = (P4VkHeapRange *)realloc(h->free, (size_t)h->capFree * sizeof(P4VkHeapRange));
                }
                memmove(&h->free[i + 2], &h->free[i + 1], (size_t)(h->nFree - i - 1) * sizeof(P4VkHeapRange));
                h->free[i].size = lead;
                h->free[i + 1].off = o + n;
                h->free[i + 1].size = trail;
                h->nFree++;
            }
            *off = o;
            return 1;
        }
    }
    return 0;
}

static P4VkHeap *heap_new(int hostVisible, uint32_t type, VkDeviceSize cap)
{
    P4VkHeap *h = (P4VkHeap *)calloc(1, sizeof *h);
    VkMemoryAllocateInfo ai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};

    ai.allocationSize = cap;
    ai.memoryTypeIndex = type;
    if (h == NULL || vkAllocateMemory(P4V.dev, &ai, NULL, &h->mem) != VK_SUCCESS) {
        fprintf(stderr, "p4vk: out of %s memory for a %llu byte block\n", hostVisible ? "host" : "device", (unsigned long long)cap);
        abort();
    }
    h->cap = cap;
    h->memType = type;
    h->hostVisible = hostVisible;
    if (hostVisible) {
        VkBufferCreateInfo bi = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        void *p;

        bi.size = cap;
        bi.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                   VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
        bi.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        CHKV(vkCreateBuffer(P4V.dev, &bi, NULL, &h->buf));
        CHKV(vkBindBufferMemory(P4V.dev, h->buf, h->mem, 0));
        CHKV(vkMapMemory(P4V.dev, h->mem, 0, VK_WHOLE_SIZE, 0, &p));
        h->ptr = (uint8_t *)p;
    }
    heap_add_free(h, 0, cap);
    h->next = P4V.heaps;
    P4V.heaps = h;
    P4V.devBytes += cap;
    return h;
}

P4VkHeap *p4vk_heap_alloc(int hostVisible, uint32_t typeBits, VkDeviceSize n, VkDeviceSize align, VkDeviceSize *off)
{
    uint32_t type;
    P4VkHeap *h;
    VkDeviceSize cap;

    if (align == 0) {
        align = 16;
    }
    if (hostVisible) {
        if (!P4V.hostTypeKnown) { /* the same for every buffer with these usages: asked once, not per glBufferData */
            VkMemoryRequirements rq;
            VkBufferCreateInfo bi = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
            VkBuffer tmp;

            bi.size = 256;
            bi.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
                       VK_BUFFER_USAGE_TRANSFER_SRC_BIT;
            CHKV(vkCreateBuffer(P4V.dev, &bi, NULL, &tmp));
            vkGetBufferMemoryRequirements(P4V.dev, tmp, &rq);
            vkDestroyBuffer(P4V.dev, tmp, NULL);
            P4V.hostType = p4vk_find_mem(rq.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, 0);
            P4V.hostTypeKnown = 1;
        }
        type = P4V.hostType;
    } else {
        type = p4vk_find_mem(typeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT);
    }
    for (h = P4V.heaps; h != NULL; h = h->next) {
        if (h->hostVisible == hostVisible && h->memType == type && heap_take(h, n, align, off)) {
            return h;
        }
    }
    {   /* block size: small on phones (the heap is committed memory), large on desktop */
        const VkDeviceSize blk = P4V.rules.isTiler ? (hostVisible ? (VkDeviceSize)16 << 20 : (VkDeviceSize)32 << 20) : (VkDeviceSize)128 << 20;

        cap = n + align > blk ? n + align : blk;
    }
    h = heap_new(hostVisible, type, cap);
    if (!heap_take(h, n, align, off)) {
        abort();
    }
    return h;
}

void p4vk_heap_release(P4VkHeap *h, VkDeviceSize off, VkDeviceSize n)
{
    heap_add_free(h, off, n);
}

/* ---- deferred destruction: what a deleted GL object held stays valid until the frame that may still use it has finished on the GPU ---- */
typedef struct Dead {
    int kind; /* 0 image, 1 heap range */
    P4VkImg *img;
    P4VkHeap *heap;
    VkDeviceSize off, size;
    uint64_t serial;
} Dead;
static Dead *sDead;
static size_t sNDead, sCapDead;

static void dead_push(const Dead *d)
{
    if (sNDead == sCapDead) {
        sCapDead = sCapDead != 0 ? sCapDead * 2 : 256;
        sDead = (Dead *)realloc(sDead, sCapDead * sizeof *sDead);
    }
    sDead[sNDead++] = *d;
}

void p4vk_defer_img(P4VkImg *im)
{
    Dead d;

    memset(&d, 0, sizeof d);
    d.kind = 0;
    d.img = im;
    d.serial = P4V.serial;
    dead_push(&d);
}

void p4vk_defer_heap(P4VkHeap *h, VkDeviceSize off, VkDeviceSize n)
{
    Dead d;

    memset(&d, 0, sizeof d);
    d.kind = 1;
    d.heap = h;
    d.off = off;
    d.size = n;
    d.serial = P4V.serial;
    dead_push(&d);
}

static void img_destroy(P4VkImg *im)
{
    p4vk_draw_image_destroyed(im);
    vkDestroyImageView(P4V.dev, im->view, NULL);
    vkDestroyImage(P4V.dev, im->image, NULL);
    p4vk_heap_release(im->heap, im->memOff, im->memSize);
    free(im);
}

void p4vk_collect(uint64_t completedSerial)
{
    size_t i, keep = 0;

    for (i = 0; i < sNDead; i++) {
        if (sDead[i].serial <= completedSerial) {
            if (sDead[i].kind == 0) {
                img_destroy(sDead[i].img);
            } else {
                p4vk_heap_release(sDead[i].heap, sDead[i].off, sDead[i].size);
            }
        } else {
            sDead[keep++] = sDead[i];
        }
    }
    sNDead = keep;
}

/* ---- images ---- */
VkImageLayout p4vk_rest_layout(const P4VkImg *im)
{
    return im->isDepth ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
}

void p4vk_img_barrier(P4VkImg *im, VkImageLayout from, VkImageLayout to, uint32_t baseLevel, uint32_t levelCount)
{
    VkImageMemoryBarrier b = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};

    p4vk_pass_end(); /* never inside a render pass instance */
    p4vk_cb_begin();
    /* stages by what the layouts say: into a transfer layout the previous users are shaders, attachments and earlier transfers; out of it the next ones are
     * shaders, attachments and transfers (no ALL_COMMANDS: it makes a tiler drain) */
    const VkPipelineStageFlags kUsers = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
                                        VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT;
    VkPipelineStageFlags srcStage = from == VK_IMAGE_LAYOUT_UNDEFINED ? VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT : kUsers;
    VkPipelineStageFlags dstStage = kUsers;
    b.srcAccessMask = from == VK_IMAGE_LAYOUT_UNDEFINED ? 0 : VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    b.dstAccessMask = VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT | VK_ACCESS_COLOR_ATTACHMENT_READ_BIT |
                      VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
    if (to == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL || to == VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL) {
        dstStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
        b.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_TRANSFER_WRITE_BIT;
    } else if (from == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL || from == VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL) {
        srcStage = VK_PIPELINE_STAGE_TRANSFER_BIT;
        b.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    }
    b.oldLayout = from;
    b.newLayout = to;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = im->image;
    b.subresourceRange.aspectMask = im->aspect;
    b.subresourceRange.baseMipLevel = baseLevel;
    b.subresourceRange.levelCount = levelCount;
    b.subresourceRange.layerCount = 1;
    vkCmdPipelineBarrier(P4V.frame[P4V.cur].cb, srcStage, dstStage, 0, 0, NULL, 0, NULL, 1, &b);
}

P4VkImg *p4vk_img_create(uint32_t w, uint32_t h, uint32_t levels, VkFormat fmt, int isDepth, int target)
{
    P4VkImg *im = (P4VkImg *)calloc(1, sizeof *im);
    VkImageCreateInfo ci = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    VkImageViewCreateInfo vi = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    VkMemoryRequirements rq;

    im->w = w;
    im->h = h;
    im->levels = levels;
    im->fmt = fmt;
    im->isDepth = isDepth;
    im->aspect = isDepth ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT;
    ci.imageType = VK_IMAGE_TYPE_2D;
    ci.format = fmt;
    ci.extent.width = w;
    ci.extent.height = h;
    ci.extent.depth = 1;
    ci.mipLevels = levels;
    ci.arrayLayers = 1;
    ci.samples = VK_SAMPLE_COUNT_1_BIT;
    ci.tiling = VK_IMAGE_TILING_OPTIMAL;
    im->target = isDepth || target;
    ci.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
               (isDepth ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : target ? (VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT) : 0);
    ci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    ci.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    CHKV(vkCreateImage(P4V.dev, &ci, NULL, &im->image));
    vkGetImageMemoryRequirements(P4V.dev, im->image, &rq);
    im->heap = p4vk_heap_alloc(0, rq.memoryTypeBits, rq.size, rq.alignment, &im->memOff);
    im->memSize = rq.size;
    CHKV(vkBindImageMemory(P4V.dev, im->image, im->heap->mem, im->memOff));
    vi.image = im->image;
    vi.viewType = VK_IMAGE_VIEW_TYPE_2D;
    vi.format = fmt;
    vi.subresourceRange.aspectMask = im->aspect;
    vi.subresourceRange.levelCount = levels;
    vi.subresourceRange.layerCount = 1;
    CHKV(vkCreateImageView(P4V.dev, &vi, NULL, &im->view));
    /* An RGBA8 image is a plain image: no mutable-format list, no byte (R8G8B8A8_UINT) view. A list of two formats made Turnip drop the compression (UBWC) of every
     * RGBA8 image, the render targets and the textures (S20+, battle: 52.8 % GPU busy with the list, 45.9 % without), and nothing read the byte view: the pack's programs
     * sample through sampler2D. */
    p4vk_ir_push(P4C_INIT)->u.init = im; /* the first transition (UNDEFINED -> resting layout) is recorded in order with the frame's other commands */
    return im;
}

static VkFormat sSeen[32];
static int sOk[32], sNSeen;

void p4vk_format_cache_reset(void)
{
    sNSeen = 0;
}

int p4vk_format_vertex_ok(VkFormat f)
{
    VkFormatProperties fp;
    int i, v;

    for (i = 0; i < sNSeen; i++) {
        if (sSeen[i] == f) {
            return sOk[i];
        }
    }
    vkGetPhysicalDeviceFormatProperties(P4V.pd, f, &fp);
    v = (fp.bufferFeatures & VK_FORMAT_FEATURE_VERTEX_BUFFER_BIT) != 0;
    if (sNSeen < 32) {
        sSeen[sNSeen] = f;
        sOk[sNSeen++] = v;
    }
    return v;
}
