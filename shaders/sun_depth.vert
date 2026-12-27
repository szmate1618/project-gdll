#version 330 core
layout(location = 0) in vec3 aPosition;
uniform mat4 uModel;
uniform mat4 uView;
uniform mat4 uProjection;
uniform bool uInitializeMask;
uniform vec2 uFootprint[16];

void main() {
    if (uInitializeMask)
        gl_Position = vec4(uFootprint[gl_VertexID], 1.0, 1.0);
    else
        gl_Position = uProjection * (uView * (uModel * vec4(aPosition, 1.0)));
}
