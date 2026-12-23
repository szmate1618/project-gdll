#include "prepared_map.hpp"
#include <iostream>

int main(int argc, char** argv) {
    if (argc != 3) {
        std::cerr << "Usage: prepare_map INPUT.glb NEW_OUTPUT.gdmap\n";
        return 2;
    }
    try {
        viewer::bakeSceneMap(argv[1], argv[2]);
    } catch (const std::exception& e) {
        std::cerr << "Map preparation failed: " << e.what() << '\n';
        return 1;
    }
    return 0;
}
