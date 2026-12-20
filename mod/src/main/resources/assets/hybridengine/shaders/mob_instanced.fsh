#version 150
// 7.8 mob instancing parca golgelendiricisi: vanilla entity.fsh (uCutout >= 0: ALPHA_CUTOUT, entity_solid: -1; overlay yok) + fog.glsl.
layout(std140) uniform Fog {
    vec4 FogColor;
    float FogEnvironmentalStart;
    float FogEnvironmentalEnd;
    float FogRenderDistanceStart;
    float FogRenderDistanceEnd;
    float FogSkyEnd;
    float FogCloudsEnd;
};

uniform sampler2D Sampler0;
uniform float uCutout;

in float sphericalVertexDistance;
in float cylindricalVertexDistance;
in vec4 vertexColor;
in vec4 lightMapColor;
in vec2 texCoord0;

out vec4 fragColor;

float linear_fog_value(float d, float s, float e) {
    if (d <= s) return 0.0;
    if (d >= e) return 1.0;
    return (d - s) / (e - s);
}

void main() {
    vec4 color = texture(Sampler0, texCoord0);
    if (color.a < uCutout) discard;
    color *= vertexColor;
    color *= lightMapColor;
    float f = max(linear_fog_value(sphericalVertexDistance, FogEnvironmentalStart, FogEnvironmentalEnd),
                  linear_fog_value(cylindricalVertexDistance, FogRenderDistanceStart, FogRenderDistanceEnd));
    fragColor = vec4(mix(color.rgb, FogColor.rgb, f * FogColor.a), color.a);
}
