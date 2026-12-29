#version 330 core
layout(location = 0) in vec3 aPosition;
uniform mat4 uProjection;
uniform mat4 uPose;
uniform vec3 uBlade; // Base Y, tip Y and circumradius in metres
uniform bool uHalo;
flat out vec3 vStart;
flat out vec3 vEnd;
out vec3 vEye;

void main() {
    vStart = (uPose * vec4(0, uBlade.x, 0, 1)).xyz;
    vEnd = (uPose * vec4(0, uBlade.y, 0, 1)).xyz;
    if (uHalo) {
        // A camera-facing strip follows both ends, including during thrusts.
        vec3 forward = normalize(vStart + vEnd);
        vec3 side = cross(forward, vEnd - vStart);
        if (dot(side, side) < 1e-8)
            side = cross(forward, abs(forward.y) < .9 ? vec3(0,1,0) : vec3(1,0,0));
        side = normalize(side);
        vec3 along = cross(side, forward);
        bool tip = gl_VertexID >= 2;
        vec3 offset = (gl_VertexID % 2 == 0 ? -side : side) + (tip ? along : -along);
        vEye = (tip ? vEnd : vStart) + offset * (7.0 * uBlade.z);
    } else {
        vEye = (uPose * vec4(aPosition, 1)).xyz;
    }
    gl_Position = uProjection * vec4(vEye, 1);
}
