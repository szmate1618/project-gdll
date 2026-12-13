#include "zombie_render_updates.hpp"

#include <iostream>
#include <stdexcept>
#include <utility>

namespace {
void require(bool condition, const char* message) { if (!condition) throw std::runtime_error(message); }
}

int main() {
    try {
        viewer::ZombieRenderUpdates changes;
        auto update = changes.since(0);
        require(update.full, "A new consumer must initialize all instances");
        auto cursor = update.revision;
        changes.acknowledge(cursor);
        require(!changes.since(cursor).ids, "An unchanged layer must have no instance work");
        changes.mark(99999, false);
        changes.mark(99999, true);
        changes.mark(7, false);
        changes.markClock(7);
        changes.markClock(8);
        changes.markClock(8);
        changes.markClock(9);
        changes.mark(9, false);
        changes.markClock(99999);
        update = changes.since(cursor);
        require(!update.full && *update.ids == std::vector<std::size_t>{99999, 7, 8, 9}, "Multiple changes must deduplicate by stable ID");
        require(changes.clockOnly(8) && !changes.boundsChanged(8) && !changes.clockOnly(7) &&
                !changes.clockOnly(9) && !changes.clockOnly(99999), "Broader changes must override clocks in either order");
        require(changes.boundsChanged(99999) && !changes.boundsChanged(7), "Bounds changes must merge without promoting state-only updates");
        const auto stale = update.revision;
        changes.mark(42, true);
        changes.acknowledge(stale);
        require(changes.since(cursor).ids->size() == 5, "An old acknowledgement must not discard newer changes");
        update = changes.since(cursor);
        cursor = update.revision;
        changes.acknowledge(cursor);
        require(changes.since(stale).full, "A second consumer that missed a retired batch must fully refresh");
        changes.markClock(7);
        update = changes.since(cursor);
        require(update.ids->size() == 1 && changes.clockOnly(7), "Retired flags must not contaminate later updates");
        changes.markTransform(7);
        changes.markTransform(8);
        changes.markClock(8);
        require(changes.transformOnly(7) && changes.transformOnly(8) && !changes.clockOnly(7) &&
                changes.boundsChanged(7) && changes.boundsChanged(8), "Motion must include clocks in either order");
        changes.mark(7, false);
        changes.mark(9, false);
        changes.markTransform(9);
        changes.mark(8, true);
        for (const auto id : {7u, 8u, 9u})
            require(!changes.transformOnly(id) && !changes.clockOnly(id) && changes.boundsChanged(id),
                    "Combining motion and appearance must update both staging and bounds");
        changes.invalidate();
        require(changes.since(cursor).full, "Bulk edits must invalidate cached instances");
        update = changes.since(cursor);
        cursor = update.revision;
        changes.acknowledge(cursor);
        viewer::ZombieRenderUpdates replacement;
        changes = std::move(replacement);
        require(changes.since(cursor).full, "Replacing a publisher must invalidate its existing consumers");
        std::cout << "Zombie render update tests passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
