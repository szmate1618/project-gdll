#include "streetlight_layer.hpp"
#include "file_fingerprint.hpp"

#include <json.hpp>
#include <cmath>
#include <fstream>
#include <stdexcept>
#include <unordered_set>

namespace viewer {
namespace {
using Json = nlohmann::json;

template<int N>
glm::vec<N, float> coordinates(const Json& values) {
    if (!values.is_array() || values.size() != N) throw std::runtime_error("Invalid streetlight coordinates");
    glm::vec<N, float> result(0.f);
    for (int i = 0; i < N; ++i) {
        result[i] = values.at(i).get<float>();
        if (!std::isfinite(result[i]) || std::abs(result[i]) > 1e7f)
            throw std::runtime_error("Streetlight outside finite metre range");
    }
    return result;
}
} // namespace

std::vector<Streetlight> loadStreetlights(const std::filesystem::path& poles) {
    const auto path = poles.parent_path() / "streetlights.instances.json";
    try {
        std::ifstream stream(path);
        if (!stream) throw std::runtime_error("Missing streetlight layer");
        const auto data = Json::parse(stream);
        if (data.at("schema") != "godollo.streetlights" || data.at("version") != 1)
            throw std::runtime_error("Unknown streetlight format");
        if (data.at("poles_sha256") != fileSha256(poles))
            throw std::runtime_error("Streetlights do not match the pole manifest");
        const float radius = data.at("pool_radius").get<float>();
        const auto& lamps = data.at("lamps");
        if (!(radius > 0 && radius <= 50) || !lamps.is_array())
            throw std::runtime_error("Invalid streetlight layer");
        std::vector<Streetlight> result;
        std::unordered_set<std::string> ids;
        for (const auto& entry : lamps) {
            const auto id = entry.at("id").get<std::string>();
            const auto& pool = entry.at("pool");
            Streetlight lamp{coordinates<3>(entry.at("bulb")), coordinates<2>(entry.at("center")),
                             radius, entry.at("phase").get<float>(), entry.at("flicker").get<bool>(), {}};
            if (id.empty() || !ids.insert(id).second || !(lamp.phase >= 0 && lamp.phase < 1) ||
                !pool.is_array() || pool.size() % 3 != 0)
                throw std::runtime_error("Invalid streetlight or pool triangles");
            for (const auto& vertex : pool) lamp.pool.push_back(coordinates<3>(vertex));
            result.push_back(std::move(lamp));
        }
        return result;
    } catch (const std::exception& error) {
        throw std::runtime_error(path.string() + ": " + error.what());
    }
}

} // namespace viewer
