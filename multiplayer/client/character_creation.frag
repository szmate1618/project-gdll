#version 330 core
in vec3 vPosition;
in vec2 vUV;
flat in int vFace;
flat in vec4 vGarment;
uniform sampler2DArray uPaint;
uniform mat3 uView;
uniform vec4 uBrush;
uniform bool uHover;
out vec4 color;
flat in int vFabric;
uniform int uPrint;
uniform float uCuff;
uniform vec3 uDyes[12];

// Patterns use bind-pose metres so seams and prints turn with the garment.
// Shirt print IDs correspond to the entries in assets/player/clothing/styles.inc.
int shirtPanel(vec3 p) {
    float x = abs(p.x), y = p.y;
    bool collar = y > 1.433 && length(vec2(x, (p.z + .018) * .81)) < .094;
    bool sleeve = x > .181 - max(y - 1.305, 0.) * .36;
    bool cuff = x > .182 && y < (uPrint >= 10 ? .96 : 1.298);
    bool hem = y < 1.024 && x < .19;
    bool trim = collar || cuff;
    if (uPrint == 2) { // Summit
        if (trim) return 2;
        float peak = y + .68 * x;
        if (sleeve || peak < 1.328 || peak >= 1.45) return 0;
        return peak < 1.411 ? 1 : 2;
    }
    if (uPrint == 3) return trim ? 2 : y < 1.39 && mod(y - 1., .074) < .034 ? 1 : 0;
    if (uPrint == 4) { // Varsity 07
        if (collar) return 1;
        if (sleeve) return y > 1.31 && y < 1.341 ? 1 : y > 1.352 && y < 1.368 ? 2 : 0;
        float u = p.z > 0. ? p.x : -p.x;
        float a = abs(u) - .052, v = y - 1.245;
        if (v < 0. || v > .141 || abs(a) > .042) return 0;
        if (u > 0.) return v > .116 || abs(a - .44 * (v - .054)) < .012 ? 1 : 0;
        float b = abs(v - .0705);
        return abs(a) + b <= .095 && (abs(a) > .021 || b > .048) ? 1 : 0;
    }
    if (uPrint == 5) {
        float dx = abs(p.x - .082);
        if (p.z > 0. && dx < .046 && y < 1.37 && y > 1.25 + dx * .42) return y > 1.352 ? 2 : 1;
        return collar ? 1 : 0;
    }
    if (uPrint == 6) {
        float band = abs(.80 * p.x + y - 1.276);
        return trim ? 2 : sleeve || band < .061 ? 1 : band < .083 ? 2 : 0;
    }
    if (uPrint == 7) return trim ? 2 : y - .48 * x > 1.215 ? 0 : y - .48 * x > 1.18 ? 2 : 1;
    if (uPrint == 8) return trim ? 2 : abs(p.x + .07) < .036 ? 1 : abs(p.x + .07) < .054 ? 2 : 0;
    if (uPrint == 9) return trim ? 1 : hem ? 2 : 0;
    if (uPrint == 11) return trim || hem ? 2 : mod(y - .76, .229) < .10 ? 1 : 0;
    if (uPrint == 12) {
        if (trim || hem) return 1;
        if ((y > 1.148 && y < 1.206) || (y > 1.302 && y < 1.364) ||
            (!sleeve && abs(x - .101) < .024 && y > 1.339)) return 2;
        return y < 1.148 ? 1 : 0;
    }
    if (uPrint == 13) { // Zip jacket with two slanted pocket openings.
        if (p.z > 0.) {
            if (x < .006 || (x < .014 && y > 1.36 && y < 1.399)) return 2;
            if (x < .017) return 1;
            if (x > .057 && x < .135 && abs(y - 1.238 + x) < .011) return 1;
        }
        bool shoulder = y > 1.357 + .24 * x;
        return trim || hem || shoulder || (x > .137 && !sleeve && y < 1.27) ? 1 : 0;
    }
    if (uPrint == 14) { // The vest has two rows of three pouches.
        if (hem || collar || x > .155 || (y > 1.342 && abs(x - .105) > .032)) return 1;
        if (p.z > 0. && y > 1.052 && y < 1.324 && x < .135) {
            float edge = abs(mod(p.x + .045, .09) - .045);
            float row = mod(y - 1.052, .136);
            if (edge < .039 && row > .008 && abs(row - .092) > .005) return 2;
        }
        return 0;
    }
    return trim || hem ? 2 : sleeve ? 1 : 0;
}

vec3 fabric(vec3 p) {
    // The four body layers are contiguous in Garment::Slot.
    if (vFabric == 2) return uDyes[p.y > 1.65 && p.y < 1.72 ? 1 : 0];
    if (vFabric == 3) return uDyes[3 + shirtPanel(p)];
    if (vFabric == 4) {
        if (p.y > .946 || p.y < uCuff) return uDyes[8];
        bool panel = (abs(p.x) > .138 && p.y > .74 && p.y < .90) || (abs(p.x) > .159 && p.y < .74);
        return uDyes[panel ? 7 : 6];
    }
    if (vFabric == 5) return uDyes[p.y > .253 ? 10 : 9];
    return vGarment.rgb;
}

void main() {
    vec3 paint = texture(uPaint, vec3(vUV, vFace)).rgb;
    vec3 material = mix(paint, fabric(vPosition), vGarment.a);
    // Keep the key and rim facing the camera as the user turns the model.
    vec3 n = uView * normalize(cross(dFdx(vPosition), dFdy(vPosition)));
    float key = max(dot(n, normalize(vec3(-.5, .8, 1))), 0);
    float rim = max(dot(n, normalize(vec3(1, .6, -.4))), 0);
    color = vec4(material * (.57 + .48 * key + .28 * rim + .08 * n.y), 1);
    if (uHover && vGarment.a == 0) {
        float edge = distance(vPosition, uBrush.xyz) - uBrush.w;
        float pixel = max(fwidth(edge), .0001);
        color.rgb = mix(color.rgb, vec3(1), 1 - smoothstep(.35 * pixel, 1.2 * pixel, abs(edge)));
    }
}
