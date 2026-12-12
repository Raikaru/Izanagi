/* p4vk: GL buffers and vertex array objects. Buffer contents live in host-visible heap blocks (p4vk_mem.c); respecifying or deleting a buffer defers the release of
 * its range until the GPU is done with the frames that may read it. */
#include "p4vk_gl_int.h"

static P4VkBuf *buf_obj(uint32_t name)
{
    P4VkBuf *b = (P4VkBuf *)p4vk_tab_get(&P4T_buf, name);

    if (b == NULL && name != 0) {
        b = (P4VkBuf *)calloc(1, sizeof *b);
        b->name = name;
        p4vk_tab_set(&P4T_buf, name, b);
    }
    return b;
}

static P4VkVao *cur_vao(void)
{
    P4VkVao *v = P4G.vao != 0 ? (P4VkVao *)p4vk_tab_get(&P4T_vao, P4G.vao) : P4G_defVao;

    return v != NULL ? v : P4G_defVao;
}

static void P4VK_API gl_GenBuffers(GLsizei n, GLuint *out)
{
    GLsizei i;

    for (i = 0; i < n; i++) {
        out[i] = p4vk_gl_new_name(&P4G_nameCounter);
    }
}

static void buf_release(P4VkBuf *b)
{
    if (b->valid) {
        p4vk_defer_heap(b->heap, b->off, b->size);
        b->valid = 0;
    }
}

static void P4VK_API gl_DeleteBuffers(GLsizei n, const GLuint *names)
{
    GLsizei i;

    for (i = 0; i < n; i++) {
        P4VkBuf *b = (P4VkBuf *)p4vk_tab_get(&P4T_buf, names[i]);

        if (b != NULL) {
            buf_release(b);
            p4vk_tab_set(&P4T_buf, names[i], NULL);
            free(b);
        }
        if (P4G.arrayBuf == names[i]) {
            P4G.arrayBuf = 0;
        }
        if (P4G.boneBuf == names[i]) {
            P4G.boneBuf = 0;
        }
        if (P4G.uniBuf == names[i]) {
            P4G.uniBuf = 0;
        }
    }
}

static void P4VK_API gl_BindBuffer(GLenum target, GLuint name)
{
    if (name != 0) {
        buf_obj(name);
    }
    switch (target) {
    case GLE_ARRAY_BUFFER: P4G.arrayBuf = name; break;
    case GLE_ELEMENT_ARRAY_BUFFER: cur_vao()->elem = name; break;
    case GLE_UNIFORM_BUFFER: P4G.uniBuf = name; break;
    default: break;
    }
}

static void P4VK_API gl_BindBufferBase(GLenum target, GLuint index, GLuint name)
{
    if (target == GLE_UNIFORM_BUFFER && index == 0) { /* GPU skinning's bone palette (p4gl_atomic.c) */
        P4G.boneBuf = name;
        if (name != 0) {
            buf_obj(name);
        }
    }
    P4G.uniBuf = name;
}

static void P4VK_API gl_BufferData(GLenum target, GLsizeiptr size, const void *data, GLenum usage)
{
    uint32_t name = target == GLE_ARRAY_BUFFER ? P4G.arrayBuf : target == GLE_ELEMENT_ARRAY_BUFFER ? cur_vao()->elem : target == GLE_UNIFORM_BUFFER ? P4G.uniBuf : 0;
    P4VkBuf *b = buf_obj(name);
    VkDeviceSize align = 16;

    (void)usage;
    if (b == NULL || size < 0) {
        return;
    }
    buf_release(b);
    b->gen++;
    if (target == GLE_UNIFORM_BUFFER && P4V.props.limits.minUniformBufferOffsetAlignment > align) {
        align = P4V.props.limits.minUniformBufferOffsetAlignment;
    }
    if (size == 0) {
        return;
    }
    b->heap = p4vk_heap_alloc(1, 0, (VkDeviceSize)size, align, &b->off);
    b->size = (VkDeviceSize)size;
    b->valid = 1;
    if (data != NULL) {
        memcpy(b->heap->ptr + b->off, data, (size_t)size);
    }
}

/* ---- vertex arrays ---- */
static void P4VK_API gl_GenVertexArrays(GLsizei n, GLuint *out)
{
    GLsizei i;

    for (i = 0; i < n; i++) {
        out[i] = p4vk_gl_new_name(&P4G_nameCounter);
    }
}

static void P4VK_API gl_DeleteVertexArrays(GLsizei n, const GLuint *names)
{
    GLsizei i;

    for (i = 0; i < n; i++) {
        P4VkVao *v = (P4VkVao *)p4vk_tab_get(&P4T_vao, names[i]);

        if (v != NULL) {
            p4vk_tab_set(&P4T_vao, names[i], NULL);
            free(v);
        }
        if (P4G.vao == names[i]) {
            P4G.vao = 0;
        }
    }
}

static void P4VK_API gl_BindVertexArray(GLuint name)
{
    if (name != 0 && p4vk_tab_get(&P4T_vao, name) == NULL) {
        P4VkVao *v = (P4VkVao *)calloc(1, sizeof *v);

        v->name = name;
        p4vk_tab_set(&P4T_vao, name, v);
    }
    P4G.vao = name;
}

static void P4VK_API gl_EnableVertexAttribArray(GLuint index)
{
    if (index < P4VK_MAX_ATTRIBS) {
        cur_vao()->a[index].enabled = 1;
    }
}

static void P4VK_API gl_VertexAttribPointer(GLuint index, GLint size, GLenum type, GLboolean norm, GLsizei stride, const void *pointer)
{
    P4VkAttrib *a;

    if (index >= P4VK_MAX_ATTRIBS) {
        return;
    }
    a = &cur_vao()->a[index];
    a->buf = P4G.arrayBuf;
    a->size = (uint32_t)size;
    a->type = type;
    a->norm = norm != 0;
    a->stride = (uint32_t)stride;
    a->offset = (uint64_t)(uintptr_t)pointer;
}

static void P4VK_API gl_VertexAttribDivisor(GLuint index, GLuint divisor)
{
    if (index < P4VK_MAX_ATTRIBS) {
        cur_vao()->a[index].divisor = divisor;
    }
}

void p4vk_gl_reg_buf(P4VkProcAdd add)
{
#define ADD(n) add("gl" #n, (void *)gl_##n)
    ADD(GenBuffers); ADD(DeleteBuffers); ADD(BindBuffer); ADD(BindBufferBase); ADD(BufferData); ADD(GenVertexArrays); ADD(DeleteVertexArrays);
    ADD(BindVertexArray); ADD(EnableVertexAttribArray); ADD(VertexAttribPointer); ADD(VertexAttribDivisor);
#undef ADD
}

void p4vk_gl_buf_shutdown(void)
{
    size_t i;

    for (i = 0; i < P4T_buf.n; i++) {
        free(P4T_buf.v[i]);
    }
    for (i = 0; i < P4T_vao.n; i++) {
        free(P4T_vao.v[i]);
    }
    free(P4T_buf.v);
    free(P4T_vao.v);
    memset(&P4T_buf, 0, sizeof P4T_buf);
    memset(&P4T_vao, 0, sizeof P4T_vao);
}
