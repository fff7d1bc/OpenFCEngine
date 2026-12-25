// From gpu.frag via gpu_shaders.py --update-metal
// SHA256 befc413dd164cbab4fdfe1453ecf34425acc85b4e0b739d90889922e327fadf7
#pragma clang diagnostic ignored "-Wmissing-prototypes"

#include <metal_stdlib>
#include <simd/simd.h>

using namespace metal;

// Implementation of signed integer mod accurate to SPIR-V specification
template<typename Tx, typename Ty>
inline Tx spvSMod(Tx x, Ty y)
{
    Tx remainder = x - y * (x / y);
    return select(Tx(remainder + y), remainder, remainder == 0 || (x >= 0) == (y >= 0));
}

struct Draw
{
    int shade;
    float alpha;
    int detail;
    int filter_world;
    int cast_shadows;
    int local_lights;
    int surface_flags;
    float midtones;
};

struct Lighting
{
    float4 casters[192];
    float4 lamps[24];
    float4 panels[20];
    float4 cover[3];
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
    bool _52 = draw.shade == 3;
    bool _60;
    if (!_52)
    {
        _60 = draw.shade == 5;
    }
    else
    {
        _60 = _52;
    }
    if (_60)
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
    int _162;
    if (draw.detail == 4)
    {
        _162 = 2;
    }
    else
    {
        _162 = int(draw.detail == 2);
    }
    return _162;
}

static inline __attribute__((always_inline))
float3 resolve(thread int2& p, thread const int2& tc, thread const int& y, thread const uint& v, constant Draw& draw, thread float3& rgb, thread int4& region, texture2d<uint> art)
{
    bool _176 = draw.detail == 0;
    bool _189;
    if (!_176)
    {
        _189 = any(tc < region.xy);
    }
    else
    {
        _189 = _176;
    }
    bool _198;
    if (!_189)
    {
        _198 = any(tc > region.zw);
    }
    else
    {
        _198 = _189;
    }
    if (_198)
    {
        uint param = v;
        float3 _203 = color(param, draw, rgb);
        return _203;
    }
    bool _207 = draw.detail > 1;
    bool _224;
    if (_207)
    {
        bool _214 = any(tc <= region.xy);
        bool _223;
        if (!_214)
        {
            _223 = any(tc >= region.zw);
        }
        else
        {
            _223 = _214;
        }
        _224 = _223;
    }
    else
    {
        _224 = _207;
    }
    if (_224)
    {
        p = int2(tc.x + ((tc.y & (draw.detail - 1)) * 256), (draw.detail * 256) + (tc.y >> pageShift(draw)));
    }
    uint px = art.read(uint2(p), 0).x;
    uint3 q = uint3((px >> 10u) & 31u, (px >> 5u) & 31u, px & 31u);
    q = min((((q * uint3(uint(y))) + uint3(16u)) >> uint3(5u)), uint3(31u));
    uint param_1 = (((q.x << 11u) | (q.y << 6u)) | q.z) | (v & 32u);
    float3 _293 = color(param_1, draw, rgb);
    return _293;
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
    bool _340 = draw.shade >= 4;
    bool _348;
    if (_340)
    {
        _348 = ((v ^ w) & 32u) != 0u;
    }
    else
    {
        _348 = _340;
    }
    if (_348)
    {
        return center;
    }
    int2 param = p;
    int2 param_1 = tc;
    int param_2 = y;
    uint param_3 = w;
    float3 _361 = resolve(param, param_1, param_2, param_3, draw, rgb, region, art);
    return _361;
}

static inline __attribute__((always_inline))
float transmission(thread const float3& src, thread const float3& ray, thread const int& lamp, constant Lighting& _376)
{
    int _384 = int(_376.cover[lamp / 4][spvSMod(lamp, 4)]);
    float blocked = 0.0;
    float _424;
    float _436;
    float _481;
    for (int bits = _384, i = 0; (bits != 0) && (i < 20); i++, bits = bits >> 1)
    {
        if ((bits & 1) == 0)
        {
            continue;
        }
        float4 wall = _376.panels[i];
        bool fixedX = wall.x > 0.0;
        if (fixedX)
        {
            _424 = src.x;
        }
        else
        {
            _424 = src.z;
        }
        float distanceToWall = (abs(wall.x) - 1.0) - _424;
        if (fixedX)
        {
            _436 = ray.x;
        }
        else
        {
            _436 = ray.z;
        }
        float travel = _436;
        if (abs(travel) < 1.0)
        {
            continue;
        }
        float t = distanceToWall / travel;
        bool _459 = (t <= 0.0) || (t >= 1.0);
        bool _469;
        if (!_459)
        {
            _469 = abs(travel - distanceToWall) < 0.5;
        }
        else
        {
            _469 = _459;
        }
        if (_469)
        {
            continue;
        }
        float3 hit = src + (ray * t);
        if (fixedX)
        {
            _481 = hit.z;
        }
        else
        {
            _481 = hit.x;
        }
        float along = _481 - wall.y;
        float width = fast::max(0.5, (1.0 - t) * 1024.0);
        float u = fast::min(along, 8192.0 - along);
        float v = fast::min(hit.y - wall.z, wall.w - hit.y);
        float area = smoothstep(-width, width, u) * smoothstep(-width, width, v);
        blocked += (smoothstep(32.0, 384.0, abs(distanceToWall)) * area);
        if (blocked >= 1.0)
        {
            return 0.0;
        }
    }
    return 1.0 - blocked;
}

fragment main0_out main0(main0_in in [[stage_in]], constant Draw& draw [[buffer(0)]], constant Lighting& _376 [[buffer(1)]], texture2d<uint> indices [[texture(0)]], texture2d<uint> palette [[texture(1)]], texture2d<uint> art [[texture(2)]])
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
        bool _620 = draw.shade >= 4;
        bool _626;
        if (_620)
        {
            _626 = (v & 32u) != 0u;
        }
        else
        {
            _626 = _620;
        }
        if (_626)
        {
            a = 0.5;
        }
        int n = max(1, draw.detail);
        float2 st = in.uv * float(n);
        int2 param = (tc * int2(n)) + int2(fract(in.uv) * float(n));
        int2 param_1 = tc;
        int param_2 = py;
        uint param_3 = v;
        float3 _657 = resolve(param, param_1, param_2, param_3, draw, in.rgb, in.region, art);
        c = _657;
        bool _660 = draw.filter_world != 0;
        bool _669;
        if (_660)
        {
            _669 = in.region.z > in.region.x;
        }
        else
        {
            _669 = _660;
        }
        bool _677;
        if (_669)
        {
            _677 = in.region.w > in.region.y;
        }
        else
        {
            _677 = _669;
        }
        if (_677)
        {
            int2 p = int2(floor(st - float2(0.5)));
            float2 d = fract(st - float2(0.5));
            int2 param_4 = p;
            int param_5 = py;
            uint param_6 = v;
            float3 param_7 = c;
            int param_8 = n;
            float3 _702 = tap(param_4, param_5, param_6, param_7, param_8, draw, in.rgb, in.region, art, indices, palette);
            int2 param_9 = p + int2(1, 0);
            int param_10 = py;
            uint param_11 = v;
            float3 param_12 = c;
            int param_13 = n;
            float3 _715 = tap(param_9, param_10, param_11, param_12, param_13, draw, in.rgb, in.region, art, indices, palette);
            float3 u = mix(_702, _715, float3(d.x));
            int2 param_14 = p + int2(0, 1);
            int param_15 = py;
            uint param_16 = v;
            float3 param_17 = c;
            int param_18 = n;
            float3 _733 = tap(param_14, param_15, param_16, param_17, param_18, draw, in.rgb, in.region, art, indices, palette);
            int2 param_19 = p + int2(1);
            int param_20 = py;
            uint param_21 = v;
            float3 param_22 = c;
            int param_23 = n;
            float3 _746 = tap(param_19, param_20, param_21, param_22, param_23, draw, in.rgb, in.region, art, indices, palette);
            float3 l = mix(_733, _746, float3(d.x));
            c = mix(c, mix(u, l, float3(d.y)), float3(0.64999997615814208984375));
        }
        if (draw.shade == 2)
        {
            c *= in.rgb;
        }
    }
    bool unit = (in.light_mask & 32768) != 0;
    int mask = in.light_mask & 4095;
    bool _787 = ((draw.local_lights & (unit ? 2 : 1)) != 0) && (mask != 0);
    bool _795;
    if (_787)
    {
        _795 = in.pos.w > 0.0;
    }
    else
    {
        _795 = _787;
    }
    if (_795)
    {
        float3 world = in.pos.xyz / float3(in.pos.w);
        float3 light = float3(0.0);
        float _845;
        for (int k = 0; (mask != 0) && (k < 24); k += 2, mask = mask >> 1)
        {
            if ((mask & 1) == 0)
            {
                continue;
            }
            float4 src = _376.lamps[k];
            float3 d_1 = world - src.xyz;
            float v_1 = fast::max(0.0, 1.0 - (dot(d_1, d_1) * src.w));
            if (unit)
            {
                _845 = _376.lamps[k + 1].w;
            }
            else
            {
                _845 = 1.0;
            }
            float gain = _845;
            if (((draw.local_lights & 4) != 0) && (v_1 > 0.0))
            {
                float3 param_24 = src.xyz;
                float3 param_25 = d_1;
                int param_26 = k / 2;
                gain *= transmission(param_24, param_25, param_26, _376);
            }
            light += ((_376.lamps[k + 1].xyz * (v_1 * v_1)) * gain);
        }
        float3 gain_1 = light * c;
        c += (fast::max(float3(0.0), float3(1.0) - c) * (gain_1 / (float3(1.0) + gain_1)));
    }
    bool _909 = draw.cast_shadows != 0;
    bool _916;
    if (_909)
    {
        _916 = in.shadow_ids.x > 0;
    }
    else
    {
        _916 = _909;
    }
    if (_916)
    {
        float3 world_1 = in.pos.xyz / float3(in.pos.w);
        for (int i = 0; i < 4; i++)
        {
            int k_1 = 2 * (in.shadow_ids[i] - 1);
            if (k_1 < 0)
            {
                break;
            }
            float4 ctr = _376.casters[k_1];
            float4 mat = _376.casters[k_1 + 1];
            float2 delta = world_1.xz - ctr.xz;
            float2 v_2 = abs(float2(dot(mat.xy, delta), dot(mat.zw, delta)));
            float r = fast::max(v_2.x, v_2.y) + (fast::min(v_2.x, v_2.y) / 3.0);
            float coverage = (1.0 - smoothstep(256.0, 512.0, world_1.y - ctr.y)) * fast::clamp(1.0 + ((world_1.y - ctr.y) / 65536.0), 0.0, 1.0);
            float contact = 1.0 - smoothstep(4096.0, 16384.0, ctr.y - world_1.y);
            float profile = fast::max(0.0, 1.0 - (r * mix(r, r * r, contact)));
            c *= (1.0 - ((fast::min(0.800000011920928955078125, ctr.w * mix(1.2000000476837158203125, 1.519999980926513671875, contact)) * profile) * coverage));
        }
    }
    bool _1047 = (draw.surface_flags & 1) != 0;
    bool _1053;
    if (_1047)
    {
        _1053 = draw.shade == 0;
    }
    else
    {
        _1053 = _1047;
    }
    bool _1059;
    if (_1053)
    {
        _1059 = in.pos.w < 0.0;
    }
    else
    {
        _1059 = _1053;
    }
    bool _1066;
    if (_1059)
    {
        _1066 = in.pos.w > (-1.5);
    }
    else
    {
        _1066 = _1059;
    }
    if (_1066)
    {
        c *= smoothstep(0.0, 1.0, fast::max(in.pos.x, (-4.0) * in.pos.x));
    }
    bool _1082 = (draw.surface_flags & 2) != 0;
    bool _1088;
    if (_1082)
    {
        _1088 = in.pos.w < (-1.5);
    }
    else
    {
        _1088 = _1082;
    }
    if (_1088)
    {
        c *= (1.0 + ((in.pos.w + 2.0) * (1.0 - smoothstep(0.0, 1.0, fast::max(fast::max(in.pos.x, in.pos.y), in.pos.z)))));
    }
    if (draw.midtones != 0.0)
    {
        c = fast::clamp(c, float3(0.0), float3(1.0));
        c += ((c * draw.midtones) * (float3(1.0) - c));
    }
    out.out_color = float4(fast::clamp(c, float3(0.0), float3(1.0)), a);
    return out;
}
