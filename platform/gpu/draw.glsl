@block vertex
layout(binding=0) uniform camera {
    mat4 projection;
    vec4 tint;
};
in vec3 position;
in vec3 normal;
in vec2 uv;
in vec4 color;
in vec4 m0;
in vec4 m1;
in vec4 m2;
in vec4 m3;
out vec2 texcoord;
out vec4 lit_color;
out vec3 world;
out vec3 norm;
void project_vertex(mat4 transform) {
    vec4 p = transform * vec4(position,1);
    world = p.xyz;
    norm = mat3(transform) * normal;
    gl_Position = projection * p;
    gl_Position.z = (gl_Position.z + gl_Position.w) * 0.5;
    texcoord = uv;
    lit_color = color * tint;
}
@end
@vs vs
@include_block vertex
void main() { project_vertex(mat4(m0,m1,m2,m3)); }
@end
@vs rigged
@include_block vertex
layout(binding=2) uniform bones { mat4 palette[48]; };
in vec4 joints;
in vec4 weights;
void main() {
    mat4 skin = palette[int(joints.x)] * weights.x + palette[int(joints.y)] * weights.y
              + palette[int(joints.z)] * weights.z + palette[int(joints.w)] * weights.w;
    project_vertex(mat4(m0,m1,m2,m3) * skin);
}
@end
@fs fs
layout(binding=0) uniform texture2D tex;
layout(binding=0) uniform sampler smp;
layout(binding=3) uniform texture2D normal_map;
layout(binding=3) uniform sampler orm_smp;
layout(binding=4) uniform texture2D orm_map;
layout(binding=4) uniform sampler map_smp;
layout(binding=5) uniform texture2D emissive_map;
layout(binding=5) uniform sampler emissive_smp;
layout(binding=2) uniform texture2D shadow_map;
layout(binding=2) uniform sampler shadow_smp;
layout(binding=1) uniform lighting {
    vec4 ambient;
    vec4 sources[8];
    vec4 colors[8];
    vec4 eye;
    vec4 fog;
    vec4 limits;
    vec4 effect;
    // PBR + maps + IBL + shadow state, appended: the GL path packs the
    // same fields.
    vec4 material;    // x metallic, y roughness, z specular, w maps on
    vec4 emissive;    // rgb factor, a emissive map on
    vec4 ibl;         // rgb tint, a strength
    vec4 shadow;      // x strength, y map on, z bias, w (unused)
    mat4 light_view;  // world -> light clip for the shadow lookup
};
in vec2 texcoord;
in vec4 lit_color;
in vec3 world;
in vec3 norm;
out vec4 result;
vec3 sampleAt(vec2 uv) { return texture(sampler2D(tex,smp),uv).rgb; }
float luma(vec3 c) { return dot(c,vec3(0.299,0.587,0.114)); }
void main() {
    if (effect.z == 1.0) {
    vec4 c = texture(sampler2D(tex,smp), texcoord); vec2 p = texcoord - 0.5;
    float falloff = smoothstep(0.06, 0.48, dot(p, p));
    result = vec4(c.rgb * (1.0 - 0.75 * falloff), c.a);
        return;
    }
    if (effect.z == 2.0) {
    vec2 p = texcoord * 2.0 - 1.0;
    vec2 uv = 0.5 + 0.5 * p * (1.0 + 0.075 * p.yx * p.yx);
    if (max(abs(uv.x - 0.5), abs(uv.y - 0.5)) > 0.5) {
        result = vec4(0.0, 0.0, 0.0, 1.0); return;
    }
    float line = 0.83 + 0.17 * sin(3.14159265 * uv.y / effect.xy.y);
    vec2 shift = vec2(effect.xy.x, 0.0);
    vec4 c = texture(sampler2D(tex,smp), uv);
    c.r = sampleAt(uv + shift).r; c.b = sampleAt(uv - shift).b;
    result = vec4(c.rgb * line, c.a);
        return;
    }
    if (effect.z == 3.0) {
    vec4 c = texture(sampler2D(tex,smp), texcoord); vec3 glow = vec3(0.0);
    for (int y = -2; y <= 2; y++) for (int x = -2; x <= 2; x++) {
        vec2 d = vec2(float(x), float(y));
        vec3 s = sampleAt(texcoord + d * effect.xy);
        float light = max(max(s.r, s.g), s.b);
        glow += s * smoothstep(0.65, 1.0, light) * exp(-0.4 * dot(d,d));
    }
    result = vec4(c.rgb + glow * 0.11, c.a);
        return;
    }
    if (effect.z == 4.0) {
    vec4 c = texture(sampler2D(tex,smp), texcoord); vec2 t = effect.xy;
    float nw = luma(sampleAt(texcoord - t));
    float ne = luma(sampleAt(texcoord + vec2(t.x, -t.y)));
    float sw = luma(sampleAt(texcoord + vec2(-t.x, t.y)));
    float se = luma(sampleAt(texcoord + t));
    float lo = min(luma(c.rgb), min(min(nw,ne), min(sw,se)));
    float hi = max(luma(c.rgb), max(max(nw,ne), max(sw,se)));
    if (hi - lo < max(0.03125, hi * 0.125)) { result = c; return; }
    vec2 d = vec2(sw + se - nw - ne, nw + sw - ne - se);
    float bias = max((nw + ne + sw + se) * 0.03125, 0.0078125);
    d = clamp(d / (min(abs(d.x), abs(d.y)) + bias), -8.0, 8.0) * t;
    vec3 a = (sampleAt(texcoord - d/6.0) + sampleAt(texcoord + d/6.0)) * 0.5;
    vec3 b = a * 0.5 + (sampleAt(texcoord - d*0.5) + sampleAt(texcoord + d*0.5)) * 0.25;
    float l = luma(b); result = vec4((l < lo || l > hi) ? a : b, c.a);
        return;
    }
    vec4 base = texture(sampler2D(tex,smp),texcoord) * lit_color;
    if (ambient.w > 0) {
        vec3 light = ambient.xyz;
        vec3 n = normalize(norm);
        // Material maps: ORM (occlusion r, roughness g, metallic b)
        // overrides the uniform factors; the normal map tilts the frame.
        float metallic = material.x;
        float roughness = material.y;
        float occlusion = 1.0;
        if (material.w > 0.5) {
            vec3 nmap = texture(sampler2D(normal_map,orm_smp),texcoord).rgb * 2.0 - 1.0;
            vec3 refv = eye.xyz - world;
            vec3 tangent = normalize(cross(n, refv + vec3(0.001, 0.0, 0.0)));
            vec3 bitangent = cross(n, tangent);
            n = normalize(n + nmap.x * tangent * 0.75 + nmap.y * bitangent * 0.75);
            vec3 orm = texture(sampler2D(orm_map,map_smp),texcoord).rgb;
            occlusion = orm.r;
            roughness = orm.g;
            metallic = orm.b;
        }
        vec3 diffuse_albedo = base.rgb * (1.0 - metallic);
        vec3 f0 = mix(vec3(0.04), base.rgb, metallic);
        vec3 v = normalize(eye.xyz - world);
        vec3 total = vec3(0.0);
        for (int i=0;i<8;i++) {
            if (colors[i].w == 0) continue;
            vec3 d = sources[i].xyz;
            float falloff = 1;
            if (sources[i].w >= 0) {
                d -= world;
                if (sources[i].w > 0) {
                    // Match the GL path's energy: squared falloff and the
                    // light color's alpha as intensity.
                    float t = max(0.0, 1.0 - length(d) / sources[i].w);
                    falloff = t * t;
                }
            }
            falloff *= colors[i].a;
            vec3 l = normalize(d);
            vec3 h = normalize(v + l);
            float ndl = max(0, dot(n, l));
            // Blinn-Phong energy term scaled like the GL path: specular
            // peak grows with lower roughness and the metal tint.
            float shine = mix(8.0, 128.0, 1.0 - roughness);
            float spec = pow(max(0, dot(n, h)), shine) * material.z;
            vec3 spec_color = mix(vec3(1.0), base.rgb, metallic);
            total += colors[i].rgb * ndl * falloff * (diffuse_albedo + spec_color * spec * (shine / 8.0 + 1.0) * 0.5);
        }
        // Ambient + IBL: the environment contributes the ambient response
        // modulated by the IBL strength and tint. The ambient's alpha is
        // its intensity (the GL path scales uAmbient.rgb by uAmbient.a;
        // missing this made every native-rendered scene full-bright).
        vec3 ambient_color = ambient.xyz * ambient.w * occlusion;
        if (ibl.a > 0.0)
            ambient_color += ibl.rgb * ibl.a * occlusion;
        total += ambient_color * diffuse_albedo;
        // Directional shadow: compare the light-space depth against the
        // depth map. One directional light only (light 0), matching the GL
        // path's single cascade.
        if (shadow.y > 0.5 && colors[0].w != 0 && sources[0].w < 0) {
            vec4 lc = light_view * vec4(world, 1.0);
            vec2 suv = lc.xy / lc.w * 0.5 + 0.5;
            if (suv.x >= 0.0 && suv.x <= 1.0 && suv.y >= 0.0 && suv.y <= 1.0) {
                float ref = lc.z / lc.w - shadow.z;
                float dep = texture(sampler2D(shadow_map, shadow_smp), suv).r;
                if (ref > dep)
                    total *= (1.0 - shadow.x);
            }
        }
        base.rgb = total;
    }
    if (emissive.a > 0.5)
        base.rgb += texture(sampler2D(emissive_map,emissive_smp),texcoord).rgb * emissive.rgb;
    if (limits.y > limits.x)
        base.rgb = mix(base.rgb,fog.rgb,clamp((distance(eye.xyz,world)-limits.x)/(limits.y-limits.x),0,1));
    result = base;
}
@end
@program draw vs fs
@program skinned rigged fs
@vs background
layout(binding=0) uniform camera {
    mat4 projection;
    vec4 tint;
};
in vec3 position;
out vec3 direction;
void main(){
    direction=position;
    vec4 p=projection*vec4(position,1);
    gl_Position=p.xyww;
}
@end
@fs environment
layout(binding=0) uniform textureCube skytex;
layout(binding=0) uniform sampler smp;
in vec3 direction;
out vec4 result;
void main(){ result=texture(samplerCube(skytex,smp),direction); }
@end
@program skybox background environment

@fs depth_only
// Depth-only shadow pass: the depth attachment records occlusion; color
// outputs are culled by the pipeline's color-write mask.
in vec2 texcoord;
in vec4 lit_color;
in vec3 world;
in vec3 norm;
void main() {}
@end
@program shadow vs depth_only
