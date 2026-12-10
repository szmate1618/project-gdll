#include "menu_rain.hpp"

#include <RmlUi/Core.h>
#include <algorithm>
#include <cmath>
#include <random>

namespace multiplayer {
namespace {
// Two depths of fine rain, independent of simulation, world assets and weather.
// Reuse each strip twice with a wrapping translation. Only resizing rebuilds it.
class MenuRain final : public Rml::Element {
public:
    using Rml::Element::Element;

private:
    Rml::Vector2f size_;
    Rml::Geometry far_, near_;

    Rml::Geometry strip(int count, float length, float thickness, int opacity) {
        Rml::Mesh mesh;
        std::minstd_rand random(count);
        std::uniform_real_distribution<float> unit(0.f, 1.f);
        const float scale = std::min(size_.x / 960, size_.y / 600);
        for (int i = 0; i < count; ++i) {
            const Rml::Vector2f tip(unit(random) * size_.x, unit(random) * size_.y);
            const float extent = length * scale * (.5f + unit(random));
            const Rml::Vector2f tail = tip + Rml::Vector2f(.11f * extent, -extent);
            const Rml::Vector2f width(std::max(.75f, thickness * scale), 0);
            const auto color = Rml::Colourb(193, 214, 231, Rml::byte(opacity * unit(random))).ToPremultiplied();
            const int first = static_cast<int>(mesh.vertices.size());
            mesh.vertices.push_back({tail, {0, 0, 0, 0}, {}});
            mesh.vertices.push_back({tail + width, {0, 0, 0, 0}, {}});
            mesh.vertices.push_back({tip + width, color, {}});
            mesh.vertices.push_back({tip, color, {}});
            for (int index : {0, 1, 2, 0, 2, 3}) mesh.indices.push_back(first + index);
        }
        return GetRenderManager()->MakeGeometry(std::move(mesh));
    }
    void OnRender() override {
        const auto size = GetBox().GetSize(Rml::BoxArea::Content);
        if (size.x <= 0 || size.y <= 0) return;
        if (size != size_) {
            size_ = size;
            far_ = strip(480, 9, .65f, 50);
            near_ = strip(170, 18, 1.f, 70);
        }
        const auto origin = GetAbsoluteOffset(Rml::BoxArea::Content);
        const double seconds = Rml::GetSystemInterface()->GetElapsedTime();
        const auto fall = [&](Rml::Geometry& rain, double period) {
            const float y = size.y * float(std::fmod(seconds, period) / period);
            rain.Render(origin + Rml::Vector2f(0, y));
            rain.Render(origin + Rml::Vector2f(0, y - size.y));
        };
        fall(far_, 1.48);
        fall(near_, .81);
    }
};
} // namespace

void registerMenuRain() {
    static Rml::ElementInstancerGeneric<MenuRain> instancer;
    Rml::Factory::RegisterElementInstancer("menu-rain", &instancer);
}
} // namespace multiplayer
