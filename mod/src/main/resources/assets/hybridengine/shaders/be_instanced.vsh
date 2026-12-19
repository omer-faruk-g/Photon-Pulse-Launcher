#version 150
// 7.5 blok varligi instancing: kapali sandiklar tek cizimde. Golgelendirme vanilla entity.vsh (entity_cutout) ile
// ayni: iki yonlu isik (Lighting UBO), isik haritasi (Sampler2), sis (Fog UBO), projeksiyon (Projection UBO).
// Model koordinatlari blok-yerel (0..1), yon donusu blok merkezi etrafinda Y ekseninde (ChestRenderer ile ayni).
// (Yorumlar ASCII.)
layout(std140) uniform Projection {
    mat4 ProjMat;
};

layout(std140) uniform Lighting {
    vec3 Light0_Direction;
    vec3 Light1_Direction;
};

in vec3 Position;
in vec2 UV0;
in vec3 Normal;
in vec4 iPosRot;   // xyz kamera-goreli blok kosesi, w = Y donusu (radyan)
in vec4 iSprite;   // u0 v0 u1 v1 (sandik atlasi)
in vec2 iLight;    // (blok, gokyuzu) isik koordinati, vanilla UV2

uniform mat4 uModelView;
uniform sampler2D Sampler2;

out float sphericalVertexDistance;
out float cylindricalVertexDistance;
out vec4 vertexColor;
out vec4 lightMapColor;
out vec2 texCoord0;

void main() {
    float s = sin(iPosRot.w), c = cos(iPosRot.w);
    mat3 r = mat3(c, 0.0, -s, 0.0, 1.0, 0.0, s, 0.0, c);
    vec3 p = r * (Position - vec3(0.5)) + vec3(0.5) + iPosRot.xyz;
    vec3 n = r * Normal;
    gl_Position = ProjMat * uModelView * vec4(p, 1.0);
    sphericalVertexDistance = length(p);
    cylindricalVertexDistance = max(length(p.xz), abs(p.y));
    float l0 = max(0.0, dot(Light0_Direction, n));
    float l1 = max(0.0, dot(Light1_Direction, n));
    float acc = min(1.0, (l0 + l1) * 0.6 + 0.4);
    vertexColor = vec4(vec3(acc), 1.0);
    lightMapColor = texelFetch(Sampler2, ivec2(iLight) / 16, 0);
    texCoord0 = mix(iSprite.xy, iSprite.zw, UV0);
}
