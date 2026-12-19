// Finished world: shifted by the warp map, plus the glow. Untouched pixels stay exactly as they are
#version 450

layout(set = 0, binding = 0) uniform sampler2D scene;
layout(set = 1, binding = 0) uniform sampler2D glow;
layout(set = 2, binding = 0) uniform sampler2D warp; // rg = offset in scene pixels

layout(location = 0) in vec2 uv;
layout(location = 1) in vec4 color;                  // r = glow strength, g = warp on

layout(location = 0) out vec4 outColor;

vec3 smoothed(sampler2D tex, vec2 at)
{
    vec2 t = at * vec2(textureSize(tex, 0)) - 0.5;
    ivec2 i = ivec2(floor(t)), last = textureSize(tex, 0) - 1;
    vec2 f = fract(t);
    vec3 a = texelFetch(tex, clamp(i, ivec2(0), last), 0).rgb;
    vec3 b = texelFetch(tex, clamp(i + ivec2(1, 0), ivec2(0), last), 0).rgb;
    vec3 c = texelFetch(tex, clamp(i + ivec2(0, 1), ivec2(0), last), 0).rgb;
    vec3 d = texelFetch(tex, clamp(i + ivec2(1, 1), ivec2(0), last), 0).rgb;
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

void main()
{
    vec2 offset = color.g > 0.0 ? smoothed(warp, uv).rg : vec2(0.0);
    vec2 at = uv - offset / vec2(textureSize(scene, 0));
    vec3 c = dot(offset, offset) < 0.0025 ? texelFetch(scene, ivec2(gl_FragCoord.xy), 0).rgb : smoothed(scene, at);
    if (color.r > 0.0) {
        vec3 g = min(smoothed(glow, at) * color.r, vec3(1.0));
        c += g * (1.0 - c);                          // never brighter than white
    }
    outColor = vec4(c, 1.0);
}
