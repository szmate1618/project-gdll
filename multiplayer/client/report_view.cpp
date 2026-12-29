#include "report_view.hpp"
#include "ui_keys.hpp"
#include "diagnostics/client.hpp"
#include "gui/ui_runtime.hpp"
#include <RmlUi/Core/Elements/ElementFormControlTextArea.h>
#include <algorithm>
#include <vector>

namespace multiplayer {
namespace {
using namespace diagnostics;
constexpr const char* controls[] = {"logs", "settings", "system", "hardware", "dump"};
constexpr std::size_t pageBytes = 4096;
std::size_t boundary(const std::string& value, std::size_t pos) {
    pos = std::min(pos, value.size());
    while (pos && pos < value.size() && (value[pos] & 0xc0) == 0x80) --pos;
    return pos;
}
} // namespace
struct ReportView::Impl final : Rml::EventListener {
    std::shared_ptr<viewer::UiRuntime> runtime;
    Rml::Context* context;
    Rml::ElementDocument* document;
    Rml::ElementFormControlTextArea* comment;
    diagnostics::Client& client;
    const viewer::Settings& settings;
    bool visible = false, previous = false, sent = false;
    std::optional<Report> report;
    std::string manifest;
    std::vector<int> files;
    std::size_t page = 0, pages = 0;
    int selected = -1;
    explicit Impl(const std::filesystem::path& directory, diagnostics::Client& log, const viewer::Settings& preferences,
                  const std::string& address)
        : runtime(viewer::UiRuntime::acquire(directory)), context(Rml::CreateContext("diagnostic-report", {960,600})),
          client(log), settings(preferences) {
        if (!context) throw std::runtime_error("Cannot create report context");
        document = context->LoadDocument((directory / "report.rml").string());
        if (!document) { Rml::RemoveContext("diagnostic-report"); throw std::runtime_error("Missing report document"); }
        comment = static_cast<Rml::ElementFormControlTextArea*>(element("comment"));
        text("destination", "To connected server   /   " + address);
        document->AddEventListener("click", this);
        document->AddEventListener("change", this);
        document->Show();
    }
    ~Impl() override {
        document->RemoveEventListener("click", this);
        document->RemoveEventListener("change", this);
        Rml::RemoveContext("diagnostic-report");
    }
    Rml::Element* element(const std::string& id) const { return document->GetElementById(id); }
    void text(const char* id, const std::string& value) {
        const auto encoded = Rml::StringUtilities::EncodeRml(value);
        if (element(id)->GetInnerRML() != encoded) element(id)->SetInnerRML(encoded);
    }
    void check(const char* id, bool checked) {
        if (checked) element(id)->SetAttribute("checked", true);
        else element(id)->RemoveAttribute("checked");
    }
    void source() {
        const auto& prior = client.previous();
        element("switch")->SetProperty("display", prior ? "block" : "none");
        text("source", previous ? "Interrupted session   /   " + prior->label : "Current session");
        text("switch", previous ? "USE CURRENT SESSION" : "USE INTERRUPTED SESSION");
        check("dump", false);
        const bool available = previous && !prior->dump.empty();
        if (available) element("dump")->RemoveAttribute("disabled");
        else element("dump")->SetAttribute("disabled", true);
        element("dump-label")->SetClass("unavailable", !available);
        text("dump-help", available ? "May contain private data from game memory" : "No available dump for this session");
    }
    void edit() {
        report.reset();
        sent = false;
        document->SetClass("review", false);
        document->SetClass("sent", false);
        text("title", "Send a report");
        text("cancel", "CANCEL");
        text("status", "If interrupted, delivery retries on this server for up to 14 days.");
    }
    void close() {
        visible = false;
        report.reset();
        manifest.clear();
        text("content", "");
        comment->SetValue("");
    }
    void open() {
        edit();
        previous = client.previous().has_value();
        source();
        for (int i = 0; i < Count; ++i) check(controls[i], Selection{}.include[i]);
        check("auto", client.outbox.automatic());
        visible = true;
        element("logs")->Focus();
    }
    void showPage(std::size_t number) {
        const auto& bytes = selected < 0 ? manifest : report->files[selected];
        pages = (bytes.size() + pageBytes - 1) / pageBytes;
        page = std::min(number, pages - 1);
        const auto first = boundary(bytes, page * pageBytes);
        const auto last = boundary(bytes, (page + 1) * pageBytes);
        text("content", selected == Dump ?
            "Binary minidump   /   " + std::to_string(bytes.size()) + " bytes\n\n"
            "This file cannot be previewed as text. It may contain private data from game memory, "
            "including names and paths. Go back and uncheck Crash memory dump to leave it out." :
            bytes.substr(first, last - first));
        element("content")->SetScrollTop(0);
        element("pages")->SetProperty("display", selected != Dump && pages > 1 ? "block" : "none");
        text("page", "Page " + std::to_string(page + 1) + " of " + std::to_string(pages));
    }
    void select(int index) {
        selected = files.at(index);
        for (int i = 0; i <= Count; ++i)
            element("file" + std::to_string(i))->SetClass("selected", i == index);
        showPage(selected == Log ? maxLog : 0);
        if (selected == Log) element("content")->SetScrollTop(1000000);
    }
    void freeze() {
        Selection selection;
        for (int i = 0; i < Count; ++i) selection.include[i] = element(controls[i])->HasAttribute("checked");
        selection.previous = previous;
        selection.comment = comment->GetValue();
        auto snapshot = client.snapshot(selection, settings);
        manifest = snapshot.manifest();
        report = std::move(snapshot);
    }
    void review() {
        files = {-1};
        for (int i = 0; i < Count; ++i) if (!report->files[i].empty()) files.push_back(i);
        for (int i = 0; i <= Count; ++i) {
            auto* file = element("file" + std::to_string(i));
            file->SetProperty("display", i < int(files.size()) ? "block" : "none");
            if (i >= int(files.size())) continue;
            const auto idx = files[i];
            const auto size = idx < 0 ? manifest.size() : report->files[idx].size();
            file->SetInnerRML(std::string(idx < 0 ? "manifest.json" : names[idx]) + "<span>" +
                std::to_string(size) + " bytes</span>");
        }
        document->SetClass("review", true);
        text("title", "Preview report");
        text("cancel", "BACK");
        text("status", "Send includes exactly these files. Back lets you change your choices.");
        select(0);
        element("file0")->Focus();
    }
    void activate(const std::string& id) try {
        if (id == "cancel") {
            if (report) edit();
            else close();
        } else if (!sent && id == "send") {
            if (!report) freeze();
            client.outbox.enqueue(*report);
            report.reset();
            sent = true;
            document->SetClass("review", false);
            document->SetClass("sent", true);
            text("title", "Report delivery");
            text("cancel", "CLOSE");
            element("cancel")->Focus();
        } else if (report) {
            if (id.rfind("file", 0) == 0 && id.size() == 5 && id[4] >= '0' && id[4] <= '5') select(id[4] - '0');
            else if (id == "prev" && page) showPage(page - 1);
            else if (id == "next") showPage(page + 1);
            else if (id == "first") showPage(0);
            else if (id == "last") showPage(pages - 1);
        } else if (id == "switch" && client.previous()) {
            previous = !previous;
            source();
        } else if (id == "preview") {
            freeze();
            review();
        }
    } catch (const std::exception&) {
        text("status", report ? "Could not queue this report. Check free space and the pending queue." :
            "Check the selected files or add a comment. Nothing was sent.");
    }
    void ProcessEvent(Rml::Event& event) override {
        auto* target = event.GetTargetElement();
        if (event.GetType() == "change") {
            if (visible && target == element("auto")) {
                try { client.outbox.setAutomatic(target->HasAttribute("checked")); }
                catch (const std::exception&) {
                    check("auto", client.outbox.automatic());
                    text("status", "Could not save your automatic reporting choice.");
                }
            }
            return;
        }
        while (target && target->GetTagName() != "button") target = target->GetParentNode();
        if (target) activate(target->GetId());
    }
};
ReportView::ReportView(const std::filesystem::path& path, diagnostics::Client& client,
                       const viewer::Settings& settings, const std::string& address)
    : impl_(std::make_unique<Impl>(path, client, settings, address)) {}
ReportView::~ReportView() = default;
void ReportView::open() { impl_->open(); }
void ReportView::close() { impl_->close(); }
bool ReportView::visible() const { return impl_->visible; }
void ReportView::draw(int width, int height) {
    auto& in = *impl_;
    if (!in.visible) return;
    if (in.sent) in.text("status", in.client.outbox.status() + " You can close this window and keep playing.");
    in.context->SetDimensions({width, height});
    in.context->SetDensityIndependentPixelRatio(std::min(float(width) / 960, float(height) / 600));
    in.runtime->renderer().render(*in.context, width, height);
}
void ReportView::pointer(float x, float y) {
    const auto size = impl_->context->GetDimensions();
    impl_->context->ProcessMouseMove(int(x * size.x), int(y * size.y), 0);
}
void ReportView::button(bool down) {
    if (down) impl_->context->ProcessMouseButtonDown(0, 0);
    else impl_->context->ProcessMouseButtonUp(0, 0);
}
void ReportView::wheel(float amount) { impl_->context->ProcessMouseWheel(-amount, 0); }
void ReportView::key(int code, int action, int mods) {
    auto& in = *impl_;
    if (code == GLFW_KEY_ESCAPE) {
        if (action == GLFW_PRESS) in.activate("cancel");
        return;
    }
    auto* focus = in.context->GetFocusElement();
    if (focus && focus->GetTagName() != "textarea" &&
        (code == GLFW_KEY_ENTER || code == GLFW_KEY_KP_ENTER || code == GLFW_KEY_SPACE)) {
        if (action == GLFW_PRESS) focus->Click();
        return;
    }
    if (action == GLFW_RELEASE) in.context->ProcessKeyUp(inputKey(code), modifiers(mods));
    else in.context->ProcessKeyDown(inputKey(code), modifiers(mods));
}
void ReportView::character(unsigned codepoint) { impl_->context->ProcessTextInput(Rml::Character(codepoint)); }
} // namespace multiplayer
