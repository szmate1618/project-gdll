#include "window_shards.hpp"
#include "window_layer.hpp"
#include "floorplan_layer.hpp"
#include "collision_world.hpp"
#include <algorithm>
#include <cmath>

namespace viewer {
namespace {
struct Random {
    std::uint32_t seed;
    float next() {
        seed=1664525u*seed+1013904223u;
        return float(seed>>8)/16777216.f;
    }
};

void triangle(Vertex*& output, glm::vec3 a,glm::vec3 b,glm::vec3 c,glm::vec3 normal,glm::vec4 color) {
    for (auto v:{a,b,c}) *output++={v,normal,{},color};
}
void shard(Vertex*& output,const std::array<glm::vec3,3>& corners,glm::vec3 normal,float tint) {
    const auto a=corners[0],b=corners[1],c=corners[2];
    triangle(output,a,b,c,normal,{.53f+tint,.80f+tint,.88f+tint,.48f});
    // A bright, narrow chipped edge catches the light on dark indoor floors.
    const auto middle=(a+b+c)/3.f;
    const auto line=glm::mix(a,middle,.036f);
    const auto end=glm::mix(c,middle,.036f);
    const glm::vec4 edge(.8f,.98f,1,.95f);
    triangle(output,a,line,c,normal,edge);
    triangle(output,c,line,end,normal,edge);
}
bool sameBreak(const WindowState& a,const WindowState& b) {
    return a.id==b.id && a.breakTick==b.breakTick && a.breakAngle==b.breakAngle &&
           a.u==b.u && a.v==b.v && a.outward==b.outward;
}
} // namespace

void WindowShards::select(const WindowLayer* layer,glm::vec3 eye) {
    visible_.clear();
    if (!layer || !layer->hasCutouts()) {
        candidates_.clear();
        source_=layer;
        revision_=layer?layer->revision():0;
        return;
    }
    // Reuse a slightly wider sorted list during short walks. The actual
    // distance and building detail tests still run at the current eye.
    constexpr float radius=40, margin=2;
    if (source_!=layer || revision_!=layer->revision() || glm::distance(eye,center_)>margin) {
        source_=layer;
        revision_=layer->revision();
        center_=eye;
        candidates_.clear();
        const glm::vec3 extent(radius+margin);
        for (auto id:layer->nearby(eye-extent,eye+extent)) {
            const auto state=layer->state(id);
            if (state.broken()) candidates_.push_back(state);
        }
        std::sort(candidates_.begin(),candidates_.end(),[](auto& a,auto& b){return a.id<b.id;});
    }
    std::uint32_t last=UINT32_MAX;
    bool detailed=false;
    for (const auto& state:candidates_) {
        const auto& opening=layer->opening(state.id);
        if (glm::distance(opening.center,eye)>radius) continue;
        if (last!=opening.building) {
            last=opening.building;
            detailed=layer->detailed(layer->building(state.id),{eye});
        }
        if (detailed) visible_.push_back(state);
    }
}

std::vector<WindowShards::Support> WindowShards::changedFloors(const FloorplanLayer* floors) {
    std::vector<Support> changed;
    const auto revision=floors?floors->revision():0;
    if (floors_==floors && floorRevision_==revision) return changed;
    if (floors_!=floors) supports_.clear();
    floors_=floors;
    floorRevision_=revision;
    // Resident plans have fixed geometry. A neighboring footprint can also
    // support a fragment thrown out through a window on a shared wall.
    for (auto it=supports_.begin();it!=supports_.end();) {
        if (floors && floors->resident().count(it->first)) { ++it; continue; }
        changed.push_back(it->second);
        it=supports_.erase(it);
    }
    if (floors) for (const auto& [name,plan]:floors->resident()) {
        const Support bounds{plan.minimum,plan.maximum};
        if (supports_.emplace(name,bounds).second) changed.push_back(bounds);
    }
    return changed;
}

void WindowShards::prepare(const CollisionWorld& world,const FloorplanLayer* floors,Pane& batch) {
    const auto& state=batch.state;
    batch.flights.clear();
    batch.flights.reserve(8);
    const auto& layer=*world.windows();
    const auto& w=layer.opening(state.id);
    const auto pane=layer.leaf(state.id,state.breakAngle);
    const auto half=pane.halfGlass();
    const auto hit=(glm::vec2(state.u,state.v)-128.f)/127.f*half;
    Random random{state.id*747796405u+std::uint32_t(state.u)*65536u+state.v};
    // An irregular perimeter fan covers the complete pane at the instant
    // of impact, with shared corners and one split along each border.
    glm::vec2 rim[8]={{-half.x,-half.y},{},{half.x,-half.y},{},{half.x,half.y},{},{-half.x,half.y},{}};
    for (int j=1;j<8;j+=2) rim[j]=glm::mix(rim[j-1],rim[(j+1)%8],.25f+.5f*random.next());
    const bool resident=!floors || floors->resident().count(layer.building(state.id).name);
    for (int i=0;i<8;++i) {
        const glm::vec2 points[]={hit,rim[i],rim[(i+1)%8]};
        const auto center=(points[0]+points[1]+points[2])/3.f;
        const auto start=pane.glassPoint(center.x,center.y);
        const float side=(state.outward?1.f:-1.f)*(i%3==0?-1.f:1.f);
        const auto target=start+pane.outward*side*(.4f+random.next()*.9f)+pane.right*(random.next()-.5f)*.7f;
        const float spin=6.28f*random.next(), kick=.4f+random.next()*1.1f, tint=.13f*random.next();
        const float offset=glm::dot(target-w.center,w.outward());
        // Never project through an unloaded upper floor onto terrain. Breaking
        // a remote window does not pin the building or generate its contents.
        if (offset<0 && !resident) continue;
        auto landing=target;
        const float clearance=.25f;
        if (std::abs(offset)<clearance) landing+=w.outward()*(std::copysign(clearance,offset)-offset);
        const auto floor=world.staticGroundAt(landing.x,landing.z,start.y-160.f,start.y+.01f);
        if (!floor || floor->normal.y<.45f) continue;
        landing.y=floor->height+.006f+.001f*i;
        const float duration=(kick+std::sqrt(kick*kick+19.6f*std::max(0.f,start.y-landing.y)))/9.8f;
        const auto restX=glm::normalize(glm::cross(glm::vec3(0,0,1),floor->normal));
        const auto restY=glm::cross(floor->normal,restX);
        const auto initial=glm::quat_cast(glm::mat3(pane.right,glm::vec3(0,1,0),pane.outward));
        const auto final=glm::quat_cast(glm::mat3(restX,restY,floor->normal))*glm::angleAxis(spin,glm::vec3(0,0,1));
        batch.flights.push_back({start,landing,initial,final,{points[0]-center,points[1]-center,points[2]-center},
                                 duration,tint,state.breakTick});
    }
    batch.count=std::uint32_t(batch.flights.size())*9;
}

void WindowShards::animate(Pane& batch,double seconds) {
    Vertex* output=mesh_.vertices.data()+batch.first;
    bool falling=false;
    for (const auto& f:batch.flights) {
        const float age=f.tick ? std::max(0.f,float(seconds-f.tick/60.)) : f.duration;
        const float t=std::min(age/f.duration,1.f);
        falling|=t<1;
        auto position=glm::mix(f.start,f.landing,t);
        position.y+=4.9f*f.duration*f.duration*t*(1-t);
        const auto pose=glm::slerp(f.initial,f.final,t)*glm::angleAxis(t*6.2831853f,glm::vec3(1,0,0));
        std::array<glm::vec3,3> corners;
        for (int j=0;j<3;++j) corners[j]=position+pose*glm::vec3(f.offsets[j]*(1.f-.42f*t),0);
        shard(output,corners,pose*glm::vec3(0,0,1),f.tint);
    }
    changedRanges_.push_back(batch.first);
    falling_|=falling;
    if (!falling) batch.flights.clear();
}

bool WindowShards::update(const CollisionWorld& world,const FloorplanLayer* floors,glm::vec3 eye,double seconds) {
    changedRanges_.clear();
    const auto* layer=world.windows();
    const bool reset=layer!=source_ || floors!=floors_;
    const auto changed=changedFloors(floors);
    select(layer,eye);
    const auto reusable=[&](const WindowState& state,const Pane& pane) {
        if (reset || !sameBreak(state,pane.state)) return false;
        if (changed.empty()) return true;
        const auto& w=layer->opening(state.id);
        // Half a width to the hinge, a full swing, then the scatter and clearance.
        const float reach=1.5f*w.width+2.f;
        for (const auto& floor:changed)
            if (w.center.x+reach>=floor.minimum.x && w.center.x-reach<=floor.maximum.x &&
                w.center.z+reach>=floor.minimum.z && w.center.z-reach<=floor.maximum.z) return false;
        return true;
    };
    indicesChanged_=!std::equal(visible_.begin(),visible_.end(),panes_.begin(),panes_.end(),reusable);
    if (!indicesChanged_ && !falling_) return false;

    if (indicesChanged_) {
        // Merge in leaf order, recycling slots only after all departures are
        // known. A newly visible pane does not move its settled neighbors.
        std::vector<Pane> next;
        next.reserve(visible_.size());
        auto old=panes_.begin();
        for (const auto& state:visible_) {
            while (old!=panes_.end() && old->state.id<state.id) freeRanges_.push_back((old++)->first);
            if (old!=panes_.end() && reusable(state,*old)) next.push_back(std::move(*old++));
            else next.push_back({state,UINT32_MAX,0,{}});
        }
        while (old!=panes_.end()) freeRanges_.push_back((old++)->first);
        panes_=std::move(next);
        mesh_.indices.clear();
        if (panes_.empty()) {
            mesh_.vertices.clear();
            freeRanges_.clear();
        }
        for (auto& pane:panes_) {
            if (pane.first==UINT32_MAX) {
                if (freeRanges_.empty()) {
                    pane.first=static_cast<std::uint32_t>(mesh_.vertices.size());
                    mesh_.vertices.resize(mesh_.vertices.size()+verticesPerLeaf);
                } else {
                    pane.first=freeRanges_.back();
                    freeRanges_.pop_back();
                }
                prepare(world,floors,pane);
            }
            for (std::uint32_t i=0;i<pane.count;++i) mesh_.indices.push_back(pane.first+i);
        }
    }
    falling_=false;
    for (auto& pane:panes_) if (!pane.flights.empty()) animate(pane,seconds);
    return indicesChanged_ || !changedRanges_.empty();
}
} // namespace viewer
