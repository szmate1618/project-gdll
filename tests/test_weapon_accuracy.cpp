#include "weapon_accuracy.hpp"
#include "weapon_aim.hpp"
#include "player_health.hpp"
#include "fps_controller.hpp"
#include "weapons.hpp"

#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
void movement(const std::filesystem::path& directory) {
    const viewer::FPSConfig config;
    const std::array<float, 4> baselines{.55f, .88f, .66f, 1.1f};
    for (std::size_t slot = 0; slot < 4; ++slot) {
        const auto weapon = viewer::loadWeaponConfig(directory / (std::string(viewer::weaponIds[slot]) + ".gameplay.toml"), viewer::weaponIds[slot]);
        struct Sample { float speed, posture, factor; };
        for (const auto sample : {Sample{0, 0, 1}, {0, 1, .85f}, {0, 2, .75f},
                                  {.75f, 1, .925f}, {1.5f, 1, 1}, {.375f, 2, .875f}, {.75f, 2, 1},
                                  {1.5f, 0, 1.5f}, {3, 0, 2}, {4.5f, 0, 3}, {6, 0, 4},
                                  {0, .5f, .925f}, {3, .5f, 1.5f}, {.375f, 1.5f, .88125f}}) {
            const float sigma = viewer::hipFireInaccuracy(weapon, sample.speed, sample.posture, config, false);
            require(std::abs(sigma - sample.factor * baselines[slot]) < .00001f,
                    "Hip-fire profiles must interpolate over actual speed and continuous stance");
            require(viewer::hipFireInaccuracy(weapon, sample.speed, sample.posture, config, true) == 0,
                    "Scoped sniper aiming must retain its separate sway without random hip-fire spread");
        }
    }
}
void aimed(const std::filesystem::path& directory) {
    using namespace viewer;
    const FPSConfig movement;
    constexpr float targets[] = {.18f,.14f,.16f};
    for (std::size_t slot=0;slot<3;slot++) {
        const auto w = loadWeaponConfig(directory / (std::string(weaponIds[slot]) + ".gameplay.toml"),weaponIds[slot]);
        WeaponAim aim;
        const auto sight = [&](float posture=0, float speed=0) {
            return aim.sight(w,speed,posture,movement,{},nullptr,false);
        };
        aim.update(.1f,slot,true,false,0);
        const auto lifting = sight();
        require(lifting.pose.raise>0 && lifting.pose.raise<1 && lifting.spread<w.hipFireInaccuracyDegrees.x,
                "Aiming must tighten gradually during the raise");
        aim.update(.04f,slot,false,false,0);
        require(sight().pose.raise>0 && sight().pose.raise<lifting.pose.raise, "Release must reverse a partial raise");
        aim.update(.5f,slot,true,false,0);
        const auto settled = sight();
        require(settled.pose.raise==1 && settled.spread<lifting.spread && settled.spread>0 &&
                sight(0,1.8f).spread>settled.spread && sight(2).spread<sight(1).spread,
                "Aiming, movement and bracing must change residual spread");
        PlayerHealth injured;
        injured.addInjury({InjuryBodyPart::LeftForearm,InjuryType::Bruise,.1f,.1f,.8f});
        auto hurt = aim.sight(w,0,0,movement,{},&injured,false);
        auto tired = aim.sight(w,0,0,movement,PlayerExertion{0.f},nullptr,false);
        require(hurt.spread>settled.spread && hurt.pose.slope!=settled.pose.slope &&
                tired.spread>settled.spread && glm::length(tired.pose.slope)>4*glm::length(settled.pose.slope),
                "Injuries and exhaustion must affect visible stability");
        for (float pitch : {0.f,75.f,89.f,-89.f}) {
            Camera camera;
            camera.setOrientation(145,pitch); camera.setRollDegrees(8);
            const auto view = camera.view();
            const auto ray = inaccurateShotDirection(camera.direction(),tired.shotOffset(camera,{}));
            const auto clip = camera.projection(1.7f) * view * glm::vec4(ray,0);
            const auto center = glm::vec2(clip.x*1.7f,clip.y) / clip.w;
            require(glm::distance(center,tired.pose.slope*camera.projection(1.7f)[1][1]) < 2e-6f &&
                    camera.view()==view, "The shot center must track the visible reticle without rotating the camera");
        }
        aim.update(1,slot,false,false,6);
        require(sight().pose.raise==-1 && sight().pose.slope==glm::vec2(0), "Sprint must lower the firearm and center hip fire");
        aim.update(.8f,slot,true,false,0);
        const auto postSprint = sight();
        WeaponAim rested;
        rested.update(2.44f,slot,true,false,0);
        require(glm::length(postSprint.pose.slope)>glm::length(rested.sight(w,0,0,movement,{},nullptr,false).pose.slope),
                "Stopping a sprint should leave brief breathing motion");
        // Measure the joint error over many breathing cycles. Adding sway on top
        // of a full random distribution must fail this test.
        aim.update(15,slot,true,false,0);
        for (float stance : {0.f,1.f,2.f}) {
            double sum=0;
            for (int i=0;i<6000;i++) {
                aim.update(1.f/60,slot,true,false,0);
                const auto sample=sight(stance);
                const auto angle=glm::degrees(glm::atan(sample.pose.slope));
                sum += .5*glm::dot(angle,angle) + sample.spread*sample.spread;
            }
            const auto expected=targets[slot]*(stance==0 ? 1.f : stance==1 ? .7f : .4f);
            require(std::abs(std::sqrt(sum/6000)-expected)<.001f, "Visible sway and random spread must share the total error");
        }
        aim.update(.5f,slot,true,true,0);
        require(sight().pose.raise==-1, "Reload must override aiming");
        aim.update(.01f,3,true,false,0);
        require(aim.sight(w,0,0,movement,{},nullptr,true).spread==0 && sight().pose.raise==0,
                "Switching to the sniper must remove ordinary firearm movement");
    }
}
void normalDistribution() {
    viewer::ShotInaccuracy random(7521), repeated(7521);
    require(random.sample(0) == glm::vec2(0), "An exact stance must not have random error");
    require(random.sample(1) == repeated.sample(1), "Zero inaccuracy must not advance the random stream");
    constexpr int count = 100000;
    double sumX = 0, sumY = 0, squaresX = 0, squaresY = 0, fourthX = 0, covariance = 0;
    int outside95 = 0;
    for (int i = 0; i < count; ++i) {
        const auto sample = random.sample(1);
        sumX += sample.x; sumY += sample.y;
        squaresX += sample.x * sample.x; squaresY += sample.y * sample.y;
        fourthX += std::pow(sample.x, 4); covariance += sample.x * sample.y;
        outside95 += glm::dot(sample, sample) > 5.99146455f;
    }
    require(std::abs(sumX / count) < .015 && std::abs(sumY / count) < .015 &&
            std::abs(squaresX / count - 1) < .02 && std::abs(squaresY / count - 1) < .02 &&
            std::abs(covariance / count) < .02 && fourthX / count > 2.8 && fourthX / count < 3.2,
            "Shot offsets must have independent, centered normal components with the configured variance");
    require(outside95 > 4500 && outside95 < 5500,
            "The crosshair's 95 percent radius must match the normal spread, including its tails");
    viewer::ShotInaccuracy small(61), large(61);
    for (int i = 0; i < 10; ++i)
        require(glm::distance(large.sample(2), small.sample(.5f) * 4.f) < .00001f,
                "Standard deviation must scale the same normal samples linearly");
}
void raysAndCrosshair() {
    for (const auto forward : {glm::vec3(0, 0, -1), glm::vec3(0, 1, 0), glm::vec3(1, 0, 0)}) {
        for (const auto offset : {glm::vec2(0), glm::vec2(5, 0), glm::vec2(0, 5)}) {
            const auto ray = viewer::inaccurateShotDirection(forward, offset);
            require(std::abs(glm::length(ray) - 1) < .00001f, "Inaccurate rays must remain normalized, including vertical aim");
            if (offset == glm::vec2(0)) require(glm::distance(ray, forward) < .00001f, "Zero spread must retain the original aim exactly");
            else {
                const float angle = glm::degrees(std::acos(glm::clamp(glm::dot(ray, forward), -1.f, 1.f)));
                require(std::abs(angle - 5) < .0001f, "Normal samples must represent angular degrees rather than world-space distances");
            }
        }
    }
    require(viewer::inaccuracyCrosshairRadius(0, 1.7320508f) == 0, "Exact aim must have no crosshair expansion");
    const float radius = viewer::inaccuracyCrosshairRadius(1, 1.7320508f);
    require(radius > .073f && radius < .075f, "One-degree normal spread must project to the expected crosshair radius at 60-degree FOV");
    require(std::abs(viewer::inaccuracyCrosshairRadius(1, 3.4641016f) - 2 * radius) < .00001f,
            "Crosshair expansion must follow the camera projection");
}
} // namespace
int main(int argc, char** argv) {
    try {
        require(argc == 2, "Expected weapon configuration directory");
        movement(argv[1]); aimed(argv[1]); normalDistribution(); raysAndCrosshair();
        std::cout << "Movement accuracy profiles, normal shot offsets and projected crosshair radius passed\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
