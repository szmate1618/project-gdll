#include "window_mode.hpp"
#include "opengl.hpp"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cstdio>
#include <iostream>
#include <stdexcept>

namespace viewer {
namespace {
bool supportsOpenGL43(int major, int minor) {
    if (major < 4 || (major == 4 && minor < 3)) return false;
#ifdef _WIN32
    if (!GLEW_VERSION_4_3) return false;
#endif
    // GLSL reports two minor digits (4.30). Stay on 330 if the driver
    // exposes a newer context but its shader compiler reports less.
    const auto* glsl = reinterpret_cast<const char*>(glGetString(GL_SHADING_LANGUAGE_VERSION));
    int shaderMajor, shaderMinor;
    return glsl && std::sscanf(glsl, "%d.%d", &shaderMajor, &shaderMinor) == 2 &&
           (shaderMajor > 4 || (shaderMajor == 4 && shaderMinor >= 30));
}

const GLFWvidmode& desktopMode(GLFWmonitor* monitor) {
    const auto* video = monitor ? glfwGetVideoMode(monitor) : nullptr;
    if (!video) throw std::runtime_error("Cannot find a monitor for fullscreen mode");
    return *video;
}

// Follow a window dragged to another display. Monitor origins can be negative.
GLFWmonitor* windowMonitor(GLFWwindow* window) {
    if (auto* monitor = glfwGetWindowMonitor(window)) return monitor;
    glm::ivec2 position, size;
    glfwGetWindowPos(window, &position.x, &position.y);
    glfwGetWindowSize(window, &size.x, &size.y);
    auto* best = glfwGetPrimaryMonitor();
    int count = 0, largest = 0;
    auto** monitors = glfwGetMonitors(&count);
    for (int i = 0; i < count; ++i) {
        const auto* video = glfwGetVideoMode(monitors[i]);
        if (!video) continue;
        int x, y;
        glfwGetMonitorPos(monitors[i], &x, &y);
        const int width = std::min(position.x + size.x, x + video->width) - std::max(position.x, x);
        const int height = std::min(position.y + size.y, y + video->height) - std::max(position.y, y);
        if (width > 0 && height > 0 && width * height > largest) {
            best = monitors[i];
            largest = width * height;
        }
    }
    return best;
}

void leaveFullscreen(GLFWwindow* window, glm::ivec2 position, glm::ivec2 size) {
    glfwSetWindowMonitor(window, nullptr, position.x, position.y, size.x, size.y, GLFW_DONT_CARE);
    // X11 window managers can subtract the returning title bar from the
    // requested client area. Remap with the original content rectangle.
    if (glfwGetPlatform() == GLFW_PLATFORM_X11) {
        glfwHideWindow(window);
        glfwSetWindowPos(window, position.x, position.y);
        glfwSetWindowSize(window, size.x, size.y);
        glfwShowWindow(window);
    }
}
}

GLFWwindow* createApplicationWindow(glm::ivec2 size, const char* title, WindowMode mode, bool hidden) {
    const bool maximized = mode == WindowMode::Maximized && !hidden;
    const bool fullscreen = mode == WindowMode::Fullscreen && !hidden;
    auto* monitor = mode == WindowMode::Windowed ? nullptr : glfwGetPrimaryMonitor();
    if (mode != WindowMode::Windowed) {
        const auto& video = desktopMode(monitor);
        if (fullscreen || hidden) size = {video.width, video.height};
        if (fullscreen) {
            // Match the desktop mode. The game's render resolution is independent.
            glfwWindowHint(GLFW_RED_BITS, video.redBits);
            glfwWindowHint(GLFW_GREEN_BITS, video.greenBits);
            glfwWindowHint(GLFW_BLUE_BITS, video.blueBits);
            glfwWindowHint(GLFW_REFRESH_RATE, video.refreshRate);
        }
    }
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_DECORATED, GLFW_TRUE);
    glfwWindowHint(GLFW_MAXIMIZED, maximized ? GLFW_TRUE : GLFW_FALSE);
    auto* window = glfwCreateWindow(size.x, size.y, title, fullscreen ? monitor : nullptr, nullptr);
    if (window && !hidden && !fullscreen) {
        if (maximized) {
            int x, y;
            glfwGetMonitorPos(monitor, &x, &y);
            glfwSetWindowPos(window, x, y);
        }
        glfwShowWindow(window);
        if (maximized) glfwMaximizeWindow(window);
    }
    return window;
}

GLFWwindow* createOpenGLWindow(glm::ivec2 size, const char* title, WindowMode mode, bool hidden, OpenGLVersion version) {
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    const auto create = [&](OpenGLVersion target) {
        glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, target == OpenGLVersion::GL43 ? 4 : 3);
        glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
        return createApplicationWindow(size, title, mode, hidden);
    };
    // Auto asks only for the minimum. A driver may give us a newer context.
    auto* window = create(version);
    if (!window && version == OpenGLVersion::GL43) {
        glfwGetError(nullptr); // Consume the failed request before the retry.
        std::cerr << "OpenGL 4.3 Core unavailable, retrying with OpenGL 3.3 Core\n";
        version = OpenGLVersion::GL33;
        window = create(version);
    }
    if (!window) throw std::runtime_error("Cannot create an OpenGL 3.3 Core window. Check display access and the graphics driver.");
    try {
        glfwMakeContextCurrent(window);
        if (glfwGetCurrentContext() != window) throw std::runtime_error("Cannot activate the OpenGL context");
        initializeOpenGL();
        GLint major = 0, minor = 0;
        glGetIntegerv(GL_MAJOR_VERSION, &major);
        glGetIntegerv(GL_MINOR_VERSION, &minor);
        if (major < 3 || (major == 3 && minor < 3))
            throw std::runtime_error("OpenGL 3.3 or newer is required");
        if (version != OpenGLVersion::GL33 && supportsOpenGL43(major, minor))
            currentOpenGLTarget = OpenGLVersion::GL43;
        else if (version == OpenGLVersion::GL43)
            std::cerr << "OpenGL 4.3 Core unavailable with this driver, using OpenGL 3.3 Core\n";
        std::cout << "OpenGL target: " << openGLVersionNames.at(static_cast<int>(currentOpenGLTarget))
                  << " Core, driver context: " << major << '.' << minor << '\n';
    } catch (...) {
        glfwDestroyWindow(window);
        throw;
    }
    return window;
}

WindowModeController::WindowModeController(GLFWwindow* window, WindowMode startupMode, glm::ivec2 startupSize)
    : window_(window), mode_(startupMode), size_(startupSize) {
    if (!glfwGetWindowAttrib(window_, GLFW_VISIBLE)) return;
    if (glfwGetWindowMonitor(window_)) mode_ = WindowMode::Fullscreen;
    else mode_ = glfwGetWindowAttrib(window_, GLFW_MAXIMIZED) ? WindowMode::Maximized : WindowMode::Windowed;
    if (mode_ != WindowMode::Windowed) {
        // A fullscreen startup has no previous windowed rectangle to restore.
        int x, y, width, height;
        glfwGetMonitorWorkarea(windowMonitor(window_), &x, &y, &width, &height);
        position_ = {x + std::max(0, (width - size_.x) / 2), y + std::max(0, (height - size_.y) / 2)};
    }
}

void WindowModeController::setMode(WindowMode mode) {
    if (mode == mode_) return;
    if (glfwGetWindowAttrib(window_, GLFW_VISIBLE)) {
        const bool fullscreen = glfwGetWindowMonitor(window_) != nullptr;
        const bool maximized = glfwGetWindowAttrib(window_, GLFW_MAXIMIZED);
        if (!fullscreen && !maximized) {
            glfwGetWindowPos(window_, &position_.x, &position_.y);
            glfwGetWindowSize(window_, &size_.x, &size_.y);
        }
        if (mode == WindowMode::Fullscreen) {
            auto* monitor = windowMonitor(window_);
            const auto& video = desktopMode(monitor);
            if (maximized) glfwRestoreWindow(window_);
            glfwSetWindowMonitor(window_, monitor, 0, 0, video.width, video.height, video.refreshRate);
        } else {
            if (fullscreen) leaveFullscreen(window_, position_, size_);
            if (mode == WindowMode::Maximized) glfwMaximizeWindow(window_);
            else glfwRestoreWindow(window_);
        }
    }
    mode_ = mode;
}
}
