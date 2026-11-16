#include "shop_fixture.hpp"
#include "interior_furnished_preview.hpp"

int main(int argc,char** argv) {
    if (!glfwInit()) return 77;
    glfwWindowHint(GLFW_VISIBLE,GLFW_FALSE); glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR,3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR,3); glfwWindowHint(GLFW_OPENGL_PROFILE,GLFW_OPENGL_CORE_PROFILE);
    auto* window=glfwCreateWindow(1100,850,"Shop interior validation",nullptr,nullptr);
    if (!window) { glfwTerminate(); return 77; }
    glfwMakeContextCurrent(window); int result=0;
    try {
        viewer::initializeOpenGL(); const std::filesystem::path prefix=argc>1 ? argv[1] : "";
        if (!prefix.empty() && !prefix.parent_path().empty()) std::filesystem::create_directories(prefix.parent_path());
        interior_preview::captureFurnishedInterior(prefix,argc>3 ? interior_preview::buildingModel(argv[2],argv[3]) : shop_fixture::shop());
    } catch (const std::exception& error) { std::cerr<<error.what()<<'\n'; result=1; }
    glfwDestroyWindow(window); glfwTerminate(); return result;
}
