#version 440
// SPDX-License-Identifier: GPL-3.0-or-later
//
// The finish of a faceplate's sheet metal, drawn as light on the paint
// underneath: white where the surface catches the light, black where it falls
// away. It is an overlay (premultiplied), so the paint's own colours show
// through. Everything is procedural and keyed by `seed`, so a panel looks the
// same each time. Coordinates are design pixels (the panel is 900 wide at its
// design size): the pattern scales with the panel as one piece, like the
// rest of the faceplate.
//
//   kind 1  brushed aluminium: fine streaks along the length, a soft sheen
//   kind 2  hammer finish: cellular dimples lit from the top left
//   kind 3  matte paint: the faint grain of a sprayed surface
//
// Every kind also gets the edge of a pressed panel: a lit top edge, a dark
// lower edge and a little falling-off of light toward the borders.

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec2 size;
    float kind;
    float seed;
} ubuf;

float hash21(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

vec2 hash22(vec2 p) {
    float n = hash21(p);
    return vec2(n, hash21(p + n + 17.0));
}

float value_noise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    float a = hash21(i);
    float b = hash21(i + vec2(1.0, 0.0));
    float c = hash21(i + vec2(0.0, 1.0));
    float d = hash21(i + vec2(1.0, 1.0));
    return mix(mix(a, b, f.x), mix(c, d, f.x), f.y);
}

// Distance to the nearest feature point of a jittered grid: a dimple's depth.
float cell_distance(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    float best = 8.0;
    for (int y = -1; y <= 1; ++y) {
        for (int x = -1; x <= 1; ++x) {
            vec2 g = vec2(float(x), float(y));
            vec2 o = hash22(i + g + ubuf.seed);
            best = min(best, length(g + o - f));
        }
    }
    return best;
}

float dimple(vec2 px) {
    // Wide, rounded dimples: the hammer's blows overlap, they do not facet.
    float d = cell_distance(px / 11.0);
    return 1.0 - smoothstep(0.0, 0.95, d) * smoothstep(0.0, 0.95, d);
}

void main() {
    vec2 px = qt_TexCoord0 * ubuf.size;
    float white = 0.0;
    float black = 0.0;

    if (ubuf.kind < 1.5) {
        // Streaks run along x: a low frequency across x, a high one across y.
        float streak = value_noise(vec2(px.x * 0.010, px.y * 1.6 + ubuf.seed)) * 0.55
                     + value_noise(vec2(px.x * 0.045, px.y * 3.3 + ubuf.seed * 3.0)) * 0.30
                     + hash21(vec2(floor(px.x * 0.4), floor(px.y) + ubuf.seed)) * 0.15;
        float s = streak - 0.5;
        white = max(s, 0.0) * 0.20;
        black = max(-s, 0.0) * 0.14;
        // The sheen of a light across a brushed sheet: a soft band, slanted.
        float band = (qt_TexCoord0.x - 0.30 - 0.22 * qt_TexCoord0.y) * 2.4;
        white += 0.085 * exp(-band * band);
    } else if (ubuf.kind < 2.5) {
        // A dimple's slope toward the light is lit, the one away is shadowed.
        vec2 l = vec2(1.6, 1.6);
        float lit = dimple(px - l) - dimple(px + l);
        white = max(lit, 0.0) * 0.36;
        black = max(-lit, 0.0) * 0.40 + dimple(px) * 0.03;
    } else {
        float g = hash21(floor(px) + ubuf.seed) - 0.5;
        float fine = value_noise(px * 0.7 + ubuf.seed) - 0.5;
        float s = g * 0.10 + fine * 0.05;
        white = max(s, 0.0);
        black = max(-s, 0.0);
    }

    // The pressed edge of the panel.
    float edge = min(min(px.x, ubuf.size.x - px.x), min(px.y, ubuf.size.y - px.y));
    black += 0.10 * (1.0 - smoothstep(0.0, 16.0, edge));
    white += px.y < 1.2 ? 0.20 : 0.0;
    black += px.y > ubuf.size.y - 1.8 ? 0.22 : 0.0;

    white = clamp(white, 0.0, 0.9);
    black = clamp(black, 0.0, 0.9);
    // White first, black over it: premultiplied.
    float a = 1.0 - (1.0 - white) * (1.0 - black);
    fragColor = vec4(vec3(white * (1.0 - black)), a) * ubuf.qt_Opacity;
}
