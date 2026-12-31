#include "animated_model.hpp"
#include "file_fingerprint.hpp"
#include "zombie_animation_cache.hpp"
#include "zombie_lod.hpp"

#include <json.hpp>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
using Json = nlohmann::json;

void require(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

bool near(float a, float b) { return std::abs(a - b) < 2e-4f; }

struct Fixture {
    Json document{
        {"asset", {{"version", "2.0"}}}, {"scene", 0},
        {"scenes", Json::array({{{"nodes", {0}}}})},
        {"nodes", Json::array({{{"mesh", 0}}})},
        {"bufferViews", Json::array()}, {"accessors", Json::array()},
        {"animations", Json::array()}
    };
    std::vector<unsigned char> bytes;

    int accessor(const std::vector<float>& values, int width, const std::string& type,
                   int componentType = 5126, bool normalized = false) {
        const auto offset = bytes.size();
        for (float value : values) {
            if (componentType == 5121) bytes.push_back(static_cast<unsigned char>(value));
            else {
                std::uint32_t bits;
                std::memcpy(&bits, &value, sizeof(bits));
                for (int byte = 0; byte < 4; ++byte) bytes.push_back(static_cast<unsigned char>((bits >> (8 * byte)) & 255));
            }
        }
        const auto view = document["bufferViews"].size();
        document["bufferViews"].push_back({{"buffer", 0}, {"byteOffset", offset}, {"byteLength", bytes.size() - offset}});
        const int index = static_cast<int>(document["accessors"].size());
        document["accessors"].push_back({{"bufferView", view}, {"componentType", componentType},
            {"count", values.size() / width}, {"type", type}, {"normalized", normalized}});
        while (bytes.size() % 4) bytes.push_back(0);
        return index;
    }

    Fixture() {
        const int positions = accessor({0, 0, 0, 1, 0, 0, 0, 1, 0}, 3, "VEC3");
        document["meshes"] = Json::array({{{"primitives", Json::array({{{"attributes", {{"POSITION", positions}}}}})}}});
    }

    void track(const std::string& name, int node, const std::string& path,
                 const std::vector<float>& times, const std::vector<float>& values,
                 const std::string& interpolation = "LINEAR") {
        if (document["animations"].empty()) {
            document["animations"].push_back({{"name", name}, {"channels", Json::array()}, {"samplers", Json::array()}});
        }
        auto& animation = document["animations"][0];
        const int input = accessor(times, 1, "SCALAR");
        const int output = accessor(values, path == "rotation" ? 4 : 3, path == "rotation" ? "VEC4" : "VEC3");
        const auto sampler = animation["samplers"].size();
        animation["samplers"].push_back({{"input", input}, {"output", output}, {"interpolation", interpolation}});
        animation["channels"].push_back({{"sampler", sampler}, {"target", {{"node", node}, {"path", path}}}});
    }

    void skin() {
        auto& primitive = document["meshes"][0]["primitives"][0];
        primitive["attributes"]["JOINTS_0"] = accessor({0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, 4, "VEC4", 5121);
        primitive["attributes"]["WEIGHTS_0"] = accessor({255, 0, 0, 0, 255, 0, 0, 0, 255, 0, 0, 0}, 4, "VEC4", 5121, true);
        const int inverseBind = accessor({1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -2, 0, 0, 1}, 16, "MAT4");
        document["skins"] = Json::array({{{"joints", {2}}, {"inverseBindMatrices", inverseBind}}});
        document["nodes"] = Json::array({
            {{"translation", {10, 0, 0}}, {"children", {1, 2, 3}}},
            {{"mesh", 0}, {"skin", 0}, {"translation", {7, 0, 0}}},
            {{"translation", {2, 0, 0}}},
            {{"mesh", 0}, {"translation", {0, 0, 5}}}
        });
    }
};

struct Files {
    std::filesystem::path directory = std::filesystem::current_path() /
        ("animated-model-fixtures-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    Files() { std::filesystem::create_directories(directory); }
    ~Files() { std::error_code error; std::filesystem::remove_all(directory, error); }
    std::filesystem::path write(const std::string& name, Fixture fixture) const {
        const std::string buffer = name + ".bin";
        fixture.document["buffers"] = Json::array({{{"uri", buffer}, {"byteLength", fixture.bytes.size()}}});
        std::ofstream binary(directory / buffer, std::ios::binary);
        binary.write(reinterpret_cast<const char*>(fixture.bytes.data()), static_cast<std::streamsize>(fixture.bytes.size()));
        binary.close();
        const auto path = directory / (name + ".gltf");
        std::ofstream json(path);
        json << fixture.document.dump(2);
        json.close();
        require(binary.good() && json.good(), "Could not write fixture");
        return path;
    }
};

void expectError(const std::filesystem::path& path, const std::string& fragment,
                   const std::string& clip = "") {
    try { (void)viewer::loadIdleModel(path, clip); }
    catch (const std::runtime_error& error) {
        const std::string message = error.what();
        require(message.find(path.string()) != std::string::npos, "Error must include source path");
        require(message.find(fragment) != std::string::npos, "Expected '" + fragment + "' in: " + message);
        return;
    }
    throw std::runtime_error("Expected animated model load failure: " + fragment);
}

const viewer::AnimationVertex& vertex(const viewer::AnimatedModel& model, std::size_t frame,
                                       std::size_t index = 0, std::size_t primitive = 0) {
    return model.animation[primitive].frames[frame * model.model.primitives[primitive].vertices.size() + index];
}

void checkSampledSkin(const viewer::AnimatedModel& model, double seconds, float phase,
                      std::size_t first, std::size_t second, float fraction) {
    const auto pose = viewer::sampleAnimatedPose(model, seconds, phase);
    require(pose.size() == model.skeleton.size(), "Sampled pose must retain every skeleton node");
    for (std::size_t p = 0; p < model.model.primitives.size(); ++p) {
        const auto& skinning = model.animation[p].skinning;
        for (std::size_t v = 0; v < skinning.size(); ++v) {
            glm::vec4 skinned(0);
            for (std::size_t influence = 0; influence < 8; ++influence) {
                const float weight = skinning[v].weights[influence];
                if (weight == 0) continue;
                const auto joint = skinning[v].joints[influence];
                skinned += pose[joint] * model.skeleton[joint].inverseBind *
                    glm::vec4(model.model.primitives[p].vertices[v].position, 1) * weight;
            }
            // Frame indices/weights are supplied by each test, independently of
            // the sampler's clock/phase arithmetic and bone-frame packing.
            const auto expected = vertex(model, first, v, p).position * (1 - fraction) +
                                  vertex(model, second, v, p).position * fraction;
            require(glm::length(skinned - expected) < 2e-4f,
                    "Switching from baked animation to sampled skinning must preserve vertex positions");
        }
    }
}

void testSkinAndHierarchy(Files& files) {
    Fixture fixture;
    fixture.skin();
    fixture.track("Armature|IDLE", 0, "translation", {2, 4}, {10, 0, 0, 10, 2, 0});
    fixture.track("", 2, "translation", {2.5f, 3.5f}, {2, 0, 0, 4, 0, 0});
    const auto model = viewer::loadIdleModel(files.write("skinned", fixture));
    require(model.frameCount == 60 && near(model.duration, 2), "Sample count and clip time range");
    require(model.clipName == "Armature|IDLE", "Idle selection should ignore case");
    require(model.model.primitives.size() == 2 && model.model.draws.size() == 2, "Shared meshes must flatten per draw");
    require(model.animation[0].frames.size() == 180 && model.animation[1].frames.size() == 180, "Frame-major buffer layout");
    require(near(vertex(model, 0).position.x, 10), "Skin root and inverse bind must each apply once; mesh transform must cancel");
    require(near(vertex(model, 30).position.x, 11) && near(vertex(model, 30).position.y, 1), "Parent and joint animation must compose");
    require(near(vertex(model, 59).position.x, 12) && near(vertex(model, 59).position.y, 59.0f / 30.0f), "Shorter channels clamp and duplicate endpoint is excluded");
    require(near(vertex(model, 30, 0, 1).position.x, 10) && near(vertex(model, 30, 0, 1).position.y, 1) &&
        near(vertex(model, 30, 0, 1).position.z, 5), "Unskinned geometry must still follow animated ancestors");
    require(near(model.model.primitives[0].vertices[0].position.x, 0), "Skinned geometry must retain bind-pose vertices for GPU skinning");
    require(model.animation[0].skinning.size() == 3 && model.animation[0].skinning[0].joints[0] == 2 &&
        near(model.animation[0].skinning[0].weights[0], 1), "Skin joints and weights must be retained for GPU skinning");
    for (const auto& draw : model.model.draws) require(draw.transform == glm::mat4(1), "Baked scene draws must be identity");
    for (const auto& primitive : model.animation) for (const auto& v : primitive.frames) {
        require(near(glm::length(glm::vec3(v.normal)), 1), "Baked normals must be unit length");
        for (int c = 0; c < 3; ++c) require(v.position[c] >= model.model.boundsMin[c] && v.position[c] <= model.model.boundsMax[c], "Animation bounds must enclose every frame");
    }
    for (const auto& warning : model.model.warnings) require(warning.find("not supported") == std::string::npos &&
        warning.find("not played") == std::string::npos, "Static loader warnings must be removed after baking");

    auto bad = fixture;
    const int joints = bad.document["meshes"][0]["primitives"][0]["attributes"]["JOINTS_0"];
    const int view = bad.document["accessors"][joints]["bufferView"];
    const auto offset = bad.document["bufferViews"][view]["byteOffset"].get<std::size_t>();
    bad.bytes[offset] = 1;
    expectError(files.write("bad-joint", bad), "joint index is out of range");
    bad = fixture;
    bad.document["accessors"][joints]["count"] = 2;
    expectError(files.write("bad-count", bad), "count does not match vertices");
    bad = fixture;
    const int weights = bad.document["meshes"][0]["primitives"][0]["attributes"]["WEIGHTS_0"];
    const int weightView = bad.document["accessors"][weights]["bufferView"];
    bad.bytes[bad.document["bufferViews"][weightView]["byteOffset"].get<std::size_t>()] = 0;
    expectError(files.write("zero-weights", bad), "positive finite sum");

    Fixture rotation;
    rotation.skin();
    rotation.track("idle", 2, "rotation", {0, 1}, {0, 0, 0, 1, 0, 0, 1, 0});
    const auto rotated = viewer::loadIdleModel(files.write("skinned-rotation", rotation));
    require(near(vertex(rotated, 15, 1).position.x, 12) && near(vertex(rotated, 15, 1).position.y, -1),
        "Skin rotation must rotate about the inverse-bind joint, then apply the scene root");

    Fixture blended;
    blended.skin();
    blended.document["nodes"][0]["children"].push_back(4);
    blended.document["nodes"].push_back({{"translation", {4, 0, 0}}});
    const int inverseBind = blended.accessor({
        1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -2, 0, 0, 1,
        1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, -4, 0, 0, 1
    }, 16, "MAT4");
    blended.document["skins"][0] = {{"joints", {2, 4}}, {"inverseBindMatrices", inverseBind}};
    auto& attributes = blended.document["meshes"][0]["primitives"][0]["attributes"];
    attributes["JOINTS_0"] = blended.accessor({0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0}, 4, "VEC4", 5121);
    attributes["WEIGHTS_0"] = blended.accessor({128, 128, 0, 0, 128, 128, 0, 0, 128, 128, 0, 0}, 4, "VEC4", 5121, true);
    blended.track("idle", 4, "translation", {0, 1}, {4, 0, 0, 6, 0, 0});
    const auto mixed = viewer::loadIdleModel(files.write("blended-skin", blended));
    require(near(vertex(mixed, 0).position.x, 10) && near(vertex(mixed, 15).position.x, 10.5f),
        "Skinning must blend multiple joints and renormalize quantized weights");
    checkSampledSkin(mixed, 0.25, 0, 7, 8, 0.5f);
}

void testPoseSampling(Files& files) {
    Fixture fixture;
    fixture.skin();
    fixture.track("idle", 2, "rotation", {2, 3}, {0, 0, 0, 1, 0, 0, 1, 0});
    fixture.track("", 0, "translation", {2, 3}, {10, 0, 0, 10, 3, 0});
    const auto model = viewer::loadIdleModel(files.write("sampled-pose", fixture));
    require(model.boneFrames.size() == model.frameCount * model.skeleton.size(),
            "Baked bone world transforms must use frame-major skeleton order");
    checkSampledSkin(model, 0, 0, 0, 1, 0);
    checkSampledSkin(model, 0.25, 0, 7, 8, 0.5f);
    checkSampledSkin(model, 0, 0.25f, 7, 8, 0.5f);
    checkSampledSkin(model, 0.75, 0.5f, 7, 8, 0.5f);
    checkSampledSkin(model, 29.5 / 30, 0, 29, 0, 0.5f);
    checkSampledSkin(model, 1, 0, 0, 1, 0);
    checkSampledSkin(model, 1e12 + 0.25, 0, 7, 8, 0.5f);
    checkSampledSkin(model, -1, 0.5f, 15, 16, 0);
    checkSampledSkin(model, std::numeric_limits<double>::infinity(), 0.5f, 15, 16, 0);

    // Interpolated vertex animation follows the chord between sampled rotations.
    // Reconstructing a rigid quaternion rotation would visibly pop at activation.
    const auto halfway = viewer::sampleAnimatedPose(model, 0.25);
    require(glm::length(glm::vec3(halfway[2][0])) < 0.999f,
            "Sampled rotations must preserve baked vertex interpolation, not use slerp");

    viewer::AnimatedModel handmade;
    handmade.skeleton = model.skeleton;
    const auto reference = viewer::sampleAnimatedPose(handmade, 0.25, 0.75f);
    for (std::size_t bone = 0; bone < reference.size(); ++bone)
        require(reference[bone] == handmade.skeleton[bone].referenceWorld,
                "Models without baked bones must keep their reference pose");
    require(viewer::sampleAnimatedPose(viewer::AnimatedModel{}, 0).empty(),
            "Empty fixture skeletons need an empty sampled pose");

    const auto expectInvalid = [](const viewer::AnimatedModel& invalid, float phase = 0) {
        try { (void)viewer::sampleAnimatedPose(invalid, 0, phase); }
        catch (const std::runtime_error&) { return; }
        throw std::runtime_error("Malformed bone samples must be rejected before indexing");
    };
    auto malformed = model;
    malformed.boneFrames.edit().pop_back();
    expectInvalid(malformed);
    malformed = model;
    malformed.duration = 0;
    expectInvalid(malformed);
    malformed = model;
    malformed.frameCount = std::numeric_limits<std::size_t>::max();
    expectInvalid(malformed);
    expectInvalid(model, std::numeric_limits<float>::quiet_NaN());
}

void testSharedFrameTiming() {
    const auto bits = [](float value) {
        std::uint32_t result = 0;
        std::memcpy(&result, &value, sizeof(result));
        return result;
    };
    struct Golden {
        float duration;
        std::size_t count;
        double seconds;
        float phase;
        std::uint32_t base, frame;
    };
    // Literal frame bits verified against the frozen pre-optimization library.
    // At the cycle edge, wrapping base 2 to 0 BEFORE adding .3 changes the result.
    const Golden samples[] = {
        {1, 2, std::nextafter(1., 0.), .3f, 0x40000000, 0x3f199998},
        {1, 2, std::nextafter(1., 0.), .1f, 0x40000000, 0x3e4cccd0},
        {1, 2, .125, .3f, 0x3e800000, 0x3f59999a},
        {1.5f, 3, .875, .37f, 0x3fe00000, 0x40370a3e},
        {1.5f, 3, 1.375, .125f, 0x40300000, 0x3e000000},
        {1.5f, 3, 1099511627776.25, .125f, 0x40200000, 0x40380000},
        {1.5f, 3, std::numeric_limits<double>::max(), .5f, 0x3f800000, 0x40200000},
        {1.5f, 3, -1, .125f, 0, 0x3ec00000},
        {1.5f, 3, std::numeric_limits<double>::infinity(), .125f, 0, 0x3ec00000},
        {1.5f, 3, std::numeric_limits<double>::quiet_NaN(), .125f, 0, 0x3ec00000},
        {1, 2, 0, -.25f, 0, 0x3fc00000},
        {1, 2, 0, 1.25f, 0, 0x3f000000}
    };
    for (const auto& sample : samples) {
        const auto base = viewer::animatedFrameBase(sample.duration, sample.count, sample.seconds);
        require(bits(base) == sample.base, "Shared clip time must retain the original unwrapped float base");
        require(bits(viewer::animatedFrameFromBase(base, sample.count, sample.phase)) == sample.frame &&
                bits(viewer::animatedFrame(sample.duration, sample.count, sample.seconds, sample.phase)) == sample.frame,
                "Shared and independent timing must preserve the original frame bits");
    }
    // Negative ragdoll history samples can land just before a cycle boundary.
    require(viewer::animatedFrameFromBase(0,220,-1e-9f)==0,
            "Rounded cycle endpoint must wrap to frame zero");
    const auto rejects = [](auto&& operation) {
        try { operation(); }
        catch (const std::runtime_error&) { return; }
        throw std::runtime_error("Malformed shared animation timing must be rejected");
    };
    for (const auto count : {std::size_t(0), std::size_t(1), std::numeric_limits<std::size_t>::max()}) {
        rejects([&] { viewer::animatedFrameBase(1, count, 0); });
        rejects([&] { viewer::animatedFrameFromBase(0, count, 0); });
    }
    for (const auto duration : {0.f, -1.f, std::numeric_limits<float>::infinity(),
                                std::numeric_limits<float>::quiet_NaN()})
        rejects([&] { viewer::animatedFrameBase(duration, 2, 0); });
    for (const auto invalid : {std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()}) {
        rejects([&] { viewer::animatedFrameFromBase(0, 2, invalid); });
        rejects([&] { viewer::animatedFrameFromBase(invalid, 2, 0); });
    }
}

void testInterpolation(Files& files) {
    Fixture rotation;
    rotation.track("idle", 0, "rotation", {0, 1}, {0, 0, 0, 1, 0, 0, 1, 0});
    auto model = viewer::loadIdleModel(files.write("rotation", rotation));
    require(near(vertex(model, 15, 1).position.x, 0) && near(vertex(model, 15, 1).position.y, 1), "LINEAR rotations must use quaternion slerp");
    require(near(vertex(model, 15, 1).normal.z, 1), "Rotated normal");

    Fixture step;
    step.track("idle", 0, "translation", {0, 0.5f, 1}, {0, 0, 0, 5, 0, 0, 0, 0, 0}, "STEP");
    model = viewer::loadIdleModel(files.write("step", step));
    require(near(vertex(model, 14).position.x, 0) && near(vertex(model, 15).position.x, 5) &&
        near(vertex(model, 29).position.x, 5), "STEP must change at exact keys without blending");

    Fixture cubic;
    // Two equal endpoint values with asymmetric tangents produce x=0.5 at t=1;
    // the two-second interval must scale the outgoing tangent in Hermite interpolation.
    cubic.track("idle", 0, "translation", {0, 2}, {
        0, 0, 0,  0, 0, 0,  2, 0, 0,
        0, 0, 0,  0, 0, 0,  0, 0, 0
    }, "CUBICSPLINE");
    model = viewer::loadIdleModel(files.write("cubic", cubic));
    require(near(vertex(model, 30).position.x, 0.5f), "CUBICSPLINE tangents must be scaled by the key interval");

    Fixture cubicRotation;
    cubicRotation.track("idle", 0, "rotation", {0, 1}, {
        0, 0, 0, 0,  0, 0, 0, 1,  0, 0, 0, 0,
        0, 0, 0, 0,  0, 0, 1, 0,  0, 0, 0, 0
    }, "CUBICSPLINE");
    model = viewer::loadIdleModel(files.write("cubic-rotation", cubicRotation));
    require(near(vertex(model, 15, 1).position.x, 0) && near(vertex(model, 15, 1).position.y, 1),
        "CUBICSPLINE quaternion values must be normalized after interpolation");

    Fixture normal;
    normal.document["nodes"][0]["scale"] = {2, 1, 3};
    const int normals = normal.accessor({1, 1, 0, 1, 1, 0, 1, 1, 0}, 3, "VEC3");
    normal.document["meshes"][0]["primitives"][0]["attributes"]["NORMAL"] = normals;
    normal.track("idle", 0, "translation", {0, 1}, {0, 0, 0, 0, 1, 0});
    model = viewer::loadIdleModel(files.write("normal", normal));
    require(near(vertex(model, 0).normal.x, 1 / std::sqrt(5.0f)) && near(vertex(model, 0).normal.y, 2 / std::sqrt(5.0f)), "Normals need inverse transpose under nonuniform scale");

    Fixture reflection;
    reflection.document["nodes"][0]["scale"] = {-1, 1, 1};
    reflection.track("idle", 0, "translation", {0, 1}, {0, 0, 0, 0, 1, 0});
    model = viewer::loadIdleModel(files.write("reflection", reflection));
    const auto& primitive = model.model.primitives[0];
    const auto a = primitive.vertices[primitive.indices[0]].position;
    const auto b = primitive.vertices[primitive.indices[1]].position;
    const auto c = primitive.vertices[primitive.indices[2]].position;
    require(glm::dot(glm::cross(b - a, c - a), primitive.vertices[0].normal) > 0,
        "Baked reflected geometry must retain front-face winding consistent with normals");
}

void testUploadFormats() {
    viewer::AnimatedModel asset;
    asset.frameCount = 2;
    asset.model.primitives.resize(1);
    asset.model.primitives[0].vertices.resize(3);
    asset.animation.resize(1);
    auto& frames = asset.animation[0].frames;
    for (float y : {0.f, 1.f})
        for (float x : {0.f, 1.f, 0.f}) frames.push_back({{x, y, 0, 1}, {0, 0, 1, 0}});
    const auto indexed = viewer::zombieAnimationUpload(asset, 0, false);
    require(indexed.positionsPerFrame == 2 && indexed.positionIndices == std::vector<std::uint16_t>{0, 1, 0} &&
            !indexed.fullPrecision && indexed.texels.size() == 64, "Shared tracks must retain the vertex remap");
    const auto cut = viewer::zombieAnimationUpload(asset, 0, true);
    require(!cut.positionsPerFrame && cut.positionIndices.empty() && !cut.fullPrecision && cut.texels.size() == 72,
            "Severed meshes must retain paired samples");
    frames[0].position.x = 70000;
    const auto full = viewer::zombieAnimationUpload(asset, 0, false);
    require(!full.positionsPerFrame && full.fullPrecision && full.texels.size() == 144 &&
            !std::memcmp(full.texels.data(), &frames[0].position.x, sizeof(float)),
            "Out-of-range samples must reach the texture buffer as exact floats");
}

void testSharedLodPoses(const std::filesystem::path& path, const viewer::AnimatedModel& base) {
    const auto name = path.filename().string(), hash = viewer::fileSha256(path);
    const Json level = {{"path", name}, {"sha256", hash}};
    Json manifest = {{"version", 1}};
    manifest["models"][name] = {{"source_sha256", hash}, {"levels", Json::array({level, level, level})}};
    std::ofstream(path.parent_path() / "lods.json") << manifest;

    auto levels = viewer::loadZombieLods(path, base);
    require(levels.size() == 3, "Matching rigs should load all mesh levels");
    for (const auto& lod : levels) {
        require(lod.boneFrames.data() == base.boneFrames.data() &&
                lod.animation[0].frames.data() != base.animation[0].frames.data(),
                "Only the full-precision pose samples should be shared between mesh levels");
        for (auto member : {&viewer::AnimatedModel::walkClip, &viewer::AnimatedModel::runClip,
                            &viewer::AnimatedModel::attackLeftClip, &viewer::AnimatedModel::attackRightClip})
            require((lod.*member) && (lod.*member)->boneFrames.data() == (base.*member)->boneFrames.data(),
                    "Locomotion and attack samples should share storage with their original");
    }
    auto& changed = levels.front();
    changed.attackRightClip->boneFrames[0][3].y += 1;
    require(changed.attackRightClip->boneFrames != base.attackRightClip->boneFrames &&
            levels.back().attackRightClip->boneFrames == base.attackRightClip->boneFrames,
            "Editing one level must leave the other poses intact");
    require(viewer::loadZombieLods(path, changed).empty(),
            "A mismatched attack pose must reject the mesh levels before sharing");
}

void testLocomotionClips(Files& files) {
    Fixture fixture;
    fixture.track("idle", 0, "translation", {0, 1}, {0, 0, 0, 0, 0, 0});
    const auto idle = fixture.document["animations"][0];
    fixture.document["animations"] = Json::array();
    fixture.track("Zombie@walk_64f", 0, "translation", {0, 1}, {0, 1, 0, 0, 3, 0});
    const auto walk = fixture.document["animations"][0];
    fixture.document["animations"] = Json::array();
    fixture.track("Zombie@running_58f", 0, "translation", {0, 2}, {0, 5, 0, 0, 9, 0});
    const auto run = fixture.document["animations"][0];
    fixture.document["animations"] = Json::array({idle, walk, run});
    const auto model = viewer::loadZombieModel(files.write("locomotion", fixture));
    require(model.walkClip && model.runClip, "Both authored locomotion clips must load");
    require(model.walkClip->firstFrame == 30 && model.runClip->firstFrame == 60 && model.totalFrameCount() == 120,
            "Different-duration clips must occupy disjoint contiguous frame ranges");
    require(model.animation[0].frames.size() == 360, "All three clips must share one vertex animation buffer");
    const auto pose = viewer::sampleAnimatedPose(model, 0.25, 0, &*model.walkClip);
    require(near(pose[0][3].y, 1.5f), "Locomotion skeleton sampling must match the authored translation");
    require(near(model.animation[0].frames[30 * 3].position.y, 1), "Walk must follow idle in the vertex buffer");
    require(near(model.animation[0].frames[60 * 3].position.y, 5), "Run must follow walk in the vertex buffer");
    auto left = walk; left["name"] = "Zombie@attack_left_70f";
    auto right = run; right["name"] = "Zombie@attack_right_70f";
    fixture.document["animations"] = Json::array({idle, walk, run, left, right});
    const auto attackPath = files.write("attacks", fixture);
    const auto attacks = viewer::loadZombieModel(attackPath);
    require(attacks.attackLeftClip && attacks.attackRightClip && !attacks.attackLeftClip->loop && !attacks.attackRightClip->loop,
        "Authored attacks must load as non-looping clips");
    require(attacks.attackLeftClip->frameCount == 31 && attacks.attackRightClip->frameCount == 61 &&
            attacks.attackLeftClip->firstFrame == 120 && attacks.attackRightClip->firstFrame == 151 &&
            attacks.totalFrameCount() == 212,
        "Attack clips must retain their final frame and occupy separate shared-buffer ranges");
    const auto endpoint = viewer::sampleAnimatedPose(attacks, 100, .8f, &*attacks.attackLeftClip);
    require(near(endpoint[0][3].y, 3), "Attack endpoint wrapped or used the random locomotion phase");
    require(near(attacks.animation[0].frames[(151 - 1) * 3].position.y, 3),
        "Baked attack vertices omitted the exact final pose");
    const auto rig = viewer::loadZombieRig(attackPath, false, {attacks.model.boundsMin, attacks.model.boundsMax});
    require(rig.animation.at(0).frames.capacity() == 0 && rig.boneFrames == attacks.boneFrames &&
            rig.totalFrameCount() == attacks.totalFrameCount() &&
            rig.walkClip && rig.walkClip->boneFrames == attacks.walkClip->boneFrames &&
            rig.runClip && rig.runClip->boneFrames == attacks.runClip->boneFrames &&
            rig.attackLeftClip && rig.attackRightClip && rig.attackLeftClip->firstFrame == 120 &&
            rig.attackRightClip->firstFrame == 151 && !rig.attackRightClip->loop &&
            viewer::sampleAnimatedPose(rig, 100, .8f, &*rig.attackLeftClip) == endpoint,
            "Prepared animation must retain full-precision gameplay poses without CPU vertex frames");
    testSharedLodPoses(attackPath, attacks);

    auto attack = left;
    attack["name"] = "Attack";
    fixture.document["animations"] = Json::array({idle, walk, attack});
    bool missingRun = false;
    try { (void)viewer::loadDogModel(files.write("dog-without-run", fixture)); }
    catch (const std::runtime_error& e) { missingRun = std::string(e.what()).find("run clip") != std::string::npos; }
    require(missingRun, "A dog missing its run clip must fail at load time");

    fixture.document["animations"] = Json::array({idle});
    const auto idleOnly = viewer::loadZombieModel(files.write("idle-only", fixture));
    require(!idleOnly.walkClip && !idleOnly.runClip, "Idle-only custom assets must still load");
    fixture.document["animations"] = Json::array({idle, walk, walk});
    bool rejected = false;
    try { (void)viewer::loadZombieModel(files.write("ambiguous-walk", fixture)); }
    catch (const std::runtime_error& error) { rejected = std::string(error.what()).find("Multiple locomotion") != std::string::npos; }
    require(rejected, "Ambiguous authored locomotion must fail explicitly");
}

void testValidation(Files& files) {
    Fixture missing;
    expectError(files.write("missing", missing), "No animation containing 'idle'");
    Fixture fixture;
    fixture.track("Idle_A", 0, "translation", {0, 1}, {0, 0, 0, 0, 1, 0});
    fixture.document["animations"].push_back(fixture.document["animations"][0]);
    fixture.document["animations"][1]["name"] = "Idle_B";
    const auto path = files.write("ambiguous", fixture);
    expectError(path, "Multiple idle animations");
    require(viewer::loadIdleModel(path, "idle_b").clipName == "Idle_B", "Exact clip override must disambiguate");
    expectError(path, "clip not found", "walk");
    fixture.document["animations"][0]["name"] = "idle2_alert";
    fixture.document["animations"][1]["name"] = "Idle";
    require(viewer::loadIdleModel(files.write("preferred-idle", fixture)).clipName == "Idle",
        "Exact idle must be preferred over named idle variants");
    fixture.document["animations"][1]["name"] = "Armature|Idle";
    require(viewer::loadIdleModel(files.write("prefixed-idle", fixture)).clipName == "Armature|Idle",
        "An exporter-prefixed idle token must be preferred over variants");

    Fixture malformed;
    malformed.track("idle", 0, "translation", {0, 1}, {0, 0, 0, 0, 1, 0});
    auto bad = malformed;
    const int input = bad.document["animations"][0]["samplers"][0]["input"];
    const int inputView = bad.document["accessors"][input]["bufferView"];
    bad.document["bufferViews"][inputView]["byteLength"] = 4;
    expectError(files.write("truncated-keys", bad), "beyond its bufferView");
    bad = malformed;
    bad.document["animations"][0]["channels"][0]["target"]["path"] = "weights";
    expectError(files.write("morph", bad), "Unsupported animation channel");
    bad = malformed;
    bad.document["animations"][0]["channels"].push_back(bad.document["animations"][0]["channels"][0]);
    expectError(files.write("duplicate-channel", bad), "Duplicate animation target");
    bad = malformed;
    bad.document["animations"][0]["samplers"][0]["interpolation"] = "BEZIER";
    expectError(files.write("bad-interpolation", bad), "Unsupported animation interpolation");
    Fixture times;
    times.track("idle", 0, "translation", {1, 1}, {0, 0, 0, 0, 1, 0});
    expectError(files.write("duplicate-time", times), "strictly increasing");

    Fixture manyBones;
    // 2400 nodes at 3600 frames would need over 512 MiB for bone matrices
    // alone. Reject the small input fixture before allocating the baked output.
    while (manyBones.document["nodes"].size() < 2400)
        manyBones.document["nodes"].push_back(Json::object());
    manyBones.track("idle", 0, "translation", {0, 120}, {0, 0, 0, 0, 1, 0});
    expectError(files.write("too-many-bone-samples", manyBones), "512 MiB memory limit");
}
}  // namespace

int main(int argc, char** argv) {
    try {
        Files files;
        testSkinAndHierarchy(files);
        testPoseSampling(files);
        testSharedFrameTiming();
        testInterpolation(files);
        testValidation(files);
        testUploadFormats();
        testLocomotionClips(files);
        if (argc > 1) {
            const auto model = viewer::loadIdleModel(argv[1], argc > 2 ? argv[2] : "");
            std::size_t vertices = 0;
            for (const auto& primitive : model.model.primitives) vertices += primitive.vertices.size();
            float maximumDisplacement = 0;
            for (std::size_t p = 0; p < model.animation.size(); ++p) {
                const auto count = model.model.primitives[p].vertices.size();
                for (std::size_t frame = 1; frame < model.frameCount; ++frame) {
                    for (std::size_t v = 0; v < count; ++v) maximumDisplacement = std::max(maximumDisplacement,
                        glm::length(glm::vec3(vertex(model, frame, v, p).position - vertex(model, 0, v, p).position)));
                }
            }
            std::cout << "Loaded " << model.clipName << ": " << model.frameCount << " frames, " << model.duration
                      << " s, " << vertices << " vertices, height " << model.model.boundsMax.y - model.model.boundsMin.y
                      << " m, maximum vertex displacement " << maximumDisplacement << " m\n";
        }
        std::cout << "Animated model tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
