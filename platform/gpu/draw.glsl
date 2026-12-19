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
layout(binding=1) uniform lighting {
    vec4 ambient;
    vec4 sources[8];
    vec4 colors[8];
    vec4 eye;
    vec4 fog;
    vec4 limits;
    vec4 effect;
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
        for (int i=0;i<8;i++) {
            if (colors[i].w == 0) continue;
            vec3 d = sources[i].xyz;
            float falloff = 1;
            if (sources[i].w >= 0) {
                d -= world;
                if (sources[i].w > 0)
                    falloff = max(0,1.0-length(d)/sources[i].w);
            }
            light += colors[i].rgb * max(0,dot(n,normalize(d))) * falloff;
        }
        base.rgb *= light;
    }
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
