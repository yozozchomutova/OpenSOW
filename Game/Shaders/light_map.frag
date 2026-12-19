// The light map over the scene. Drawn twice: multiplied with the scene and, weakly, added to it
#version 450

layout(set = 0, binding = 0) uniform sampler2D light; // half resolution

layout(location = 0) in vec2 uv;
layout(location = 1) in vec4 color;

layout(location = 0) out vec4 outColor;

void main()
{
    vec2 t = uv * vec2(textureSize(light, 0)) - 0.5;
    ivec2 i = ivec2(floor(t)), last = textureSize(light, 0) - 1;
    vec2 f = fract(t);
    vec3 a = texelFetch(light, clamp(i, ivec2(0), last), 0).rgb;
    vec3 b = texelFetch(light, clamp(i + ivec2(1, 0), ivec2(0), last), 0).rgb;
    vec3 c = texelFetch(light, clamp(i + ivec2(0, 1), ivec2(0), last), 0).rgb;
    vec3 d = texelFetch(light, clamp(i + ivec2(1, 1), ivec2(0), last), 0).rgb;
    vec3 l = mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
    l /= 1.0 + 0.5 * max(l.r, max(l.g, l.b));        // many lights at once stay readable
    outColor = vec4(l * color.rgb, 1.0);
}
