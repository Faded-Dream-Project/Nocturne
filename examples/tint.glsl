// Vertex layout matches platform/gpu/draw.glsl. Nocturne supplies that stage.
@vs passthrough
in vec3 position;
in vec2 uv;
in vec4 color;
out vec2 texcoord;
out vec4 lit_color;
void main(){
    gl_Position=vec4(position,1);
    texcoord=uv;
    lit_color=color;
}
@end
@fs pulse
layout(binding=0) uniform texture2D tex;
layout(binding=0) uniform sampler smp;
layout(binding=1) uniform params {
    vec4 center;
    vec4 time;
};
in vec2 texcoord;
in vec4 lit_color;
out vec4 result;
void main(){
    float d=distance(texcoord,center.xy);
    float wave=0.5+0.5*sin(time.x*4.0-d*14.0);
    vec3 tint=mix(vec3(1),vec3(0.3,0.6,1.4),wave);
    result=texture(sampler2D(tex,smp),texcoord)*lit_color*vec4(tint,1);
}
@end
@program tint passthrough pulse
