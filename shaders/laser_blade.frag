#version 330 core
flat in vec3 vStart;
flat in vec3 vEnd;
in vec3 vEye;
uniform vec3 uBlade;
uniform bool uHalo;
out vec4 fragColor;

void main() {
    // Measure the shortest distance from the eye ray to the finite blade.
    // Both passes use the same radius even when the tip points at the camera.
    vec3 ray = normalize(vEye);
    vec3 a = vStart - ray * dot(vStart, ray);
    vec3 axis = vEnd - vStart;
    vec3 d = axis - ray * dot(axis, ray);
    float t = clamp(-dot(a, d) / max(dot(d, d), 1e-8), 0.0, 1.0);
    float r = length(a + t * d) / uBlade.z;
    if (uHalo) {
        vec3 glow = vec3(.035, .31, 1.) * exp(-max(0., r - .8) * 1.3)
                  + vec3(0., .08, .37) * exp(-r * .47);
        fragColor = vec4(glow * (1. - smoothstep(4., 6., r)), 0.);
    } else {
        vec3 core = mix(vec3(.86, .97, 1.), vec3(.12, .53, 1.), smoothstep(.48, .98, r));
        fragColor = vec4(core, 1.);
    }
}
