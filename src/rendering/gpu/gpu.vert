#version 450

// hd_vertex stores projected camera pixels and unnormalized integer attributes.
layout(location = 0) in vec2 position;
layout(location = 1) in vec2 texcoord;
layout(location = 2) in vec3 tint;
layout(location = 3) in float palette_row;
layout(location = 4) in vec4 surface;
layout(location = 5) in uvec4 caster_ids;
layout(location = 6) in uvec4 bounds;
layout(location = 7) in uvec2 lights;  // USHORT2, second component is tail padding

layout(std140, set = 1, binding = 0) uniform View {
    float width;
    float height;
    float hud_offset;
    float pad;
} view;

layout(location = 0) out vec2 uv;
layout(location = 1) out vec3 rgb;
layout(location = 2) out float row;
layout(location = 3) out vec4 pos;
layout(location = 4) flat out ivec4 shadow_ids;
layout(location = 5) flat out ivec4 region;
layout(location = 6) flat out int light_mask;

void main() {
    // Keep the original bottom-up raster order. Horizontal edges through a
    // pixel center then belong to the same triangle on both paint paths.
    // Flip the completed picture once when SDL presents the scene.
    gl_Position = vec4((position.x + view.hud_offset) * 2.0 / view.width - 1.0,
                       position.y * 2.0 / view.height - 1.0, 0.0, 1.0);
    uv = texcoord;
    rgb = tint;
    row = palette_row;
    region = ivec4(bounds);
    pos = surface;
    shadow_ids = ivec4(caster_ids);
    light_mask = int(lights.x);
}
