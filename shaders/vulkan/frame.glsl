layout(set=0, binding=0, std140) uniform Frame {
    mat4 viewProjection;
    mat4 inverseViewProjection;
    mat4 lightProjection;
    vec4 eye;
    vec4 sunlight;
    vec4 sunColor;
    vec4 ambient;
    vec4 settings; // shadow texel size, haze, manual sRGB output, shadow distance
} frame;

vec3 displayColor(vec3 linearColor) {
    if (frame.settings.z == 0.0) return linearColor;
    vec3 c = max(linearColor, vec3(0));
    return mix(12.92*c, 1.055*pow(c, vec3(1.0/2.4)) - 0.055, greaterThan(c,vec3(0.0031308)));
}
const vec3 horizon = vec3(.64,.76,.83);
