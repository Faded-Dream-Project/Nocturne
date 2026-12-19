/*
    nc_post.c - small, single-pass filters. Effects are regular shaders
    so games can load them once and reuse them across render targets.
*/

#include "nc_internal.h"

#ifdef NC_GPU
NcShader nc_load_post_effect(NcPostEffect effect)
{
    return (NcShader){nc.ready && (unsigned)effect <= NC_POST_FXAA ? (unsigned)effect + 1 : 0};
}
#else
static const char *post_vertex =
    "attribute vec2 aPos; attribute vec2 aUV; uniform mat4 uMvp;\n"
    "varying vec2 vUV;\n"
    "void main() { vUV = aUV; gl_Position = uMvp * vec4(aPos, 0.0, 1.0); }\n";

#define NC_POST_HEADER \
    "uniform sampler2D uTexture; uniform vec2 uTexelSize; varying vec2 vUV;\n" \
    "vec3 sampleAt(vec2 uv) { return texture2D(uTexture, uv).rgb; }\n"

static const char *post_vignette = NC_POST_HEADER
    "void main() {\n"
    "    vec4 c = texture2D(uTexture, vUV); vec2 p = vUV - 0.5;\n"
    "    float falloff = smoothstep(0.06, 0.48, dot(p, p));\n"
    "    gl_FragColor = vec4(c.rgb * (1.0 - 0.75 * falloff), c.a);\n"
    "}\n";

static const char *post_crt = NC_POST_HEADER
    "void main() {\n"
    "    vec2 p = vUV * 2.0 - 1.0;\n"
    "    vec2 uv = 0.5 + 0.5 * p * (1.0 + 0.075 * p.yx * p.yx);\n"
    "    if (max(abs(uv.x - 0.5), abs(uv.y - 0.5)) > 0.5) {\n"
    "        gl_FragColor = vec4(0.0, 0.0, 0.0, 1.0); return;\n"
    "    }\n"
    "    float line = 0.83 + 0.17 * sin(3.14159265 * uv.y / uTexelSize.y);\n"
    "    vec2 shift = vec2(uTexelSize.x, 0.0);\n"
    "    vec4 c = texture2D(uTexture, uv);\n"
    "    c.r = sampleAt(uv + shift).r; c.b = sampleAt(uv - shift).b;\n"
    "    gl_FragColor = vec4(c.rgb * line, c.a);\n"
    "}\n";

// A compact bright-pass blur for small highlights.
static const char *post_bloom = NC_POST_HEADER
    "void main() {\n"
    "    vec4 c = texture2D(uTexture, vUV); vec3 glow = vec3(0.0);\n"
    "    for (int y = -2; y <= 2; y++) for (int x = -2; x <= 2; x++) {\n"
    "        vec2 d = vec2(float(x), float(y));\n"
    "        vec3 s = sampleAt(vUV + d * uTexelSize);\n"
    "        float light = max(max(s.r, s.g), s.b);\n"
    "        glow += s * smoothstep(0.65, 1.0, light) * exp(-0.4 * dot(d,d));\n"
    "    }\n"
    "    gl_FragColor = vec4(c.rgb + glow * 0.11, c.a);\n"
    "}\n";

// Estimate the edge direction from diagonal luminance samples. Reject
// the wider filter when its luminance falls outside the local range.
static const char *post_fxaa = NC_POST_HEADER
    "float luma(vec3 c) { return dot(c, vec3(0.299, 0.587, 0.114)); }\n"
    "void main() {\n"
    "    vec4 c = texture2D(uTexture, vUV); vec2 t = uTexelSize;\n"
    "    float nw = luma(sampleAt(vUV - t));\n"
    "    float ne = luma(sampleAt(vUV + vec2(t.x, -t.y)));\n"
    "    float sw = luma(sampleAt(vUV + vec2(-t.x, t.y)));\n"
    "    float se = luma(sampleAt(vUV + t));\n"
    "    float lo = min(luma(c.rgb), min(min(nw,ne), min(sw,se)));\n"
    "    float hi = max(luma(c.rgb), max(max(nw,ne), max(sw,se)));\n"
    "    if (hi - lo < max(0.03125, hi * 0.125)) { gl_FragColor = c; return; }\n"
    "    vec2 d = vec2(sw + se - nw - ne, nw + sw - ne - se);\n"
    "    float bias = max((nw + ne + sw + se) * 0.03125, 0.0078125);\n"
    "    d = clamp(d / (min(abs(d.x), abs(d.y)) + bias), -8.0, 8.0) * t;\n"
    "    vec3 a = (sampleAt(vUV - d/6.0) + sampleAt(vUV + d/6.0)) * 0.5;\n"
    "    vec3 b = a * 0.5 + (sampleAt(vUV - d*0.5) + sampleAt(vUV + d*0.5)) * 0.25;\n"
    "    float l = luma(b); gl_FragColor = vec4((l < lo || l > hi) ? a : b, c.a);\n"
    "}\n";

#undef NC_POST_HEADER

NcShader nc_load_post_effect(NcPostEffect effect)
{
    const char *fragment;
    switch (effect)
    {
    case NC_POST_VIGNETTE: fragment = post_vignette; break;
    case NC_POST_CRT: fragment = post_crt; break;
    case NC_POST_BLOOM: fragment = post_bloom; break;
    case NC_POST_FXAA: fragment = post_fxaa; break;
    default: return (NcShader){0};
    }
    return nc_load_shader_from_string(post_vertex, fragment);
}
#endif
