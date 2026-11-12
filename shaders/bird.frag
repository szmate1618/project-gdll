#version 330 core
in vec2 vUv;
in vec3 vNormal;
flat in float vOpacity;
uniform sampler2D uAtlas;
uniform vec3 uDayNightTint;
uniform bool uEyesightEnabled;
uniform vec3 uEyesight;
out vec4 fragColor;
vec3 srgbToLinear(vec3 color) {
    return mix(color / 12.92, pow((color + 0.055) / 1.055, vec3(2.4)),
               step(vec3(0.04045), color));
}
vec3 linearToSrgb(vec3 color) {
    return mix(color * 12.92, 1.055 * pow(max(color, vec3(0.0)), vec3(1.0 / 2.4)) - 0.055,
               step(vec3(0.0031308), color));
}
void main() {
    if (vOpacity <= 0.0) discard;
    vec4 color = texture(uAtlas, vUv);
    if (color.a < .5) discard;
    vec3 normal = normalize(vNormal);
    if (!gl_FrontFacing) normal = -normal;
    float shade = .45 + .55 * max(dot(normal, normalize(vec3(-.3, .85, .5))), 0);
    vec3 shaded = color.rgb * shade * uDayNightTint;
    if (uEyesightEnabled && uEyesight.x != 1.0) {
        vec3 linearColor = srgbToLinear(shaded);
        float luminance = dot(linearColor, vec3(0.2126, 0.7152, 0.0722));
        shaded = linearToSrgb(max(mix(vec3(luminance), linearColor, uEyesight.x), vec3(0.0)));
    }
    fragColor = vec4(shaded, vOpacity);
}
