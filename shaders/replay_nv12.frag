#version 330 core
// Pack four consecutive NV12 bytes per RGBA8 pixel. The first H rows
// contain luma, then H/2 rows contain interleaved Cb,Cr. Top-down BT.709.
uniform sampler2D uScene;
uniform vec4 uRect;
uniform int uHeight;
out vec4 bytes;

vec3 pixel(int x, int y) {
    vec2 uv = (vec2(x,y) + 0.5 - uRect.xy) / uRect.zw;
    if (any(lessThan(uv,vec2(0))) || any(greaterThanEqual(uv,vec2(1)))) return vec3(0);
    vec2 edge = 0.5 / vec2(textureSize(uScene,0));
    return textureLod(uScene, clamp(vec2(uv.x,1.0-uv.y),edge,1.0-edge), 0.0).rgb;
}
float luma(vec3 rgb) { return dot(rgb,vec3(0.2126,0.7152,0.0722)); }
vec2 chroma(int x, int y) {
    vec3 rgb = 0.25 * (pixel(x,y)+pixel(x+1,y)+pixel(x,y+1)+pixel(x+1,y+1));
    return (128.0 + 224.0 * (rgb.br-luma(rgb)) / vec2(1.8556,1.5748)) / 255.0;
}
void main() {
    int x = int(gl_FragCoord.x)*4, y = int(gl_FragCoord.y);
    if (y < uHeight) {
        for (int i=0; i<4; ++i) bytes[i] = (16.0 + 219.0*luma(pixel(x+i,y))) / 255.0;
    } else {
        int row = 2*(y-uHeight);
        bytes = vec4(chroma(x,row),chroma(x+2,row));
    }
}
