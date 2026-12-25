#version 330 core
uniform sampler2D uScene;
uniform vec4 uRect;
out vec4 color;
void main() {
    // Scale premultiplied samples first, then export top-down straight RGBA.
    vec2 uv = (gl_FragCoord.xy-uRect.xy)/uRect.zw;
    if (any(lessThan(uv,vec2(0))) || any(greaterThanEqual(uv,vec2(1)))) {
        color=vec4(0);
        return;
    }
    vec4 c = textureLod(uScene, vec2(uv.x,1.0-uv.y),0.0);
    color = c.a > 0.0 ? vec4(c.rgb/c.a,c.a) : vec4(0);
}
