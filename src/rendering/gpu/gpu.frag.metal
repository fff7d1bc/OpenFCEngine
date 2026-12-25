// From gpu.frag via gpu_shaders.py --update-metal
// SHA256 df4f2f61d0e033378bb273bbdd786d472a4ff7247031fb35de5a4e3da8291f97
#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

struct Draw
{
    int shade;
    float alpha;
    int detail;
    int filter_world;
    int cast_shadows;
    int local_lights;
    int soft_glow;
    int pad;
};

struct Lighting
{
    float4 casters[192];
    float4 lamps[24];
};

struct main0_out
{
    float4 out_color [[color(0)]];
};

struct main0_in
{
    float2 uv [[user(locn0)]];
    float3 rgb [[user(locn1)]];
    float row [[user(locn2)]];
    float4 pos [[user(locn3)]];
    int4 shadow_ids [[user(locn4)]];
    int4 region [[user(locn5)]];
    int light_mask [[user(locn6)]];
};

static inline __attribute__((always_inline))
float3 color(thread uint& v, constant Draw& draw, thread float3& rgb)
{
    bool _46 = draw.shade == 3;
    bool _54;
    if (!_46)
    {
        _54 = draw.shade == 5;
    }
    else
    {
        _54 = _46;
    }
    if (_54)
    {
        uint3 q = uint3((v >> 11u) & 31u, (v >> 6u) & 31u, v & 31u);
        uint3 m = uint3(round(rgb * 128.0));
        if (draw.shade == 3)
        {
            q = (q * (min(m, uint3(127u)) >> uint3(2u))) >> uint3(5u);
        }
        else
        {
            q = min(((q * m) >> uint3(7u)), uint3(31u));
        }
        return float3(float(q.x) / 31.0, float(q.y * 2u) / 63.0, float(q.z) / 31.0);
    }
    if (draw.shade == 4)
    {
        v &= 4294967263u;
    }
    return float3(float((v >> 11u) & 31u) / 31.0, float((v >> 5u) & 63u) / 63.0, float(v & 31u) / 31.0);
}

static inline __attribute__((always_inline))
int pageShift(constant Draw& draw)
{
    int _156;
    if (draw.detail == 4)
    {
        _156 = 2;
    }
    else
    {
        _156 = int(draw.detail == 2);
    }
    return _156;
}

static inline __attribute__((always_inline))
float3 resolve(thread int2& p, thread const int2& tc, thread const int& y, thread const uint& v, constant Draw& draw, thread float3& rgb, thread int4& region, texture2d<uint> art)
{
    bool _170 = draw.detail == 0;
    bool _183;
    if (!_170)
    {
        _183 = any(tc < region.xy);
    }
    else
    {
        _183 = _170;
    }
    bool _192;
    if (!_183)
    {
        _192 = any(tc > region.zw);
    }
    else
    {
        _192 = _183;
    }
    if (_192)
    {
        uint param = v;
        float3 _197 = color(param, draw, rgb);
        return _197;
    }
    bool _201 = draw.detail > 1;
    bool _218;
    if (_201)
    {
        bool _208 = any(tc <= region.xy);
        bool _217;
        if (!_208)
        {
            _217 = any(tc >= region.zw);
        }
        else
        {
            _217 = _208;
        }
        _218 = _217;
    }
    else
    {
        _218 = _201;
    }
    if (_218)
    {
        p = int2(tc.x + ((tc.y & (draw.detail - 1)) * 256), (draw.detail * 256) + (tc.y >> pageShift(draw)));
    }
    uint px = art.read(uint2(p), 0).x;
    uint3 q = uint3((px >> 10u) & 31u, (px >> 5u) & 31u, px & 31u);
    q = min((((q * uint3(uint(y))) + uint3(16u)) >> uint3(5u)), uint3(31u));
    uint param_1 = (((q.x << 11u) | (q.y << 6u)) | q.z) | (v & 32u);
    float3 _287 = color(param_1, draw, rgb);
    return _287;
}

static inline __attribute__((always_inline))
float3 tap(thread int2& p, thread const int& y, thread const uint& v, thread const float3& center, thread const int& n, constant Draw& draw, thread float3& rgb, thread int4& region, texture2d<uint> art, texture2d<uint> indices, texture2d<uint> palette)
{
    p = clamp(p, region.xy * int2(n), ((region.zw + int2(1)) * int2(n)) - int2(1));
    int2 tc = p >> int2(pageShift(draw));
    uint i = indices.read(uint2(tc), 0).x;
    if (i == 0u)
    {
        return center;
    }
    uint w = palette.read(uint2(int2(int(i), y)), 0).x;
    bool _334 = draw.shade >= 4;
    bool _342;
    if (_334)
    {
        _342 = ((v ^ w) & 32u) != 0u;
    }
    else
    {
        _342 = _334;
    }
    if (_342)
    {
        return center;
    }
    int2 param = p;
    int2 param_1 = tc;
    int param_2 = y;
    uint param_3 = w;
    float3 _355 = resolve(param, param_1, param_2, param_3, draw, rgb, region, art);
    return _355;
}

fragment main0_out main0(main0_in in [[stage_in]], constant Draw& draw [[buffer(0)]], constant Lighting& _648 [[buffer(1)]], texture2d<uint> indices [[texture(0)]], texture2d<uint> palette [[texture(1)]], texture2d<uint> art [[texture(2)]])
{
    main0_out out = {};
    float3 c = in.rgb;
    float a = draw.alpha;
    if (draw.shade != 0)
    {
        int2 tc = int2(floor(in.uv)) & int2(255);
        uint ix = indices.read(uint2(tc), 0).x;
        if (ix == 0u)
        {
            discard_fragment();
        }
        if (draw.shade == 6)
        {
            out.out_color = float4(fast::clamp(c, float3(0.0), float3(1.0)), a);
            return out;
        }
        int py = clamp(int(floor(in.row)), 0, int2(palette.get_width(), palette.get_height()).y - 1);
        uint v = palette.read(uint2(int2(int(ix), py)), 0).x;
        bool _432 = draw.shade >= 4;
        bool _438;
        if (_432)
        {
            _438 = (v & 32u) != 0u;
        }
        else
        {
            _438 = _432;
        }
        if (_438)
        {
            a = 0.5;
        }
        int n = max(1, draw.detail);
        float2 st = in.uv * float(n);
        int2 param = (tc * int2(n)) + int2(fract(in.uv) * float(n));
        int2 param_1 = tc;
        int param_2 = py;
        uint param_3 = v;
        float3 _470 = resolve(param, param_1, param_2, param_3, draw, in.rgb, in.region, art);
        c = _470;
        bool _473 = draw.filter_world != 0;
        bool _482;
        if (_473)
        {
            _482 = in.region.z > in.region.x;
        }
        else
        {
            _482 = _473;
        }
        bool _491;
        if (_482)
        {
            _491 = in.region.w > in.region.y;
        }
        else
        {
            _491 = _482;
        }
        if (_491)
        {
            int2 p = int2(floor(st - float2(0.5)));
            float2 d = fract(st - float2(0.5));
            int2 param_4 = p;
            int param_5 = py;
            uint param_6 = v;
            float3 param_7 = c;
            int param_8 = n;
            float3 _516 = tap(param_4, param_5, param_6, param_7, param_8, draw, in.rgb, in.region, art, indices, palette);
            int2 param_9 = p + int2(1, 0);
            int param_10 = py;
            uint param_11 = v;
            float3 param_12 = c;
            int param_13 = n;
            float3 _529 = tap(param_9, param_10, param_11, param_12, param_13, draw, in.rgb, in.region, art, indices, palette);
            float3 u = mix(_516, _529, float3(d.x));
            int2 param_14 = p + int2(0, 1);
            int param_15 = py;
            uint param_16 = v;
            float3 param_17 = c;
            int param_18 = n;
            float3 _547 = tap(param_14, param_15, param_16, param_17, param_18, draw, in.rgb, in.region, art, indices, palette);
            int2 param_19 = p + int2(1);
            int param_20 = py;
            uint param_21 = v;
            float3 param_22 = c;
            int param_23 = n;
            float3 _560 = tap(param_19, param_20, param_21, param_22, param_23, draw, in.rgb, in.region, art, indices, palette);
            float3 l = mix(_547, _560, float3(d.x));
            c = mix(c, mix(u, l, float3(d.y)), float3(0.64999997615814208984375));
        }
        if (draw.shade == 2)
        {
            c *= in.rgb;
        }
    }
    bool unit = (in.light_mask & 32768) != 0;
    int mask = in.light_mask & 4095;
    bool _602 = ((draw.local_lights & (unit ? 2 : 1)) != 0) && (mask != 0);
    bool _610;
    if (_602)
    {
        _610 = in.pos.w > 0.0;
    }
    else
    {
        _610 = _602;
    }
    if (_610)
    {
        float3 world = in.pos.xyz / float3(in.pos.w);
        float3 light = float3(0.0);
        float _677;
        for (int k = 0; (mask != 0) && (k < 24); k += 2, mask = mask >> 1)
        {
            if ((mask & 1) == 0)
            {
                continue;
            }
            float4 src = _648.lamps[k];
            float3 d_1 = world - src.xyz;
            float v_1 = fast::max(0.0, 1.0 - (dot(d_1, d_1) * src.w));
            if (unit)
            {
                _677 = _648.lamps[k + 1].w;
            }
            else
            {
                _677 = 1.0;
            }
            light += ((_648.lamps[k + 1].xyz * (v_1 * v_1)) * _677);
        }
        float3 gain = light * c;
        c += (fast::max(float3(0.0), float3(1.0) - c) * (gain / (float3(1.0) + gain)));
    }
    bool _711 = draw.cast_shadows != 0;
    bool _718;
    if (_711)
    {
        _718 = in.shadow_ids.x > 0;
    }
    else
    {
        _718 = _711;
    }
    if (_718)
    {
        float3 world_1 = in.pos.xyz / float3(in.pos.w);
        for (int i = 0; i < 4; i++)
        {
            int k_1 = 2 * (in.shadow_ids[i] - 1);
            if (k_1 < 0)
            {
                break;
            }
            float4 ctr = _648.casters[k_1];
            float4 mat = _648.casters[k_1 + 1];
            float2 delta = world_1.xz - ctr.xz;
            float2 v_2 = abs(float2(dot(mat.xy, delta), dot(mat.zw, delta)));
            float r = fast::max(v_2.x, v_2.y) + (fast::min(v_2.x, v_2.y) / 3.0);
            float coverage = (1.0 - smoothstep(256.0, 512.0, world_1.y - ctr.y)) * fast::clamp(1.0 + ((world_1.y - ctr.y) / 65536.0), 0.0, 1.0);
            float contact = 1.0 - smoothstep(4096.0, 16384.0, ctr.y - world_1.y);
            float profile = fast::max(0.0, 1.0 - (r * mix(r, r * r, contact)));
            c *= (1.0 - ((fast::min(0.800000011920928955078125, ctr.w * mix(1.2000000476837158203125, 1.519999980926513671875, contact)) * profile) * coverage));
        }
    }
    bool _848 = draw.soft_glow != 0;
    bool _854;
    if (_848)
    {
        _854 = draw.shade == 0;
    }
    else
    {
        _854 = _848;
    }
    bool _860;
    if (_854)
    {
        _860 = in.pos.w < 0.0;
    }
    else
    {
        _860 = _854;
    }
    if (_860)
    {
        c *= smoothstep(0.0, 1.0, fast::max(in.pos.x, (-4.0) * in.pos.x));
    }
    out.out_color = float4(fast::clamp(c, float3(0.0), float3(1.0)), a);
    return out;
}
