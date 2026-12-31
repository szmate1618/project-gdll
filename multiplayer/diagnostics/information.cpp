#include "client.hpp"
#include "settings.hpp"
#include "opengl.hpp"
#include <json.hpp>
#include <AL/al.h>
#include <AL/alc.h>
#include <GLFW/glfw3.h>
#include <thread>
#include <cstring>
#ifdef _WIN32
#include <windows.h>
#include <intrin.h>
#else
#include <sys/utsname.h>
#include <unistd.h>
#endif

namespace multiplayer::diagnostics {
namespace {
std::string glString(GLenum field) {
    if (glfwGetCurrentContext())
        if (const auto* text = glGetString(field)) return reinterpret_cast<const char*>(text);
    return "unavailable";
}
} // namespace
std::string gameSettings(const viewer::Settings& settings) {
    const auto& g = settings.graphics;
    const auto& v = settings.audio.voice;
    // Explicit allowlist. Do not copy config files, command lines or device names.
    const nlohmann::json result{
        {"window", std::string(viewer::windowModeNames.at(int(g.windowMode)))},
        {"resolution", viewer::resolutionName(g.resolution)},
        {"opengl_preference", std::string(viewer::openGLVersionNames.at(int(g.openGLVersion)))},
        {"distant_scenery_m", viewer::distantSceneryDistances.at(g.distantScenery)},
        {"shadow_casters", int(g.shadowCasters)}, {"shadow_resolution", g.sunShadowResolution},
        {"skip_highest_detail", g.skipHighestDetail}, {"gpu_queue_limit", g.gpuQueueLimit},
        {"ambient_occlusion", std::string(viewer::ambientOcclusionNames.at(int(g.ambientOcclusion)))},
        {"cosmetic_detail", std::string(viewer::cosmeticDetailNames.at(int(g.cosmeticDetail)))},
        {"vehicle_lighting", g.vehicleLighting}, {"remote_headlight_range_meters", g.remoteHeadlightRange},
        {"scenery_atlas", g.sceneryAtlas},
        {"predictive_scenery", g.predictiveScenery}, {"volume", settings.audio.volume},
        {"voice_mode", int(v.mode)}, {"voice_volume", v.volume}, {"microphone_gain", v.microphoneGain},
        {"voice_threshold_db", v.thresholdDb}, {"voice_release_ms", v.releaseMs}};
    return result.dump(2) + "\n";
}
std::string systemInformation() {
    nlohmann::json info;
#ifdef _WIN32
    info["os"] = "Windows";
    using Version = LONG (WINAPI*)(OSVERSIONINFOW*);
    const auto version = reinterpret_cast<Version>(GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion"));
    OSVERSIONINFOW os{};
    os.dwOSVersionInfoSize = sizeof(os);
    if (version && version(&os) == 0)
        info["version"] = std::to_string(os.dwMajorVersion) + "." + std::to_string(os.dwMinorVersion) + "." + std::to_string(os.dwBuildNumber);
#else
    struct utsname os{};
    if (uname(&os) == 0) { info["os"] = os.sysname; info["kernel"] = os.release; }
    std::ifstream release("/etc/os-release");
    std::string line;
    while (std::getline(release, line))
        if (line.rfind("PRETTY_NAME=", 0) == 0) info["distribution"] = line.substr(12);
#endif
    info["opengl_driver"] = glString(GL_VERSION);
    if (alcGetCurrentContext())
        if (const auto* versionString = alGetString(AL_VERSION)) info["openal"] = versionString;
    return info.dump(2) + "\n";
}
std::string hardwareInformation() {
    nlohmann::json info{{"gpu", glString(GL_RENDERER)}, {"logical_processors", std::thread::hardware_concurrency()}};
#ifdef _WIN32
    MEMORYSTATUSEX memory{};
    memory.dwLength = sizeof(memory);
    if (GlobalMemoryStatusEx(&memory)) info["ram_mib"] = memory.ullTotalPhys >> 20;
#if defined(_M_X64) || defined(_M_IX86)
    int regs[4]{};
    __cpuid(regs, int(0x80000000u));
    if (unsigned(regs[0]) >= 0x80000004u) {
        char brand[49]{};
        for (int i = 0; i < 3; ++i) {
            __cpuid(regs, int(0x80000002u + i));
            std::memcpy(brand + i * 16, regs, 16);
        }
        info["cpu"] = brand;
    }
#endif
#else
    const auto pages = sysconf(_SC_PHYS_PAGES), pageSize = sysconf(_SC_PAGESIZE);
    if (pages > 0 && pageSize > 0) info["ram_mib"] = (std::uint64_t(pages) * pageSize) >> 20;
    std::ifstream cpu("/proc/cpuinfo");
    std::string line;
    while (std::getline(cpu, line)) {
        const auto pos = line.find(':');
        if (pos == std::string::npos || line.rfind("model name", 0) != 0) continue;
        info["cpu"] = line.substr(pos + 1);
        break;
    }
#endif
    if (glfwGetCurrentContext() && glfwExtensionSupported("GL_NVX_gpu_memory_info")) {
        GLint kb = 0;
        glGetIntegerv(0x9047, &kb); // GL_GPU_MEMORY_INFO_DEDICATED_VIDMEM_NVX
        if (kb > 0) info["vram_mib"] = kb / 1024;
    }
    return info.dump(2) + "\n";
}
} // namespace multiplayer::diagnostics
