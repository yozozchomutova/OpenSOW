// Instanced sprite: one Gfx::DrawInstance call. Four quads stacked top to bottom, so shaders can bend it.
// Mod shaders get the same inputs (see ModHost::NewShader in Mod.h).
#version 450

layout(push_constant) uniform PC {
    vec4 xf;                                         // scene pixels to clip space: xy = scale, zw = offset
    vec4 frame;                                      // x = seconds, y = zoom, zw = map position of the screen corner
    vec4 params[6];                                  // SetShaderParams
} pc;

layout(location = 0) in vec4 inRect;                 // left, top, right, bottom in scene pixels
layout(location = 1) in vec4 inUv;                   // the same corners in the texture
layout(location = 2) in vec4 inColor;
layout(location = 3) in vec4 inExtra;                // x = shift of the top edge in pixels, y = random 0..1

layout(location = 0) out vec2 uv;
layout(location = 1) out vec4 color;

const vec2 kCorner[6] = vec2[](vec2(0, 0), vec2(1, 0), vec2(0, 1), vec2(0, 1), vec2(1, 0), vec2(1, 1));

void main()
{
    vec2 t = kCorner[gl_VertexIndex % 6];
    t.y = (float(gl_VertexIndex / 6) + t.y) / 4.0;   // 0 = top, 1 = bottom
    vec2 pos = mix(inRect.xy, inRect.zw, t);
    pos.x += inExtra.x * (1.0 - t.y);
    gl_Position = vec4(pos * pc.xf.xy + pc.xf.zw, 0.0, 1.0);
    uv = mix(inUv.xy, inUv.zw, t);
    color = inColor;
}
