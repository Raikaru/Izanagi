/* Im2D on OpenGL 3.3 core and OpenGL ES 3.0: the RenderWare immediate-mode 2D draws that the device block
 * exposes at +0x18..+0x24. The retail emitters are SkyIm2DRender* in decomp/src/rw/skyinst.c
 * (FUN_0040AFB0, FUN_0040B230, FUN_0040C0F0, FUN_0040D0A0); the port keeps their addresses
 * as the names of the functions below.
 *
 * Vertices are RwSky2DVertex, 64 bytes: screen-space x/y in pixels, depth, texture coordinates,
 * recipZ, and colour as four floats. A draw samples the raster that RwRenderState TEXTURERASTER
 * names (addressing and filter from the render state); vertex colour modulates the texel.
 * With no raster the draw is untextured. Depth test is off. Blending and the alpha test follow
 * the RpSky ALPHA_1 and TEST_1 state (src/render/p4gl_state.c). */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <limits.h>
#include <math.h>

#include <SDL3/SDL.h>

#include "../platform/pad/pad_sdl.h"
#include "../platform/config/p4cfg.h"
#include "p4gl.h"
#include "p4gl_gl.h"
#include "p4gl_gsblend.h"
#include "p4gl_layout_group.h"
#include "p4gl_layout_table.h"
#include "p4gl_passcull.h"
#include "p4gl_profile.h"
#include "p4gl_readback.h"
#include "../../movie/movie_content.h"
#include "p4pc/gmem.h"
#include "p4pc/ps2_libc.h"
#include "p4pc/tables.h"
#include "p4pc/battle_sim.h"

/* RwPrimitiveType values used by the Im2D primitive entry points. */
#define P4GL_PRIM_LINELIST 1
#define P4GL_PRIM_POLYLINE 2
#define P4GL_PRIM_TRILIST 3
#define P4GL_PRIM_TRISTRIP 4
#define P4GL_PRIM_TRIFAN 5

static const char kImVertexSource[] =
    "layout(location = 0) in vec3 aPos;\n"
    "layout(location = 1) in vec4 aColor;\n"
    "layout(location = 2) in vec2 aUV;\n"
    "layout(location = 3) in float aRecipZ;\n"
    "#ifdef P4_AA_LINE\n"
    "layout(location = 4) in vec3 aNextPos;\n"
    "layout(location = 5) in vec4 aNextColor;\n"
    "layout(location = 6) in vec2 aNextUV;\n"
    "layout(location = 7) in float aNextRecipZ;\n"
    "flat out vec4 vLine;\n"
    "flat out ivec4 vLine16;\n"
    "flat out vec2 vLineBounds;\n"
    "/* The diamond |dx| + |dy| = 1/2 is an exact tie in the GS's 12.4 coordinates, so the rule is decided in integer sixteenths: NVIDIA 621.40's\n"
    " * compiler evaluated the float form (distance >= 0.5 with distance exactly 0.5) as false, which swapped a line's first and last pixel. */\n"
    "bool endpointExited(vec2 d, bool sx, bool positive) {\n"
    "    ivec2 n = ivec2(floor(d * 16.0 + 0.5));\n"
    "    int dist = abs(n.x) + abs(n.y);\n"
    "    int major = sx ? n.x : n.y, minor = sx ? n.y : n.x;\n"
    "    return dist >= 8 && (positive ? major > 0 : major < 0)\n"
    "        && (dist > 8 || minor >= 0);\n"
    "}\n"
    "bool majorIsX(vec2 d) {\n"
    "    ivec2 n = ivec2(floor(abs(d) * 16.0 + 0.5));\n"
    "    return n.x >= n.y;\n"
    "}\n"
    "#endif\n"
    "#ifndef P4_AA_LINE\n"
    "layout(location = 4) in vec4 aUvBounds;\n"
    "flat out vec4 vUvBounds;\n"
    "#endif\n"
    "uniform vec2 uViewport;\n"
    "uniform vec4 uCanvas;\n"
    "out vec4 vColor;\n"
    "out vec3 vUVQ;\n"
    "#ifdef P4_CANVAS_CLIP\n"
    "out vec2 vCanvasPos;\n"
    "#endif\n"
    "void main() {\n"
    "    vec3 pos = aPos;\n"
    "    vec4 colour = aColor;\n"
    "    float q = aRecipZ > 0.0 ? aRecipZ : 1.0;\n"
    "    vec3 uvq = vec3(aUV * q, q);\n"
    "#ifdef P4_AA_LINE\n"
    "    vec2 p0 = floor(aPos.xy * 16.0) / 16.0;\n"
    "    vec2 p1 = floor(aNextPos.xy * 16.0) / 16.0;\n"
    "    vec2 d = p1 - p0;\n"
    "    bool sx = majorIsX(d);\n"
    "    float majorDelta = sx ? d.x : d.y;\n"
    "    float start = sx ? p0.x : p0.y, dependent = sx ? p0.y : p0.x;\n"
    "    float slope = majorDelta != 0.0 ? (sx ? d.y : d.x) / majorDelta : 0.0;\n"
    "    vec2 r0 = floor(p0 + 0.5), r1 = floor(p1 + 0.5);\n"
    "    float first = sx ? r0.x : r0.y, last = sx ? r1.x : r1.y;\n"
    "    float direction = majorDelta >= 0.0 ? 1.0 : -1.0;\n"
    "    if (endpointExited(p0 - r0, sx, majorDelta >= 0.0)) first += direction;\n"
    "    if (!endpointExited(p1 - r1, sx, majorDelta >= 0.0)) last -= direction;\n"
    "    float lo = min(first, last), hi = max(first, last);\n"
    "    vLineBounds = majorDelta == 0.0 || direction * (last - first) < 0.0 ? vec2(1.0, 0.0) : vec2(lo, hi);\n"
    "    vLine = vec4(start, dependent, slope, sx ? 1.0 : 0.0);\n"
    "    /* the same line in whole GS sixteenths (start and dependent coordinate of the first end, major and minor delta), taken from the floored endpoints as integers: p0 above is floor(x) / 16, whose float round trip (x16 again) was a sixteenth short on an ES driver */\n"
    "    ivec2 q0 = ivec2(floor(aPos.xy * 16.0)), q1 = ivec2(floor(aNextPos.xy * 16.0)), dq = q1 - q0;\n"
    "    vLine16 = ivec4(sx ? q0.x : q0.y, sx ? q0.y : q0.x, sx ? dq.x : dq.y, sx ? dq.y : dq.x);\n"
    "    float dep0 = dependent + slope * (lo - start), dep1 = dependent + slope * (hi - start);\n"
    "    vec2 lower = vec2(lo - 0.5, floor(min(dep0, dep1)) - 0.5);\n"
    "    vec2 upper = vec2(hi + 0.5, ceil(max(dep0, dep1)) + 0.5);\n"
    "    vec2 corner = mix(lower, upper, vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1)));\n"
    "    pos.xy = sx ? corner : corner.yx;\n"
    "    float t = majorDelta != 0.0 ? (corner.x - start) / majorDelta : 0.0;\n"
    "    pos.z = mix(aPos.z, aNextPos.z, t);\n"
    "    colour = mix(aColor, aNextColor, t);\n"
    "    float nextQ = aNextRecipZ > 0.0 ? aNextRecipZ : 1.0;\n"
    "    uvq = mix(uvq, vec3(aNextUV * nextQ, nextQ), t);\n"
    "#endif\n"
    "    /* A GS vertex at an integer coordinate is on a pixel centre (+ 0.5 here), so the edges of a sprite or a letterbox bar run through the\n"
    "     * centres of their boundary pixels. The GS includes a centre on a top or left edge and leaves out one on a bottom or right edge; GL leaves\n"
    "     * the choice to the GPU, and llvmpipe and an Adreno 650 include the bottom edge of the picture instead of the top one (the title's letterbox\n"
    "     * bars came out one row low). p4gl_gl.c probes the rule: P4_TIE_BIAS moves the vertices 1/128 pixel up and left (a few of the subpixel steps GPUs\n"
    "     * snap them to), which puts such a centre on the GS's side. */\n"
    "#ifdef P4_TIE_BIAS\n"
    "    const float kTie = 1.0 / 128.0;\n"
    "#else\n"
    "    const float kTie = 0.0;\n"
    "#endif\n"
    "    /* Sky converts to GS 12.4 after adding XYOFFSET. Within its positive guardband this floors\n"
    "     * screen coordinates, including negative/offscreen ones, before the pixel-centre rule. */\n"
    "    vec2 gsPos = floor(pos.xy * 16.0) / 16.0;\n"
    "    vec2 ndc = vec2((gsPos.x + 0.5 - kTie) / uViewport.x * 2.0 - 1.0, 1.0 - (gsPos.y + 0.5 - kTie) / uViewport.y * 2.0);\n"
    "    if (uCanvas != vec4(1.0, 1.0, 0.0, 0.0)) ndc = ndc * uCanvas.xy + uCanvas.zw;\n"
    "#ifdef P4_CANVAS_CLIP\n"
    "    vCanvasPos = ndc;\n"
    "#endif\n"
    "    /* The vertex z is a GS Z in 0..65535 (larger is nearer); GL depth 0 is near; kept off the far plane. */\n"
    "    float depth = (1.0 - clamp(pos.z, 0.0, 65535.0) / 65535.0) * 0.999;\n"
    "    gl_Position = vec4(ndc, depth * 2.0 - 1.0, 1.0);\n"
    "    /* RwIm2DVertex colour is 0..255 per channel (RenderWare convention, as the game supplies it). */\n"
    "    vColor = colour / 255.0;\n"
    "    /* textureProj divides by q, which gives perspective-correct UVs. recipZ 0 means none. */\n"
    "    vUVQ = uvq;\n"
    "#ifndef P4_AA_LINE\n"
    "    vUvBounds = aUvBounds;\n"
    "#endif\n"
    "}\n";

/* Rectangle transport is conservative; the fragment shader owns GS coverage.
 * This does not move the GS +.5 sample grid or any continuous 3D geometry. */
static const char kCellVertexSource[] =
    "layout(location=0) in vec4 aRect;\n"
    "layout(location=1) in vec4 aColor0;\n"
    "layout(location=2) in vec4 aColor1;\n"
    "layout(location=3) in vec4 aColor2;\n"
    "layout(location=4) in vec4 aColor3;\n"
    "layout(location=5) in vec3 aUVQ0;\n"
    "layout(location=6) in vec3 aUVQ1;\n"
    "layout(location=7) in vec3 aUVQ2;\n"
    "layout(location=8) in vec3 aUVQ3;\n"
    "layout(location=9) in vec4 aDepth;\n"
    "layout(location=10) in float aCellFlags;\n"
    "uniform vec2 uViewport;\n"
    "uniform vec2 uCellPhysical;\n"
    "uniform vec2 uCellNative;\n"
    "uniform vec4 uCanvas;\n"
    "flat out vec4 vRect;\n"
    "flat out vec4 vCells;\n"
    "flat out vec4 vColor0, vColor1, vColor2, vColor3;\n"
    "flat out vec3 vUVQ0, vUVQ1, vUVQ2, vUVQ3;\n"
    "flat out vec4 vDepth;\n"
    "flat out int vCellFlags;\n"
    "#ifdef P4_CANVAS_CLIP\n"
    "out vec2 vCanvasPos;\n"
    "#endif\n"
    "void main() {\n"
    "    vRect=aRect;\n"
    "    if(uCellNative==uViewport && uCanvas==vec4(1.0,1.0,0.0,0.0)) vCells=ceil(aRect);\n"
    "    else {\n"
    "        vec4 edges=aRect+vec4(0.5);\n"
    "#ifdef P4_TIE_BIAS\n"
    "        edges-=vec4(1.0/128.0);\n"
    "#endif\n"
    "        edges=(edges/uViewport.xyxy-vec4(0.5))*uCanvas.xyxy+vec4(0.5)+uCanvas.zwzw*vec4(0.5,-0.5,0.5,-0.5);\n"
    "        edges=edges*uCellNative.xyxy-vec4(0.5);\n"
    "        vCells=ceil(edges);\n"
    "    }\n"
    "    vColor0=aColor0/255.0; vColor1=aColor1/255.0; vColor2=aColor2/255.0; vColor3=aColor3/255.0;\n"
    "    vUVQ0=vec3(aUVQ0.xy*aUVQ0.z,aUVQ0.z); vUVQ1=vec3(aUVQ1.xy*aUVQ1.z,aUVQ1.z);\n"
    "    vUVQ2=vec3(aUVQ2.xy*aUVQ2.z,aUVQ2.z); vUVQ3=vec3(aUVQ3.xy*aUVQ3.z,aUVQ3.z);\n"
    "    vDepth=(1.0-clamp(aDepth,vec4(0.0),vec4(65535.0))/65535.0)*0.999;\n"
    "    vCellFlags=int(aCellFlags);\n"
    "    vec2 corner=vec2(float(gl_VertexID&1), float(gl_VertexID>>1));\n"
    "    vec2 p=mix(vCells.xy, vCells.zw, corner);\n"
    "    vec2 ndc=vec2(p.x/uCellNative.x*2.0-1.0, 1.0-p.y/uCellNative.y*2.0);\n"
    "    ndc+=(corner*2.0-1.0)*vec2(2.0,-2.0)/uCellPhysical;\n"
    "#ifdef P4_CANVAS_CLIP\n"
    "    vCanvasPos=ndc;\n"
    "#endif\n"
    "    gl_Position=vec4(ndc,vDepth.x*2.0-1.0,1.0);\n"
    "}\n";

static const char kImFragmentSource[] =
    "#ifndef P4_RECT_CELLS\n"
    "in vec4 vColor;\n"
    "in vec3 vUVQ;\n"
    "#ifndef P4_AA_LINE\n"
    "flat in vec4 vUvBounds;\n"
    "uniform int uUvClamp;\n"
    "#endif\n"
    "#else\n"
    "flat in vec4 vRect, vCells;\n"
    "flat in vec4 vColor0, vColor1, vColor2, vColor3;\n"
    "flat in vec3 vUVQ0, vUVQ1, vUVQ2, vUVQ3;\n"
    "flat in vec4 vDepth;\n"
    "flat in int vCellFlags;\n"
    "uniform vec2 uCellPhysical;\n"
    "uniform vec2 uCellNative;\n"
    "uniform int uCellContinuousUV;\n"
    "vec4 cellWeights(vec2 p) {\n"
    "    vec2 t=(p-vRect.xy)/(vRect.zw-vRect.xy);\n"
    "    if((vCellFlags&1)!=0) {\n"
    "        if(t.y<=t.x) return vec4(1.0-t.x,t.x-t.y,0.0,t.y);\n"
    "        return vec4(1.0-t.y,0.0,t.y-t.x,t.x);\n"
    "    }\n"
    "    if(t.x+t.y<=1.0) return vec4(1.0-t.x-t.y,t.x,t.y,0.0);\n"
    "    return vec4(0.0,1.0-t.y,1.0-t.x,t.x+t.y-1.0);\n"
    "}\n"
    "#endif\n"
    "#ifdef P4_CANVAS_CLIP\n"
    "in vec2 vCanvasPos;\n"
    "uniform vec4 uCanvasClip;\n"
    "#endif\n"
    "uniform vec4 uCanvas;\n"
    "uniform vec2 uPixelDensity;\n"
    "uniform vec2 uVirtualTextureSize;\n"
    "uniform vec2 uUvScale;\n"
    "#if defined(P4_AA_LINE) || defined(P4_RECT_CELLS)\n"
    "uniform vec2 uViewport;\n"
    "#endif\n"
    "#ifdef P4_AA_LINE\n"
    "flat in vec4 vLine;\n"
    "flat in ivec4 vLine16;\n"
    "flat in vec2 vLineBounds;\n"
    "uniform vec2 uLinePixelScale;\n"
    "uniform int uLineABE;\n"
    "#endif\n"
    "uniform sampler2D uTexture;\n"
    "uniform int uTextured;\n"
    "uniform int uBorder;\n"
    "uniform int uSharp;\n"
    "uniform int uAlphaFunc;\n"
    "uniform float uAlphaRef;\n"
    "uniform int uAlphaInvert;\n"
    "bool alphaPasses(float a) {\n"
    "    float t = p4GsAlpha(a);\n"
    "    if (uAlphaFunc == 8) return false;\n"
    "    if (uAlphaFunc == 2) return t < uAlphaRef;\n"
    "    if (uAlphaFunc == 3) return t <= uAlphaRef;\n"
    "    if (uAlphaFunc == 4) return t == uAlphaRef;\n"
    "    if (uAlphaFunc == 5) return t >= uAlphaRef;\n"
    "    if (uAlphaFunc == 6) return t > uAlphaRef;\n"
    "    if (uAlphaFunc == 7) return t != uAlphaRef;\n"
    "    return true;\n"
    "}\n"
    "#ifndef P4_RECT_CELLS\n"
    "/* video.movie_filter = cubic: Catmull-Rom bicubic in nine bilinear taps (the outer rows and columns by their own negative lobes, the middle pair together). p is in texels; the\n"
    " * texture is clamped to its edge, so the taps beyond the picture read its border texel. */\n"
    "vec4 p4CatmullRom(sampler2D tex, vec2 uv, vec2 size) {\n"
    "    vec2 pos = uv * size;\n"
    "    vec2 p1 = floor(pos - 0.5) + 0.5;\n"
    "    vec2 f = pos - p1;\n"
    "    vec2 w0 = f * (-0.5 + f * (1.0 - 0.5 * f));\n"
    "    vec2 w1 = 1.0 + f * f * (-2.5 + 1.5 * f);\n"
    "    vec2 w2 = f * (0.5 + f * (2.0 - 1.5 * f));\n"
    "    vec2 w3 = f * f * (-0.5 + 0.5 * f);\n"
    "    vec2 w12 = w1 + w2;\n"
    "    vec2 t0 = (p1 - 1.0) / size, t3 = (p1 + 2.0) / size, t12 = (p1 + w2 / w12) / size;\n"
    "    vec4 c = texture(tex, vec2(t0.x, t0.y)) * (w0.x * w0.y) + texture(tex, vec2(t12.x, t0.y)) * (w12.x * w0.y) + texture(tex, vec2(t3.x, t0.y)) * (w3.x * w0.y)\n"
    "           + texture(tex, vec2(t0.x, t12.y)) * (w0.x * w12.y) + texture(tex, vec2(t12.x, t12.y)) * (w12.x * w12.y) + texture(tex, vec2(t3.x, t12.y)) * (w3.x * w12.y)\n"
    "           + texture(tex, vec2(t0.x, t3.y)) * (w0.x * w3.y) + texture(tex, vec2(t12.x, t3.y)) * (w12.x * w3.y) + texture(tex, vec2(t3.x, t3.y)) * (w3.x * w3.y);\n"
    "    return clamp(c, 0.0, 1.0);\n"
    "}\n"
    "/* video.movie_fit = fill: the backdrop of the bars is a blurred copy of the picture, 24 bilinear taps on a spiral of radius 36 texels (a movie is 640 wide). */\n"
    "vec4 p4BlurSpiral(sampler2D tex, vec2 uv, vec2 size) {\n"
    "    vec4 sum = vec4(0.0);\n"
    "    for (int i = 0; i < 24; i++) {\n"
    "        float a = float(i) * 2.399963;\n"
    "        float r = sqrt((float(i) + 0.5) / 24.0) * 36.0;\n"
    "        sum += texture(tex, uv + vec2(cos(a), sin(a)) * r / size);\n"
    "    }\n"
    "    return sum * (1.0 / 24.0);\n"
    "}\n"
    "#endif\n"
    "out vec4 fragColor;\n"
    "void main() {\n"
    "#if defined(P4_CANVAS_CLIP) && !defined(P4_RECT_CELLS)\n"
    "    if (any(lessThan(vCanvasPos, uCanvasClip.xy)) || any(greaterThanEqual(vCanvasPos, uCanvasClip.zw))) discard;\n"
    "#endif\n"
    "#ifdef P4_RECT_CELLS\n"
    "    vec2 physical=vec2(gl_FragCoord.x,uCellPhysical.y-gl_FragCoord.y);\n"
    "    vec2 cell=floor(physical*uCellNative/uCellPhysical);\n"
    "    if(all(lessThanEqual(uCellNative,vec2(32768.0))) && all(lessThanEqual(uCellPhysical,vec2(32768.0)))) {\n"
    "        ivec2 size=ivec2(uCellPhysical), pixel=ivec2(gl_FragCoord.xy);\n"
    "        pixel.y=size.y-1-pixel.y;\n"
    "        /* floor((2*pixel+1)*native/(2*size)): an integer division per fragment is a long instruction sequence on a mobile GPU, so while the\n"
    "         * numerator is exact in a float (below 2^24) the quotient is a float division corrected by its remainder (exact for these values) */\n"
    "        vec2 numerator=vec2((pixel*2+ivec2(1))*ivec2(uCellNative)), denominator=vec2(size*2);\n"
    "        if(all(lessThan(numerator,vec2(16000000.0)))) {\n"
    "            vec2 quotient=floor(numerator/denominator);\n"
    "            vec2 remainder=numerator-quotient*denominator;\n"
    "            quotient-=vec2(lessThan(remainder,vec2(0.0)));\n"
    "            quotient+=vec2(greaterThanEqual(remainder,denominator));\n"
    "            cell=quotient;\n"
    "        } else cell=vec2(((pixel*2+ivec2(1))*ivec2(uCellNative))/(size*2));\n"
    "    }\n"
    "    if(any(lessThan(cell,vCells.xy)) || any(greaterThanEqual(cell,vCells.zw))) discard;\n"
    "#ifdef P4_CANVAS_CLIP\n"
    "    vec2 nativeNdc=(cell+vec2(0.5))/uCellNative*vec2(2.0,-2.0)+vec2(-1.0,1.0);\n"
    "    if(any(lessThan(nativeNdc,uCanvasClip.xy)) || any(greaterThanEqual(nativeNdc,uCanvasClip.zw))) discard;\n"
    "#endif\n"
    "    bool identity=uCanvas==vec4(1.0,1.0,0.0,0.0);\n"
    "    vec4 weights=vec4(0.0);\n"
    "    if((vCellFlags&6)!=6 || (uTextured!=0 && uCellContinuousUV==0)) {\n"
    "        vec2 samplePoint=cell;\n"
    "        if(!identity || uCellNative!=uViewport) {\n"
    "            samplePoint=(cell+vec2(0.5))*uViewport/uCellNative;\n"
    "            if(!identity) samplePoint=(samplePoint-uViewport*0.5-uCanvas.zw*vec2(1.0,-1.0)*uViewport*0.5)/uCanvas.xy+uViewport*0.5;\n"
    "            samplePoint-=vec2(0.5);\n"
    "        }\n"
    "        weights=cellWeights(samplePoint);\n"
    "    }\n"
    "    vec4 c=(vCellFlags&4)!=0 ? vColor0 : vColor0*weights.x+vColor1*weights.y+vColor2*weights.z+vColor3*weights.w;\n"
    "#ifdef P4_CELL_FRAGDEPTH\n"
    "    gl_FragDepth=(vCellFlags&2)!=0 ? gl_FragCoord.z : dot(vDepth,weights);\n"
    "#endif\n"
    "#else\n"
    "    vec4 c = vColor;\n"
    "#endif\n"
    "    if (uTextured != 0) {\n"
    "        /* The half-pixel shift puts a nearest sample exactly on a texel boundary, where float error picks\n"
    "         * either side: a 1/64 texel bias picks the GS's (the later) texel. */\n"
    "#ifdef P4_RECT_CELLS\n"
    "        /* Preserve the original virtual-centre interpolation phase for continuous frame/camera copies. */\n"
    "        vec4 uvWeights=weights;\n"
    "        if(uCellContinuousUV!=0) {\n"
    "            vec2 p=physical*uViewport/uCellPhysical;\n"
    "            if(!identity) p=(p-uViewport*0.5-uCanvas.zw*vec2(1.0,-1.0)*uViewport*0.5)/uCanvas.xy+uViewport*0.5;\n"
    "            uvWeights=cellWeights(p-vec2(0.5));\n"
    "        }\n"
    "        vec3 uvq=vUVQ0*uvWeights.x+vUVQ1*uvWeights.y+vUVQ2*uvWeights.z+vUVQ3*uvWeights.w;\n"
    "#else\n"
    "        vec3 uvq = vUVQ;\n"
    "#ifdef P4_TIE_BIAS\n"
    "        /* the vertex shader moved the quad 1/128 pixel up and left (x - 1/128, GS y - 1/128, which is GL y + 1/128): the interpolants are affine in the\n"
    "         * screen, so the unmoved value at this pixel is the moved one less that much of their slopes */\n"
    "        uvq -= (1.0 / 128.0) * (dFdx(uvq) * uPixelDensity.x - dFdy(uvq) * uPixelDensity.y);\n"
    "#endif\n"
    "#endif\n"
    "#if !defined(P4_RECT_CELLS) && !defined(P4_AA_LINE)\n"
    "        /* video.hud_filter = smooth | sharp: the half-unit shift of the continuous draw (hud_edges_vertices) extrapolates the texture coordinates over the first half cell of the top and left\n"
    "         * edges, beyond the first texel of a quad; with a wrapping sampler that reads the opposite edge of the texture (the bottom row of a bust appeared as a line above it, the\n"
    "         * edges of a glow sprite as a rectangle: public issue 38). Never beyond the quad's own coordinates, as the exact cells never sample. */\n"
    "        if (uUvClamp != 0) uvq.xy = clamp(uvq.xy, vUvBounds.xy * uvq.z, vUvBounds.zw * uvq.z);\n"
    "#endif\n"
    "        uvq.xy *= uUvScale;\n"
    "        vec2 texels = uVirtualTextureSize.x > 0.0 ? uVirtualTextureSize : vec2(textureSize(uTexture, 0));\n"
    "        uvq.xy += uvq.z / (texels * 64.0);\n"
    "        vec4 tx;\n"
    "        if (uBorder != 0) {\n"
    "            tx = p4SampleBorder(uTexture, uvq.xy / uvq.z, uBorder);\n"
    "        } else {\n"
    "#ifndef P4_RECT_CELLS\n"
    "            if (uSharp == 2) {\n"
    "                tx = p4CatmullRom(uTexture, uvq.xy / uvq.z, texels);\n"
    "            } else if (uSharp == 3) {\n"
    "                tx = p4BlurSpiral(uTexture, uvq.xy / uvq.z, texels);\n"
    "            } else if (uSharp != 0) {\n"
    "                /* video.hud_filter = sharp (HUD draws above the native sample grid, linear sampler): sharp bilinear. A texel is one colour except within half an output pixel of a seam\n"
    "                 * between two texels, where the sample position runs from one texel centre to the other (the linear sampler then blends them): the blend is one output pixel wide,\n"
    "                 * however large the texels are on the screen. fwidth is the texel step per pixel; a texel smaller than a pixel (tw capped at 1) is plain bilinear.\n"
    "                 * A texture enlarged past 20 canvas units per texel (the glow of a fusion: a 32x32 gradient over 1700 units) is a smooth gradient, not art: the one-pixel blend turned it into\n"
    "                 * blocks of texels (public issue 38). The blend width grows with the texel's size in canvas units (uPixelDensity: pixels per canvas unit), from 20 units (sharp) to 40 (plain bilinear). */\n"
    "                vec2 tt = (uvq.xy / uvq.z) * texels, tw = clamp(fwidth(tt), vec2(1e-4), vec2(1.0)), seam = floor(tt + 0.5);\n"
    "                tw = mix(tw, vec2(1.0), clamp((1.0 / (tw * abs(uPixelDensity)) - 20.0) * (1.0 / 20.0), 0.0, 1.0));\n"
    "                tt = clamp((tt - seam) / tw + seam, seam - 0.5, seam + 0.5);\n"
    "                tx = texture(uTexture, tt / texels);\n"
    "            } else\n"
    "#endif\n"
    "            tx = textureProj(uTexture, uvq);\n"
    "        }\n"
    "        /* A frame-buffer feedback draw (TEX0.TCC = 0 in the GS) reads colour only: the frame's alpha channel holds blend\n"
    "         * state, not a picture. */\n"
    "        if (uTextured == 2) {\n"
    "            tx.a = 1.0;\n"
    "        }\n"
    "        c *= tx;\n"
    "    }\n"
    "#ifdef P4_AA_LINE\n"
    "    vec2 pixel = vec2(gl_FragCoord.x * uLinePixelScale.x, uViewport.y - gl_FragCoord.y * uLinePixelScale.y);\n"
    "    if (uCanvas != vec4(1.0, 1.0, 0.0, 0.0)) pixel = (pixel - uViewport * 0.5 - uCanvas.zw * vec2(1.0, -1.0) * uViewport * 0.5) / uCanvas.xy + uViewport * 0.5;\n"
    "    pixel = floor(pixel);\n"
    "    float major = vLine.w != 0.0 ? pixel.x : pixel.y;\n"
    "    float minor = vLine.w != 0.0 ? pixel.y : pixel.x;\n"
    "    if (major < vLineBounds.x || major > vLineBounds.y) discard;\n"
    "    /* The coverage is the exact rational 1 - |minor - line| in whole integers (no float slope, whose multiply-add a GPU may or may not fuse: that flipped the 7-bit alpha of 12 in 50,000\n"
    "     * random lines): rem / denom with denom = 16 |major delta| and rem = denom - |cross product| of the pixel and the line in sixteenths, and the 7-bit alpha floor(65535 rem / (512 denom)),\n"
    "     * which is q = (128 rem) / denom less one when the remainder r has 512 r < rem (65535 = 128 * 512 - 1). The products stay below 2^31 for lines up to 640 pixels (the major delta is at most\n"
    "     * 10240 sixteenths, and so is the minor one); longer lines keep the float form. The quotient is a float division corrected by its remainder: an integer divide is not exact everywhere. */\n"
    "    int aa7;\n"
    "    if (abs(vLine16.z) <= 10240) {\n"
    "        int denom = abs(vLine16.z) * 16;\n"
    "        int err = abs((int(minor) * 16 - vLine16.y) * vLine16.z - vLine16.w * (int(major) * 16 - vLine16.x));\n"
    "        if (err >= denom) discard;\n"
    "        int rem = denom - err;\n"
    "        int num = rem * 128;\n"
    "        int q = int(float(num) / float(denom));\n"
    "        q -= (q * denom > num) ? 1 : 0;\n"
    "        q += ((q + 1) * denom <= num) ? 1 : 0;\n"
    "        aa7 = q - (((num - q * denom) * 512 < rem) ? 1 : 0);\n"
    "    } else {\n"
    "        float coverage = 1.0 - abs(minor - (vLine.y + vLine.z * (major - vLine.x)));\n"
    "        if (coverage <= 0.0) discard;\n"
    "        aa7 = int(floor(min(coverage, 1.0) * 65535.0 / 512.0));\n"
    "    }\n"
    "    /* GS AA1 substitutes coverage only for full source alpha when ABE is set.\n"
    "     * The software-GS edge coverage is 16 bits, converted to the GS 7-bit factor. */\n"
    "    if (uLineABE == 0 || p4GsAlpha(c.a) >= 128.0) c.a = float(aa7) / 128.0;\n"
    "#endif\n"
    "    if (uAlphaFunc != 0 && alphaPasses(c.a) == (uAlphaInvert != 0)) {\n"
    "        discard;\n"
    "    }\n"
    "    c.a = p4GsAlphaOut(c.a);\n"
    "#ifdef P4_ROUND_BIAS\n"
    "    c.rgb = p4GsTruncate(c.rgb);\n"
    "#endif\n"
    "    fragColor = c;\n"
    "}\n";

/* Rect cells with the coverage in the geometry. The cell shader above tests, for every fragment, whether the cell of its pixel (floor((2p+1)*native/(2*size))) lies in
 * the rectangle's cell range [c0, c1). That set of pixels is exactly the block [e(c0), e(c1)) with e(c) = ceil((2*c*size - native)/(2*native)) (a pixel centre p+0.5 is at
 * or past the cell edge c*size/native), whatever the ratio of the target to the native cells, so the quad is drawn on those pixel edges (no tie, no bias) and no fragment
 * has a coverage test or a cell index to compute to be accepted. The numerator is below 2^24 (the CPU checks), so e() is exact in a float: the quotient is corrected by
 * its remainder as in the cell shader. The shader is cut to what a draw needs: P4_X_CONSTC (one colour for the rectangle: no colour weights), P4_X_TEX (textured),
 * P4_X_CONT (frame and camera copies sample at the pixel, not the cell), P4_X_NOALPHA (no alpha test: nothing discards, so the GPU can reject by depth before it shades),
 * P4_X_INT (the target is a whole multiple of the native cells: the cell of a pixel is floor(p/k)).
 * Only rectangles of one depth are drawn this way (the depth is the vertex's, exact in hardware). */
static const char kExactVertexSource[] =
    "layout(location=0) in vec4 aRect;\n"
    "layout(location=1) in vec4 aColor0;\n"
    "#ifndef P4_X_CONSTC\n"
    "layout(location=2) in vec4 aColor1;\n"
    "layout(location=3) in vec4 aColor2;\n"
    "layout(location=4) in vec4 aColor3;\n"
    "#endif\n"
    "#ifdef P4_X_TEX\n"
    "layout(location=5) in vec3 aUVQ0;\n"
    "layout(location=6) in vec3 aUVQ1;\n"
    "layout(location=7) in vec3 aUVQ2;\n"
    "layout(location=8) in vec3 aUVQ3;\n"
    "#endif\n"
    "layout(location=9) in vec4 aDepth;\n"
    "layout(location=10) in float aCellFlags;\n"
    "uniform vec2 uViewport;\n"
    "uniform vec2 uCellPhysical;\n"
    "uniform vec2 uCellNative;\n"
    "uniform vec4 uCanvas;\n"
    "flat out vec4 vColor0;\n"
    "#ifndef P4_X_CONSTC\n"
    "flat out vec4 vColor1, vColor2, vColor3;\n"
    "#endif\n"
    "#ifdef P4_X_TEX\n"
    "flat out vec3 vUVQ0, vUVQ1, vUVQ2, vUVQ3;\n"
    "#endif\n"
    "#if !defined(P4_X_CONSTC) || defined(P4_X_TEX)\n"
    "flat out vec4 vRect;\n"
    "flat out vec2 vSize;\n"
    "flat out float vDiag;\n"
    "#endif\n"
    "/* the physical pixel edge of cell edge c: ceil((2*c*size - native)/(2*native)), exact (numerator and products below 2^24) */\n"
    "vec2 pixelEdge(vec2 c) {\n"
    "    vec2 numerator=2.0*c*uCellPhysical-uCellNative, denominator=2.0*uCellNative;\n"
    "    vec2 q=floor(numerator/denominator);\n"
    "    vec2 r=numerator-q*denominator;\n"
    "    q-=vec2(lessThan(r,vec2(0.0)));\n"
    "    q+=vec2(greaterThanEqual(r,denominator));\n"
    "    r=numerator-q*denominator;\n"
    "    return q+vec2(greaterThan(r,vec2(0.0)));\n"
    "}\n"
    "void main() {\n"
    "    vec4 cells;\n"
    "    if(uCellNative==uViewport && uCanvas==vec4(1.0,1.0,0.0,0.0)) cells=ceil(aRect);\n"
    "    else {\n"
    "        vec4 edges=aRect+vec4(0.5);\n"
    "#ifdef P4_TIE_BIAS\n"
    "        edges-=vec4(1.0/128.0);\n"
    "#endif\n"
    "        edges=(edges/uViewport.xyxy-vec4(0.5))*uCanvas.xyxy+vec4(0.5)+uCanvas.zwzw*vec4(0.5,-0.5,0.5,-0.5);\n"
    "        edges=edges*uCellNative.xyxy-vec4(0.5);\n"
    "        cells=ceil(edges);\n"
    "    }\n"
    "    /* an edge far outside the target covers the same pixels as one just outside it, and keeps the arithmetic exact */\n"
    "    cells=clamp(cells,vec4(-4.0),vec4(uCellNative+vec2(4.0),uCellNative+vec2(4.0)).xyxy*vec4(1.0));\n"
    "    vec2 corner=vec2(float(gl_VertexID&1), float(gl_VertexID>>1));\n"
    "    vec2 px=pixelEdge(mix(cells.xy, cells.zw, corner));\n"
    "#ifdef P4_X_OVER\n"
    "    /* An edge on the target's border moves one pixel outside it: the pixels the rectangle covers are the same (what lies outside the target is clipped), but no edge of the geometry\n"
    "     * sits on the border itself, where a GPU that snaps or clips an edge lying exactly on the viewport can leave the border row or column of a full-screen fade unwritten. */\n"
    "    px-=vec2(lessThanEqual(px,vec2(0.0)));\n"
    "    px+=vec2(greaterThanEqual(px,uCellPhysical));\n"
    "#endif\n"
    "    vColor0=aColor0/255.0;\n"
    "#ifndef P4_X_CONSTC\n"
    "    vColor1=aColor1/255.0; vColor2=aColor2/255.0; vColor3=aColor3/255.0;\n"
    "#endif\n"
    "#ifdef P4_X_TEX\n"
    "    vUVQ0=vec3(aUVQ0.xy*aUVQ0.z,aUVQ0.z); vUVQ1=vec3(aUVQ1.xy*aUVQ1.z,aUVQ1.z);\n"
    "    vUVQ2=vec3(aUVQ2.xy*aUVQ2.z,aUVQ2.z); vUVQ3=vec3(aUVQ3.xy*aUVQ3.z,aUVQ3.z);\n"
    "#endif\n"
    "#if !defined(P4_X_CONSTC) || defined(P4_X_TEX)\n"
    "    vRect=aRect;\n"
    "    vSize=aRect.zw-aRect.xy;\n"
    "    vDiag=float(int(aCellFlags)&1);\n"
    "#endif\n"
    "    float depth=(1.0-clamp(aDepth.x,0.0,65535.0)/65535.0)*0.999;\n"
    "    gl_Position=vec4(px.x/uCellPhysical.x*2.0-1.0, 1.0-px.y/uCellPhysical.y*2.0, depth*2.0-1.0, 1.0);\n"
    "}\n";

static const char kExactFragmentSource[] =
    "flat in vec4 vColor0;\n"
    "#ifndef P4_X_CONSTC\n"
    "flat in vec4 vColor1, vColor2, vColor3;\n"
    "#endif\n"
    "#ifdef P4_X_TEX\n"
    "flat in vec3 vUVQ0, vUVQ1, vUVQ2, vUVQ3;\n"
    "#endif\n"
    "#if !defined(P4_X_CONSTC) || defined(P4_X_TEX)\n"
    "flat in vec4 vRect;\n"
    "flat in vec2 vSize;\n"
    "flat in float vDiag;\n"
    "vec4 cellWeights(vec2 p) {\n"
    "    vec2 t=(p-vRect.xy)/vSize;\n"
    "    if(vDiag!=0.0) {\n"
    "        if(t.y<=t.x) return vec4(1.0-t.x,t.x-t.y,0.0,t.y);\n"
    "        return vec4(1.0-t.y,0.0,t.y-t.x,t.x);\n"
    "    }\n"
    "    if(t.x+t.y<=1.0) return vec4(1.0-t.x-t.y,t.x,t.y,0.0);\n"
    "    return vec4(0.0,1.0-t.y,1.0-t.x,t.x+t.y-1.0);\n"
    "}\n"
    "#endif\n"
    "uniform vec2 uCellPhysical;\n"
    "uniform vec2 uCellNative;\n"
    "uniform vec2 uCellInvK;\n"
    "uniform vec4 uCanvas;\n"
    "uniform vec2 uViewport;\n"
    "uniform vec2 uVirtualTextureSize;\n"
    "uniform vec2 uUvScale;\n"
    "uniform sampler2D uTexture;\n"
    "uniform int uTextured;\n"
    "uniform int uBorder;\n"
    "#ifndef P4_X_NOALPHA\n"
    "uniform int uAlphaFunc;\n"
    "uniform float uAlphaRef;\n"
    "uniform int uAlphaInvert;\n"
    "bool alphaPasses(float a) {\n"
    "    float t = p4GsAlpha(a);\n"
    "    if (uAlphaFunc == 8) return false;\n"
    "    if (uAlphaFunc == 2) return t < uAlphaRef;\n"
    "    if (uAlphaFunc == 3) return t <= uAlphaRef;\n"
    "    if (uAlphaFunc == 4) return t == uAlphaRef;\n"
    "    if (uAlphaFunc == 5) return t >= uAlphaRef;\n"
    "    if (uAlphaFunc == 6) return t > uAlphaRef;\n"
    "    if (uAlphaFunc == 7) return t != uAlphaRef;\n"
    "    return true;\n"
    "}\n"
    "#endif\n"
    "out vec4 fragColor;\n"
    "void main() {\n"
    "#if !defined(P4_X_CONSTC) || (defined(P4_X_TEX) && !defined(P4_X_CONT))\n"
    "#define P4_X_WEIGHTS\n"
    "#endif\n"
    "#if defined(P4_X_WEIGHTS) || defined(P4_X_CONT)\n"
    "    vec2 physical=vec2(gl_FragCoord.x,uCellPhysical.y-gl_FragCoord.y);\n"
    "    bool identity=uCanvas==vec4(1.0,1.0,0.0,0.0);\n"
    "#endif\n"
    "#ifdef P4_X_WEIGHTS\n"
    "#ifdef P4_X_INT\n"
    "    /* physical is a pixel centre (p+0.5), so the quotient is never near an integer: the cell is floor((p+0.5)/k) with any reciprocal of k */\n"
    "    vec2 cell=floor(physical*uCellInvK);\n"
    "#else\n"
    "    vec2 cell;\n"
    "    {\n"
    "        /* floor((2*pixel+1)*native/(2*size)) as in the cell shader: a float division corrected by its remainder (the numerator is below 2^24) */\n"
    "        vec2 numerator=(floor(physical)*2.0+vec2(1.0))*uCellNative, denominator=uCellPhysical*2.0;\n"
    "        vec2 quotient=floor(numerator/denominator);\n"
    "        vec2 remainder=numerator-quotient*denominator;\n"
    "        quotient-=vec2(lessThan(remainder,vec2(0.0)));\n"
    "        quotient+=vec2(greaterThanEqual(remainder,denominator));\n"
    "        cell=quotient;\n"
    "    }\n"
    "#endif\n"
    "    vec2 samplePoint=cell;\n"
    "    if(!identity || uCellNative!=uViewport) {\n"
    "        samplePoint=(cell+vec2(0.5))*uViewport/uCellNative;\n"
    "        if(!identity) samplePoint=(samplePoint-uViewport*0.5-uCanvas.zw*vec2(1.0,-1.0)*uViewport*0.5)/uCanvas.xy+uViewport*0.5;\n"
    "        samplePoint-=vec2(0.5);\n"
    "    }\n"
    "    vec4 weights=cellWeights(samplePoint);\n"
    "#endif\n"
    "#ifdef P4_X_CONSTC\n"
    "    vec4 c=vColor0;\n"
    "#else\n"
    "    vec4 c=vColor0*weights.x+vColor1*weights.y+vColor2*weights.z+vColor3*weights.w;\n"
    "#endif\n"
    "#ifdef P4_X_TEX\n"
    "    if (uTextured != 0) {\n"
    "#ifdef P4_X_CONT\n"
    "        vec2 p=physical*uViewport/uCellPhysical;\n"
    "        if(!identity) p=(p-uViewport*0.5-uCanvas.zw*vec2(1.0,-1.0)*uViewport*0.5)/uCanvas.xy+uViewport*0.5;\n"
    "        vec4 uvWeights=cellWeights(p-vec2(0.5));\n"
    "#else\n"
    "        vec4 uvWeights=weights;\n"
    "#endif\n"
    "        vec3 uvq=vUVQ0*uvWeights.x+vUVQ1*uvWeights.y+vUVQ2*uvWeights.z+vUVQ3*uvWeights.w;\n"
    "        uvq.xy *= uUvScale;\n"
    "        vec2 texels = uVirtualTextureSize.x > 0.0 ? uVirtualTextureSize : vec2(textureSize(uTexture, 0));\n"
    "        uvq.xy += uvq.z / (texels * 64.0);\n"
    "        vec4 tx;\n"
    "        if (uBorder != 0) {\n"
    "            tx = p4SampleBorder(uTexture, uvq.xy / uvq.z, uBorder);\n"
    "        } else {\n"
    "            tx = textureProj(uTexture, uvq);\n"
    "        }\n"
    "        if (uTextured == 2) {\n"
    "            tx.a = 1.0;\n"
    "        }\n"
    "        c *= tx;\n"
    "    }\n"
    "#endif\n"
    "#ifndef P4_X_NOALPHA\n"
    "    if (uAlphaFunc != 0 && alphaPasses(c.a) == (uAlphaInvert != 0)) {\n"
    "        discard;\n"
    "    }\n"
    "#endif\n"
    "    c.a = p4GsAlphaOut(c.a);\n"
    "#ifdef P4_ROUND_BIAS\n"
    "    c.rgb = p4GsTruncate(c.rgb);\n"
    "#endif\n"
    "    fragColor = c;\n"
    "}\n";

/* DATE and AA1-line variants share the material/alpha-test fragment path. Line
 * expansion is compiled out of ordinary draws, including their vertex fetches. */
typedef struct ImProgram {
    GLuint program;
    GLint viewport;
    GLint canvas;
    GLint canvasClip;
    GLint pixelDensity;
    GLint virtualTextureSize;
    GLint uvScale;
    GLint gsBlend;
    GLint gsZf;
    GLint gsFix;
    GLint cellPhysical;
    GLint cellNative;
    GLint cellContinuousUV;
    GLint cellInvK;
    GLint textured;
    GLint alphaFunc;
    GLint alphaRef;
    GLint alphaInvert;
    GLint sampler;
    GLint date;
    GLint border;
    GLint sharp;
    GLint uvClamp;
    GLint linePixelScale;
    GLint lineABE;
} ImProgram;

static ImProgram sFetchProgs[96];     /* fast 0x54 OVER(Ad) framebuffer-fetch programs (sGsFetch == 1) */
static ImProgram sFetchFullProgs[96]; /* generalized framebuffer-fetch programs: 0x44/0x64/0x58/0x52 (sGsFetch == 2) */
static ImProgram sZfProgs[96];        /* zero-fetch exact ADD/SUB programs: 0x48/0x42/0x68/0x62 (sGsZf != 0) */
static ImProgram sProgs[96]; /* date | line << 1 | clip << 2 | rect cells << 3 | (cells with a varying depth) << 4; 32 + the exact-cell programs (select_program) */
static int sXTex, sXCont, sXNoAlpha, sXInt; /* what the draw in hand needs of an exact-cell program: textured, sampled at the pixel, no alpha test */
static int sXK[2];                   /* the whole multiple of native cells that the target is, for exact cells */
static GLuint sProgram;
static GLint sViewportLocation;
static GLint sCanvasLocation;
static GLint sCanvasClipLocation;
static GLint sPixelDensityLocation;
static GLint sVirtualTextureSizeLocation;
static GLint sUvScaleLocation;
static GLint sGsBlendLocation;
static GLint sGsZfLocation;
static GLint sGsFixLocation;
static int sGsBlend; /* 0: off, 1: OVER(As), 2: OVER(Ad), 3: OVER(FIX), 4: ADD(Ad), 5: SUB(Ad) */
static int sGsZf;    /* 0: off, 1: ADD(As), 2: SUB(As), 3: ADD(FIX), 4: SUB(FIX) (zero-fetch GL_ONE, GL_ONE) */
static int sGsFix;   /* GS FIX value 0..255 */
static int sGsFetch; /* 0: copy/plain, 1: fast 0x54 fetch, 2: generalized fetch */
static GLint sCellPhysicalLocation;
static GLint sCellNativeLocation;
static GLint sCellContinuousUVLocation;
static GLint sCellInvKLocation;
static GLint sTexturedLocation;
static GLint sAlphaFuncLocation;
static GLint sAlphaRefLocation;
static GLint sAlphaInvertLocation;
static GLint sSamplerLocation;
static GLint sDateLocation;
static GLint sBorderLocation;
static GLint sSharpLocation;
static GLint sUvClampLocation;
static int sHudUvClamp; /* the draw in hand has its quads' texture-coordinate bounds in the unused normal words of its vertices (hud_edges_vertices) */
static int sHudSharpDraw; /* the filter of the continuous draw in hand (uSharp): 0 the sampler's own, 1 sharp bilinear (video.hud_filter = sharp), 2 Catmull-Rom (a movie with video.movie_filter = cubic), 3 blurred (the backdrop of video.movie_fit = fill); im2d_draw sets it, im2d_material uploads it */
static int sMovieFilter;   /* P4CFG_MOVIE_FILTER_* of the movie draw in hand (p4gl_movie_draw); only read while sMovieFit >= 0 */
static int sMovieBlur;     /* the movie draw in hand is the blurred backdrop of video.movie_fit = fill */
static float sMovieCanvasAdj[2]; /* the half-cell terms im2d_canvas put into a zoom/stretch canvas for the exact-cell transport; the continuous path takes them out again (im2d_draw) */
static GLint sLinePixelScaleLocation;
static GLint sLineABELocation;
static GLuint sDestTexture;
static int sDestW;
static int sDestH;
static GLuint sVao;
static GLuint sVbo;
static GLuint sEbo;
static GLuint sLineVao;
static P4Sky2Vertex *sLineVertices;
static size_t sLineCapacity;
static int sReady;   /* set once the program and buffers exist */
static int sPrewarmKey = -1; /* the presentation mode whose variants im2d_prewarm built (-1: none yet) */
static int sFailed;  /* set after a failed setup; draws then fail without retrying */

/* TL, TR, BL, BR retain the authored diagonal and attributes. One instanced
 * envelope shades each native GS sample across its complete physical cell. */
typedef struct CellRect {
    float bounds[4], color[4][4], uvq[4][3], depth[4];
    float flags; /* diagonal TL-BR, constant Z, constant colour */
} CellRect;
typedef struct CellCandidate {
    float bounds[4];
    uint32_t corner[4];
    unsigned diagonal;
} CellCandidate;
typedef struct CellRun {
    int cells;
    uint32_t first, count;
} CellRun;
static CellRect *sCells;
static CellRun *sCellRuns;
static uint32_t *sCellIndices;
static size_t sCellCapacity, sCellRunCapacity, sCellIndexCapacity, sCellBase = SIZE_MAX;
static uint32_t sCellCount, sCellRunCount, sCellIndexCount;
static GLuint sCellVao, sCellVbo, sCellEbo;

typedef struct ImTextureState {
    int textured, border, continuous, nearest;
    float virtualWidth, virtualHeight;
    float uvScaleX, uvScaleY; /* game coordinates to the texture's: a frame raster's declared size over its texture's (1024x512 over the 640x448 frame) */
} ImTextureState;

/* The draw in hand, for deciding which rectangles can use exact cells (kinds 3 and 4 of a CellRun): the pixel and cell edges must be exact in a float, and a
 * draw with a clipped canvas draws exactly only the rectangles that lie well inside the clip (the others keep the cell shader's per-fragment test). */
static struct {
    int ok, clip, textured, continuous, nearest;
    double viewport[2], native[2], canvas[4], bounds[4], area; /* area: physical pixels per virtual pixel squared */
} sCellCtx;
/* P4PC_IM2D_CELLSTATS=1: what the rectangles of the cell draws are (counts and physical pixels, printed every 4000 cell draws): by run kind, and the classes
 * a (one colour, untextured), b (one colour, NEAREST texture, planar coordinates), c (frame or camera copy, planar coordinates), d (the rest) */
static unsigned long long sStatCount[16], sStatArea[16];
static unsigned sStatDraws;
static int sStatOn = -1;

static void im2d_exact_context(int width, int height, int pw, int ph, int nw, int nh, const float canvas[4], const float bounds[4], int clip, const ImTextureState *texture)
{
    static int enabled = -1;

    if (enabled < 0) {
        enabled = p4gl_gl_feature("P4PC_IM2D_EXACT");
    }
    sCellCtx.ok = 0;
    sXK[0] = sXK[1] = 0;
    sXInt = 0;
    sCellCtx.textured = texture->textured != 0;
    sCellCtx.continuous = texture->continuous != 0;
    sCellCtx.nearest = texture->nearest != 0;
    sCellCtx.area = ((double)pw / (double)width) * ((double)ph / (double)height);
    sCellCtx.viewport[0] = width; sCellCtx.viewport[1] = height;
    /* the cell edges and pixel edges are exact in a float while 2 * (cells + 4) * pixels stays below 2^24 */
    if (!enabled || nw <= 0 || nh <= 0 || 2.0 * ((double)nw + 4.0) * (double)pw >= 16000000.0 || 2.0 * ((double)nh + 4.0) * (double)ph >= 16000000.0) {
        return;
    }
    sCellCtx.ok = 1;
    if (pw % nw == 0 && ph % nh == 0 && pw / nw <= 64 && ph / nh <= 64) {
        sXInt = 1;
        sXK[0] = pw / nw;
        sXK[1] = ph / nh;
    }
    sCellCtx.clip = clip;
    sCellCtx.viewport[0] = width; sCellCtx.viewport[1] = height;
    sCellCtx.native[0] = nw; sCellCtx.native[1] = nh;
    for (int i = 0; i < 4; i++) {
        sCellCtx.canvas[i] = canvas[i];
        sCellCtx.bounds[i] = bounds[i];
    }
}

static double ceil_d(double x)
{
    const long long i = (long long)x;

    return (double)i + ((double)i < x ? 1.0 : 0.0);
}

/* Whether every cell of the rectangle, with one cell to spare on each side (the vertex shader's float arithmetic and the tie bias may move an edge by one), has its
 * centre inside the canvas clip by a clear margin: then the clip test of the cell shader would discard nothing. */
static int cell_inside_clip(const float b[4])
{
    const double margin = 1e-4;
    const int identity = sCellCtx.canvas[0] == 1.0 && sCellCtx.canvas[1] == 1.0 && sCellCtx.canvas[2] == 0.0 && sCellCtx.canvas[3] == 0.0;
    double c[4];

    if (sCellCtx.native[0] == sCellCtx.viewport[0] && sCellCtx.native[1] == sCellCtx.viewport[1] && identity) {
        for (int i = 0; i < 4; i++) c[i] = ceil_d(b[i]);
    } else {
        for (int i = 0; i < 4; i++) {
            const int y = i & 1;
            const double offset = y ? -0.5 * sCellCtx.canvas[3] : 0.5 * sCellCtx.canvas[2];
            const double e = ((b[i] + 0.5) / sCellCtx.viewport[y] - 0.5) * sCellCtx.canvas[y] + 0.5 + offset;

            c[i] = ceil_d(e * sCellCtx.native[y] - 0.5);
        }
    }
    for (int i = 0; i < 2; i++) {
        const double x = ((i ? c[2] : c[0] - 1.0) + 0.5) / sCellCtx.native[0] * 2.0 - 1.0;
        const double y = 1.0 - ((i ? c[3] : c[1] - 1.0) + 0.5) / sCellCtx.native[1] * 2.0;

        if (!(x >= sCellCtx.bounds[0] + margin && x < sCellCtx.bounds[2] - margin)) return 0;
        if (!(y >= sCellCtx.bounds[1] + margin && y < sCellCtx.bounds[3] - margin)) return 0;
    }
    return 1;
}

static void cell_triangle(GLenum mode, const uint16_t *indices, uint32_t triangle, uint32_t out[3])
{
    if (mode == GL_TRIANGLES) {
        out[0] = triangle * 3; out[1] = out[0] + 1; out[2] = out[0] + 2;
    } else if (mode == GL_TRIANGLE_FAN) {
        out[0] = 0; out[1] = triangle + 1; out[2] = triangle + 2;
    } else {
        out[0] = triangle; out[1] = triangle + 1; out[2] = triangle + 2;
    }
    if (indices) for (unsigned i = 0; i < 3; i++) out[i] = indices[out[i]];
}

static int cell_same_attributes(const P4Sky2Vertex *a, const P4Sky2Vertex *b)
{
    const float aq = a->recipZ > 0 ? a->recipZ : 1, bq = b->recipZ > 0 ? b->recipZ : 1;
    return a->z == b->z && a->u == b->u && a->v == b->v && aq == bq &&
           a->r == b->r && a->g == b->g && a->b == b->b && a->a == b->a;
}

static int cell_rectangle(GLenum mode, const P4Sky2Vertex *vertices, const uint16_t *indices,
                          uint32_t triangle, CellCandidate *out)
{
    uint32_t refs[6], masks[2] = {0, 0}, seen = 0;
    float x[6], y[6];
    cell_triangle(mode, indices, triangle, refs);
    cell_triangle(mode, indices, triangle + 1, refs + 3);
    for (unsigned i = 0; i < 6; i++) {
        x[i] = floorf(vertices[refs[i]].x * 16.0f) / 16.0f;
        y[i] = floorf(vertices[refs[i]].y * 16.0f) / 16.0f;
        if (i == 0) {
            out->bounds[0] = out->bounds[2] = x[i];
            out->bounds[1] = out->bounds[3] = y[i];
        } else {
            if (x[i] < out->bounds[0]) out->bounds[0] = x[i];
            if (y[i] < out->bounds[1]) out->bounds[1] = y[i];
            if (x[i] > out->bounds[2]) out->bounds[2] = x[i];
            if (y[i] > out->bounds[3]) out->bounds[3] = y[i];
        }
    }
    if (!(out->bounds[0] < out->bounds[2] && out->bounds[1] < out->bounds[3])) return 0;
    for (unsigned i = 0; i < 6; i++) {
        unsigned corner, bit;
        if ((x[i] != out->bounds[0] && x[i] != out->bounds[2]) ||
            (y[i] != out->bounds[1] && y[i] != out->bounds[3])) return 0;
        corner = (x[i] == out->bounds[2]) | ((y[i] == out->bounds[3]) << 1);
        bit = 1u << corner;
        if (masks[i / 3] & bit) return 0;
        masks[i / 3] |= bit;
        if (seen & bit) {
            if (!cell_same_attributes(&vertices[refs[i]], &vertices[out->corner[corner]])) return 0;
        } else {
            out->corner[corner] = refs[i];
            seen |= bit;
        }
    }
    if (seen != 15 || ((masks[0] & masks[1]) != 6 && (masks[0] & masks[1]) != 9)) return 0;
    out->diagonal = (masks[0] & masks[1]) == 9;
    return 1;
}

static void *cell_grow(void *buffer, size_t *capacity, size_t needed, size_t elementSize)
{
    const size_t maximum = (size_t)PTRDIFF_MAX / elementSize;
    size_t next = *capacity ? *capacity : 16;
    void *grown;
    if (needed <= *capacity) return buffer;
    if (needed > maximum) return NULL;
    while (next < needed) {
        if (next > maximum / 2) { next = needed; break; }
        next *= 2;
    }
    grown = realloc(buffer, next * elementSize);
    if (grown) *capacity = next;
    return grown;
}

static int cell_run(int cells, uint32_t first, uint32_t count)
{
    if (sCellRunCount && sCellRuns[sCellRunCount - 1].cells == cells) {
        sCellRuns[sCellRunCount - 1].count += count;
    } else {
        CellRun *grown = cell_grow(sCellRuns, &sCellRunCapacity, (size_t)sCellRunCount + 1, sizeof *grown);
        if (!grown) return 0;
        sCellRuns = grown;
        sCellRuns[sCellRunCount++] = (CellRun){cells, first, count};
    }
    return 1;
}

/* The four corners (top left, top right, bottom left, bottom right) have texture coordinates that depend on x for u and on y for v alone, and one q. */
static int cell_planar(const CellRect *r)
{
    return r->uvq[0][0] == r->uvq[2][0] && r->uvq[1][0] == r->uvq[3][0] && r->uvq[0][1] == r->uvq[1][1] && r->uvq[2][1] == r->uvq[3][1] &&
           r->uvq[0][2] == r->uvq[1][2] && r->uvq[0][2] == r->uvq[2][2] && r->uvq[0][2] == r->uvq[3][2];
}

static int cell_append_rect(const P4Sky2Vertex *vertices, const CellCandidate *candidate)
{
    CellRect *grown = cell_grow(sCells, &sCellCapacity, (size_t)sCellCount + 1, sizeof *grown);
    CellRect *rect;
    unsigned flags = candidate->diagonal | 6u;
    if (!grown) return 0;
    sCells = grown;
    rect = &sCells[sCellCount];
    memcpy(rect->bounds, candidate->bounds, sizeof rect->bounds);
    for (unsigned i = 0; i < 4; i++) {
        const P4Sky2Vertex *v = &vertices[candidate->corner[i]];
        rect->depth[i] = v->z;
        rect->color[i][0] = v->r; rect->color[i][1] = v->g;
        rect->color[i][2] = v->b; rect->color[i][3] = v->a;
        rect->uvq[i][0] = v->u; rect->uvq[i][1] = v->v;
        rect->uvq[i][2] = v->recipZ > 0 ? v->recipZ : 1;
        if (i) {
            if (rect->depth[i] != rect->depth[0]) flags &= ~2u;
            if (v->r != rect->color[0][0] || v->g != rect->color[0][1] ||
                v->b != rect->color[0][2] || v->a != rect->color[0][3]) flags &= ~4u;
        }
    }
    rect->flags = (float)flags;
    {
        /* 1: one depth for the whole rectangle (the hardware depth is exact), 2: a depth that varies (the shader writes it); 3 and 4: one depth too, at a target that is a whole
         * multiple of the native cells and (with a clipped canvas) inside the clip: the quad is the exact block of pixels, with one colour (3) or four (4) */
        int kind = (flags & 2u) != 0 ? 1 : 2;

        if (kind == 1 && sCellCtx.ok && (!sCellCtx.clip || cell_inside_clip(rect->bounds))) {
            kind = (flags & 4u) != 0 ? 3 : 4;
        }
        if (!cell_run(kind, sCellCount, 1)) return 0;
        if (sStatOn > 0) {
            const double area = (double)(rect->bounds[2] - rect->bounds[0]) * (double)(rect->bounds[3] - rect->bounds[1]) * sCellCtx.area;
            const int cc = (flags & 4u) != 0, planar = cell_planar(rect);
            const int cls = kind == 2 ? 12 : !sCellCtx.textured ? (cc ? 8 : 11) : sCellCtx.continuous ? (planar ? 10 : 15) : (cc && planar && sCellCtx.nearest ? 9 : sCellCtx.nearest ? 13 : 14);

            sStatCount[kind] += 1; sStatArea[kind] += (unsigned long long)area;
            sStatCount[cls] += 1; sStatArea[cls] += (unsigned long long)area;
        }
    }
    sCellCount++;
    return 1;
}

static int cell_append_triangle(GLenum mode, const uint16_t *indices, uint32_t triangle)
{
    uint32_t *grown;
    if (sCellIndexCount > INT_MAX - 3) return 0;
    grown = cell_grow(sCellIndices, &sCellIndexCapacity, (size_t)sCellIndexCount + 3, sizeof *grown);
    if (!grown) return 0;
    sCellIndices = grown;
    cell_triangle(mode, indices, triangle, &sCellIndices[sCellIndexCount]);
    if (!cell_run(0, sCellIndexCount, 3)) return 0;
    sCellIndexCount += 3;
    return 1;
}

/* No allocation/upload when a draw has no rectangles. Keep source ordering for
 * mixed lists/strips/fans, and the original draw-log/skip identity. */
static int cell_build(GLenum mode, const P4Sky2Vertex *vertices, const uint16_t *indices, uint32_t count)
{
    const uint32_t triangles = mode == GL_TRIANGLES ? count / 3 : count > 2 ? count - 2 : 0;
    uint32_t first = 0, triangle;
    CellCandidate candidate;
    while (first + 1 < triangles && !cell_rectangle(mode, vertices, indices, first, &candidate)) first++;
    if (first + 1 >= triangles) return 0;
    sCellCount = sCellRunCount = sCellIndexCount = 0;
    for (triangle = 0; triangle < first; triangle++)
        if (!cell_append_triangle(mode, indices, triangle)) goto failed;
    if (!cell_append_rect(vertices, &candidate)) goto failed;
    for (triangle = first + 2; triangle < triangles;) {
        if (triangle + 1 < triangles && cell_rectangle(mode, vertices, indices, triangle, &candidate)) {
            if (!cell_append_rect(vertices, &candidate)) goto failed;
            triangle += 2;
        } else {
            if (!cell_append_triangle(mode, indices, triangle++)) goto failed;
        }
    }
    return 1;
failed:
    fprintf(stderr, "p4gl: cannot allocate logical-cell rectangle transport\n");
    return -1;
}

static void cell_bind(uint32_t first)
{
    static const GLint sizes[11] = {4,4,4,4,4,3,3,3,3,4,1};
    static const size_t offsets[11] = {
        offsetof(CellRect, bounds), offsetof(CellRect, color[0]), offsetof(CellRect, color[1]),
        offsetof(CellRect, color[2]), offsetof(CellRect, color[3]), offsetof(CellRect, uvq[0]),
        offsetof(CellRect, uvq[1]), offsetof(CellRect, uvq[2]), offsetof(CellRect, uvq[3]),
        offsetof(CellRect, depth), offsetof(CellRect, flags)
    };
    if (!sCellVao) {
        p4gl_glGenVertexArrays(1, &sCellVao);
        p4gl_glGenBuffers(1, &sCellVbo);
        p4gl_glGenBuffers(1, &sCellEbo);
        p4gl_glBindVertexArray(sCellVao);
        for (GLuint i = 0; i < 11; i++) {
            p4gl_glEnableVertexAttribArray(i);
            p4gl_glVertexAttribDivisor(i, 1);
        }
    } else p4gl_glBindVertexArray(sCellVao);
    p4gl_glBindBuffer(GL_ARRAY_BUFFER, sCellVbo);
    if (sCellBase != first) {
        for (GLuint i = 0; i < 11; i++)
            p4gl_glVertexAttribPointer(i, sizes[i], GL_FLOAT, GL_FALSE, sizeof(CellRect),
                                      (const void *)((size_t)first * sizeof(CellRect) + offsets[i]));
        sCellBase = first;
    }
}

/* Whether the exact-cell vertex shader moves an edge on the target's border one pixel outside it (P4PC_IM2D_OVERCOVER=0 keeps the edge on the border). */
static int overcover_on(void)
{
    static int v = -1;

    if (v < 0) {
        v = p4gl_gl_feature("P4PC_IM2D_OVERCOVER");
    }
    return v;
}

/* The stage's source with the defines of its feature set in front, in memory the caller frees (NULL when there is none). */
static char *stage_text(const char *source, int features, int fragDepth, int exact)
{
    static const char *const defines[] = {
        "", "#define P4_AA_LINE\n", "#define P4_CANVAS_CLIP\n",
        "#define P4_AA_LINE\n#define P4_CANVAS_CLIP\n",
        "#define P4_RECT_CELLS\n", "#define P4_RECT_CELLS\n#define P4_AA_LINE\n",
        "#define P4_RECT_CELLS\n#define P4_CANVAS_CLIP\n",
        "#define P4_RECT_CELLS\n#define P4_CANVAS_CLIP\n#define P4_AA_LINE\n"
    };
    char *combined;
    static const char kFragDepth[] = "#define P4_CELL_FRAGDEPTH\n";
    static const char *const kExact[6] = {"#define P4_X_CONSTC\n", "#define P4_X_TEX\n", "#define P4_X_CONT\n", "#define P4_X_NOALPHA\n", "", "#define P4_X_INT\n"};
    const size_t featureLength = strlen(defines[features]), depthLength = fragDepth ? sizeof kFragDepth - 1 : 0, length = strlen(source) + 1;
    size_t exactLength = 0, at;

    for (int i = 0; i < 6; i++) {
        if ((exact & 16) && (exact & (1 << i))) exactLength += strlen(kExact[i]);
    }
    static const char kOver[] = "#define P4_X_OVER\n";

    combined = malloc(featureLength + depthLength + exactLength + sizeof kOver + length);
    if (combined == NULL) {
        return NULL;
    }
    memcpy(combined, defines[features], featureLength);
    if (fragDepth) memcpy(combined + featureLength, kFragDepth, depthLength);
    at = featureLength + depthLength;
    for (int i = 0; i < 6; i++) {
        if ((exact & 16) && (exact & (1 << i))) {
            const size_t n = strlen(kExact[i]);

            memcpy(combined + at, kExact[i], n);
            at += n;
        }
    }
    if ((exact & 16) && overcover_on()) {
        memcpy(combined + at, kOver, sizeof kOver - 1);
        at += sizeof kOver - 1;
    }
    memcpy(combined + at, source, length);
    return combined;
}

/* Builds (or loads from the binary cache) the program of these two stage texts and finds its uniforms. */
static int link_program(const char *vertexText, const char *fragmentText, const char *what, ImProgram *out)
{
    GLint destLocation;

    out->program = p4gl_gl_build_program(vertexText, fragmentText, what);
    if (out->program == 0) {
        return 0;
    }
    {
        /* all of the program's uniforms in one round trip to the render thread (each lookup waited for it: 18 waits per variant) */
        static const char *const kNames[] = {"uViewport", "uCanvas", "uPixelDensity", "uVirtualTextureSize", "uCellPhysical", "uCellNative",
                                             "uCellContinuousUV", "uTextured", "uAlphaFunc", "uAlphaRef", "uAlphaInvert", "uTexture", "uDate",
                                             "uBorder", "uLinePixelScale", "uLineABE", "uDest", "uCanvasClip", "uCellInvK", "uUvScale", "uGsBlend", "uSharp",
                                             "uGsZf", "uGsFix", "uUvClamp"};
        GLint loc[sizeof kNames / sizeof kNames[0]];

        p4gl_gl_uniform_locations(out->program, (int)(sizeof kNames / sizeof kNames[0]), kNames, loc);
        out->viewport = loc[0];
        out->canvas = loc[1];
        out->pixelDensity = loc[2];
        out->virtualTextureSize = loc[3];
        out->cellPhysical = loc[4];
        out->cellNative = loc[5];
        out->cellContinuousUV = loc[6];
        out->textured = loc[7];
        out->alphaFunc = loc[8];
        out->alphaRef = loc[9];
        out->alphaInvert = loc[10];
        out->sampler = loc[11];
        out->date = loc[12];
        out->border = loc[13];
        out->linePixelScale = loc[14];
        out->lineABE = loc[15];
        out->canvasClip = loc[17];
        out->cellInvK = loc[18];
        out->uvScale = loc[19];
        out->gsBlend = loc[20];
        out->sharp = loc[21];
        out->gsZf = loc[22];
        out->gsFix = loc[23];
        out->uvClamp = loc[24];
        destLocation = loc[16];
    }
    p4gl_glUseProgram(out->program);
    p4gl_glUniform1i(out->sampler, 0);
    if (out->date >= 0) {
        p4gl_glUniform1i(destLocation, 1);
    }
    return 1;
}

static int build_variant_program(ImProgram *out, int date, int line, int clip, int cells, int modeKind);

static int select_program(int date, int line, int clip, int cells)
{
    const int modeKind = sGsFetch == 1 ? 1 : sGsFetch == 2 ? 3 : (sGsZf != 0 && !date) ? 2 : 0;
    ImProgram *table = modeKind == 1 ? sFetchProgs : modeKind == 3 ? sFetchFullProgs : modeKind == 2 ? sZfProgs : sProgs;
    ImProgram *p = cells >= 3 ? &table[32 + (date != 0) + ((cells - 3) << 1) + (sXTex << 2) + (sXCont << 3) + (sXNoAlpha << 4) + (sXInt << 5)]
                              : &table[(date != 0) | ((line != 0) << 1) | ((clip != 0) << 2) | ((cells != 0) << 3) | ((cells == 2) << 4)];
    if ((clip || cells || modeKind != 0) && p->program == 0) {
        if (sFailed || !build_variant_program(p, date, line, clip, cells, modeKind)) {
            sFailed = 1;
            return 0;
        }
    }

    sProgram = p->program;
    sViewportLocation = p->viewport;
    sCanvasLocation = p->canvas;
    sCanvasClipLocation = p->canvasClip;
    sPixelDensityLocation = p->pixelDensity;
    sVirtualTextureSizeLocation = p->virtualTextureSize;
    sUvScaleLocation = p->uvScale;
    sGsBlendLocation = p->gsBlend;
    sGsZfLocation = p->gsZf;
    sGsFixLocation = p->gsFix;
    sCellPhysicalLocation = p->cellPhysical;
    sCellNativeLocation = p->cellNative;
    sCellContinuousUVLocation = p->cellContinuousUV;
    sCellInvKLocation = p->cellInvK;
    sTexturedLocation = p->textured;
    sAlphaFuncLocation = p->alphaFunc;
    sAlphaRefLocation = p->alphaRef;
    sAlphaInvertLocation = p->alphaInvert;
    sSamplerLocation = p->sampler;
    sDateLocation = p->date;
    sBorderLocation = p->border;
    sSharpLocation = p->sharp;
    sUvClampLocation = p->uvClamp;
    sLinePixelScaleLocation = p->linePixelScale;
    sLineABELocation = p->lineABE;
    return 1;
}

/* modeKind: 0 = DATE + copy exact blend (supports all uGsBlend/uGsFix/uGsZf), 1 = fast 0x54 fetch, 2 = zero-fetch ADD/SUB, 3 = generalized fetch (uGsBlend/uGsFix). */
static inline __attribute__((always_inline)) char *date_fragment_source(const char *base, int modeKind)
{
    static const char kUniforms[] = "uniform int uTextured;\nuniform sampler2D uDest;\nuniform int uDate;\nuniform int uGsBlend;\nuniform int uGsZf;\nuniform int uGsFix;\n";
    static const char kTest[] =
        "    if (uDate != 0) {\n"
        "        bool set = texelFetch(uDest, ivec2(gl_FragCoord.xy), 0).a >= (254.5 / 255.0);\n"
        "        if (set != (uDate == 2)) {\n"
        "            discard;\n"
        "        }\n"
        "    }\n"
        "    if (uGsBlend != 0) {\n"
        "        vec4 d = texelFetch(uDest, ivec2(gl_FragCoord.xy), 0);\n";
    static const char kTail[] =
        "        return;\n"
        "    }\n"
        P4GL_GSBLEND_ZF_STMT;
    static const char kOut[] = "out vec4 fragColor;\n";
    const char *u = strstr(base, "uniform int uTextured;\n");
    const char *t = strstr(base, P4GL_GSBLEND_FETCH_TRUNC);
    char *out;
    size_t n;

    if (modeKind == 1 || modeKind == 3) {
        static const char kFullOut[] = "uniform int uGsBlend;\nuniform int uGsFix;\n" P4GL_GSBLEND_FETCH_OUT;
        const char *o = strstr(base, kOut);
        const char *outDecl = modeKind == 3 ? kFullOut : P4GL_GSBLEND_FETCH_OUT;
        const char *stmt = modeKind == 3 ? P4GL_GSBLEND_FULL_FETCH_STMT : P4GL_GSBLEND_FETCH_STMT;

        if (o == NULL || t == NULL || o > t) {
            return NULL;
        }
        n = strlen(base) + strlen(outDecl) + strlen(stmt) + 16u;
        out = malloc(n);
        if (out == NULL) {
            return NULL;
        }
        snprintf(out, n, "%.*s%s%.*s%s", (int)(o - base), base, outDecl, (int)(t - (o + sizeof kOut - 1)), o + sizeof kOut - 1, stmt);
        {
            size_t have = strlen(out);

            snprintf(out + have, n - have, "%s", t + sizeof P4GL_GSBLEND_FETCH_TRUNC - 1);
        }
        return out;
    }
    if (modeKind == 2) {
        static const char kZfUniforms[] = "uniform int uGsZf;\nuniform int uGsFix;\nout vec4 fragColor;\n";
        const char *o = strstr(base, kOut);

        if (o == NULL || t == NULL || o > t) {
            return NULL;
        }
        n = strlen(base) + sizeof kZfUniforms + sizeof P4GL_GSBLEND_ZF_STMT + 16u;
        out = malloc(n);
        if (out == NULL) {
            return NULL;
        }
        snprintf(out, n, "%.*s%s%.*s%s", (int)(o - base), base, kZfUniforms, (int)(t - (o + sizeof kOut - 1)), o + sizeof kOut - 1, P4GL_GSBLEND_ZF_STMT);
        {
            size_t have = strlen(out);

            snprintf(out + have, n - have, "%s", t + sizeof P4GL_GSBLEND_FETCH_TRUNC - 1);
        }
        return out;
    }
    if (u == NULL || t == NULL || u > t) {
        return NULL;
    }
    n = strlen(base) + sizeof kUniforms + sizeof kTest + sizeof P4GL_GSBLEND_MODES_BODY + sizeof kTail + 16u;
    out = malloc(n);
    if (out == NULL) {
        return NULL;
    }
    snprintf(out, n, "%.*s%s%.*s%s%s%s", (int)(u - base), base, kUniforms,
             (int)(t - (u + strlen("uniform int uTextured;\n"))), u + strlen("uniform int uTextured;\n"), kTest, P4GL_GSBLEND_MODES_BODY, kTail);
    {
        size_t have = strlen(out);

        snprintf(out + have, n - have, "%s", t + sizeof P4GL_GSBLEND_FETCH_TRUNC - 1);
    }
    return out;
}

/* Native programs stay unchanged; clipped/cell/exact variants are compiled on demand. */
static int build_variant_program(ImProgram *out, int date, int line, int clip, int cells, int modeKind)
{
    const int needRewrite = date || modeKind != 0;
    const int fetch = (modeKind == 1 || modeKind == 3);
    char *dateSource = needRewrite ? date_fragment_source(cells >= 3 ? kExactFragmentSource : kImFragmentSource, date ? 0 : modeKind) : NULL;
    const int features = cells >= 3 ? 0 : (line ? 1 : 0) | (clip ? 2 : 0) | (cells ? 4 : 0);
    const int exact = cells >= 3 ? 16 | (cells == 3) | (sXTex << 1) | (sXCont << 2) | (sXNoAlpha << 3) | (sXInt << 5) : 0;
    char *vertex, *fragment;
    int ok;

    if (needRewrite && dateSource == NULL) return 0;
    vertex = stage_text(cells >= 3 ? kExactVertexSource : cells ? kCellVertexSource : kImVertexSource, features, 0, exact);
    fragment = stage_text(needRewrite ? dateSource : cells >= 3 ? kExactFragmentSource : kImFragmentSource, features, cells == 2, exact);
    free(dateSource);
    if (fetch) p4gl_gl_fetch_build(1); /* the extension line and P4_FETCH come with this source */
    ok = vertex != NULL && fragment != NULL &&
         link_program(vertex, fragment, cells >= 3 ? "Im2D exact cells" : features == 0 ? "Im2D" : (features & 2) ? "Im2D clipped canvas" : "Im2D AA1 line", out);
    if (fetch) p4gl_gl_fetch_build(0);
    free(vertex);
    free(fragment);
    if (!ok && out->program != 0) {
        p4gl_glDeleteProgram(out->program);
        out->program = 0;
    }
    return ok;
}

/* The clipped-canvas and rect-cell variants are what the UI draws in a widescreen or scaled presentation, and they used to be compiled the first time a draw needed one, in the
 * middle of play (20 to 150 ms on a cold program cache, a driver call each on a binary cache hit, and the uniform lookups behind them). The presentation mode decides which
 * can occur (a non-4:3 aspect: the clipped canvas; a target of other pixels than the native cells: rect cells), so the first draw in a mode builds them together, at boot,
 * where nobody sees a hitch. P4PC_IM2D_PREWARM=0 leaves them lazy. */
static void im2d_prewarm(int pw, int ph, int nw, int nh)
{
    static int sPrewarmOn = -1;
    const int clipPossible = p4gl_aspect_width() != 1.0f;
    const int cellsPossible = pw != nw || ph != nh;
    const int key = clipPossible | (cellsPossible << 1);

    if (key == sPrewarmKey) {
        return;
    }
    sPrewarmKey = key;
    if (sPrewarmOn < 0) {
        sPrewarmOn = p4gl_gl_feature("P4PC_IM2D_PREWARM");
    }
    if (!sPrewarmOn || key == 0 || sFailed) {
        return;
    }
    for (int date = 0; date < 2; date++) {
        for (int cells = 0; cells <= (cellsPossible ? 2 : 0); cells++) {
            for (int clip = 0; clip <= clipPossible; clip++) {
                ImProgram *p = &sProgs[date | (clip << 2) | ((cells != 0) << 3) | ((cells == 2) << 4)];

                if ((clip || cells) && p->program == 0) {
                    build_variant_program(p, date, 0, clip, cells, 0);
                }
            }
        }
        if (clipPossible) {
            ImProgram *p = &sProgs[date | 2 | 4];

            if (p->program == 0) {
                build_variant_program(p, date, 1, 1, 0, 0);
            }
        }
    }
}

/* Builds the Im2D program and its VAO/VBO/EBO on first use. Needs the GL context current. */
static int im2d_init(void)
{
    if (sReady) {
        return 1;
    }
    if (sFailed) {
        return 0;
    }

    /* the four native programs: plain, destination-alpha test, AA1 line, both (sProgs is indexed by date | line << 1) */
    if (!build_variant_program(&sProgs[0], 0, 0, 0, 0, 0) || !build_variant_program(&sProgs[1], 1, 0, 0, 0, 0) || !build_variant_program(&sProgs[2], 0, 1, 0, 0, 0) ||
        !build_variant_program(&sProgs[3], 1, 1, 0, 0, 0)) {
        sFailed = 1;
        return 0;
    }
    select_program(0, 0, 0, 0);

    p4gl_glGenVertexArrays(1, &sVao);
    p4gl_glGenBuffers(1, &sVbo);
    p4gl_glGenBuffers(1, &sEbo);
    p4gl_glBindVertexArray(sVao);
    p4gl_glBindBuffer(GL_ARRAY_BUFFER, sVbo);
    p4gl_glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, sEbo);
    p4gl_glEnableVertexAttribArray(0);
    p4gl_glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, (GLsizei)sizeof(P4Sky2Vertex),
                               (const void *)offsetof(P4Sky2Vertex, x));
    p4gl_glEnableVertexAttribArray(1);
    p4gl_glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, (GLsizei)sizeof(P4Sky2Vertex),
                               (const void *)offsetof(P4Sky2Vertex, r));
    p4gl_glEnableVertexAttribArray(2);
    p4gl_glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, (GLsizei)sizeof(P4Sky2Vertex),
                               (const void *)offsetof(P4Sky2Vertex, u));
    p4gl_glEnableVertexAttribArray(3);
    p4gl_glVertexAttribPointer(3, 1, GL_FLOAT, GL_FALSE, (GLsizei)sizeof(P4Sky2Vertex),
                               (const void *)offsetof(P4Sky2Vertex, recipZ));
    p4gl_glEnableVertexAttribArray(4); /* the texture-coordinate bounds of a continuous HUD quad (the normal words, unused by Im2D) */
    p4gl_glVertexAttribPointer(4, 4, GL_FLOAT, GL_FALSE, (GLsizei)sizeof(P4Sky2Vertex),
                               (const void *)offsetof(P4Sky2Vertex, nx));

    /* Divisors belong to this separate VAO; ordinary triangle draws retain divisor zero. */
    p4gl_glGenVertexArrays(1, &sLineVao);
    p4gl_glBindVertexArray(sLineVao);
    p4gl_glBindBuffer(GL_ARRAY_BUFFER, sVbo);
    for (GLuint attribute = 0; attribute < 8; attribute++) {
        p4gl_glEnableVertexAttribArray(attribute);
        p4gl_glVertexAttribDivisor(attribute, 1);
    }

    sReady = 1;
    return 1;
}

/* Maps an RwPrimitiveType to a GL mode. Returns 0 for types Im2D does not draw here
 * (POINTLIST and NAPRIMTYPE). */
static GLenum im2d_mode(int32_t primType)
{
    switch (primType) {
    case P4GL_PRIM_LINELIST:
        return GL_LINES;
    case P4GL_PRIM_POLYLINE:
        return GL_LINE_STRIP;
    case P4GL_PRIM_TRILIST:
        return GL_TRIANGLES;
    case P4GL_PRIM_TRISTRIP:
        return GL_TRIANGLE_STRIP;
    case P4GL_PRIM_TRIFAN:
        return GL_TRIANGLE_FAN;
    default:
        fprintf(stderr, "p4gl: Im2D primitive type %d not supported\n", (int)primType);
        return 0;
    }
}

/* Vertex count valid for a u16 index buffer: 1..65536. */
static int vertex_count_ok(int32_t numVertices)
{
    return numVertices > 0 && numVertices <= 0x10000;
}

static int index_ok(int32_t index, int32_t numVertices)
{
    return index >= 0 && index < numVertices;
}

/* RwTextureAddressMode (decomp/include/rw/sky2/rwplcore.h:5385-5393) to a GL wrap mode.
 * Unset (native, 0) is wrap, the RenderWare default. The border colour is not set, so border
 * takes GL's default transparent black. A context with no GL_CLAMP_TO_BORDER (OpenGL ES 3.0 without
 * GL_EXT_texture_border_clamp, p4gl_gl_border_native) samples such a texture clamped to the edge and the
 * fragment shader does the border itself: p4gl_texture_border_mode gives it the mode (p4SampleBorder in p4gl_gl.c). */
static GLint address_mode(uint32_t mode)
{
    switch (mode) {
    case 2:
        return GL_MIRRORED_REPEAT;
    case 3:
        return GL_CLAMP_TO_EDGE;
    case 4:
        return GL_CLAMP_TO_BORDER;
    default:
        return GL_REPEAT;
    }
}

/* RwTextureFilterMode (rwplcore.h:5306-5316) to a GL filter. The device keeps one mip level,
 * so the mip modes fall back to linear. Unset is linear, the RenderWare default. */
static GLint filter_mode(uint32_t mode)
{
    return mode == 1 ? GL_NEAREST : GL_LINEAR;
}

/* P4PC_GS_TEX_EXACT=1 (off by default): every bilinear textured draw filters in the fragment shader as the GS does (p4SampleBorder, mode bit 32: the position in 1/16 texel, 4-bit
 * weights, whole 8-bit texels and a flooring shift, in fp32: render_smoke checks it against an integer model, and Neon's gl_tex_opt_bench found 0 of 12.3 million texels different on an
 * RTX 4080 and an Adreno 650), where a GPU's GL_LINEAR weighs with fewer bits and rounds (11.75 percent of the texels differ on the 4080, and each GPU differently). The cost is the four
 * texture taps (textureGather, one per channel, on ES 3.1 and GL 4.0 contexts; else four texelFetch): Neon measured +3.6 to +4.7 percent on an Adreno 650's battle scene, +3.5 to +7 percent
 * on an RTX 4080. */
static int tex_exact_on(void)
{
    return p4gl_gl_tex_exact();
}

static int sBorderMode;
static int sBorderAddressing; /* the bound texture reads transparent black outside its image (hardware or emulated border addressing) */

/* Wrap code of a RwTextureAddressMode for p4SampleBorder: 0 repeat, 1 mirror, 2 clamp to edge, 3 border. */
static int border_code(uint32_t mode)
{
    return mode == 2u ? 1 : mode == 3u ? 2 : mode == 4u ? 3 : 0;
}

/* The p4SampleBorder mode (the shader's uBorder) of the texture the last p4gl_texture_bind bound, 0 when the hardware samples it. */
int p4gl_texture_border_mode(void)
{
    return sBorderMode;
}

int p4gl_texture_samples_border(void)
{
    return sBorderAddressing;
}

static int sMovieFilterDraw; /* the movie draw in hand samples with a linear filter whatever the game's state (video.movie_filter smooth | cubic, and the backdrop of movie_fit = fill) */

/* The game draws the movie with a NEAREST filter state (decomp k_fldrc_inferred_00468d10.c: RenderState 9 = 1). video.movie_filter = smooth | cubic samples the picture with the
 * hardware's bilinear filter at the output pixel instead (cubic builds its nine taps from it); pixel keeps the game's own state. */
static int movie_filter_linear(const P4RwRaster *raster)
{
    return sMovieFilterDraw && p4gl_raster_movie_size(raster, NULL, NULL);
}

/* Atomics take the sampler from RwTexture.filterAddressing, not the immediate-mode
 * render states left by a previous sprite. Both paths share the GL/border setup. */
int p4gl_texture_bind_sampler(uint32_t rasterValue, uint32_t sampler)
{
    uint32_t addressU = (sampler >> 8) & 15u;
    uint32_t addressV = (sampler >> 12) & 15u;
    uint32_t filter = sampler & 255u;
    GLuint texture;

    texture = p4gl_raster_texture((const P4RwRaster *)P4_G2H(rasterValue));
    if (texture == 0) {
        return 0;
    }


    /* A camera-texture raster (the shadow map the floor quad samples) is clamped: its surroundings are not the picture. */
    if ((((const P4RwRaster *)P4_G2H(rasterValue))->cType & 0x0Fu) == 5u) {
        addressU = 3u;
        addressV = 3u;
    }

    /* A GS CLAMP_1 the game wrote itself (mdlEffect) replaces the render-state addressing. GS modes
     * 1 (clamp) and 2 (region clamp) are RenderWare clamp (3); 0 and 3 repeat (1). */
    {
        uint32_t wms;
        uint32_t wmt;

        if (p4gl_gs_clamp_get(&wms, &wmt)) {
            addressU = (wms == 1u || wms == 2u) ? 3u : 1u;
            addressV = (wmt == 1u || wmt == 2u) ? 3u : 1u;
        }
    }

    /* A movie frame raster is exactly its picture (p4gl_raster_movie_size): whatever the game's addressing, the picture's own edge texel is what lies beyond it (the quad's coordinates
     * reach one texel past the picture, the filter's taps reach further), never the opposite edge or a border. */
    if (p4gl_raster_movie_size((const P4RwRaster *)P4_G2H(rasterValue), NULL, NULL)) {
        addressU = 3u;
        addressV = 3u;
    }

    if (movie_filter_linear((const P4RwRaster *)P4_G2H(rasterValue))) filter = 2u;
    sBorderMode = 0;
    sBorderAddressing = addressU == 4u || addressV == 4u;
    p4gl_glBindTexture(GL_TEXTURE_2D, texture);
    {
        const int exact = tex_exact_on() && filter_mode(filter) == GL_LINEAR;
        const int emulate = (addressU == 4u || addressV == 4u) && !p4gl_gl_border_native();
        const int gather = exact && !emulate && p4gl_gl_tex_gather(); /* the sampler's own wrap serves the four textureGather taps */

        if (gather) {
            sBorderMode = 16 | 32 | 64;
            p4gl_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, address_mode(addressU));
            p4gl_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, address_mode(addressV));
        } else if (emulate || exact) {
            static int told;

            if (!told && (addressU == 4u || addressV == 4u)) {
                fprintf(stderr, "p4gl: texture border addressing, emulated in the shader\n");
                told = 1;
            }
            sBorderMode = border_code(addressU) | (border_code(addressV) << 2) |
                          (filter_mode(filter) == GL_LINEAR ? 16 : 0) | (exact ? 32 : 0);
            p4gl_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            p4gl_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        } else {
            p4gl_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, address_mode(addressU));
            p4gl_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, address_mode(addressV));
        }
    }
    p4gl_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter_mode(filter));
    p4gl_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter_mode(filter));
    return 1;
}

/* Immediate-mode draws retain the game's address and filter render states. */
int p4gl_texture_bind(uint32_t rasterValue)
{
    uint32_t u = p4gl_render_state(P4GL_RS_TEXTUREADDRESSU);
    uint32_t v = p4gl_render_state(P4GL_RS_TEXTUREADDRESSV);

    if (u == 0) {
        u = p4gl_render_state(P4GL_RS_TEXTUREADDRESS);
    }
    if (v == 0) {
        v = p4gl_render_state(P4GL_RS_TEXTUREADDRESS);
    }
    return p4gl_texture_bind_sampler(rasterValue,
                                    p4gl_render_state(P4GL_RS_TEXTUREFILTER) | (u << 8) | (v << 12));
}


/* Binds the raster that TEXTURERASTER names, with its addressing and filter. A zero raster
 * draws untextured. Returns 0 when the named raster has no GL texture yet. */
static int im2d_prepare_texture(ImTextureState *out)
{
    uint32_t rasterValue = p4gl_render_state(P4GL_RS_TEXTURERASTER);
    *out = (ImTextureState){0};
    if (rasterValue == 0) return 1;
    if (!p4gl_texture_bind(rasterValue)) {
        fprintf(stderr, "p4gl: Im2D textured draw of a raster with no GL texture\n");
        return 0;
    }
    {
        const P4RwRaster *raster = (const P4RwRaster *)P4_G2H(rasterValue);
        const int frame = p4gl_raster_is_frame(raster);
        const int camera = (raster->cType & 15u) == 5u;
        out->uvScaleX = out->uvScaleY = 1.0f;
        {
            int32_t movieW = 0, movieH = 0;

            if (!frame && p4gl_raster_movie_size(raster, &movieW, &movieH)) {
                /* the game's coordinates are in texels of the GS's power-of-two texture (1024x512 for a 640x448 picture): the GL texture is the picture itself */
                int32_t potW = 1, potH = 1;

                while (potW < movieW) potW <<= 1;
                while (potH < movieH) potH <<= 1;
                out->uvScaleX = (GLfloat)potW / (GLfloat)movieW;
                out->uvScaleY = (GLfloat)potH / (GLfloat)movieH;
            }
        }
        if (frame) {
            /* The game sees the retail sky raster size (1024x512: p4gl_frame_rasters_open) and every read of it, a constant of the game or a quotient of the raster's
             * width, makes coordinates relative to that size; the texture is the 640x448 frame (no padding), so the shader scales them. */
            out->virtualWidth = (GLfloat)P4GL_FRAME_WIDTH;
            out->virtualHeight = (GLfloat)P4GL_FRAME_HEIGHT;
            out->uvScaleX = (GLfloat)raster->width / (GLfloat)P4GL_FRAME_WIDTH;
            out->uvScaleY = (GLfloat)raster->height / (GLfloat)P4GL_FRAME_HEIGHT;
        } else {
            out->virtualWidth = camera ? (GLfloat)raster->width : 0;
            out->virtualHeight = camera ? (GLfloat)raster->height : 0;
        }
        out->continuous = frame || camera;
        out->textured = frame && p4gl_sky_alpha_uses_source() ? 2 : 1;
        out->nearest = !(frame || camera) && p4gl_render_state(P4GL_RS_TEXTUREFILTER) == 1u && !movie_filter_linear(raster);
        out->border = p4gl_texture_border_mode();
    }
    return 1;
}

/* Virtual coordinates never follow the window or physical render resolution. */
static int sTargetOverrideW;
static int sTargetOverrideH;
static int sTargetPixelW;
static int sTargetPixelH;

void p4gl_target_override(int width, int height, int pixelWidth, int pixelHeight)
{
    p4gl_im2d_flush();
    sTargetOverrideW = width;
    sTargetOverrideH = height;
    sTargetPixelW = pixelWidth;
    sTargetPixelH = pixelHeight;
}

int p4gl_target_pixel_size(int *width, int *height)
{
    uint32_t pw = 0, ph = 0;

    if (sTargetOverrideW > 0 && sTargetOverrideH > 0) {
        *width = sTargetPixelW;
        *height = sTargetPixelH;
        return *width > 0 && *height > 0;
    }
    p4gl_readback_pixel_size(&pw, &ph);
    if (pw > 0 && ph > 0) {
        *width = (int)pw;
        *height = (int)ph;
        return 1;
    }
    SDL_Window *window = p4pc_pad_sdl_window();
    if (window == NULL && p4_battle_sim_renderless) {
        /* The sink's coordinate extent is virtual; pixel readback is forbidden. */
        *width = 640;
        *height = 448;
        return 1;
    }
    return window != NULL && SDL_GetWindowSizeInPixels(window, width, height) && *width > 0 && *height > 0;
}

int p4gl_target_size(int *width, int *height)
{
    if (sTargetOverrideW > 0 && sTargetOverrideH > 0) {
        *width = sTargetOverrideW;
        *height = sTargetOverrideH;
        return 1;
    }
    uint32_t w = 0, h = 0;
    p4gl_readback_virtual_size(&w, &h);
    if (w == 0 && p4pc_pad_sdl_window() == NULL && !p4_battle_sim_renderless) return 0;
    *width = w ? (int)w : 640;
    *height = h ? (int)h : 448;
    return 1;
}

/* Draw scopes are attached to ordering-table producers, not guessed from a
 * texture's contents or the current game sequence. In particular world-space
 * billboards and the field's multi-strip filters already use the camera's
 * widened view matrix and must not receive the centred UI transform again. */
static int sLayout = P4GL_LAYOUT_CENTER;
enum { MODEL_FIT_GENERIC = 1, MODEL_FIT_BATTLE = 2 };
static int sModelFit;
static int sMovieFit = -1;
typedef struct P4LayoutScope {
    int layout, modelFit;
    uint32_t key; /* the enclosing scope's ordering-table queue / node callback, for P4PC_LAYOUT_LOG */
    P4LayoutGroup group; /* the enclosing scope's drawing group (p4gl_layout_group.h) */
} P4LayoutScope;
static P4LayoutScope sLayouts[64];
static unsigned sLayoutDepth;
static uint32_t sLayoutKey; /* retail address of the queue or node callback of the innermost scope (0: none) */
static unsigned sLayoutCommand;
static P4LayoutGroup sGroup; /* the drawing group of the innermost scope: assigned at submission by queue/node begin, inherited by every nested scope */

float p4gl_layout_model_scale(void)
{
    static float previousRatio = 1.0f, fit = 1.0f;
    if (!sModelFit) return 1.0f;
    const float ratio = p4gl_aspect_width();
    if (ratio != previousRatio) {
        fit = ratio > 1.0f ? 1.0f / ratio : 1.0f;
        previousRatio = ratio;
    }
    return fit;
}

/* Panels/dividers cover uniformly, but their portrait masks and image sampling
 * are separate: widening a mask must not enlarge the face painted inside it. */
int p4gl_layout_model_material(const void *material)
{
    extern uint32_t mdlGetFrameNameUserData(void *);
    if (!sModelFit || material == NULL || p4gl_aspect_width() <= 1.0f)
        return P4GL_MODEL_FIT;
    const uint32_t nameAddress = mdlGetFrameNameUserData((void *)material);
    if (nameAddress == 0) return P4GL_MODEL_FIT;
    const char *name = (const char *)P4_G2H(nameAddress);
    /* These common node names belong to battle cut-ins only. Generic circular
     * communication panels must not inherit a full-width background policy. */
    if (sModelFit == MODEL_FIT_BATTLE &&
        (func_004426e8(name, "bord") == 0 || func_004426e8(name, "back") == 0 ||
         func_004426e8(name, "flash") == 0 || func_004426e8(name, "kasan01") == 0 ||
         func_004426e8(name, "kasan02") == 0))
        return P4GL_MODEL_FILL_X;
    if (func_00442c30(name, "haikei_", 7) == 0 ||
        func_004426e8(name, "koma_moyou") == 0 || func_004426e8(name, "siro_line") == 0 ||
        (func_00442c30(name, "koma_flash_", 11) == 0 &&
         name[11] >= 'a' && name[11] <= 'd' && name[12] == '\0'))
        return P4GL_MODEL_COVER;
    const char *part = NULL;
    int first = P4GL_MODEL_PORTRAIT_A;
    if (func_00442c30(name, "koma_", 5) == 0) part = name + 5;
    else if (func_00442c30(name, "megane_kiran_", 13) == 0) {
        part = name + 13;
        first = P4GL_MODEL_GLINT_A;
    }
    if (part != NULL && part[0] >= 'a' && part[0] <= 'd' && part[1] == '\0')
        return first + part[0] - 'a';
    return P4GL_MODEL_FIT;
}

/* i386 callback words can contain a compiled host address; x64 keeps retail
 * code addresses in guest memory. Resolve each i386 producer once, then keep
 * the hot ordering-table path allocation-free. Unknown port callbacks inherit
 * their enclosing layout. This is a cache, so saturation can safely replace
 * an entry rather than imposing a limit on the game's callback count. */
static uint32_t layout_callback_id(uint32_t callback)
{
    if (callback == 0 || (callback >= 0x00100000u && callback < 0x02000000u)) return callback;
#ifndef P4_GUEST64
    static struct { uint32_t host, retail; } cache[1024];
    const unsigned first = ((callback >> 4) * 2654435761u) >> 22;
    unsigned slot = first;
    uint32_t retail = 0;

    for (unsigned n = 0; n < 1024; n++, slot = (slot + 1u) & 1023u) {
        if (cache[slot].host == callback) return cache[slot].retail;
        if (cache[slot].host == 0) break;
    }
    for (size_t i = 0; i < p4pc_native_count; i++) {
        if ((uintptr_t)p4pc_native_table[i].fn == (uintptr_t)callback) {
            retail = p4pc_native_table[i].addr;
            break;
        }
    }
    if (cache[slot].host != 0) slot = first;
    cache[slot].host = callback;
    cache[slot].retail = retail;
    return retail;
#else
    return P4_FN_H2G(P4_FN_G2H(callback));
#endif
}

/* Render-only hidden HUD scopes (mod HUD groups, src/platform/mods/
 * game_services.c): every draw inside a hidden ordering-table bucket or node
 * is dropped by p4gl_gl_suppress_draw while the node itself still runs, so
 * the game's glyph/sprite lists are consumed and released as usual. Every
 * layout begin opens one scope and p4gl_layout_end closes it, with or
 * without widescreen; queue and node begins say whether theirs is hidden. */
static const uint32_t *sHudQueues;
static const uint32_t (*sHudCallbacks)[2];
static unsigned sHudQueueCount, sHudCallbackCount, sHudDepth, sHudOverflow;
static uint8_t sHudStack[64];
static int sHudPending;

/* The caller keeps both arrays alive until the next call. */
void p4gl_hud_hidden_set(const uint32_t *queues, unsigned queueCount, const uint32_t (*callbacks)[2],
                         unsigned callbackCount)
{
    sHudQueues = queues;
    sHudQueueCount = queueCount;
    sHudCallbacks = callbacks;
    sHudCallbackCount = callbackCount;
}

static int hud_active(void) { return sHudQueueCount || sHudCallbackCount || sHudDepth || sHudOverflow; }

static int hud_queue_hidden(uint32_t queue)
{
    for (unsigned i = 0; i < sHudQueueCount; i++)
        if (sHudQueues[i] == queue) return 1;
    return 0;
}

static int hud_callback_hidden(uint32_t callback)
{
    for (unsigned i = 0; i < sHudCallbackCount; i++)
        if (callback >= sHudCallbacks[i][0] && callback <= sHudCallbacks[i][1]) return 1;
    return 0;
}

static void hud_push(int hidden)
{
    /* Scopes nested deeper than the stack keep their parent's state. */
    if (sHudDepth == sizeof sHudStack) {
        ++sHudOverflow;
        return;
    }
    const int state = (sHudDepth && sHudStack[sHudDepth - 1]) || hidden;
    sHudStack[sHudDepth++] = (uint8_t)state;
    p4gl_gl_suppress_draw(state);
}

static void hud_pop(void)
{
    if (sHudOverflow) {
        --sHudOverflow;
        return;
    }
    if (sHudDepth == 0) return;
    --sHudDepth;
    p4gl_gl_suppress_draw(sHudDepth ? sHudStack[sHudDepth - 1] : 0);
}

/* video.hud_filter acts on the interface only. The ordering-table queues below the field banner (retail layers 0 to 0x49: 0x00794000 .. 0x00794c2f, the fog and noise strips,
 * the colour-filter cells, the hit flashes and glows) are scene effects drawn through Im2D, not interface: with smooth or sharp their quads showed the tile edges of their
 * textures (the rectangles in the glow of a hit, public issue 38) because the filter draws them continuously with the bilinear sampler at the output pixel. The scope is tracked at
 * every aspect (the filter works at 4:3 too), as a stack that every layout begin pushes and layout_end pops. */
#define SCENE_QUEUE_FIRST 0x00794000u
#define SCENE_QUEUE_END 0x00794c30u
static uint8_t sSceneStack[64];
static unsigned sSceneDepth;
/* The scope the draw in hand is in, as flags (the ordering-table queue's number decides; queue-level draws: the key is the queue). SCENE_DRAW: a queue of the scene (retail layers 0 to
 * 0x49); BANNER_DRAW: a queue of the field banner and the dungeon minimap (retail layers 0x4a to 0x53), tracked at every aspect because the alpha test of an alpha-0 clip quad depends on it
 * (im2d_draw: ateOff). */
#define SCENE_DRAW 1
#define BANNER_DRAW 2
#define BANNER_QUEUE_FIRST 0x00794c30u
#define BANNER_QUEUE_END 0x00794e40u
static int sSceneDraw;

static int scene_queue_flags(uint32_t queue)
{
    return (queue >= SCENE_QUEUE_FIRST && queue < SCENE_QUEUE_END ? SCENE_DRAW : 0) |
           (queue >= BANNER_QUEUE_FIRST && queue < BANNER_QUEUE_END ? BANNER_DRAW : 0);
}

static void scene_push(void)
{
    if (sSceneDepth < sizeof sSceneStack) sSceneStack[sSceneDepth] = (uint8_t)sSceneDraw;
    sSceneDepth++;
}

static void scene_pop(void)
{
    if (sSceneDepth == 0) return;
    sSceneDepth--;
    if (sSceneDepth < sizeof sSceneStack) sSceneDraw = sSceneStack[sSceneDepth];
}

/* ---- Drawing groups (p4gl_layout_group.h) -------------------------------------------------------------------------------------------------------------
 * The group of a scope is assigned where the producer submits it: queue begin (the queue's own draws), node begin (a retail callback and its argument),
 * p4gl_group_begin (a producer that names its own component). A scope no row names inherits the group of the scope around it, so the text, icons, shadows,
 * masks and clips a named producer draws are its members. Only the widescreen path tracks groups (a 4:3 picture has one transform for everything). */
static uint32_t layout_parent_key(void);

/* How far a fill group's outer boundary is carried past the canvas map's edge at this aspect, in the target's -1..1 width: the sub-cell geometry offset that covers the first native
 * column (solidOffset in im2d_canvas for a piece that reaches an edge by its own vertices), as an expansion: the group's left boundary goes that far left and its right boundary that
 * far right, so the group covers the target whole and its pieces keep sharing their vertices. Never negative: a picture a hair wider than 4:3 is not shrunk. */
static float group_edge_extend(void)
{
    static uint32_t previousWidth;
    static float extend;
    const uint32_t nativeWidth = p4gl_aspect_native_width();

    if (nativeWidth != previousWidth) {
        previousWidth = nativeWidth;
        extend = 1.0f / 640.0f - 1.0f / (float)nativeWidth;
        if (extend < 0.0f) extend = 0.0f;
    }
    return extend;
}

/* The phase of a row's group, read once from the game's own state at the scope's start (0 when the row has no reader or the argument is no guest address),
 * and the component/class the state refines (the fade's mode decides which fade it is). */
static uint32_t group_phase_read(const P4GroupRow *row, uint32_t argument, P4LayoutGroup *group)
{
    if (row->phase == P4G_PH_NONE || argument < 0x00100000u || argument > 0xfffffe00u) return 0;
    {
        const uint8_t *work = (const uint8_t *)P4_G2H(argument);

        if (row->phase == P4G_PH_FADE) {
            int32_t fade[4]; /* CalendarFade: state, mode, duration, counter (decomp/include/calendar_fade_internal.h) */

            memcpy(fade, work, sizeof fade);
            group->component = fade[1] == 3 ? P4G_COMP_FADE_RADIAL : fade[1] == 2 ? P4G_COMP_FADE_WIPE : P4G_COMP_FADE_FLAT;
            group->klass = fade[1] == 3 ? P4G_MESH : P4G_RIGID;
            return ((uint32_t)(fade[1] & 0xff) << 24) | ((uint32_t)(fade[0] & 0xff) << 16) | (uint32_t)(fade[3] & 0xffff);
        }
        if (row->phase == P4G_PH_ANALYSIS) {
            uint16_t panel[3]; /* BtlAnalyzePanel: flags, state, frame (decomp/src/Battle/btlPanelAnalyze.c) */

            memcpy(panel, work, sizeof panel);
            return ((uint32_t)panel[0] << 16) | panel[2];
        }
    }
    return 0;
}

static void group_queue_enter(uint32_t queue)
{
    const P4GroupRow *row = p4g_queue_row_find(queue);

    if (sGroup.screen != P4G_SCREEN_NONE) return; /* inside a named producer: the queue's draws are its members */
    sGroup = (P4LayoutGroup){0};
    sGroup.queue = queue;
    if (row != NULL) {
        sGroup.screen = row->screen;
        sGroup.component = row->component;
        sGroup.klass = row->klass;
        p4g_layout_resolve(&sGroup, group_edge_extend(), p4gl_aspect_width());
    }
}

static void group_node_enter(uint32_t callback, uint32_t argument)
{
    const P4GroupRow *row = p4g_row_find(callback);

    if (callback == 0) return; /* a primitive node: one more draw of the group of the scope around it */
    if (row == NULL) {
        if (sGroup.screen != P4G_SCREEN_NONE) return; /* inherited */
        sGroup = (P4LayoutGroup){0};
        sGroup.queue = layout_parent_key();
        sGroup.callback = callback;
        sGroup.instance = argument;
        return;
    }
    sGroup = (P4LayoutGroup){0};
    sGroup.screen = row->screen;
    sGroup.component = row->component;
    sGroup.klass = row->klass;
    sGroup.queue = layout_parent_key();
    sGroup.callback = callback;
    sGroup.instance = argument;
    sGroup.phase = group_phase_read(row, argument, &sGroup);
    p4g_layout_resolve(&sGroup, group_edge_extend(), p4gl_aspect_width());
}

void p4gl_layout_begin(uint32_t callback, unsigned command)
{
    scene_push();
    if (hud_active()) hud_push(sHudPending);
    sHudPending = 0;
    if (p4gl_aspect_width() == 1.0f) return;
    callback = layout_callback_id(callback);
    if (sLayoutDepth == sizeof sLayouts / sizeof sLayouts[0]) {
        fprintf(stderr, "p4gl: widescreen draw nesting exceeds ordering-table stack\n");
        abort();
    }
    sLayouts[sLayoutDepth++] = (P4LayoutScope){sLayout, sModelFit, sLayoutKey, sGroup};
    if (callback != 0) {
        sLayoutKey = callback;
        sLayoutCommand = command;
    }
    if ((command >= 21 && command <= 27) ||
        (callback >= 0x00480000u && callback < 0x00500000u) ||
        callback == 0x001221a0u || /* shared flat/wipe/radial full-screen fade */
        callback == 0x00160680u || callback == 0x001607e0u) {
        sLayout = P4GL_LAYOUT_FILL;
    } else if (callback == 0x002167f0u) {
        sLayout = P4GL_LAYOUT_PARTY; /* battle party portraits: hung from the right edge at Persona 4 Golden's size and spacing */
    } else if (callback == 0x00122a40u || callback == 0x00363540u || callback == 0x002aa450u) {
        sLayout = P4GL_LAYOUT_RIGHT; /* date/weather and loading corner */
    } else if (callback >= 0x0020b1a0u && callback <= 0x0020b5b0u) {
        sLayout = P4GL_LAYOUT_LEFT; /* command wheel and its list/grid */
    }
}

void p4gl_layout_push(int layout)
{
    p4gl_layout_begin(0, 0);
    if (p4gl_aspect_width() != 1.0f) {
        sLayout = layout;
        sModelFit = 0;
    }
}

/* A producer that knows its own component names it: everything drawn until the balancing p4gl_layout_end is a member of group (screen, component, instance), whose
 * promise (P4G_RIGID, P4G_MESH or P4G_FREE) the audit holds it to. Nothing about the draws changes. */
void p4gl_group_begin(int screen, int component, int klass, uint32_t instance, uint32_t phase)
{
    p4gl_layout_begin(0, 0);
    if (p4gl_aspect_width() == 1.0f) return;
    sGroup = (P4LayoutGroup){0};
    sGroup.screen = (uint16_t)screen;
    sGroup.component = (uint16_t)component;
    sGroup.klass = (uint8_t)klass;
    sGroup.queue = layout_parent_key();
    sGroup.callback = 0;
    sGroup.instance = instance;
    sGroup.phase = phase;
    p4g_layout_resolve(&sGroup, group_edge_extend(), p4gl_aspect_width());
}

/* How far from its resting place a group that slides in is (P4G_PHASE_ONE: at the start of the game's own tween, 0: at rest), read from animation records the game keeps for it: `count` records of
 * 0x30 bytes from `first` (start[2], target[2], current[2] in floats, the Result page's BtlResultAnimRecord), summed over x, the axis the pieces slide along. A tween that has not moved (start == target) is at rest. */
uint32_t p4gl_anim_remaining(const void *records, unsigned first, unsigned count)
{
    const float *rec = (const float *)((const uint8_t *)records + (size_t)first * 0x30u);
    float start = 0.0f, target = 0.0f, current = 0.0f, left;

    if (records == NULL) return 0;
    for (unsigned i = 0; i < count; i++, rec += 12) {
        start += rec[0];
        target += rec[2];
        current += rec[4];
    }
    if (start == target) return 0;
    left = (current - target) / (start - target);
    left = left < 0.0f ? 0.0f : left > 1.0f ? 1.0f : left;
    return (uint32_t)(left * (float)P4G_PHASE_ONE);
}

/* How far the Persona stat screen's art slide-in tween (ShdPersonaModelWork start/target/current.x, set by shdPersonaDrawSineQuad) still has to go: P4G_PHASE_ONE at the
 * start, 0 at rest. Read once per flip and cached, so every scope of the group in that flip (the art strips, the glow silhouette and the gauge bar are three scopes) gets the
 * same phase and so the same transform. The work block is the callback's own argument as a guest pointer (P4_H2G(work)); the layout of its two blocks is the decomp's:
 * PersonaRenderWork::model at 0x4F8, SdkTask::work at 0x38, ShdPersonaModelWork start/current/target.x at 0x20/0x28/0x30. */
uint32_t p4gl_persona_art_phase(uint32_t personaWork)
{
    extern uint32_t p4pc_flip_count(void);
    static uint32_t flip, phase;
    const uint32_t now = p4pc_flip_count();

    if (now != flip) {
        flip = now;
        phase = 0;
        if (personaWork >= 0x00100000u && personaWork < 0x04000000u) {
            uint32_t task = 0, model = 0;

            memcpy(&task, (const uint8_t *)P4_G2H(personaWork) + 0x4F8u, sizeof task);
            if (task >= 0x00100000u && task < 0x04000000u) {
                memcpy(&model, (const uint8_t *)P4_G2H(task) + 0x38u, sizeof model);
                if (model >= 0x00100000u && model < 0x04000000u) {
                    const uint8_t *m = (const uint8_t *)P4_G2H(model);
                    float start = 0.0f, current = 0.0f, target = 0.0f;

                    memcpy(&start, m + 0x20u, sizeof start);
                    memcpy(&current, m + 0x28u, sizeof current);
                    memcpy(&target, m + 0x30u, sizeof target);
                    if (start != target) {
                        float left = (current - target) / (start - target);

                        left = left < 0.0f ? 0.0f : left > 1.0f ? 1.0f : left;
                        phase = (uint32_t)(left * (float)P4G_PHASE_ONE);
                    }
                }
            }
        }
    }
    return phase;
}

/* Retail layers 0x4a..0x53 are the field banner and minimap. The map's
 * opening state callback supplies its mode before the tile/symbol layers:
 * compact map is edge-anchored; expanded map remains a centred layout. */
static int sCompactMap;

static float sModelShift;

void p4gl_layout_model_shift_begin(int screen, int component)
{
    sModelShift = p4g_layout_anchor_ndc_shift((unsigned)screen, (unsigned)component, p4gl_aspect_width());
}

void p4gl_layout_model_shift_end(void) { sModelShift = 0.0f; }

float p4gl_layout_model_shift(void) { return sModelShift; }

/* A screen-model scope (cut-in) was drawn since the last call: returns it and clears it. The widescreen void fill leaves such a frame's margins alone. */
static int sModelScopeSeen;

int p4gl_layout_model_scope_take(void)
{
    const int seen = sModelScopeSeen;

    sModelScopeSeen = 0;
    return seen;
}

void p4gl_layout_queue_begin(uint32_t queue)
{
    if (p4gl_aspect_width() == 1.0f && !hud_active()) {
        scene_push(); /* the scope still counts: layout_end pops it */
        sSceneDraw = scene_queue_flags(queue);
        return;
    }
    sHudPending = hud_active() && hud_queue_hidden(queue);
    p4gl_layout_begin(0, 0);
    sSceneDraw = scene_queue_flags(queue);
    if (p4gl_aspect_width() == 1.0f) return;
    sLayoutKey = queue;
    sLayoutCommand = 0;
    group_queue_enter(queue);
    if (queue == 0x00794c30u) sCompactMap = 0;
    if (queue == 0x00794930u || queue == 0x007943c0u || queue == 0x00794960u)
        sLayout = P4GL_LAYOUT_FILL; /* all fog/noise strips and colour-filter grid cells */
    else if (queue == 0x00794c60u ||
             (sCompactMap && queue >= 0x00794c90u && queue <= 0x00794e10u))
        sLayout = P4GL_LAYOUT_LEFT;
    if (queue == 0x00795050u ||
        (queue >= 0x00796520u && queue <= 0x00796640u && (queue - 0x00796520u) % 0x30u == 0)) {
        /* All-out/skill and generic cut-in tables are authored screen models,
         * not world geometry. Foreground art keeps its original proportions;
         * material-level background geometry fills the wider canvas. */
        sModelFit = queue == 0x00795050u ? MODEL_FIT_BATTLE : MODEL_FIT_GENERIC;
        sModelScopeSeen = 1;
        p4gl_atomic_model_scope_begin();
    }
}

/* The callback data of the battle party portraits' node (queue 002167f0: the encounter entry at 0x80c of the portrait task's sprite state), kept for the draws it issues. */
static uint32_t sPartyEntry;

void p4gl_layout_node_begin(const void *node)
{
    const uint8_t *packet = (const uint8_t *)node;
    uint32_t callback, argument;
    uint16_t command;
    if (p4gl_aspect_width() == 1.0f && !hud_active()) {
        scene_push(); /* a node inside a scene queue stays in it */
        return;
    }
    memcpy(&callback, packet + 8, sizeof callback);
    memcpy(&argument, packet + 16, sizeof argument);
    memcpy(&command, packet + 24, sizeof command);
    callback = layout_callback_id(callback);
    sHudPending = hud_active() && hud_callback_hidden(callback);
    p4gl_layout_begin(callback, command);
    if (p4gl_aspect_width() == 1.0f) return;
    group_node_enter(callback, argument);
    if (callback == 0x002167f0u) sPartyEntry = argument;
    if (callback == 0x002add10u && argument != 0)
        sCompactMap = ((const uint8_t *)P4_G2H(argument))[0xb8] == 0;
}

void p4gl_layout_end(void)
{
    scene_pop();
    hud_pop();
    if (p4gl_aspect_width() == 1.0f) return;
    if (sLayoutDepth == 0) {
        fprintf(stderr, "p4gl: unbalanced widescreen ordering-table draw\n");
        abort();
    }
    const P4LayoutScope *scope = &sLayouts[--sLayoutDepth];
    sLayout = scope->layout;
    sModelFit = scope->modelFit;
    sLayoutKey = scope->key;
    sGroup = scope->group;
}

/* Every photograph/brightness pass, including the depth-10 transition copy,
 * uses the same uniform cover; title logo, silhouettes and text are untouched. */
void p4gl_title_photo_draw(float depth, uint32_t color, uint8_t alpha, int32_t entry,
                          int32_t offset, void *pack, int32_t states)
{
    extern int32_t shdSpriteDrawNow(float, float, float, int32_t, uint8_t,
                                  int32_t, int32_t, void *, int32_t);
    p4gl_layout_push(P4GL_LAYOUT_ZOOM);
    shdSpriteDrawNow(-1.0f, -1.0f, depth, (int32_t)color, alpha, entry, offset, pack, states);
    p4gl_layout_end();
}

/* Producers that draw a full-screen effect and ordinary 4:3 interface from one ordering-table callback cannot be told
 * apart by their scope, so the widescreen mode looks at each draw. Every row was found with P4PC_LAYOUT_LOG on the screen
 * a player reported (docs/platform/video_presentation.md "Widescreen layouts"). A row only applies where the scope's own
 * layout is the unclipped default, never over an explicit queue/callback policy. */
enum { RULE_ANY, RULE_NOISE_TILE, RULE_TOP_LEFT_SPRITE, RULE_BIG, RULE_BUST, RULE_TV_SET, RULE_BUST_SPRITE, RULE_PAGE_BACKDROP, RULE_EDGE_ART, RULE_TOWN_MAP, RULE_TITLE_PHOTO, RULE_CHOICE_PANEL, RULE_CHOICE_TEXT, RULE_BOX, RULE_BOX_TEXT, RULE_PROMPT };
#define OVER_CENTER 1u
#define OVER_LEFT 2u
static const struct { uint32_t first, last; int kind; int layout; unsigned over; } kElementRules[] = {
    /* The tunnel of the TV entry (callback 00268230) is a group of the layout table (p4gl_layout_table.h: shuffle/cutin, shuffle/band, shuffle/backdrop; tv_tunnel). */
    /* The memory-card screen (callback 002a6650, mcDrawDispatch) is a group of the layout table (card/fill FILL for the screen-wide stencil clears and bands; card/- centred unclipped for the rest;
     * public issue 44 / #12: the clears span the wide target so the circles' stencil never shows in the margins, and the circles and DATA list are unclipped). */
    /* The weather-forecast window: its 6x5 grid of 126-pixel noise tiles (a 128x128 texture) covers the picture... */
    {0x00283490u, 0x00283490u, RULE_NOISE_TILE, P4GL_LAYOUT_FILL, OVER_CENTER},
    /* ...and its large ring sprite hangs from the top-left corner of the screen. */
    {0x00283490u, 0x00283490u, RULE_TOP_LEFT_SPRITE, P4GL_LAYOUT_LEFT, OVER_CENTER},
    /* The date-change calendar (and its weekday row): days slide in from, and run past, the screen edges; the extra width shows
     * the next days instead of cutting them at the 4:3 canvas. */
    {0x00263cb0u, 0x00263cb0u, RULE_ANY, P4GL_LAYOUT_OPEN, OVER_CENTER},
    {0x00266690u, 0x00266690u, RULE_ANY, P4GL_LAYOUT_OPEN, OVER_CENTER},
    /* Conversation busts (queue 0x00796460) are cut by the screen's own edge in the 4:3 game: they hang from the right (or left)
     * edge of the screen, so the cut stays at the edge instead of in the middle of the picture. */
    {0x00796460u, 0x00796460u, RULE_BUST, P4GL_LAYOUT_RIGHT, OVER_CENTER},
    /* The Velvet Room's Fusion Forecast draws Margaret's standing bust (a tall sprite, x 413 to 667 of 0..640) from the sprite callback 0025ec10 that also
     * draws the room's frame, banner and gears (all narrower or shorter): it is cut by the right edge of the screen in the same way. */
    {0x0025ec10u, 0x0025ec10u, RULE_CHOICE_TEXT, P4GL_LAYOUT_LEFT, OVER_CENTER},
    /* The conversation window's button prompt (the 28-pixel ring at x 592..620, the same sprite callback) moves with the window's right part: Persona 4 Golden puts it at 93 % of the 16:9 picture. */
    {0x0025ec10u, 0x0025ec10u, RULE_PROMPT, P4GL_LAYOUT_PROMPT, OVER_CENTER},
    {0x0025ec10u, 0x0025ec10u, RULE_BUST_SPRITE, P4GL_LAYOUT_RIGHT, OVER_CENTER},
    /* The camp menu's pages (the producer of the yellow backdrop, queue 00795f80 / callback 0034b950, and of everything drawn on it, queue 00795fb0 / callback
     * 0012cd90). The backdrop is a few quads 640 wide and a sheen triangle: most pages draw them from x 0 to 640 (a screen-wide solid always fills), the Status page 4
     * units to the left (-4..636, the stripes cover the rest), so centred they left the margins of a wide picture with the field behind the menu (a flat wall colour
     * with the weather HUD drawn over it: public issue 44). Every such backdrop piece fills the target. The Social Link page's portrait (a 256x512 sprite and its
     * silhouette) and its rotating flower (a 512x256 sprite and its shadow) reach past the right edge of the 4:3 screen: the 4:3 clip cut them in the middle of the wide
     * picture, the flower even while it turned. They keep their 4:3 place beside the list, the title and the stripes, unclipped. The rest of the page keeps its 4:3 place. */
    {0x0034b950u, 0x0034b950u, RULE_PAGE_BACKDROP, P4GL_LAYOUT_FILL, OVER_CENTER},
    {0x0012cd90u, 0x0012cd90u, RULE_EDGE_ART, P4GL_LAYOUT_OPEN, OVER_CENTER},
    /* The title menu (callback 001265a0, queue 00795e60): the hallway photograph is a 512x512 raster drawn as one six-vertex polygon over the whole 4:3 screen, its jagged
     * mask in the yellow of the backdrop (the "Press any button" screen draws the photo with the cover layout, and so reached the edges of the wide picture; this one was
     * cut at the 4:3 canvas and left a vertical edge in the middle of the picture, public issue 44). It hangs from the right edge, which it touches in the 4:3 screen, and
     * the backdrop's yellow fills the rest; the logo and the menu keep their 4:3 place. */
    {0x001265a0u, 0x001265a0u, RULE_TITLE_PHOTO, P4GL_LAYOUT_RIGHT, OVER_CENTER},
    /* The town map (Go into town, the map of the districts; queue 00795e60, the sprite callbacks 0025ec10 / 0025ec50): the satellite photograph is a 1024x512 raster drawn over
     * the whole target; the ring around the preview photograph and the list of districts hang from the left edge of the screen in the 4:3 game (the ring is cut by it), so centred they
     * stood in the middle of the wide picture with the ring cut at the 4:3 canvas and the photograph beside them (public issue 44: move the map interface to the left). */
    {0x0025ec10u, 0x0025ec10u, RULE_TOWN_MAP, P4GL_LAYOUT_LEFT, OVER_CENTER},
    {0x0025ec50u, 0x0025ec50u, RULE_TOWN_MAP, P4GL_LAYOUT_LEFT, OVER_CENTER},
    /* The conversation window (its coloured name tab and its dark box, drawn from callback 0045e310 in two ordering-table layers around the bust): the
     * 4:3 game draws it from the left of the screen to past the right edge (x 37 to 737), under the bust's lower half. At a wider aspect the 4:3 clip cut it
     * in the middle of the picture and left the bust hanging beyond it, with nothing below its chest: BOX stretches the window's ends to the edges of the
     * screen (the right end always, the left end too when the bust stands on the left). */
    /* The choice list (Go outside / Where will you go?, Yes / No: the dark panel of callback 0045e310 in the layers around the conversation window's, its bars and text from the sprite
     * callback 0025ec10 in the same layer): in Persona 4 Golden's 16:9 picture the list hangs from the left edge (the panel runs from x 0 to 55 % of the width, the question at its
     * right end), in the 4:3 game it starts at the screen's left edge too (x -5): at the 4:3 place it stood 12.5 % in. It ends well short of the window's right end (x 737), which is
     * how it is told from the conversation window. */
    {0x0045e310u, 0x0045e310u, RULE_CHOICE_PANEL, P4GL_LAYOUT_LEFT, OVER_CENTER},
    {0x0045e310u, 0x0045e310u, RULE_BOX, P4GL_LAYOUT_BOX, OVER_CENTER},
    /* The conversation's text and name (the glyph callback 0027b5a0 in the layer after the window's, queue 007964c0): Persona 4 Golden's window runs from 2.4 % to 97.5 % of the
     * picture's width with its text 6 % from the left, so the text hangs from the left edge while a window is up. */
    {0x0027b5a0u, 0x0027b5a0u, RULE_BOX_TEXT, P4GL_LAYOUT_LEFT, OVER_CENTER},
    /* The battle command interface (callbacks 0020b1a0..0020b5b0, drawn at the left edge: command wheel, its list). The TV set is
     * one frame, as in the retail frame and in Persona 4 Golden's 16:9 layout: its frame polygons, side bar and the 126-pixel static
     * tiles at its corners are as wide as Golden's frame (TV: tv_warp, corner pieces unscaled) in the middle of the picture (moved left only as far as the party portraits, queue
     * 002167f0, need to stay outside the frame; the 3D scene shows around it), and only the screen-wide fills and the help bar (a
     * 4-vertex draw as wide as the screen) span the target. The wheel and its text stay at the left edge, over the frame's lower
     * left corner. */
    {0x0020b1a0u, 0x0020b5b0u, RULE_TV_SET, P4GL_LAYOUT_TV, OVER_LEFT},
    {0x0020b1a0u, 0x0020b5b0u, RULE_NOISE_TILE, P4GL_LAYOUT_TV, OVER_LEFT},
    /* The enemy analysis cut-in (callbacks 00219790, 0021a7b0) is a group of the layout table (p4gl_layout_table.h: the panel and the shade bar LEFT, the diamond RIGHT). */
    /* The Persona stat / level-up screen (callback 00119e10) and the party member's level-up page (callback 00222d20) are groups of the layout table (p4gl_layout_table.h: the Persona screen's
     * red wedge FILL and LEVEL UP!! lettering centred unclipped, lower triangle LEFT; the member's level-up page result/levelup_backdrop, logo, portrait and panel, named by the producer's own scopes
     * in btlLogoDraw, mirror rows in config/mirror_fixes.txt). The battle Result page (callback 0021fea0) is a set of groups of the layout table too. */
    /* The battle encounter cut-in (callback 00212270, btlEncounterDrawTransition) and the shuffle card screen's black Decline/Start band (callback 0038cd70, btlShuffleDrawCardForeground) are
     * groups of the layout table (p4gl_layout_table.h: shuffle/cutin CENTER unclipped, shuffle/band RIGHT clipped to the 4:3 canvas). */
    /* The new-Persona page of the Shuffle Time (callback 003889b0) is a group of the layout table (p4gl_layout_table.h: shuffle/newpersona LEFT clipped to the 4:3 canvas; the card and its name bar stay centred). */
    /* The Persona stat / level-up screen (callback 00119e10) is a group of the layout table (persona_lvup/wedge FILL; persona_lvup/lettering centred unclipped; the Persona art and its glow stay centred). */
};

/* The bust a conversation shows hangs from the edge it is cut by; the window's left end follows a bust that stands on the left. */
static uint32_t sBustLeftFlip;
static int sBustLeftSeen;

static int bust_side(const float box[4], int right)
{
    extern uint32_t p4pc_flip_count(void);

    sBustLeftFlip = p4pc_flip_count();
    sBustLeftSeen = (box[0] + box[2]) * 0.5f < 320.0f; /* the bust drawn last decides, in the draw order of every frame */
    return sBustLeftSeen ? P4GL_LAYOUT_LEFT : right;
}

/* Whether the draw in hand is inside the ordering-table queue (or node callback) `queue`: it is the innermost scope or one of the enclosing ones. */
static int layout_in_queue(uint32_t queue)
{
    if (sLayoutKey == queue) return 1;
    for (unsigned d = sLayoutDepth; d > 0; d--)
        if (sLayouts[d - 1].key == queue) return 1;
    return 0;
}

/* The town map screen is drawn in this flip: its photograph (a 1024x512 raster in queue 00794ba0, drawn before the interface of the queue 00795e60) has been seen. */
static uint32_t sTownMapFlip;
static int sTownMapSeen;

static void town_map_note(uint32_t raster)
{
    extern uint32_t p4pc_flip_count(void);
    const P4RwRaster *r = raster != 0 ? (const P4RwRaster *)P4_G2H(raster) : NULL;

    if (sLayoutKey == 0x00794ba0u && r != NULL && r->width == 1024 && r->height == 512) {
        sTownMapFlip = p4pc_flip_count();
        sTownMapSeen = 1;
    }
}

static int town_map_screen(void)
{
    extern uint32_t p4pc_flip_count(void);

    return sTownMapSeen && sTownMapFlip == p4pc_flip_count();
}

/* A conversation window was drawn in this flip: the text and the name of the layer after it follow it. */
static uint32_t sBoxFlip;
static int sBoxSeen;

static int box_screen(void)
{
    extern uint32_t p4pc_flip_count(void);

    return sBoxSeen && sBoxFlip == p4pc_flip_count();
}

/* The choice list's panel was drawn in this flip, in the ordering-table queue sChoiceQueue: the bars and text of that queue's sprite callback follow it. */
static uint32_t sChoiceFlip, sChoiceQueue;
static int sChoiceSeen;

static int choice_screen(uint32_t queue)
{
    extern uint32_t p4pc_flip_count(void);

    return sChoiceSeen && sChoiceFlip == p4pc_flip_count() && sChoiceQueue == queue;
}

/* The ordering-table queue (retail layer 0x00794000..0x00796fff) the draw in hand belongs to: the innermost scope or one of the enclosing ones (0: none). */
static uint32_t layout_parent_key(void)
{
    if (sLayoutKey >= 0x00794000u && sLayoutKey < 0x00797000u) return sLayoutKey;
    for (unsigned d = sLayoutDepth; d > 0; d--)
        if (sLayouts[d - 1].key >= 0x00794000u && sLayouts[d - 1].key < 0x00797000u) return sLayouts[d - 1].key;
    return 0u;
}

int p4gl_layout_element(uint32_t key, int layout, int rasterWidth, int rasterHeight, const float box[4], int vertexCount)
{
    const float width = box[2] - box[0], height = box[3] - box[1];
    const unsigned scope = layout == P4GL_LAYOUT_CENTER ? OVER_CENTER : layout == P4GL_LAYOUT_LEFT ? OVER_LEFT : 0u;

    if (scope == 0u) return layout;
    for (size_t i = 0; i < sizeof kElementRules / sizeof kElementRules[0]; i++) {
        if (key < kElementRules[i].first || key > kElementRules[i].last || (kElementRules[i].over & scope) == 0u) continue;
        switch (kElementRules[i].kind) {
        case RULE_ANY:
            return kElementRules[i].layout;
        case RULE_NOISE_TILE:
            if (vertexCount == 4 && rasterWidth == 128 && rasterHeight == 128 &&
                width >= 120.0f && width <= 132.0f && height >= 120.0f && height <= 132.0f)
                return kElementRules[i].layout;
            break;
        case RULE_TOP_LEFT_SPRITE:
            if (vertexCount == 4 && rasterWidth >= 256 && rasterHeight >= 256 && width >= 60.0f && height >= 60.0f &&
                (box[0] + box[2]) * 0.5f < 150.0f && (box[1] + box[3]) * 0.5f < 100.0f)
                return kElementRules[i].layout;
            break;
        case RULE_BIG:
            if (width >= 400.0f || height >= 300.0f) return kElementRules[i].layout;
            break;
        case RULE_TV_SET:
            if (vertexCount == 4 && width >= 640.0f) return P4GL_LAYOUT_FILL;
            if (width >= 400.0f || height >= 300.0f) return kElementRules[i].layout;
            break;
        case RULE_BUST:
            if (width >= 400.0f && !(sSceneDraw & SCENE_DRAW)) return bust_side(box, kElementRules[i].layout);
            break;
        case RULE_BUST_SPRITE:
            /* not in the scene queues (retail layers 0..0x49: effects behind the interface): the shops' rotating chain is a stack of 254-pixel-wide, 509-tall sprites drawn
             * there from the same sprite callback, and each frame its pieces crossed the middle of the screen and flipped between the right and the left edge (and took
             * the conversation window's left end with them), public issue 44 */
            if (!(sSceneDraw & SCENE_DRAW) && vertexCount == 4 && rasterWidth >= 128 && rasterHeight >= 256 && width >= 200.0f && width < 400.0f && height >= 400.0f)
                return bust_side(box, kElementRules[i].layout);
            break;
        case RULE_TITLE_PHOTO:
            if (vertexCount == 6 && rasterWidth == 512 && rasterHeight == 512 && width >= 600.0f && height >= 400.0f) return kElementRules[i].layout;
            break;
        case RULE_BOX:
            if (box[2] >= 650.0f) {
                extern uint32_t p4pc_flip_count(void);

                sBoxSeen = 1;
                sBoxFlip = p4pc_flip_count();
            }
            return kElementRules[i].layout;
        case RULE_BOX_TEXT:
            if (layout_parent_key() == 0x007964c0u && box[2] <= 650.0f) {
                if (box_screen()) return kElementRules[i].layout; /* every glyph: a line is never torn between two edges */
                if (choice_screen(sChoiceQueue)) return kElementRules[i].layout; /* the choice list's lines and its question */
            }
            break;
        case RULE_CHOICE_PANEL:
            if (vertexCount >= 10 && box[2] > 100.0f && box[2] < 650.0f && box[0] <= 40.0f) {
                extern uint32_t p4pc_flip_count(void);

                sChoiceSeen = 1;
                sChoiceFlip = p4pc_flip_count();
                sChoiceQueue = layout_parent_key();
                return kElementRules[i].layout;
            }
            break;
        case RULE_CHOICE_TEXT:
            if (box[2] <= 470.0f && choice_screen(layout_parent_key())) return kElementRules[i].layout;
            break;
        case RULE_PROMPT:
            if (!(sSceneDraw & SCENE_DRAW) && vertexCount == 4 && rasterWidth == 64 && rasterHeight == 64 && width < 40.0f && height < 40.0f && box[0] >= 560.0f && box[2] <= 640.0f && box_screen())
                return kElementRules[i].layout;
            break;
        case RULE_TOWN_MAP:
            if (town_map_screen() && layout_in_queue(0x00795e60u)) return kElementRules[i].layout;
            break;
        case RULE_PAGE_BACKDROP:
            if (rasterWidth == 0 && width >= 630.0f && box[0] <= 1.0f && box[2] >= 635.0f) return kElementRules[i].layout;
            break;
        case RULE_EDGE_ART:
            /* a sprite or its silhouette, 100..400 wide, whose right end passes the screen's (the 4:3 game cuts it there) */
            if (width >= 100.0f && width < 400.0f && height >= 100.0f && box[0] < 600.0f && box[2] > 640.5f &&
                (rasterWidth == 0 || (rasterWidth >= 128 && rasterHeight >= 128)))
                return kElementRules[i].layout;
            break;
        }
    }
    return layout;
}

/* P4PC_LAYOUT_LOG=1: one line per distinct (scope, layout, clip, texture, size class) widescreen Im2D draw, with the
 * ordering-table queue / node callback that drew it and its parents. Answers "which producer draws this piece of the
 * screen, and where does the widescreen mode put it" without a debugger. Diagnostic only: nothing else reads it. */
static int sLastLayout; /* the layout im2d_canvas settled on for the latest draw, element rules included */

static __attribute__((noinline)) void layout_log(int layout, int clip, const P4Sky2Vertex *vertices, int32_t count, uint32_t raster, const float canvas[4], const float bounds[4])
{
    static long enabled = -1;
    static uint64_t seen[1024];
    float x0 = 1e9f, x1 = -1e9f, y0 = 1e9f, y1 = -1e9f;
    uint64_t h;
    unsigned slot, depth, shown = 0;
    char chain[160] = "";
    extern uint32_t p4pc_flip_count(void);
    int every;

    if (enabled < 0) {
        const char *value = getenv("P4PC_LAYOUT_LOG");
        enabled = 0;
        if (value != NULL) {
            for (enabled = 0; *value >= '0' && *value <= '9'; value++) enabled = enabled * 10 + (*value - '0');
            if (enabled < 1) enabled = 1;
        }
    }
    if (!enabled || count <= 0) return;
    every = enabled > 1 && (long)p4pc_flip_count() == enabled; /* P4PC_LAYOUT_LOG=<flip>: every draw of that flip, undeduplicated */
    if (enabled > 1 && !every && (long)p4pc_flip_count() > enabled) return;
    for (int32_t i = 0; i < count; i++) {
        if (vertices[i].x < x0) x0 = vertices[i].x;
        if (vertices[i].x > x1) x1 = vertices[i].x;
        if (vertices[i].y < y0) y0 = vertices[i].y;
        if (vertices[i].y > y1) y1 = vertices[i].y;
    }
    h = ((uint64_t)sLayoutKey << 24) ^ ((uint64_t)sLayoutCommand << 16) ^ ((uint64_t)layout << 8) ^ ((uint64_t)clip << 4) ^
        (raster != 0 ? 2u : 0u) ^ (x0 < 0.0f ? 1u : 0u) ^ (x1 > 640.0f ? 8u : 0u) ^ ((uint64_t)((x1 - x0) >= 639.0f) << 3) ^
        ((uint64_t)(unsigned)((x1 - x0) * (1.0f / 64.0f)) << 40) ^ ((uint64_t)(unsigned)((y1 - y0) * (1.0f / 64.0f)) << 52) ^ /* same producer, different size: a different line */
        ((uint64_t)sGroup.screen << 58) ^ ((uint64_t)sGroup.component << 61) ^ ((uint64_t)(sGroup.callback != 0) << 33);
    h = h * 0x9E3779B97F4A7C15ull + 1u;
    slot = (unsigned)(h >> 54) & 1023u;
    if (!every) {
        for (unsigned n = 0; n < 1024; n++, slot = (slot + 1u) & 1023u) {
            if (seen[slot] == h) return;
            if (seen[slot] == 0) break;
        }
        if (seen[slot] != 0) return; /* full: stop logging new combinations */
        seen[slot] = h;
    }
    for (depth = sLayoutDepth; depth > 0 && shown < 4; depth--) {
        if (sLayouts[depth - 1].key == 0) continue;
        snprintf(chain + shown * 10, sizeof chain - shown * 10, " <%08x", (unsigned)sLayouts[depth - 1].key);
        shown++;
    }
    {
        extern uint32_t p4pc_flip_count(void);
        static const char *const names[] = {"CENTER", "LEFT", "RIGHT", "FILL", "ZOOM", "OPEN", "TV", "PARTY", "BOX", "PROMPT"};
        const P4RwRaster *bound = raster != 0 ? (const P4RwRaster *)P4_G2H(raster) : NULL;
        /* the group of the draw: screen/component (named by a table row, or none), its class, the queue and callback of the producer, the callback's argument, the phase read from the
         * game's state, and the transform the draw was given (the canvas map; the clip box only for a clipped draw) */
        fprintf(stderr, "p4gl: layoutlog flip %u key %08x cmd %u%s layout %s clip %d %s %dx%d bbox (%.0f,%.0f)-(%.0f,%.0f) x%d"
                " scope %s group %s/%s cls %u q %08x cb %08x inst %08x ph %08x canvas %.5f %.5f %.5f%s",
                (unsigned)p4pc_flip_count(), (unsigned)sLayoutKey, sLayoutCommand, chain,
                layout >= 0 && layout <= 9 ? names[layout] : "?", clip, raster != 0 ? "textured" : "solid",
                bound != NULL ? (int)bound->width : 0, bound != NULL ? (int)bound->height : 0,
                (double)x0, (double)y0, (double)x1, (double)y1, (int)count, sLayout >= 0 && sLayout <= 9 ? names[sLayout] : "?",
                p4g_screen_name(sGroup.screen), p4g_component_name(sGroup.component), (unsigned)sGroup.klass, (unsigned)sGroup.queue, (unsigned)sGroup.callback,
                (unsigned)sGroup.instance, (unsigned)sGroup.phase, (double)canvas[0], (double)canvas[1], (double)canvas[2], clip ? "" : "\n");
        if (clip) fprintf(stderr, " clip %.5f %.5f %.5f %.5f\n", (double)bounds[0], (double)bounds[1], (double)bounds[2], (double)bounds[3]);
    }
}

/* P4PC_LAYOUT_FORCE=<hex key>=<LAYOUT>[,...] (diagnostic): draws whose innermost queue / callback (P4PC_LAYOUT_LOG's key) is listed use that
 * layout instead of the scope's, to try a layout on a screen without rebuilding. Example: 0020b3a0=FILL,00263cb0=OPEN. */
static int layout_name(const char *text)
{
    static const char *const names[] = {"CENTER", "LEFT", "RIGHT", "FILL", "ZOOM", "OPEN", "TV", "PARTY", "BOX", "PROMPT"};

    for (int i = 0; i < 10; i++) {
        int n = 0;

        while (names[i][n] != 0 && text[n] == names[i][n]) n++;
        if (names[i][n] == 0) return i;
    }
    return -1;
}

static __attribute__((noinline)) int layout_force(uint32_t key, int layout)
{
    static struct { uint32_t key; int layout; } rows[32];
    static int count = -1;

    if (count < 0) {
        const char *text = getenv("P4PC_LAYOUT_FORCE");

        count = 0;
        while (text != NULL && *text != 0 && count < 32) {
            uint32_t value = 0;
            int digits = 0, found;

            for (; (*text >= '0' && *text <= '9') || (*text >= 'a' && *text <= 'f') || (*text >= 'A' && *text <= 'F'); text++, digits++)
                value = value * 16u + (uint32_t)(*text <= '9' ? *text - '0' : (*text | 32) - 'a' + 10);
            if (digits == 0 || *text != '=') break;
            found = layout_name(text + 1);
            if (found < 0) break;
            rows[count].key = value;
            rows[count].layout = found;
            count++;
            while (*text != 0 && *text != ',' && *text != ';') text++;
            while (*text == ',' || *text == ';') text++;
        }
    }
    for (int i = 0; i < count; i++)
        if (rows[i].key == key) return rows[i].layout;
    return layout;
}

/* ---- The resolved-draw trace and the group audit ----------------------------------------------------------------------------------------------------------
 * Every widescreen draw of the 640x448 canvas is recorded with its group and the transform it was given (canvas map, clip box, vertices in canvas units
 * before any layout warp). P4PC_GROUP_AUDIT=1 audits each flip's record when the flip ends (p4g_audit: one transform per rigid group, shared edges and
 * exact coverage per fill mesh) and logs the violations and the producers no table row names ("p4gl: groupaudit ..."); =2 also logs every group once.
 * p4gl_group_trace_* is the same record for tests, which audit it themselves. Diagnostic only: nothing reads it back into a draw. */
#define GROUP_TRACE_MAX 4096
#define GROUP_AUDIT_W 1280
#define GROUP_AUDIT_H 720
static P4GroupDraw sTrace[GROUP_TRACE_MAX]; /* zero pages until a widescreen draw is recorded: the audit has no allocator (the CRT boundary) */
static unsigned sTraceCount, sTraceDropped;
static uint32_t sTraceFlip = 0xffffffffu;
static int sTraceApi;
static int sAuditMode = -1;

static __attribute__((noinline)) int group_trace_on(void)
{
    if (sAuditMode < 0) {
        const char *value = getenv("P4PC_GROUP_AUDIT");

        sAuditMode = value != NULL && value[0] >= '1' && value[0] <= '9' ? value[0] - '0' : 0;
    }
    return sTraceApi || sAuditMode > 0;
}

void p4gl_group_trace_enable(int on)
{
    sTraceApi = on;
    sTraceCount = 0;
    sTraceDropped = 0;
}

void p4gl_group_trace_clear(void)
{
    sTraceCount = 0;
    sTraceDropped = 0;
}

unsigned p4gl_group_trace_count(void) { return sTraceCount; }
const P4GroupDraw *p4gl_group_trace_draws(void) { return sTrace; }
unsigned p4gl_group_trace_dropped(void) { return sTraceDropped; }

static __attribute__((noinline)) void group_audit_flush(void)
{
    static uint32_t seenQueue[256], seenCallback[256], seenGroup[64][4];
    static unsigned seenCount, seenGroups;
    static unsigned scratch[2 * GROUP_TRACE_MAX];
    static uint8_t plane[2 * GROUP_AUDIT_W * GROUP_AUDIT_H];
    P4GroupAudit audit;

    if (sTraceCount == 0) return;
    p4g_audit(sTrace, sTraceCount, GROUP_AUDIT_W, GROUP_AUDIT_H, plane, scratch, &audit);
    for (unsigned i = 0; i < audit.violationCount && i < P4G_MAX_VIOLATIONS; i++) {
        const P4GroupViolation *v = &audit.violations[i];

        fprintf(stderr, "p4gl: groupaudit flip %u VIOLATION %s group %s/%s q %08x cb %08x inst %08x ph %08x draws %u %u count %u at (%.1f,%.1f) delta %.5f\n", (unsigned)v->flip,
                p4g_violation_name(v->kind), p4g_screen_name(v->group.screen), p4g_component_name(v->group.component), (unsigned)v->group.queue, (unsigned)v->group.callback,
                (unsigned)v->group.instance, (unsigned)v->group.phase, (unsigned)v->a, (unsigned)v->b, (unsigned)v->count, (double)v->x, (double)v->y, (double)v->delta);
    }
    for (unsigned o = 0; o < audit.ownerCount; o++) {
        unsigned k;

        for (k = 0; k < seenCount; k++)
            if (seenQueue[k] == audit.ownerQueue[o] && seenCallback[k] == audit.ownerCallback[o]) break;
        if (k == seenCount && seenCount < 256) {
            seenQueue[seenCount] = audit.ownerQueue[o];
            seenCallback[seenCount++] = audit.ownerCallback[o];
            fprintf(stderr, "p4gl: groupaudit flip %u OWNER unnamed q %08x cb %08x\n", (unsigned)sTraceFlip, (unsigned)audit.ownerQueue[o], (unsigned)audit.ownerCallback[o]);
        }
    }
    if (sAuditMode >= 2) {
        for (unsigned i = 0; i < sTraceCount; i++) {
            const P4LayoutGroup *g = &sTrace[i].group;
            unsigned k;

            if (g->screen == P4G_SCREEN_NONE) continue;
            for (k = 0; k < seenGroups; k++)
                if (seenGroup[k][0] == ((uint32_t)g->screen << 16 | g->component) && seenGroup[k][1] == g->queue && seenGroup[k][2] == g->callback && seenGroup[k][3] == g->instance) break;
            if (k == seenGroups && seenGroups < 64) {
                seenGroup[seenGroups][0] = (uint32_t)g->screen << 16 | g->component;
                seenGroup[seenGroups][1] = g->queue;
                seenGroup[seenGroups][2] = g->callback;
                seenGroup[seenGroups++][3] = g->instance;
                fprintf(stderr, "p4gl: groupaudit flip %u GROUP %s/%s cls %u q %08x cb %08x inst %08x ph %08x layout %d\n", (unsigned)sTraceFlip, p4g_screen_name(g->screen),
                        p4g_component_name(g->component), (unsigned)g->klass, (unsigned)g->queue, (unsigned)g->callback, (unsigned)g->instance, (unsigned)g->phase, (int)sTrace[i].layout);
            }
        }
    }
    sTraceCount = 0;
}

static __attribute__((noinline)) void group_trace_draw(GLenum mode, const P4Sky2Vertex *vertices, int32_t numVertices, const uint16_t *indices, int32_t numIndices, int layout, int clip, const float canvas[4],
                             const float bounds[4], uint32_t raster)
{
    extern uint32_t p4pc_flip_count(void);
    const uint32_t flip = p4pc_flip_count();
    const int32_t count = indices != NULL ? numIndices : numVertices;
    P4GroupDraw *d;

    if (!group_trace_on() || count <= 0 || vertices == NULL) return;
    if (flip != sTraceFlip) {
        if (sAuditMode > 0 && !sTraceApi) group_audit_flush();
        sTraceFlip = flip;
    }
    if (sTraceCount >= GROUP_TRACE_MAX) {
        sTraceDropped++;
        return;
    }
    d = &sTrace[sTraceCount];
    memset(d, 0, sizeof *d);
    d->group = sGroup;
    d->flip = flip;
    d->seq = sTraceCount++;
    d->layout = layout;
    d->clip = clip;
    memcpy(d->canvas, canvas, sizeof d->canvas);
    if (clip) memcpy(d->bounds, bounds, sizeof d->bounds);
    d->mode = mode == GL_TRIANGLES ? P4G_PRIM_LIST : mode == GL_TRIANGLE_STRIP ? P4G_PRIM_STRIP : mode == GL_TRIANGLE_FAN ? P4G_PRIM_FAN : P4G_PRIM_UNKNOWN;
    if (raster != 0) {
        const P4RwRaster *r = (const P4RwRaster *)P4_G2H(raster);

        d->rasterW = (int32_t)r->width;
        d->rasterH = (int32_t)r->height;
    }
    d->nverts = (uint32_t)count;
    d->box[0] = d->box[1] = 1e9f;
    d->box[2] = d->box[3] = -1e9f;
    for (int32_t k = 0; k < count; k++) {
        const int32_t i = indices != NULL ? (int32_t)indices[k] : k;

        if (i < 0 || i >= numVertices) continue;
        if (k < P4G_MAX_VERTS) {
            d->vx[k] = vertices[i].x;
            d->vy[k] = vertices[i].y;
        }
        if (vertices[i].x < d->box[0]) d->box[0] = vertices[i].x;
        if (vertices[i].y < d->box[1]) d->box[1] = vertices[i].y;
        if (vertices[i].x > d->box[2]) d->box[2] = vertices[i].x;
        if (vertices[i].y > d->box[3]) d->box[3] = vertices[i].y;
    }
}

/* The battle TV set, in the 4:3 canvas (the frame polygons' extremes) and as Persona 4 Golden draws it. Golden's 3840x2160 16:9 battle
 * frame measures 2830 pixels (73.7 % of the width, 1.310 times the height) between its outer side edges, 72..1985 pixels (3.3 %..91.9 %
 * of the height) between its outer top and bottom: against the retail frame (canvas x 32..607, y 18..403) that is 54 canvas units wider
 * and its top 4 canvas units higher. The straight edges lengthen by that and the corner pieces (and the side edges' slant, TV_CORNER canvas
 * units from each end) keep their size. The bottom stays: the help bar starts 7 canvas units below the retail frame. */
#define TV_LEFT 32.0f
#define TV_RIGHT 607.0f
#define TV_TOP 18.0f
#define TV_BOTTOM 403.0f
#define TV_CORNER 40.0f
#define TV_GROW_X 27.0f /* per side: the frame is TV_GROW_X * 2 + 575 = 629 canvas units wide at every aspect (Golden: 1.310 x the height) */
#define TV_GROW_TOP 4.0f
#define TV_GROW_BOTTOM 0.0f
/* The battle party portraits (queue 002167f0), laid out like Persona 4 Golden's at 16:9: hung from the right edge, 1.3 times the PS2 portrait's size,
 * further down the screen (the COMMAND lettering of the active member spins on a circle around its portrait, and the whole circle stays on the
 * screen at every aspect and in every slot), the members PARTY_PITCH apart. The retail portrait: HP/SP digits end at canvas x 582 (their quads at 586),
 * the head's circle starts at x 497.5, a member's slot pitch is 85, and the COMMAND text's circle is centred on (535, 82) with radius 54, so it
 * spans x 481..589 and y 28..136 of the first slot. Everything is mapped about the ring's top right corner. */
#define PARTY_SCALE 1.3f
#define PARTY_RETAIL_RIGHT 589.0f /* canvas x of the retail spin circle's right end */
#define PARTY_RIGHT 636.0f        /* where it goes: 4 canvas units from the right edge of the screen (the digits then end 12.7 units from it) */
#define PARTY_RETAIL_TOP 28.0f    /* canvas y of the retail spin circle's top */
#define PARTY_TOP 6.0f            /* where it goes: 6 units below the top of the screen (the head outline starts at 28) */
#define PARTY_RETAIL_PITCH 85.0f
#define PARTY_PITCH 96.5f /* Golden: 102.7; the fourth member's spin circle then still ends above the bottom of the screen (6 + 108 * 1.3 + 3 * 96.5 = 436) */
/* The party portraits' circle left edge (x of the 4:3 canvas, retail), and the gap kept between them and the frame. */
#define TV_PORTRAIT_LEFT 497.5f
#define TV_GAP 8.0f
/* Persona 4 Golden's 16:9 frame sits 10.5 % from the left (the centred frame of the same width is at 13.2 %): 22.6 canvas units left of centre. */
#define TV_GOLDEN_SHIFT 22.6f

static float party_x(float x) { return PARTY_RIGHT + PARTY_SCALE * (x - PARTY_RETAIL_RIGHT); }

/* The party portraits are drawn by btlPortraitDraw / DrawFlash / DrawPulse (queue 002167f0), every sprite of one portrait through one sprite rectangle: the game sets the
 * rectangle's origin (btlUiSetRect, a 136 x 136 box) and a factor (btlUiSetFactorXY) before the sprites, and btlUiDrawSpriteEntry puts a sprite at
 *     canvas = origin + box * (1 - factor) / 2 + factor * offset,   its size taken by factor.
 * The Command menu draws each member at a small size, in its own row: factor PARTY_MENU_FACTOR, origin (PARTY_MENU_X, PARTY_MENU_Y + 85 row); Rush (the auto-battle) at
 * factor 1, origin (485, 105 row - 15), the members further apart (public issue 12), and the game blends the two when a member is chosen or let go (the origin and the factor
 * move together over six frames: curve c from 0, the Rush's, to 1, the menu's), sliding the whole portrait in from the right at the start and the end of a battle (the origin
 * moves, the factor does not). The first layout took a draw's geometry (menu or Rush) from the right end of its box, so a gauge bar that is short because the member is hurt, or a
 * piece in a blend, was taken for the other geometry and drawn far from its portrait (the HP and SP bars of the party, the digits and the COMMAND lettering).
 * The widescreen layout reads the origin and the factor the game itself has set (the portrait task's sprite state, the node's callback data minus 0x80c) and puts every point where the
 * menu's geometry (c = 1: the origin of the member's row, factor PARTY_MENU_FACTOR) would have drawn it, the sliding included, by the offset of the point in its own
 * sprite: the same place at every stage of a blend and in Rush. The constants are the game's (the floats at 0x007615a4 / 0x007615a8: the menu's origin of the first member;
 * 0x00761308: how much smaller the factor is than 1 there), read at the first use. */
#define PARTY_RUSH_X 485.0f
#define PARTY_RUSH_Y0 (-15.0f)
#define PARTY_RUSH_PITCH 105.0f
#define PARTY_BOX 136.0f
static float sPartyMenuX = 457.4f, sPartyMenuY = 3.4f, sPartyMenuShrink = 0.2f;
static int sPartyConstants;

static void party_constants(void)
{
    if (sPartyConstants) return;
    if (sPartyEntry != 0) { /* the game's own floats (guest memory is there only in a game run) */
        sPartyConstants = 1;
        const float x = *(const float *)P4_G2H(0x007615a4u), y = *(const float *)P4_G2H(0x007615a8u), shrink = *(const float *)P4_G2H(0x00761308u);

        if (x > 300.0f && x < 600.0f && y > -50.0f && y < 100.0f && shrink > 0.05f && shrink < 0.5f) {
            sPartyMenuX = x;
            sPartyMenuY = y;
            sPartyMenuShrink = shrink;
        }
    }
}

/* The party member (0..3) whose sprite rectangle has this origin at this factor. */
static int party_ui_row(const P4PartyUi *ui)
{
    const float c = fminf(fmaxf((1.0f - ui->factorX) / sPartyMenuShrink, 0.0f), 1.0f);
    int best = 0;
    float bestDistance = 1e9f;

    for (int row = 0; row < 4; row++) {
        const float rush = PARTY_RUSH_Y0 + PARTY_RUSH_PITCH * (float)row, menu = sPartyMenuY + PARTY_RETAIL_PITCH * (float)row;
        const float distance = fabsf(ui->originY - (rush + c * (menu - rush)));

        if (distance < bestDistance) {
            bestDistance = distance;
            best = row;
        }
    }
    return best;
}

/* Where the party layout puts the point (x, y) of a draw of the portrait `ui` describes: out[0..1], in 0..640 x 0..448 canvas units; returns the member's row. */
int p4gl_layout_party_point(const P4PartyUi *ui, float x, float y, float out[2])
{
    const float factor = ui->factorX > 0.1f ? ui->factorX : 1.0f, menuFactor = 1.0f - sPartyMenuShrink;
    const int row = party_ui_row(ui);
    const float half = 0.5f * PARTY_BOX * (1.0f - menuFactor), scale = menuFactor / factor;
    const float menuY = sPartyMenuY + PARTY_RETAIL_PITCH * (float)row;

    /* the portrait slides in from, and out to, the right of the screen at the start and the end of a battle and while a cut-in has the panel out of the way (Shuffle Time): the origin
     * is then further right than the blend's (Rush's to the menu's) own origin for this factor, and the piece keeps that distance: a hidden panel stays hidden */
    const float c = fminf(fmaxf((1.0f - factor) / sPartyMenuShrink, 0.0f), 1.0f);
    const float slide = fmaxf(ui->originX - (PARTY_RUSH_X + c * (sPartyMenuX - PARTY_RUSH_X)), 0.0f);

    /* offset of the point in its sprite, the game's formula backwards; then the menu's formula forwards */
    x = sPartyMenuX + half + scale * (x - ui->originX - 0.5f * ui->width * (1.0f - factor)) + (slide > 2.0f ? slide : 0.0f);
    y = menuY + half + scale * (y - ui->originY - 0.5f * ui->height * (1.0f - factor));
    out[0] = party_x(x);
    out[1] = p4gl_layout_party_y(row, y);
    return row;
}

float p4gl_layout_party_y(int slot, float y)
{
    return PARTY_TOP + PARTY_SCALE * (y - PARTY_RETAIL_TOP - PARTY_RETAIL_PITCH * (float)slot) + PARTY_PITCH * (float)slot;
}

/* Maps canvas coordinate `v` of the TV frame: [lo, hi] grows by growLo below and growHi above; the `corner` units at each end move
 * unscaled, the straight part between them stretches. */
static float tv_warp(float v, float lo, float hi, float corner, float growLo, float growHi)
{
    const float a = lo + corner, b = hi - corner;

    if (v <= a) return v - growLo;
    if (v >= b) return v + growHi;
    return v - growLo + (growLo + growHi) * (v - a) / (b - a);
}

static float tv_warp_x(float x) { return tv_warp(x, TV_LEFT, TV_RIGHT, TV_CORNER, TV_GROW_X, TV_GROW_X); }
static float tv_warp_y(float y) { return tv_warp(y, TV_TOP, TV_BOTTOM, TV_CORNER, TV_GROW_TOP, TV_GROW_BOTTOM); }

/* The conversation window (BOX): the part of it past BOX_RIGHT_FROM moves right by the width the wide screen has beyond the 4:3 canvas's right edge, ramping
 * in over BOX_RIGHT_FROM..BOX_RIGHT_TO, so the retail edge of the screen (x 640) lands on the edge of the wide one and the window's straight edges stay straight; its left end
 * (x BOX_LEFT_TO and less, the 4:3 game's x 37) moves left to stand BOX_GOLDEN_MARGIN canvas units from the screen's left edge, ramping out at BOX_LEFT_FROM: Persona 4 Golden's
 * window runs from 2.4 % to 97.5 % of the 16:9 picture whether the bust stands on the left or the right. The text and the name are separate draws (RULE_BOX_TEXT). */
#define BOX_RIGHT_FROM 500.0f
#define BOX_RIGHT_TO 640.0f
#define BOX_LEFT_FROM 140.0f
#define BOX_LEFT_TO 40.0f
#define PROMPT_CENTER 606.0f /* the 4:3 game draws the conversation prompt (x 592 to 620) around this canvas x */
#define BOX_GOLDEN_MARGIN 20.0f /* Persona 4 Golden's window starts 2.4 % of the picture's width (20 canvas units at 16:9) from its left edge */

static float box_ramp(float v, float from, float to)
{
    const float t = (v - from) / (to - from);
    return t <= 0.0f ? 0.0f : t >= 1.0f ? 1.0f : t;
}

static float box_x(float x)
{
    const float ratio = p4gl_aspect_width();
    const float extra = ratio > 1.0f ? 320.0f * (ratio - 1.0f) : 0.0f;

    x += extra * box_ramp(x, BOX_RIGHT_FROM, BOX_RIGHT_TO);
    if (extra > 0.0f) x -= (extra + (37.0f - BOX_GOLDEN_MARGIN)) * box_ramp(x, BOX_LEFT_FROM, BOX_LEFT_TO);
    return x;
}

/* The horizontal scale and offset (in the canvas's -1..1 units) of a layout in a picture `ratio` times as wide as 4:3 (the CENTER,
 * LEFT and RIGHT layouts keep the 4:3 scale; FILL is the whole target). */
static void layout_transform(int layout, float ratio, float *sx, float *dx)
{
    *sx = layout != P4GL_LAYOUT_FILL && ratio > 1.0f ? 1.0f / ratio : 1.0f;
    *dx = 0.0f;
    if (layout == P4GL_LAYOUT_LEFT) *dx = *sx - 1.0f;
    if (layout == P4GL_LAYOUT_RIGHT || layout == P4GL_LAYOUT_PARTY) *dx = 1.0f - *sx;
    if (layout == P4GL_LAYOUT_PROMPT && ratio > 1.0f) {
        /* a rigid shift by what the window's right part (BOX: BOX_RIGHT_FROM..BOX_RIGHT_TO) moves at the prompt's own place: the ring stays round and lands at 93.0 % of a 16:9 picture */
        *dx = *sx * (ratio - 1.0f) * box_ramp(PROMPT_CENTER, BOX_RIGHT_FROM, BOX_RIGHT_TO);
    }
    if (layout == P4GL_LAYOUT_TV) {
        /* The battle TV frame is centred; it moves left (never right) as far as Persona 4 Golden moves it at 16:9 (10.5 % to 84.2 % of the
         * width), and further if the party portraits (PARTY: Golden's size, hung from the right edge) would come within TV_GAP of it. A
         * wider picture keeps it centred. In the retail frame the portraits sit inside the frame. */
        const float unit = *sx / 320.0f; /* one canvas unit in the target's -1..1 width */
        const float portraits = (party_x(TV_PORTRAIT_LEFT) / 320.0f - 1.0f) * *sx + (1.0f - *sx);
        const float frame = ((TV_RIGHT + TV_GROW_X) / 320.0f - 1.0f) * *sx;
        const float wide = ratio <= 4.0f / 3.0f ? (ratio - 1.0f) * 3.0f : 1.0f - (ratio - 4.0f / 3.0f) / (1.75f - 4.0f / 3.0f);
        float shift = portraits - frame - TV_GAP * unit;
        const float golden = -TV_GOLDEN_SHIFT * unit * (wide < 0.0f ? 0.0f : wide);

        if (golden < shift) shift = golden;
        if (shift < 0.0f) *dx = shift;
    }
}

void p4gl_layout_span(int layout, float x0, float x1, float span[2])
{
    float sx, dx;

    layout_transform(layout, p4gl_aspect_width(), &sx, &dx);
    if (layout == P4GL_LAYOUT_TV) x0 = tv_warp_x(x0), x1 = tv_warp_x(x1);
    if (layout == P4GL_LAYOUT_PARTY) x0 = party_x(x0), x1 = party_x(x1);
    if (layout == P4GL_LAYOUT_BOX) x0 = box_x(x0), x1 = box_x(x1);
    span[0] = ((x0 / 320.0f - 1.0f) * sx + dx + 1.0f) * 0.5f;
    span[1] = ((x1 / 320.0f - 1.0f) * sx + dx + 1.0f) * 0.5f;
}

/* Whether an untextured draw reaches the canvas's left or right edge (x <= 0 or x >= 640): only such a solid (a fade, a letterbox bar, a screen clear) needs the wide target's edge
 * cell covered, and only it takes the solid offset below. A small solid inside the screen (the alpha-weighted colour quad of a glow, drawn right after the textured mask quad that
 * wrote its destination alpha) keeps the place of its textured partner: moved a sixth of a cell to the left it covered a column the mask had not (public issue 44: a 1-pixel
 * salmon line left of the blush glow in the Okina mall event at 16:9). */
static int im2d_reaches_x_edge(const P4Sky2Vertex *vertices, int32_t count)
{
    for (int32_t i = 0; i < count; i++) {
        if (vertices[i].x <= 0.0f || vertices[i].x >= 640.0f) return 1;
    }
    return 0;
}

/* The layout of a group the table names (p4gl_layout_table.h): decided once when its scope opened, the same for every draw of the group whatever its bounds or its raster. */
static int group_layout(const P4GroupXform *xf)
{
    return xf->anchor == P4G_ANCHOR_LEFT ? P4GL_LAYOUT_LEFT : xf->anchor == P4G_ANCHOR_RIGHT ? P4GL_LAYOUT_RIGHT : xf->anchor == P4G_ANCHOR_FILL ? P4GL_LAYOUT_FILL : P4GL_LAYOUT_CENTER;
}

static int im2d_canvas(const P4Sky2Vertex *vertices, int32_t count, int width, int height,
                       float canvas[4], float bounds[4])
{
    const float ratio = p4gl_aspect_width();
    float sx = 1.0f, sy = 1.0f, dx = 0.0f;
    int layout = layout_force(sLayoutKey, sLayout);
    const uint32_t raster = p4gl_render_state(P4GL_RS_TEXTURERASTER);
    int clip = 0;
    float clipDx = 0.0f; /* the clip box hangs from the anchor, not from the group's shifted place */
    int haveClipDx = 0;

    if (width == 640 && height == 448 && sMovieFit >= P4CFG_MOVIE_ZOOM) {
        float left = vertices[0].x, right = left;
        float top = vertices[0].y, bottom = top;
        for (int32_t i = 1; i < count; i++) {
            if (vertices[i].x < left) left = vertices[i].x;
            if (vertices[i].x > right) right = vertices[i].x;
            if (vertices[i].y < top) top = vertices[i].y;
            if (vertices[i].y > bottom) bottom = vertices[i].y;
        }
        const float halfWidth = (right - left) / 640.0f;
        const float halfHeight = (bottom - top) / 448.0f;
        if (halfWidth > 0.0f && halfHeight > 0.0f) {
            if (sMovieFit == P4CFG_MOVIE_STRETCH) {
                sx = 1.0f / halfWidth;
                sy = 1.0f / halfHeight;
            } else {
                sx = ratio > 1.0f ? 1.0f / ratio : 1.0f;
                sy = ratio < 1.0f ? ratio : 1.0f;
                const float scaledWidth = halfWidth * sx, scaledHeight = halfHeight * sy;
                /* zoom and the fill backdrop cover the target (crop the larger overspill); crop contains the
                 * movie's content (never cutting the picture): it fills the screen height on a wide target and
                 * leaves the remaining sides to the dimmed blurred backdrop. */
                const float factor = sMovieFit == P4CFG_MOVIE_CROP
                    ? 1.0f / (scaledWidth > scaledHeight ? scaledWidth : scaledHeight)
                    : 1.0f / (scaledWidth < scaledHeight ? scaledWidth : scaledHeight);
                sx *= factor;
                sy *= factor;
            }
            const float centreX = -(left + right - 640.0f) / 640.0f * sx;
            const float centreY = (top + bottom - 448.0f) / 448.0f * sy;
            canvas[0] = sx;
            canvas[1] = sy;
            canvas[2] = centreX;
            canvas[3] = centreY;
            const uint32_t nativeWidth = p4gl_aspect_native_width();
            sMovieCanvasAdj[0] = 1.0f / (float)nativeWidth - sx / 640.0f;
            sMovieCanvasAdj[1] = (sy - 1.0f) / 448.0f;
            canvas[2] += sMovieCanvasAdj[0];
            canvas[3] += sMovieCanvasAdj[1];
            if (sMovieFit == P4CFG_MOVIE_CROP) {
                /* Clip to the content's own output box: the exact-cell half-cell of a full-frame picture drawn
                 * 1:1 at a native target must not spill one column past its edge (bars clips there). */
                const float hx = halfWidth * sx, hy = halfHeight * sy;
                bounds[0] = centreX - hx; bounds[1] = centreY - hy;
                bounds[2] = centreX + hx; bounds[3] = centreY + hy;
                return 1;
            }
            return 0; /* Crop at the full target, not at the centred UI canvas. */
        }
    }
    if (ratio != 1.0f && width == 640 && height == 448 && (layout == P4GL_LAYOUT_CENTER || layout == P4GL_LAYOUT_LEFT) && !sModelFit && !sGroup.xf.valid && count > 0) { /* a group the table names has its layout already */
        float box[4] = {vertices[0].x, vertices[0].y, vertices[0].x, vertices[0].y};
        const P4RwRaster *bound = raster != 0 ? (const P4RwRaster *)P4_G2H(raster) : NULL;

        for (int32_t i = 1; i < count; i++) {
            if (vertices[i].x < box[0]) box[0] = vertices[i].x;
            if (vertices[i].y < box[1]) box[1] = vertices[i].y;
            if (vertices[i].x > box[2]) box[2] = vertices[i].x;
            if (vertices[i].y > box[3]) box[3] = vertices[i].y;
        }
        layout = p4gl_layout_element(sLayoutKey, layout, bound != NULL ? bound->width : 0, bound != NULL ? bound->height : 0, box, count);
    }
    if (ratio != 1.0f && width == 640 && height == 448) {
        /* Frame reads are a complete target, even when split into strips or
         * displaced for feedback/bloom. An untextured 640-wide primitive is
         * a screen clear, fade or letterbox bar, not a stretched UI sprite. */
        if (layout == P4GL_LAYOUT_ZOOM) {
            sx = ratio < 1.0f ? 1.0f / ratio : 1.0f;
            sy = ratio > 1.0f ? ratio : 1.0f;
            layout = P4GL_LAYOUT_FILL;
        } else if (raster != 0 && p4gl_raster_is_frame(P4_G2H(raster))) {
            town_map_note(raster);
            layout = P4GL_LAYOUT_FILL;
        } else if (sGroup.xf.valid && sMovieFit < 0) {
            layout = group_layout(&sGroup.xf);
            clip = sGroup.xf.clip != 0;
        } else {
            int fullWidthSolid = 0;
            if (raster == 0 && sMovieFit < 0) {
                float left = vertices[0].x, right = left;
                for (int32_t i = 1; i < count; i++) {
                    if (vertices[i].x < left) left = vertices[i].x;
                    if (vertices[i].x > right) right = vertices[i].x;
                }
                fullWidthSolid = left <= 0.0f && right >= 640.0f;
            }
            if (fullWidthSolid) {
                layout = P4GL_LAYOUT_FILL;
            } else if (sModelFit) {
                sx = sy = p4gl_layout_model_scale();
                clip = 1;
                layout = P4GL_LAYOUT_FILL; /* screen-model projection is already applied */
            }
        }
        if (layout != P4GL_LAYOUT_FILL) {
            if (!sGroup.xf.valid) clip = layout != P4GL_LAYOUT_OPEN && layout != P4GL_LAYOUT_BOX; /* OPEN keeps the 4:3 scale and centre but not its edges (BOX too: the window runs to the screen's) */
            layout_transform(layout, ratio, &sx, &dx);
            sy = ratio < 1.0f ? ratio : 1.0f;
            clipDx = dx;
            haveClipDx = 1;
            if (sGroup.xf.valid && sMovieFit < 0 && sGroup.xf.shift != 0.0f) dx += sx * sGroup.xf.shift / 320.0f; /* the group's rest offset and entrance, the same for every draw of it */
        }
        if (layout == P4GL_LAYOUT_FILL && !clip && sTargetOverrideW == 0 && sGroup.xf.valid && sGroup.xf.extend != P4G_EDGE_NONE) {
            /* a fill the table names: every piece of the group takes the group's one transform, its declared outer boundaries carried to the target's edge (not the piece's own reach) */
            sx = 1.0f + 0.5f * (sGroup.xf.extLo + sGroup.xf.extHi);
            dx = 0.5f * (sGroup.xf.extHi - sGroup.xf.extLo);
        } else if ((raster == 0 || (sSceneDraw & SCENE_DRAW)) && layout == P4GL_LAYOUT_FILL && !clip && sTargetOverrideW == 0 && im2d_reaches_x_edge(vertices, count)) {
            const uint32_t nativeWidth = p4gl_aspect_native_width();
            static uint32_t previousWidth;
            static float solidOffset;
            if (nativeWidth != previousWidth) {
                previousWidth = nativeWidth;
                solidOffset = 1.0f / (float)nativeWidth - 1.0f / 640.0f;
            }
            /* Expand geometry, not the GS half-cell bias. Otherwise x=0
             * moves past native cell zero at wider aspects. No UV changes.
             * The textured screen-wide draws of the scene's own queues (SCENE_DRAW) need it as much as the solid ones: the TV world's noise and glow overlays left the first pixel
             * column of a wide target without their darkening (a bright column at the left edge that changed with the picture, public issue 44). The textured draws of the interface
             * (the title's cover picture) keep their place: moved by the offset they differed from the pinned frames by 0.13 % at 16:9 and 0.27 % at 21:9. */
            dx = solidOffset;
        }
    }
    sLastLayout = layout;
    canvas[0] = sx; canvas[1] = sy; canvas[2] = dx; canvas[3] = 0;
    if (clip) {
        const float halfX = sx;
        const float halfY = ratio < 1.0f ? ratio : 1.0f;
        if (!haveClipDx) clipDx = dx;
        bounds[0] = clipDx - halfX; bounds[1] = -halfY;
        bounds[2] = clipDx + halfX; bounds[3] = halfY;
    }
    return clip;
}

/* P4PC_FRAMEUV_LOG=1: one FRAMEUV line per Im2D draw that samples a frame raster (or a camera raster), for classifying the game's frame reads: the raster's declared size, the
 * draw's screen box, the first four vertices' x, y, u, v, the texture-coordinate advance per pixel of the box in units of 1/1024 and 1/512 (1.0: a 1:1 copy of the retail
 * 1024x512 sky raster, the convention of the title's cross-fade) and of 1/640 and 1/448 (1.0: a 1:1 copy of the 640x448 frame). A draw of the other raster types is not
 * logged. */
static void frame_uv_log(const P4Sky2Vertex *vertices, int32_t count)
{
    extern uint32_t p4pc_flip_count(void);
    static int on = -1;
    const uint32_t raster = p4gl_render_state(P4GL_RS_TEXTURERASTER);
    const P4RwRaster *r;
    float lo[4], hi[4];
    int frame;

    if (on < 0) on = p4gl_gl_opt_in("P4PC_FRAMEUV_LOG");
    if (!on || raster == 0 || count <= 0) return;
    r = (const P4RwRaster *)P4_G2H(raster);
    frame = p4gl_raster_is_frame(r);
    if (!frame && (r->cType & 15u) != 5u) return;
    for (int k = 0; k < 4; k++) lo[k] = hi[k] = k == 0 ? vertices[0].x : k == 1 ? vertices[0].y : k == 2 ? vertices[0].u : vertices[0].v;
    for (int32_t i = 1; i < count; i++) {
        const float f[4] = {vertices[i].x, vertices[i].y, vertices[i].u, vertices[i].v};

        for (int k = 0; k < 4; k++) {
            if (f[k] < lo[k]) lo[k] = f[k];
            if (f[k] > hi[k]) hi[k] = f[k];
        }
    }
    {
        const float dx = hi[0] - lo[0], dy = hi[1] - lo[1], du = hi[2] - lo[2], dv = hi[3] - lo[3];

        fprintf(stderr, "FRAMEUV flip %u %s raster %dx%d n %d box %.1f,%.1f-%.1f,%.1f uv %.4f,%.4f-%.4f,%.4f per1024x512 %.3f,%.3f per640x448 %.3f,%.3f verts",
                (unsigned)p4pc_flip_count(), frame ? "FRAME" : "CAMERA", (int)r->width, (int)r->height, (int)count, (double)lo[0], (double)lo[1], (double)hi[0], (double)hi[1],
                (double)lo[2], (double)lo[3], (double)hi[2], (double)hi[3], dx > 0.0f ? (double)(du * 1024.0f / dx) : 0.0, dy > 0.0f ? (double)(dv * 512.0f / dy) : 0.0,
                dx > 0.0f ? (double)(du * 640.0f / dx) : 0.0, dy > 0.0f ? (double)(dv * 448.0f / dy) : 0.0);
        for (int32_t i = 0; i < count && i < 4; i++) fprintf(stderr, " (%.1f,%.1f|%.4f,%.4f)%s", (double)vertices[i].x, (double)vertices[i].y, (double)vertices[i].u, (double)vertices[i].v, i == (count < 4 ? count : 4) - 1 ? "\n" : ""); /* the newline rides on the last vertex: a lone fprintf of it becomes fputc, which the CRT guard does not allow */
    }
}

/* The battle TV frame's vertices, moved by tv_warp_x / tv_warp_y (the layout's affine map then places them): the frame polygons, the side bar and the
 * corner static tiles all go through the same map, so the static keeps filling the frame. Returns the warped copy (valid until the next call). */
static const P4Sky2Vertex *tv_warp_vertices(const P4Sky2Vertex *vertices, int32_t count)
{
    static P4Sky2Vertex *copy;
    static int32_t capacity;

    if (count > capacity) {
        P4Sky2Vertex *grown = (P4Sky2Vertex *)realloc(copy, (size_t)count * sizeof *copy);

        if (grown == NULL) return vertices;
        copy = grown;
        capacity = count;
    }
    for (int32_t i = 0; i < count; i++) {
        copy[i] = vertices[i];
        copy[i].x = tv_warp_x(vertices[i].x);
        copy[i].y = tv_warp_y(vertices[i].y);
    }
    return copy;
}

/* The conversation window's vertices, moved by box_x (valid until the next call). */
static const P4Sky2Vertex *box_warp_vertices(const P4Sky2Vertex *vertices, int32_t count)
{
    static P4Sky2Vertex *copy;
    static int32_t capacity;

    if (count > capacity) {
        P4Sky2Vertex *grown = (P4Sky2Vertex *)realloc(copy, (size_t)count * sizeof *copy);

        if (grown == NULL) return vertices;
        copy = grown;
        capacity = count;
    }
    for (int32_t i = 0; i < count; i++) {
        copy[i] = vertices[i];
        copy[i].x = box_x(vertices[i].x);
    }
    return copy;
}

/* The party portraits' vertices of one draw, moved by p4gl_layout_party_point for the portrait the game is drawing (its sprite state, read from the portrait task). */
static int party_ui_read(P4PartyUi *ui)
{
    if (sPartyEntry < 0x00100000u + 0x80cu) return 0;
    {
        const uint8_t *hud = (const uint8_t *)P4_G2H(sPartyEntry - 0x80cu);
        int32_t origin[4];
        float factor[2];

        memcpy(origin, hud + 0x04, sizeof origin);
        memcpy(factor, hud + 0x14, sizeof factor);
        if (!(factor[0] > 0.3f && factor[0] < 1.5f) || origin[2] < 0 || origin[2] > 400 || origin[3] < 0 || origin[3] > 400) return 0;
        ui->originX = (float)origin[0];
        ui->originY = (float)origin[1];
        ui->width = (float)origin[2];
        ui->height = (float)origin[3];
        ui->factorX = factor[0];
    }
    return 1;
}

static const P4Sky2Vertex *party_warp_vertices(const P4Sky2Vertex *vertices, int32_t count)
{
    static P4Sky2Vertex *copy;
    static int32_t capacity;
    P4PartyUi ui;

    party_constants();
    if (!party_ui_read(&ui)) { /* no portrait state to read: the menu's geometry (the draws of the 4:3 frame) */
        ui = (P4PartyUi){sPartyMenuX, sPartyMenuY, PARTY_BOX, PARTY_BOX, 1.0f - sPartyMenuShrink};
        {
            float top = vertices[0].y, bottom = top;

            for (int32_t i = 1; i < count; i++) {
                if (vertices[i].y < top) top = vertices[i].y;
                if (vertices[i].y > bottom) bottom = vertices[i].y;
            }
            const float position = ((top + bottom) * 0.5f - 83.5f) / PARTY_RETAIL_PITCH + 0.5f;

            ui.originY += PARTY_RETAIL_PITCH * (position < 1.0f ? 0.0f : position >= 4.0f ? 3.0f : (float)(int)position);
        }
    }
    if (count > capacity) {
        P4Sky2Vertex *grown = (P4Sky2Vertex *)realloc(copy, (size_t)count * sizeof *copy);

        if (grown == NULL) return vertices;
        copy = grown;
        capacity = count;
    }
    for (int32_t i = 0; i < count; i++) {
        float out[2];

        copy[i] = vertices[i];
        p4gl_layout_party_point(&ui, vertices[i].x, vertices[i].y, out);
        copy[i].x = out[0];
        copy[i].y = out[1];
    }
    return copy;
}

/* Prepares a draw with the destination alpha test: the frame buffer as it is, a copy of the current target on texture unit 1. */
void p4gl_dest_alpha_snapshot(int width, int height)
{
    p4gl_dest_alpha_snapshot_rect(width, height, 0, 0, width, height);
}

/* The same copy of the rectangle [x, x + w) x [y, y + h) of the target only (a draw reads the snapshot at the window position of its own fragments, so the
 * pixels outside the rectangle its triangles can reach are never read: p4gl_date_rect.h); the texture is the target's size. Nothing is copied for an empty rectangle. */
void p4gl_dest_alpha_snapshot_rect(int width, int height, int x, int y, int w, int h)
{
    p4gl_im2d_flush();
    p4gl_glActiveTexture(GL_TEXTURE1);
    if (sDestTexture == 0) {
        p4gl_glGenTextures(1, &sDestTexture);
    }
    p4gl_glBindTexture(GL_TEXTURE_2D, sDestTexture);
    if (sDestW != width || sDestH != height) {
        p4gl_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        p4gl_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        p4gl_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        sDestW = width;
        sDestH = height;
    }
    if (w > 0 && h > 0) p4gl_glCopyTexSubImage2D(GL_TEXTURE_2D, 0, x, y, x, y, w, h);
    p4gl_glActiveTexture(GL_TEXTURE0);
}

/* ---- The mask-weighted frame feedback of the TV world, as the game draws it and as the port draws it (the exact GS blend, im2d_gs_blend) ----
 *
 * Each of the ~88 halos of a corridor frame is two draws on the same 180x180 pixels: an alpha-only draw of a mask texture (ALPHA_1 0x44, frame mask 0x00ffffff), then the frame raster
 * blended in weighted by the alpha the mask wrote (0x54). Drawn one by one with the exact blend each reads the frame buffer straight after the mask wrote it, and on an Adreno 650 that
 * costs a pipeline interlock per halo (381 draws and 19.7 ms a frame at 2x, against 15.0 ms for the GL blend). Here the pair is one draw: the mask and the halo are recognised in
 * im2d_submit, the halos of a run are sorted into levels so that the halos of a level never overlap (a halo comes after every earlier halo it overlaps, so the draw order of the
 * pixels both cover is the game's), and each level is one instanced draw of a shader that samples both textures and blends exactly (kHaloFragFetchSource; kHaloFragCopySource
 * where the context has no framebuffer fetch, with one copy of the level's rectangle). The disjoint noise strips and tiles that follow are merged into one draw per state.
 * 24 levels and 207 draws a frame, 13.2 ms at 2x on the S20+: faster than the GL blend, and the same pixels as drawing every pair by itself (scene_near_fog 3.3155 / 2.6649). */
#define NB_MAX_QUADS 256
#define NB_MAX_HALOS 256

static int exact_blend_on(void);

static int nb_box_overlaps(const float a[4], const float b[4])
{
    return !(a[2] <= b[0] || b[2] <= a[0] || a[3] <= b[1] || b[3] <= a[1]);
}

/* The fused halo shaders: the halo's alpha-mask draw and its frame draw in one dual-texture instanced draw (uTexture = the frame raster on unit 0, uMask = the mask on unit 1).
 * kHaloFragFetchSource reads the frame buffer, kHaloFragCopySource the copy of the level's rectangle on unit 2. */
static const char kHaloVertexSource[] =
    "layout(location=0) in vec4 aRect;\n"
    "layout(location=1) in vec4 aFrameUV;\n"
    "layout(location=2) in vec4 aMaskUV;\n"
    "layout(location=3) in vec4 aColor;\n"
    "uniform vec2 uViewport;\n"
    "uniform vec2 uCellPhysical;\n"
    "uniform vec2 uCellNative;\n"
    "uniform vec2 uUvScale;\n"
    "uniform vec2 uFrameTexels;\n"
    "uniform vec2 uMaskTexels;\n"
    "out vec2 vFrameUV;\n"
    "flat out vec2 vMaskScale;\n"
    "flat out vec2 vMaskOffset;\n"
    "flat out vec4 vColor;\n"
    "vec2 pixelEdge(vec2 c) {\n"
    "    vec2 numerator = 2.0 * c * uCellPhysical - uCellNative;\n"
    "    vec2 denominator = 2.0 * uCellNative;\n"
    "    vec2 q = floor(numerator / denominator);\n"
    "    vec2 r = numerator - q * denominator;\n"
    "    q -= vec2(lessThan(r, vec2(0.0)));\n"
    "    q += vec2(greaterThanEqual(r, denominator));\n"
    "    r = numerator - q * denominator;\n"
    "    return q + vec2(greaterThan(r, vec2(0.0)));\n"
    "}\n"
    "void main() {\n"
    "    vec4 cells = ceil(aRect);\n"
    "    cells = clamp(cells, vec4(-4.0), vec4(uCellNative + vec2(4.0), uCellNative + vec2(4.0)));\n"
    "    vec2 corner = vec2(float(gl_VertexID & 1), float(gl_VertexID >> 1));\n"
    "    vec2 px = pixelEdge(mix(cells.xy, cells.zw, corner));\n"
    "    gl_Position = vec4(px.x / uCellPhysical.x * 2.0 - 1.0, 1.0 - px.y / uCellPhysical.y * 2.0, 0.0, 1.0);\n"
    "    vec2 sz = aRect.zw - aRect.xy;\n"
    "    vec2 p = px * uViewport / uCellPhysical - vec2(0.5);\n"
    "    vec2 t = (p - aRect.xy) / sz;\n"
    "    vFrameUV = mix(aFrameUV.xy, aFrameUV.zw, t) * uUvScale + vec2(1.0) / (uFrameTexels * 64.0);\n"
    "    vMaskScale = (aMaskUV.zw - aMaskUV.xy) / sz;\n"
    "    vMaskOffset = aMaskUV.xy - aRect.xy * vMaskScale + vec2(1.0) / (uMaskTexels * 64.0);\n"
    "    vColor = aColor;\n"
    "}\n";

static const char kHaloFragFetchSource[] =
    "in vec2 vFrameUV;\n"
    "flat in vec2 vMaskScale;\n"
    "flat in vec2 vMaskOffset;\n"
    "flat in vec4 vColor;\n"
    "uniform vec2 uCellPhysical;\n"
    "uniform vec2 uCellInvK;\n"
    "uniform int uKeepMaskAlpha;\n"
    "uniform sampler2D uTexture;\n"
    "uniform sampler2D uMask;\n"
    P4GL_GSBLEND_FETCH_OUT
    "void main() {\n"
    "    vec2 cell = floor(vec2(gl_FragCoord.x, uCellPhysical.y - gl_FragCoord.y) * uCellInvK);\n"
    "    vec2 maskUV = cell * vMaskScale + vMaskOffset;\n"
    "    vec4 tx = textureLod(uTexture, vFrameUV, 0.0);\n"
    "    float ma = clamp(vColor.a * textureLod(uMask, maskUV, 0.0).a, 0.0, 1.0);\n"
    "#ifdef P4_ROUND_BIAS\n"
    "    mediump int a8 = int(floor(ma * 255.0 + 0.5));\n"
    "#else\n"
    "    mediump int a8 = int(floor(ma * 255.0));\n"
    "#endif\n"
    "    mediump int ad = (a8 + 1) >> 1;\n"
    P4GL_GSBLEND_FETCH_READ
    "    mediump ivec3 cd = ivec3(floor(d.rgb * 255.0 + 0.5));\n"
    "    mediump ivec3 cs = clamp(ivec3(floor(vColor.rgb * tx.rgb * 255.0 + 1.0 / 512.0)), ivec3(0), ivec3(255));\n"
    "    mediump ivec3 r = clamp(cd + (((cs - cd) * ad) >> 7), ivec3(0), ivec3(255));\n"
    "    fragColor = vec4((vec3(r) + 0.25) / 255.0, uKeepMaskAlpha != 0 ? ma : vColor.a * tx.a);\n"
    "}\n";

static const char kHaloFragCopySource[] =
    "in vec2 vFrameUV;\n"
    "flat in vec2 vMaskScale;\n"
    "flat in vec2 vMaskOffset;\n"
    "flat in vec4 vColor;\n"
    "uniform vec2 uCellPhysical;\n"
    "uniform vec2 uCellInvK;\n"
    "uniform int uKeepMaskAlpha;\n"
    "uniform sampler2D uTexture;\n"
    "uniform sampler2D uMask;\n"
    "uniform sampler2D uDest;\n"
    "out vec4 fragColor;\n"
    "void main() {\n"
    "    vec2 cell = floor(vec2(gl_FragCoord.x, uCellPhysical.y - gl_FragCoord.y) * uCellInvK);\n"
    "    vec2 maskUV = cell * vMaskScale + vMaskOffset;\n"
    "    vec4 tx = textureLod(uTexture, vFrameUV, 0.0);\n"
    "    float ma = clamp(vColor.a * textureLod(uMask, maskUV, 0.0).a, 0.0, 1.0);\n"
    "#ifdef P4_ROUND_BIAS\n"
    "    int a8 = int(floor(ma * 255.0 + 0.5));\n"
    "#else\n"
    "    int a8 = int(floor(ma * 255.0));\n"
    "#endif\n"
    "    int ad = (a8 + 1) >> 1;\n"
    "    vec4 d = texelFetch(uDest, ivec2(gl_FragCoord.xy), 0);\n"
    "    ivec3 cd = ivec3(floor(d.rgb * 255.0 + 0.5));\n"
    "    ivec3 cs = clamp(ivec3(floor(vColor.rgb * tx.rgb * 255.0 + 1.0 / 512.0)), ivec3(0), ivec3(255));\n"
    "    ivec3 r = clamp(cd + (((cs - cd) * ad) >> 7), ivec3(0), ivec3(255));\n"
    "    fragColor = vec4((vec3(r) + 0.25) / 255.0, uKeepMaskAlpha != 0 ? ma : vColor.a * tx.a);\n"
    "}\n";

typedef struct HaloProgram {
    GLuint program;
    GLint viewport, cellPhysical, cellNative, uvScale, frameTexels, maskTexels, cellInvK, keepMaskAlpha;
    GLint texLoc, maskLoc, destLoc;
} HaloProgram;

typedef struct FusedHalo {
    float rect[4];
    float frameUV[4];
    float maskUV[4];
    float color[4];
} FusedHalo;

static HaloProgram sHaloProgs[2]; /* 0: reads the frame buffer, 1: reads the copy of the level's rectangle */
static GLuint sHaloVao, sHaloVbo;
static size_t sHaloBase = SIZE_MAX;

/* The halo pairs and the noise quads of the TV world are fused and merged when the exact blend is on (P4PC_HALO_FUSE=0 and P4PC_QUAD_MERGE=0 draw them one by one, for A/B captures). */
static int nb_halo_fuse_on(void)
{
    static int v = -1;

    if (v < 0) v = exact_blend_on() && p4gl_gl_feature("P4PC_HALO_FUSE");
    return v;
}

static int nb_merge_on(void)
{
    static int v = -1;

    if (v < 0) v = exact_blend_on() && p4gl_gl_feature("P4PC_QUAD_MERGE");
    return v;
}

/* General pixel-identical HUD/UI Im2D quad batcher (consecutive same-state merging + bounded disjoint lookbehind across texture/state switches + offscreen culling).
 * On unless P4PC_IM2D_BATCH=0 (A/B captures). */
static int nb_im2d_batch_on(void)
{
    static int v = -1;

    if (v < 0) v = p4gl_gl_feature("P4PC_IM2D_BATCH");
    return v;
}

static int nb_halo_prog_ready(int kind)
{
    HaloProgram *hp = &sHaloProgs[kind];
    static const char *const kNames[] = {"uViewport", "uCellPhysical", "uCellNative", "uUvScale", "uFrameTexels", "uMaskTexels", "uCellInvK", "uKeepMaskAlpha", "uTexture", "uMask", "uDest"};
    static const char *const kProgNames[2] = {"Im2D fused halo fetch", "Im2D fused halo copy"};
    GLint loc[11];

    if (hp->program != 0) return 1;
    if (kind == 0) p4gl_gl_fetch_build(1);
    hp->program = p4gl_gl_build_program(kHaloVertexSource, kind == 0 ? kHaloFragFetchSource : kHaloFragCopySource, kProgNames[kind]);
    if (kind == 0) p4gl_gl_fetch_build(0);
    if (hp->program == 0) return 0;
    p4gl_gl_uniform_locations(hp->program, 11, kNames, loc);
    hp->viewport = loc[0];
    hp->cellPhysical = loc[1];
    hp->cellNative = loc[2];
    hp->uvScale = loc[3];
    hp->frameTexels = loc[4];
    hp->maskTexels = loc[5];
    hp->cellInvK = loc[6];
    hp->keepMaskAlpha = loc[7];
    hp->texLoc = loc[8];
    hp->maskLoc = loc[9];
    hp->destLoc = loc[10];
    p4gl_glUseProgram(hp->program);
    if (hp->texLoc >= 0) p4gl_glUniform1i(hp->texLoc, 0);
    if (hp->maskLoc >= 0) p4gl_glUniform1i(hp->maskLoc, 1);
    if (hp->destLoc >= 0) p4gl_glUniform1i(hp->destLoc, 2);
    return 1;
}

static void nb_halo_bind(uint32_t first)
{
    if (!sHaloVao) {
        p4gl_glGenVertexArrays(1, &sHaloVao);
        p4gl_glGenBuffers(1, &sHaloVbo);
        p4gl_glBindVertexArray(sHaloVao);
        for (GLuint i = 0; i < 4; i++) {
            p4gl_glEnableVertexAttribArray(i);
            p4gl_glVertexAttribDivisor(i, 1);
        }
    } else {
        p4gl_glBindVertexArray(sHaloVao);
    }
    p4gl_glBindBuffer(GL_ARRAY_BUFFER, sHaloVbo);
    if (sHaloBase != first) {
        const size_t base = (size_t)first * sizeof(FusedHalo);
        p4gl_glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, (GLsizei)sizeof(FusedHalo), (const void *)(base + offsetof(FusedHalo, rect)));
        p4gl_glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, (GLsizei)sizeof(FusedHalo), (const void *)(base + offsetof(FusedHalo, frameUV)));
        p4gl_glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, (GLsizei)sizeof(FusedHalo), (const void *)(base + offsetof(FusedHalo, maskUV)));
        p4gl_glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, (GLsizei)sizeof(FusedHalo), (const void *)(base + offsetof(FusedHalo, color)));
        sHaloBase = first;
    }
}

static void dest_snapshot_rect_unit(GLenum unit, int width, int height, const int rect[4])
{
    p4gl_glActiveTexture(unit);
    if (sDestTexture == 0) {
        p4gl_glGenTextures(1, &sDestTexture);
    }
    p4gl_glBindTexture(GL_TEXTURE_2D, sDestTexture);
    if (sDestW != width || sDestH != height) {
        p4gl_glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        p4gl_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        p4gl_glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        sDestW = width;
        sDestH = height;
    }
    p4gl_glCopyTexSubImage2D(GL_TEXTURE_2D, 0, rect[0], rect[1], rect[0], rect[1], rect[2], rect[3]);
    p4gl_glActiveTexture(GL_TEXTURE0);
}

/* Pending mask quad (waiting to see if the next draw is its matching FRAME 0x54 halo). */
static struct {
    int valid;
    P4GlStateSnap state;
    int layout, layoutKey, layoutCmd, modelFit, movieFit, scene;
    P4LayoutGroup group;
    P4Sky2Vertex verts[6];
    int32_t numVerts;
    GLenum mode;
    float bounds[4];
    float maskUV[4];
    float alpha;
    uint32_t maskRaster;
    int width, height, pw, ph;
} sPendMask;

/* Fused halo batch. */
static struct {
    int count;
    FusedHalo items[NB_MAX_HALOS];
    FusedHalo sorted[NB_MAX_HALOS];
    int levels[NB_MAX_HALOS];
    P4GlStateSnap frameState;
    P4GlStateSnap maskState;
    uint32_t frameRaster, maskRaster;
    int width, height, pw, ph, nw, nh;
    float uvScaleX, uvScaleY;
    float maskW, maskH;
} sHaloBatch;

/* Deferred single-quad open-batch table: slot 0 also handles 0x54 noise quads (mergeMode); when P4PC_IM2D_BATCH=1, up to NB_MAX_OPEN
 * batches stay open simultaneously so strictly disjoint HUD/UI quads can merge across texture/state switches without changing pixel order. */
#define NB_MAX_OPEN 8

typedef struct QuadBatch {
    int count;
    int isGsBlend;
    P4GlStateSnap state;
    int layout, layoutKey, layoutCmd, modelFit, movieFit, scene;
    P4LayoutGroup group;
    int width, height, pw, ph;
    float unionBox[4];
    P4Sky2Vertex verts[NB_MAX_QUADS * 6];
    float boxes[NB_MAX_QUADS][4];
} QuadBatch;

static QuadBatch sOpenBatches[NB_MAX_OPEN];
static int sOpenCount;

static int sInFlush;
static int32_t im2d_draw(GLenum mode, const P4Sky2Vertex *vertices, int32_t numVertices, const uint16_t *indices, int32_t numIndices);

static int nb_extract_planar_rect(GLenum mode, const P4Sky2Vertex *v, const uint16_t *indices, int32_t count, float bounds[4], float uv[4], float color[4])
{
    CellCandidate cand;
    float u0, v0, u1, v1;
    const P4Sky2Vertex *c0, *c1, *c2, *c3;

    if (!((mode == GL_TRIANGLES && count == 6) || ((mode == GL_TRIANGLE_STRIP || mode == GL_TRIANGLE_FAN) && count == 4))) return 0;
    if (!cell_rectangle(mode, v, indices, 0, &cand)) return 0;
    c0 = &v[cand.corner[0]]; /* TL */
    c1 = &v[cand.corner[1]]; /* TR */
    c2 = &v[cand.corner[2]]; /* BL */
    c3 = &v[cand.corner[3]]; /* BR */
    if (c0->z != c1->z || c0->z != c2->z || c0->z != c3->z) return 0;
    if (c0->r != c1->r || c0->r != c2->r || c0->r != c3->r ||
        c0->g != c1->g || c0->g != c2->g || c0->g != c3->g ||
        c0->b != c1->b || c0->b != c2->b || c0->b != c3->b ||
        c0->a != c1->a || c0->a != c2->a || c0->a != c3->a) return 0;
    if (c0->u != c2->u || c1->u != c3->u || c0->v != c1->v || c2->v != c3->v) return 0;
    {
        const float q0 = c0->recipZ > 0.0f ? c0->recipZ : 1.0f;
        const float q1 = c1->recipZ > 0.0f ? c1->recipZ : 1.0f;
        const float q2 = c2->recipZ > 0.0f ? c2->recipZ : 1.0f;
        const float q3 = c3->recipZ > 0.0f ? c3->recipZ : 1.0f;
        if (q0 != q1 || q0 != q2 || q0 != q3) return 0;
    }
    memcpy(bounds, cand.bounds, 4 * sizeof(float));
    u0 = c0->u; v0 = c0->v; u1 = c3->u; v1 = c3->v;
    uv[0] = u0; uv[1] = v0; uv[2] = u1; uv[3] = v1;
    color[0] = c0->r; color[1] = c0->g; color[2] = c0->b; color[3] = c0->a;
    return 1;
}

static int nb_box_overlaps_pad(const float a[4], const float b[4], float pad)
{
    return !(a[2] + pad <= b[0] || b[2] + pad <= a[0] || a[3] + pad <= b[1] || b[3] + pad <= a[1]);
}

static void nb_flush_quad_batch(void)
{
    P4GlStateSnap cur;
    int oL, oK, oC, oM, oMv, oS, nOpen;
    P4LayoutGroup oG;

    if (sOpenCount == 0) return;
    nOpen = sOpenCount;
    sOpenCount = 0;
    p4gl_state_save(&cur);
    oL = sLayout; oK = sLayoutKey; oC = sLayoutCommand; oM = sModelFit; oMv = sMovieFit; oS = sSceneDraw; oG = sGroup;
    for (int b = 0; b < nOpen; b++) {
        QuadBatch *qb = &sOpenBatches[b];
        const int count = qb->count;

        if (count <= 0) continue;
        qb->count = 0;
        p4gl_state_restore(&qb->state);
        sLayout = qb->layout; sLayoutKey = qb->layoutKey; sLayoutCommand = qb->layoutCmd;
        sModelFit = qb->modelFit; sMovieFit = qb->movieFit; sSceneDraw = qb->scene; sGroup = qb->group;
        im2d_draw(GL_TRIANGLES, qb->verts, count * 6, NULL, 0);
    }
    p4gl_state_restore(&cur);
    sLayout = oL; sLayoutKey = oK; sLayoutCommand = oC; sModelFit = oM; sMovieFit = oMv; sSceneDraw = oS; sGroup = oG;
}

static void nb_flush_pend_mask(void)
{
    P4GlStateSnap cur;
    int oL, oK, oC, oM, oMv, oS;
    P4LayoutGroup oG;

    if (!sPendMask.valid) return;
    sPendMask.valid = 0;
    /* Completely offscreen mask affects zero target pixels. */
    if (sPendMask.bounds[2] <= 0.0f || sPendMask.bounds[0] >= (float)sPendMask.width ||
        sPendMask.bounds[3] <= 0.0f || sPendMask.bounds[1] >= (float)sPendMask.height) {
        return;
    }
    p4gl_state_save(&cur);
    oL = sLayout; oK = sLayoutKey; oC = sLayoutCommand; oM = sModelFit; oMv = sMovieFit; oS = sSceneDraw; oG = sGroup;
    p4gl_state_restore(&sPendMask.state);
    sLayout = sPendMask.layout; sLayoutKey = sPendMask.layoutKey; sLayoutCommand = sPendMask.layoutCmd;
    sModelFit = sPendMask.modelFit; sMovieFit = sPendMask.movieFit; sSceneDraw = sPendMask.scene; sGroup = sPendMask.group;
    im2d_draw(sPendMask.mode, sPendMask.verts, sPendMask.numVerts, NULL, 0);
    p4gl_state_restore(&cur);
    sLayout = oL; sLayoutKey = oK; sLayoutCommand = oC; sModelFit = oM; sMovieFit = oMv; sSceneDraw = oS; sGroup = oG;
}

static void nb_flush_halo_batch(void)
{
    const int n = sHaloBatch.count;
    const int keepMaskAlpha = (sHaloBatch.frameState.frameMask & 0xff000000u) != 0u;
    int kind, maxLv = 0;
    HaloProgram *hp;
    /* file scope: a local array or snapshot would be zero- or pattern-filled by the auto-init builds (a memset the CRT guard lists by caller) */
    static P4GlStateSnap cur;
    static int lvFirst[NB_MAX_HALOS], lvCount[NB_MAX_HALOS];

    if (n == 0) return;
    sHaloBatch.count = 0;
    kind = p4gl_gl_blend_fetch() ? 0 : 1;
    if (!nb_halo_prog_ready(kind)) {
        if (kind == 1) return;
        p4gl_gl_blend_fetch_disable(); /* the driver offers the extension and refuses the shader: the copies serve from here on */
        kind = 1;
        if (!nb_halo_prog_ready(1)) return;
    }
    hp = &sHaloProgs[kind];
    p4gl_state_save(&cur);

    /* The frame raster on unit 0 (with the state its draws had) and the mask texture on unit 1. */
    p4gl_state_restore(&sHaloBatch.maskState);
    p4gl_glActiveTexture(GL_TEXTURE1);
    p4gl_texture_bind(sHaloBatch.maskRaster);
    p4gl_state_restore(&sHaloBatch.frameState);
    p4gl_glActiveTexture(GL_TEXTURE0);
    p4gl_texture_bind(sHaloBatch.frameRaster);
    p4gl_state_restore(&cur);

    p4gl_glDisable(GL_CULL_FACE);
    p4gl_depth_apply_values(0, 0);
    p4gl_glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    p4gl_glDisable(GL_BLEND);
    p4gl_glUseProgram(hp->program);
    if (hp->viewport >= 0) p4gl_glUniform2f(hp->viewport, (GLfloat)sHaloBatch.width, (GLfloat)sHaloBatch.height);
    if (hp->cellPhysical >= 0) p4gl_glUniform2f(hp->cellPhysical, (GLfloat)sHaloBatch.pw, (GLfloat)sHaloBatch.ph);
    if (hp->cellNative >= 0) p4gl_glUniform2f(hp->cellNative, (GLfloat)sHaloBatch.nw, (GLfloat)sHaloBatch.nh);
    if (hp->uvScale >= 0) p4gl_glUniform2f(hp->uvScale, sHaloBatch.uvScaleX, sHaloBatch.uvScaleY);
    if (hp->frameTexels >= 0) p4gl_glUniform2f(hp->frameTexels, (GLfloat)P4GL_FRAME_WIDTH, (GLfloat)P4GL_FRAME_HEIGHT);
    if (hp->maskTexels >= 0) p4gl_glUniform2f(hp->maskTexels, sHaloBatch.maskW, sHaloBatch.maskH);
    if (hp->cellInvK >= 0) p4gl_glUniform2f(hp->cellInvK, (GLfloat)sHaloBatch.nw / (GLfloat)sHaloBatch.pw, (GLfloat)sHaloBatch.nh / (GLfloat)sHaloBatch.ph);
    if (hp->keepMaskAlpha >= 0) p4gl_glUniform1i(hp->keepMaskAlpha, keepMaskAlpha);

    /* The levels: all halos of one level are pairwise disjoint, and every overlapping pair (j < i) has level[j] < level[i], so the pixels both cover are drawn in the game's order. */
    for (int i = 0; i < n; i++) {
        int lv = 0;
        for (int j = 0; j < i; j++) {
            if (nb_box_overlaps(sHaloBatch.items[j].rect, sHaloBatch.items[i].rect) && sHaloBatch.levels[j] + 1 > lv) {
                lv = sHaloBatch.levels[j] + 1;
            }
        }
        sHaloBatch.levels[i] = lv;
        if (lv > maxLv) maxLv = lv;
    }
    {
        int outIdx = 0;

        for (int lv = 0; lv <= maxLv; lv++) {
            lvFirst[lv] = outIdx;
            for (int i = 0; i < n; i++) {
                if (sHaloBatch.levels[i] == lv) sHaloBatch.sorted[outIdx++] = sHaloBatch.items[i];
            }
            lvCount[lv] = outIdx - lvFirst[lv];
        }
    }
    nb_halo_bind(0);
    p4gl_glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)((size_t)n * sizeof(FusedHalo)), sHaloBatch.sorted, GL_STREAM_DRAW);

    for (int lv = 0; lv <= maxLv; lv++) {
        if (lvCount[lv] <= 0) continue;
        if (kind == 1) {
            /* The union of the level's rectangles in target pixels (GL rows, bottom up), one copy of it. */
            float loX = 1e9f, loY = 1e9f, hiX = -1e9f, hiY = -1e9f;
            const float sx = (float)sHaloBatch.pw / (float)sHaloBatch.width;
            const float sy = (float)sHaloBatch.ph / (float)sHaloBatch.height;
            const float m = (float)(2 + (sHaloBatch.pw > sHaloBatch.nw ? sHaloBatch.pw / sHaloBatch.nw : 1));
            float x0, x1, y0, y1;
            int rect[4];

            for (int k = 0; k < lvCount[lv]; k++) {
                const float *r = sHaloBatch.sorted[lvFirst[lv] + k].rect;
                if (r[0] < loX) loX = r[0];
                if (r[1] < loY) loY = r[1];
                if (r[2] > hiX) hiX = r[2];
                if (r[3] > hiY) hiY = r[3];
            }
            x0 = loX * sx - m;
            x1 = hiX * sx + m;
            y0 = (float)sHaloBatch.ph - hiY * sy - m;
            y1 = (float)sHaloBatch.ph - loY * sy + m;
            if (x0 < 0.0f) x0 = 0.0f;
            if (x1 > (float)sHaloBatch.pw) x1 = (float)sHaloBatch.pw;
            if (y0 < 0.0f) y0 = 0.0f;
            if (y1 > (float)sHaloBatch.ph) y1 = (float)sHaloBatch.ph;
            rect[0] = (int)x0;
            rect[1] = (int)y0;
            rect[2] = (int)(x1 + 0.9999f) - rect[0];
            rect[3] = (int)(y1 + 0.9999f) - rect[1];
            if (rect[2] > 0 && rect[3] > 0) {
                dest_snapshot_rect_unit(GL_TEXTURE2, sHaloBatch.pw, sHaloBatch.ph, rect);
            }
        }
        nb_halo_bind((uint32_t)lvFirst[lv]);
        p4gl_glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, lvCount[lv]);
    }
    p4gl_frame_mask_restore();
    p4gl_depth_restore();
}

void p4gl_im2d_flush(void)
{
    if (sInFlush) return;
    if (sOpenCount == 0 && !sPendMask.valid && sHaloBatch.count == 0) return;
    sInFlush = 1;
    nb_flush_quad_batch();
    nb_flush_halo_batch();
    nb_flush_pend_mask();
    sInFlush = 0;
}

static int nb_state_same(const P4GlStateSnap *a, const P4GlStateSnap *b)
{
    if (a->skyAlpha1 != b->skyAlpha1 || a->skyTest1 != b->skyTest1 || a->frameMask != b->frameMask ||
        a->clampOverride != b->clampOverride || (a->clampOverride && a->clampValue != b->clampValue) ||
        a->rsHit != b->rsHit) return 0;
    for (int i = 0; i < 29; i++) {
        if (a->rs[i] != b->rs[i]) return 0;
    }
    return 1;
}

/* Whether the blends the GS floors (Cd + ((Cs - Cd) * A >> 7) in whole 8-bit steps) are computed in the fragment shader as the GS does them instead of by the GL blend, which
 * rounds. On unless P4PC_GS_BLEND=0 (A/B captures). */
static int exact_blend_on(void)
{
    static int v = -1;

    if (v < 0) {
        v = p4gl_gl_feature("P4PC_GS_BLEND");
    }
    return v;
}

/* The exact ADD/SUB without a read of the frame buffer (0x48 / 0x42 / 0x68 / 0x62): on with the exact blend, P4PC_GS_BLEND_IM2D_ZF=0 off (A/B captures). On Android it is OFF
 * unless P4PC_GS_BLEND_IM2D_ZF=1 (the GL blend of v0.1.5.3 draws these): v0.1.6 drew a faint grid of rectangular tiles in the Persona birth background and some battle effects on
 * an Adreno 619 (public issue 38; the Adreno 650 of the S20+ draws none), and no phone GPU other than the 650 has been checked. The shader writes ADD's product a quarter step
 * high and the SUB colour that a start-up probe (probe_zf_blend in p4gl_gl.c: the issue-38 tile case on the driver itself) found exact, or the zero-fetch path is off where none is.
 * The SUB written a quarter step high (before the probe) was a step low on a driver whose blend floors the sum, which is the likely cause of the tiles (8 x 7 SUB 0x42 tiles). No
 * Adreno 619 has confirmed it: re-enable per GPU once proven (DIV-RENDER-ZF-ANDROID). */
static int im2d_exact_zf_on(void)
{
    static int v = -1;
    if (v < 0) {
#ifdef __ANDROID__
        v = exact_blend_on() && p4gl_gl_opt_in("P4PC_GS_BLEND_IM2D_ZF") && p4gl_gl_zf_usable();
#else
        v = exact_blend_on() && p4gl_gl_feature("P4PC_GS_BLEND_IM2D_ZF") && p4gl_gl_zf_usable();
#endif
    }
    return v;
}

static int im2d_exact_ex_on(void)
{
    static int v = -1;
    if (v < 0) v = exact_blend_on() && p4gl_gl_opt_in("P4PC_GS_BLEND_IM2D_EX");
    return v;
}

static int im2d_exact_over_on(void)
{
    static int v = -1;
    if (v < 0) v = exact_blend_on() && p4gl_gl_opt_in("P4PC_GS_BLEND_IM2D_OVER");
    return v;
}

/* Returns 1 when every fragment of an Im2D draw has GS alpha 128 (opaque), so 0x44 OVER(As) == Cs and needs no fetch. */
static int im2d_all_opaque(const P4Sky2Vertex *vertices, int32_t numVertices, const ImTextureState *texture)
{
    if (texture->textured == 1) {
        const uint32_t raster = p4gl_render_state(P4GL_RS_TEXTURERASTER);
        unsigned tlo = 0, thi = 0;
        if (texture->border != 0 || p4gl_texture_samples_border() || raster == 0 ||
            !p4gl_raster_alpha_range((const P4RwRaster *)P4_G2H(raster), &tlo, &thi) || tlo < 255u) {
            return 0;
        }
    }
    for (int32_t i = 0; i < numVertices; i++) {
        if (vertices[i].a < 254.5f) return 0;
    }
    return 1;
}

/* Sets sGsBlend / sGsZf / sGsFix / sGsFetch and, for copy-path blends, the target pixel rectangle rect[4]. */
static void im2d_gs_blend(const P4Sky2Vertex *vertices, int32_t numVertices, int line, int width, int height, int pw, int ph,
                          const float canvas[4], int cellMargin, const ImTextureState *texture, int rect[4])
{
    float lo[2] = {1e9f, 1e9f}, hi[2] = {-1e9f, -1e9f};
    const uint32_t alphaRaw = p4gl_sky_alpha_raw();
    const uint32_t reg = alphaRaw & 0xffu;
    const int fix = (int)((alphaRaw >> 24) & 0xffu);

    sGsBlend = 0;
    sGsZf = 0;
    sGsFix = fix;
    sGsFetch = 0;
    if (!exact_blend_on() || line || numVertices < 3) return;
    if ((p4gl_frame_mask_get() & 0xffffffu) == 0xffffffu) return;

    /* 1. Zero-fetch exact ADD / SUB (0x48, 0x42, 0x68, 0x62): 100% exact on every GPU via GL_ONE, GL_ONE. */
    if (im2d_exact_zf_on()) {
        if (reg == 0x48u) { sGsZf = 1; return; }
        if (reg == 0x42u) { sGsZf = 2; return; }
        if (reg == 0x68u && fix != 0 && fix != 128) { sGsZf = 3; return; }
        if (reg == 0x62u && fix != 0 && fix != 128) { sGsZf = 4; return; }
    }

    /* 2. Destination-dependent modes (0x54 always when exact_blend_on; 0x58/0x52/0x64 under IM2D_EX; 0x44 under IM2D_OVER). */
    if (reg == 0x54u) {
        sGsBlend = 2;
    } else if (im2d_exact_ex_on() && reg == 0x58u) {
        sGsBlend = 4;
    } else if (im2d_exact_ex_on() && reg == 0x52u) {
        sGsBlend = 5;
    } else if (im2d_exact_ex_on() && reg == 0x64u && fix != 0 && fix != 128) {
        sGsBlend = 3;
    } else if (im2d_exact_over_on() && reg == 0x44u && p4gl_gl_blend_fetch() && !p4gl_sky_date() && !im2d_all_opaque(vertices, numVertices, texture)) {
        sGsBlend = 1;
    } else {
        return;
    }

    if (p4gl_gl_blend_fetch() && !p4gl_sky_date()) {
        const int wantKind = (sGsBlend == 2) ? 1 : 3;
        ImProgram *probe = (wantKind == 1) ? &sFetchProgs[0] : &sFetchFullProgs[0];
        if (probe->program == 0 && !build_variant_program(probe, 0, 0, 0, 0, wantKind)) {
            p4gl_gl_blend_fetch_disable(); /* the driver offers the extension and refuses the shader: the copies serve from here on */
        }
        if (p4gl_gl_blend_fetch()) {
            sGsFetch = (sGsBlend == 2) ? 1 : 2;
            return;
        }
    }
    if (sGsBlend == 1) {
        sGsBlend = 0; /* 0x44 OVER(As) uses fetch only (avoid copying for overlapping multi-quad UI batches) */
        return;
    }
    for (int32_t i = 0; i < numVertices; i++) {
        const float gx = (float)(int)(vertices[i].x * 16.0f - (vertices[i].x < 0.0f ? 0.9999f : 0.0f)) / 16.0f;
        const float gy = (float)(int)(vertices[i].y * 16.0f - (vertices[i].y < 0.0f ? 0.9999f : 0.0f)) / 16.0f;
        float nx = (gx + 0.5f) / (float)width * 2.0f - 1.0f, ny = 1.0f - (gy + 0.5f) / (float)height * 2.0f;

        nx = (nx * canvas[0] + canvas[2]) * 0.5f + 0.5f;
        ny = (ny * canvas[1] + canvas[3]) * 0.5f + 0.5f;
        lo[0] = nx < lo[0] ? nx : lo[0];
        hi[0] = nx > hi[0] ? nx : hi[0];
        lo[1] = ny < lo[1] ? ny : lo[1];
        hi[1] = ny > hi[1] ? ny : hi[1];
    }
    {
        const float m = (float)(2 + cellMargin);
        float x0 = lo[0] * (float)pw - m, x1 = hi[0] * (float)pw + m, y0 = lo[1] * (float)ph - m, y1 = hi[1] * (float)ph + m;

        x0 = x0 < 0.0f ? 0.0f : x0 > (float)pw ? (float)pw : x0;
        x1 = x1 < 0.0f ? 0.0f : x1 > (float)pw ? (float)pw : x1;
        y0 = y0 < 0.0f ? 0.0f : y0 > (float)ph ? (float)ph : y0;
        y1 = y1 < 0.0f ? 0.0f : y1 > (float)ph ? (float)ph : y1;
        rect[0] = (int)x0;
        rect[1] = (int)y0;
        rect[2] = (int)(x1 + 0.9999f) - rect[0];
        rect[3] = (int)(y1 + 0.9999f) - rect[1];
        if (rect[2] <= 0 || rect[3] <= 0) sGsBlend = 0; /* the draw reaches no pixel of the target */
    }
}

/* P4PC_GS_LOG=<first flip>,<last flip>: one line per Im2D draw of those presented frames, in the terms of the PCSX2 GS-dump draw list (the retail
 * draw list): the primitive, the screen box of its vertices, z, the texture (a frame raster, or the raster's address), the raw ALPHA_1 and TEST_1 values the game
 * set, the Z test / write state and the frame mask, so that a scene's post-processing passes can be matched against the PCSX2 GS dump of the same scene. */
static void im2d_gs_log(GLenum mode, const P4Sky2Vertex *v, int32_t n)
{
    float box[4] = { 1e9f, 1e9f, -1e9f, -1e9f };
    float rgba[4];
    uint32_t tex;
    int32_t i;

    if (!p4gl_gs_log_on() || v == NULL) {
        return;
    }
    for (i = 0; i < n && i < 64; i++) {
        if (v[i].x < box[0]) box[0] = v[i].x;
        if (v[i].x > box[2]) box[2] = v[i].x;
        if (v[i].y < box[1]) box[1] = v[i].y;
        if (v[i].y > box[3]) box[3] = v[i].y;
    }
    rgba[0] = v[0].r; rgba[1] = v[0].g; rgba[2] = v[0].b; rgba[3] = v[0].a;
    tex = p4gl_render_state(P4GL_RS_TEXTURERASTER);
    p4gl_gs_log_draw("im2d", (unsigned)mode, (int)n, box, (uint32_t)(int32_t)v[0].z, rgba, tex, p4gl_sky_alpha_raw(), p4gl_sky_test_raw(),
                     (unsigned)p4gl_render_state_or(P4GL_RS_ZTESTENABLE, 1u), (unsigned)p4gl_render_state_or(P4GL_RS_ZWRITEENABLE, 1u));
}

/* Each line instance reads both endpoints from the original VBO. Only a genuinely indexed
 * multi-line draw needs a gather; a single indexed line uses two offsets without copying. */
static int im2d_line_layout(GLenum mode, const P4Sky2Vertex **vertices, int32_t *count,
                           const uint16_t *indices, int32_t numIndices)
{
    static const GLint sizes[4] = {3, 4, 2, 1};
    static const size_t offsets[4] = {
        offsetof(P4Sky2Vertex, x), offsetof(P4Sky2Vertex, r),
        offsetof(P4Sky2Vertex, u), offsetof(P4Sky2Vertex, recipZ)
    };
    size_t first = 0, next = sizeof(P4Sky2Vertex);
    GLsizei stride = (GLsizei)sizeof(P4Sky2Vertex) * (mode == GL_LINES ? 2 : 1);

    if (indices != NULL && numIndices == 2) {
        first = (size_t)indices[0] * sizeof(P4Sky2Vertex);
        next = (size_t)indices[1] * sizeof(P4Sky2Vertex);
    } else if (indices != NULL) {
        if ((size_t)numIndices > sLineCapacity) {
            size_t capacity = sLineCapacity != 0 ? sLineCapacity : 64;
            P4Sky2Vertex *grown;

            while (capacity < (size_t)numIndices) capacity *= 2;
            grown = realloc(sLineVertices, capacity * sizeof *grown);
            if (grown == NULL) return 0;
            sLineVertices = grown;
            sLineCapacity = capacity;
        }
        for (int32_t i = 0; i < numIndices; i++) sLineVertices[i] = (*vertices)[indices[i]];
        *vertices = sLineVertices;
        *count = numIndices;
    }
    p4gl_glBindVertexArray(sLineVao);
    p4gl_glBindBuffer(GL_ARRAY_BUFFER, sVbo);
    for (GLuint attribute = 0; attribute < 4; attribute++) {
        p4gl_glVertexAttribPointer(attribute, sizes[attribute], GL_FLOAT, GL_FALSE, stride,
                                  (const void *)(first + offsets[attribute]));
        p4gl_glVertexAttribPointer(attribute + 4, sizes[attribute], GL_FLOAT, GL_FALSE, stride,
                                  (const void *)(next + offsets[attribute]));
    }
    return 1;
}

static int im2d_material(int width, int height, int pw, int ph, int nw, int nh, const float canvas[4],
                        const float bounds[4], int clip, int line, int cells,
                        int alphaFunc, float alphaRef, const ImTextureState *texture)
{
    if (!select_program(p4gl_sky_date() != 0 || (sGsBlend && !sGsFetch), line, clip, cells)) return 0;
    p4gl_glUseProgram(sProgram);
    p4gl_glUniform2f(sViewportLocation, (GLfloat)width, (GLfloat)height);
    p4gl_glUniform4f(sCanvasLocation, canvas[0], canvas[1], canvas[2], canvas[3]);
    if (cells) {
        p4gl_glUniform2f(sCellPhysicalLocation, (GLfloat)pw, (GLfloat)ph);
        p4gl_glUniform2f(sCellNativeLocation, (GLfloat)nw, (GLfloat)nh);
        if (cells >= 3 && sXInt) {
            p4gl_glUniform2f(sCellInvKLocation, 1.0f / (GLfloat)sXK[0], 1.0f / (GLfloat)sXK[1]);
        }
    } else {
        p4gl_glUniform2f(sPixelDensityLocation, (float)pw / width * canvas[0],
                        (float)ph / height * canvas[1]);
    }
    if (clip) p4gl_glUniform4f(sCanvasClipLocation, bounds[0], bounds[1], bounds[2], bounds[3]);
    if (line) {
        p4gl_glUniform2f(sLinePixelScaleLocation, (GLfloat)width / pw, (GLfloat)height / ph);
        p4gl_glUniform1i(sLineABELocation, p4gl_render_state_or(P4GL_RS_VERTEXALPHAENABLE, 0u) != 0u);
    }
    p4gl_glUniform1i(sTexturedLocation, texture->textured);
    p4gl_glUniform1i(sBorderLocation, texture->border);
    if (sSharpLocation >= 0) p4gl_glUniform1i(sSharpLocation, texture->textured && !texture->border && !texture->nearest ? sHudSharpDraw : 0);
    if (sUvClampLocation >= 0) p4gl_glUniform1i(sUvClampLocation, sHudUvClamp && texture->textured);
    if (texture->textured) {
        p4gl_glUniform2f(sVirtualTextureSizeLocation, texture->virtualWidth, texture->virtualHeight);
        p4gl_glUniform2f(sUvScaleLocation, texture->uvScaleX, texture->uvScaleY);
    }
    if (cells) p4gl_glUniform1i(sCellContinuousUVLocation, texture->continuous);
    if (p4gl_sky_date()) p4gl_glUniform1i(sDateLocation, p4gl_sky_date());
    else if (sGsBlend && !sGsFetch) p4gl_glUniform1i(sDateLocation, 0);
    if (sGsBlendLocation >= 0) p4gl_glUniform1i(sGsBlendLocation, sGsBlend);
    if (sGsZfLocation >= 0) p4gl_glUniform1i(sGsZfLocation, sGsZf);
    if (sGsFixLocation >= 0) p4gl_glUniform1i(sGsFixLocation, sGsFix);
    p4gl_glUniform1i(sAlphaFuncLocation, alphaFunc);
    p4gl_glUniform1f(sAlphaRefLocation, alphaRef);
    p4gl_glUniform1i(sAlphaInvertLocation, 0);
    return 1;
}

/* Whether every vertex has alpha 0 (the Z-only clip quads of the dungeon map: see the alpha test comment in im2d_draw). */
static int im2d_alpha_all_zero(const P4Sky2Vertex *vertices, int32_t numVertices)
{
    for (int32_t i = 0; i < numVertices; i++) {
        if (vertices[i].a >= 0.5f) return 0;
    }
    return numVertices > 0;
}

/* Alpha-test pass culling for UI draws (p4gl_passcull.h; the atomic draw does the same in p4gl_atomic.c). Under AFAIL = FB_ONLY / RGB_ONLY a draw is two draws: the
 * passing fragments and the failing ones. Most of the game's HUD sprites use ATST NEVER, so their first draw discards every fragment; others have vertex and texture
 * alpha that cannot reach the threshold or cannot fall below it. Returns bit 0: the first draw covers nothing, bit 1: the second covers nothing. When one is left,
 * its test cannot discard anything either, so the caller draws it with the alpha function off (one draw, no inversion uniforms). P4PC_PASSCULL=0 keeps both draws.
 * NEVER holds for every draw; the bounds need plain geometry (no AA line coverage, no cell transport) and a texture whose alpha range is known. */
static unsigned im2d_pass_cull(int32_t func, float ref, int line, int cells, const P4Sky2Vertex *v, int32_t numVertices, const uint16_t *indices,
                               int32_t numIndices, const ImTextureState *texture)
{
    static int enabled = -1;
    float lo = 1e9f, hi = -1e9f;
    unsigned tlo = 255, thi = 255;

    if (enabled < 0) {
        enabled = p4gl_gl_feature("P4PC_PASSCULL");
    }
    if (!enabled) {
        return 0u;
    }
    if (func == 8) {
        return 1u; /* NEVER: the first pass discards every fragment */
    }
    if (line || cells || numVertices <= 0) {
        return 0u;
    }
    for (int32_t i = 0, n = indices != NULL ? numIndices : numVertices; i < n; i++) {
        const float a = indices != NULL ? v[indices[i]].a : v[i].a;

        lo = a < lo ? a : lo;
        hi = a > hi ? a : hi;
    }
    if (!(lo >= 0.0f && hi <= 255.0f)) {
        return 0u; /* NaN or a colour outside the byte range: not bounded */
    }
    if (texture->textured) {
        const uint32_t raster = p4gl_render_state(P4GL_RS_TEXTURERASTER);

        if (texture->textured != 1 || texture->border != 0 || p4gl_texture_samples_border() || raster == 0
            || !p4gl_raster_alpha_range((const P4RwRaster *)P4_G2H(raster), &tlo, &thi)) {
            return 0u;
        }
    }
    {
        const unsigned vlo = (unsigned)lo; /* lo >= 0: truncation is the floor, and the bound only has to be no larger */
        unsigned vhi = (unsigned)hi;

        if ((float)vhi < hi) {
            vhi++; /* the ceiling (hi <= 255) */
        }
        return p4gl_alpha_pass_cull(func, ref, vlo, vhi, 1.0f, tlo, thi);
    }
}

/* video.hud_filter = smooth | sharp: where a draw's edges fall. The vertex shader puts a GS vertex at an integer coordinate on a pixel centre (+ 0.5), which is exact at the native
 * size: the cells whose centre a rectangle covers are x0 .. x1 - 1 and GL rasterizes the same pixels. Drawn continuously at the physical size the same rectangle starts half a cell
 * to the right and down of where the pixel mode's cells start (public issue 40: the title's letterbox bars stopped a row and a column short of the picture, a pixel or more at 1080p).
 * A cell is the region [i, i + 1) of the canvas, so a continuous draw takes every vertex half a canvas unit up and left, which for an integer rectangle covers exactly the pixel mode's
 * cells; the texture coordinates move by the draw's own gradient over the same half unit, so the content stays where the pixel mode samples it (a cell centre at vertex coordinate i). The
 * draw becomes a triangle list with its own vertices per triangle (a vertex shared by triangles of different gradients would otherwise be moved twice). A draw whose perspective term differs
 * within a triangle keeps the old placement. */
static const P4Sky2Vertex *hud_edges_vertices(GLenum mode, const P4Sky2Vertex *vertices, int32_t numVertices, const uint16_t *indices, int32_t numIndices, int textured,
                                              int32_t *outCount)
{
    static P4Sky2Vertex *copy;
    static int32_t capacity;
    const int32_t count = indices != NULL ? numIndices : numVertices;
    int32_t triangles, out = 0;

    if (mode == GL_TRIANGLES) triangles = count / 3;
    else if (mode == GL_TRIANGLE_STRIP || mode == GL_TRIANGLE_FAN) triangles = count - 2;
    else return NULL;
    if (triangles <= 0 || triangles > (INT32_MAX / 3) - 1) return NULL;
    if (triangles * 3 > capacity) {
        P4Sky2Vertex *grown = (P4Sky2Vertex *)realloc(copy, (size_t)triangles * 3 * sizeof *copy);

        if (grown == NULL) return NULL;
        copy = grown;
        capacity = triangles * 3;
    }
    for (int32_t t = 0; t < triangles; t++) {
        int32_t at[3] = {3 * t, 3 * t + 1, 3 * t + 2};
        P4Sky2Vertex *v = copy + out;
        float du = 0.0f, dv = 0.0f;

        if (mode == GL_TRIANGLE_STRIP) { at[0] = t; at[1] = t + 1; at[2] = t + 2; }
        else if (mode == GL_TRIANGLE_FAN) { at[0] = 0; at[1] = t + 1; at[2] = t + 2; }
        for (int i = 0; i < 3; i++) {
            const int32_t index = indices != NULL ? (int32_t)indices[at[i]] : at[i];

            if (index < 0 || index >= numVertices) return NULL;
            v[i] = vertices[index];
        }
        if (textured) {
            const float q = v[0].recipZ;
            const float e1x = v[1].x - v[0].x, e1y = v[1].y - v[0].y, e2x = v[2].x - v[0].x, e2y = v[2].y - v[0].y;
            const float det = e1x * e2y - e1y * e2x;

            if (v[1].recipZ != q || v[2].recipZ != q) return NULL;
            if (det > 1e-6f || det < -1e-6f) {
                const float u1 = v[1].u - v[0].u, u2 = v[2].u - v[0].u, w1 = v[1].v - v[0].v, w2 = v[2].v - v[0].v;

                du = ((u1 * e2y - u2 * e1y) + (u2 * e1x - u1 * e2x)) / det; /* du/dx + du/dy */
                dv = ((w1 * e2y - w2 * e1y) + (w2 * e1x - w1 * e2x)) / det;
            }
        }
        if (textured) {
            /* the triangle's own texture-coordinate bounds, for the shader's clamp (the normal words of an Im2D vertex are unused): the quads of the game are two triangles that
             * each span the rectangle, and the shifted coordinates of the top and left edges must not run beyond them */
            const float lo_u = fminf(v[0].u, fminf(v[1].u, v[2].u)), hi_u = fmaxf(v[0].u, fmaxf(v[1].u, v[2].u));
            const float lo_v = fminf(v[0].v, fminf(v[1].v, v[2].v)), hi_v = fmaxf(v[0].v, fmaxf(v[1].v, v[2].v));

            for (int i = 0; i < 3; i++) {
                v[i].nx = lo_u;
                v[i].ny = lo_v;
                v[i].nz = hi_u;
                v[i].pad2 = hi_v;
            }
        }
        for (int i = 0; i < 3; i++) {
            v[i].x -= 0.5f;
            v[i].y -= 0.5f;
            v[i].u -= 0.5f * du;
            v[i].v -= 0.5f * dv;
        }
        out += 3;
    }
    *outCount = out;
    return copy;
}

/* Upload once, then replay the same source-ordered runs for AFAIL. No GS log,
 * skip identity, DATE snapshot, or alpha-failure ordering is split by transport. */
static int32_t im2d_draw(GLenum mode, const P4Sky2Vertex *vertices, int32_t numVertices,
                         const uint16_t *indices, int32_t numIndices)
{
    int width = 0, height = 0, pw, ph, nw, nh;
    int fbOnly, ateOff, zWrite, cells = 0, ok = 1;
    int32_t fbFunc = 0;
    float fbRef = 0.0f;
    const int line = mode == GL_LINES || mode == GL_LINE_STRIP;
    const int32_t count = indices != NULL ? numIndices : numVertices;
    const int32_t lineCount = line ? (mode == GL_LINES ? count / 2 : count - 1) : 0;
    const P4Sky2Vertex *uploadVertices = vertices;
    int32_t uploadCount = numVertices;
    float canvas[4], bounds[4];
    int clip;
    ImTextureState texture;
    unsigned configured = 0, inverted = 0, cull;
    int prepared = 0;
    int current = -1, single, materialDone = 0;
    int gsRect[4] = {0, 0, 0, 0};

    /* The VBO and destination-alpha copy are refreshed by each actual draw. Nothing here
     * advances guest state; texture uploads and camera/target lifetimes are handled outside. */
    if (!p4gl_gl_prepare_draw()) {
        return 1;
    }
    if (p4gl_profile_pass != NULL) {
        const uint32_t raster = p4gl_render_state(P4GL_RS_TEXTURERASTER);
        p4gl_profile_pass(sMovieFit >= 0 ? P4GL_PROFILE_MOVIE :
            raster != 0 && p4gl_raster_is_frame(P4_G2H(raster)) ? P4GL_PROFILE_FEEDBACK : P4GL_PROFILE_UI);
    }
    if (!im2d_init() || !p4gl_target_size(&width, &height)) return 0;
    im2d_gs_log(mode, vertices, numVertices);
    if (p4gl_gs_skip()) return 1;
    if (line && lineCount <= 0) return 1;
    if (p4gl_drawlog_wanted()) { /* the box and colour are for the log only (p4gl_drawlog returns 1 at once for a draw it does not log) */
        float bb[4] = {1e9f, 1e9f, -1e9f, -1e9f}, color[4];
        for (int32_t i = 0; i < numVertices; i++) {
            if (vertices[i].x < bb[0]) bb[0] = vertices[i].x;
            if (vertices[i].y < bb[1]) bb[1] = vertices[i].y;
            if (vertices[i].x > bb[2]) bb[2] = vertices[i].x;
            if (vertices[i].y > bb[3]) bb[3] = vertices[i].y;
        }
        color[0] = vertices[numVertices - 1].r; color[1] = vertices[numVertices - 1].g;
        color[2] = vertices[numVertices - 1].b; color[3] = vertices[numVertices - 1].a;
        if (!p4gl_drawlog("im2d", (int)mode, count, bb, color, NULL)) return 1;
    }
    frame_uv_log(vertices, numVertices);
    uploadVertices = vertices;
    clip = im2d_canvas(vertices, numVertices, width, height, canvas, bounds);
    if (p4gl_aspect_width() != 1.0f) {
        layout_log(sLastLayout, clip, vertices, numVertices, p4gl_render_state(P4GL_RS_TEXTURERASTER), canvas, bounds);
        if (width == 640 && height == 448 && !(sTargetOverrideW > 0 && sTargetOverrideH > 0) && sMovieFit < 0)
            group_trace_draw(mode, vertices, numVertices, indices, numIndices, sLastLayout, clip, canvas, bounds, p4gl_render_state(P4GL_RS_TEXTURERASTER));
    }
    if (sLastLayout == P4GL_LAYOUT_TV && width == 640 && height == 448) { /* line draws too: the frame's outline strips */
        vertices = tv_warp_vertices(vertices, numVertices);
        uploadVertices = vertices;
    }
    if (sLastLayout == P4GL_LAYOUT_PARTY && width == 640 && height == 448) {
        vertices = party_warp_vertices(vertices, numVertices);
        uploadVertices = vertices;
    }
    if (sLastLayout == P4GL_LAYOUT_BOX && width == 640 && height == 448) {
        vertices = box_warp_vertices(vertices, numVertices);
        uploadVertices = vertices;
    }
    pw = width; ph = height;
    p4gl_target_pixel_size(&pw, &ph);
    nw = width; nh = height;
    if (!(sTargetOverrideW > 0 && sTargetOverrideH > 0) && width == 640 && height == 448)
        nw = (int)p4gl_aspect_native_width();
    if (width == 640 && height == 448 && !(sTargetOverrideW > 0 && sTargetOverrideH > 0)) {
        im2d_prewarm(pw, ph, nw, nh);
    }
    /* a movie's cubic filter and the fill backdrop's blur are shader work on the continuous program, also where the target is the native grid (a zoomed or stretched picture, a backdrop) */
    sHudSharpDraw = sMovieFit >= 0 && !line ? (sMovieBlur ? 3 : sMovieFilter == P4CFG_MOVIE_FILTER_CUBIC ? 2 : 0) : 0;
    sHudUvClamp = 0;
    if (!line && (pw != nw || ph != nh || (sMovieFit == P4CFG_MOVIE_CROP && sMovieFilter != P4CFG_MOVIE_FILTER_PIXEL))) {
        int smooth = 0;
        if (!im2d_prepare_texture(&texture)) return 0;
        prepared = 1;
        /* video.hud_filter = smooth | sharp: the interface of the 640x448 canvas is drawn continuously at the physical size (the game's own sampler and coverage) instead of
         * through the exact GS cells. A copy of the frame or the camera (afterimage, haze, blur) keeps the cells: it is an effect, not interface; so does a draw of the scene's own
         * ordering-table queues (sSceneDraw: glows, fog and noise strips). A movie keeps its path.
         * No effect where the target is the native grid (this branch is not taken). */
        if (width == 640 && height == 448 && !(sTargetOverrideW > 0 && sTargetOverrideH > 0) && !texture.continuous && !(sSceneDraw & SCENE_DRAW) &&
            (sMovieFit < 0 ? p4cfg_video()->hudFilter != P4CFG_HUD_PIXEL : sMovieFilter != P4CFG_MOVIE_FILTER_PIXEL)) {
            /* A movie (sMovieFit >= 0) takes this path with video.movie_filter = smooth | cubic, and the blurred backdrop of movie_fit = fill always. */
            smooth = 1;
            if (sMovieFit >= P4CFG_MOVIE_ZOOM) { /* a continuous draw puts the cells' own edges on the target's: the zoom/stretch canvas needs no half-cell terms (without it the target's last column was left uncovered) */
                canvas[2] -= sMovieCanvasAdj[0];
                canvas[3] -= sMovieCanvasAdj[1];
            }
            sHudSharpDraw = sMovieFit >= 0 ? (sMovieBlur ? 3 : sMovieFilter == P4CFG_MOVIE_FILTER_CUBIC ? 2 : 0) : p4cfg_video()->hudFilter == P4CFG_HUD_SHARP;
            {
                int32_t shifted = 0;
                const P4Sky2Vertex *edges = hud_edges_vertices(mode, vertices, numVertices, indices, numIndices, texture.textured != 0, &shifted);

                if (edges != NULL) { /* the cells' own edges, not half a cell to the right and down of them */
                    sHudUvClamp = texture.textured != 0;
                    vertices = edges;
                    uploadVertices = edges;
                    numVertices = uploadCount = shifted;
                    indices = NULL;
                    numIndices = 0;
                    mode = GL_TRIANGLES;
                }
            }
        }
        if (!smooth) {
            im2d_exact_context(width, height, pw, ph, nw, nh, canvas, bounds, clip, &texture);
            cells = cell_build(mode, vertices, indices, (uint32_t)count);
            if (cells < 0) return 0;
        }
        if (sStatOn < 0) sStatOn = p4gl_gl_opt_in("P4PC_IM2D_CELLSTATS");
        if (cells && sStatOn && ++sStatDraws % 4000u == 0) {
            fprintf(stderr, "p4gl: im2d cells (rects, Mpx): tri-runs %llu | kind1 %llu %.2f kind2 %llu %.2f kind3 %llu %.2f kind4 %llu %.2f | a %llu %.2f b? %llu %.2f c %llu %.2f d-flat %llu %.2f dv %llu %.2f d-nearest %llu %.2f d-linear %llu %.2f d-cont %llu %.2f\n",
                    sStatCount[0], sStatCount[1], sStatArea[1] * 1e-6, sStatCount[2], sStatArea[2] * 1e-6, sStatCount[3], sStatArea[3] * 1e-6, sStatCount[4], sStatArea[4] * 1e-6,
                    sStatCount[8], sStatArea[8] * 1e-6, sStatCount[9], sStatArea[9] * 1e-6, sStatCount[10], sStatArea[10] * 1e-6, sStatCount[11], sStatArea[11] * 1e-6,
                    sStatCount[12], sStatArea[12] * 1e-6, sStatCount[13], sStatArea[13] * 1e-6, sStatCount[14], sStatArea[14] * 1e-6, sStatCount[15], sStatArea[15] * 1e-6);
        }
    }
    if (line) {
        if (!im2d_line_layout(mode, &uploadVertices, &uploadCount, indices, numIndices)) return 0;
    } else if (!cells || sCellIndexCount) {
        p4gl_glBindVertexArray(sVao);
    }
    if (!cells || sCellIndexCount) {
        p4gl_glBindBuffer(GL_ARRAY_BUFFER, sVbo);
        p4gl_glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)uploadCount * sizeof(P4Sky2Vertex),
                          uploadVertices, GL_STREAM_DRAW);
    }
    if (cells) {
        cell_bind(0);
        p4gl_glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)sCellCount * sizeof(CellRect), sCells, GL_STREAM_DRAW);
        if (sCellIndexCount) {
            p4gl_glBindVertexArray(sVao);
            p4gl_glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, sCellEbo);
            p4gl_glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)sCellIndexCount * sizeof(uint32_t),
                              sCellIndices, GL_STREAM_DRAW);
        }
    } else if (!line && indices) {
        p4gl_glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, sEbo);
        p4gl_glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)numIndices * sizeof(uint16_t), indices, GL_STREAM_DRAW);
    }
    if (!prepared && !im2d_prepare_texture(&texture)) return 0;
    im2d_gs_blend(vertices, numVertices, line, width, height, pw, ph, canvas, cells ? (pw > nw ? pw / nw : 1) + 1 : 0, &texture, gsRect);
    if (p4gl_sky_date()) p4gl_dest_alpha_snapshot(pw, ph);
    else if (sGsBlend && !sGsFetch) p4gl_dest_alpha_snapshot_rect(pw, ph, gsRect[0], gsRect[1], gsRect[2], gsRect[3]);
    p4gl_sky_apply_blend();
    if (sGsBlend) {
        p4gl_glDisable(GL_BLEND);
    } else if (sGsZf) {
        p4gl_glEnable(GL_BLEND);
        p4gl_glBlendEquation((sGsZf == 2 || sGsZf == 4) ? GL_FUNC_REVERSE_SUBTRACT : GL_FUNC_ADD);
        p4gl_glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ONE, GL_ZERO);
    }
    /* The dungeon map and the floor name are clipped by four untextured quads of alpha 0 around the box that write only Z: the tiles and letters drawn
     * after them fail the depth test outside the box. The PCSX2 GS dumps show those quads (TEST_1 517fb / 1801 of the game) reaching the GS as 517fa /
     * 51800, the alpha test off; with the game's own test (GEQUAL 0x80, AFAIL FB_ONLY, or NEVER) their alpha 0 would fail and write no Z, so nothing
     * would be clipped. That holds only for a draw whose vertices all have alpha 0 and that writes every colour channel. Other untextured draws that
     * write Z keep the game's test: the Compendium's description page lays a translucent panel (alpha 114 of 128: below AREF 0x7f, so AFAIL FB_ONLY
     * writes its colour and no Z) over the whole page, and the text, boxes and model drawn after it must not fail the depth test against it; with the
     * test off the panel wrote Z and hid the page.
     * And only in the queues of the field banner and the minimap (BANNER_DRAW): the same GS dump of the Velvet Room's fusion result shows the game's own alpha-0 quads (the
     * rectangles that clear the destination alpha where the result's glow must not be added, TEST_1 517fb) reaching the GS with the alpha test on, so they fail it and write no Z; written
     * as Z-only quads they hid the glow's depth-tested halo behind a rectangle at the top of the picture (public issue 47, "the top of the shine is cut"). */
    zWrite = !line && p4gl_render_state_or(P4GL_RS_ZWRITEENABLE, 1u) != 0u;
    ateOff = !texture.textured && zWrite && (sSceneDraw & BANNER_DRAW) != 0 && p4gl_frame_mask_get() == 0u && im2d_alpha_all_zero(vertices, numVertices);
    fbOnly = ateOff ? 0 : p4gl_gs_alpha_color_fail(p4gl_sky_test_raw(), &fbFunc, &fbRef);
    p4gl_depth_apply_values(p4gl_render_state_or(P4GL_RS_ZTESTENABLE, 1u) != 0u, zWrite);
    p4gl_glDisable(GL_CULL_FACE);
    p4gl_frame_mask_apply();
    cull = fbOnly ? im2d_pass_cull(fbFunc, fbRef, line, cells, vertices, numVertices, indices, numIndices, &texture) : 0u;
    single = cull != 0u;
    sXTex = texture.textured != 0;
    sXCont = texture.textured != 0 && texture.continuous != 0;
    sXNoAlpha = (single ? 0 : fbOnly ? fbFunc : p4gl_sky_alpha_func()) == 0; /* the alpha function of both passes (nothing discards: the program has no alpha test) */
    for (int pass = 0; pass < (fbOnly ? 2 : 1) && ok; pass++) {
        const int alphaFunc = single || ateOff ? 0 : fbOnly ? fbFunc : p4gl_sky_alpha_func();
        const float alphaRef = single || ateOff ? 0.0f : fbOnly ? fbRef : p4gl_sky_alpha_ref();
        if (cull & (1u << pass)) continue; /* this draw covers no pixel */
        if (pass) {
            p4gl_glDepthMask(GL_FALSE);
            if (fbOnly == 3) p4gl_frame_mask_rgb_only();
        }
        if (cells) {
            for (uint32_t i = 0; i < sCellRunCount; i++) {
                const CellRun *run = &sCellRuns[i];
                const unsigned bit = 1u << run->cells;
                if (!(configured & bit)) {
                    if (!im2d_material(width, height, pw, ph, nw, nh, canvas, bounds, clip, 0, run->cells,
                                       alphaFunc, alphaRef, &texture)) { ok = 0; break; }
                    configured |= bit;
                    current = run->cells;
                } else if (current != run->cells) {
                    if (!select_program(p4gl_sky_date() != 0 || (sGsBlend && !sGsFetch), 0, clip, run->cells)) { ok = 0; break; }
                    p4gl_glUseProgram(sProgram);
                    current = run->cells;
                }
                if (pass && !single && !(inverted & bit)) {
                    p4gl_glUniform1i(sAlphaInvertLocation, 1);
                    inverted |= bit;
                }
                if (run->cells) {
                    cell_bind(run->first);
                    p4gl_glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, (GLsizei)run->count);
                } else {
                    p4gl_glBindVertexArray(sVao);
                    p4gl_glDrawElements(GL_TRIANGLES, (GLsizei)run->count, GL_UNSIGNED_INT,
                                       (const void *)((size_t)run->first * sizeof(uint32_t)));
                }
            }
        } else {
            if (!materialDone) {
                if (!im2d_material(width, height, pw, ph, nw, nh, canvas, bounds, clip, line, 0,
                                   alphaFunc, alphaRef, &texture)) { ok = 0; break; }
                materialDone = 1;
            }
            if (pass && !single) p4gl_glUniform1i(sAlphaInvertLocation, 1);
            if (line) p4gl_glDrawArraysInstanced(GL_TRIANGLE_STRIP, 0, 4, lineCount);
            else if (!indices) p4gl_glDrawArrays(mode, 0, numVertices);
            else p4gl_glDrawElements(mode, numIndices, GL_UNSIGNED_SHORT, NULL);
        }
    }
    if (fbOnly && !single && ok) p4gl_glUniform1i(sAlphaInvertLocation, 0);
    p4gl_frame_mask_restore();
    p4gl_depth_restore();
    return ok;
}

static void nb_copy_f4(float dst[4], const float src[4])
{
    dst[0] = src[0]; dst[1] = src[1]; dst[2] = src[2]; dst[3] = src[3];
}

static void nb_copy_state(P4GlStateSnap *dst, const P4GlStateSnap *src)
{
    dst->skyAlpha1 = src->skyAlpha1;
    dst->skyTest1 = src->skyTest1;
    dst->frameMask = src->frameMask;
    dst->clampOverride = src->clampOverride;
    dst->clampValue = src->clampValue;
    dst->rsHit = src->rsHit;
    for (int i = 0; i < 29; i++) {
        volatile uint32_t v = src->rs[i];
        dst->rs[i] = v;
    }
}

static void nb_copy_verts(P4Sky2Vertex *dst, const P4Sky2Vertex *src, int32_t n)
{
    for (int32_t i = 0; i < n; i++) {
        volatile float x = src[i].x;
        dst[i] = src[i];
        dst[i].x = x;
    }
}

static void nb_quad_to_tris(GLenum mode, const P4Sky2Vertex *v, const uint16_t *indices, P4Sky2Vertex out[6])
{
    if (indices != NULL) {
        if (mode == GL_TRIANGLES) {
            for (int i = 0; i < 6; i++) out[i] = v[indices[i]];
        } else if (mode == GL_TRIANGLE_FAN) {
            out[0] = v[indices[0]]; out[1] = v[indices[1]]; out[2] = v[indices[2]];
            out[3] = v[indices[0]]; out[4] = v[indices[2]]; out[5] = v[indices[3]];
        } else {
            out[0] = v[indices[0]]; out[1] = v[indices[1]]; out[2] = v[indices[2]];
            out[3] = v[indices[2]]; out[4] = v[indices[1]]; out[5] = v[indices[3]];
        }
    } else if (mode == GL_TRIANGLES) {
        nb_copy_verts(out, v, 6);
    } else if (mode == GL_TRIANGLE_FAN) {
        out[0] = v[0]; out[1] = v[1]; out[2] = v[2];
        out[3] = v[0]; out[4] = v[2]; out[5] = v[3];
    } else {
        /* GL_TRIANGLE_STRIP: exact GL winding (0,1,2), (2,1,3) */
        out[0] = v[0]; out[1] = v[1]; out[2] = v[2];
        out[3] = v[2]; out[4] = v[1]; out[5] = v[3];
    }
}

static void nb_tris_box(const P4Sky2Vertex v[6], float out[4])
{
    float x0 = v[0].x, y0 = v[0].y, x1 = v[0].x, y1 = v[0].y;

    for (int i = 1; i < 6; i++) {
        if (v[i].x < x0) x0 = v[i].x;
        if (v[i].y < y0) y0 = v[i].y;
        if (v[i].x > x1) x1 = v[i].x;
        if (v[i].y > y1) y1 = v[i].y;
    }
    out[0] = x0; out[1] = y0; out[2] = x1; out[3] = y1;
}

static int nb_open_batch_push(const P4GlStateSnap *curSt, int isGsFetch, int allowDisjointReord,
                              int width, int height, int pw, int ph,
                              const P4Sky2Vertex tris[6], const float box[4])
{
    int targetIdx = -1;

    if (sPendMask.valid || sHaloBatch.count > 0) {
        sInFlush = 1; nb_flush_halo_batch(); nb_flush_pend_mask(); sInFlush = 0;
    }
    /* Walk backward from newest open batch: merge into matching batch if it has room and (for earlier batches) no intervening batch overlaps this quad. */
    for (int j = sOpenCount - 1; j >= 0; j--) {
        QuadBatch *qb = &sOpenBatches[j];
        const int same = (qb->isGsBlend == isGsFetch) &&
                         (qb->width == width && qb->height == height && qb->pw == pw && qb->ph == ph) &&
                         (qb->layout == sLayout && qb->layoutKey == sLayoutKey && qb->layoutCmd == sLayoutCommand &&
                          qb->modelFit == sModelFit && qb->movieFit == sMovieFit && qb->scene == sSceneDraw && p4g_group_same(&qb->group, &sGroup)) &&
                         nb_state_same(&qb->state, curSt);

        if (same && qb->count < NB_MAX_QUADS) {
            int ok = 1;
            if (isGsFetch) {
                /* Exact GS blend reads framebuffer: never merge overlapping quads into one draw. */
                if (nb_box_overlaps(qb->unionBox, box)) {
                    for (int i = 0; i < qb->count; i++) {
                        if (nb_box_overlaps(qb->boxes[i], box)) { ok = 0; break; }
                    }
                }
            }
            if (ok) {
                targetIdx = j;
                break;
            }
            /* Same state but cannot merge (full or fetch-overlap): stop searching to keep order. */
            break;
        }
        if (!allowDisjointReord) {
            break;
        }
        /* Check whether this quad overlaps batch j (1 px safety pad for tie-bias/cell edges). */
        if (nb_box_overlaps_pad(qb->unionBox, box, 1.0f)) {
            int ov = 0;
            for (int i = 0; i < qb->count; i++) {
                if (nb_box_overlaps_pad(qb->boxes[i], box, 1.0f)) { ov = 1; break; }
            }
            if (ov) break;
        }
    }

    if (targetIdx < 0) {
        if (!allowDisjointReord || sOpenCount >= NB_MAX_OPEN) {
            sInFlush = 1; nb_flush_quad_batch(); sInFlush = 0;
        }
        targetIdx = sOpenCount++;
        {
            QuadBatch *qb = &sOpenBatches[targetIdx];
            qb->count = 0;
            nb_copy_state(&qb->state, curSt);
            qb->isGsBlend = isGsFetch;
            qb->layout = sLayout; qb->layoutKey = sLayoutKey; qb->layoutCmd = sLayoutCommand;
            qb->modelFit = sModelFit; qb->movieFit = sMovieFit; qb->scene = sSceneDraw; qb->group = sGroup;
            qb->width = width; qb->height = height; qb->pw = pw; qb->ph = ph;
            nb_copy_f4(qb->unionBox, box);
        }
    }
    {
        QuadBatch *qb = &sOpenBatches[targetIdx];
        nb_copy_verts(&qb->verts[qb->count * 6], tris, 6);
        nb_copy_f4(qb->boxes[qb->count], box);
        if (box[0] < qb->unionBox[0]) qb->unionBox[0] = box[0];
        if (box[1] < qb->unionBox[1]) qb->unionBox[1] = box[1];
        if (box[2] > qb->unionBox[2]) qb->unionBox[2] = box[2];
        if (box[3] > qb->unionBox[3]) qb->unionBox[3] = box[3];
        qb->count++;
    }
    return 1;
}

static int32_t im2d_submit(GLenum mode, const P4Sky2Vertex *vertices, int32_t numVertices,
                           const uint16_t *indices, int32_t numIndices)
{
    const int fuseMode = nb_halo_fuse_on();
    const int mergeMode = nb_merge_on();
    const int batchMode = nb_im2d_batch_on();
    const int32_t primCount = indices != NULL ? numIndices : numVertices;
    const int isQuad = (mode == GL_TRIANGLES && primCount == 6) ||
                       ((mode == GL_TRIANGLE_STRIP || mode == GL_TRIANGLE_FAN) && primCount == 4);
    /* a file-scope buffer: a local one is zeroed at the function's entry by the builds that initialise automatic variables, and the draw path is the game thread's alone */
    static P4Sky2Vertex clean[64];

    /* An untextured draw does not read the texture coordinates of its vertices, and the game leaves them as they were: nLineSetLayer (the stripes behind a menu)
     * stores the position, the reciprocal and the colour of a corner, and the other words of the 64-byte vertex are stack residue (a NaN on one update, a denormal
     * on the next). The rectangle's path through the cell transport followed that residue (cell_same_attributes fails on a NaN), and its edges moved by one
     * physical pixel from one update to the next (the camp menu's stripes, docs/platform/delta_time.md). Zero them: the draw is then a function of what it draws. */
    if (numVertices > 0 && numVertices <= 64 && p4gl_render_state_or(P4GL_RS_TEXTURERASTER, 0u) == 0u) {
        nb_copy_verts(clean, vertices, numVertices);
        for (int32_t i = 0; i < numVertices; i++) {
            clean[i].u = 0.0f;
            clean[i].v = 0.0f;
        }
        vertices = clean;
    }

    if ((!fuseMode && !mergeMode && !batchMode) || sInFlush || !isQuad || p4gl_drawlog_wanted() || p4gl_gs_log_on()) {
        if (sOpenCount != 0 || sPendMask.valid || sHaloBatch.count != 0) p4gl_im2d_flush();
        return im2d_draw(mode, vertices, numVertices, indices, numIndices);
    }

    {
        const uint32_t alphaRaw = p4gl_sky_alpha_raw() & 0xffu;
        const uint32_t fbmsk = p4gl_frame_mask_get();
        const int isFeedbackCandidate = alphaRaw == 0x54u || (alphaRaw == 0x44u && fbmsk == 0x00ffffffu);

        if (!batchMode && !isFeedbackCandidate) {
            if (sOpenCount != 0 || sPendMask.valid || sHaloBatch.count != 0) p4gl_im2d_flush();
            return im2d_draw(mode, vertices, numVertices, indices, numIndices);
        }
        if (!p4gl_gl_prepare_draw()) {
            return 1;
        }
        if (im2d_init()) {
            int width = 0, height = 0, pw, ph, nw, nh;
            const uint32_t raster = p4gl_render_state(P4GL_RS_TEXTURERASTER);
            const P4RwRaster *r = raster != 0 ? (const P4RwRaster *)P4_G2H(raster) : NULL;
            const int isFrame = r != NULL && p4gl_raster_is_frame(r);
            const int isCamera = r != NULL && (r->cType & 15u) == 5u;

            if (p4gl_target_size(&width, &height)) {
                float canvas[4], bounds[4];
                const int clip = im2d_canvas(vertices, numVertices, width, height, canvas, bounds);
                const int identity = !clip && canvas[0] == 1.0f && canvas[1] == 1.0f && canvas[2] == 0.0f && canvas[3] == 0.0f;
                float rectB[4], rectUV[4], rectC[4];

                pw = width; ph = height;
                p4gl_target_pixel_size(&pw, &ph);
                nw = width; nh = height;
                if (!(sTargetOverrideW > 0 && sTargetOverrideH > 0) && width == 640 && height == 448) nw = (int)p4gl_aspect_native_width();

                /* --- 1. Halo pair fuser (Idea 4): alpha-only mask quad + matching FRAME 0x54 quad --- */
                if (fuseMode && isFeedbackCandidate && identity && nw == width && nh == height && (pw % nw == 0) && (ph % nh == 0) &&
                    p4gl_sky_date() == 0 && p4gl_sky_alpha_func() == 0 &&
                    p4gl_render_state_or(P4GL_RS_ZTESTENABLE, 1u) == 0u &&
                    p4gl_render_state_or(P4GL_RS_ZWRITEENABLE, 1u) == 0u &&
                    p4gl_render_state_or(P4GL_RS_VERTEXALPHAENABLE, 0u) != 0u &&
                    sLastLayout != P4GL_LAYOUT_TV && sLastLayout != P4GL_LAYOUT_PARTY && sMovieFit < 0 &&
                    nb_extract_planar_rect(mode, vertices, indices, primCount, rectB, rectUV, rectC)) {

                    /* Case 1a: Candidate halo alpha-mask draw (writes alpha only from non-frame texture). */
                    if (fbmsk == 0x00ffffffu && alphaRaw == 0x44u && r != NULL && !isFrame && !isCamera) {
                        if (sOpenCount > 0) {
                            sInFlush = 1; nb_flush_quad_batch(); sInFlush = 0;
                        }
                        if (sPendMask.valid) {
                            if (sPendMask.bounds[2] <= 0.0f || sPendMask.bounds[0] >= (float)sPendMask.width ||
                                sPendMask.bounds[3] <= 0.0f || sPendMask.bounds[1] >= (float)sPendMask.height) {
                                sPendMask.valid = 0;
                            } else {
                                sInFlush = 1; nb_flush_halo_batch(); nb_flush_pend_mask(); sInFlush = 0;
                            }
                        }
                        sPendMask.valid = 1;
                        p4gl_state_save(&sPendMask.state);
                        sPendMask.layout = sLayout; sPendMask.layoutKey = sLayoutKey; sPendMask.layoutCmd = sLayoutCommand;
                        sPendMask.modelFit = sModelFit; sPendMask.movieFit = sMovieFit; sPendMask.scene = sSceneDraw; sPendMask.group = sGroup;
                        nb_quad_to_tris(mode, vertices, indices, sPendMask.verts);
                        sPendMask.numVerts = 6;
                        sPendMask.mode = GL_TRIANGLES;
                        nb_copy_f4(sPendMask.bounds, rectB);
                        nb_copy_f4(sPendMask.maskUV, rectUV);
                        sPendMask.alpha = rectC[3];
                        sPendMask.maskRaster = raster;
                        sPendMask.width = width; sPendMask.height = height; sPendMask.pw = pw; sPendMask.ph = ph;
                        return 1;
                    }

                    /* Case 1b: Matching FRAME 0x54 halo draw right after sPendMask! */
                    if (sPendMask.valid && alphaRaw == 0x54u && isFrame && (fbmsk == 0u || fbmsk == 0xff000000u) &&
                        (rectB[2] - rectB[0]) < 600.0f &&
                        rectB[0] == sPendMask.bounds[0] && rectB[1] == sPendMask.bounds[1] &&
                        rectB[2] == sPendMask.bounds[2] && rectB[3] == sPendMask.bounds[3] &&
                        rectC[3] == sPendMask.alpha &&
                        width == sPendMask.width && height == sPendMask.height && pw == sPendMask.pw && ph == sPendMask.ph) {
                        P4GlStateSnap curFrameState;
                        p4gl_state_save(&curFrameState);
                        if (sHaloBatch.count > 0 &&
                            (sHaloBatch.count >= NB_MAX_HALOS ||
                             sHaloBatch.frameRaster != raster || sHaloBatch.maskRaster != sPendMask.maskRaster ||
                             sHaloBatch.width != width || sHaloBatch.height != height || sHaloBatch.pw != pw || sHaloBatch.ph != ph ||
                             !nb_state_same(&sHaloBatch.frameState, &curFrameState) ||
                             !nb_state_same(&sHaloBatch.maskState, &sPendMask.state))) {
                            sInFlush = 1; nb_flush_halo_batch(); sInFlush = 0;
                        }
                        if (sHaloBatch.count == 0) {
                            const P4RwRaster *mr = (const P4RwRaster *)P4_G2H(sPendMask.maskRaster);
                            nb_copy_state(&sHaloBatch.frameState, &curFrameState);
                            nb_copy_state(&sHaloBatch.maskState, &sPendMask.state);
                            sHaloBatch.frameRaster = raster;
                            sHaloBatch.maskRaster = sPendMask.maskRaster;
                            sHaloBatch.width = width; sHaloBatch.height = height;
                            sHaloBatch.pw = pw; sHaloBatch.ph = ph; sHaloBatch.nw = nw; sHaloBatch.nh = nh;
                            sHaloBatch.uvScaleX = (float)r->width / (float)P4GL_FRAME_WIDTH;
                            sHaloBatch.uvScaleY = (float)r->height / (float)P4GL_FRAME_HEIGHT;
                            sHaloBatch.maskW = mr->width > 0 ? (float)mr->width : 64.0f;
                            sHaloBatch.maskH = mr->height > 0 ? (float)mr->height : 64.0f;
                        }
                        {
                            FusedHalo *fh = &sHaloBatch.items[sHaloBatch.count++];
                            nb_copy_f4(fh->rect, rectB);
                            nb_copy_f4(fh->frameUV, rectUV);
                            nb_copy_f4(fh->maskUV, sPendMask.maskUV);
                            fh->color[0] = rectC[0] / 255.0f;
                            fh->color[1] = rectC[1] / 255.0f;
                            fh->color[2] = rectC[2] / 255.0f;
                            fh->color[3] = rectC[3] / 255.0f;
                        }
                        sPendMask.valid = 0;
                        return 1;
                    }
                }

                /* --- 2. Quad batcher: 0x54 noise quads (mergeMode) + general HUD/UI quads with bounded disjoint reordering (batchMode) --- */
                if ((mergeMode || batchMode) && p4gl_sky_date() == 0 &&
                    sLastLayout != P4GL_LAYOUT_TV && sLastLayout != P4GL_LAYOUT_PARTY && sMovieFit < 0) {
                    const int isGs54 = (alphaRaw == 0x54u && (fbmsk & 0xffffffu) != 0xffffffu && !isFrame);
                    const int isGsFetchMode = isGs54 ||
                                              ((fbmsk & 0xffffffu) != 0xffffffu &&
                                               ((im2d_exact_ex_on() && (alphaRaw == 0x58u || alphaRaw == 0x52u || alphaRaw == 0x64u)) ||
                                                (im2d_exact_over_on() && alphaRaw == 0x44u && p4gl_gl_blend_fetch())));
                    const int zWrite = p4gl_render_state_or(P4GL_RS_ZWRITEENABLE, 1u) != 0u;
                    /* The wide layouts and the HUD scale look at each quad as it is drawn (p4gl_layout_element: the rules of the element table need the quad's own vertex count
                     * and raster; im2d_canvas looks at the draw's box): a batch of quads is one draw, so only the 4:3 picture without a HUD scale batches. */
                    const int aspectSafe = p4gl_aspect_width() == 1.0f && !hud_active();
                    int32_t fbFunc = 0;
                    float fbRef = 0.0f;
                    const int fbOnly = p4gl_gs_alpha_color_fail(p4gl_sky_test_raw(), &fbFunc, &fbRef);
                    const int generalOk = batchMode && aspectSafe && !isFrame &&
                                          !(zWrite && raster == 0u && fbmsk == 0u) &&
                                          (fbOnly == 0 || fbFunc == 8);

                    if (isGs54 || generalOk) {
                        P4Sky2Vertex tris[6];
                        float qbox[4];

                        nb_quad_to_tris(mode, vertices, indices, tris);
                        nb_tris_box(tris, qbox);
                        /* Strictly offscreen quad under identity 4:3 mapping covers zero pixels. */
                        if (batchMode && identity && nw == width && nh == height &&
                            (qbox[2] <= -1.0f || qbox[0] >= (float)width + 1.0f ||
                             qbox[3] <= -1.0f || qbox[1] >= (float)height + 1.0f)) {
                            return 1;
                        }
                        if (isGs54 && !batchMode) {
                            /* Keep exact mergeMode behaviour for 0x54 noise quads even when batchMode is off. */
                            if (!nb_extract_planar_rect(mode, vertices, indices, primCount, rectB, rectUV, rectC)) {
                                goto flush_and_draw;
                            }
                            nb_copy_f4(qbox, rectB);
                        }
                        {
                            P4GlStateSnap curSt;
                            p4gl_state_save(&curSt);
                            return nb_open_batch_push(&curSt, isGsFetchMode, batchMode && !isGsFetchMode,
                                                      width, height, pw, ph, tris, qbox);
                        }
                    }
                }
            }
        }
    }

flush_and_draw:
    if (sOpenCount != 0 || sPendMask.valid || sHaloBatch.count != 0) p4gl_im2d_flush();
    return im2d_draw(mode, vertices, numVertices, indices, numIndices);
}


/* P4PC_NO_2D=1 (a sweep/test switch, tools/widescreen_event_sweep_run.py): drop the 2D layer (HUD, dialogue box, busts, 2D fades) so a capture shows the 3D scene alone. */
static __attribute__((noinline)) int no2d(void)
{
    static int value = -1;

    if (value < 0) {
        const char *env = getenv("P4PC_NO_2D");
        value = env != NULL && *env != 0 && *env != '0';
    }
    return value;
}

/* RwIm2DRenderLine (SkyIm2DRenderLine, FUN_0040AFB0): one line between two vertices. */
int32_t func_0040afb0(uint8_t *vertices, int32_t numVertices, int32_t vert1, int32_t vert2)
{
    uint16_t indices[2];

    if (no2d()) return 1;
    if (vertices == NULL || !vertex_count_ok(numVertices)
        || !index_ok(vert1, numVertices) || !index_ok(vert2, numVertices)) {
        return 0;
    }
    indices[0] = (uint16_t)vert1;
    indices[1] = (uint16_t)vert2;
    return im2d_submit(GL_LINES, (const P4Sky2Vertex *)vertices, numVertices, indices, 2);
}

/* RwIm2DRenderTriangle (SkyIm2DRenderTriangle, FUN_0040B230): one triangle. */
int32_t func_0040b230(uint8_t *vertices, int32_t numVertices, int32_t vert1, int32_t vert2,
                      int32_t vert3)
{
    uint16_t indices[3];

    if (no2d()) return 1;
    if (vertices == NULL || !vertex_count_ok(numVertices)
        || !index_ok(vert1, numVertices) || !index_ok(vert2, numVertices)
        || !index_ok(vert3, numVertices)) {
        return 0;
    }
    indices[0] = (uint16_t)vert1;
    indices[1] = (uint16_t)vert2;
    indices[2] = (uint16_t)vert3;
    return im2d_submit(GL_TRIANGLES, (const P4Sky2Vertex *)vertices, numVertices, indices, 3);
}

/* RwIm2DRenderPrimitive (SkyIm2DRenderPrimitive, FUN_0040C0F0): unindexed primitive list. */
int32_t func_0040c0f0(int32_t primType, uint8_t *vertices, int32_t numVertices)
{
    GLenum mode = im2d_mode(primType);

    if (no2d()) return 1;
    if (mode == 0 || vertices == NULL || numVertices <= 0) {
        return 0;
    }
    return im2d_submit(mode, (const P4Sky2Vertex *)vertices, numVertices, NULL, 0);
}

/* The Sofdec task submits through this seam, so movie policy cannot affect
 * dialogue portraits, event letterboxes or an unrelated 640-wide texture. */
/* The game's movie quad runs its texture coordinates to (width + 1) / 1024 by (height + 1) / 512: one texel past the 640x448 (or 640x368) picture, into the GS texture's
 * padding (decomp k_fldrc_inferred_00468d10.c: neededWidth = column + 1). Retail drew that column and row of whatever the GS memory held; here it was transparent black, which
 * the bilinear sampler blended into the picture's right and bottom pixels (public issue 44: a light line along both edges of every movie; the left and top had it too, from
 * the wrapped sampler). The coordinates are brought back to the picture's own edge, so the quad shows exactly texels 0..width-1 and 0..height-1. Only the copy handed to the
 * draw changes; the guest's vertices are untouched. Returns the vertices to draw (the copy, or the original when there is nothing to trim). */
static const uint8_t *movie_trim_uv(const uint8_t *vertices, int32_t count, P4Sky2Vertex out[8])
{
    const uint32_t rasterValue = p4gl_render_state(P4GL_RS_TEXTURERASTER);
    const P4Sky2Vertex *in = (const P4Sky2Vertex *)vertices;
    int32_t movieW = 0, movieH = 0, potW = 1, potH = 1;
    float uMax = 0.0f, vMax = 0.0f, scaleU = 1.0f, scaleV = 1.0f;

    if (rasterValue == 0 || count <= 0 || count > 8 || !p4gl_raster_movie_size((const P4RwRaster *)P4_G2H(rasterValue), &movieW, &movieH)) return vertices;
    while (potW < movieW) potW <<= 1;
    while (potH < movieH) potH <<= 1;
    for (int32_t i = 0; i < count; i++) {
        if (in[i].u > uMax) uMax = in[i].u;
        if (in[i].v > vMax) vMax = in[i].v;
    }
    if ((int32_t)(uMax * (float)potW + 0.5f) == movieW + 1) scaleU = (float)movieW / (float)(movieW + 1);
    if ((int32_t)(vMax * (float)potH + 0.5f) == movieH + 1) scaleV = (float)movieH / (float)(movieH + 1);
    if (scaleU == 1.0f && scaleV == 1.0f) return vertices;
    for (int32_t i = 0; i < count; i++) {
        out[i] = in[i];
        out[i].u *= scaleU;
        out[i].v *= scaleV;
    }
    return (const uint8_t *)out;
}

/* static, not locals: a local array of a build with -ftrivial-auto-var-init is filled by a memset call, which the CRT guard does not allow in the game's own units (the movie draw runs on the game thread only) */
static P4Sky2Vertex sMovieTrimmed[8], sMovieBackdrop[8], sMovieCrop[8];

int32_t p4gl_movie_draw(int32_t primitive, uint8_t *vertices, int32_t count)
{
    const int oldMovieFit = sMovieFit, oldLayout = sLayout, oldModelFit = sModelFit, oldFilter = sMovieFilter, oldBlur = sMovieBlur;
    const P4CfgVideo *video = p4cfg_video();
    P4Sky2Vertex *const trimmed = sMovieTrimmed, *const backdrop = sMovieBackdrop;
    const uint8_t *picture = movie_trim_uv(vertices, count, trimmed);
    int pixelW = 640, pixelH = 448;
    int32_t result;

    /* The picture drawn 1:1 (bars on a target that is the native sample grid) is never filtered: its samples are the texels, and a filter there could only blur it. */
    p4gl_target_pixel_size(&pixelW, &pixelH);
    const int scaled = pixelW != (int)p4gl_aspect_native_width() || pixelH != 448;

    sLayout = P4GL_LAYOUT_CENTER;
    sModelFit = 0;
    sMovieBlur = 0;
    sMovieFit = video->movieFit;
    sMovieFilter = scaled || video->movieFit == P4CFG_MOVIE_ZOOM || video->movieFit == P4CFG_MOVIE_STRETCH || video->movieFit == P4CFG_MOVIE_CROP
        ? video->movieFilter : P4CFG_MOVIE_FILTER_PIXEL;
    sMovieFilterDraw = sMovieFilter != P4CFG_MOVIE_FILTER_PIXEL;
    if (video->movieFit == P4CFG_MOVIE_CROP && count > 0 && count <= 8) {
        /* Fit the picture's content (video.movie_fit = crop): the movie's own black bars inside the picture are cut
         * (measured by the uploader, src/movie/movie_content.h), the content is scaled to the screen height (contained
         * when the target is narrower, never cutting picture content) and the sides are filled with the dimmed,
         * blurred content, like fill. A row with a subtitle pixel is not black, so its region is kept. */
        const uint32_t rasterValue = p4gl_render_state(P4GL_RS_TEXTURERASTER);
        const P4RwRaster *movie = rasterValue != 0 ? (const P4RwRaster *)P4_G2H(rasterValue) : NULL;
        int32_t movieW = 0, movieH = 0;

        if (movie != NULL && p4gl_raster_movie_size(movie, &movieW, &movieH) && movieW > 0 && movieH > 0) {
            const P4Sky2Vertex *in = (const P4Sky2Vertex *)picture;
            float rect[4] = {0.0f, 0.0f, 1.0f, 1.0f};
            float left = in[0].x, right = left, top = in[0].y, bottom = top;
            int32_t potW = 1, potH = 1;
            float fx, fy;

            (void)p4pc_movie_content_uv(movieW, movieH, rect);
            for (int32_t i = 1; i < count; i++) {
                if (in[i].x < left) left = in[i].x;
                if (in[i].x > right) right = in[i].x;
                if (in[i].y < top) top = in[i].y;
                if (in[i].y > bottom) bottom = in[i].y;
            }
            while (potW < movieW) potW <<= 1;
            while (potH < movieH) potH <<= 1;
            fx = (float)potW / (float)movieW;
            fy = (float)potH / (float)movieH;
            /* Sample the content region inset by half a texel where a bar was cut: a bilinear tap at the cut
             * edge would otherwise mix in the black bar row next to the first/last content row. */
            {
                float u0 = rect[0], u1 = rect[2], v0 = rect[1], v1 = rect[3];

                if (rect[0] > 0.0f) u0 += 0.5f / (float)movieW;
                if (rect[2] < 1.0f) u1 -= 0.5f / (float)movieW;
                if (rect[1] > 0.0f) v0 += 0.5f / (float)movieH;
                if (rect[3] < 1.0f) v1 -= 0.5f / (float)movieH;
                for (int32_t i = 0; i < count; i++) {
                    float un = in[i].u * fx, vn = in[i].v * fy;
                    float gu, gv, su, sv;

                    if (un < 0.0f) un = 0.0f; else if (un > 1.0f) un = 1.0f;
                    if (vn < 0.0f) vn = 0.0f; else if (vn > 1.0f) vn = 1.0f;
                    gu = rect[0] + un * (rect[2] - rect[0]);
                    gv = rect[1] + vn * (rect[3] - rect[1]);
                    su = u0 + un * (u1 - u0);
                    sv = v0 + vn * (v1 - v0);

                    sMovieCrop[i] = in[i];
                    sMovieCrop[i].x = left + (right - left) * gu;
                    sMovieCrop[i].y = top + (bottom - top) * gv;
                    sMovieCrop[i].u = su / fx;
                    sMovieCrop[i].v = sv / fy;
                }
            }
            {
                const float contentW = (right - left) * (rect[2] - rect[0]);
                const float contentH = (bottom - top) * (rect[3] - rect[1]);
                const float targetW = 640.0f * p4gl_aspect_width(), targetH = 448.0f;
                const float contentAspect = contentW / contentH, targetAspect = targetW / targetH;
                const float diff = contentAspect > targetAspect ? contentAspect - targetAspect : targetAspect - contentAspect;
                const int fills = diff <= 0.002f * targetAspect;
                const int resampled = scaled || rect[0] != 0.0f || rect[1] != 0.0f || rect[2] != 1.0f || rect[3] != 1.0f;

                if (!fills) {
                    for (int32_t i = 0; i < count; i++) {
                        backdrop[i] = sMovieCrop[i];
                        backdrop[i].r *= 0.4f;
                        backdrop[i].g *= 0.4f;
                        backdrop[i].b *= 0.4f;
                    }
                    sMovieFit = P4CFG_MOVIE_ZOOM;
                    sMovieBlur = 1;
                    sMovieFilter = P4CFG_MOVIE_FILTER_SMOOTH;
                    sMovieFilterDraw = 1;
                    (void)func_0040c0f0(primitive, (uint8_t *)backdrop, count);
                    sMovieBlur = 0;
                }
                /* A full-frame picture that is not resampled is the native 1:1 image (never filtered, as in bars); a
                 * cropped content region is always enlarged above its source sample grid. */
                sMovieFit = P4CFG_MOVIE_CROP;
                sMovieFilter = resampled ? video->movieFilter : P4CFG_MOVIE_FILTER_PIXEL;
                sMovieFilterDraw = sMovieFilter != P4CFG_MOVIE_FILTER_PIXEL;
            }
            picture = (const uint8_t *)sMovieCrop;
        }
    }
    else if (video->movieFit == P4CFG_MOVIE_FILL) {
        /* The whole picture as in bars, over a backdrop: the same quad drawn first as zoom covers the canvas, blurred and dimmed, so the bars show the picture's own colours instead of
         * black and nothing is cropped (the burned-in subtitles of an undubbed movie stay whole). Nothing is drawn behind a picture that already fills the canvas (4:3 target). */
        float left = 0.0f, right = 0.0f, top = 0.0f, bottom = 0.0f;
        const P4Sky2Vertex *in = (const P4Sky2Vertex *)picture;

        if (count > 0 && count <= 8) {
            left = right = in[0].x;
            top = bottom = in[0].y;
            for (int32_t i = 1; i < count; i++) {
                if (in[i].x < left) left = in[i].x;
                if (in[i].x > right) right = in[i].x;
                if (in[i].y < top) top = in[i].y;
                if (in[i].y > bottom) bottom = in[i].y;
            }
        }
        if (count > 0 && count <= 8 && !(p4gl_aspect_width() == 1.0f && left <= 0.5f && right >= 639.5f && top <= 0.5f && bottom >= 447.5f)) {
            for (int32_t i = 0; i < count; i++) {
                backdrop[i] = in[i];
                backdrop[i].r *= 0.4f;
                backdrop[i].g *= 0.4f;
                backdrop[i].b *= 0.4f;
            }
            sMovieFit = P4CFG_MOVIE_ZOOM;
            sMovieBlur = 1;
            sMovieFilter = P4CFG_MOVIE_FILTER_SMOOTH;
            sMovieFilterDraw = 1;
            (void)func_0040c0f0(primitive, (uint8_t *)backdrop, count);
            sMovieBlur = 0;
            sMovieFilter = scaled ? video->movieFilter : P4CFG_MOVIE_FILTER_PIXEL;
            sMovieFilterDraw = sMovieFilter != P4CFG_MOVIE_FILTER_PIXEL;
        }
        sMovieFit = P4CFG_MOVIE_BARS;
    }
    else if (video->movieFit == P4CFG_MOVIE_BARS && p4gl_aspect_width() != 1.0f && count > 0 && count <= 8) {
        /* bars on a wide target: the game's own bars only cover the 4:3 canvas, and outside it the target holds the game's clear colour (white behind the opening), so the margins are
         * drawn black first: the movie quad stretched over the whole target with black vertices (the fade's alpha still applies). */
        const P4Sky2Vertex *in = (const P4Sky2Vertex *)picture;

        for (int32_t i = 0; i < count; i++) {
            backdrop[i] = in[i];
            backdrop[i].r = backdrop[i].g = backdrop[i].b = 0.0f;
        }
        sMovieFit = P4CFG_MOVIE_STRETCH;
        sMovieFilter = P4CFG_MOVIE_FILTER_PIXEL;
        sMovieFilterDraw = 0;
        (void)func_0040c0f0(primitive, (uint8_t *)backdrop, count);
        sMovieFit = P4CFG_MOVIE_BARS;
        sMovieFilter = scaled || video->movieFit == P4CFG_MOVIE_ZOOM ? video->movieFilter : P4CFG_MOVIE_FILTER_PIXEL;
        sMovieFilterDraw = sMovieFilter != P4CFG_MOVIE_FILTER_PIXEL;
    }
    result = func_0040c0f0(primitive, (uint8_t *)picture, count);
    sMovieFit = oldMovieFit;
    sLayout = oldLayout;
    sModelFit = oldModelFit;
    sMovieFilter = oldFilter;
    sMovieBlur = oldBlur;
    sMovieFilterDraw = 0;
    return result;
}

/* RwIm2DRenderIndexedPrimitive (SkyIm2DRenderIndexedPrimitive, FUN_0040D0A0): indexed
 * primitive list. Indices are u16 (RwImVertexIndex); every index must be below numVertices. */
int32_t func_0040d0a0(int32_t primType, uint8_t *vertices, int32_t numVertices,
                      uint16_t *indices, int32_t numIndices)
{
    GLenum mode = im2d_mode(primType);
    int32_t i;

    if (no2d()) return 1;
    if (mode == 0 || vertices == NULL || indices == NULL || numIndices <= 0
        || !vertex_count_ok(numVertices)) {
        return 0;
    }
    for (i = 0; i < numIndices; ++i) {
        if (!index_ok((int32_t)indices[i], numVertices)) {
            fprintf(stderr, "p4gl: Im2D index %u out of range (%d vertices)\n",
                    (unsigned)indices[i], (int)numVertices);
            return 0;
        }
    }
    return im2d_submit(mode, (const P4Sky2Vertex *)vertices, numVertices, indices, numIndices);
}

/* Writes the Im2D entry points into a device block. The core reads them from the block
 * REGISTER copies (see p4gl_device.c), so this runs before every copy. */
void p4gl_im2d_install(P4RwDevice *device)
{
    device->fpIm2DRenderLine = P4_FN_H2G(func_0040afb0);
    device->fpIm2DRenderTriangle = P4_FN_H2G(func_0040b230);
    device->fpIm2DRenderPrimitive = P4_FN_H2G(func_0040c0f0);
    device->fpIm2DRenderIndexedPrimitive = P4_FN_H2G(func_0040d0a0);
}

void p4gl_im2d_context_lost(void)
{
    memset(sProgs, 0, sizeof sProgs);
    memset(sFetchProgs, 0, sizeof sFetchProgs);
    memset(sFetchFullProgs, 0, sizeof sFetchFullProgs);
    memset(sZfProgs, 0, sizeof sZfProgs);
    memset(sHaloProgs, 0, sizeof sHaloProgs);
    sHaloVao = sHaloVbo = 0;
    sHaloBase = SIZE_MAX;
    sOpenCount = 0;
    sHaloBatch.count = 0;
    sPendMask.valid = 0;
    sProgram = 0;
    sDestTexture = 0;
    sDestW = sDestH = 0;
    sVao = sLineVao = sVbo = sEbo = 0;
    free(sLineVertices);
    sLineVertices = NULL;
    sLineCapacity = 0;
    sCellVao = sCellVbo = sCellEbo = 0;
    free(sCells); free(sCellRuns); free(sCellIndices);
    sCells = NULL; sCellRuns = NULL; sCellIndices = NULL;
    sCellCapacity = sCellRunCapacity = sCellIndexCapacity = 0;
    sCellCount = sCellRunCount = sCellIndexCount = 0;
    sCellBase = SIZE_MAX;
    sReady = sFailed = 0;
    sPrewarmKey = -1;
}
