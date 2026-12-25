#include "ffmpeg.hpp"
#include "application_paths.hpp"
#include <algorithm>
#include <filesystem>
#include <mutex>
#include <stdexcept>
#include <utility>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace viewer::replay {
namespace {
constexpr auto unavailable = "Replay off. Install FFmpeg to enable recording.";
constexpr auto pipeError = "Cannot open FFmpeg pipes";
#ifdef _WIN32
using Descriptor = HANDLE;
constexpr Descriptor invalid = nullptr;
void release(Descriptor fd) { CloseHandle(fd); }
#else
using Descriptor = int;
constexpr Descriptor invalid = -1;
void release(Descriptor fd) { close(fd); }
#endif
struct Handle {
    Descriptor value = invalid;
    Handle() = default;
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    void reset() { if (value != invalid) release(std::exchange(value, invalid)); }
    ~Handle() { reset(); }
};

#ifdef _WIN32
void makePipe(Handle& reader, Handle& writer, Handle& parent) {
    SECURITY_ATTRIBUTES security{sizeof(SECURITY_ATTRIBUTES), nullptr, TRUE};
    if (!CreatePipe(&reader.value, &writer.value, &security, 0) ||
        !SetHandleInformation(parent.value, HANDLE_FLAG_INHERIT, 0))
        throw std::runtime_error(pipeError);
}
#else
void makePipe(Handle& reader, Handle& writer) {
    // MSG_NOSIGNAL confines a broken pipe to the writer, even in a host client.
    int pair[2];
    if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, pair) != 0)
        throw std::runtime_error(pipeError);
    reader.value = pair[0];
    writer.value = pair[1];
}
#endif
} // namespace

struct Ffmpeg::Impl {
    Handle input, output;
#ifdef _WIN32
    Handle process;
#else
    pid_t pid = -1;
#endif
    bool finished = false, success = false;
};

Ffmpeg::Ffmpeg(Arguments args, bool readOutput) : impl_(std::make_unique<Impl>()) {
    args.insert(args.begin(), {"-hide_banner", "-nostdin", "-v", "error", "-n"});
#ifdef _WIN32
    // Do not let a second encoder inherit this child's pipe ends.
    static std::mutex spawning;
    std::lock_guard<std::mutex> lock(spawning);
    Handle childIn, childOut;
    makePipe(childIn, impl_->input, impl_->input);
    if (readOutput) makePipe(impl_->output, childOut, impl_->output);
    auto path = executableDirectory() / "ffmpeg.exe";
    if (!std::filesystem::is_regular_file(path)) {
        // Search PATH explicitly, excluding an unrelated working directory.
        wchar_t folders[32768], resolved[32768];
        const DWORD length = GetEnvironmentVariableW(L"PATH", folders, 32768);
        if (!length || length >= 32768) throw std::runtime_error(unavailable);
        const DWORD found = SearchPathW(folders, L"ffmpeg.exe", nullptr, 32768, resolved, nullptr);
        if (!found || found >= 32768) throw std::runtime_error(unavailable);
        path = resolved;
    }
    std::wstring command = L"\"" + path.wstring() + L"\"";
    // Arguments are fixed switches, numbers or complete filenames.
    for (const auto& arg : args) {
        if (arg.find('"') != std::string::npos) throw std::runtime_error("Invalid FFmpeg argument");
        command += L" \"" + std::filesystem::u8path(arg).wstring() + L"\"";
    }
    STARTUPINFOW start{};
    start.cb = sizeof(start);
    start.dwFlags = STARTF_USESTDHANDLES;
    start.hStdInput = childIn.value;
    start.hStdOutput = readOutput ? childOut.value : GetStdHandle(STD_OUTPUT_HANDLE);
    start.hStdError = GetStdHandle(STD_ERROR_HANDLE);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(path.c_str(), command.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                        nullptr, nullptr, &start, &process))
        throw std::runtime_error(unavailable);
    CloseHandle(process.hThread);
    impl_->process.value = process.hProcess;
#else
    Handle childIn, childOut;
    makePipe(childIn, impl_->input);
    if (readOutput) makePipe(impl_->output, childOut);
    const auto path = executableDirectory() / "ffmpeg";
    args.insert(args.begin(), std::filesystem::is_regular_file(path) ? path.string() : "ffmpeg");
    std::vector<char*> argv;
    for (auto& arg : args) argv.push_back(arg.data());
    argv.push_back(nullptr);
    posix_spawn_file_actions_t actions;
    if (posix_spawn_file_actions_init(&actions)) throw std::runtime_error(pipeError);
    const bool failed = posix_spawn_file_actions_adddup2(&actions, childIn.value, STDIN_FILENO) ||
        (readOutput && posix_spawn_file_actions_adddup2(&actions, childOut.value, STDOUT_FILENO)) ||
        posix_spawnp(&impl_->pid, argv.front(), &actions, nullptr, argv.data(), environ);
    posix_spawn_file_actions_destroy(&actions);
    if (failed) throw std::runtime_error(unavailable);
#endif
}

Ffmpeg::~Ffmpeg() {
    impl_->output.reset();
    finish();
}

void Ffmpeg::write(const Bytes& data) {
    std::size_t offset = 0;
    while (offset < data.size()) {
        const auto size = std::min<std::size_t>(data.size()-offset, 1 << 20);
#ifdef _WIN32
        DWORD n = 0;
        if (!WriteFile(impl_->input.value, data.data()+offset, DWORD(size), &n, nullptr)) n = 0;
#else
        const auto n = send(impl_->input.value, data.data()+offset, size, MSG_NOSIGNAL);
        if (n < 0 && errno == EINTR) continue;
#endif
        if (n <= 0) throw std::runtime_error("FFmpeg stopped accepting frames");
        offset += std::size_t(n);
    }
}

std::size_t Ffmpeg::read(unsigned char* data, std::size_t size) {
#ifdef _WIN32
    DWORD n = 0;
    if (!ReadFile(impl_->output.value, data, DWORD(size), &n, nullptr)) {
        if (GetLastError() == ERROR_BROKEN_PIPE) return 0;
        throw std::runtime_error("FFmpeg read failed");
    }
#else
    ssize_t n;
    do { n = recv(impl_->output.value, data, size, 0); } while (n < 0 && errno == EINTR);
    if (n < 0) throw std::runtime_error("FFmpeg read failed");
#endif
    return std::size_t(n);
}

bool Ffmpeg::finish() {
    if (impl_->finished) return impl_->success;
    impl_->input.reset();
#ifdef _WIN32
    DWORD code = 1;
    impl_->success = WaitForSingleObject(impl_->process.value, INFINITE) == WAIT_OBJECT_0 &&
                     GetExitCodeProcess(impl_->process.value, &code) && code == 0;
#else
    int status = 0;
    pid_t result;
    do { result = waitpid(impl_->pid, &status, 0); } while (result < 0 && errno == EINTR);
    impl_->success = result == impl_->pid && WIFEXITED(status) && WEXITSTATUS(status) == 0;
#endif
    impl_->finished = true;
    return impl_->success;
}
} // namespace viewer::replay
