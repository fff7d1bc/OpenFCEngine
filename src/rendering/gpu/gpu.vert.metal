// From gpu.vert via gpu_shaders.py --update-metal
// SHA256 2ff9264a1941c5cb381c2c81d1ec93422a58c810e2782227f10d9e2dced83908
#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct View
{
    float width;
    float height;
    float hud_offset;
    float pad;
};

struct main0_out
{
    float2 uv [[user(locn0)]];
    float3 rgb [[user(locn1)]];
    float row [[user(locn2)]];
    float4 pos [[user(locn3)]];
    int4 shadow_ids [[user(locn4)]];
    int4 region [[user(locn5)]];
    int light_mask [[user(locn6)]];
    float4 gl_Position [[position]];
};

struct main0_in
{
    float2 position [[attribute(0)]];
    float2 texcoord [[attribute(1)]];
    float3 tint [[attribute(2)]];
    float palette_row [[attribute(3)]];
    float4 surface [[attribute(4)]];
    uint4 caster_ids [[attribute(5)]];
    uint4 bounds [[attribute(6)]];
    uint2 lights [[attribute(7)]];
};

vertex main0_out main0(main0_in in [[stage_in]], constant View& view [[buffer(0)]])
{
    main0_out out = {};
    out.gl_Position = float4((((in.position.x + view.hud_offset) * 2.0) / view.width) - 1.0, ((in.position.y * 2.0) / view.height) - 1.0, 0.0, 1.0);
    out.uv = in.texcoord;
    out.rgb = in.tint;
    out.row = in.palette_row;
    out.region = int4(in.bounds);
    out.pos = in.surface;
    out.shadow_ids = int4(in.caster_ids);
    out.light_mask = int(in.lights.x);
    return out;
}
