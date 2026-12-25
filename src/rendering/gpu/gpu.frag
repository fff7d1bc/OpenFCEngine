#version 450
#extension GL_EXT_samplerless_texture_functions : require

layout(location = 0) in vec2 uv;
layout(location = 1) in vec3 rgb;
layout(location = 2) in float row;
layout(location = 3) in vec4 pos;
layout(location = 4) flat in ivec4 shadow_ids;
layout(location = 5) flat in ivec4 region;
layout(location = 6) flat in int light_mask;
layout(location = 0) out vec4 out_color;

layout(set = 2, binding = 0) uniform utexture2D indices;
layout(set = 2, binding = 1) uniform utexture2D palette;
layout(set = 2, binding = 2) uniform utexture2D art;

layout(std140, set = 3, binding = 0) uniform Draw {
    int shade;
    float alpha;
    int detail;  // 0 uses the indexed page, otherwise 1, 2 or 4 texels per axis
    int filter_world;
    int cast_shadows;
    int local_lights;
    int surface_flags;
    float midtones;
} draw;

layout(std140, set = 3, binding = 1) uniform Lighting {
    vec4 casters[192];  // center and strength, then the two inverse basis vectors
    vec4 lamps[24];     // center and inverse reach squared, then color and unit response
    vec4 panels[20];
    vec4 cover[3];      // per-lamp wall masks, four lamps per vector
};

// Match enum hd_shade in scene_data.h. HD_INDEXED (1) takes the plain RGB565 path.
const int HD_SOLID = 0;
const int HD_TINTED = 2;
const int HD_FLAT_ADD_SUB = 3;
const int HD_MARKED = 4;
const int HD_MARKED_TINT = 5;
const int HD_MASKED_ADD = 6;

vec3 color(uint v) {
    // The two PC tint tables drop the low green bit. One clamps the tint
    // before the five-bit product, the other clamps the result instead.
    if (draw.shade == HD_FLAT_ADD_SUB || draw.shade == HD_MARKED_TINT) {
        uvec3 q = uvec3((v >> 11u) & 31u, (v >> 6u) & 31u, v & 31u);
        uvec3 m = uvec3(round(rgb * 128.0));
        if (draw.shade == HD_FLAT_ADD_SUB)
            q = (q * (min(m, uvec3(127u)) >> 2u)) >> 5u;
        else
            q = min((q * m) >> 7u, uvec3(31u));
        return vec3(float(q.r) / 31.0, float(q.g * 2u) / 63.0, float(q.b) / 31.0);
    }
    if (draw.shade == HD_MARKED) v &= ~32u;
    return vec3(float((v >> 11u) & 31u) / 31.0,
                float((v >> 5u) & 63u) / 63.0, float(v & 31u) / 31.0);
}

int pageShift() {
    return draw.detail == 4 ? 2 : draw.detail == 2 ? 1 : 0;
}

vec3 resolve(ivec2 p, ivec2 tc, int y, uint v) {
    // A covered MSAA sample can have its pixel center outside the UV bounds.
    if (draw.detail == 0 || any(lessThan(tc, region.xy)) || any(greaterThan(tc, region.zw)))
        return color(v);

    // At an enlarged face's edge, read the original texel from the appended
    // 256x256 source block. Its rows are packed across the enlarged width.
    if (draw.detail > 1 && (any(lessThanEqual(tc, region.xy)) || any(greaterThanEqual(tc, region.zw))))
        p = ivec2(tc.x + (tc.y & (draw.detail - 1)) * 256, draw.detail * 256 + (tc.y >> pageShift()));

    uint px = texelFetch(art, p, 0).r;
    uvec3 q = uvec3((px >> 10u) & 31u, (px >> 5u) & 31u, px & 31u);
    q = min((q * uint(y) + 16u) >> 5u, uvec3(31u));
    return color((q.r << 11u) | (q.g << 6u) | q.b | (v & 32u));
}

// Keep filtering on the same face and on the same side of a coverage change.
vec3 tap(ivec2 p, int y, uint v, vec3 center, int n) {
    p = clamp(p, region.xy * n, (region.zw + 1) * n - 1);
    ivec2 tc = p >> pageShift();
    uint i = texelFetch(indices, tc, 0).r;
    if (i == 0u) return center;
    uint w = texelFetch(palette, ivec2(int(i), y), 0).r;
    if (draw.shade >= HD_MARKED && ((v ^ w) & 32u) != 0u) return center;
    return resolve(p, tc, y, w);
}

// Intersect the actual light-to-surface segment, including height.
// Soften contact as the source passes a wall. A panel cannot shadow
// itself. A covered patch keeps the underlying baked lighting.
float transmission(vec3 src, vec3 ray, int lamp) {
    int bits = int(cover[lamp / 4][lamp % 4]);
    float blocked = 0.0;
    for (int i = 0; bits != 0 && i < 20; ++i, bits >>= 1) {
        if ((bits & 1) == 0) continue;
        vec4 wall = panels[i];
        bool fixedX = wall.x > 0.0;
        float distanceToWall = abs(wall.x) - 1.0 - (fixedX ? src.x : src.z);
        float travel = fixedX ? ray.x : ray.z;
        if (abs(travel) < 1.0) continue;
        float t = distanceToWall / travel;
        if (t <= 0.0 || t >= 1.0 || abs(travel - distanceToWall) < 0.5) continue;
        vec3 hit = src + t * ray;
        float along = (fixedX ? hit.z : hit.x) - wall.y;
        // Shrink the penumbra to zero at a contact edge. The two
        // halves of a shared tile edge must add to full coverage.
        float width = max(0.5, (1.0 - t) * 1024.0);
        float u = min(along, 8192.0 - along);
        float v = min(hit.y - wall.z, wall.w - hit.y);
        float area = smoothstep(-width, width, u) * smoothstep(-width, width, v);
        blocked += smoothstep(32.0, 384.0, abs(distanceToWall)) * area;
        if (blocked >= 1.0) return 0.0;
    }
    return 1.0 - blocked;
}

void main() {
    vec3 c = rgb;
    float a = draw.alpha;
    if (draw.shade != HD_SOLID) {
        ivec2 tc = ivec2(floor(uv)) & ivec2(255);
        uint ix = texelFetch(indices, tc, 0).r;
        if (ix == 0u) discard;
        // The original flash already shows through the cutouts. On the
        // surface itself restore its vertex color without a second tint.
        if (draw.shade == HD_MASKED_ADD) {
            out_color = vec4(clamp(c, 0, 1), a);
            return;
        }
        int py = clamp(int(floor(row)), 0, textureSize(palette, 0).y - 1);
        uint v = texelFetch(palette, ivec2(int(ix), py), 0).r;
        if (draw.shade >= HD_MARKED && (v & 32u) != 0u) a = 0.5;

        int n = max(1, draw.detail);
        vec2 st = uv * float(n);
        c = resolve(tc * n + ivec2(fract(uv) * float(n)), tc, py, v);
        if (draw.filter_world != 0 && region.z > region.x && region.w > region.y) {
            ivec2 p = ivec2(floor(st - 0.5));
            vec2 d = fract(st - 0.5);
            vec3 u = mix(tap(p, py, v, c, n), tap(p + ivec2(1, 0), py, v, c, n), d.x);
            vec3 l = mix(tap(p + ivec2(0, 1), py, v, c, n), tap(p + ivec2(1, 1), py, v, c, n), d.x);
            c = mix(c, mix(u, l, d.y), 0.65);
        }
        if (draw.shade == HD_TINTED) c *= rgb;
    }

    // Recover the surface hit from the interpolated position divided by depth.
    // Each channel can brighten only in proportion to its available headroom.
    bool unit = (light_mask & 32768) != 0;
    int mask = light_mask & 4095;
    if ((draw.local_lights & (unit ? 2 : 1)) != 0 && mask != 0 && pos.w > 0.0) {
        vec3 world = pos.xyz / pos.w;
        vec3 light = vec3(0);
        for (int k = 0; mask != 0 && k < 24; k += 2, mask >>= 1) {
            if ((mask & 1) == 0) continue;
            vec4 src = lamps[k];
            vec3 d = world - src.xyz;
            float v = max(0.0, 1.0 - dot(d, d) * src.w);
            float gain = unit ? lamps[k + 1].w : 1.0;
            if ((draw.local_lights & 4) != 0 && v > 0.0)
                gain *= transmission(src.xyz, d, k / 2);
            light += lamps[k + 1].rgb * (v * v) * gain;
        }
        vec3 gain = light * c;
        c += max(vec3(0.0), 1.0 - c) * (gain / (1.0 + gain));
    }

    // Caster IDs are one-based. Each successive footprint darkens the receiver
    // with an octagonal profile that softens as the caster climbs.
    if (draw.cast_shadows != 0 && shadow_ids.x > 0) {
        vec3 world = pos.xyz / pos.w;
        for (int i = 0; i < 4; i++) {
            int k = 2 * (shadow_ids[i] - 1);
            if (k < 0) break;
            vec4 ctr = casters[k];
            vec4 mat = casters[k + 1];
            vec2 delta = world.xz - ctr.xz;
            vec2 v = abs(vec2(dot(mat.xy, delta), dot(mat.zw, delta)));
            float r = max(v.x, v.y) + min(v.x, v.y) / 3.0;
            float coverage = (1.0 - smoothstep(256.0, 512.0, world.y - ctr.y))
                           * clamp(1.0 + (world.y - ctr.y) / 65536.0, 0.0, 1.0);
            float contact = 1.0 - smoothstep(4096.0, 16384.0, ctr.y - world.y);
            float profile = max(0.0, 1.0 - r * mix(r, r * r, contact));
            c *= 1.0 - min(0.80, ctr.w * mix(1.20, 1.52, contact)) * profile * coverage;
        }
    }

    // W = -1 marks a soft glow. W = -2 minus the fade strength marks a flame.
    if ((draw.surface_flags & 1) != 0 && draw.shade == HD_SOLID && pos.w < 0.0 && pos.w > -1.5)
        c *= smoothstep(0.0, 1.0, max(pos.x, -4.0 * pos.x));
    if ((draw.surface_flags & 2) != 0 && pos.w < -1.5)
        c *= 1.0 + (pos.w + 2.0) * (1.0 - smoothstep(0.0, 1.0, max(max(pos.x, pos.y), pos.z)));
    if (draw.midtones != 0.0) {
        c = clamp(c, 0.0, 1.0);
        c += draw.midtones * c * (1.0 - c);
    }
    out_color = vec4(clamp(c, 0, 1), a);
}
