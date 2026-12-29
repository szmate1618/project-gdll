#include "crash_capture.hpp"
#include <client/crash_report_database.h>
#include <client/crashpad_client.h>
#include <client/settings.h>
#include <algorithm>
#include <vector>

namespace multiplayer::diagnostics {
Capture startCapture(const fs::path& directory, const fs::path& handler, const std::string& launchId,
                     const std::string& build, bool enabled) {
    Capture result;
    if (!enabled && !fs::exists(directory)) return result;
    privateDirectory(directory);
    const base::FilePath path(directory.native());
    using Database = crashpad::CrashReportDatabase;
    auto db = Database::Initialize(path);
    if (!db || !db->GetSettings()->SetUploadsEnabled(false)) return result;
    std::vector<Database::Report> pending, completed;
    db->CleanDatabase(86400);
    if (db->GetPendingReports(&pending) != Database::kNoError ||
        db->GetCompletedReports(&completed) != Database::kNoError) return result;
    pending.insert(pending.end(), completed.begin(), completed.end());
    std::sort(pending.begin(), pending.end(), [](const auto& a, const auto& b) {
        return a.creation_time > b.creation_time;
    });
    const auto cutoff = std::time(nullptr) - localDays * 86400;
    for (const auto& report : pending) {
        if (result.retained.size() >= 3 || report.creation_time < cutoff) {
            db->DeleteReport(report.uuid);
            continue;
        }
        auto id = report.uuid.ToString();
        id.erase(std::remove(id.begin(), id.end(), '-'), id.end());
        result.retained.emplace(id, report.file_path.value());
    }
    if (!enabled || !validId(launchId) || !fs::is_regular_file(handler)) return result;
    // Match a dump to its launch exactly, even with simultaneous game processes.
    auto uuid = launchId;
    for (auto position : {20, 16, 12, 8}) uuid.insert(position, "-");
    static crashpad::CrashpadClient client;
    result.started = client.StartHandler(base::FilePath(handler.native()), path, {}, "", "",
        {{"product", "Godollo"}, {"build", build}}, {"--no-periodic-tasks"}, false, false,
        {}, {}, false, {}, {}, uuid);
    return result;
}
} // namespace multiplayer::diagnostics
