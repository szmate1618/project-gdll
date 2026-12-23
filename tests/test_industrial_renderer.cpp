#include "industrial_fixture.hpp"
#include "interior_furnished_preview.hpp"

int main(int argc,char** argv) {
    if (!glfwInit()) return 77;
    glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE); glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3); glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);
    auto* window=glfwCreateWindow(1100,850,"Garage, workshop and warehouse validation",nullptr,nullptr);
    if (!window) { glfwTerminate(); return 77; }
    glfwMakeContextCurrent(window); int result=0;
    try {
        viewer::initializeOpenGL(); const std::filesystem::path prefix=argc>1 ? argv[1] : "";
        if (!prefix.empty() && !prefix.parent_path().empty()) std::filesystem::create_directories(prefix.parent_path());
        using Kind=viewer::HouseFloorplan::IndustrialKind;
        const std::array<std::pair<const char*,Kind>,3> profiles{{
            {"garage",Kind::Garage},{"workshop",Kind::Workshop},{"warehouse",Kind::Warehouse}}};
        for (const auto& [name,kind]:profiles) {
            if (argc>4 && name!=std::string(argv[4])) continue;
            const viewer::Model::BuildingUse use=kind==Kind::Workshop ?
                viewer::Model::BuildingUse{"yes","1",{{"shop","car_repair"}}} :
                viewer::Model::BuildingUse{name,"1",{}};
            auto model=argc>3 ? interior_preview::buildingModel(argv[2],argv[3]) :
                industrial_fixture::building(kind==Kind::Garage ? 8 : 16,kind==Kind::Garage ? 10 : 20,glm::mat4(1),use);
            const auto destination=prefix.empty() ? prefix : std::filesystem::path(prefix.string()+"-"+name);
            interior_preview::captureFurnishedInterior(destination,std::move(model),kind,argc<=3 && kind==Kind::Warehouse);
        }
    } catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; result=1; }
    glfwDestroyWindow(window); glfwTerminate(); return result;
}
