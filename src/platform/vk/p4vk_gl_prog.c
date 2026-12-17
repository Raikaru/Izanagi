/* p4vk: GL shaders, programs and uniforms. There is no GLSL compiler here: glShaderSource keeps the text, glLinkProgram looks the pair of texts up in the program
 * pack (a directory made by tools/vkrt/p4vk_pack.py from the game's own GLSL: p4vk_devpack.h) and a program the pack lacks does not link (the caller,
 * p4gl_gl_build_program, reports it like any failed link). Uniform locations are answered locally from the entry's reflection; glUniform* writes into the
 * program's copy of its uniform block, which the draw uploads. */
#include "p4vk_gl_int.h"

typedef struct ModEnt {
    uint64_t key;
    VkShaderModule vs, fs, fs2;
    struct ModEnt *next;
} ModEnt;
static ModEnt *sMods;
static VkShaderModule make_module(const uint32_t *code, size_t bytes)
{
    VkShaderModuleCreateInfo mi = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    VkShaderModule m;

    mi.codeSize = bytes;
    mi.pCode = code;
    if (vkCreateShaderModule(P4V.dev, &mi, NULL, &m) != VK_SUCCESS) {
        return VK_NULL_HANDLE;
    }
    return m;
}

static const ModEnt *modules_for(const P4VkPackProgram *pk)
{
    ModEnt *e;

    for (e = sMods; e != NULL; e = e->next) {
        if (e->key == pk->srcKey) {
            return e;
        }
    }
    e = (ModEnt *)calloc(1, sizeof *e);
    e->key = pk->srcKey;
    e->vs = make_module(pk->vs, pk->vsBytes);
    e->fs = make_module(pk->fs, pk->fsBytes);
    e->fs2 = pk->fs2 != NULL ? make_module(pk->fs2, pk->fs2Bytes) : VK_NULL_HANDLE;
    e->next = sMods;
    sMods = e;
    return e;
}

void p4vk_prog_modules(const P4VkProg *p, P4VkMods *out)
{
    out->vs = p->vs;
    out->fs = p->fs;
    out->fs2 = p->fs2;
}

/* ---- shaders ---- */
static GLuint P4VK_API gl_CreateShader(GLenum type)
{
    P4VkShader *s = (P4VkShader *)calloc(1, sizeof *s);

    s->name = p4vk_gl_new_name(&P4G_nameCounter);
    s->type = type;
    p4vk_tab_set(&P4T_shader, s->name, s);
    return s->name;
}

static void P4VK_API gl_ShaderSource(GLuint shader, GLsizei count, const GLchar *const *strings, const GLint *lengths)
{
    P4VkShader *s = (P4VkShader *)p4vk_tab_get(&P4T_shader, shader);
    GLsizei i;
    size_t total = 0, at = 0;

    if (s == NULL) {
        return;
    }
    for (i = 0; i < count; i++) {
        total += lengths != NULL && lengths[i] >= 0 ? (size_t)lengths[i] : strlen(strings[i]);
    }
    free(s->src);
    s->src = (char *)malloc(total + 1);
    for (i = 0; i < count; i++) {
        const size_t n = lengths != NULL && lengths[i] >= 0 ? (size_t)lengths[i] : strlen(strings[i]);

        memcpy(s->src + at, strings[i], n);
        at += n;
    }
    s->src[total] = 0;
    s->n = total;
}

static void P4VK_API gl_CompileShader(GLuint shader)
{
    (void)shader;
}

static void P4VK_API gl_GetShaderiv(GLuint shader, GLenum pname, GLint *v)
{
    (void)shader;
    *v = pname == GLE_COMPILE_STATUS ? 1 : 0;
}

static void P4VK_API gl_GetShaderInfoLog(GLuint shader, GLsizei cap, GLsizei *len, GLchar *log)
{
    (void)shader;
    if (cap > 0) {
        log[0] = 0;
    }
    if (len != NULL) {
        *len = 0;
    }
}

static void P4VK_API gl_DeleteShader(GLuint shader)
{
    P4VkShader *s = (P4VkShader *)p4vk_tab_get(&P4T_shader, shader);

    if (s != NULL) {
        p4vk_tab_set(&P4T_shader, shader, NULL);
        free(s->src);
        free(s);
    }
}

/* ---- programs ---- */
static GLuint P4VK_API gl_CreateProgram(void)
{
    P4VkProg *p = (P4VkProg *)calloc(1, sizeof *p);

    p->name = p4vk_gl_new_name(&P4G_nameCounter);
    p4vk_tab_set(&P4T_prog, p->name, p);
    return p->name;
}

static void P4VK_API gl_AttachShader(GLuint prog, GLuint shader)
{
    P4VkProg *p = (P4VkProg *)p4vk_tab_get(&P4T_prog, prog);
    const P4VkShader *s = (const P4VkShader *)p4vk_tab_get(&P4T_shader, shader);

    if (p == NULL || s == NULL) {
        return;
    }
    if (s->type == GLE_VERTEX_SHADER) {
        p->vsName = shader;
    } else {
        p->fsName = shader;
    }
}

static void assign_locations(P4VkProg *p)
{
    int i, next = 0;
    const int nu = p->pk->nUniform;

    p->nSamp = p->pk->nSamp;
    p->nLocs = nu + p->nSamp;
    p->locs = (P4VkLoc *)calloc((size_t)p->nLocs, sizeof(P4VkLoc));
    for (i = 0; i < nu; i++) {
        p->locs[i].uni = i;
        p->locs[i].base = next;
        p->locs[i].count = p->pk->uniform[i].count > 0 ? p->pk->uniform[i].count : 1;
        next += p->locs[i].count;
    }
    for (i = 0; i < p->nSamp; i++) {
        p->locs[nu + i].uni = -2 - i;
        p->locs[nu + i].base = next;
        p->locs[nu + i].count = 1;
        next++;
    }
    p->nextLoc = next;
}

static void P4VK_API gl_LinkProgram(GLuint prog)
{
    P4VkProg *p = (P4VkProg *)p4vk_tab_get(&P4T_prog, prog);
    const P4VkShader *vs, *fs;
    const ModEnt *m;
    uint64_t key;

    if (p == NULL) {
        return;
    }
    vs = (const P4VkShader *)p4vk_tab_get(&P4T_shader, p->vsName);
    fs = (const P4VkShader *)p4vk_tab_get(&P4T_shader, p->fsName);
    p->linked = p->ok = 0;
    p->pk = NULL;
    if (vs == NULL || fs == NULL || vs->src == NULL || fs->src == NULL) {
        snprintf(p->log, sizeof p->log, "p4vk: a stage is missing");
        return;
    }
    if (getenv("P4VK_DUMP_ALL") != NULL) { /* every program text the run builds (tools/vkrt/p4vk_pack.py makes the pack from them) */
        p4vk_devpack_note_miss(p4vk_devpack_key(vs->src, vs->n, fs->src, fs->n), vs->src, vs->n, fs->src, fs->n);
    }
    p->pk = p4vk_devpack_find_src(vs->src, vs->n, fs->src, fs->n, &key);
    if (p->pk == NULL) {
        P4S.progMissing++;
        snprintf(p->log, sizeof p->log, "p4vk: program %016llx is not in the pack", (unsigned long long)key);
        p4vk_devpack_note_miss(key, vs->src, vs->n, fs->src, fs->n);
        return;
    }
    if (p->pk->uboSize > (int)P4VK_UBO_RANGE) {
        snprintf(p->log, sizeof p->log, "p4vk: program %016llx: a %d byte uniform block", (unsigned long long)key, p->pk->uboSize);
        p->pk = NULL;
        return;
    }
    m = modules_for(p->pk);
    if (m->vs == VK_NULL_HANDLE || m->fs == VK_NULL_HANDLE) {
        snprintf(p->log, sizeof p->log, "p4vk: program %016llx: vkCreateShaderModule failed", (unsigned long long)key);
        p->pk = NULL;
        return;
    }
    p->vs = m->vs;
    p->fs = m->fs;
    p->fs2 = m->fs2;
    p->uboBytes = p->pk->uboSize;
    free(p->ub);
    free(p->locs);
    p->ub = (uint8_t *)calloc(1, (size_t)(p->uboBytes > 0 ? p->uboBytes : 16));
    memset(p->sampUnit, 0, sizeof p->sampUnit);
    assign_locations(p);
    p->dirty = 1;
    p->linked = p->ok = 1;
}

static void P4VK_API gl_GetProgramiv(GLuint prog, GLenum pname, GLint *v)
{
    const P4VkProg *p = (const P4VkProg *)p4vk_tab_get(&P4T_prog, prog);

    switch (pname) {
    case GLE_LINK_STATUS: *v = p != NULL && p->linked; break;
    case GLE_INFO_LOG_LENGTH: *v = p != NULL ? (GLint)strlen(p->log) : 0; break;
    default: *v = 0; break;
    }
}

static void P4VK_API gl_DeleteProgram(GLuint prog)
{
    P4VkProg *p = (P4VkProg *)p4vk_tab_get(&P4T_prog, prog);

    if (p != NULL) {
        p4vk_tab_set(&P4T_prog, prog, NULL);
        free(p->ub);
        free(p->locs);
        free(p);
        if (P4G.prog == prog) {
            P4G.prog = 0;
        }
    }
}

static void P4VK_API gl_UseProgram(GLuint prog)
{
    P4G.prog = prog;
}

/* ---- uniforms ---- */
static GLint P4VK_API gl_GetUniformLocation(GLuint prog, const GLchar *name)
{
    const P4VkProg *p = (const P4VkProg *)p4vk_tab_get(&P4T_prog, prog);
    char base[64];
    const char *br;
    int el = 0, i;

    if (p == NULL || !p->linked) {
        return -1;
    }
    snprintf(base, sizeof base, "%s", name);
    br = strchr(base, '[');
    if (br != NULL) {
        el = atoi(br + 1);
        base[br - base] = 0;
    }
    for (i = 0; i < p->pk->nUniform; i++) {
        if (!strcmp(p->pk->uniform[i].name, base)) {
            return el < p->locs[i].count ? p->locs[i].base + el : -1;
        }
    }
    for (i = 0; i < p->pk->nSamp; i++) {
        if (!strcmp(p->pk->samp[i].name, base)) {
            return p->locs[p->pk->nUniform + i].base;
        }
    }
    return -1; /* optimised out of the pack (GL does the same for an unused uniform) */
}

/* kind: 0 float, 1 vec2, 2 vec3, 3 vec4, 4 int, 5 mat3 array, 6 mat4 array, 7 vec3 array, 8 vec4 array */
static void uni_write(GLint loc, int kind, const void *data, int count)
{
    P4VkProg *p = (P4VkProg *)p4vk_tab_get(&P4T_prog, P4G.prog);
    const P4VkLoc *le = NULL;
    const uint8_t *s = (const uint8_t *)data;
    uint8_t *base;
    int i, k, el;

    if (p == NULL || !p->linked || loc < 0) {
        return;
    }
    for (i = 0; i < p->nLocs; i++) {
        if (loc >= p->locs[i].base && loc < p->locs[i].base + p->locs[i].count) {
            le = &p->locs[i];
            break;
        }
    }
    if (le == NULL) {
        return;
    }
    if (le->uni < 0) {
        if (kind == 4 && le->uni <= -2) {
            p->sampUnit[-2 - le->uni] = *(const int *)data;
        }
        return;
    }
    el = loc - le->base;
    base = p->ub + p->pk->uniform[le->uni].offset;
    switch (kind) {
    case 0: case 4: memcpy(base + el * 16, s, 4); break;
    case 1: memcpy(base + el * 16, s, 8); break;
    case 2: memcpy(base + el * 16, s, 12); break;
    case 3: memcpy(base + el * 16, s, 16); break;
    case 7: for (k = 0; k < count; k++) { memcpy(base + (el + k) * 16, s + k * 12, 12); } break;
    case 8: for (k = 0; k < count; k++) { memcpy(base + (el + k) * 16, s + k * 16, 16); } break;
    case 6: memcpy(base + (size_t)el * 64, s, (size_t)count * 64); break;
    case 5:
        for (k = 0; k < count; k++) {
            int c;

            for (c = 0; c < 3; c++) {
                memcpy(base + (size_t)(el + k) * 48 + (size_t)c * 16, s + (size_t)k * 36 + (size_t)c * 12, 12);
            }
        }
        break;
    default: break;
    }
    p->dirty = 1;
}

static void P4VK_API gl_Uniform1i(GLint loc, GLint v0)
{
    uni_write(loc, 4, &v0, 1);
}

static void P4VK_API gl_Uniform1f(GLint loc, GLfloat v0)
{
    uni_write(loc, 0, &v0, 1);
}

static void P4VK_API gl_Uniform2f(GLint loc, GLfloat v0, GLfloat v1)
{
    const GLfloat v[2] = {v0, v1};

    uni_write(loc, 1, v, 1);
}

static void P4VK_API gl_Uniform3f(GLint loc, GLfloat v0, GLfloat v1, GLfloat v2)
{
    const GLfloat v[3] = {v0, v1, v2};

    uni_write(loc, 2, v, 1);
}

static void P4VK_API gl_Uniform4f(GLint loc, GLfloat v0, GLfloat v1, GLfloat v2, GLfloat v3)
{
    const GLfloat v[4] = {v0, v1, v2, v3};

    uni_write(loc, 3, v, 1);
}

static void P4VK_API gl_Uniform3fv(GLint loc, GLsizei count, const GLfloat *v)
{
    uni_write(loc, 7, v, count);
}

static void P4VK_API gl_Uniform4fv(GLint loc, GLsizei count, const GLfloat *v)
{
    uni_write(loc, 8, v, count);
}

static void P4VK_API gl_UniformMatrix3fv(GLint loc, GLsizei count, GLboolean transpose, const GLfloat *v)
{
    (void)transpose;
    uni_write(loc, 5, v, count);
}

static void P4VK_API gl_UniformMatrix4fv(GLint loc, GLsizei count, GLboolean transpose, const GLfloat *v)
{
    (void)transpose;
    uni_write(loc, 6, v, count);
}

void p4vk_gl_reg_prog(P4VkProcAdd add)
{
#define ADD(n) add("gl" #n, (void *)gl_##n)
    ADD(CreateShader); ADD(DeleteShader); ADD(ShaderSource); ADD(CompileShader); ADD(GetShaderiv); ADD(GetShaderInfoLog); ADD(CreateProgram);
    ADD(DeleteProgram); ADD(AttachShader); ADD(LinkProgram); ADD(GetProgramiv); ADD(UseProgram); ADD(GetUniformLocation); ADD(Uniform1i); ADD(Uniform1f); ADD(Uniform2f); ADD(Uniform3f); ADD(Uniform4f); ADD(Uniform3fv);
    ADD(Uniform4fv); ADD(UniformMatrix3fv); ADD(UniformMatrix4fv);
#undef ADD
}

void p4vk_gl_prog_shutdown(void)
{
    size_t i;

    for (i = 0; i < P4T_prog.n; i++) {
        P4VkProg *p = (P4VkProg *)P4T_prog.v[i];

        if (p != NULL) {
            free(p->ub);
            free(p->locs);
            free(p);
        }
    }
    for (i = 0; i < P4T_shader.n; i++) {
        P4VkShader *sh = (P4VkShader *)P4T_shader.v[i];

        if (sh != NULL) {
            free(sh->src);
            free(sh);
        }
    }
    free(P4T_prog.v);
    free(P4T_shader.v);
    memset(&P4T_prog, 0, sizeof P4T_prog);
    memset(&P4T_shader, 0, sizeof P4T_shader);
    while (sMods != NULL) {
        ModEnt *n = sMods->next;

        vkDestroyShaderModule(P4V.dev, sMods->vs, NULL);
        vkDestroyShaderModule(P4V.dev, sMods->fs, NULL);
        if (sMods->fs2 != VK_NULL_HANDLE) {
            vkDestroyShaderModule(P4V.dev, sMods->fs2, NULL);
        }
        free(sMods);
        sMods = n;
    }
}
