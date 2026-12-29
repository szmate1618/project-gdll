#pragma once
#include <filesystem>
#include <memory>

namespace viewer { struct Settings; }
namespace multiplayer {
namespace diagnostics { class Client; }
class ReportView {
public:
    ReportView(const std::filesystem::path& directory, diagnostics::Client& client,
               const viewer::Settings& settings, const std::string& address);
    ~ReportView();
    void open();
    void close();
    bool visible() const;
    void draw(int width, int height);
    void pointer(float x, float y);
    void button(bool down);
    void wheel(float amount);
    void key(int code, int action, int mods);
    void character(unsigned codepoint);
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
} // namespace multiplayer
