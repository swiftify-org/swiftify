/*
 * Swiftify, a spotify player for desktop
 * Copyright (C) 2026  shred0s
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <https://www.gnu.org/licenses/>.
 */

#version 440

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec2 texelStep;
    float sigma;
    vec4 ground;
    float composite;
};

layout(binding = 1) uniform sampler2D source;

const int reach = 14;

float eased(float from, float value)
{
    float t = clamp((value - from) / (1.0 - from), 0.0, 1.0);
    return t * t * t * (t * (t * 6.0 - 15.0) + 10.0);
}

void main()
{
    float deviation = mix(sigma, 1.2, eased(0.2, qt_TexCoord0.y));
    float spread = -0.5 / (deviation * deviation);
    vec4 total = texture(source, qt_TexCoord0);
    float weights = 1.0;
    for (int i = 1; i <= reach; i++) {
        float weight = exp(float(i * i) * spread);
        vec2 offset = texelStep * float(i);
        total += weight * (texture(source, qt_TexCoord0 + offset) + texture(source, qt_TexCoord0 - offset));
        weights += 2.0 * weight;
    }
    vec4 blurred = total / weights;
    vec4 covered = blurred + ground * (1.0 - blurred.a);
    float shown = 1.0 - eased(0.3, qt_TexCoord0.y);
    fragColor = mix(blurred, covered * shown, composite) * qt_Opacity;
}
