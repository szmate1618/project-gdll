#include "material_programs.hpp"
#include "shader_program.hpp"

namespace viewer {
namespace {
const std::string buildingDefines = "#define PACKED_BUILDINGS 1";
const std::string townDefines = buildingDefines + "\n#define TOWN_GEOMETRY 1\n#define ZOMBIE_WOUNDS 0";
const std::string daylightDefines = townDefines + "\n#define TOWN_DAYLIGHT 1";
}

MaterialPrograms::MaterialPrograms(bool plain) : plain_(plain) {}

MaterialPrograms::Program::~Program() {
    if (id) glDeleteProgram(id);
}

void MaterialPrograms::load(Program& program, const std::filesystem::path& directory, const std::string& defines) {
    program.id = createShaderProgram(directory / "basic.vert", directory / "basic.frag",
                                     plain_ ? defines + "\n#define COSMETICS_OFF" : defines);
    program.uniforms = BasicShaderUniforms(program.id);
}

std::string MaterialPrograms::terrainDefines() {
    return daylightDefines + "\n#define OPAQUE_TERRAIN 1";
}

void MaterialPrograms::loadScene(const std::filesystem::path& directory, bool hasTown, bool hasBuildings, bool hasTerrain) {
    load(general, directory, buildingDefines + "\n#define VEHICLE_BODY\n#define PROP_HIGHLIGHTS");
    propHighlights = glGetUniformLocation(general.id, "uPropHighlights");
    load(town, directory, townDefines);
    if (hasTown) load(daylightTown, directory, daylightDefines);
    if (hasBuildings) load(buildings, directory, daylightDefines + "\n#define TOWN_BUILDINGS 1");
    if (hasTerrain) load(terrain, directory, terrainDefines());
}

void MaterialPrograms::loadVehicles(const std::filesystem::path& directory) {
    load(vehicles, directory,
         "#define VEHICLE_BODY 1\n#define SOLID_VEHICLE 1\n#define TOWN_DAYLIGHT 1\n#define ZOMBIE_WOUNDS 0");
}

} // namespace viewer
