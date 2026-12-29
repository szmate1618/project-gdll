#include "spray_can.hpp"
#include <cmath>

namespace viewer {
ItemModelConfig sprayCanModel(std::uint8_t color) {
    const auto paint = sprayColors.at(color).rgb;
    const glm::vec3 tin(.65f,.68f,.71f), ink(.065f,.076f,.09f), white(.95f,.95f,.91f);
    ItemModelConfig model;
    model.massKg=.11f;
    ItemModelPart shell;
    shell.name="can";
    shell.material="steel";
    shell.size={.066f,.2f,.066f};
    model.parts.push_back(shell);

    // One convex collision proxy. Revolve the profile about local Y, with
    // separate rolled rims, a painted label, a tapered shoulder and a valve.
    auto ring=[&](float y0,float r0,float y1,float r1,glm::vec3 tint) {
        constexpr int sides=20;
        for (int i=0;i<sides;++i) {
            const auto vertex=[&](int side,float y,float radius) {
                const float a=side*6.283185307f/sides;
                const glm::vec3 axis(std::sin(a),0,std::cos(a));
                return ItemModelVertex{axis*radius+glm::vec3(0,y,0),
                    glm::normalize(axis*(y1-y0)+glm::vec3(0,r0-r1,0)),tint};
            };
            auto a=vertex(i,y0,r0), b=vertex(i+1,y0,r0), c=vertex(i+1,y1,r1), d=vertex(i,y1,r1);
            if (r0>0) model.mesh.insert(model.mesh.end(),{a,b,c});
            if (r1>0) model.mesh.insert(model.mesh.end(),{a,c,d});
        }
    };
    ring(-.1f,0,-.1f,.033f,tin);
    ring(-.1f,.033f,-.096f,.032f,tin);
    ring(-.096f,.032f,-.072f,.032f,paint);
    ring(-.072f,.032f,.018f,.032f,ink);
    ring(.018f,.032f,.022f,.032f,white);
    ring(.022f,.032f,.058f,.032f,paint);
    ring(.058f,.032f,.062f,.033f,tin);
    ring(.062f,.033f,.078f,.016f,paint);
    ring(.078f,.016f,.081f,.015f,tin);
    ring(.081f,.015f,.081f,.009f,ink);
    ring(.081f,.009f,.098f,.009f,white);
    ring(.098f,.009f,.099f,0,white);
    return model;
}
} // namespace viewer
