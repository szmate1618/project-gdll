#include "protocol.hpp"
#include "player_fall.hpp"
#include "campaign_checkpoint.hpp"
#include "race_level.hpp"
#include "interaction_camera.hpp"
#include "weapons.hpp"
#include "zombie_skeleton.hpp"
#include "wound_codec.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <type_traits>
#include <glm/gtc/matrix_transform.hpp>

namespace multiplayer {
namespace {
// Explicit little-endian fields: never transmit native structs or GLM padding.
struct Wire {
    std::vector<std::uint8_t> bytes;
    const std::uint8_t* input = nullptr;
    std::size_t size = 0, offset = 0;
    bool reading = false;
    std::size_t capacity = maxMessageBytes;
    void requireWriteSpace(std::size_t count) const {
        if (count > capacity || bytes.size() > capacity - count)
            throw OutgoingMessageTooLarge("Multiplayer message exceeds the " +
                std::to_string(capacity / 1024) + " KiB limit");
    }
    template<class T> void integer(T& value) {
        static_assert(std::is_unsigned_v<T>);
        if (reading) {
            if (size - offset < sizeof(T)) throw std::runtime_error("Truncated multiplayer message");
            value = 0;
            for (std::size_t i = 0; i < sizeof(T); ++i) value |= T(input[offset++]) << (8 * i);
        } else {
            requireWriteSpace(sizeof(T));
            for (std::size_t i = 0; i < sizeof(T); ++i) bytes.push_back(static_cast<std::uint8_t>(value >> (8 * i)));
        }
    }
    void number(float& value) {
        std::uint32_t bits = 0;
        if (!reading) std::memcpy(&bits, &value, 4);
        integer(bits);
        if (reading) std::memcpy(&value, &bits, 4);
        if (!std::isfinite(value) || std::abs(value) > 1e8f) throw std::runtime_error("Invalid multiplayer number");
    }
    void animationWeight(float& value) {
        if (!reading && !(value >= 0 && value <= 1)) throw std::runtime_error("Invalid animation weight");
        std::uint8_t sample = reading ? 0 : static_cast<std::uint8_t>(std::lround(value * 255));
        integer(sample);
        if (reading) value = sample / 255.f;
    }
    void flag(bool& value) {
        std::uint8_t n = value;
        integer(n);
        if (n > 1) throw std::runtime_error("Invalid multiplayer flag");
        value = n != 0;
    }
    void number(double& value) {
        std::uint64_t bits = 0;
        if (!reading) std::memcpy(&bits, &value, 8);
        integer(bits);
        if (reading) std::memcpy(&value, &bits, 8);
        if (!std::isfinite(value) || std::abs(value) > 1e8) throw std::runtime_error("Invalid multiplayer number");
    }
    void text(std::string& value, std::size_t maximum) {
        if (!reading && value.size() > maximum) throw OutgoingMessageTooLarge("Multiplayer string too long");
        auto length = static_cast<std::uint16_t>(value.size());
        integer(length);
        if (length > maximum || (reading && length > size - offset)) throw std::runtime_error("Invalid multiplayer string");
        if (reading) { value.assign(reinterpret_cast<const char*>(input + offset), length); offset += length; }
        else {
            requireWriteSpace(value.size());
            bytes.insert(bytes.end(), value.begin(), value.end());
        }
    }
    void vector(glm::vec3& p) { number(p.x); number(p.y); number(p.z); }
    void matrix(glm::mat4& m) { for (int c = 0; c < 4; ++c) for (int r = 0; r < 4; ++r) number(m[c][r]); }
    // Physical body boxes have rigid orientation and positive dimensions.
    // TRS needs ten floats instead of sixteen and keeps eight fists players
    // inside the existing full-fleet essential snapshot budget.
    void bodyPart(glm::mat4& m) {
        glm::vec3 center{0}, size{1}; glm::quat rotation{1,0,0,0};
        if (!reading) {
            center=glm::vec3(m[3]);
            size={glm::length(glm::vec3(m[0])),glm::length(glm::vec3(m[1])),glm::length(glm::vec3(m[2]))};
            rotation=glm::normalize(glm::quat_cast(glm::mat3{glm::vec3(m[0])/size.x,glm::vec3(m[1])/size.y,glm::vec3(m[2])/size.z}));
        }
        vector(center); vector(size);
        number(rotation.w); number(rotation.x); number(rotation.y); number(rotation.z);
        if (glm::any(glm::lessThan(size,glm::vec3(.02f))) || glm::any(glm::greaterThan(size,glm::vec3(3))) ||
            std::abs(glm::length(rotation)-1)>.001f) throw std::runtime_error("Invalid physical body box");
        if (reading) m=glm::translate(glm::mat4(1),center)*glm::mat4_cast(glm::normalize(rotation))*glm::scale(glm::mat4(1),size);
    }
    std::uint32_t recordCount(std::size_t length, std::size_t limit, const char* error) {
        if (!reading && length > limit) throw OutgoingMessageTooLarge(error);
        auto count = static_cast<std::uint32_t>(length);
        integer(count);
        if (count > limit) throw std::runtime_error(error);
        return count;
    }
    template<class T, class F> void list(std::vector<T>& values, std::size_t limit, F item) {
        const auto count = recordCount(values.size(), limit, "Too many multiplayer records");
        if (reading && count > size - offset) throw std::runtime_error("Truncated multiplayer list");
        if (reading) values.resize(count);
        for (auto& value : values) item(value);
    }
};
void liquidFill(Wire& w,std::optional<float>& fill) {
    bool present=fill.has_value(); w.flag(present);
    if (!present) { if (w.reading) fill.reset(); return; }
    float litres=fill.value_or(0); w.number(litres);
    if (litres<0 || litres>1000) throw std::runtime_error("Invalid liquid container fill");
    fill=litres;
}
void itemTags(Wire& w,std::vector<std::string>& tags) {
    w.list(tags,32,[&](std::string& tag) { w.text(tag,64); });
    viewer::validateItemTags(tags);
}
void itemTagState(Wire& w,std::optional<viewer::ItemTagState>& state) {
    bool present=state.has_value(); w.flag(present);
    if (!present) { if (w.reading) state.reset(); return; }
    if (w.reading) state.emplace();
    itemTags(w,state->tags);
    w.list(state->partTags,64,[&](std::vector<std::string>& tags) { itemTags(w,tags); });
}
void itemMesh(Wire& w,std::vector<viewer::ItemModelVertex>& mesh) {
    const auto count = w.recordCount(mesh.size(), 4095, "Invalid custom mesh size");
    if (count % 3) throw std::runtime_error("Invalid custom mesh size");
    if (!count) { if (w.reading) mesh.clear(); return; }
    std::array<std::vector<glm::vec3>,3> dictionaries;
    std::vector<std::array<std::uint16_t,3>> indices;
    bool interned=false;
    if (!w.reading) {
        std::array<std::map<std::array<std::uint32_t,3>,std::uint16_t>,3> lookup;
        for (const auto& vertex:mesh) {
            const std::array<glm::vec3,3> values{vertex.position,vertex.normal,vertex.color};
            auto& entry=indices.emplace_back();
            for (std::size_t stream=0;stream<values.size();++stream) {
                std::array<std::uint32_t,3> bits{};
                // Float-bit keys retain signed zero and every original bit;
                // position, normal and color seams share independent streams.
                for (int axis=0;axis<3;++axis) std::memcpy(&bits[axis],&values[stream][axis],sizeof(float));
                const auto [found,inserted]=lookup[stream].emplace(bits,static_cast<std::uint16_t>(dictionaries[stream].size()));
                if (inserted) dictionaries[stream].push_back(values[stream]);
                entry[stream]=found->second;
            }
        }
        const auto dictionaryValues=dictionaries[0].size()+dictionaries[1].size()+dictionaries[2].size();
        interned=12+dictionaryValues*12+indices.size()*6<mesh.size()*36;
    }
    w.flag(interned);
    if (w.reading) mesh.resize(count);
    if (!interned) {
        for (auto& vertex:mesh) { w.vector(vertex.position); w.vector(vertex.normal); w.vector(vertex.color); }
        return;
    }
    for (auto& dictionary:dictionaries) {
        w.list(dictionary,count,[&](glm::vec3& value) { w.vector(value); });
        if (dictionary.empty()) throw std::runtime_error("Empty custom mesh dictionary");
    }
    if (w.reading) indices.resize(count);
    for (std::size_t vertex=0;vertex<indices.size();++vertex) {
        for (std::size_t stream=0;stream<3;++stream) {
            w.integer(indices[vertex][stream]);
            if (indices[vertex][stream]>=dictionaries[stream].size()) throw std::runtime_error("Invalid custom mesh dictionary index");
        }
        if (w.reading) mesh[vertex]={dictionaries[0][indices[vertex][0]],dictionaries[1][indices[vertex][1]],dictionaries[2][indices[vertex][2]]};
    }
}
void craftedItem(Wire& w,std::optional<viewer::CraftedItemData>& data) {
    bool present=data.has_value(); w.flag(present);
    if (!present) { if (w.reading) data.reset(); return; }
    if (w.reading) data.emplace();
    auto& item=*data;
    w.text(item.id,128); w.text(item.prototype,128); w.text(item.name,128); w.text(item.acoustics,64);
    auto width=static_cast<std::uint8_t>(item.width), height=static_cast<std::uint8_t>(item.height);
    if (!w.reading && (item.width<1 || item.width>16 || item.height<1 || item.height>16))
        throw std::runtime_error("Invalid crafted item footprint");
    w.integer(width); w.integer(height); item.width=width; item.height=height;
    w.list(item.tags,32,[&](std::string& tag) { w.text(tag,64); });
    w.number(item.model.massKg);
    w.list(item.model.parts,64,[&](viewer::ItemModelPart& part) {
        w.text(part.name,128); w.text(part.material,64);
        itemTags(w,part.tags);
        auto shape=static_cast<std::uint8_t>(part.shape); w.integer(shape);
        if (shape>static_cast<std::uint8_t>(viewer::ItemModelShape::Frustum)) throw std::runtime_error("Invalid crafted primitive");
        part.shape=static_cast<viewer::ItemModelShape>(shape);
        w.vector(part.center); w.vector(part.size); w.vector(part.color);
        w.number(part.topSize.x); w.number(part.topSize.y);
        w.number(part.rotation.w); w.number(part.rotation.x); w.number(part.rotation.y); w.number(part.rotation.z);
        bool hasMass=part.massKg.has_value(); w.flag(hasMass);
        if (hasMass) {
            float mass=part.massKg.value_or(0); w.number(mass); part.massKg=mass;
        } else if (w.reading) part.massKg.reset();
        w.list(part.bladeEdges,viewer::maxBladeEdgesPerPart,[&](viewer::BladeEdge& edge) {
            w.vector(edge[0]); w.vector(edge[1]);
        });
        bool hasPoint=part.thrustPoint.has_value(); w.flag(hasPoint);
        if (hasPoint) {
            auto point=part.thrustPoint.value_or(glm::vec3(0));
            w.vector(point); part.thrustPoint=point;
        } else if (w.reading) part.thrustPoint.reset();
    });
    itemMesh(w,item.model.mesh);
    w.list(item.grips,8,[&](viewer::ItemGrip& grip) {
        w.vector(grip.position);
        w.number(grip.rotation.w); w.number(grip.rotation.x); w.number(grip.rotation.y); w.number(grip.rotation.z);
    });
    bool hasDamage=item.meleeDamage.has_value(); w.flag(hasDamage);
    if (hasDamage) {
        float damage=item.meleeDamage.value_or(0); w.number(damage); item.meleeDamage=damage;
    } else if (w.reading) item.meleeDamage.reset();
    (void)viewer::restoreCraftedItem(item);
}
void movement(Wire& w, viewer::FPSState& s) {
    w.vector(s.feet); w.vector(s.groundNormal); w.number(s.verticalVelocity);
    // Fixed stepping leaves at most one player substep of remainder.
    float remainder = static_cast<float>(s.accumulator); w.number(remainder); s.accumulator = remainder;
    std::uint8_t stance = static_cast<std::uint8_t>(s.stance), takeoff = static_cast<std::uint8_t>(s.takeoffStance);
    w.integer(stance); w.integer(takeoff);
    if (stance > 2 || takeoff > 2 || remainder < 0 || remainder > .01f)
        throw std::runtime_error("Invalid multiplayer movement state");
    s.stance = static_cast<viewer::PlayerStance>(stance); s.takeoffStance = static_cast<viewer::PlayerStance>(takeoff);
    w.flag(s.grounded); w.flag(s.jumpHeld); w.flag(s.jumpQueued); w.flag(s.proneRequested); w.flag(s.proneQueued);
    w.number(s.bodyYawDegrees);
    if (std::abs(s.bodyYawDegrees) > 180.f) throw std::runtime_error("Invalid player collision orientation");
    w.number(s.lean);
    if (std::abs(s.lean) > 1) throw std::runtime_error("Invalid player lean");
    w.number(s.posture);
    if (s.posture < 0 || s.posture > 2) throw std::runtime_error("Invalid player posture");
    auto& traversal = s.traversal;
    w.number(traversal.coyote); w.number(traversal.jumpBuffer); w.number(traversal.grabDelay);
    w.number(traversal.landingBrace); w.number(traversal.stepLift); w.flag(traversal.sideways);
    if (!traversal.valid()) throw std::runtime_error("Invalid player traversal");
    w.number(s.vaultRunUp);
    if (!(s.vaultRunUp >= 0 && s.vaultRunUp <= 1)) throw std::runtime_error("Invalid vault run-up");
    bool vaulting = s.vault.has_value();
    w.flag(vaulting);
    if (vaulting) {
        if (w.reading) s.vault.emplace();
        auto& path = *s.vault;
        w.vector(path.start); w.vector(path.ledge); w.vector(path.landing); w.number(path.progress);
        w.flag(path.climb); w.flag(path.fromWater);
        auto surface = static_cast<std::uint8_t>(path.surface);
        auto hands = static_cast<std::uint8_t>(path.hands);
        w.integer(surface); w.integer(hands); w.flag(path.caught);
        path.surface = static_cast<viewer::PlayerVault::Surface>(surface);
        path.hands = static_cast<viewer::PlayerVault::Hands>(hands);
        w.number(path.effort); w.number(path.approachSpeed);
        if (!path.valid() || s.grounded || (s.posture > 1 && !path.foldsFlat()))
            throw std::runtime_error("Invalid player vault");
    } else if (w.reading) s.vault.reset();
    w.number(s.horizontalVelocity.x); w.number(s.horizontalVelocity.y);
    w.number(s.vehicleCarry.x); w.number(s.vehicleCarry.y);
    w.number(s.exertion.stamina); w.number(s.exertion.strain); w.number(s.exertion.load);
    w.number(s.movementIntent.x); w.number(s.movementIntent.y);
    w.number(s.injuryMovement.speed); w.number(s.injuryMovement.forwardAcceleration);
    w.number(s.injuryMovement.leftAcceleration); w.number(s.injuryMovement.rightAcceleration);
    w.number(s.injuryMovement.stroke);
    w.number(s.injuryMovement.leftArm); w.number(s.injuryMovement.rightArm);
    if (!s.injuryMovement.valid()) throw std::runtime_error("Invalid player injury movement state");
    w.flag(s.water.swimming); w.number(s.water.breath); w.number(s.water.distress);
    if (!s.water.valid() || (s.water.swimming && s.vault)) throw std::runtime_error("Invalid player water state");
    if ((s.water.swimming || s.vault) && s.vehicleCarry != glm::vec2(0))
        throw std::runtime_error("Invalid vehicle momentum");
    w.number(s.equipmentMassKg);
    if (s.equipmentMassKg < 0) throw std::runtime_error("Invalid player equipment mass");
    if (!s.exertion.valid(s.attributes.baseStats()) || glm::length(s.movementIntent) > 1.001f)
        throw std::runtime_error("Invalid player exertion state");
}
void playerAttributes(Wire& w, viewer::PlayerAttributes& attributes) {
    float upper = attributes.upperBodyMuscleMass(), lower = attributes.lowerBodyMuscleMass();
    float eyesight = attributes.eyesight();
    w.number(upper); w.number(lower); w.number(eyesight);
    auto values = attributes.allocatedStats();
    w.number(values.health); w.number(values.healthRegeneration);
    w.number(values.stamina); w.number(values.staminaRegeneration); w.number(values.painTolerance);
    if (upper < viewer::PlayerAttributes::minimumMuscleMass || upper > viewer::PlayerAttributes::maximumMuscleMass ||
        lower < viewer::PlayerAttributes::minimumMuscleMass || lower > viewer::PlayerAttributes::maximumMuscleMass)
        throw std::runtime_error("Invalid player muscle mass");
    if (eyesight < viewer::PlayerAttributes::minimumEyesight || eyesight > viewer::PlayerAttributes::maximumEyesight)
        throw std::runtime_error("Invalid player eyesight");
    if (w.reading) {
        attributes.setUpperBodyMuscleMass(upper);
        attributes.setLowerBodyMuscleMass(lower);
        attributes.setEyesight(eyesight);
        attributes.setHealth(values.health);
        attributes.setHealthRegeneration(values.healthRegeneration);
        attributes.setStamina(values.stamina);
        attributes.setStaminaRegeneration(values.staminaRegeneration);
        attributes.setPainTolerance(values.painTolerance);
    }
}
void firearmShot(Wire& w, FirearmShot& shot) {
    w.integer(shot.slot);
    w.integer(shot.scope);
    if (shot.scope > 2) throw std::runtime_error("Invalid shot scope");
    w.number(shot.aimOffsetDegrees.x); w.number(shot.aimOffsetDegrees.y);
    w.flag(shot.predictedMist);
    const auto validMuzzle = [](glm::vec3 point) {
        return std::isfinite(point.x) && std::isfinite(point.y) && std::isfinite(point.z) &&
            glm::all(glm::lessThanEqual(glm::abs(point), glm::vec3(1e8f)));
    };
    auto muzzle = shot.muzzlePosition.value_or(glm::vec3(0));
    bool hasMuzzle = shot.muzzlePosition && validMuzzle(muzzle);
    w.flag(hasMuzzle);
    if (hasMuzzle) {
        // Cosmetic muzzle data must not invalidate an otherwise valid hit.
        // Read its float bits with the ordinary little-endian bounds checks,
        // then discard invalid coordinates instead of weakening gameplay data.
        for (int axis = 0; axis < 3; ++axis) {
            std::uint32_t bits = 0;
            if (!w.reading) std::memcpy(&bits, &muzzle[axis], sizeof(bits));
            w.integer(bits);
            if (w.reading) std::memcpy(&muzzle[axis], &bits, sizeof(bits));
        }
        if (w.reading) shot.muzzlePosition = validMuzzle(muzzle) ? std::optional<glm::vec3>(muzzle) : std::nullopt;
    } else if (w.reading) shot.muzzlePosition.reset();
    if (shot.slot >= 4) throw std::runtime_error("Invalid firearm report weapon slot");
    std::array<bool, maxFirearmHits> pellets{};
    w.list(shot.hits, maxFirearmHits, [&](FirearmHit& report) {
        w.integer(report.pellet);
        auto& hit = report.hit;
        w.integer(hit.zombie); w.flag(hit.headshot); w.vector(hit.point);
        const auto index = [&](std::int16_t& value) {
            if (!w.reading && (value < -1 || value >= static_cast<std::int16_t>(maxBones)))
                throw std::runtime_error("Invalid firearm hit joint or bone");
            auto encoded = static_cast<std::uint16_t>(value + 1);
            w.integer(encoded);
            if (encoded > maxBones) throw std::runtime_error("Invalid firearm hit joint or bone");
            value = static_cast<std::int16_t>(encoded) - 1;
        };
        index(hit.bone); index(hit.joint);
        if (!w.reading && hit.woundRegion && *hit.woundRegion != viewer::ZombieWoundRegion::torso &&
            *hit.woundRegion != viewer::ZombieWoundRegion::head)
            throw std::runtime_error("Invalid firearm wound region");
        std::uint8_t region = hit.woundRegion ? static_cast<std::uint8_t>(*hit.woundRegion) + 1 : 0;
        w.integer(region);
        if (region > 2) throw std::runtime_error("Invalid firearm wound region");
        hit.woundRegion = region ? std::optional<viewer::ZombieWoundRegion>(static_cast<viewer::ZombieWoundRegion>(region - 1)) : std::nullopt;
        if (report.pellet >= maxFirearmHits || pellets[report.pellet] || hit.zombie >= maxZombies ||
            glm::any(glm::greaterThan(glm::abs(hit.point), glm::vec3(1e6f))))
            throw std::runtime_error("Invalid or duplicate firearm hit report");
        pellets[report.pellet] = true;
    });
    w.list(shot.dogHits, maxFirearmHits, [&](DogFirearmHit& report) {
        w.integer(report.pellet); w.integer(report.dog);
        if (report.pellet >= maxFirearmHits || pellets[report.pellet] || report.dog >= viewer::maxDogs)
            throw std::runtime_error("Invalid or duplicate dog firearm hit");
        pellets[report.pellet] = true;
    });
}
void firearmPose(Wire& w, viewer::FirearmPose& pose) {
    w.number(pose.raise);
    if (std::abs(pose.raise) > 1) throw std::runtime_error("Invalid firearm raise");
    if (pose.raise > 0) {
        w.number(pose.slope.x); w.number(pose.slope.y);
        if (glm::length(pose.slope) > .1f) throw std::runtime_error("Invalid sight offset");
    } else pose.slope = {};
}
void command(Wire& w, Command& c) {
    w.integer(c.sequence); w.number(c.movement.forward); w.number(c.movement.right);
    w.number(c.movement.yawDegrees); w.number(c.pitch);
    w.number(c.movement.lean);
    if (std::abs(c.movement.lean) > 1) throw std::runtime_error("Invalid lean input");
    w.number(c.drag.x); w.number(c.drag.y);
    w.number(c.gripScroll);
    if (!std::isfinite(c.gripScroll) || std::abs(c.gripScroll) > 20) throw std::runtime_error("Invalid grip scroll");
    w.flag(c.movement.run); w.flag(c.movement.jump); w.flag(c.movement.crouch); w.flag(c.movement.toggleProne); w.flag(c.movement.curl);
    w.flag(c.cancelInteraction); w.flag(c.objectHandling); w.flag(c.left); w.flag(c.right); w.flag(c.throwHeld);
    w.flag(c.crafting);
    w.flag(c.guard);
    bool hasInteractionDirection = c.interactionDirection.has_value(); w.flag(hasInteractionDirection);
    if (hasInteractionDirection) {
        if (w.reading) c.interactionDirection.emplace();
        w.vector(*c.interactionDirection);
        if (!viewer::validInteractionDirection(*c.interactionDirection))
            throw std::runtime_error("Invalid handling interaction ray");
    } else c.interactionDirection.reset();
    w.flag(c.preserveEquippedSlot); w.flag(c.reload); w.integer(c.slot);
    if (c.slot < 3) firearmPose(w, c.firearm);
    w.text(c.switchItem, 128);
    if (!c.switchItem.empty() && (c.preserveEquippedSlot ||
        (c.slot >= viewer::weaponIds.size() && c.slot != viewer::craftedSlot && !viewer::spraySlot(c.slot))))
        throw std::runtime_error("Invalid item switch request");
    if (c.interactionDirection && !c.crafting && !c.objectHandling && c.slot != viewer::handlingSlot)
        throw std::runtime_error("Interaction ray requires object handling");
    w.flag(c.contextAction); w.flag(c.punchWindow); w.flag(c.toggleRadio); w.flag(c.horn); w.flag(c.flashlight);
    bool hasSleepAction = c.sleepAction.has_value(); w.flag(hasSleepAction);
    if (hasSleepAction) {
        if (w.reading) c.sleepAction.emplace();
        auto& action = *c.sleepAction;
        auto kind = static_cast<std::uint8_t>(action.kind); w.integer(kind);
        w.integer(action.revision); w.integer(action.minutes); w.flag(action.replenish); w.flag(action.treatInjuries);
        if (kind > static_cast<std::uint8_t>(viewer::SleepActionKind::Cancel) || !viewer::validSleepDuration(action.minutes))
            throw std::runtime_error("Invalid sleep action");
        action.kind = static_cast<viewer::SleepActionKind>(kind);
    } else c.sleepAction.reset();
    w.list(c.inventoryActions, 64, [&](viewer::InventoryDragAction& action) {
        auto kind = static_cast<std::uint8_t>(action.kind);
        w.integer(kind);
        if (kind > static_cast<std::uint8_t>(viewer::InventoryDragActionKind::SwapShortcuts))
            throw std::runtime_error("Invalid inventory action");
        action.kind = static_cast<viewer::InventoryDragActionKind>(kind);
        switch (action.kind) {
        case viewer::InventoryDragActionKind::AssignShortcut:
        case viewer::InventoryDragActionKind::SwapShortcuts: {
            w.text(action.item, 128);
            if (action.x < 0 || action.x >= 10 || action.y < 0 || action.y >= 10)
                throw std::runtime_error("Invalid hotbar slot");
            auto source = static_cast<std::uint8_t>(action.x), destination = static_cast<std::uint8_t>(action.y);
            w.integer(source); w.integer(destination);
            if (source >= 10 || destination >= 10) throw std::runtime_error("Invalid hotbar slot");
            action.x = source; action.y = destination;
            break;
        }
        case viewer::InventoryDragActionKind::TreatInjury:
            w.text(action.item, 128); w.integer(action.injury);
            // Zero targets the player. The authority verifies the actual item type.
            if (action.item.empty()) throw std::runtime_error("Invalid treatment request");
            break;
        case viewer::InventoryDragActionKind::HandPickUp:
        case viewer::InventoryDragActionKind::PickUp: w.text(action.item, 128); break;
        case viewer::InventoryDragActionKind::HandStore:
        case viewer::InventoryDragActionKind::PickUpBackpack:
        case viewer::InventoryDragActionKind::EquipGround:
        case viewer::InventoryDragActionKind::DiscardEquipped:
        case viewer::InventoryDragActionKind::HandGrabWorld:
        case viewer::InventoryDragActionKind::HandEndDrag:
        case viewer::InventoryDragActionKind::SetGripBegin:
        case viewer::InventoryDragActionKind::HandRelease: break;
        case viewer::InventoryDragActionKind::Rotate: {
            auto turns = static_cast<std::uint8_t>((action.turns % 4 + 4) % 4);
            w.integer(turns);
            if (turns > 3) throw std::runtime_error("Invalid inventory rotation");
            action.turns = turns;
            break;
        }
        case viewer::InventoryDragActionKind::TakeGround:
            w.integer(action.ground);
            { auto rotation = static_cast<std::uint8_t>(action.turns); w.integer(rotation);
              if (rotation > 3) throw std::runtime_error("Invalid ground rotation");
              action.turns = rotation; }
            [[fallthrough]];
        case viewer::InventoryDragActionKind::Drop: {
            w.text(action.storage, 192);
            if (!w.reading && (action.x < 0 || action.x > 15 || action.y < 0 || action.y > 15))
                throw std::runtime_error("Invalid inventory cell");
            auto x = static_cast<std::uint8_t>(action.x), y = static_cast<std::uint8_t>(action.y);
            w.integer(x); w.integer(y); action.x = x; action.y = y;
            if (x > 15 || y > 15) throw std::runtime_error("Invalid inventory cell");
            break;
        }
        case viewer::InventoryDragActionKind::DropGround:
        case viewer::InventoryDragActionKind::Cancel: w.text(action.item, 128); break;
        }
    });
    auto signal = static_cast<std::uint8_t>(c.signal); w.integer(signal);
    if (signal > 4) throw std::runtime_error("Invalid signal command");
    c.signal = static_cast<SignalKind>(signal);
    w.integer(c.removeMapMark);
    bool hasShot = c.firearmShot.has_value();
    w.flag(hasShot);
    if (hasShot) {
        if (w.reading) c.firearmShot.emplace();
        firearmShot(w, *c.firearmShot);
        if (!c.left) throw std::runtime_error("Firearm report without firing input");
    } else c.firearmShot.reset();
    if (c.sequence == 0 || std::abs(c.movement.forward) > 1 || std::abs(c.movement.right) > 1 ||
        std::abs(c.movement.yawDegrees) > 180 || std::abs(c.pitch) > 89 || c.slot >= viewer::equipmentSlotCount ||
        std::abs(c.drag.x) > 2000 || std::abs(c.drag.y) > 2000)
        throw std::runtime_error("Invalid multiplayer command");
    if (c.interactionDirection) {
        const float yaw = glm::radians(c.movement.yawDegrees), pitch = glm::radians(c.pitch);
        const glm::vec3 forward{std::cos(yaw) * std::cos(pitch),std::sin(pitch),std::sin(yaw) * std::cos(pitch)};
        if (glm::dot(*c.interactionDirection,forward) <= 0) throw std::runtime_error("Crafting ray points behind the player");
    }
}
template<class T> void uniqueIds(const std::vector<T>& values) {
    std::set<std::uint32_t> ids;
    for (const auto& item : values) if (!ids.insert(item.id).second) throw std::runtime_error("Duplicate multiplayer entity ID");
}
void characterName(Wire& w, std::string& name) {
    w.text(name, 128);
    std::size_t characters = 0;
    for (const unsigned char c : name) {
        if (c < 32 || c == 127) throw std::runtime_error("Invalid character name");
        if ((c & 0xc0) != 0x80) ++characters;
    }
    if (characters > 32) throw std::runtime_error("Character name too long");
}
void operatorId(Wire& w, std::string& id) {
    w.text(id,64);
    if (id.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-_")!=std::string::npos)
        throw std::runtime_error("Invalid operator identity");
}
void payload(Wire& w, Hello& hello) {
    if (w.reading) hello.fingerprint.resize(64);
    if (hello.fingerprint.size() != 64) throw std::runtime_error("Invalid content fingerprint");
    for (auto& c : hello.fingerprint) {
        auto n = static_cast<std::uint8_t>(c); w.integer(n); c = static_cast<char>(n);
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) throw std::runtime_error("Invalid content fingerprint");
    }
    characterName(w, hello.characterName);
    w.flag(hello.briefing);
    for (auto& byte : hello.token) w.integer(byte);
    w.integer(hello.attempt);
    for (auto& byte : hello.ownerKey) w.integer(byte);
    operatorId(w,hello.libraryId); operatorId(w,hello.operatorId);
    if ((hello.token == ResumeToken{}) != (hello.attempt == 0))
        throw std::runtime_error("Invalid reconnect handshake");
}
void payload(Wire& w, Welcome& welcome) {
    w.integer(welcome.player);
    if (!welcome.player) throw std::runtime_error("Invalid player ID");
    for (auto& byte : welcome.token) w.integer(byte);
    w.flag(welcome.acceptsReports);
}
void payload(Wire&, RequestSessionSettings&) {}
void payload(Wire& w, MissionControl& control) {
    auto action=static_cast<std::uint8_t>(control.action); w.integer(action);
    if ((action>=3 && action<=5) || action>static_cast<std::uint8_t>(MissionAction::SaveAndExit))
        throw std::runtime_error("Invalid mission action");
    control.action=static_cast<MissionAction>(action);
    w.integer(control.revision); w.flag(control.ready);
    if (control.action==MissionAction::ChooseOperator) {
        operatorId(w,control.operatorId); characterName(w,control.name);
        if (control.operatorId.empty() || control.name.empty()) throw std::runtime_error("Empty operator selection");
    }
}
void payload(Wire& w, MissionStatus& status) {
    w.integer(status.revision); w.integer(status.coordinator);
    w.flag(status.running); w.flag(status.briefing); w.flag(status.finished);
    w.text(status.title,256); w.text(status.description,2048); w.text(status.objective,512); w.text(status.notice,512);
    w.list(status.members,maxPlayers,[&](MissionMember& member) {
        w.integer(member.id); characterName(w,member.name); w.flag(member.ready); w.flag(member.deployed);
        w.flag(member.dead);
        if (!member.id) throw std::runtime_error("Invalid mission member");
    });
    w.list(status.buildings,32,[&](std::string& building) { w.text(building,128); });
    w.flag(status.campaign); w.integer(status.completed);
    w.integer(status.owner); w.flag(status.onHold); w.flag(status.victory); w.flag(status.choosingVictory);
    w.flag(status.canReturn); w.flag(status.savePending); w.flag(status.race); w.flag(status.rejoining);
    w.integer(status.recallSeconds); w.integer(status.operatorRevision); operatorId(w,status.operatorId);
    w.text(status.missionName,128); w.text(status.progress,512);
    w.list(status.operators,4096,[&](OperatorCondition& record) {
        operatorId(w,record.id); w.number(record.health); w.flag(record.injured);
        if (record.id.empty() || record.health<0 || record.health>1)
            throw std::runtime_error("Invalid operator condition");
    });
    w.vector(status.extraction); w.vector(status.target);
    w.flag(status.paused);
    if (status.paused && (!status.campaign || !status.onHold || status.running))
        throw std::runtime_error("Invalid paused campaign");
    w.text(status.hint,256);
    w.list(status.locations,12,[&](viewer::MapObjective& marker) {
        w.vector(marker.position); w.text(marker.label,64); w.number(marker.radius);
        if (marker.radius < 0 || marker.radius > 10000) throw std::runtime_error("Invalid mission radius");
    });
    if (status.completed>3) throw std::runtime_error("Invalid campaign progress");
}
void proceduralTerrain(Wire& w, viewer::ProceduralRaceData& data);
void payload(Wire& w, SessionSettings& settings) {
    w.text(settings.sessionLevel, 240); w.flag(settings.raceMode); w.flag(settings.arenaMode); w.flag(settings.campaignMode);
    bool procedural = settings.proceduralRace.has_value(); w.flag(procedural);
    if (procedural) {
        if (w.reading) settings.proceduralRace.emplace();
        auto& descriptor = *settings.proceduralRace;
        w.integer(descriptor.version); w.integer(descriptor.seed); w.integer(descriptor.laps); w.integer(descriptor.players);
        w.text(descriptor.vehicle, 128);
        validateProceduralRaceDescriptor(descriptor);
        if (!settings.raceMode || !settings.sessionLevel.empty()) throw std::runtime_error("Conflicting procedural session level");
    } else if (w.reading) settings.proceduralRace.reset();
    bool terrain = settings.proceduralRaceData.has_value(); w.flag(terrain);
    if (terrain != procedural) throw std::runtime_error("Procedural race descriptor requires canonical terrain data");
    if (terrain) {
        if (w.reading) settings.proceduralRaceData.emplace();
        proceduralTerrain(w, *settings.proceduralRaceData);
        if (settings.proceduralRaceData->starts.size()!=settings.proceduralRace->players)
            throw std::runtime_error("Procedural race starting layout does not match its player count");
    } else if (w.reading) settings.proceduralRaceData.reset();
    if ((!settings.sessionLevel.empty() && !validSessionLevel(settings.sessionLevel)) ||
        (settings.raceMode && settings.sessionLevel.empty() && !procedural)) throw std::runtime_error("Invalid session level");
    w.integer(settings.zombieCount); w.integer(settings.dogCount); w.number(settings.zombieRadius);
    w.number(settings.startHour); w.number(settings.dayLengthSeconds);
    bool spawn = settings.spawn.has_value(); w.flag(spawn);
    if (spawn) {
        if (w.reading) settings.spawn.emplace();
        w.number(settings.spawn->x); w.number(settings.spawn->y);
    } else settings.spawn.reset();
    w.number(settings.look.x); w.number(settings.look.y);
    w.flag(settings.trees); w.flag(settings.forests); w.flag(settings.cars); w.flag(settings.birds);
    w.integer(settings.vegetation); w.flag(settings.explicitVegetation);
    if (settings.dogCount > viewer::maxDogs || settings.zombieCount > maxZombies || settings.zombieRadius < 5 || settings.zombieRadius > 1000 ||
        settings.startHour < 0 || settings.startHour >= 24 || settings.dayLengthSeconds < 0 ||
        (settings.dayLengthSeconds > 0 && settings.dayLengthSeconds < 1) || settings.dayLengthSeconds > 86400 ||
        std::abs(settings.look.x) > 180 || std::abs(settings.look.y) > 89 || settings.vegetation > 4 ||
        (settings.spawn && (std::abs(settings.spawn->x) > 1e7f || std::abs(settings.spawn->y) > 1e7f)))
        throw std::runtime_error("Invalid host session settings");
    w.list(settings.raceCheckpoints, 1024, [&](glm::vec2& point) {
        w.number(point.x); w.number(point.y);
        if (std::abs(point.x) > 1e7f || std::abs(point.y) > 1e7f)
            throw std::runtime_error("Invalid race checkpoint map position");
    });
    if (!settings.raceMode && !settings.raceCheckpoints.empty())
        throw std::runtime_error("Checkpoint map positions require race mode");
    if (settings.arenaMode && (settings.raceMode || procedural || !settings.sessionLevel.empty() ||
        settings.trees || settings.forests || settings.cars || settings.birds || settings.dogCount ||
        settings.zombieCount != maxOutdoorZombies)) throw std::runtime_error("Conflicting arena session settings");
}
// Signed fixed-point values use explicit zigzag encoding, independent of
// signed shifts, machine endianness and compiler struct padding.
void fixed(Wire& w, std::int32_t& value) {
    std::uint32_t bits=0;
    if (!w.reading) bits=value<0?static_cast<std::uint32_t>(-std::int64_t(value)*2-1):static_cast<std::uint32_t>(value)*2;
    w.integer(bits);
    if (w.reading) value=static_cast<std::int32_t>((bits&1)?-std::int64_t(bits/2)-1:std::int64_t(bits/2));
}
void proceduralGate(Wire& w, viewer::RaceGate& gate) {
    w.number(gate.a.x); w.number(gate.a.y); w.number(gate.b.x); w.number(gate.b.y);
}
void proceduralTerrain(Wire& w, viewer::ProceduralRaceData& data) {
    constexpr auto heightCount = static_cast<std::uint32_t>(viewer::proceduralRaceGridSide * viewer::proceduralRaceGridSide);
    if (!w.reading && data.heights.size() != heightCount) throw std::runtime_error("Invalid procedural terrain grid size");
    if (!w.reading) viewer::validateProceduralRaceData(data);
    std::uint32_t heights = heightCount; w.integer(heights);
    if (heights != heightCount) throw std::runtime_error("Invalid procedural terrain grid size");
    if (w.reading && heights > (w.size-w.offset)/sizeof(std::uint32_t))
        throw std::runtime_error("Truncated procedural terrain grid");
    if (w.reading) data.heights.resize(heights);
    for (auto& height : data.heights) fixed(w,height);
    if (!w.reading && data.course.size() > viewer::proceduralRaceMaximumCoursePoints)
        throw std::runtime_error("Too many procedural course points");
    auto points = static_cast<std::uint32_t>(data.course.size()); w.integer(points);
    if (points < viewer::proceduralRaceMinimumCoursePoints || points > viewer::proceduralRaceMaximumCoursePoints)
        throw std::runtime_error("Invalid procedural course size");
    if (w.reading && points > (w.size-w.offset)/(3*sizeof(std::uint32_t)))
        throw std::runtime_error("Truncated procedural course");
    if (w.reading) data.course.resize(points);
    for (auto& point : data.course) { fixed(w,point.x); fixed(w,point.z); fixed(w,point.height); }
    fixed(w,data.roadWidth); proceduralGate(w,data.startFinish);
    auto checkpoints=static_cast<std::uint32_t>(data.checkpoints.size()); w.integer(checkpoints);
    if (!checkpoints || checkpoints>viewer::proceduralRaceMaximumCheckpoints)
        throw std::runtime_error("Invalid procedural checkpoint count");
    if (w.reading && checkpoints>(w.size-w.offset)/(4*sizeof(float)))
        throw std::runtime_error("Truncated procedural checkpoints");
    if (w.reading) data.checkpoints.resize(checkpoints);
    for (auto& gate : data.checkpoints) proceduralGate(w,gate);
    auto starts=static_cast<std::uint32_t>(data.starts.size()); w.integer(starts);
    if (!starts || starts>viewer::raceMaximumPlayers)
        throw std::runtime_error("Invalid procedural starting position count");
    if (w.reading && starts>(w.size-w.offset)/(3*sizeof(float)))
        throw std::runtime_error("Truncated procedural starting positions");
    if (w.reading) data.starts.resize(starts);
    for (auto& start : data.starts) { w.number(start.position.x); w.number(start.position.y); w.number(start.yawDegrees); }
    if (w.reading) viewer::validateProceduralRaceData(data);
}
void fixed(Wire& w, viewer::boid::Vec3& value) { fixed(w,value.x); fixed(w,value.y); fixed(w,value.z); }
void control(Wire& w, viewer::boid::Control& c) {
    fixed(w,c.target); fixed(w,c.aim); fixed(w,c.exit); fixed(w,c.attackDirection);
    auto mode=static_cast<std::uint8_t>(c.mode); w.integer(mode); c.mode=static_cast<viewer::boid::Mode>(mode);
    w.integer(c.remainingTicks); w.integer(c.pass); w.integer(c.player); viewer::boid::validate(c);
}
void payload(Wire&, BirdResync&) {}
void payload(Wire& w, VoicePacket& packet) {
    w.integer(packet.player); w.integer(packet.sequence); w.integer(packet.generation);
    w.list(packet.opus, maxVoicePacketBytes, [&](std::uint8_t& byte) { w.integer(byte); });
    if (packet.opus.empty()) throw std::runtime_error("Empty voice packet");
}
void payload(Wire& w, VoiceRoster& roster) {
    std::set<std::uint32_t> players;
    w.list(roster.players, maxPlayers, [&](VoiceParticipant& player) {
        w.integer(player.player); characterName(w, player.name);
        if (!player.player || !players.insert(player.player).second) throw std::runtime_error("Invalid voice roster");
    });
}
void payload(Wire& w, BirdFrame& frame) {
    w.integer(frame.tick); w.integer(frame.checksum); w.flag(frame.hasCheckpoint);
    if (frame.tick>UINT64_MAX-36000) throw std::runtime_error("Invalid boid frame tick");
    if (frame.hasCheckpoint) {
        auto& c=frame.checkpoint;
        w.integer(c.version); w.integer(c.seed); w.integer(c.tick);
        fixed(w,c.minX); fixed(w,c.maxX); fixed(w,c.minZ); fixed(w,c.maxZ);
        w.list(c.birds,maxNetworkBirds,[&](viewer::boid::Bird& b) {
            fixed(w,b.position); fixed(w,b.velocity); fixed(w,b.positionRemainder); fixed(w,b.velocityRemainder);
        });
        w.list(c.flocks,viewer::boid::maxFlocks,[&](viewer::boid::Flock& f) {
            w.integer(f.firstBird); w.integer(f.birdCount); fixed(w,f.center); fixed(w,f.velocity); control(w,f.control);
        });
        viewer::boid::validate(c);
        if (c.tick!=frame.tick) throw std::runtime_error("Boid checkpoint tick mismatch");
    }
    w.list(frame.commands,maxBirdCommands,[&](viewer::boid::Command& c) {
        w.integer(c.tick); w.integer(c.flock); control(w,c.control);
        if (!c.tick || c.tick>frame.tick || c.flock>=viewer::boid::maxFlocks)
            throw std::runtime_error("Invalid boid command envelope");
    });
    if (frame.hasCheckpoint && !frame.commands.empty()) throw std::runtime_error("Checkpoint carries boid commands");
    std::uint64_t previous=0;
    for (const auto& c:frame.commands) {
        if (c.tick<previous) throw std::runtime_error("Unordered boid commands");
        previous=c.tick;
    }
}
void payload(Wire&, Goodbye&) {}
void payload(Wire&, SnapshotResync&) {}
void payload(Wire& w, CompressedSnapshot& snapshot) {
    w.integer(snapshot.referenceTick);
    // The rest of the message is exactly one frame. Its decoded size is
    // checked before allocation by the receiving connection's decoder.
    if (w.reading) {
        snapshot.frame.assign(w.input + w.offset, w.input + w.size);
        w.offset = w.size;
    } else {
        w.requireWriteSpace(snapshot.frame.size());
        w.bytes.insert(w.bytes.end(), snapshot.frame.begin(), snapshot.frame.end());
    }
    if (snapshot.frame.empty()) throw std::runtime_error("Empty compressed snapshot");
}
void payload(Wire& w, Fragment& fragment) {
    w.integer(fragment.message); w.integer(fragment.totalBytes); w.integer(fragment.index);
    w.list(fragment.bytes, fragmentBytes, [&](std::uint8_t& b) { w.integer(b); });
    const auto offset = static_cast<std::size_t>(fragment.index) * fragmentBytes;
    if (!fragment.message || fragment.totalBytes <= fragmentBytes || fragment.totalBytes > maxMessageBytes ||
        offset >= fragment.totalBytes || fragment.bytes.size() != std::min(fragmentBytes, fragment.totalBytes - offset))
        throw std::runtime_error("Invalid multiplayer fragment");
}
void payload(Wire& w, Commands& batch) {
    w.integer(batch.snapshotTick);
    w.list(batch.commands, 32, [&](Command& c) { command(w, c); });
    std::uint64_t previous = 0;
    for (const auto& c : batch.commands) {
        if (c.sequence <= previous) throw std::runtime_error("Unordered commands");
        previous = c.sequence;
    }
    bool hasView = batch.view.has_value();
    w.integer(batch.missionAttempt);
    w.flag(hasView);
    if (!hasView) { batch.view.reset(); return; }
    if (w.reading) batch.view.emplace();
    auto& view = *batch.view;
    w.vector(view.eye); w.number(view.yaw); w.number(view.pitch);
    w.number(view.verticalFov); w.number(view.aspect); w.number(view.maxDistance);
    if (std::abs(view.yaw) > 180 || std::abs(view.pitch) > 89 ||
        view.verticalFov < 1 || view.verticalFov > 150 || view.aspect < .2f || view.aspect > 8 ||
        view.maxDistance < 1 || view.maxDistance > 10000)
        throw std::runtime_error("Invalid replication view");
}

// Signed millimetres occupy three bytes in two's-complement form. Conversion
// uses wide arithmetic; no signed shifts or implementation-defined extension.
void signed24(Wire& w, std::int32_t& value) {
    std::uint32_t bits = w.reading ? 0 : static_cast<std::uint32_t>(value) & 0xffffffu;
    for (int byte = 0; byte < 3; ++byte) {
        auto part = static_cast<std::uint8_t>(bits >> (byte * 8));
        w.integer(part);
        if (w.reading) bits |= std::uint32_t(part) << (byte * 8);
    }
    if (w.reading) value = static_cast<std::int32_t>((bits & 0x800000u) ?
        std::int64_t(bits) - 0x1000000 : std::int64_t(bits));
}
void woundContents(Wire& w, Snapshot& snapshot) {
    constexpr std::uint32_t fullPoints=1u<<31;
    constexpr auto limit=maxZombies*viewer::ZombieContentPose::slots;
    static_assert(limit<=fullPoints);
    std::set<std::uint32_t> ids;
    const auto validate=[&](std::uint32_t id) {
        if (id>=limit || !ids.insert(id).second) throw std::runtime_error("Invalid wound content ID");
    };
    // Two 16-bit counts keep the empty list at its original four bytes.
    static_assert(maxTrackedContents<=UINT16_MAX);
    const auto count=[&](auto& values,std::size_t maximum) {
        if (values.size()>maximum) throw OutgoingMessageTooLarge("Too many wound contents");
        auto n=static_cast<std::uint16_t>(values.size());
        w.integer(n);
        if (n>maximum) throw std::runtime_error("Invalid wound content count");
        if (w.reading) values.resize(n);
    };
    count(snapshot.woundContents,maxWoundContents);
    count(snapshot.removedWoundContents,maxTrackedContents);
    for (auto& pose : snapshot.woundContents) {
        if (!w.reading) validate(pose.id);
        auto header=pose.id;
        if (!w.reading && pose.rope() && needsFullRopePoints(pose)) header|=fullPoints;
        w.integer(header);
        if (w.reading) {
            pose.id=header & ~fullPoints;
            validate(pose.id);
        }
        if (!pose.rope()) {
            if (header & fullPoints) throw std::runtime_error("Unexpected rope data");
            w.vector(pose.center);
            std::uint32_t rotation=w.reading ? 0 : packWoundRotation(pose.rotation);
            w.integer(rotation);
            if (w.reading) pose.rotation=unpackWoundRotation(rotation);
        } else if (header & fullPoints) {
            for (auto& point : pose.points) w.vector(point);
        } else {
            w.vector(pose.points[0]);
            for (std::size_t i=1; i<pose.points.size(); ++i) {
                std::uint32_t offset=w.reading ? 0 : packRopeOffset(pose.points[i]-pose.points[0]);
                w.integer(offset);
                if (w.reading) pose.points[i]=pose.points[0]+unpackRopeOffset(offset);
            }
        }
    }
    for (auto& id : snapshot.removedWoundContents) {
        w.integer(id);
        validate(id);
    }
}
std::uint8_t zombieCadence(std::uint8_t period) {
    if (period == 3) return 0;
    if (period == 12) return 1;
    if (period == 60) return 2;
    throw std::runtime_error("Invalid zombie update cadence");
}
void zombieMotion(Wire& w, ZombieState& z) {
    constexpr double tau = 6.28318530717958647692;
    constexpr std::uint8_t floatPosition = 8;
    constexpr std::uint8_t stagger = 3; // Fourth mode in the two high bits, with no clip clock.
    glm::vec3 position{0};
    std::array<std::int32_t, 3> millimetres{};
    std::uint8_t flags = 0, heading = 0;
    if (!w.reading) {
        if (z.attackClip > 2) throw std::runtime_error("Invalid zombie attack clip");
        for (int c = 0; c < 4; ++c) for (int r = 0; r < 4; ++r)
            if (!std::isfinite(z.root[c][r]) || std::abs(z.root[c][r]) > 1e8f)
                throw std::runtime_error("Invalid zombie root");
        const double yaw = std::atan2(double(z.root[2].x), double(z.root[2].z));
        const auto rigid = glm::rotate(glm::mat4(1), static_cast<float>(yaw), glm::vec3(0, 1, 0));
        for (int c = 0; c < 4; ++c) for (int r = 0; r < 4; ++r)
            if (c != 3 && std::abs(z.root[c][r] - rigid[c][r]) > .001f)
                throw std::runtime_error("Compact zombie root must be upright and rigid");
        if (std::abs(z.root[3][3] - 1) > .001f) throw std::runtime_error("Invalid zombie root translation");
        position = glm::vec3(z.root[3]);
        bool fallback = false;
        for (int axis = 0; axis < 3; ++axis) {
            const auto rounded = std::llround(double(position[axis]) * 1000);
            if (rounded < -8388608 || rounded > 8388607) fallback = true;
            else millimetres[axis] = static_cast<std::int32_t>(rounded);
        }
        const auto rounded = std::llround(yaw * 256 / tau);
        heading = static_cast<std::uint8_t>((rounded % 256 + 256) % 256);
        const auto mode = !z.attackClip && z.activeAttackRevision ? stagger : z.attackClip;
        flags = static_cast<std::uint8_t>((z.walking ? 1 : 0) | (z.running ? 2 : 0) |
            (z.dead ? 4 : 0) | (fallback ? floatPosition : 0) | (zombieCadence(z.updatePeriodTicks) << 4) | (mode << 6));
    }
    w.integer(z.id); w.integer(flags);
    const auto mode = flags >> 6;
    if ((mode && (flags & 7)) || ((flags >> 4) & 3) == 3) throw std::runtime_error("Invalid zombie motion flags");
    if (flags & floatPosition) w.vector(position);
    else for (int axis = 0; axis < 3; ++axis) {
        signed24(w, millimetres[axis]);
        if (w.reading) position[axis] = static_cast<float>(double(millimetres[axis]) / 1000);
    }
    w.integer(heading); w.number(z.walkSeconds);
    if (w.reading) z.attackClip = mode == stagger ? 0 : mode;
    if (mode == stagger) {
        w.integer(z.activeAttackRevision);
        if (!z.activeAttackRevision) throw std::runtime_error("Missing zombie stagger revision");
        auto phase = static_cast<std::uint8_t>(z.fallPhase);
        w.integer(phase);
        if (phase > static_cast<std::uint8_t>(viewer::ZombieFallPhase::rising))
            throw std::runtime_error("Invalid zombie fall phase");
        z.fallPhase = static_cast<viewer::ZombieFallPhase>(phase);
    } else if (z.fallPhase != viewer::ZombieFallPhase::upright) {
        throw std::runtime_error("Knockdown requires a living physical pose");
    } else if (z.attackClip) {
        w.number(z.attackSeconds);
        w.integer(z.activeAttackRevision);
        if (z.attackSeconds < 0 || z.attackSeconds > 120)
            throw std::runtime_error("Invalid zombie attack clock");
    }
    if (z.id >= maxZombies || z.walkSeconds < 0) throw std::runtime_error("Invalid zombie motion");
    if (w.reading) {
        z.walking = (flags & 1) != 0; z.running = (flags & 2) != 0; z.dead = (flags & 4) != 0;
        z.updatePeriodTicks = std::array<std::uint8_t, 3>{3, 12, 60}.at((flags >> 4) & 3);
        z.root = glm::rotate(glm::translate(glm::mat4(1), position),
            static_cast<float>(double(heading) * tau / 256), glm::vec3(0, 1, 0));
        z.transform = z.root;
    }
}
void inventoryPlacement(Wire& w, viewer::ItemPlacement& placement) {
    w.text(placement.storage, 192);
    if (!w.reading && (placement.x < 0 || placement.x > 15 || placement.y < 0 || placement.y > 15 ||
        placement.rotation < 0 || placement.rotation > 270 || placement.rotation % 90))
        throw std::runtime_error("Invalid inventory placement");
    auto x = static_cast<std::uint8_t>(placement.x), y = static_cast<std::uint8_t>(placement.y);
    auto rotation = static_cast<std::uint8_t>(placement.rotation / 90);
    w.integer(x); w.integer(y); w.integer(rotation);
    if (x > 15 || y > 15 || rotation > 3) throw std::runtime_error("Invalid inventory placement");
    placement.x = x; placement.y = y; placement.rotation = rotation * 90;
}
void dogStates(Wire& w, std::vector<DogState>& dogs) {
    std::size_t batchBytes = 0;
    w.list(dogs, maxDogUpdatesPerSnapshot, [&](DogState& d) {
        w.integer(d.id); w.integer(d.asset); w.vector(d.feet); w.number(d.yaw);
        w.number(d.phase); w.number(d.walkSeconds); w.number(d.attackSeconds); w.number(d.health);
        std::uint8_t flags = static_cast<std::uint8_t>(d.walking | (d.running<<1) | (d.attacking<<2) | (d.dead<<3));
        w.integer(flags);
        d.walking = flags&1; d.running = flags&2; d.attacking = flags&4; d.dead = flags&8;
        w.list(d.bones,maxDogPoseBones,[&](glm::mat4& bone) {
            // Affine matrices retain captured animation shear and scale.
            for (int c = 0; c < 4; ++c) for (int r = 0; r < 3; ++r) w.number(bone[c][r]);
            if (w.reading) { for (int c = 0; c < 4; ++c) bone[c][3] = c == 3 ? 1.f : 0.f; }
            if (std::abs(bone[0][3]) > 1e-4f || std::abs(bone[1][3]) > 1e-4f ||
                std::abs(bone[2][3]) > 1e-4f || std::abs(bone[3][3]-1) > 1e-4f ||
                std::abs(glm::determinant(glm::mat3(bone))) < 1e-8f)
                throw std::runtime_error("Invalid dog corpse bone");
        });
        if (!d.bones.empty()) w.matrix(d.corpseTransform);
        batchBytes += dogStateBytes(d);
        if ((!d.dead && !d.bones.empty()) || batchBytes > maxDogBatchBytes)
            throw std::runtime_error("Invalid dog corpse batch");
        if (d.id >= viewer::maxDogs || d.asset >= 3 || flags > 15 || d.phase < 0 || d.phase >= 1 ||
            d.walkSeconds < 0 || d.attackSeconds < 0 || d.health < 0 || d.health > 1 ||
            (d.dead && (d.walking || d.running || d.attacking || d.health != 0)) ||
            (!d.dead && d.health == 0) || (d.running && !d.walking))
            throw std::runtime_error("Invalid dog motion");
    });
    uniqueIds(dogs);
}
void payload(Wire& w, DogFrame& frame) { w.integer(frame.tick); dogStates(w,frame.dogs); }
void sleepPlan(Wire& w, viewer::SleepPlanState& sleep) {
    w.integer(sleep.revision); w.integer(sleep.proposer); w.integer(sleep.minutes);
    if (!viewer::validSleepDuration(sleep.minutes)) throw std::runtime_error("Invalid sleep duration");
    std::set<std::uint32_t> sleepPlayers;
    w.list(sleep.participants, maxPlayers, [&](viewer::SleepParticipant& member) {
        w.integer(member.player);
        auto response = static_cast<std::uint8_t>(member.response); w.integer(response);
        w.flag(member.replenish); w.flag(member.treatInjuries);
        if (!member.player || !sleepPlayers.insert(member.player).second ||
            response > static_cast<std::uint8_t>(viewer::SleepResponse::Guard) || (!sleep.proposer && response != 0))
            throw std::runtime_error("Invalid sleep participant");
        member.response = static_cast<viewer::SleepResponse>(response);
    });
    if (sleep.proposer && (!sleep.revision || !sleepPlayers.count(sleep.proposer)))
        throw std::runtime_error("Invalid sleep proposer");
    w.flag(sleep.sleeping); w.number(sleep.startedAt); w.number(sleep.endsAt); w.number(sleep.endedAt);
    auto reason = static_cast<std::uint8_t>(sleep.wakeReason); w.integer(reason);
    if (reason > static_cast<std::uint8_t>(viewer::SleepWakeReason::Noise) ||
        (sleep.sleeping && (!sleep.ready() || sleep.startedAt < 0 || sleep.endsAt <= sleep.startedAt)))
        throw std::runtime_error("Invalid sleep lifecycle");
    sleep.wakeReason = static_cast<viewer::SleepWakeReason>(reason);
    if (sleep.wakeReason == viewer::SleepWakeReason::GuardSpotted) {
        auto& alert = sleep.guardAlert;
        w.integer(alert.guard); characterName(w, alert.name); w.integer(alert.bearing); w.vector(alert.target);
        if (sleep.sleeping || !alert.guard || alert.name.empty() || alert.bearing >= 16)
            throw std::runtime_error("Invalid guard alert");
    } else if (w.reading) sleep.guardAlert = {};
}
constexpr std::uint32_t checkpointVersion = 7;
void medicalRecords(Wire& w, std::optional<viewer::PlayerHealth>& medical, const viewer::PlayerAttributes& attributes,
                    std::optional<std::uint32_t> checkpoint = std::nullopt) {
    const auto version = checkpoint.value_or(checkpointVersion);
    bool present = medical.has_value(); w.flag(present);
    if (!present) { medical.reset(); return; }
    viewer::PlayerHealth restored;
    restored.attributes() = attributes;
    if (version >= 5) {
        // Even the weakest dose gives at least 8.5 points in its first two
        // hours. The cap allows at most eight new doses per half-duration.
        const auto doses = w.recordCount(w.reading ? 0 : medical->painkillerDoses().size(), 16, "Too many painkiller doses");
        for (std::uint32_t i = 0; i < doses; ++i) {
            viewer::PainkillerDose dose = w.reading ? viewer::PainkillerDose{} : medical->painkillerDoses()[i];
            w.number(dose.hoursRemaining);
            w.number(dose.strength);
            if (w.reading) restored.restorePainkiller(dose);
        }
    } else if (version == 4) {
        // Preserve the strength and remaining lifetime of a pre-stacking dose.
        float hours = 0;
        w.number(hours);
        if (hours != 0) restored.restorePainkiller({hours, .5f});
    }
    const auto count = w.recordCount(w.reading ? 0 : medical->injuries().size(), 1024, "Too many player injuries");
    for (std::uint32_t i = 0; i < count; ++i) {
        std::uint64_t id = 0;
        std::uint8_t part = 0, type = 0;
        double damage = 0, original = 0;
        float pain = 0, weakness = 0;
        viewer::InjuryModifiers modifiers;
        if (!w.reading) {
            const auto& injury = medical->injuries()[i];
            id = injury.id(); part = static_cast<std::uint8_t>(injury.bodyPart());
            // The type and its cause each fit in four bits. Keep the existing
            // record size and share the new information only with the owner.
            static_assert(static_cast<unsigned>(viewer::InjuryType::Count) <= 16);
            static_assert(static_cast<unsigned>(viewer::InjuryCause::BodyImpact) < 16);
            type = static_cast<std::uint8_t>(static_cast<unsigned>(injury.type()) |
                                            (static_cast<unsigned>(injury.cause()) << 4));
            damage = injury.preciseDamage(); original = injury.preciseOriginalDamage();
            pain = injury.pain(); weakness = injury.weakness();
            modifiers = injury.modifiers();
        }
        w.integer(id); w.integer(part); w.integer(type);
        // Checkpoints reconstruct health from these values. Snapshots carry
        // authoritative health separately and keep the compact wire format.
        if (checkpoint && version >= 6) {
            w.number(damage); w.number(original);
        } else {
            float current = static_cast<float>(damage), initial = static_cast<float>(original);
            w.number(current); w.number(initial);
            damage = current; original = initial;
        }
        w.number(pain); w.number(weakness);
        w.flag(modifiers.bleeding); w.flag(modifiers.swelling); w.flag(modifiers.infected);
        auto dressing = static_cast<std::uint8_t>(modifiers.dressing);
        w.integer(dressing);
        modifiers.dressing = static_cast<viewer::Dressing>(dressing);
        // Versions 1–3 already baked relief into the saved wound score.
        // Keep that score without starting a new dose at load time.
        if (version < 4) { bool treated = false; w.flag(treated); }
        w.flag(modifiers.splinted);
        if (!id || damage <= 0) throw std::runtime_error("Invalid player injury");
        restored.addInjury({static_cast<viewer::InjuryBodyPart>(part), static_cast<viewer::InjuryType>(type & 15),
                           damage, pain, weakness, modifiers, id, original, static_cast<viewer::InjuryCause>(type >> 4)});
    }
    if (w.reading) medical = std::move(restored);
}
void playerGrip(Wire& w, PlayerState& player) {
    auto& grip = player.grip;
    if (w.reading) grip.reset();
    if (!player.holdingProp) {
        if (grip) throw std::runtime_error("Released player still has a prop grip");
        return;
    }
    // A grip editor can own the interaction without holding a rigid body.
    std::uint8_t kind = grip ? static_cast<std::uint8_t>(grip->space) : 0;
    w.integer(kind);
    if (!kind) {
        if (grip) throw std::runtime_error("Invalid prop grip kind");
        return;
    }
    if (w.reading) grip.emplace().space = static_cast<PlayerGrip::Space>(kind);
    if (grip->space != PlayerGrip::Space::World) w.integer(grip->id);
    w.vector(grip->point);
    switch (grip->space) {
    case PlayerGrip::Space::Box:
        if (grip->id < maxBoxes && glm::length(grip->point) <= 4.f) return;
        break;
    case PlayerGrip::Space::GroundItem:
        // The high bit marks a client prediction. Authored item grips use
        // the same per-axis limit as Item::withCrafting.
        if (grip->id && grip->id < (std::uint64_t(1) << 63) &&
            glm::all(glm::lessThanEqual(glm::abs(grip->point), glm::vec3(4)))) return;
        break;
    case PlayerGrip::Space::World:
        if (grip->id == 0) return;
        break;
    }
    throw std::runtime_error("Invalid player grip reference");
}

void inventoryRecords(Wire& w, InventoryState& inventory, bool withVacancies = true) {
    w.list(inventory.items, 1024, [&](InventoryEntryState& entry) {
        w.text(entry.id, 128); w.text(entry.prototype, 128); w.integer(entry.quantity);
        inventoryPlacement(w, entry.placement);
        craftedItem(w,entry.crafted);
        liquidFill(w,entry.liquidFillLitres);
        itemTagState(w,entry.tagState);
        bool hasWeapon = entry.weapon.has_value();
        w.flag(hasWeapon);
        if (hasWeapon) {
            if (w.reading) entry.weapon.emplace();
            auto& weapon = *entry.weapon;
            if (weapon.slot >= viewer::weaponIds.size())
                throw std::runtime_error("Invalid carried weapon slot");
            auto slot = static_cast<std::uint8_t>(weapon.slot);
            auto loaded = static_cast<std::uint32_t>(weapon.loaded);
            w.integer(slot); w.integer(loaded); w.number(weapon.readyAt);
            if (entry.crafted || entry.quantity || slot >= viewer::weaponIds.size() || entry.prototype != viewer::weaponIds[slot] ||
                loaded > std::uint32_t(std::numeric_limits<int>::max()) || weapon.readyAt < 0)
                throw std::runtime_error("Invalid carried weapon");
            weapon.slot = slot;
            weapon.loaded = static_cast<int>(loaded);
        }
        if (entry.crafted && (entry.crafted->id!=entry.id || entry.crafted->prototype!=entry.prototype || entry.quantity!=0))
            throw std::runtime_error("Custom inventory definition disagrees with its instance");
    });
    for (auto& shortcut : inventory.hotbar) w.text(shortcut, 128);
    w.list(inventory.shortcutItems, 10, [&](InventoryShortcutState& entry) {
        w.text(entry.id, 128); w.text(entry.prototype, 128); w.integer(entry.ground); craftedItem(w, entry.crafted);
        if (entry.crafted && (entry.crafted->id != entry.id || entry.crafted->prototype != entry.prototype))
            throw std::runtime_error("Shortcut definition disagrees with its instance");
    });
    if (withVacancies) w.list(inventory.vacantSlots, 1024, [&](viewer::ReadyAccessSlot& slot) {
        inventoryPlacement(w, slot.placement);
        w.text(slot.affinity, 160);
        auto width = static_cast<std::uint32_t>(slot.width), height = static_cast<std::uint32_t>(slot.height);
        w.integer(width); w.integer(height);
        if (width > 16 || height > 16) throw std::runtime_error("Invalid ready-access dimensions");
        slot.width = static_cast<int>(width); slot.height = static_cast<int>(height);
        if (slot.affinity.empty() || !viewer::readyAccessStorage(slot.placement.storage) ||
            slot.width < 1 || slot.height < 1 || slot.width > 16 - slot.placement.x || slot.height > 16 - slot.placement.y)
            throw std::runtime_error("Invalid ready-access reservation");
    });
}
void groundItemsRecords(Wire& w, std::vector<GroundItemState>& values, std::size_t maximum) {
    w.list(values, maximum, [&](GroundItemState& entry) {
        w.integer(entry.id); w.text(entry.item, 128); w.text(entry.prototype, 128);
        w.integer(entry.quantity); w.integer(entry.loaded); w.number(entry.readyAt); w.integer(entry.slot);
        w.vector(entry.center); w.vector(entry.halfExtents);
        w.number(entry.rotation.w); w.number(entry.rotation.x); w.number(entry.rotation.y); w.number(entry.rotation.z);
        w.list(entry.panels,36,[&](GroundPanelState& panel) {
            w.vector(panel.center);
            w.number(panel.rotation.w); w.number(panel.rotation.x); w.number(panel.rotation.y); w.number(panel.rotation.z);
            if (std::abs(glm::length(panel.rotation)-1)>.001f) throw std::runtime_error("Invalid canopy panel rotation");
        });
        craftedItem(w,entry.crafted);
        liquidFill(w,entry.liquidFillLitres);
        itemTagState(w,entry.tagState);
        if (entry.crafted && (entry.crafted->id!=entry.item || entry.crafted->prototype!=entry.prototype || entry.quantity!=0 || entry.slot!=255 || !entry.panels.empty()))
            throw std::runtime_error("Custom ground definition disagrees with its instance");
        if (!entry.panels.empty() && entry.panels.size()!=36) throw std::runtime_error("Invalid canopy panel count");
        if (!entry.id || (entry.slot != 255 && entry.slot >= viewer::weaponIds.size()) || entry.readyAt < 0 ||
            std::abs(glm::length(entry.rotation) - 1) > .001f ||
            // Authored parts such as nails are thinner than one centimetre.
            glm::any(glm::lessThanEqual(entry.halfExtents, glm::vec3(0))) ||
            glm::any(glm::greaterThan(entry.halfExtents, glm::vec3(2)))) throw std::runtime_error("Invalid ground item");
    });
}
void vehiclesRecords(Wire& w, std::vector<VehicleState>& values, std::size_t maximum) {
    w.list(values, maximum, [&](VehicleState& v) {
        w.integer(v.id); w.integer(v.type); w.vector(v.velocity);
        std::uint8_t flags = (v.brakeLights ? 1 : 0) | (v.reverseLights ? 2 : 0) | (v.stalled ? 4 : 0) |
            (v.panels.changed() ? 8 : 0) | (v.radioOn ? 16 : 0) | (v.hornOn ? 32 : 0);
        w.integer(flags);
        if (flags > 63) throw std::runtime_error("Invalid vehicle flags");
        v.brakeLights = (flags & 1) != 0;
        v.reverseLights = (flags & 2) != 0;
        v.stalled = (flags & 4) != 0;
        v.radioOn = (flags & 16) != 0;
        v.hornOn = (flags & 32) != 0;
        w.number(v.cabinFill);
        if (!(v.cabinFill >= 0 && v.cabinFill <= 1)) throw std::runtime_error("Invalid vehicle cabin fill");
        w.integer(v.damage);
        if (flags & 8) {
            w.integer(v.panels.broken);
            if (v.panels.broken >= (1u<<10)) throw std::runtime_error("Invalid vehicle glass mask");
            for (auto& amount:v.panels.travel) w.integer(amount);
        } else v.panels={};
        const auto pose = [&](RigidPose& p) {
            w.vector(p.center);
            w.number(p.rotation.w); w.number(p.rotation.x); w.number(p.rotation.y); w.number(p.rotation.z);
            if (std::abs(glm::length(p.rotation) - 1) > .001f)
                throw std::runtime_error("Invalid vehicle rotation");
        };
        pose(v.chassis);
        for (auto& wheel : v.wheels) pose(wheel);
        if (v.id >= maxVehicles || v.type >= viewer::maxVehicleTypes) throw std::runtime_error("Invalid vehicle ID");
    });
}
void windowsRecords(Wire& w, std::vector<viewer::WindowState>& values, std::size_t maximum) {
    w.list(values, maximum, [&](viewer::WindowState& state) {
        w.integer(state.id); w.integer(state.angle); w.integer(state.breakAngle);
        w.integer(state.u); w.integer(state.v); w.flag(state.outward); w.integer(state.breakTick);
        if (!state.valid()) throw std::runtime_error("Invalid window snapshot");
    });
}
void doorsRecords(Wire& w, std::vector<DoorState>& values, std::size_t maximum) {
    w.list(values, maximum, [&](DoorState& d) {
        // Keep ordinary door records at eight bytes for the full-fleet/player
        // snapshot budget: 1/8191-radian angles and 0.1 mm permanent stretch.
        constexpr std::uint16_t brokenBit = 0x8000, stretchEscape = 0x7fff;
        if (!w.reading && (!std::isfinite(d.angle) || std::abs(d.angle) > 4 ||
            !std::isfinite(d.maxFlexMeters) || d.maxFlexMeters < 0 || d.maxFlexMeters > 1e8f))
            throw std::runtime_error("Invalid door snapshot");
        std::uint16_t angle = 0, stretch = 0;
        if (!w.reading) {
            angle = static_cast<std::uint16_t>(static_cast<int>(std::lround(double(d.angle) * 8191)));
            const double units = std::round(double(d.maxFlexMeters) * 10000);
            stretch = units >= stretchEscape ? stretchEscape : static_cast<std::uint16_t>(units);
            if (d.restraintBroken) stretch |= brokenBit;
        }
        w.integer(d.id); w.integer(angle); w.integer(stretch);
        if (w.reading) {
            const int signedAngle = angle < 32768 ? int(angle) : int(angle) - 65536;
            d.angle = static_cast<float>(signedAngle / 8191.0);
            d.restraintBroken = (stretch & brokenBit) != 0;
            stretch &= stretchEscape;
        } else stretch &= stretchEscape;
        if (stretch == stretchEscape) w.number(d.maxFlexMeters);
        else if (w.reading) d.maxFlexMeters = static_cast<float>(stretch / 10000.0);
        if (std::abs(d.angle) > 4 || d.maxFlexMeters < 0) throw std::runtime_error("Invalid door snapshot");
    });
}
void boxesRecords(Wire& w,std::vector<BoxState>& values) {
    w.list(values, maxBoxes, [&](BoxState& b) {
        // IDs use only nine bits. Pack retirement into the high bit to retain
        // the existing full-fleet snapshot byte budget.
        constexpr std::uint32_t removedBit = 0x80000000u;
        if (!w.reading && b.id >= maxBoxes) throw std::runtime_error("Invalid box snapshot ID");
        std::uint32_t id = b.id | (b.removed ? removedBit : 0);
        w.integer(id);
        if (w.reading) { b.id = id & ~removedBit; b.removed = (id & removedBit) != 0; }
        w.vector(b.center); w.vector(b.halfExtents);
        w.number(b.rotation.w); w.number(b.rotation.x); w.number(b.rotation.y); w.number(b.rotation.z);
        if (b.id >= maxBoxes || glm::any(glm::lessThan(b.halfExtents, glm::vec3(.05f))) ||
            glm::any(glm::greaterThan(b.halfExtents, glm::vec3(2))) || std::abs(glm::length(b.rotation) - 1) > .001f)
            throw std::runtime_error("Invalid box snapshot");
    });
}
void bulletRecords(Wire& w,Snapshot& s) {
    if (s.bulletHoles.size()>maxBulletUpdates) throw std::runtime_error("Too many building impacts");
    auto count=static_cast<std::uint8_t>(s.bulletHoles.size());
    w.integer(count);
    if (count>maxBulletUpdates) throw std::runtime_error("Invalid building impact count");
    if (w.reading) s.bulletHoles.resize(count);
    // Serial order is sufficient for eviction, even on a very late join.
    for (auto& h:s.bulletHoles) {
        w.integer(h.id);
        if (!h.id || (!w.reading && !(std::abs(glm::length(h.hit.normal)-1)<.001f)))
            throw std::runtime_error("Invalid building impact");
        w.vector(h.hit.point);
        for (int i=0;i<3;++i) {
            std::uint8_t value=0;
            if (!w.reading) value=std::uint8_t(127+std::lround(127*h.hit.normal[i]));
            w.integer(value);
            if (w.reading) h.hit.normal[i]=(int(value)-127)/127.f;
        }
        if (w.reading) {
            if (std::abs(glm::length(h.hit.normal)-1)>.007f)
                throw std::runtime_error("Invalid building impact normal");
            h.hit.normal=glm::normalize(h.hit.normal);
        }
    }
    uniqueIds(s.bulletHoles);
}
void payload(Wire& w, Snapshot& s) {
    w.integer(s.tick);
    w.list(s.players, maxPlayers, [&](PlayerState& p) {
        w.integer(p.id); w.integer(p.resolved); w.number(p.health); w.integer(p.damageEvents);
        w.integer(p.combatFeedback.meleeHits); w.integer(p.combatFeedback.receivedHits);
        w.integer(p.combatFeedback.deflections);
        w.vector(p.combatFeedback.receivedDirection);
        bool racing = p.race.has_value(); w.flag(racing);
        if (racing) {
            if (w.reading) p.race.emplace();
            auto& race = *p.race;
            w.integer(race.completedLaps); w.integer(race.totalLaps);
            w.integer(race.nextCheckpoint); w.integer(race.checkpointCount);
            w.number(race.seconds); w.flag(race.finished);
            if (!race.totalLaps || race.totalLaps > 1000 || race.completedLaps > race.totalLaps ||
                !race.checkpointCount || race.checkpointCount > 1024 || race.nextCheckpoint > race.checkpointCount || race.seconds < 0 ||
                race.finished != (race.completedLaps == race.totalLaps))
                throw std::runtime_error("Invalid race progress");
        } else if (w.reading) p.race.reset();
        bool arena = p.arena.has_value(); w.flag(arena);
        if (arena) {
            if (w.reading) p.arena.emplace();
            w.integer(p.arena->wave); w.integer(p.arena->remaining); w.flag(p.arena->finished);
            if (p.race || p.arena->wave > maxOutdoorZombies || p.arena->remaining > p.arena->wave)
                throw std::runtime_error("Invalid arena progress");
        } else if (w.reading) p.arena.reset();
        playerAttributes(w, p.attributes);
        if (p.health < 0 || p.health > p.attributes.baseStats().health) throw std::runtime_error("Invalid player health");
        medicalRecords(w, p.medical, p.attributes);
        if (p.medical && std::abs(p.health - p.medical->health()) > 1e-5f)
            throw std::runtime_error("Player health does not match injuries");
        // Serialize authoritative attributes once and include them in replay checkpoints.
        p.movement.attributes = p.attributes;
        movement(w, p.movement);
        w.number(p.yaw); w.number(p.pitch); w.integer(p.slot); w.integer(p.loaded); w.integer(p.reserve); w.integer(p.shots);
        if (p.slot < 3) firearmPose(w, p.firearm);
        w.text(p.equippedItem, 128);
        if (viewer::spraySlot(p.slot)) w.flag(p.spraying);
        else if (p.spraying) throw std::runtime_error("Nozzle active without a spray can");
        w.flag(p.weaponCoolingDown); w.flag(p.flashlight);
        if (p.slot == viewer::kickSlot) {
            w.number(p.kick.elapsed);
            if (p.kick.elapsed != -1) {
                if (!p.kick.active()) throw std::runtime_error("Invalid kick pose");
                w.flag(p.kick.right);
                w.number(p.kick.height);
                w.number(p.kick.yawDegrees);
                if (std::abs(p.kick.height) > 1 || std::abs(p.kick.yawDegrees) > 180)
                    throw std::runtime_error("Invalid kick aim");
            }
        } else if (w.reading) p.kick = {};
        if (viewer::directionalMeleeSlot(p.slot)) {
            auto attack = static_cast<std::uint8_t>(p.sword.attack);
            w.integer(attack);
            if (attack > static_cast<std::uint8_t>(viewer::MeleeAttack::Thrust))
                throw std::runtime_error("Invalid melee attack kind");
            p.sword.attack = static_cast<viewer::MeleeAttack>(attack);
            w.number(p.sword.playbackRate);
            if (p.sword.playbackRate <= 0)
                throw std::runtime_error("Invalid melee playback rate");
            w.number(p.sword.direction.x); w.number(p.sword.direction.y);
            w.number(p.sword.elapsed); w.number(p.swordSampleSeconds);
            if (p.slot == viewer::axeSlot || p.slot == viewer::craftedSlot || p.sword.attack == viewer::MeleeAttack::Thrust) {
                w.number(p.sword.stoppedElapsed);
                if (p.sword.stoppedElapsed != -1 &&
                    (p.sword.stoppedElapsed < viewer::swordWindupSeconds ||
                     p.sword.stoppedElapsed > viewer::swordWindupSeconds + viewer::swordCutSeconds))
                    throw std::runtime_error("Invalid axe stop time");
            } else if (w.reading) p.sword.stoppedElapsed = -1;
            if (std::abs(glm::length(p.sword.direction) - 1) > .001f ||
                (p.sword.elapsed != -1 && (p.sword.elapsed < 0 || p.sword.elapsed >= viewer::swordDurationSeconds)) ||
                p.swordSampleSeconds < 0)
                throw std::runtime_error("Invalid sword pose");
        } else if (w.reading) { p.sword = {}; p.swordSampleSeconds = 0; }
        w.integer(p.vehicle); w.integer(p.seat);
        if (p.vehicle != noVehicle) {
            w.flag(p.driving);
            bool climbing = p.vehicleClimb.has_value();
            w.flag(climbing);
            if (p.driving && (p.seat!=0 || climbing)) throw std::runtime_error("Invalid driving state");
            if (climbing) {
                if (w.reading) p.vehicleClimb.emplace();
                auto& climb = *p.vehicleClimb;
                w.vector(climb.outsideEye); w.number(climb.progress); w.flag(climb.exiting);
                using Route = viewer::VehicleRoute;
                auto route = static_cast<std::uint8_t>(climb.route);
                w.integer(route);
                climb.route = static_cast<Route>(route);
                if (!(climb.progress >= 0 && climb.progress <= 1) || climb.route > Route::bailout ||
                    ((climb.emergency() || climb.route == Route::bailout) && !climb.exiting) ||
                    (climb.route == Route::across && climb.exiting) ||
                    (p.seat == viewer::vehicleTrunk && climb.route != Route::normal && climb.route != Route::door))
                    throw std::runtime_error("Invalid vehicle climb");
            }
            bool striking = p.vehicleStrike.has_value();
            w.flag(striking);
            if (striking) {
                if (w.reading) p.vehicleStrike.emplace();
                auto& strike = *p.vehicleStrike;
                w.vector(strike.localHit); w.number(strike.progress);
                auto pane = static_cast<std::uint8_t>(strike.pane);
                w.integer(pane);
                strike.pane = static_cast<viewer::VehiclePart>(pane);
                if (climbing || p.driving || p.seat == viewer::vehicleTrunk ||
                    !viewer::vehicleGlass(strike.pane) || strike.progress < 0 || strike.progress > 1)
                    throw std::runtime_error("Invalid seated strike");
            }
        } else if (p.driving || p.vehicleClimb || p.vehicleStrike) throw std::runtime_error("Vehicle action without a vehicle");
        w.animationWeight(p.melee.armInjury.x);
        w.animationWeight(p.melee.armInjury.y);
        w.flag(p.melee.enabled);
        if (p.melee.enabled) {
            if (!w.reading && !viewer::validPlayerBodyPose(p.melee)) throw std::runtime_error("Invalid melee player pose");
            w.vector(p.melee.eye); w.integer(p.melee.striking); w.integer(p.melee.returning);
            w.flag(p.melee.nextRight); w.integer(p.melee.ready);
            w.number(p.melee.guard); w.number(p.melee.recoil);
            w.animationWeight(p.melee.guardBreak);
            auto outcome = static_cast<std::uint8_t>(p.melee.outcome);
            w.integer(outcome);
            p.melee.outcome = static_cast<viewer::PunchOutcome>(outcome);
            w.integer(p.punchSamples.hands);
            if (p.punchSamples.hands > 3 || (p.punchSamples.hands && s.tick < 2))
                throw std::runtime_error("Invalid intermediate punch hands");
            for (auto& frame : p.punchSamples.between) for (int hand = 0; hand < 2; ++hand) {
                if (!(p.punchSamples.hands & (1u << hand))) continue;
                for (auto* offset : {&frame[hand].forearm, &frame[hand].fist}) {
                    if (!w.reading && !(glm::length(*offset) <= 3.f))
                        throw std::runtime_error("Invalid punch offset");
                    for (int axis = 0; axis < 3; ++axis) {
                        // Unsigned millimetres with a three-metre bias.
                        std::uint16_t mm = w.reading ? 0 : std::lround(3000.f + (*offset)[axis] * 1000.f);
                        w.integer(mm);
                        if (w.reading) (*offset)[axis] = (float(mm) - 3000.f) * .001f;
                    }
                    if (glm::length(*offset) > 3.001f) throw std::runtime_error("Oversized punch offset");
                }
            }
            for (auto& style : p.melee.styles) {
                auto code = static_cast<std::uint8_t>(style);
                w.integer(code);
                style = static_cast<viewer::PunchStyle>(code);
            }
            w.integer(p.punchSequence); w.integer(p.punchTick);
            if (p.punchSequence > p.resolved || p.punchTick > s.tick || bool(p.punchSequence) != bool(p.punchTick))
                throw std::runtime_error("Invalid punch confirmation");
            for (auto& part : p.melee.parts) w.bodyPart(part);
        }
        bool physical = bool(p.physical);
        w.flag(physical);
        if (physical) {
            if (p.vehicle != noVehicle || p.melee.enabled || p.movement.vault)
                throw std::runtime_error("Conflicting player movement modes");
            viewer::PhysicalPlayerPose pose;
            if (!w.reading) pose = *p.physical;
            for (auto& m : pose.parts) {
                glm::quat rotation{1,0,0,0};
                glm::vec3 origin{0};
                if (!w.reading) {
                    rotation = glm::normalize(glm::quat_cast(m));
                    origin = glm::vec3(m[3]);
                }
                w.vector(origin);
                w.number(rotation.w); w.number(rotation.x); w.number(rotation.y); w.number(rotation.z);
                if (std::abs(glm::length(rotation)-1)>.001f || glm::distance(origin,p.movement.feet)>6.f)
                    throw std::runtime_error("Invalid player ragdoll transform");
                if (w.reading) m = glm::translate(glm::mat4(1),origin)*glm::mat4_cast(glm::normalize(rotation));
            }
            if (w.reading) p.physical = std::make_shared<viewer::PhysicalPlayerPose>(pose);
        }
        if (!viewer::validPlayerBodyPose(p.melee) ||
            (p.melee.enabled && (p.slot != viewer::punchSlot || p.vehicle != noVehicle)))
            throw std::runtime_error("Invalid melee player pose");
        w.number(p.weaponSwitchRemaining); w.number(p.weaponSwitchDuration);
        if (p.weaponSwitchRemaining < 0 || p.weaponSwitchDuration < p.weaponSwitchRemaining)
            throw std::runtime_error("Invalid weapon switch progress");
        w.number(p.reloadRemaining); w.number(p.reloadDuration);
        if (p.reloadRemaining < 0 || p.reloadDuration < p.reloadRemaining)
            throw std::runtime_error("Invalid reload progress");
        w.list(p.ammoQuantities, 1024, [&](std::uint32_t& count) { w.integer(count); });
        if (w.reading) p.ammoItemIds.resize(p.ammoQuantities.size());
        if (p.ammoItemIds.size() != p.ammoQuantities.size()) throw std::runtime_error("Invalid ammo quantity IDs");
        for (auto& item : p.ammoItemIds) w.text(item,128);
        w.flag(p.handInventoryActive); w.flag(p.holdingProp); w.number(p.handAccessRemaining);
        playerGrip(w, p);
        craftedItem(w,p.equippedCrafted);
        if (p.equippedCrafted && p.equippedCrafted->grips.empty()) throw std::runtime_error("Custom combat equipment has no authored grip");
        if (p.slot==viewer::craftedSlot && !p.equippedCrafted) throw std::runtime_error("Custom equipment slot has no authored item");
        w.integer(p.handStoreRejections);
        if (p.handAccessRemaining < 0 || (!p.handInventoryActive && p.handAccessRemaining != 0))
            throw std::runtime_error("Invalid hand inventory access progress");
        w.flag(p.inventoryDragging);
        w.list(p.inventoryPlacements, 1024, [&](viewer::ItemPlacement& placement) {
            inventoryPlacement(w, placement);
        });
        bool hasInventory = p.inventoryState.has_value();
        w.flag(hasInventory);
        if (hasInventory) {
            if (w.reading) p.inventoryState.emplace();
            auto& inventory = *p.inventoryState;
            inventoryRecords(w, inventory);
        }
        if (p.inventoryDragging && hasInventory) throw std::runtime_error("Held complete inventory snapshot");
        if (p.inventoryDragging && !p.inventoryPlacements.empty()) throw std::runtime_error("Invalid held inventory snapshot");
        if (!p.id || p.slot >= viewer::equipmentSlotCount || std::abs(p.yaw) > 180 || std::abs(p.pitch) > 89 ||
            (p.vehicle != noVehicle && (p.vehicle >= maxVehicles || (p.seat >= viewer::maxVehicleSeats && p.seat != viewer::vehicleTrunk))) ||
            (p.vehicle == noVehicle && p.seat != noVehicleSeat))
            throw std::runtime_error("Invalid player snapshot");
    });
    groundItemsRecords(w, s.groundItems, 512);
    dogStates(w,s.dogs);
    w.list(s.zombies, maxZombieUpdatesPerSnapshot, [&](ZombieState& z) { zombieMotion(w, z); });
    windowsRecords(w, s.windows, maxWindowUpdates);
    uniqueIds(s.windows);
    bulletRecords(w,s);
    w.integer(s.paintOffset);
    w.list(s.paint,maxPaintUpdates,[&](viewer::PaintStroke& stroke) {
        w.vector(stroke.from); w.vector(stroke.to); w.vector(stroke.normal);
        w.number(stroke.radius); w.number(stroke.opacity); w.integer(stroke.color);
        if (!viewer::validPaintStroke(stroke)) throw std::runtime_error("Invalid paint stroke");
    });
    doorsRecords(w, s.doors, maxDoors);
    boxesRecords(w,s.boxes);
    w.list(s.grenades, viewer::Grenades::maxActive, [&](viewer::GrenadePose& g) {
        w.integer(g.id); w.vector(g.center);
        w.number(g.rotation.w); w.number(g.rotation.x); w.number(g.rotation.y); w.number(g.rotation.z);
        auto kind = static_cast<std::uint8_t>(g.kind); w.integer(kind);
        if (kind>static_cast<std::uint8_t>(viewer::GrenadeKind::molotov)) throw std::runtime_error("Invalid grenade kind");
        g.kind = static_cast<viewer::GrenadeKind>(kind);
        if (!g.id || std::abs(glm::length(g.rotation) - 1) > .001f) throw std::runtime_error("Invalid grenade snapshot");
    });
    w.list(s.explosions, viewer::Grenades::maxEvents, [&](viewer::GrenadeExplosion& e) {
        w.integer(e.id); w.vector(e.position); w.number(e.age);
        if (!e.id || e.age < 0 || e.age > 2) throw std::runtime_error("Invalid explosion event");
    });
    uniqueIds(s.players); uniqueIds(s.zombies); uniqueIds(s.doors); uniqueIds(s.boxes);
    uniqueIds(s.grenades); uniqueIds(s.explosions);
    w.list(s.molotovImpacts, viewer::Grenades::maxEvents, [&](viewer::MolotovImpact& impact) {
        w.integer(impact.id); w.vector(impact.position); w.vector(impact.direction); w.number(impact.age);
        if (!impact.id || impact.age<0 || impact.age>viewer::molotovFireSeconds ||
            std::abs(glm::length(impact.direction)-1)>.001f) throw std::runtime_error("Invalid molotov impact");
    });
    uniqueIds(s.molotovImpacts);
    w.list(s.liquidDrops,128,[&](viewer::LiquidDropPose& drop) {
        w.integer(drop.id); w.vector(drop.center); w.number(drop.radius);
        w.text(drop.liquidId,32);
        if (drop.liquidId.empty() || !std::all_of(drop.liquidId.begin(),drop.liquidId.end(),[](unsigned char c) {
            return (c>='a' && c<='z') || (c>='0' && c<='9') || c=='_';
        })) throw std::runtime_error("Invalid liquid material identifier");
        if (!drop.id || drop.radius<=0 || drop.radius>.1f) throw std::runtime_error("Invalid liquid droplet");
    });
    w.list(s.liquidStains,256,[&](viewer::LiquidStain& stain) {
        w.vector(stain.point); w.vector(stain.normal); w.number(stain.radius); w.number(stain.opacity);
        if (std::abs(glm::length(stain.normal)-1)>.001f || stain.normal.y<=0 ||
            stain.radius<=0 || stain.radius>1 || stain.opacity<0 || stain.opacity>1)
            throw std::runtime_error("Invalid liquid stain");
    });
    uniqueIds(s.liquidDrops);
    woundContents(w,s);
    w.list(s.bloodMist, viewer::BloodMist::capacity, [&](viewer::BloodMistBurst& burst) {
        w.integer(burst.id); w.vector(burst.position); w.number(burst.age);
        auto size = static_cast<std::uint8_t>(burst.size);
        w.integer(size);
        if (!burst.id || size > 2 || burst.age < 0 || burst.age > viewer::BloodMist::cloudHistorySeconds)
            throw std::runtime_error("Invalid blood mist event");
        burst.size = static_cast<viewer::BloodMistSize>(size);
    });
    uniqueIds(s.bloodMist);
    w.list(s.bloodSpurts, viewer::BloodSpurts::capacity, [&](viewer::BloodSpurtStart& start) {
        w.integer(start.id); w.vector(start.position); w.vector(start.direction); w.number(start.age);
        if (!w.reading && (start.attachment.bone < -1 || start.attachment.bone >= int(maxBones)))
            throw std::runtime_error("Invalid blood spurt bone");
        // Zero means unattached; real bone indices are offset by one.
        std::uint16_t bone = static_cast<std::uint16_t>(start.attachment.bone+1);
        w.integer(bone);
        if (!start.id || start.age<0 || start.age>viewer::BloodSpurts::historySeconds ||
            bone > maxBones) throw std::runtime_error("Invalid blood spurt event");
        start.attachment.bone = int(bone)-1;
        if (bone) {
            std::uint32_t zombie = static_cast<std::uint32_t>(start.attachment.zombie);
            if (!w.reading && start.attachment.zombie>=maxZombies)
                throw std::runtime_error("Invalid blood spurt actor");
            w.integer(zombie);
            if (zombie>=maxZombies) throw std::runtime_error("Invalid blood spurt actor");
            start.attachment.zombie = zombie;
            w.vector(start.attachment.point); w.vector(start.attachment.direction);
        }
    });
    uniqueIds(s.bloodSpurts);

    vehiclesRecords(w, s.vehicles, maxVehicles);
    w.list(s.signals, maxSignals, [&](SignalState& signal) {
        w.integer(signal.id);
        auto kind = static_cast<std::uint8_t>(signal.kind); w.integer(kind);
        w.vector(signal.position); w.integer(signal.expires);
        if (!signal.id || kind < 1 || kind > 3 || signal.expires <= s.tick || signal.expires - s.tick > signalLifetimeTicks)
            throw std::runtime_error("Invalid signal snapshot");
        signal.kind = static_cast<SignalKind>(kind);
    });
    std::set<std::uint64_t> markIds;
    w.list(s.mapMarks, maxMapMarks, [&](viewer::MapMark& mark) {
        w.integer(mark.id); w.integer(mark.player); w.vector(mark.position);
        if (!mark.id || !markIds.insert(mark.id).second)
            throw std::runtime_error("Invalid map mark");
    });
    std::map<std::uint32_t, std::size_t> signalCounts;
    for (const auto& signal : s.signals)
        if (++signalCounts[signal.id] > maxSignalsPerPlayer) throw std::runtime_error("Too many signals from one player");
    if (signalCounts.size() > maxPlayers) throw std::runtime_error("Too many signal senders");
    uniqueIds(s.vehicles);
    std::set<std::uint64_t> soundIds;
    w.list(s.sounds, maxSoundEvents, [&](SoundEvent& sound) {
        w.integer(sound.id); w.integer(sound.tick);
        auto kind = static_cast<std::uint8_t>(sound.kind); w.integer(kind);
        w.integer(sound.source); w.integer(sound.weapon); w.vector(sound.position);
        if (kind > static_cast<std::uint8_t>(SoundKind::splash)) throw std::runtime_error("Invalid sound kind");
        sound.kind = static_cast<SoundKind>(kind);
        if (sound.kind == SoundKind::impact) {
            if (!w.reading && !viewer::validImpactSound(sound.impact))
                throw std::runtime_error("Invalid impact sound event");
            auto material = static_cast<std::uint8_t>(sound.impact.material);
            w.integer(material);
            sound.impact.material = static_cast<viewer::AcousticMaterial>(material);
            sound.impact.position = sound.position;
            w.flag(sound.impact.hardSurface);
            if (sound.impact.material == viewer::AcousticMaterial::glass) w.flag(sound.impact.shatter);
            w.number(sound.impact.sharpness); w.number(sound.impact.hollowness);
            w.number(sound.impact.size); w.number(sound.impact.gain);
            if (!viewer::validImpactSound(sound.impact) || sound.source != 0)
                throw std::runtime_error("Invalid impact sound event");
        }
        if (!sound.id || sound.tick > s.tick || s.tick - sound.tick > soundHistoryTicks ||
            !soundIds.insert(sound.id).second || (playerSound(sound.kind) ? !sound.source : sound.source >= maxZombies) ||
            ((sound.kind == SoundKind::shot || sound.kind == SoundKind::reload) ? sound.weapon >= 4 : sound.weapon != 0))
            throw std::runtime_error("Invalid sound event");
    });
    std::set<std::pair<std::uint32_t, std::uint8_t>> occupied;
    for (const auto& p : s.players) if (p.vehicle != noVehicle) {
        // The car may already be cached from an earlier partial update.
        // Playback checks its existence and configured seat against that cache.
        if (!occupied.emplace(p.vehicle, p.seat).second)
            throw std::runtime_error("Invalid vehicle occupancy");
        if (p.vehicleClimb && p.vehicleClimb->route == viewer::VehicleRoute::across &&
            !occupied.emplace(p.vehicle, viewer::oppositeSeat(p.seat)).second)
            throw std::runtime_error("Occupied vehicle transfer destination");
    }
    sleepPlan(w, s.sleepPlan);
    w.list(s.gripPreviews,32,[&](viewer::GripPreviewPose& pose) {
        w.vector(pose.position);
        w.number(pose.rotation.w); w.number(pose.rotation.x); w.number(pose.rotation.y); w.number(pose.rotation.z);
        if (std::abs(glm::length(pose.rotation)-1)>.001f) throw std::runtime_error("Invalid grip preview orientation");
    });
    w.list(s.bindingLines,maxBindingLineVertices,[&](glm::vec3& point) { w.vector(point); });
    if (s.bindingLines.size() % 2) throw std::runtime_error("Incomplete binding line endpoint pair");
    w.integer(s.missionRevision); w.integer(s.missionAttempt);
    w.list(s.fallen,maxNearbyBodies,[&](OperatorBody& body) {
        w.integer(body.appearanceId);
        if (body.appearanceId && body.appearanceId<firstBodyAppearance)
            throw std::runtime_error("Invalid fallen operator appearance");
        for (auto& m:body.parts) w.matrix(m);
    });
    // Mission targets have no player owner. Validate that context after the
    // attempt field has been read, so encoding and decoding apply the same rule.
    if (!s.missionAttempt && std::any_of(s.mapMarks.begin(),s.mapMarks.end(),[](const auto& mark) { return !mark.player; }))
        throw std::runtime_error("Invalid map mark");
}
void compactPose(Wire& w, CompactRagdollPose& pose) {
    static_assert(maxBones <= 128, "Compact joint offsets reserve one index bit for their width");
    if (!w.reading && (pose.rotations.empty() || pose.rotations.size() > maxBones ||
        pose.offsets.size() > pose.rotations.size())) throw std::runtime_error("Invalid compact corpse size");
    auto count = static_cast<std::uint8_t>(pose.rotations.size());
    w.integer(count);
    if (!count || count > maxBones) throw std::runtime_error("Invalid compact corpse skeleton");
    if (w.reading) pose.rotations.resize(count);
    for (auto& rotation : pose.rotations) for (auto& axis : rotation) w.integer(axis);
    auto offsets = static_cast<std::uint8_t>(pose.offsets.size());
    w.integer(offsets);
    if (offsets > count) throw std::runtime_error("Invalid compact corpse offsets");
    if (w.reading) pose.offsets.resize(offsets);
    int previous = -1;
    for (auto& offset : pose.offsets) {
        bool wide = false;
        if (!w.reading) for (const auto value : offset.millimetres) {
            if (value < -8388608 || value > 8388607) throw std::runtime_error("Compact corpse offset exceeds range");
            wide |= value < -128 || value > 127;
        }
        std::uint8_t key = static_cast<std::uint8_t>(offset.bone | (wide ? 128 : 0));
        w.integer(key);
        if (w.reading) { offset.bone = key & 127; wide = (key & 128) != 0; }
        if (offset.bone >= count || offset.bone <= previous)
            throw std::runtime_error("Unordered compact corpse offset");
        previous = offset.bone;
        for (auto& value : offset.millimetres) {
            if (wide) signed24(w, value);
            else {
                auto byte = static_cast<std::uint8_t>(static_cast<std::uint32_t>(value) & 255);
                w.integer(byte);
                if (w.reading) value = byte < 128 ? byte : int(byte) - 256;
            }
        }
    }
}
void payload(Wire& w, CorpsePose& pose) {
    w.integer(pose.id); w.integer(pose.asset); w.integer(pose.version);
    w.integer(pose.tick); w.flag(pose.sleeping);
    w.integer(pose.activeAttackRevision);
    w.matrix(pose.transform); w.matrix(pose.root);
    bool compact = pose.compact.has_value();
    w.flag(compact);
    if (compact) {
        if (w.reading) pose.compact.emplace();
        compactPose(w, *pose.compact);
    } else w.list(pose.bones, maxBones, [&](glm::mat4& m) { w.matrix(m); });
    if (!w.reading && (pose.severedJoint < -1 || pose.severedJoint >= int(viewer::ragdollPartCount - 1)))
        throw std::runtime_error("Invalid severed joint");
    std::uint8_t separation = static_cast<std::uint8_t>(pose.severedJoint + 1);
    w.integer(separation);
    pose.severedJoint = static_cast<std::int16_t>(int(separation) - 1);
    if (pose.id >= maxZombies || pose.asset >= maxZombies || !pose.version)
        throw std::runtime_error("Invalid corpse pose");
    if (pose.severedJoint < -1 || pose.severedJoint >= int(viewer::ragdollPartCount - 1))
        throw std::runtime_error("Invalid severed joint");
}
void payload(Wire& w, PoseAck& ack) {
    w.integer(ack.id); w.integer(ack.version);
    if (ack.id >= maxZombies || !ack.version) throw std::runtime_error("Invalid corpse acknowledgement");
}
void payload(Wire& w, ZombieSetups& batch) {
    w.list(batch.zombies, maxZombieSetupsPerBatch, [&](ZombieSetup& z) {
        w.integer(z.id); w.integer(z.version);
        std::uint32_t appearance = z.bodyStains | (z.stainsOnly ? 1u << 24 : 0u);
        if (!w.reading && z.bodyStains > 0xffffffu) throw std::runtime_error("Invalid zombie stains");
        w.integer(appearance);
        if (z.id >= maxZombies || !z.version || appearance >= (1u << 25))
            throw std::runtime_error("Invalid zombie appearance");
        z.bodyStains = appearance & 0xffffffu;
        z.stainsOnly = (appearance >> 24) != 0;
        if (z.stainsOnly) return;
        w.integer(z.asset);
        w.matrix(z.normalization); w.number(z.phase);
        w.list(z.woundMask, 1024, [&](std::uint8_t& value) { w.integer(value); });
        if (z.asset >= maxZombies || z.phase < 0 || z.phase >= 1)
            throw std::runtime_error("Invalid zombie setup");
        if (z.normalization[0][3] != 0 || z.normalization[1][3] != 0 ||
            z.normalization[2][3] != 0 || z.normalization[3][3] != 1)
            throw std::runtime_error("Zombie normalization must be affine");
        const double determinant = glm::determinant(glm::dmat3(z.normalization));
        if (!std::isfinite(determinant) || determinant == 0)
            throw std::runtime_error("Zombie normalization must be invertible");
    });
    uniqueIds(batch.zombies);
}
void payload(Wire& w, ZombieSetupAck& ack) {
    w.list(ack.zombies, maxZombieSetupsPerBatch, [&](ZombieSetupReceipt& receipt) {
        w.integer(receipt.id); w.integer(receipt.version);
        if (receipt.id >= maxZombies || !receipt.version) throw std::runtime_error("Invalid zombie setup acknowledgement");
    });
    uniqueIds(ack.zombies);
}
// Disk format version is independent of the session protocol. Only the durable
// record codecs are shared. Packet budgets never apply to a whole campaign.
constexpr std::size_t checkpointLimit=15*1024*1024;
void restoreLegacyDeaths(CampaignCheckpoint& state) {
    // In v1–5 each positive damage fraction could round down by at most
    // half a float epsilon relative to its value. Only infer a death when
    // the operator also left their gear, lost their position and has a body.
    std::vector<viewer::PlayerHealth*> candidates;
    std::size_t dead=0;
    for (auto& [key,op]:state.operators) {
        const auto hp=op.health.health();
        if (hp==0) { ++dead; continue; }
        if (state.positions.count(key) || !op.inventory.items.empty() || op.inHand || op.health.injuries().empty()) continue;
        if (hp<=op.health.attributes().baseStats().health*std::numeric_limits<float>::epsilon()/2)
            candidates.push_back(&op.health);
    }
    // Old bodies carry no operator ID. Don't guess between possible survivors.
    if (dead+candidates.size()>state.fallen.size()) return;
    for (auto* health:candidates) {
        const auto& injuries=health->injuries();
        viewer::PlayerHealth restored;
        restored.attributes()=health->attributes();
        for (auto dose:health->painkillerDoses()) restored.restorePainkiller(dose);
        double damage=0;
        for (std::size_t i=0;i+1<injuries.size();++i) {
            restored.addInjury(injuries[i]);
            damage+=injuries[i].preciseDamage();
        }
        const auto& last=injuries.back();
        restored.addInjury({last.bodyPart(),last.type(),1-damage,last.pain(),last.weakness(),
            last.modifiers(),last.id(),std::max(1-damage,last.preciseOriginalDamage()),last.cause()});
        *health=std::move(restored);
    }
}
void checkpointRecords(Wire& w, CampaignCheckpoint& state) {
    std::uint32_t version=checkpointVersion;
    w.integer(version);
    if (version<1 || version>checkpointVersion) throw std::runtime_error("Unsupported campaign checkpoint");
    w.text(state.fingerprint,64);
    w.integer(state.firstActor); w.integer(state.deployedCount); w.integer(state.issued); w.integer(state.collected);
    const auto supplyBits=version<7 ? 16 : campaignSupplyCount;
    if (state.deployedCount>maxPlayers || state.issued>=1u<<maxPlayers || state.collected>=1u<<supplyBits)
        throw std::runtime_error("Invalid campaign deployment");
    w.list(state.actors,maxOutdoorZombies,[&](CampaignActor& actor) {
        w.integer(actor.id); w.bodyPart(actor.placement); w.number(actor.health);
        if (actor.id>=maxOutdoorZombies || !(actor.health>0 && actor.health<=1))
            throw std::runtime_error("Invalid campaign actor");
        bool moving=actor.destination.has_value();
        w.flag(moving);
        if (moving) {
            if (w.reading) actor.destination.emplace();
            w.vector(*actor.destination);
        }
    });
    uniqueIds(state.actors);
    w.list(state.fallen,16384,[&](OperatorBody& body) {
        for (auto& m:body.parts) w.matrix(m);
        if (version==1) return; // Old poses predate preserved appearances.
        const auto count=w.recordCount(body.appearance ? body.appearance->size() : 0,
                                       maxCharacterAppearanceBytes,"Invalid saved appearance size");
        if (!count) return;
        if (w.reading) {
            if (count>w.size-w.offset) throw std::runtime_error("Truncated operator appearance");
            body.appearance=std::make_shared<const std::vector<std::uint8_t>>(w.input+w.offset,w.input+w.offset+count);
            w.offset+=count;
            validateCharacterAppearance(*body.appearance);
        } else {
            w.requireWriteSpace(count);
            w.bytes.insert(w.bytes.end(),body.appearance->begin(),body.appearance->end());
        }
    });
    const auto table=[&](auto& records,auto visit) {
        const auto count=w.recordCount(records.size(),100000,"Invalid campaign record count");
        auto it=records.begin();
        for (std::uint32_t i=0;i<count;++i) {
            std::string key=w.reading?std::string{}:it->first;
            w.text(key,129);
            if (key.empty() || (w.reading && records.count(key))) throw std::runtime_error("Invalid operator key");
            if (w.reading) visit(records[key]);
            else { visit(it->second); ++it; }
        }
    };
    state.inferLegacySeats=version<6;
    table(state.positions,[&](CampaignPosition& position){
        w.vector(position.feet);
        if (version<6) return;
        w.integer(position.vehicle);
        if (position.vehicle!=noVehicle) {
            w.integer(position.seat); w.flag(position.driving);
            if (position.vehicle>=maxVehicles || position.seat>=viewer::maxVehicleSeats ||
                (position.driving && position.seat!=0))
                throw std::runtime_error("Invalid campaign vehicle seat");
        } else if (position.seat!=noVehicleSeat || position.driving)
            throw std::runtime_error("Campaign seat without a vehicle");
    });
    table(state.operators,[&](CampaignOperator& entry){
        playerAttributes(w,entry.health.attributes());
        std::optional<viewer::PlayerHealth> medical=entry.health;
        medicalRecords(w,medical,entry.health.attributes(),version);
        if (!medical) throw std::runtime_error("Missing operator health");
        if (w.reading) entry.health=std::move(*medical);
        w.integer(entry.damageEvents);
        inventoryRecords(w,entry.inventory,version>=3);
        craftedItem(w,entry.inHand);
    });
    if (w.reading && version<6) restoreLegacyDeaths(state);
    groundItemsRecords(w,state.ground,65536);
    vehiclesRecords(w,state.vehicles,maxVehicles);
    windowsRecords(w,state.windows,100000);
    doorsRecords(w,state.doors,100000);
    boxesRecords(w,state.boxes);
    w.list(state.furnishedBuildings,100000,[&](std::string& id){w.text(id,256);});
    w.list(state.furnishedApartments,100000,[&](std::string& id){w.text(id,256);});
    uniqueIds(state.windows); uniqueIds(state.doors); uniqueIds(state.vehicles);
}
void payload(Wire& w, CharacterAppearanceChunk& chunk) {
    w.integer(chunk.player); w.integer(chunk.totalBytes); w.integer(chunk.offset); w.integer(chunk.operatorRevision);
    w.list(chunk.bytes, characterAppearanceChunkBytes, [&](std::uint8_t& byte) { w.integer(byte); });
    validateCharacterAppearanceChunk(chunk);
}
}
std::string encodeCheckpoint(const CampaignCheckpoint& checkpoint) {
    auto state=checkpoint;
    Wire w;
    w.capacity=checkpointLimit;
    checkpointRecords(w,state);
    constexpr char digits[]="0123456789abcdef";
    std::string result;
    result.reserve(w.bytes.size()*2);
    for (auto byte:w.bytes) {result+=digits[byte>>4]; result+=digits[byte&15];}
    return result;
}
CampaignCheckpoint decodeCheckpoint(const std::string& encoded) {
    if (encoded.empty()) return {};
    if (encoded.size()%2 || encoded.size()>2*checkpointLimit) throw std::runtime_error("Invalid campaign checkpoint size");
    const auto digit=[](char c) {
        if (c>='0' && c<='9') return c-'0';
        if (c>='a' && c<='f') return c-'a'+10;
        throw std::runtime_error("Invalid campaign checkpoint data");
    };
    Wire w;
    w.bytes.reserve(encoded.size()/2);
    for (std::size_t i=0;i<encoded.size();i+=2)
        w.bytes.push_back(static_cast<std::uint8_t>(digit(encoded[i])*16+digit(encoded[i+1])));
    w.reading=true; w.input=w.bytes.data(); w.size=w.bytes.size();
    CampaignCheckpoint state;
    checkpointRecords(w,state);
    if (w.offset!=w.size) throw std::runtime_error("Trailing campaign checkpoint data");
    return state;
}
std::vector<std::uint8_t> encode(const Message& message) {
    Wire w;
    std::uint32_t magic = 0x4c4c4447, version = protocolVersion;
    std::uint8_t type = static_cast<std::uint8_t>(message.index());
    w.integer(magic); w.integer(version); w.integer(type);
    std::visit([&](auto value) { payload(w, value); }, message);
    return w.bytes;
}
Message decode(const void* data, std::size_t bytes) {
    if (!data || bytes < 9 || bytes > maxMessageBytes) throw std::runtime_error("Invalid multiplayer message size");
    Wire w; w.input = static_cast<const std::uint8_t*>(data); w.size = bytes; w.reading = true;
    std::uint32_t magic = 0, version = 0; std::uint8_t type = 0;
    w.integer(magic); w.integer(version); w.integer(type);
    if (magic != 0x4c4c4447 || version != protocolVersion || type >= std::variant_size_v<Message>)
        throw std::runtime_error("Incompatible multiplayer protocol");
    Message result;
    switch (type) { case 0: result = Hello{}; break; case 1: result = Welcome{}; break;
        case 2: result = Commands{}; break; case 3: result = Snapshot{}; break;
        case 4: result = Goodbye{}; break; case 5: result = Fragment{}; break;
        case 6: result = CorpsePose{}; break; case 7: result = PoseAck{}; break;
        case 8: result = BirdFrame{}; break; case 9: result = BirdResync{}; break;
        case 10: result = ZombieSetups{}; break; case 11: result = ZombieSetupAck{}; break;
        case 12: result = CharacterAppearanceChunk{}; break;
        case 13: result = RequestSessionSettings{}; break; case 14: result = SessionSettings{}; break; case 15: result = DogFrame{}; break;
        case 16: result = VoicePacket{}; break; case 17: result = VoiceRoster{}; break;
        case 18: result = MissionControl{}; break; case 19: result = MissionStatus{}; break;
        case 20: result = CompressedSnapshot{}; break; case 21: result = SnapshotResync{}; break; }
    std::visit([&](auto& value) { payload(w, value); }, result);
    if (w.offset != bytes) throw std::runtime_error("Trailing multiplayer message data");
    return result;
}
} // namespace multiplayer
