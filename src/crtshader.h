// SPDX-License-Identifier: GPL-2.0-or-later
// CRT Glass fragment shader (GLSL 1.40 / core). A legacy GLSL variant is derived
// from this source at runtime for drivers that cannot use core shaders.
// preview/build.mjs copies this exact source into the browser preview.
#pragma once

static const char kCrtFragmentShader[] = R"GLSL(#version 140

uniform sampler2D sampler;

uniform vec2  resolution;       // output size in device pixels
uniform float time;             // seconds, only advances when noise/flicker are on

uniform float curvature;        // 0 = flat, 0.02 - 0.06 = subtle bulge
uniform float cornerRadius;     // rounded tube corners, px
uniform float bezelSize;        // plastic frame around the tube, px (shrinks the picture)
uniform float sharpness;        // 0 = plain bilinear, 1 = nearly pixel-exact sampling of the desktop
uniform float scanlineStrength; // 0..1
uniform float scanlineSize;     // px per scanline
uniform float maskStrength;     // 0..1, RGB phosphor slot mask
uniform float maskSize;         // px per phosphor stripe
uniform float bloomStrength;    // 0..1, phosphor glow / halation
uniform float bloomRadius;      // px
uniform float glare;            // 0..1, reflection on the glass
uniform float vignette;         // 0..1
uniform float brightness;       // compensates the darkening of mask/scanlines
uniform float aberration;       // chromatic aberration at the edges, px
uniform float monochrome;       // 0..1, single-colour phosphor
uniform vec3  tint;             // phosphor colour used by monochrome
uniform float noise;            // 0..1, animated grain
uniform float flicker;          // 0..1, animated brightness flicker

in vec2 texcoord0;
out vec4 fragColor;

float hash(vec2 p)
{
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

vec2 warp(vec2 uv)
{
    vec2 c = uv * 2.0 - 1.0;
    // Barrel distortion: edge midpoints stay put, the corners get pulled in,
    // so no desktop content is lost - the tube border shows instead.
    c *= 1.0 + curvature * (c.yx * c.yx);
    return c * 0.5 + 0.5;
}

// Curvature resamples the desktop; plain bilinear filtering would soften text
// everywhere. Squeeze the blend between neighbouring texels so pixels stay crisp
// and only their edges are smoothed.
vec2 sharpen(vec2 uv)
{
    vec2 t = uv * resolution;
    vec2 base = floor(t - 0.5) + 0.5;
    vec2 f = clamp((t - base - 0.5) * mix(1.0, 6.0, sharpness) + 0.5, 0.0, 1.0);
    return (base + f) / resolution;
}

// Signed distance (px) to the rounded tube outline; negative = inside the glass.
float tubeDistance(vec2 uv, vec2 tubeSize)
{
    vec2 p = (uv - 0.5) * tubeSize;
    vec2 q = abs(p) - (tubeSize * 0.5 - vec2(cornerRadius));
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - cornerRadius;
}

vec3 phosphorMask(vec2 pos)
{
    vec2 cell = floor(pos / maskSize);
    float sub = mod(cell.x, 3.0);
    vec3 m = vec3(1.0 - maskStrength);
    if (sub < 0.5) {
        m.r = 1.0;
    } else if (sub < 1.5) {
        m.g = 1.0;
    } else {
        m.b = 1.0;
    }
    // Slot mask: a dark gap every 4 rows, staggered on every other triad.
    float triad = floor(cell.x / 3.0);
    float row = mod(cell.y + mod(triad, 2.0) * 2.0, 4.0);
    if (row < 0.5) {
        m *= 1.0 - maskStrength * 0.6;
    }
    return m;
}

vec3 tap(vec2 uv)
{
    return texture(sampler, clamp(uv, 0.0, 1.0)).rgb;
}

vec3 blurred(vec2 uv, float radius)
{
    // 8-tap ring blur with fixed offsets: four taps at the full radius, four
    // diagonal ones at half of it. Bilinear filtering does the rest.
    vec2 px = radius / resolution;
    vec2 d = px * 0.35355339;
    vec3 sum = tap(uv + vec2(px.x, 0.0)) + tap(uv - vec2(px.x, 0.0))
             + tap(uv + vec2(0.0, px.y)) + tap(uv - vec2(0.0, px.y))
             + tap(uv + d) + tap(uv - d)
             + tap(uv + vec2(d.x, -d.y)) + tap(uv + vec2(-d.x, d.y));
    return sum * 0.125;
}

vec3 applyMono(vec3 c)
{
    float l = dot(c, vec3(0.299, 0.587, 0.114));
    return mix(c, l * tint * 1.6, monochrome);
}

void main()
{
    vec2 tubeSize = resolution - vec2(2.0 * bezelSize);
    vec2 uv0 = (texcoord0 * resolution - vec2(bezelSize)) / tubeSize;
    vec2 uv = warp(uv0);
    float dist = tubeDistance(uv, tubeSize);

    if (dist > 1.0) {
        // Outside the glass: black tube rim, then the plastic bezel that
        // catches a little of the screen's light.
        vec3 frame = vec3(0.0);
        if (bezelSize > 0.0) {
            float t = clamp((dist - 4.0) / max(bezelSize, 1.0), 0.0, 1.0);
            vec3 plastic = mix(vec3(0.09), vec3(0.035), t);
            plastic += vec3(0.05) * smoothstep(0.6, 0.0, texcoord0.y); // top light
            vec3 spill = applyMono(blurred(clamp(uv, 0.0, 1.0), bloomRadius * 6.0 + 8.0));
            plastic += spill * 0.35 * exp(-dist / (bezelSize * 0.35));
            float rim = smoothstep(1.0, 4.0, dist);
            frame = plastic * rim;
        }
        fragColor = vec4(frame, 1.0);
        return;
    }
    float edge = 1.0 - smoothstep(-1.0, 1.0, dist);

    vec3 col = texture(sampler, sharpen(uv)).rgb;
    if (aberration > 0.0) {
        vec2 off = (uv - 0.5) * (2.0 * aberration / tubeSize.x);
        col.r = texture(sampler, sharpen(uv + off)).r;
        col.b = texture(sampler, sharpen(uv - off)).b;
    }

    if (bloomStrength > 0.0) {
        vec3 b = blurred(uv, bloomRadius);
        col += b * b * bloomStrength * 1.5;
    }
    col = applyMono(col);

    // Scanlines follow the (warped) picture; bright pixels bloom over the gap.
    float lum = dot(col, vec3(0.299, 0.587, 0.114));
    float s = 0.5 - 0.5 * cos(6.2831853 * uv.y * tubeSize.y / scanlineSize);
    float beam = mix(s, 1.0, clamp(lum, 0.0, 1.0) * 0.4);
    col *= mix(1.0, beam, scanlineStrength);

    // The phosphor mask sits on the glass, so it uses unwarped screen pixels.
    col *= phosphorMask(gl_FragCoord.xy);

    vec2 v = uv * (1.0 - uv);
    float vig = pow(clamp(v.x * v.y * 16.0, 0.0, 1.0), 0.25);
    col *= mix(1.0, vig, vignette);

    col *= brightness;
    if (flicker > 0.0) {
        col *= 1.0 - flicker * (0.5 + 0.5 * sin(time * 110.0)) * 0.25;
    }
    if (noise > 0.0) {
        col += (hash(gl_FragCoord.xy + fract(time) * 913.0) - 0.5) * noise * 0.35;
    }

    // Glass: a soft diagonal reflection plus a bright lip along the curved edge.
    if (glare > 0.0) {
        vec2 g = uv0 - vec2(0.18, 0.12);
        float spot = exp(-dot(g * vec2(1.6, 2.4), g * vec2(1.6, 2.4)) * 6.0);
        float streak = exp(-pow((uv0.x + uv0.y * 0.35 - 0.12) * 9.0, 2.0)) * smoothstep(0.9, 0.1, uv0.y);
        float lip = exp(dist / 10.0) * 0.6;
        col += vec3(0.85, 0.9, 1.0) * glare * (spot * 0.20 + streak * 0.10 + lip * 0.15);
    }

    // No upper clamp: on HDR / wide-gamut outputs KWin renders in linear light,
    // where white can be above 1.0.
    fragColor = vec4(max(col, 0.0) * edge, 1.0);
}
)GLSL";
