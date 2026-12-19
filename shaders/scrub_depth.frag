#version 330 core
in vec2 vUV;
uniform sampler2D uBaseTexture;
uniform float uAlphaCutoff;

// Shrub sides and crowns use the same fixed threshold and unit vertex
// alpha. The ordinary colour pass still tests this mask at depth ties.
void main() {
    if (texture(uBaseTexture, vUV).a < uAlphaCutoff) discard;
}
