#include "vehicle_paint.hpp"
#include "vehicle_appearance.hpp"
#include "vehicle_config.hpp"
#include "vehicle_photo_finish.hpp"
#include "vehicle_wheel_detail.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <glm/gtc/color_space.hpp>

namespace viewer {
namespace {
int imageIndex(const Model& model, const Material& m) {
    return m.baseColorTexture < 0 ? -1 : model.textures.at(m.baseColorTexture).image;
}

// Weight the samples by projected panel area. Counting atlas pixels would
// favor unused background and counting vertices would favor detailed wheels.
struct Panels {
    float area = 0;
    std::array<std::array<float,256>,3> channels{};
    void add(const std::uint8_t* rgb, float weight) {
        area += weight;
        for (int c=0; c<3; ++c) channels[c][rgb[c]] += weight;
    }
    glm::vec3 median() const {
        glm::vec3 color(0);
        for (int c=0; c<3; ++c) {
            float left = .5f * area;
            for (int k=0; k<256; ++k)
                if ((left -= channels[c][k]) <= 0) { color[c] = k; break; }
        }
        return color;
    }
};

Panels measurePanels(const Model& model, const VehicleConfig& car, const VehicleAppearance& fit,
                     int& material) {
    std::vector<Panels> samples(model.materials.size());
    for (const auto& draw : model.draws) {
        const auto& mesh = model.primitives.at(draw.primitive);
        if (mesh.material<0 || isVehicleWheelDraw(draw)) continue;
        const auto& m = model.materials.at(mesh.material);
        if (m.alphaMode!="OPAQUE") continue;
        const int image = imageIndex(model,m);
        auto& sample = samples[mesh.material];
        for (std::size_t i=0; i+2<mesh.indices.size(); i+=3) {
            const auto& a = mesh.vertices.at(mesh.indices[i]);
            const auto& b = mesh.vertices.at(mesh.indices[i+1]);
            const auto& c = mesh.vertices.at(mesh.indices[i+2]);
            const auto p = (a.position+b.position+c.position)/3.f;
            const auto n = glm::abs(glm::cross(b.position-a.position,c.position-a.position));
            const float size = glm::length(n);
            if (size<1.e-6f || (car.cabin && p.z>fit.windows.w)) continue;
            const bool top = n.y>.90f*size && p.y>fit.windows.x-.18f && std::abs(p.x)<.39f*car.dimensions.x;
            const bool door = n.x>.82f*size && std::abs(p.x)>.33f*car.dimensions.x &&
                std::abs(p.z)<.78f && p.y>-.22f && p.y<fit.windows.x;
            if (!top && !door) continue;
            const float weight = top ? n.y : .25f*n.x;
            if (image<0) { sample.area += weight; continue; }
            const auto& atlas = model.images.at(image);
            const auto uv = (a.uv+b.uv+c.uv)/3.f;
            const auto& texture = model.textures.at(m.baseColorTexture);
            const auto texel = [](float t,int size,int wrap) {
                constexpr int clampToEdge = 33071;
                const float f = wrap==clampToEdge ? glm::clamp(t,0.f,1.f) : glm::fract(t);
                return std::min(int(f*size),size-1);
            };
            const int x = texel(uv.x,atlas.width,texture.wrapS);
            const int y = texel(uv.y,atlas.height,texture.wrapT);
            sample.add(&atlas.rgba.at(4*(std::size_t(y)*atlas.width+x)),weight);
        }
    }
    const auto best = std::max_element(samples.begin(),samples.end(),
        [](const Panels& a,const Panels& b){ return a.area < b.area; });
    material = static_cast<int>(best-samples.begin());
    return *best;
}

float coverage(glm::vec3 rgb, glm::vec3 paint, bool photo) {
    // Match color differences in the graded sRGB atlas. A common shift of
    // all channels is baked lighting, not a change of paint hue.
    const auto d = rgb-paint;
    const float error = std::max(std::abs(d.r-d.g),std::abs(d.b-d.g));
    const auto luma = [](glm::vec3 c) { return .26f*c.r + .62f*c.g + .12f*c.b; };
    const float value = luma(rgb), base = luma(paint);
    if (photo) {
        const float neutral = 1.f-glm::smoothstep(27.f,45.f,error);
        return neutral*glm::smoothstep(12.f,29.f,value)*(1.f-glm::smoothstep(base+36.f,base+74.f,value));
    }
    const float similarity = 1.f-glm::smoothstep(13.f,29.f,error);
    const float trim = glm::smoothstep(.35f*base,.62f*base,value);
    const float highlight = 1.f-glm::smoothstep(base+44.f,base+85.f,value);
    const float glass = glm::smoothstep(13.f,21.f,rgb.g-rgb.r)*glm::smoothstep(12.f,20.f,rgb.b-rgb.g);
    return similarity * trim * highlight * (1.f-glass);
}

struct Region {
    float x0,y0,x1,y1; // Rectangle or trapezoid, with optional bottom edge.
    float left=-1, right=-1;
};
struct Atlas {
    std::string_view type;
    bool photo; // Broad exposure range, with some glass the same color as paint.
    std::initializer_list<Region> details;
    std::initializer_list<WheelFace> wheels;
};
// Glass, grilles, lamps, plates and wheel faces can have the same colors as
// the body. These exclusions follow the selected UV layouts on a 256x256 grid.
// They don't define the paint color or require a separate mask asset.
const Atlas layouts[]{
    {"volkswagen_golf_mk1_1983",false,{
        {94,17,192,66},{94,64,256,144},{1,104,17,116},{32,105,66,117},{80,104,96,116},
        {170,163,181,173},{170,226,181,233}
    },{{194,240,16,16}}},
    {"toyota_corolla_1999",false,{
        {38,99,85,113},{126,86,154,103},{225,86,252,103},{162,65,215,79}
    },{{205,185,22,22},{39,185,22,22}}},
    {"volkswagen_golf_v_2006",true,{
        {0,0,120,21},{0,43,23,63},{94,43,119,63},{12,63,109,88,22,96},
        {130,0,248,35},{132,27,165,48,133,141},{208,27,244,48,235,244},
        {146,69,229,97,162,214},{34,222,172,253,45,129}
    },{{205,180,24,24},{33,180,24,24}}},
    {"mercedes_benz_s_500_1995",true,{
        {128,10,174,31},{6,49,66,81,6,33},{79,56,131,82},{131,38,195,82},
        {194,48,248,83},{33,110,215,161,67,182},{65,227,178,256,86,139}
    },{{63,192,19,19},{222,201,19,19}}},
    {"volvo_v70",true,{
        {83,0,138,39},{15,57,79,81},{82,56,184,81},{0,128,136,172,0,136},
        {135,101,239,174,135,214},{13,226,176,256,14,135}
    },{{210,192,20,20},{55,192,20,20}}},
    {"suzuki_grand_vitara_2000",true,{
        {0,0,93,65},{97,35,135,63},{139,30,176,56},{191,22,242,39},
        {122,94,176,130,135,176},{176,80,240,126,176,222},{13,213,181,244,17,139}
    },{{50,160,29,29},{216,160,29,29}}},
    {"ford_focus_2005",false,{
        {28,169,35,172},{41,163,60,168},{42,168,46,171},{55,168,59,171},
        {24,173,39,177},{43,172,57,177},{33,197,59,201,40,58}
    },{{27,190,3.4f,3.4f},{54,190,3.6f,3.4f}}},
    {"opel_astra_2008",false,{
        {246,35,255,68},{110,229,131,244},{139,226,150,245},{242,169,247,211},
        {98,226,108,253},{194,240,212,253},{229,242,251,253},{18,240,33,253},
        {163,240,174,251},{138,237,151,250},{236,216,248,224}
    },{{12,198,14,14},{37,198,14,14}}},
    {"skoda_octavia_2001",false,{
        {0,0,11,65},{11,18,81,28},{14,4,43,10},{26,227,56,236},{6,222,19,234},
        {60,222,74,234}
    },{{155,229,16,16},{125,223,16,16}}},
    {"japanese_kei_truck_1990s",false,{
        {0,0,128,34},{3,44,33,58},{95,44,123,58},{14,80,114,120,30,101},
        {44,153,79,172},{8,166,32,176},{92,166,116,176},{42,230,86,248}
    },{{229,147,12,18},{156,147,12,18}}},
    {"ural_4320",false,{
        {100,48,256,113},{164,112,256,138},{191,176,256,205},{70,162,128,179},
        {20,98,43,128},{60,105,85,137}
    },{{230,230,27,27}}},
};

void protectDetails(ImageData& atlas, const Atlas& layout) {
    const float sx = atlas.width/256.f, sy = atlas.height/256.f;
    const auto clear = [&](int row,float x0,float x1){
        const int start = std::max(0,int(std::round(x0*sx)));
        const int end = std::min(atlas.width,int(std::round(x1*sx)));
        for (int x=start; x<end; ++x) atlas.rgba[4*(row*atlas.width+x)+3] = 0;
    };
    for (const auto& r : layout.details) {
        for (int y=int(r.y0*sy); y<r.y1*sy; ++y) {
            const float f = r.left<0 ? 0.f : (y/sy-r.y0)/(r.y1-r.y0);
            clear(y,glm::mix(r.x0,r.left,f),glm::mix(r.x1,r.right,f));
        }
    }
    for (const auto& w : layout.wheels) {
        for (int y=0; y<atlas.height; ++y) {
            const float dy = ((y+.5f)/sy-w.y)/w.ry;
            if (std::abs(dy)>=1) continue;
            const float dx = w.rx*std::sqrt(1-dy*dy);
            clear(y,w.x-dx,w.x+dx);
        }
    }
}

bool prepareAtlas(ImageData& atlas, glm::vec3 paint, std::string_view id) {
    const auto it = std::find_if(std::begin(layouts),std::end(layouts),[&](const Atlas& a){return a.type==id;});
    const bool photo = it!=std::end(layouts) && it->photo;
    const bool swift = id=="suzuki_swift_2024";
    for (std::size_t i=0; i<atlas.rgba.size(); i+=4) {
        auto* pixel = atlas.rgba.data()+i;
        const glm::vec3 rgb(pixel[0],pixel[1],pixel[2]);
        // The Swift lamp artwork is composited on an exactly uniform fill.
        const float amount = swift ? float(rgb==paint) : coverage(rgb,paint,photo);
        pixel[3] = static_cast<std::uint8_t>(amount*255.f+.5f);
    }
    if (it==std::end(layouts)) return false;
    protectDetails(atlas,*it);
    return paintVehiclePhoto(atlas,id,paint,it->wheels);
}

// Downsample coverage separately from RGB so a blurred window frame or a
// highlight cannot be reclassified as paint when the detail level changes.
void copyFinish(const ImageData& source, ImageData& dest, bool paintedPhoto) {
    const int dx = source.width/dest.width, dy = source.height/dest.height;
    if (paintedPhoto && dx==1 && dy==1) {
        dest.rgba = source.rgba;
        return;
    }
    for (int y=0; y<dest.height; ++y) for (int x=0; x<dest.width; ++x) {
        const int start = paintedPhoto ? 0 : 3;
        for (int c=start; c<4; ++c) {
            int sum = 0;
            for (int v=0; v<dy; ++v) for (int u=0; u<dx; ++u)
                sum += source.rgba[4*((y*dy+v)*source.width+x*dx+u)+c];
            dest.rgba[4*(y*dest.width+x)+c] = (sum + dx*dy/2)/(dx*dy);
        }
    }
}
} // namespace

float prepareVehiclePaint(std::vector<Model>& levels, const VehicleConfig& config) {
    const auto* fit = vehicleAppearance(config.id);
    if (!fit || levels.empty() || levels.front().materials.empty()) return 0;
    auto& near = levels.front();
    int slot;
    const auto panels = measurePanels(near,config,*fit,slot);
    if (panels.area<.2f) return 0;
    const auto& surface = near.materials[slot];
    const int image = imageIndex(near,surface);
    // Every prepared LoD uses the same material table and base-color atlas.
    // Leave custom or shared transparency maps intact if that contract fails.
    for (const auto& level : levels) {
        if (level.materials.size()!=near.materials.size()) return 0;
        const auto& m = level.materials[slot];
        if (m.alphaMode!="OPAQUE" || imageIndex(level,m)!=image || m.baseColor!=surface.baseColor) return 0;
        if (image<0) continue;
        const auto& a = near.images.at(image);
        const auto& b = level.images.at(image);
        if (b.width<=0 || b.height<=0 || a.width%b.width || a.height%b.height) return 0;
        for (const auto& other : level.materials)
            if (other.alphaMode!="OPAQUE" && imageIndex(level,other)==image) return 0;
    }
    glm::vec3 reference(surface.baseColor);
    bool paintedPhoto = false;
    if (image>=0) {
        const auto paint = panels.median();
        reference *= glm::convertSRGBToLinear(paint/255.f);
        paintedPhoto = prepareAtlas(near.images[image],paint,config.id);
    }
    for (auto& level : levels) {
        for (auto& m : level.materials)
            if (m.alphaMode=="OPAQUE") m.baseColor.a = &m==&level.materials[slot] ? 1.f : 0.f;
        if (image>=0 && &level!=&near) copyFinish(near.images[image],level.images[image],paintedPhoto);
        // The Swift's rims share the paint material and sample plain body
        // texels. Their baked alloy vertex multipliers identify them at all LoDs.
        if (config.id=="suzuki_swift_2024")
            for (auto& mesh : level.primitives) if (mesh.material==slot)
                for (auto& v : mesh.vertices) if (v.color.r<.99f) v.color.a = 0;
    }
    return glm::dot(reference,glm::vec3(.2126f,.7152f,.0722f));
}

glm::vec3 vehiclePaintTint(std::size_t car, std::string_view type, float luminance) {
    // Choose once by stable vehicle index. No dependence on visibility,
    // rendering order, mutable world position or a client's random state.
    constexpr glm::vec3 colors[]{
        {96,97,103}, {79,108,140}, {184,177,154}, {90,121,103},
        {148,76,68}, {176,134,85}, {103,126,134}, {111,73,83}
    };
    if (luminance<=0 || car%5==0) return glm::vec3(0);
    const std::uint32_t key = static_cast<std::uint32_t>(car)*2654435769u;
    auto color = colors[key>>29];
    if (type=="ural_4320") {
        constexpr glm::vec3 military[]{{91,99,81},{113,101,78},{76,87,83},{95,91,78}};
        color = military[key>>30];
    }
    // Same shadow floor as vehicleFinish in basic.frag.
    return glm::convertSRGBToLinear(color/255.f)/(luminance+.018f);
}

std::uint8_t vehicleWeathering(std::size_t car, std::string_view type) {
    // Sample different bits from the paint selector. Cars of the same colour
    // can have different histories, including those with the original finish.
    const std::uint32_t key = (static_cast<std::uint32_t>(car) + 1u) * 2654435769u;
    const unsigned pattern = 1u + (key >> 8) % 7u;
    unsigned age = (key >> 18) & 7u;
    if (type == "lada_2107" || type == "volkswagen_golf_mk1_1983" ||
        type.rfind("fiat_126p_", 0) == 0 || type == "ural_4320")
        age = std::min(age + 1u, 7u);
    else if (type == "suzuki_swift_2024" || type == "volkswagen_passat_b8" ||
             type == "mercedes_benz_s_500_1995")
        age = age * 5u / 7u;
    return static_cast<std::uint8_t>((pattern << 3) | age);
}
} // namespace viewer
