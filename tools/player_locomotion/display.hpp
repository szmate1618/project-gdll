#pragma once

#include "mannequin.hpp"
#include "opengl.hpp"

namespace viewer { struct Model; }
namespace locomotion {
class Display {
public:
    Display(const viewer::Model& course, const Mesh& body);
    ~Display();
    Display(const Display&) = delete;
    Display& operator=(const Display&) = delete;
    glm::mat4 draw(const viewer::PlayerLocomotionPose& pose, const viewer::PlayerPalette& matrices,
                   glm::vec3 eye, glm::vec3 focus, glm::ivec2 size, bool showContacts, const Parcel* parcel);
private:
    GLuint program_ = 0, vao_ = 0, buffer_ = 0;
    GLsizei courseSize_ = 0, bodySize_ = 0;
    Mesh markers_;
};
} // namespace locomotion
