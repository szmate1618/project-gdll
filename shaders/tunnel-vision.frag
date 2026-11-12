#version 330 core

in vec2 vScreenPosition;
uniform float uClearRadius;
out vec4 fragColor;

void main() {
    // The CPU derives the radius from the desired clear screen area. Keep the
    // feather width fixed as the opening closes; at 100% blood loss it reaches
    // black at the screen's axis edges, with a clear oval covering 25%.
    const float featherWidth = 0.4358104165; // 1 - 1 / sqrt(pi).
    float darkening = smoothstep(uClearRadius, uClearRadius + featherWidth, length(vScreenPosition));
    fragColor = vec4(0.0, 0.0, 0.0, darkening);
}
