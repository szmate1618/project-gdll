#include "display.hpp"

#include "course.hpp"
#include "model.hpp"
#include "shader_program.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <stdexcept>

namespace locomotion {
Display::Display(const viewer::Model& course, const Mesh& body) {
    Mesh mesh;
    for (const auto& primitive : course.primitives) {
        for (auto index : primitive.indices) {
            const auto& v = primitive.vertices.at(index);
            mesh.push_back({v.position, glm::vec3(v.color)});
        }
    }
    courseSize_ = static_cast<GLsizei>(mesh.size());
    bodySize_ = static_cast<GLsizei>(body.size());
    mesh.insert(mesh.end(), body.begin(), body.end());
    const std::filesystem::path shaders(VIEWER_SHADER_DIR);
    program_ = viewer::createShaderProgram(shaders / "player_locomotion.vert", shaders / "player_locomotion.frag");
    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &buffer_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, buffer_);
    drawContacts(markers_, {});
    drawParcel(markers_, {});
    glBufferData(GL_ARRAY_BUFFER, (mesh.size() + markers_.size()) * sizeof(Vertex), nullptr, GL_DYNAMIC_DRAW);
    glBufferSubData(GL_ARRAY_BUFFER, 0, mesh.size() * sizeof(Vertex), mesh.data());
    GLuint slot = 0;
    for (auto offset : {offsetof(Vertex, position), offsetof(Vertex, color), offsetof(Vertex, joints), offsetof(Vertex, weights)}) {
        glEnableVertexAttribArray(slot);
        glVertexAttribPointer(slot, slot < 2 ? 3 : 4, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(offset));
        ++slot;
    }
    glEnable(GL_DEPTH_TEST);
    glClearColor(.83f, .88f, .92f, 1.f);
}

Display::~Display() {
    glDeleteBuffers(1, &buffer_);
    glDeleteVertexArrays(1, &vao_);
    glDeleteProgram(program_);
}

glm::mat4 Display::draw(const viewer::PlayerLocomotionPose& pose, const viewer::PlayerPalette& matrices,
                        glm::vec3 eye, glm::vec3 focus, glm::ivec2 size, bool showContacts, const Parcel* parcel) {
    glViewport(0, 0, size.x, size.y);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glUseProgram(program_);
    glBindVertexArray(vao_);
    const auto view = glm::lookAt(eye, focus, glm::vec3(0, 1, 0));
    const auto vp = glm::perspective(glm::radians(41.f), float(size.x) / size.y, .035f, 80.f) * view;
    auto uniform = [&](const char* name) { return glGetUniformLocation(program_, name); };
    glUniformMatrix4fv(uniform("viewProjection"), 1, GL_FALSE, glm::value_ptr(vp));
    glUniformMatrix4fv(uniform("joints"), matrices.size(), GL_FALSE, glm::value_ptr(matrices.front()));
    glUniform3fv(uniform("eye"), 1, glm::value_ptr(eye));
    glUniform3fv(uniform("feet[0]"), 1, glm::value_ptr(pose.legs[0].foot.sole));
    glUniform3fv(uniform("feet[1]"), 1, glm::value_ptr(pose.legs[1].foot.sole));
    glUniform3fv(uniform("wrists[0]"), 1, glm::value_ptr(pose.supports[0].wrist));
    glUniform3fv(uniform("wrists[1]"), 1, glm::value_ptr(pose.supports[1].wrist));
    const float weight = std::max(pose.vaultSupport, glm::smoothstep(1.f, 2.f, pose.posture));
    glUniform2f(uniform("wristWeights"), weight * pose.supports[0].weight, weight * pose.supports[1].weight);
    glUniform1i(uniform("course"), 1);
    glDrawArrays(GL_TRIANGLES, 0, courseSize_);
    glUniform1i(uniform("course"), 0);
    markers_.clear();
    if (parcel) drawParcel(markers_, *parcel);
    if (showContacts) drawContacts(markers_, pose);
    if (!markers_.empty()) {
        glBindBuffer(GL_ARRAY_BUFFER, buffer_);
        glBufferSubData(GL_ARRAY_BUFFER, (courseSize_ + bodySize_) * sizeof(Vertex),
                        markers_.size() * sizeof(Vertex), markers_.data());
    }
    glDrawArrays(GL_TRIANGLES, courseSize_, bodySize_ + markers_.size());
    if (const auto error = glGetError()) throw std::runtime_error("OpenGL error " + std::to_string(error));
    return vp;
}
} // namespace locomotion
