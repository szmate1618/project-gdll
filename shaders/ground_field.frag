#version 330 core
in vec2 vUV;
in vec4 vTint;
in float vHeight;
uniform int uKind;
out vec4 field;

void main() {
    // MAX blending makes the road union independent of road order and
    // triangulation. Green above .9 excludes grass. Reserve .95..1 for
    // buildings so even a clean house still blocks blades inside its footprint.
    field = vec4(0.0);
    if (uKind == 0) field.r = vHeight;
    else if (uKind == 1) field.b = 1.0;
    else if (uKind == 2) field.g = .95 + .05*smoothstep(.20,.80,1.-vTint.a);
    else if (uKind == 5) field.g = .94; // Tracks and water have no foundation.
    else if (uKind == 3) field.a = 1.0 - smoothstep(.12, 1.0, length(vUV));
    else {
        // Nine furrows per 7.2 m canopy tile. Reserve the entire field
        // from grass relief, with the strongest shadow under each row.
        field.a = .75 - .24*cos(56.54867*vUV.x + .32*sin(11.*vUV.y));
    }
}
