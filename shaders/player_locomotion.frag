#version 330 core
in vec3 world;
in vec3 tint;
uniform vec3 eye;
uniform vec3 feet[2];
uniform vec3 wrists[2];
uniform vec2 wristWeights;
uniform bool course;
out vec4 outColor;

float grid(vec2 p) {
    vec2 edge = abs(fract(p - .5) - .5) / max(fwidth(p), vec2(.0001));
    return 1. - smoothstep(.3, 1., min(edge.x, edge.y));
}

float contact(vec3 p) {
    p.z -= .04;
    return exp(-50. * dot(p.xz, p.xz) - 15. * abs(p.y));
}

void main() {
    vec3 n = normalize(cross(dFdx(world), dFdy(world)));
    vec3 light = normalize(vec3(-.6, 1., .42));
    vec3 base = tint;
    if (course) {
        float lines = grid(world.xz * 2.) * .045 + grid(world.xz * .5) * .095;
        if (n.y > .7) {
            base -= lines;
            // Contrasting nosings on each tread and parallel lane markings.
            if (abs(world.x) < 1.25 && world.y > .1 && world.z > -1.11 &&
                mod(-world.z + .002, .55) < .045) base = vec3(1., .62, .18);
            if (world.y < .01 && world.z > .02 && world.z < 10. &&
                abs(abs(mod(world.x + 2., 4.) - 2.) - 1.25) < .017 && abs(world.x) < 6.)
                base = vec3(.96);
        }
        vec3 offset = world - .5 * (feet[0] + feet[1]);
        float brace = max(wristWeights.x, wristWeights.y);
        if (brace > 0.) {
            vec3 center = (wristWeights.x * wrists[0] + wristWeights.y * wrists[1]) / (wristWeights.x + wristWeights.y);
            vec3 span = center - .5 * (feet[0] + feet[1]);
            offset -= brace * span * clamp(dot(offset.xz, span.xz) / max(dot(span.xz, span.xz), .001), .12, .85);
        }
        float shadow = .22 * exp(-4. * dot(offset.xz, offset.xz));
        shadow += .38 * (contact(world - feet[0]) + contact(world - feet[1]));
        shadow += brace * .21 * exp(-13. * dot(offset.xz, offset.xz));
        shadow += .45 * dot(wristWeights, vec2(contact(world - wrists[0]), contact(world - wrists[1])));
        base *= 1. - min(.65, shadow);
    }
    float diffuse = max(dot(n, light), 0.);
    vec3 color = base * (.53 + .49 * diffuse + .10 * n.y);
    if (!course) {
        float rim = pow(1. - max(dot(n, normalize(eye - world)), 0.), 3.);
        color += vec3(.14, .18, .2) * rim;
    }
    outColor = vec4(mix(color, vec3(.83,.88,.92), smoothstep(5., 25., distance(eye, world))), 1);
}
