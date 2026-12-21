#pragma once

#include "visibility.hpp"

namespace viewer {

// Accumulated clip-plane motion relative to a local origin. One history per
// camera or light. A rule is valid only for its original box or a subset.
class FrustumMotion {
public:
    // Values 0..5 denote the only plane that can still clip the box.
    enum Check : std::uint8_t { All = 6, Inside, Outside };
    struct Rule {
        double limit = 0;
        std::uint32_t epoch = 0;
        std::uint8_t check = All;
        bool includeFar = false;
    };
    // Returns false after a camera cut. The history is current either way.
    bool advance(const Frustum&, glm::vec3 eye);
    bool expired(const Rule& rule) const {
        return rule.epoch != epoch_ || rule.limit <= travel(rule);
    }
    void classify(const VisibilityBounds&, Rule&) const;
    Frustum::Relation testPlane(const VisibilityBounds&, std::uint8_t plane) const;

private:
    glm::vec3 anchor_{0};
    std::array<glm::vec4, 6> planes_{};
    double travel_ = 0, fullTravel_ = 0;
    double travel(const Rule& rule) const { return rule.includeFar ? fullTravel_ : travel_; }
    std::uint32_t epoch_ = 0;
    float farRadius_ = 0;
};

// Reuse decisions on a VisibilityIndex, in the same order as query().
// A refit or a different index discards the associated branch history.
class FrustumCache {
public:
    VisibilityStats query(const VisibilityIndex&, const glm::mat4& projectionView, glm::vec3 eye,
                          std::vector<std::size_t>& visible, const HorizontalVisibilityRange* range = nullptr);

private:
    friend class TreeFrustumCache;
    struct Branch {
        FrustumMotion::Rule plane;
        double rangeLimit = 0;
        Frustum::Relation radial = Frustum::Relation::Intersecting;
    };
    struct State {
        std::uint64_t revision = 0;
        std::vector<Branch> branches;
        std::vector<std::size_t> ids;
    };
    FrustumMotion motion_;
    HorizontalVisibilityRange range_{};
    double rangeTravel_ = 0;
    std::vector<State> states_;
    // A forest has several disjoint indexes and a stable local-to-global
    // mapping for each. Advance the shared camera only once per query.
    bool begin(const Frustum&, glm::vec3 eye, const HorizontalVisibilityRange*, std::size_t count);
    void append(std::size_t slot, const VisibilityIndex&, const std::vector<std::size_t>* mapping,
                const Frustum&, const HorizontalVisibilityRange*, std::vector<std::size_t>&, VisibilityStats&);
    void classifyRange(const VisibilityBounds&, Branch&) const;
    void visit(const VisibilityIndex&, State&, std::size_t node, const std::vector<std::size_t>* mapping,
               const Frustum&, const HorizontalVisibilityRange*, std::vector<std::size_t>&, VisibilityStats&);
};

} // namespace viewer
