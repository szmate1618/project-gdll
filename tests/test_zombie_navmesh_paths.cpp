#include "navmesh_fixture.hpp"
#include "zombie_navmesh_paths.hpp"
#include <atomic>
#include <cstdlib>
#include <iostream>
#include <new>
#include <stdexcept>

namespace {
std::atomic<std::size_t> allocations{0};
void require(bool condition,const char* message) { if (!condition) throw std::runtime_error(message); }
}
void* operator new(std::size_t size) {
    ++allocations;
    if (void* p=std::malloc(size?size:1)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t size) { return ::operator new(size); }
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p,std::size_t) noexcept { std::free(p); }
void operator delete[](void* p,std::size_t) noexcept { std::free(p); }

int main() try {
    using namespace viewer::navmesh_path;
    const auto mesh=test_navmesh::squares(8,8,{{3,3},{3,4},{3,5}});
    PathManager manager(mesh,2), one(mesh,1), limited(mesh,2,1);
    PathManager greedy(mesh,2,Search::defaultNodeLimit,32,true,true);
    PathManager greedyLimited(mesh,2,1,2,false,true);
    const auto disconnected=test_navmesh::convexSquares(5,3,{{2,0},{2,1},{2,2}});
    PathManager components(disconnected,1,1,8);
    require(manager.capacityBytes()==10'000'000 && manager.nodeLimit()==50'000 && manager.heuristicWeight()==2 && !manager.greedy(),
            "manager construction contracts");
    require(greedy.greedy() && greedy.reopenClosed() && greedy.heuristicWeight()==32 &&
            greedyLimited.greedy(), "manager greedy option forwarding");
    const auto before=allocations.load();
    const auto first=manager.request(0,{1,4.5},{7,4.5});
    require(first && manager.pathFor(0)==first, "zombie ID zero mapping");
    const auto path=manager.view(first);
    require(path.size>2 && path[0]==Point{1,4.5} && path[path.size-1]==Point{7,4.5}, "detour and exact endpoints");
    for (std::size_t i=1;i<path.size;++i) require(mesh.segmentClear(path[i-1],path[i]), "invalid manager route");
    const auto second=manager.request(UINT64_MAX,{1,1},{7,1});
    require(second && manager.view(first).points==path.points, "other requests preserve borrowed paths");
    require(!manager.request(3,{1,1},{2,1}) && manager.lastStatus()==Status::bufferFull, "metadata capacity");
    require(!manager.request(0,{1,1},{3.5,3.5}) && manager.pathFor(0)==first, "failed replacement preserves path");
    const auto replacement=manager.request(0,{1,1},{2,1});
    require(replacement && replacement!=first && !manager.view(first).size, "replacement handle lifetime");
    require(manager.releaseZombie(UINT64_MAX) && !manager.release(second), "release removes ownership");
    for (std::uint64_t i=0;i<200;++i) {
        const auto id=manager.request(i+1000,{1,1},{7,1});
        require(id && manager.release(id), "reusable mapping tombstones and spans");
        require(one.request(i,{1,1},{7,1}) && one.request(i,{1,1},{6,1}) && one.releaseZombie(i),
                "single-slot replacement span coalescing");
    }
    require(!limited.request(0,{1,1},{7,7}) && limited.lastStatus()==Status::searchLimit, "manager search cap");
    manager.clear();
    require(!manager.usedBytes() && !manager.pathFor(0) && !manager.view(replacement).size, "clear ownership and arena");
    const auto after=manager.request(0,{1,1},{2,1});
    require(after && after!=replacement && manager.usedBytes()==manager.view(after).size*sizeof(Point), "clear never aliases handles");
    // The triangular mesh can insert additional (collinear) portal corners.
    // Compare each extension with the independently planned leg.
    for (const Point goal : {Point{6,1},Point{6,6}}) {
        const auto prefix = manager.view(after);
        const auto leg = one.view(one.request(0, prefix[prefix.size - 1], goal));
        require(leg.size >= 2 && manager.append(after, goal), "could not extend a contiguous route");
        const auto path = manager.view(after);
        require(path.size == prefix.size + leg.size - 1, "lost or duplicated an authored stop");
        for (std::size_t i = 0; i < leg.size; ++i)
            require(path[prefix.size - 1 + i] == leg[i], "extension lost a corner or changed the endpoint");
    }
    const auto combined = manager.view(after);
    require(!manager.append(after, {3.5,4.5}) && manager.lastStatus() == Status::blockedEndpoint &&
            manager.view(after).size == combined.size, "failed extension damaged a path");
    const auto adjacent = manager.request(1, {1,1}, {2,1});
    require(adjacent && !manager.append(after, {6,7}) && manager.lastStatus() == Status::bufferFull &&
            manager.view(adjacent)[0] == Point{1,1}, "extension overwrote an adjacent allocation");
    require(manager.release(after) && !manager.append(after, {1,1}) && manager.release(adjacent) &&
            !manager.usedBytes(), "releasing a route leaked waypoints or left a usable handle");
    // A retired walker leaves enough room for the first leg but not the
    // complete patrol. The live neighbor's borrowed view must stay valid.
    const Point start{1.125,4.75}, turn{1.25,4.75}, finish{7,4.5};
    const auto retired = manager.request(0, start, turn);
    const auto neighbor = manager.request(1, turn, start);
    const auto borrowed = manager.view(neighbor);
    require(manager.view(retired).size == 2 && neighbor && manager.release(retired),
            "could not create a two-point gap before a live route");
    const auto patrol = manager.request(2, start, turn, true);
    require(patrol && manager.append(patrol, finish), "short gap prevented a longer patrol");
    const auto route = manager.view(patrol);
    require(route.size > 3 && route[0] == start && route[1] == turn && route[route.size-1] == finish &&
            manager.view(neighbor).points == borrowed.points && borrowed[0] == turn &&
            manager.usedBytes() == (borrowed.size + route.size) * sizeof(Point),
            "patrol lost its turn, moved a live route or miscounted waypoints");
    require(manager.release(neighbor) && manager.release(patrol) && !manager.usedBytes(),
            "fragmented patrol leaked waypoints");
    const auto greedyPath=greedy.request(42,{1,4.5},{7,4.5});
    require(greedyPath && greedy.pathFor(42)==greedyPath, "greedy manager zombie mapping");
    const auto greedyView=greedy.view(greedyPath);
    require(greedyView.size>2 && greedyView[0]==Point{1,4.5} &&
            greedyView[greedyView.size-1]==Point{7,4.5}, "greedy manager exact endpoints");
    for (std::size_t i=1;i<greedyView.size;++i)
        require(mesh.segmentClear(greedyView[i-1],greedyView[i]), "invalid greedy manager route");
    require(!greedy.request(42,{1,1},{3.5,3.5}) && greedy.pathFor(42)==greedyPath,
            "failed greedy replacement lost its existing path");
    require(!greedyLimited.request(42,{1,1},{7,7}) &&
            greedyLimited.lastStatus()==Status::searchLimit, "greedy manager search cap");
    require(greedy.releaseZombie(42) && !greedy.usedBytes(), "greedy manager arena release");
    greedy.clear();
    const auto retained=components.request(7,{.2,.2},{.8,.8});
    require(retained && components.pathFor(7)==retained, "component manager initial path");
    const auto retainedView=components.view(retained);
    const auto retainedBytes=components.usedBytes();
    require(!components.request(7,{.2,.2},{4.8,2.8}) && components.lastStatus()==Status::noPath,
            "disconnected replacement did not reject before its one-node cap");
    require(components.lastStats().storedNodes==0 && components.lastStats().expandedNodes==0 &&
            components.lastStats().neighborTests==0 && components.lastStats().funnelTests==0 &&
            components.lastStats().locationTests>0, "disconnected replacement entered search");
    require(components.pathFor(7)==retained && components.view(retained).points==retainedView.points &&
            components.usedBytes()==retainedBytes, "disconnected replacement lost the existing path");
    require(!components.request(7,{.2,.2},{1.8,2.8}) &&
            components.lastStatus()==Status::searchLimit && components.pathFor(7)==retained,
            "same-component replacement bypassed the node cap or lost its existing path");
    require(!components.request(7,{.2,.2},{2.5,1.5}) &&
            components.lastStatus()==Status::blockedEndpoint && components.pathFor(7)==retained,
            "blocked replacement changed status precedence or lost its existing path");
    const auto recovered=components.request(7,{.2,.2},{.8,.8});
    require(recovered && recovered!=retained && !components.view(retained).size &&
            components.pathFor(7)==recovered, "component manager failed to recover after rejection");
    components.clear();
    require(!components.usedBytes() && !components.pathFor(7), "component manager clear");
    // Alternate endpoints inside one convex polygon so each leg adds one
    // point, including the last usable slot in the waypoint buffer.
    const Point a{.2,.2}, b{.8,.8};
    const auto full = components.request(7, a, b);
    const auto capacity = components.capacityBytes() / sizeof(Point);
    for (std::size_t i = 2; i < capacity; ++i)
        require(components.append(full, i % 2 ? b : a), "route exhausted the buffer too early");
    require(components.usedBytes() == components.capacityBytes() &&
            !components.append(full, a) && components.lastStatus() == Status::bufferFull &&
            components.view(full).size == capacity && components.view(full)[capacity - 1] == b,
            "a full waypoint buffer truncated or overwrote the last leg");
    require(components.release(full) && !components.usedBytes(), "full route leaked waypoints");
    require(allocations.load()==before, "manager requests, releases and clears must not allocate");
    std::cout<<"Navmesh path-manager ownership, arena and allocation tests passed\n";
    return 0;
} catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; return 1; }
