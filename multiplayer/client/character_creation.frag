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
#include "character_fabric.glsl"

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
