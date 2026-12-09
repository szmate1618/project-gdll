#version 330 core
layout(location = 0) in vec4 aSeed;
uniform mat4 uView, uProjection;
uniform vec3 uEye;
uniform float uTime;
uniform sampler2D uShelterMap;
uniform vec4 uShelter;
uniform vec4 uWheels[4 * SPRAY_CARS];
uniform vec4 uMotion[SPRAY_CARS];
out vec2 vUV;
out vec3 vWorldPosition;
out float vFade;

void main() {
    int wheel = gl_InstanceID / SPRAY_PARTICLES;
    vec4 contact = uWheels[wheel];
    vec4 motion = uMotion[wheel / 4];
    vec3 local = (contact.xyz - uShelter.xyz) * uShelter.w + 0.5;
    vec2 heights = textureLod(uShelterMap, local.xz, 0.0).rg;
    // The top-down map also rejects airborne tires and covered ground.
    if (any(lessThanEqual(local, vec3(0.0))) || any(greaterThanEqual(local, vec3(1.0))) ||
        heights.g <= heights.r || abs(heights.g - local.y) > 0.22 * uShelter.w) {
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        return;
    }
    float speed = length(motion.xz);
    float strength = smoothstep(2.0, 15.0, speed);
    vec2 forward = motion.xz / speed;
    vec2 side = vec2(-forward.y, forward.x);
    // Stagger the births along each wake so it remains continuous.
    float phase = (float(gl_InstanceID % SPRAY_PARTICLES) + aSeed.z) / float(SPRAY_PARTICLES);
    float age = fract(uTime * 2.6 + phase + contact.w * 0.381966);
    bool bead = gl_InstanceID % 3 == 0;
    // Reconstruct a short trail from current wheel motion. No particle
    // history to reset on a camera cut, teleport or network correction.
    float trail = min(speed, 26.0) * age * (0.13 + 0.09 * aSeed.y);
    float spread = (aSeed.x - 0.5) * (0.22 + age * (0.55 + strength));
    vec2 xz = contact.xz - forward * trail + side * spread;
    float ground = uShelter.y + (heights.g - 0.5) / uShelter.w;
    float rise = age * (1.0 - 0.65 * age) * (0.38 + aSeed.y * 1.25) * strength;
    float slope = clamp(motion.y / speed, -0.3, 0.3);
    vWorldPosition = vec3(xz.x, ground + 0.055 + rise - slope * trail, xz.y);
    float size = (bead ? 0.036 : 0.20 + age * (0.72 + 0.55 * strength)) * aSeed.w;
    vFade = motion.w * strength * smoothstep(0.0, 0.12, age) * (1.0 - smoothstep(0.24, 1.0, age))
          * smoothstep(0.7, 1.7, length(vWorldPosition - uEye));
    vFade *= bead ? 3.2 : 1.0;
    const vec2 corners[6] = vec2[6](vec2(0,0), vec2(1,0), vec2(1,1),
                                    vec2(0,0), vec2(1,1), vec2(0,1));
    vUV = corners[gl_VertexID];
    vec4 center = uView * vec4(vWorldPosition, 1.0);
    center.xy += (vUV - 0.5) * vec2(size, size * 0.70);
    gl_Position = uProjection * center;
}
