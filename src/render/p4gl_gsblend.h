/* The GS's alpha blend computed in the fragment shader (p4gl_im2d.c, p4gl_im3d.c, p4gl_atomic.c).
 *
 * The GS's blend ((A - B) * C >> 7) + D is computed in whole 8-bit steps with arithmetic right shift (flooring negative differences too), so every layer loses half a
 * level on average; the GL blend rounds. `d` is the destination pixel (the frame buffer's via GL_EXT_shader_framebuffer_fetch, or the
 * copy of the pixels the draw covers); destination alpha 0x80 is 1.0, stored as 255 * a / 128 (an 8-bit alpha converts back to the GS's integer 0..128 exactly via
 * (a8 + 1) >> 1, which is (a8 * 128 + 127) / 255 for every a8 and has no division). The result is written a quarter step above its step, which truncating and rounding conversions both turn into the exact integer step.
 *
 * Zero-fetch exact ADD/SUB: for ALPHA_1 0x48 (Cd + ((Cs * As) >> 7)), 0x68 (Cd + ((Cs * FIX) >> 7)), 0x42 (Cd + (((-Cs) * As) >> 7) = Cd - ((Cs * As + 127) >> 7)),
 * and 0x62 (FIX sub), the product term does not depend on Cd, and since Cd in [0,255]:
 *   min(255, Cd + X) == min(255, Cd + min(255, X))  and  max(0, Cd - X) == max(0, Cd - min(255, X)).
 * Pre-multiplying in the shader and drawing with fixed-function GL_ONE, GL_ONE (GL_FUNC_ADD / GL_FUNC_REVERSE_SUBTRACT) is 100% bit-exact over all 8-bit inputs on
 * every GPU with zero framebuffer fetch and zero copies.
 *
 * String macros, so that a program's source can be joined at compile time (the game objects do not call the C library to build it). */
#ifndef P4GL_GSBLEND_H
#define P4GL_GSBLEND_H

/* Copy-path exact OVER(Ad) blend (ALPHA_1 0x54). `c` has been through p4GsTruncate on rounding contexts (a whole step less 3/8). */
#define P4GL_GSBLEND_BODY \
    "        ivec3 cd = ivec3(floor(d.rgb * 255.0 + 0.5));\n" \
    "#ifdef P4_ROUND_BIAS\n" \
    "        ivec3 cs = clamp(ivec3(floor(c.rgb * 255.0 + 0.375 + 1.0 / 512.0)), ivec3(0), ivec3(255));\n" \
    "#else\n" \
    "        ivec3 cs = clamp(ivec3(floor(c.rgb * 255.0 + 1.0 / 512.0)), ivec3(0), ivec3(255));\n" \
    "#endif\n" \
    "        int ad = (int(floor(d.a * 255.0 + 0.5)) + 1) >> 1;\n" \
    "        ivec3 r = clamp(cd + (((cs - cd) * ad) >> 7), ivec3(0), ivec3(255));\n" \
    "        fragColor = vec4((vec3(r) + 0.25) / 255.0, c.a);\n"

/* Copy-path generalized exact blend (uGsBlend: 1=OVER(As), 2=OVER(Ad), 3=OVER(FIX), 4=ADD(Ad), 5=SUB(Ad)), without p4GsTruncate round-trip. */
#define P4GL_GSBLEND_MODES_BODY \
    "        ivec3 cd = ivec3(floor(d.rgb * 255.0 + 0.5));\n" \
    "        ivec3 cs = clamp(ivec3(floor(c.rgb * 255.0 + 1.0 / 512.0)), ivec3(0), ivec3(255));\n" \
    "        int w = (uGsBlend == 2 || uGsBlend == 4 || uGsBlend == 5)\n" \
    "            ? ((int(floor(d.a * 255.0 + 0.5)) + 1) >> 1)\n" \
    "            : (uGsBlend == 3 ? uGsFix : clamp(int(floor(p4GsAlpha(c.a))), 0, 128));\n" \
    "        ivec3 diff = uGsBlend == 4 ? cs : (uGsBlend == 5 ? -cs : (cs - cd));\n" \
    "        ivec3 r = clamp(cd + ((diff * w) >> 7), ivec3(0), ivec3(255));\n" \
    "        fragColor = vec4((vec3(r) + 0.25) / 255.0, c.a);\n"

/* Fast 16-bit integer exact OVER(Ad) blend for framebuffer fetch (0x54): |cs - cd| <= 255 and ad <= 128 give |(cs - cd) * ad| <= 32640 <= 32767 (signed 16 bits)
 * and the Ad weight is (a8 + 1) >> 1, so mediump int (s16 on Adreno 650) is 100% exact over all 8,454,144 (Cs, Cd, A) triples. Colour output stays highp. */
#define P4GL_GSBLEND_MEDP_BODY \
    "        mediump ivec3 cd = ivec3(d.rgb * 255.0 + 0.5);\n" \
    "        mediump ivec3 cs = clamp(ivec3(floor(c.rgb * 255.0 + 1.0 / 512.0)), ivec3(0), ivec3(255));\n" \
    "        mediump int a8 = int(d.a * 255.0 + 0.5);\n" \
    "        mediump int ad = (a8 + 1) >> 1;\n" \
    "        mediump ivec3 r = clamp(cd + (((cs - cd) * ad) >> 7), ivec3(0), ivec3(255));\n" \
    "        fragColor = vec4((vec3(r) + 0.25) / 255.0, c.a);\n"

/* Generalized 16-bit integer exact blend for framebuffer fetch (uGsBlend: 1=OVER(As), 2=OVER(Ad), 3=OVER(FIX), 4=ADD(Ad), 5=SUB(Ad)).
 * Uses mediump int (s16) for all standard weights <= 128 (As, Ad, FIX<=128) and highp int only when FIX > 128. */
#define P4GL_GSBLEND_FULL_MEDP_BODY \
    "        mediump ivec3 cd = ivec3(d.rgb * 255.0 + 0.5);\n" \
    "        mediump ivec3 cs = clamp(ivec3(floor(c.rgb * 255.0 + 1.0 / 512.0)), ivec3(0), ivec3(255));\n" \
    "        if (uGsBlend == 3 && uGsFix > 128) {\n" \
    "            ivec3 rh = clamp(ivec3(cd) + (((ivec3(cs) - ivec3(cd)) * uGsFix) >> 7), ivec3(0), ivec3(255));\n" \
    "            fragColor = vec4((vec3(rh) + 0.25) / 255.0, c.a);\n" \
    "        } else {\n" \
    "            mediump int w;\n" \
    "            if (uGsBlend == 1) {\n" \
    "                w = clamp(int(floor(p4GsAlpha(c.a))), 0, 128);\n" \
    "            } else if (uGsBlend == 3) {\n" \
    "                w = uGsFix;\n" \
    "            } else {\n" \
    "                mediump int a8 = int(d.a * 255.0 + 0.5);\n" \
    "                w = (a8 + 1) >> 1;\n" \
    "            }\n" \
    "            mediump ivec3 diff = uGsBlend == 4 ? cs : (uGsBlend == 5 ? -cs : (cs - cd));\n" \
    "            mediump ivec3 r = clamp(cd + ((diff * w) >> 7), ivec3(0), ivec3(255));\n" \
    "            fragColor = vec4((vec3(r) + 0.25) / 255.0, c.a);\n" \
    "        }\n"

/* Zero-fetch exact ADD/SUB pre-multiply (uGsZf: 1=ADD(As 0x48), 2=SUB(As 0x42), 3=ADD(FIX 0x68), 4=SUB(FIX 0x62)).
 * Used with fixed-function GL_ONE, GL_ONE (GL_FUNC_ADD for ADD, GL_FUNC_REVERSE_SUBTRACT for SUB). Keeps c.a intact for framebuffer alpha write.
 * The source is the integer step t written where the context's colour conversion and blend read it as t: ADD adds (t + 1/4) / 255, which rounds to t and floors to t alike
 * (exact over all 16,777,216 triples on every conversion model of gs_exact_proof.py). SUB subtracts, so a quarter step above t is wrong on a context whose blend floors the sum
 * (Cd - t - 1/4 floors to Cd - t - 1: 9.2 million of 16.8 million triples on the model 'fp32_floor' of the proof, 326,000 on a conversion biased down a quarter step: the faint
 * tiles of public issue 38 are probably this), while a context that floors the source to 8 bits first (Mesa's llvmpipe on the EE's MXCSR) needs exactly that quarter step and loses a step
 * to t / 255. No single colour is exact on every driver, and the output rounding probe cannot tell the two flooring models apart, so the SUB colour is measured on the driver
 * (probe_zf_blend in p4gl_gl.c) and the program gets P4_ZF_SUB_FORM: 0 (t + 1/4) / 255, 1 t / 255, 2 max(t - 1/4, 0) / 255. */
#define P4GL_GSBLEND_ZF_STMT \
    "    if (uGsZf != 0) {\n" \
    "        ivec3 cs = clamp(ivec3(floor(c.rgb * 255.0 + 1.0 / 512.0)), ivec3(0), ivec3(255));\n" \
    "        int w = (uGsZf >= 3) ? uGsFix : clamp(int(floor(p4GsAlpha(c.a))), 0, 128);\n" \
    "        ivec3 t = (uGsZf == 2 || uGsZf == 4) ? ((cs * w + 127) >> 7) : ((cs * w) >> 7);\n" \
    "        vec3 tf = vec3(min(t, ivec3(255)));\n" \
    "        if (uGsZf == 2 || uGsZf == 4) {\n" \
    "#if P4_ZF_SUB_FORM == 1\n" \
    "            fragColor = vec4(tf / 255.0, c.a);\n" \
    "#elif P4_ZF_SUB_FORM == 2\n" \
    "            fragColor = vec4(max(tf - 0.25, 0.0) / 255.0, c.a);\n" \
    "#else\n" \
    "            fragColor = vec4((tf + 0.25) / 255.0, c.a);\n" \
    "#endif\n" \
    "        } else {\n" \
    "            fragColor = vec4((tf + 0.25) / 255.0, c.a);\n" \
    "        }\n" \
    "    } else {\n" \
    "#ifdef P4_ROUND_BIAS\n" \
    "        c.rgb = p4GsTruncate(c.rgb);\n" \
    "#endif\n" \
    "        fragColor = c;\n" \
    "    }\n"

/* The PTank blend's cheap bias form (p4gl_im3d.c kIm3DBiasFragmentSource; the startup probe probe_ptank_bias in p4gl_gl.c runs this same text): the GL blend (SRC_ALPHA,
 * ONE_MINUS_SRC_ALPHA) rounds each layer to nearest where the GS floors it, and rounding the real sum x = Cd + (Cs - Cd) * a minus half a step is floor(x), so the colour is lowered by half a
 * step over a (64 / As steps, As the 0..128 fragment alpha). Exact only on a context whose blend does round the sum with enough precision; probe_ptank_bias measures that. */
#define P4GL_PTANK_BIAS_STMT \
    "    {\n" \
    "        vec3 cs = clamp(floor(c.rgb * 255.0 + 1.0 / 512.0), 0.0, 255.0);\n" \
    "        float w = floor(c.a * 128.0 + 0.5);\n" \
    "        if (w >= 1.0 && w <= 16.0) {\n" \
    "            cs = max(cs - 64.0 / w, 0.0);\n" \
    "        }\n" \
    "        c.rgb = cs / 255.0;\n" \
    "    }\n"

/* Output declaration and destination read for GL_EXT_shader_framebuffer_fetch (an inout colour output). */
#define P4GL_GSBLEND_FETCH_OUT "layout(location = 0) inout vec4 fragColor;\n"
#define P4GL_GSBLEND_FETCH_READ "        vec4 d = fragColor;\n"
#define P4GL_GSBLEND_FETCH_TRUNC "#ifdef P4_ROUND_BIAS\n    c.rgb = p4GsTruncate(c.rgb);\n#endif\n    fragColor = c;\n"
#define P4GL_GSBLEND_FETCH_STMT "    {\n" P4GL_GSBLEND_FETCH_READ P4GL_GSBLEND_MEDP_BODY "    }\n"
#define P4GL_GSBLEND_FULL_FETCH_STMT "    {\n" P4GL_GSBLEND_FETCH_READ P4GL_GSBLEND_FULL_MEDP_BODY "    }\n"

#endif
