#version 330 core
in vec2 vUv;
in vec3 vNormal;
in vec3 vWorldPosition;
flat in float vOpacity;
uniform sampler2D uAtlas;
uniform vec3 uDayNightTint;
uniform bool uEyesightEnabled;
uniform vec3 uEyesight;
uniform vec3 uEye;
uniform vec3 uHazeColor;
uniform float uHazeDensity;
uniform float uHazeStart;
uniform vec4 uGroundFog; // Base Y, inverse layer height, density, clear distance.
uniform float uActorFogScale;
out vec4 fragColor;

// Same fixed world-height layer as basic.frag. Integrate density along the
// camera ray, including crossings above and below the bounded linear ramp.
float groundFogDepth(float distanceFromEye) {
    float fogLength = max(distanceFromEye - uGroundFog.w, 0.0);
    if (uGroundFog.z <= 0.0 || fogLength <= 0.0) return 0.0;
    float startY = mix(uEye.y, vWorldPosition.y, uGroundFog.w / distanceFromEye);
    float a = (startY - uGroundFog.x) * uGroundFog.y;
    float b = (vWorldPosition.y - uGroundFog.x) * uGroundFog.y;
    float low = min(a, b), high = max(a, b);
    float span = high - low;
    float average;
    if (span < 0.0001) {
        average = clamp(1.0 - (a + b) * 0.5, 0.0, 1.0);
    } else {
        float belowFraction = clamp(-low / span, 0.0, 1.0);
        float rampLow = clamp(low, 0.0, 1.0);
        float rampHigh = clamp(high, 0.0, 1.0);
        float rampFraction = (rampHigh - rampLow) / span;
        average = belowFraction + rampFraction * (1.0 - (rampLow + rampHigh) * 0.5);
    }
    return uGroundFog.z * fogLength * average;
}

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
    bool fog = uHazeDensity > 0.0 || uGroundFog.z > 0.0;
    bool saturation = uEyesightEnabled && uEyesight.x != 1.0;
    if (fog || saturation) {
        vec3 linearColor = srgbToLinear(shaded);
        if (fog) {
            float distanceFromEye = length(vWorldPosition - uEye);
            float opticalDepth = max(uHazeDensity, 0.0) * max(distanceFromEye - uHazeStart, 0.0)
                               + groundFogDepth(distanceFromEye);
            float transmission = mix(1.0, exp(-opticalDepth), uActorFogScale);
            linearColor = mix(uHazeColor, linearColor, transmission);
        }
        if (saturation) {
            float luminance = dot(linearColor, vec3(0.2126, 0.7152, 0.0722));
            linearColor = max(mix(vec3(luminance), linearColor, uEyesight.x), vec3(0.0));
        }
        shaded = linearToSrgb(linearColor);
    }
    fragColor = vec4(shaded, vOpacity);
}
