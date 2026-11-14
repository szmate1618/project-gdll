#include "procedural_race_track.hpp"
#include "procedural_race_surface.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>

namespace viewer::procedural_race_detail {
namespace {
using Point=glm::dvec2; // World X/Z meters.
using EncodedPoint=std::array<std::int32_t,2>;
constexpr double units=proceduralRaceUnitsPerMeter,extent=500,cell=5;
constexpr std::size_t controlCount=20,samplesPerSpan=64;

double cross(Point a,Point b) { return a.x*b.y-a.y*b.x; }
EncodedPoint encode(Point point) {
    return {static_cast<std::int32_t>(std::llround(point.x*units)),static_cast<std::int32_t>(std::llround(point.y*units))};
}
Point decode(EncodedPoint point) { return {double(point[0])/units,double(point[1])/units}; }
Point quantized(Point point) { return decode(encode(point)); }
glm::vec2 published(Point point) { const auto p=quantized(point); return {float(p.x),float(p.y)}; }
struct Ground { double height,normalY; };
class TerrainGrid {
public:
    explicit TerrainGrid(const std::vector<std::int32_t>& heights) : heights_(heights) {
        if (heights.size()!=std::size_t(proceduralRaceGridSide*proceduralRaceGridSide))
            throw std::invalid_argument("Contour racing requires a 201 by 201 height grid");
        for (const auto height:heights) if (height < -128*proceduralRaceUnitsPerMeter || height > 128*proceduralRaceUnitsPerMeter)
            throw std::invalid_argument("Contour terrain height exceeds its world bounds");
        const auto bounds=std::minmax_element(heights.begin(),heights.end());
        plane=(double(*bounds.first)+double(*bounds.second))*.5/units;
    }
    double height(int id) const { return double(heights_[std::size_t(id)])/units; }
    Point point(int id) const { return {-extent+(id%proceduralRaceGridSide)*cell,-extent+(id/proceduralRaceGridSide)*cell}; }
    Ground sample(Point point) const {
        if (std::abs(point.x)>extent || std::abs(point.y)>extent) return {0,0};
        const auto grid=(point+Point(extent))/cell;
        const int x=std::clamp(int(std::floor(grid.x)),0,proceduralRaceGridSide-2),z=std::clamp(int(std::floor(grid.y)),0,proceduralRaceGridSide-2);
        const auto id=z*proceduralRaceGridSide+x;
        const double a=height(id),b=height(id+proceduralRaceGridSide),c=height(id+proceduralRaceGridSide+1),d=height(id+1);
        const double u=grid.x-x,v=grid.y-z;
        const double dx=v>=u?(c-b)/cell:(d-a)/cell,dz=v>=u?(b-a)/cell:(c-d)/cell;
        return {v>=u?a+(b-a)*v+(c-b)*u:a+(d-a)*u+(c-d)*v,1/std::sqrt(1+dx*dx+dz*dz)};
    }
    double plane=0;
private:
    const std::vector<std::int32_t>& heights_;
};
struct Segment { Point a,b; double cumulative=0; };
bool clipToSamplingArea(Point& a,Point& b) {
    const auto delta=b-a; double begin=0,end=1;
    for (int axis=0;axis<2;++axis) {
        if (std::abs(delta[axis])<1e-12) { if (std::abs(a[axis])>450) return false; continue; }
        double low=(-450-a[axis])/delta[axis],high=(450-a[axis])/delta[axis];
        if (low>high) std::swap(low,high);
        begin=std::max(begin,low); end=std::min(end,high); if (begin>=end) return false;
    }
    b=a+delta*end; a+=delta*begin; return glm::length(b-a)>1e-8;
}
std::vector<Segment> contourSegments(const TerrainGrid& terrain) {
    std::map<std::pair<int,int>,Point> intersections;
    std::set<std::array<double,4>> segments;
    std::vector<Segment> result; double total=0;
    const auto edgePoint=[&](int a,int b) {
        if (terrain.height(a)==terrain.plane) b=a;
        else if (terrain.height(b)==terrain.plane) a=b;
        if (b<a) std::swap(a,b);
        const auto key=std::make_pair(a,b); const auto found=intersections.find(key);
        if (found!=intersections.end()) return found->second;
        const auto point=terrain.point(a)+(terrain.point(b)-terrain.point(a))*(a==b?0:(terrain.plane-terrain.height(a))/(terrain.height(b)-terrain.height(a)));
        intersections.emplace(key,point); return point;
    };
    const auto triangle=[&](std::array<int,3> vertices) {
        std::vector<Point> points;
        for (int i=0;i<3;++i) {
            const int a=vertices[std::size_t(i)],b=vertices[std::size_t((i+1)%3)];
            const double first=terrain.height(a)-terrain.plane,second=terrain.height(b)-terrain.plane;
            if (first==0) points.push_back(edgePoint(a,a));
            if (second==0) points.push_back(edgePoint(b,b));
            if ((first<0 && second>0) || (first>0 && second<0)) points.push_back(edgePoint(a,b));
        }
        std::sort(points.begin(),points.end(),[](Point a,Point b) { return a.x<b.x || (a.x==b.x && a.y<b.y); });
        points.erase(std::unique(points.begin(),points.end(),[](Point a,Point b) { return a==b; }),points.end());
        if (points.size()!=2) return; // A fully coplanar face has no unique contour segment.
        auto a=points[0],b=points[1]; if (!clipToSamplingArea(a,b)) return;
        if (!segments.insert({a.x,a.y,b.x,b.y}).second) return;
        total+=glm::length(b-a); result.push_back({a,b,total});
    };
    for (int z=0;z+1<proceduralRaceGridSide;++z) for (int x=0;x+1<proceduralRaceGridSide;++x) {
        const int a=z*proceduralRaceGridSide+x,b=a+proceduralRaceGridSide,c=b+1,d=a+1;
        triangle({a,b,c}); triangle({a,c,d});
    }
    if (result.empty()) throw std::runtime_error("The terrain's 50% elevation plane has no usable contours");
    return result;
}
class Random {
public:
    explicit Random(std::uint32_t seed) : state_(seed) {}
    double uniform() {
        auto value=(state_+=0x9e3779b9u); value^=value>>16; value*=0x7feb352du;
        value^=value>>15; value*=0x846ca68bu; value^=value>>16;
        return (double(value)+.5)/4294967296.;
    }
private:
    std::uint32_t state_;
};
std::vector<Point> chooseControls(const std::vector<Segment>& segments,const TerrainGrid& terrain,Random& random,double width) {
    std::vector<Point> result;
    for (int draw=0;draw<2000 && result.size()<controlCount;++draw) {
        const double position=random.uniform()*segments.back().cumulative;
        const auto found=std::lower_bound(segments.begin(),segments.end(),position,[](const auto& segment,double distance) { return segment.cumulative<distance; });
        const double before=found==segments.begin()?0:(found-1)->cumulative;
        const auto point=quantized(found->a+(found->b-found->a)*((position-before)/(found->cumulative-before)));
        if (std::abs(terrain.sample(point).height-terrain.plane)>2/units) continue;
        if (std::any_of(result.begin(),result.end(),[&](Point other) { return glm::length(other-point)<2*width+.01; })) continue;
        result.push_back(point);
    }
    if (result.size()!=controlCount) return {};
    std::vector<Point> ordered{result.front()}; result.erase(result.begin());
    while (!result.empty()) {
        const auto next=std::min_element(result.begin(),result.end(),[&](Point a,Point b) { return glm::length(a-ordered.back())<glm::length(b-ordered.back()); });
        ordered.push_back(*next); result.erase(next);
    }
    for (int pass=0;pass<200;++pass) {
        double best=1e-8; std::size_t begin=0,end=0;
        for (std::size_t i=0;i<ordered.size();++i) for (std::size_t j=i+2;j<ordered.size();++j) {
            if (i==0 && j+1==ordered.size()) continue;
            const auto a=ordered[i],b=ordered[(i+1)%ordered.size()],c=ordered[j],d=ordered[(j+1)%ordered.size()];
            const double improvement=glm::length(a-b)+glm::length(c-d)-glm::length(a-c)-glm::length(b-d);
            if (improvement>best) { best=improvement; begin=i+1; end=j+1; }
        }
        if (!end) break;
        std::reverse(ordered.begin()+std::ptrdiff_t(begin),ordered.begin()+std::ptrdiff_t(end));
    }
    return ordered;
}
std::vector<Point> bezierLoop(const std::vector<Point>& controls,double tangentScale) {
    std::vector<Point> result; result.reserve(controls.size()*samplesPerSpan);
    for (std::size_t i=0;i<controls.size();++i) {
        const auto before=controls[(i+controls.size()-1)%controls.size()],a=controls[i],b=controls[(i+1)%controls.size()],after=controls[(i+2)%controls.size()];
        const auto handleA=a+(b-before)*tangentScale,handleB=b-(after-a)*tangentScale;
        for (std::size_t sample=0;sample<samplesPerSpan;++sample) {
            const double t=double(sample)/samplesPerSpan,s=1-t;
            const auto point=quantized(a*(s*s*s)+handleA*(3*s*s*t)+handleB*(3*s*t*t)+b*(t*t*t));
            if (result.empty() || point!=result.back()) result.push_back(point);
        }
    }
    if (result.front()==result.back()) result.pop_back();
    return result;
}
double distanceSquared(Point point,Point a,Point b) {
    const auto edge=b-a;
    const double t=std::clamp(glm::dot(point-a,edge)/glm::dot(edge,edge),0.,1.);
    const auto delta=point-a-edge*t; return glm::dot(delta,delta);
}
bool intersects(Point a,Point b,Point c,Point d) {
    if (std::max(a.x,b.x)<std::min(c.x,d.x) || std::max(c.x,d.x)<std::min(a.x,b.x) ||
        std::max(a.y,b.y)<std::min(c.y,d.y) || std::max(c.y,d.y)<std::min(a.y,b.y)) return false;
    const auto first=cross(b-a,c-a),second=cross(b-a,d-a),third=cross(d-c,a-c),fourth=cross(d-c,b-c);
    if (first*second<0 && third*fourth<0) return true;
    return (first==0 && distanceSquared(c,a,b)<1e-12) || (second==0 && distanceSquared(d,a,b)<1e-12) ||
        (third==0 && distanceSquared(a,c,d)<1e-12) || (fourth==0 && distanceSquared(b,c,d)<1e-12);
}
class Route {
public:
    Route(const std::vector<Point>& points,double width) : points(points),arc(points.size()+1,0) {
        for (std::size_t i=0;i<points.size();++i) {
            arc[i+1]=arc[i]+glm::length(points[(i+1)%points.size()]-points[i]);
            const auto previous=encode(points[(i+points.size()-1)%points.size()]),next=encode(points[(i+1)%points.size()]);
            const double x=double(next[0])-previous[0],z=double(next[1])-previous[1];
            // Match roadMesh's integer length and rounded side offsets. The
            // actual ribbon, rather than a capsule around its centerline,
            // determines whether an entire starting car fits on the asphalt.
            const double length=std::floor(std::sqrt(x*x+z*z));
            const double halfWidthUnits=std::floor(width*units*.5);
            const Point side=length==0?Point(0):decode({std::int32_t(std::llround(-z*halfWidthUnits/length)),std::int32_t(std::llround(x*halfWidthUnits/length))});
            left.push_back(points[i]+side); right.push_back(points[i]-side);
        }
    }
    Point at(double distance) const {
        distance=std::fmod(distance,arc.back()); if (distance<0) distance+=arc.back();
        const auto next=std::upper_bound(arc.begin(),arc.end(),distance);
        const auto i=std::min(points.size()-1,std::size_t(next-arc.begin()-1));
        return points[i]+(points[(i+1)%points.size()]-points[i])*((distance-arc[i])/(arc[i+1]-arc[i]));
    }
    Point direction(double distance,double reach=2) const {
        const auto difference=at(distance+reach)-at(distance-reach); return difference/glm::length(difference);
    }
    bool contains(Point point) const {
        for (std::size_t i=0;i<points.size();++i) {
            const auto next=(i+1)%points.size();
            const std::array<Point,4> quad{right[i],right[next],left[next],left[i]};
            bool inside=true;
            for (std::size_t edge=0;edge<4;++edge)
                if (cross(quad[(edge+1)%4]-quad[edge],point-quad[edge]) < -1e-9) { inside=false; break; }
            if (inside) return true;
        }
        return false;
    }
    const std::vector<Point>& points;
    std::vector<double> arc;
    std::vector<Point> left,right;
};
bool usableRoad(const Route& route,double width) {
    const auto& points=route.points; const auto count=points.size();
    if (count<proceduralRaceMinimumCoursePoints || count>proceduralRaceMaximumCoursePoints) return false;
    for (std::size_t i=0;i<count;++i) {
        const double limit=extent-width-25;
        if (std::abs(points[i].x)>limit || std::abs(points[i].y)>limit) return false;
        const auto tangent=points[(i+1)%count]-points[(i+count-1)%count]; const double length=glm::length(tangent);
        const double edgeLength=glm::length(points[(i+1)%count]-points[i]);
        if (length<.001 || edgeLength<.001 || edgeLength>25) return false;
    }
    for (std::size_t i=0;i<count;++i) {
        const auto next=(i+1)%count; const std::array<Point,4> quad{route.right[i],route.right[next],route.left[next],route.left[i]};
        for (std::size_t corner=0;corner<4;++corner)
            if (cross(quad[(corner+1)%4]-quad[corner],quad[(corner+2)%4]-quad[(corner+1)%4])<=1e-8) return false;
        for (std::size_t j=i+2;j<count;++j) {
            if (i==0 && j+1==count) continue;
            const auto a=points[i],b=points[next],c=points[j],d=points[(j+1)%count];
            if (intersects(a,b,c,d)) return false;
            const double separation=std::min(route.arc[j]-route.arc[next],route.arc.back()-(route.arc[j+1]-route.arc[i]));
            if (separation<=3*width) continue;
            const double margin=width+.1;
            if (std::max(a.x,b.x)+margin<std::min(c.x,d.x) || std::max(c.x,d.x)+margin<std::min(a.x,b.x) ||
                std::max(a.y,b.y)+margin<std::min(c.y,d.y) || std::max(c.y,d.y)+margin<std::min(a.y,b.y)) continue;
            if (std::min({distanceSquared(a,c,d),distanceSquared(b,c,d),distanceSquared(c,a,b),distanceSquared(d,a,b)})<margin*margin) return false;
        }
    }
    return true;
}
struct CarStart { Point position,forward; };
bool overlaps(const CarStart& a,const CarStart& b,const VehicleConfig& car) {
    const Point rightA{-a.forward.y,a.forward.x},rightB{-b.forward.y,b.forward.x};
    for (const auto axis:{a.forward,rightA,b.forward,rightB}) {
        const auto radius=[&](const CarStart& start,Point right) { return std::abs(glm::dot(start.forward,axis))*car.dimensions.z*.5+std::abs(glm::dot(right,axis))*car.dimensions.x*.5; };
        if (std::abs(glm::dot(b.position-a.position,axis))>radius(a,rightA)+radius(b,rightB)+.05) return false;
    }
    return true;
}
RaceGate gate(const Route& route,double distance,double width) {
    const auto center=route.at(distance),forward=route.direction(distance); const Point side{forward.y*width*.5,-forward.x*width*.5};
    return {published(center-side),published(center+side)};
}
bool crosses(const Route& route,double distance,const RaceGate& gate) {
    const Point a(gate.a),edge=Point(gate.b)-a;
    return cross(edge,route.at(distance-1)-a)<0 && cross(edge,route.at(distance+1)-a)>0;
}
bool startingGrid(const TerrainGrid& terrain,const Route& route,const ProceduralRaceOptions& options,double width,
                  std::size_t& finishIndex,std::vector<RaceStart>& starts) {
    const double spacing=options.vehicle.dimensions.z+2,gridLength=spacing*(options.playerCount+1);
    if (route.arc.back()<gridLength+120) return false;
    for (std::size_t candidate=0;candidate<route.points.size();candidate+=4) {
        const double finish=route.arc[candidate]; const auto origin=route.points[candidate],forward=route.direction(finish);
        std::vector<CarStart> cars; std::vector<RaceStart> proposed; bool valid=true;
        for (std::size_t i=0;i<options.playerCount && valid;++i) {
            const double distance=finish-spacing*double(i+1); const auto position=quantized(route.at(distance));
            const auto direction=route.direction(distance,options.vehicle.dimensions.z*.5);
            const double yaw=std::round(std::atan2(direction.y,direction.x)*180/3.14159265358979323846*units)/units;
            const double angle=yaw*3.14159265358979323846/180;
            const CarStart car{position,{std::cos(angle),std::sin(angle)}}; const Point right{-car.forward.y,car.forward.x};
            if (glm::dot(position-origin,forward)>=-.1) { valid=false; break; }
            for (const auto& previous:cars) if (overlaps(previous,car,options.vehicle)) valid=false;
            for (double x:{-options.vehicle.dimensions.x*.5,0.,options.vehicle.dimensions.x*.5})
                for (double z:{-options.vehicle.dimensions.z*.5,0.,options.vehicle.dimensions.z*.5}) {
                    const auto sample=position+right*x+car.forward*z;
                    if (terrain.sample(sample).normalY<.8 || !route.contains(sample)) valid=false;
                }
            for (double x=-options.vehicle.dimensions.x*.5;x<=options.vehicle.dimensions.x*.5 && valid;x+=.25)
                for (double z=-options.vehicle.dimensions.z*.5;z<=options.vehicle.dimensions.z*.5;z+=.25)
                    if (!route.contains(position+right*x+car.forward*z)) { valid=false; break; }
            cars.push_back(car); proposed.push_back({published(position),float(yaw)});
        }
        if (!valid) continue;
        const auto finishGate=gate(route,finish,width);
        if (!crosses(route,finish,finishGate)) continue;
        finishIndex=candidate; starts=std::move(proposed); return true;
    }
    return false;
}
} // namespace

ContourRaceTrack generateContourRaceTrack(const std::vector<std::int32_t>& heights,const ProceduralRaceOptions& options) {
    validateVehicleConfig(options.vehicle);
    if (!options.playerCount || options.playerCount>raceMaximumPlayers)
        throw std::invalid_argument("Contour racing requires between one and eight players");
    const double width=std::max(10.,std::ceil(double(options.vehicle.dimensions.x)*units)/units+4);
    if (width>20) throw std::invalid_argument("The selected car requires a contour road wider than twenty meters");
    const double corridorWidth=width+2*raceRoadShoulderMeters;
    const TerrainGrid terrain(heights); const auto segments=contourSegments(terrain); Random random(options.seed);
    for (int attempt=0;attempt<512;++attempt) {
        const auto controls=chooseControls(segments,terrain,random,corridorWidth); if (controls.empty()) continue;
        for (const double tension:{1./6,1./12,1./24,1./48}) {
            auto points=bezierLoop(controls,tension); const Route route(points,width);
            const Route corridor(points,corridorWidth);
            if (!usableRoad(corridor,corridorWidth)) continue;
            std::size_t finish=0; std::vector<RaceStart> starts;
            if (!startingGrid(terrain,route,options,width,finish,starts)) continue;
            std::rotate(points.begin(),points.begin()+std::ptrdiff_t(finish),points.end()); const Route rotated(points,width);
            ContourRaceTrack result; result.starts=std::move(starts); result.startFinish=gate(rotated,0,width);
            const double gridLength=(options.vehicle.dimensions.z+2)*double(options.playerCount+1),available=rotated.arc.back()-gridLength;
            const auto count=std::clamp(std::size_t(std::ceil(available/100)),std::size_t(3),proceduralRaceMaximumCheckpoints);
            bool valid=true;
            for (std::size_t i=1;i<=count;++i) {
                const double distance=available*double(i)/double(count+1); const auto checkpoint=gate(rotated,distance,width);
                if (!crosses(rotated,distance,checkpoint)) { valid=false; break; }
                result.checkpoints.push_back(checkpoint);
            }
            if (!valid) continue;
            for (const auto point:controls) result.controls.push_back(encode(point));
            for (const auto point:points) result.points.push_back(encode(point));
            return result;
        }
    }
    throw std::runtime_error("Could not fit a simple contour circuit and supported starting grid for this seed and car");
}
} // namespace viewer::procedural_race_detail
