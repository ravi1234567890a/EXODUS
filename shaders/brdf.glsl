// Standard metal/rough surface: GGX with height-correlated Smith visibility and Schlick Fresnel, over Lambert.
#ifndef EXO_BRDF_GLSL
#define EXO_BRDF_GLSL

struct Surface {
    vec3 baseColor;
    vec3 normal;
    float roughness; // perceptual
    float metallic;
    float occlusion;
    vec3 emissive;
};

float distributionGGX(float nDotH, float a) {
    float a2 = a * a;
    float d = (nDotH * a2 - nDotH) * nDotH + 1.0;
    return a2 / (PI * d * d);
}

float visibilitySmith(float nDotV, float nDotL, float a) {
    float a2 = a * a;
    float v = nDotL * sqrt(nDotV * nDotV * (1.0 - a2) + a2);
    float l = nDotV * sqrt(nDotL * nDotL * (1.0 - a2) + a2);
    return 0.5 / max(v + l, 1e-6);
}

// Luminance leaving towards `v` for light arriving from `l` with the given illuminance on a facing surface.
vec3 shadeDirect(Surface s, vec3 v, vec3 l, vec3 illuminance) {
    float nDotL = dot(s.normal, l);
    if (nDotL <= 0.0) return vec3(0.0);
    float nDotV = max(dot(s.normal, v), 1e-4);
    vec3 h = normalize(v + l);
    float nDotH = clamp(dot(s.normal, h), 0.0, 1.0);
    float vDotH = clamp(dot(v, h), 0.0, 1.0);
    float a = max(s.roughness * s.roughness, 0.002);
    vec3 f0 = mix(vec3(0.04), s.baseColor, s.metallic);
    vec3 fresnel = f0 + (1.0 - f0) * pow(1.0 - vDotH, 5.0);
    vec3 specular = fresnel * distributionGGX(nDotH, a) * visibilitySmith(nDotV, nDotL, a);
    vec3 diffuse = (1.0 - fresnel) * (1.0 - s.metallic) * s.baseColor / PI;
    return (diffuse + specular) * illuminance * nDotL;
}

// Surrounding light: `around` is what the diffuse part receives, `mirrored` what the surface reflects towards the eye,
// both as uniform luminance. Uses Karis' analytic fit for the split-sum specular term.
vec3 shadeAmbient(Surface s, vec3 v, vec3 around, vec3 mirrored) {
    float nDotV = clamp(dot(s.normal, v), 0.0, 1.0);
    vec3 f0 = mix(vec3(0.04), s.baseColor, s.metallic);
    vec4 r = s.roughness * vec4(-1.0, -0.0275, -0.572, 0.022) + vec4(1.0, 0.0425, 1.04, -0.04);
    float a004 = min(r.x * r.x, exp2(-9.28 * nDotV)) * r.x + r.y;
    vec2 ab = vec2(-1.04, 1.04) * a004 + r.zw;
    vec3 specular = f0 * ab.x + ab.y;
    vec3 diffuse = s.baseColor * (1.0 - s.metallic);
    return (diffuse * around + specular * mirrored) * s.occlusion;
}

#endif
