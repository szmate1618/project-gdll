#include "vehicle_config.hpp"
#include <toml++/toml.hpp>
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace viewer {
namespace {
template<class T> T required(const toml::table& table, const char* key) {
    auto value = table[key].value<T>();
    if (!value) throw std::runtime_error(std::string("Missing or invalid vehicle field: ") + key);
    return *value;
}
glm::vec3 vector(const toml::table& table, const char* key) {
    const auto* a = table[key].as_array();
    if (!a || a->size() != 3) throw std::runtime_error(std::string("Expected three coordinates: ") + key);
    glm::vec3 result;
    for (std::size_t i = 0; i < 3; ++i) {
        const auto value = (*a)[i].value<double>();
        if (!value || !std::isfinite(*value) || std::abs(*value) > 20)
            throw std::runtime_error(std::string("Invalid vehicle coordinate: ") + key);
        result[static_cast<int>(i)] = static_cast<float>(*value);
    }
    return result;
}
}
void validateVehicleConfig(const VehicleConfig& c) {
    if (c.driveLayout != VehicleDriveLayout::Front && c.driveLayout != VehicleDriveLayout::Rear &&
        c.driveLayout != VehicleDriveLayout::All)
        throw std::runtime_error("Invalid vehicle drive layout");
    if (c.id.empty() || c.name.empty() || c.name.size() > 100 || !std::isfinite(c.weightKg) ||
        c.weightKg <= 100 || c.weightKg > 20000 || c.seats.empty() || c.seats.size() > maxVehicleSeats)
        throw std::runtime_error("Invalid vehicle name, weight or seat count");
    for (int axis = 0; axis < 3; ++axis)
        if (!std::isfinite(c.dimensions[axis]) || c.dimensions[axis] < .5f || c.dimensions[axis] > 10)
            throw std::runtime_error("Invalid vehicle dimensions");
    if (c.bodyWidth && (!std::isfinite(*c.bodyWidth) || *c.bodyWidth < .5f || *c.bodyWidth > c.dimensions.x))
        throw std::runtime_error("Body width must be positive and fit inside the full vehicle width");
    if (c.chassisHalfHeight && (!std::isfinite(*c.chassisHalfHeight) || *c.chassisHalfHeight <= 0 ||
        *c.chassisHalfHeight > vehiclePivotHeight || *c.chassisHalfHeight > c.dimensions.y - vehiclePivotHeight))
        throw std::runtime_error("Chassis inertia half-height must fit inside the vehicle dimensions");
    if (c.cabin) {
        const auto minimum = c.cabin->center - c.cabin->halfExtents;
        const auto maximum = c.cabin->center + c.cabin->halfExtents;
        const glm::vec3 lower(-c.dimensions.x / 2, -vehiclePivotHeight, -c.dimensions.z / 2);
        const glm::vec3 upper(c.dimensions.x / 2, c.dimensions.y - vehiclePivotHeight, c.dimensions.z / 2);
        for (int axis = 0; axis < 3; ++axis)
            if (!std::isfinite(c.cabin->center[axis]) || !std::isfinite(c.cabin->halfExtents[axis]) ||
                c.cabin->halfExtents[axis] <= 0 || minimum[axis] < lower[axis] - .001f ||
                maximum[axis] > upper[axis] + .001f)
                throw std::runtime_error("Cabin must fit inside the vehicle dimensions");
    }
    if (!std::isfinite(c.tireRadius) || c.tireRadius < .1f || c.tireRadius > 1 ||
        !std::isfinite(c.tireWidth) || c.tireWidth < .05f || c.tireWidth > .6f)
        throw std::runtime_error("Invalid tire dimensions");
    if (!std::isfinite(c.wheelMassKg) || c.wheelMassKg <= 0 || 4 * c.wheelMassKg >= c.weightKg)
        throw std::runtime_error("Physical wheel mass must be positive and leave a positive chassis mass");
    for (auto v : {c.wheels[0],c.wheels[1],c.wheels[2],c.wheels[3],c.headlights[0],c.headlights[1]})
        for (int axis = 0; axis < 3; ++axis)
            if (!std::isfinite(v[axis]) || std::abs(v[axis]) > 20)
                throw std::runtime_error("Invalid wheel or headlight position");
    for (std::size_t i = 0; i < 4; ++i)
        if ((i % 2 == 0 ? c.wheels[i].x >= 0 : c.wheels[i].x <= 0) ||
            (i < 2 ? c.wheels[i].z >= 0 : c.wheels[i].z <= 0))
            throw std::runtime_error("Wheels must be ordered front-left, front-right, rear-left, rear-right");
    const auto& s = c.suspension;
    const auto within = [](float v, float low, float high) { return std::isfinite(v) && v >= low && v <= high; };
    const auto& water = c.water;
    if (!within(water.airVolumeM3, 0, .003f*c.weightKg) || !within(water.frontFraction, .25f, .75f) ||
        !within(water.fillSeconds, 1, 600) || !within(water.drainSeconds, 1, 600) ||
        !within(water.damageLeak, 0, 10))
        throw std::runtime_error("Invalid vehicle water displacement or flood rates");
    if (water.intake && (!within(water.intake->x, -.5f*c.dimensions.x, .5f*c.dimensions.x) ||
                         !within(water.intake->y, -vehiclePivotHeight, c.dimensions.y-vehiclePivotHeight) ||
                         !within(water.intake->z, -.5f*c.dimensions.z, .5f*c.dimensions.z)))
        throw std::runtime_error("Invalid vehicle intake position");
    if (!within(s.frontFrequencyHz, .8f, 3.5f) || !within(s.rearFrequencyHz, .8f, 3.5f) ||
        !within(s.frontDampingRatio, .2f, 1.5f) || !within(s.rearDampingRatio, .2f, 1.5f) ||
        !within(s.compressionTravel, .03f, .3f) || !within(s.droopTravel, .03f, .3f) ||
        !within(s.centerOfMassHeight, .2f, std::min(1.2f, c.dimensions.y)) ||
        !within(s.frontWeightFraction, .25f, .75f))
        throw std::runtime_error("Invalid vehicle suspension, center of mass or weight distribution");
    const auto& e = c.engine;
    const auto& t = c.transmission;
    if (!within(e.idleRpm, 500, 1500) || !within(e.redlineRpm, 2000, 9000) ||
        !within(e.launchRpm, e.idleRpm, e.redlineRpm * .7f) || !within(e.engineBrakeNm, 0, 1000) ||
        e.torqueCurve.size() < 2 || e.torqueCurve.size() > 16)
        throw std::runtime_error("Invalid vehicle engine settings");
    float previousRpm = -1; bool hasTorque = false;
    for (const auto point : e.torqueCurve) {
        if (!within(point.rpm, 0, 10000) || point.rpm <= previousRpm || !within(point.torqueNm, 0, 1500))
            throw std::runtime_error("Engine torque points must have increasing RPM and finite nonnegative torque");
        previousRpm = point.rpm; hasTorque |= point.torqueNm > 0;
    }
    if (!hasTorque || e.torqueCurve.front().rpm > e.idleRpm || e.torqueCurve.back().rpm < e.redlineRpm)
        throw std::runtime_error("Engine torque curve must span idle through redline");
    if (t.forwardRatios.empty() || t.forwardRatios.size() > 8 || !within(t.reverseRatio, 1, 10) ||
        !within(t.finalDrive, 1.5f, 12) || !within(t.shiftSeconds, .1f, 1) ||
        !within(t.downshiftRpm, e.idleRpm + 200, e.redlineRpm * .6f) ||
        !within(t.upshiftRpm, t.downshiftRpm + 500, e.redlineRpm) ||
        !within(t.reverseMaxRpm, e.idleRpm + 300, e.redlineRpm))
        throw std::runtime_error("Invalid vehicle transmission settings");
    float previousRatio = 11;
    for (const float ratio : t.forwardRatios) {
        if (!within(ratio, .2f, 10) || ratio >= previousRatio)
            throw std::runtime_error("Forward gear ratios must be positive and strictly decreasing");
        previousRatio = ratio;
    }
    if (!within(c.dragAreaM2, 0, 10) || !within(c.rollingResistance, 0, .05f))
        throw std::runtime_error("Invalid vehicle road-load settings");
    if (!std::isfinite(c.serviceBrakeTorqueNm) || c.serviceBrakeTorqueNm <= 0 || c.serviceBrakeTorqueNm > 20000)
        throw std::runtime_error("Invalid per-wheel service-brake torque");
    for (std::size_t i = 0; i < c.seats.size(); ++i) {
        const auto& s = c.seats[i];
        for (auto v : {s.eyePosition, s.entryPosition, s.exitPosition})
            for (int axis = 0; axis < 3; ++axis)
                if (!std::isfinite(v[axis]) || std::abs(v[axis]) > 20)
                    throw std::runtime_error("Invalid vehicle seat coordinate");
        if (!std::isfinite(s.entryRadius) || s.entryRadius <= 0 || s.entryRadius > 5 ||
            (i % 2 == 0 ? s.eyePosition.x >= 0 : s.eyePosition.x <= 0) ||
            (i < 2 ? s.eyePosition.z >= 0 : s.eyePosition.z <= 0))
            throw std::runtime_error("Seats must be ordered front-left, front-right, rear-left, rear-right");
    }
}
VehicleConfig loadVehicleConfig(const std::filesystem::path& path) {
    try {
        const auto table = toml::parse_file(path.u8string());
        VehicleConfig c;
        c.id = path.stem().string(); c.name = required<std::string>(table, "name");
        c.weightKg = static_cast<float>(required<double>(table, "weight_kg"));
        if (table.contains("drivetrain")) {
            const auto* drivetrain = table["drivetrain"].as_table();
            if (!drivetrain) throw std::runtime_error("Expected [drivetrain] table");
            const auto layout = required<std::string>(*drivetrain, "layout");
            if (layout == "fwd") c.driveLayout = VehicleDriveLayout::Front;
            else if (layout == "rwd") c.driveLayout = VehicleDriveLayout::Rear;
            else if (layout == "awd") c.driveLayout = VehicleDriveLayout::All;
            else throw std::runtime_error("Drive layout must be fwd, rwd or awd");
        }
        const auto optionalTable = [&](const char* name) -> const toml::table* {
            if (!table.contains(name)) return nullptr;
            const auto* result = table[name].as_table();
            if (!result) throw std::runtime_error(std::string("Expected table: ") + name);
            return result;
        };
        const auto read = [&](const toml::table& section, const char* key, float& value) {
            if (section.contains(key)) value = static_cast<float>(required<double>(section, key));
        };
        if (const auto* water = optionalTable("water")) {
            auto& w = c.water;
            read(*water, "air_volume_m3", w.airVolumeM3);
            read(*water, "front_fraction", w.frontFraction);
            read(*water, "fill_seconds", w.fillSeconds);
            read(*water, "drain_seconds", w.drainSeconds);
            read(*water, "damage_leak", w.damageLeak);
            if (water->contains("intake")) w.intake = vector(*water, "intake");
        }
        if (const auto* engine = optionalTable("engine")) {
            auto& e = c.engine;
            read(*engine, "idle_rpm", e.idleRpm); read(*engine, "redline_rpm", e.redlineRpm);
            read(*engine, "launch_rpm", e.launchRpm); read(*engine, "engine_brake_nm", e.engineBrakeNm);
            if (engine->contains("torque_curve")) {
                const auto* points = (*engine)["torque_curve"].as_array();
                if (!points) throw std::runtime_error("Expected torque_curve array");
                e.torqueCurve.clear();
                for (const auto& node : *points) {
                    const auto* pair = node.as_array();
                    if (!pair || pair->size() != 2 || !(*pair)[0].is_number() || !(*pair)[1].is_number())
                        throw std::runtime_error("Torque points must be [rpm, torque_nm] pairs");
                    e.torqueCurve.push_back({float(*(*pair)[0].value<double>()), float(*(*pair)[1].value<double>())});
                }
            }
        }
        if (const auto* transmission = optionalTable("transmission")) {
            auto& t = c.transmission;
            read(*transmission, "reverse_ratio", t.reverseRatio); read(*transmission, "final_drive", t.finalDrive);
            read(*transmission, "upshift_rpm", t.upshiftRpm); read(*transmission, "downshift_rpm", t.downshiftRpm);
            read(*transmission, "shift_seconds", t.shiftSeconds); read(*transmission, "reverse_max_rpm", t.reverseMaxRpm);
            if (transmission->contains("forward_ratios")) {
                const auto* ratios = (*transmission)["forward_ratios"].as_array();
                if (!ratios) throw std::runtime_error("Expected forward_ratios array");
                t.forwardRatios.clear();
                for (const auto& ratio : *ratios) {
                    const auto value = ratio.value<double>();
                    if (!value) throw std::runtime_error("Gear ratios must be numeric");
                    t.forwardRatios.push_back(static_cast<float>(*value));
                }
            }
        }
        if (const auto* resistance = optionalTable("resistance")) {
            read(*resistance, "drag_area_m2", c.dragAreaM2); read(*resistance, "rolling_coefficient", c.rollingResistance);
        }
        if (const auto* brakes = optionalTable("brakes")) read(*brakes, "torque_nm", c.serviceBrakeTorqueNm);
        if (const auto* chassis = optionalTable("chassis"))
            c.chassisHalfHeight = static_cast<float>(required<double>(*chassis, "half_height_m"));
        const auto* wheels = table["wheels"].as_table();
        const auto* lights = table["headlights"].as_table();
        if (!wheels || !lights) throw std::runtime_error("Expected [wheels] and [headlights] tables");
        read(*wheels, "mass_kg", c.wheelMassKg);
        if (table.contains("dimensions")) {
            const auto* dimensions = table["dimensions"].as_table();
            if (!dimensions) throw std::runtime_error("Expected [dimensions] table");
            c.dimensions = {required<double>(*dimensions,"width_m"), required<double>(*dimensions,"height_m"),
                            required<double>(*dimensions,"length_m")};
            if (dimensions->contains("body_width_m")) c.bodyWidth = static_cast<float>(required<double>(*dimensions,"body_width_m"));
            c.tireRadius = static_cast<float>(required<double>(*wheels,"radius_m"));
            c.tireWidth = static_cast<float>(required<double>(*wheels,"width_m"));
        }
        const char* wheelNames[]{"front_left","front_right","rear_left","rear_right"};
        if (table.contains("cabin")) {
            const auto* cabin = table["cabin"].as_table();
            if (!cabin) throw std::runtime_error("Expected [cabin] table");
            c.cabin = VehicleCabinConfig{vector(*cabin,"center"), vector(*cabin,"half_extents")};
        }
        for (std::size_t i=0;i<4;++i) c.wheels[i]=vector(*wheels,wheelNames[i]);
        if (table.contains("suspension")) {
            const auto* suspension = table["suspension"].as_table();
            if (!suspension) throw std::runtime_error("Expected [suspension] table");
            auto& s = c.suspension;
            // Missing fields use the shared road-car defaults; present fields must be numeric.
            const auto read = [&](const char* key, float& value) {
                if (suspension->contains(key)) value = static_cast<float>(required<double>(*suspension, key));
            };
            read("front_frequency_hz", s.frontFrequencyHz); read("rear_frequency_hz", s.rearFrequencyHz);
            read("front_damping_ratio", s.frontDampingRatio); read("rear_damping_ratio", s.rearDampingRatio);
            read("compression_travel_m", s.compressionTravel); read("droop_travel_m", s.droopTravel);
            read("center_of_mass_height_m", s.centerOfMassHeight); read("front_weight_fraction", s.frontWeightFraction);
        }
        c.headlights={vector(*lights,"left"),vector(*lights,"right")};
        const auto count = required<std::int64_t>(table, "seat_count");
        const auto* seats = table["seats"].as_array();
        if (count < 1 || count > static_cast<std::int64_t>(maxVehicleSeats) || !seats ||
            seats->size() != static_cast<std::size_t>(count))
            throw std::runtime_error("seat_count must match one to four [[seats]] tables");
        c.seats.clear();
        for (const auto& entry : *seats) {
            const auto* seat = entry.as_table();
            if (!seat) throw std::runtime_error("Expected [[seats]] table");
            c.seats.push_back({vector(*seat,"eye_position"), vector(*seat,"entry_position"),
                              vector(*seat,"exit_position"), static_cast<float>(required<double>(*seat,"entry_radius"))});
        }
        validateVehicleConfig(c);
        return c;
    } catch (const std::exception& e) {
        throw std::runtime_error(path.string() + ": " + e.what());
    }
}
std::vector<std::filesystem::path> vehicleConfigFiles(const std::filesystem::path& directory) {
    std::vector<std::filesystem::path> files;
    for (const auto& entry : std::filesystem::directory_iterator(directory))
        if (entry.is_regular_file() && entry.path().extension() == ".toml") files.push_back(entry.path());
    std::sort(files.begin(), files.end());
    if (files.empty() || files.size() > maxVehicleTypes) throw std::runtime_error("Expected 1 to 32 vehicle configs");
    return files;
}
std::vector<VehicleConfig> loadVehicleConfigs(const std::filesystem::path& directory) {
    std::vector<VehicleConfig> result;
    for (const auto& path : vehicleConfigFiles(directory)) result.push_back(loadVehicleConfig(path));
    // Stable replicated type IDs, with the Corolla at index zero.
    const auto first = std::find_if(result.begin(), result.end(), [](const auto& c) { return c.id == "toyota_corolla_1999"; });
    if (first != result.end()) std::rotate(result.begin(), first, first + 1);
    return result;
}
const char* vehicleSeatName(std::size_t seat) {
    static constexpr const char* names[]{"driver", "front-right passenger", "rear-left passenger", "rear-right passenger"};
    if (seat >= maxVehicleSeats) throw std::out_of_range("Invalid vehicle seat");
    return names[seat];
}
} // namespace viewer
