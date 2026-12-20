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
layout(binding=1) uniform textureCube environment_map;
layout(binding=1) uniform sampler env_smp;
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
    vec4 shadow;      // x strength, y light index + 1, z bias, w cascade count
    mat4 light_view[4];
    vec4 cascade_ends;
    vec4 camera_dir;
    vec4 cones[8];
    vec4 map_flags;
    vec4 fxParams;
    vec4 fxAmbient;
    vec4 fxLights[8];
    vec4 fxColors[8];
};
in vec2 texcoord;
in vec4 lit_color;
in vec3 world;
in vec3 norm;
out vec4 result;
vec3 sampleAt(vec2 uv) { return texture(sampler2D(tex,smp),uv).rgb; }
float luma(vec3 c) { return dot(c,vec3(0.299,0.587,0.114)); }
vec4 baseAt(vec2 uv) { return texture(sampler2D(tex,smp),uv); }
vec3 auxAt(vec2 uv) { return texture(sampler2D(normal_map,orm_smp),uv).rgb; }
// Shared 2D effects. The generator also emits the GL 1.20 fragment source.
vec4 spriteEffect(vec2 uv, vec4 color) {
    vec4 c = baseAt(uv);
    if (fxParams.x <= 2.0) {
        float d = c.r;
        if (fxParams.x == 2.0)
            d = max(min(c.r,c.g), min(max(c.r,c.g),c.b));
        float a = smoothstep(0.5-fxParams.y, 0.5+fxParams.y, d);
        return vec4(color.rgb, color.a*a);
    }
    if (fxParams.x == 3.0) {
        vec3 n = normalize(auxAt(uv)*2.0-1.0);
        vec3 illumination = fxAmbient.rgb * fxAmbient.a;
        for (int i=0; i<8; i++) {
            if (float(i) >= fxParams.w) break;
            vec3 delta = fxLights[i].xyz - vec3(uv*fxParams.yz,0.0);
            float dist = length(delta);
            float weight = max(0.0,1.0-dist/fxLights[i].w);
            float cosine = max(0.0,dot(n,delta)/max(dist,0.0001));
            illumination += fxColors[i].rgb*fxColors[i].a*weight*weight*cosine;
        }
        return vec4(c.rgb*illumination, c.a);
    }
    // Screen-space depth obscurance with a low-discrepancy spiral kernel.
    float z = auxAt(uv).r;
    float occ = 0.0;
    for (int i=0; i<16; i++) {
        float angle = float(i)*2.399963;
        vec2 ray = vec2(cos(angle),sin(angle))*sqrt((float(i)+0.5)/16.0);
        float other = auxAt(clamp(uv+ray*fxParams.yz,0.0,1.0)).r;
        float delta = (z-other)/max(1.0-z,0.0001);
        occ += smoothstep(0.005,0.06,delta)*(1.0-smoothstep(1.0,4.0,delta));
    }
    return vec4(c.rgb*(1.0-clamp(occ*fxAmbient.x/16.0,0.0,1.0)),c.a);
}
// End shared 2D effects.

float shadowVisibility() {
    int slice = 0;
    float depth = dot(world-eye.xyz,camera_dir.xyz);
    for (int i=0; i<3; i++)
        if (float(i+1) < shadow.w && depth > (i == 0 ? cascade_ends.x : i == 1 ? cascade_ends.y : cascade_ends.z)) slice++;
    vec4 clip = light_view[slice] * vec4(world,1.0);
    if (clip.w <= 0.0) return 1.0;
    vec3 uvz = clip.xyz / clip.w * vec3(0.5,-0.5,0.5)+0.5;
    if (any(lessThan(uvz,vec3(0.0))) || any(greaterThan(uvz,vec3(1.0)))) return 1.0;
    uvz.x = (uvz.x + float(slice)) / shadow.w;
    float z = texture(sampler2D(shadow_map,shadow_smp),uvz.xy).r;
    return uvz.z-shadow.z > z ? 1.0-shadow.x : 1.0;
}
void main() {
    if (fxParams.x > 0.0) { result = spriteEffect(texcoord,lit_color); return; }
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
        if (map_flags.x > 0.5) {
            vec3 nmap = texture(sampler2D(normal_map,orm_smp),texcoord).rgb * 2.0 - 1.0;
            vec3 refv = eye.xyz - world;
            vec3 tangent = normalize(cross(n, refv + vec3(0.001, 0.0, 0.0)));
            vec3 bitangent = cross(n, tangent);
            n = normalize(n + nmap.x * tangent * 0.75 + nmap.y * bitangent * 0.75);
        }
        if (map_flags.y > 0.5) {
            vec3 orm = texture(sampler2D(orm_map,map_smp),texcoord).rgb;
            occlusion = orm.r;
            roughness = orm.g;
            metallic = orm.b;
        }
        vec3 diffuse_albedo = base.rgb * (1.0 - metallic);
        vec3 f0 = mix(vec3(0.04),base.rgb,metallic);
        vec3 v = normalize(eye.xyz - world);
        float nv = max(dot(n,v),0.001);
        float a = max(roughness*roughness,0.0025);
        float k = (roughness+1.0)*(roughness+1.0)/8.0;
        vec3 total = ambient.xyz * ambient.w * occlusion * diffuse_albedo;
        if (ibl.a > 0.0) {
            vec3 env = texture(samplerCube(environment_map,env_smp),reflect(-v,n)).rgb;
            vec3 sky = texture(samplerCube(environment_map,env_smp),n).rgb;
            vec3 fresnel = f0 + (1.0-f0)*pow(1.0-min(nv,1.0),5.0);
            total += ibl.a*occlusion*(mix(env,sky,roughness)*fresnel + sky*diffuse_albedo*0.35);
        }
        for (int i=0; i<8; i++) {
            if (colors[i].w == 0.0) continue;
            vec3 d = sources[i].xyz;
            float falloff = colors[i].a;
            if (sources[i].w >= 0.0) {
                d -= world;
                if (sources[i].w > 0.0) {
                    float t = max(0.0, 1.0-length(d)/sources[i].w);
                    falloff *= t*t;
                }
            }
            vec3 l = normalize(d);
            if (cones[i].w > -1.0)
                falloff *= smoothstep(cones[i].w,cones[i].w+0.03,dot(-l,cones[i].xyz));
            if (shadow.x > 0.0 && float(i+1) == shadow.y)
                falloff *= shadowVisibility();
            vec3 h = normalize(v+l);
            float nl = max(0.0,dot(n,l));
            float nh = max(0.0,dot(n,h));
            float vh = clamp(dot(v,h),0.0,1.0);
            float den = nh*nh*(a*a-1.0)+1.0;
            float distribution = a*a/max(3.141593*den*den,0.000001);
            float geometry = (nv/(nv*(1.0-k)+k)) * (nl/(nl*(1.0-k)+k));
            vec3 fresnel = f0 + (1.0-f0)*pow(1.0-vh,5.0);
            vec3 spec = material.z*distribution*geometry*fresnel/max(4.0*nv*nl,0.001);
            total += colors[i].rgb * nl * falloff * (diffuse_albedo + spec);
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
@program shadow_skinned rigged depth_only
