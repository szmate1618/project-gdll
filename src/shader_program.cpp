#include "shader_program.hpp"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace viewer {
namespace {
std::string readShader(const std::filesystem::path& path) {
    std::ifstream stream(path);
    if (!stream) throw std::runtime_error("Cannot open shader: " + path.string());
    std::ostringstream contents;
    contents << stream.rdbuf();
    return contents.str();
}

GLuint compileShader(GLenum type, const std::filesystem::path& path, std::string_view definitions) {
    std::string text = readShader(path);
    // Both targets use the same source. Select the language explicitly even
    // when the driver returns the same newer context for both requests.
    constexpr std::string_view baseline = "#version 330 core";
    if (currentOpenGLTarget == OpenGLVersion::GL43 && text.compare(0, baseline.size(), baseline) == 0)
        text.replace(0, baseline.size(), "#version 430 core");
    // GLSL 330 has no native includes. Expand top-level, sibling snippets
    // once so surface and particle passes can use the same light profile.
    constexpr std::string_view prefix = "\n#include \"";
    for (auto pos = text.find(prefix); pos != std::string::npos; ) {
        const auto start = pos + prefix.size();
        const auto end = text.find_first_of("\"\r\n", start);
        if (end == std::string::npos || text[end] != '"')
            throw std::runtime_error("Invalid shader include in " + path.string());
        const std::filesystem::path name = text.substr(start, end - start);
        if (name.has_parent_path() || name.extension() != ".glsl")
            throw std::runtime_error("Expected sibling .glsl file in " + path.string());
        const auto snippet = readShader(path.parent_path() / name);
        text.replace(pos + 1, end - pos, snippet);
        pos = text.find(prefix, pos + 1 + snippet.size());
    }
    if (!definitions.empty()) {
        const auto lineEnd = text.find('\n');
        if (text.compare(0, 8, "#version") != 0 || lineEnd == std::string::npos)
            throw std::runtime_error("Shader definitions require a leading #version line: " + path.string());
        text.insert(lineEnd + 1, std::string(definitions) + '\n');
    }
    const char* source = text.c_str();
    const GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, nullptr);
    glCompileShader(shader);
    GLint success = 0, size = 0;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &success);
    glGetShaderiv(shader, GL_INFO_LOG_LENGTH, &size);
    std::string log(static_cast<std::size_t>(std::max(size, 1)), '\0');
    if (size > 1) {
        glGetShaderInfoLog(shader, size, nullptr, log.data());
        std::cerr << "Shader " << path << ":\n" << log << '\n';
    }
    if (!success) {
        glDeleteShader(shader);
        throw std::runtime_error("Shader compilation failed: " + path.string() + "\n" + log);
    }
    return shader;
}
GLuint linkProgram(const std::filesystem::path& path, GLuint first, GLuint fragment,
                   std::initializer_list<const char*> feedback) {
    GLuint program = 0;
    try {
        program = glCreateProgram();
        glAttachShader(program, first);
        if (fragment) glAttachShader(program, fragment);
        if (feedback.size())
            glTransformFeedbackVaryings(program, static_cast<GLsizei>(feedback.size()), feedback.begin(),
                                        GL_INTERLEAVED_ATTRIBS);
        glLinkProgram(program);
        GLint linked = 0;
        glGetProgramiv(program, GL_LINK_STATUS, &linked);
        if (!linked) {
            GLint length = 0;
            glGetProgramiv(program, GL_INFO_LOG_LENGTH, &length);
            std::string log(static_cast<std::size_t>(std::max(length, 1)), '\0');
            glGetProgramInfoLog(program, length, nullptr, log.data());
            throw std::runtime_error("Shader linking failed (" + path.string() + "): " + log);
        }
    } catch (...) {
        if (program) glDeleteProgram(program);
        if (fragment) glDeleteShader(fragment);
        glDeleteShader(first);
        throw;
    }
    glDetachShader(program, first);
    glDeleteShader(first);
    if (fragment) {
        glDetachShader(program, fragment);
        glDeleteShader(fragment);
    }
    return program;
}
} // namespace

GLuint createShaderProgram(const std::filesystem::path& vertexPath,
                           const std::filesystem::path& fragmentPath, std::string_view definitions,
                           std::initializer_list<const char*> feedback) {
    const GLuint vertex = compileShader(GL_VERTEX_SHADER, vertexPath, definitions);
    GLuint fragment = 0;
    try {
        fragment = compileShader(GL_FRAGMENT_SHADER, fragmentPath, definitions);
    } catch (...) {
        glDeleteShader(vertex);
        throw;
    }
    return linkProgram(vertexPath, vertex, fragment, feedback);
}

GLuint createComputeProgram(const std::filesystem::path& path) {
    return linkProgram(path, compileShader(GL_COMPUTE_SHADER, path, {}), 0, {});
}
} // namespace viewer
