#include "vehicle_appearance.hpp"

namespace viewer {
const VehicleAppearance* vehicleAppearance(std::string_view id) {
    // Includes opaque atlas windows as well as dedicated glass materials.
    static const struct {
        std::string_view id;
        VehicleAppearance fit;
    } bodies[] = {
        {"volkswagen_golf_mk1_1983", {{.21f, .615f, -.76f, 1.52f},
            {.67f, .105f, .087f, .033f}, {.59f, .105f, .027f, .022f}, 1.78f}},
        {"toyota_corolla_1999", {{.23f, .705f, -.79f, 1.86f},
            {.675f, .018f, .046f, .054f}, {.673f, .159f, .033f, .036f}, 1.93f}},
        {"volkswagen_golf_v_2006", {{.455f, .985f, -.8f, 1.88f},
            {.685f, .365f, .105f, .065f}, {.571f, .362f, .033f, .026f}, 1.84f}},
        {"mercedes_benz_s_500_1995", {{.205f, .73f, -1.035f, 1.77f},
            {.745f, -.007f, .128f, .034f}, {.745f, -.09f, .064f, .023f}, 2.4f}},
        {"volvo_v70", {{.35f, .8f, -.94f, 2.29f},
            {.841f, .184f, .033f, .084f}, {.84f, .294f, .03f, .041f}, 2.22f}},
        {"suzuki_grand_vitara_2000", {{.4f, .9f, -.91f, 1.825f},
            {.718f, .211f, .041f, .078f}, {.717f, .082f, .03f, .022f}, 1.77f}},
        {"ford_focus_2005", {{.385f, .87f, -1.1f, 2.18f},
            {.654f, .331f, .039f, .106f}, {.653f, .157f, .034f, .032f}, 2.06f}},
        {"lada_2107", {{.235f, .66f, -.961f, 1.29f},
            {.62f, .063f, .151f, .039f}, {.535f, -.046f, .078f, .043f}, 1.98f}},
        {"opel_astra_2008", {{.275f, .645f, -.94f, 1.87f},
            {.625f, .101f, .085f, .044f}, {.548f, .06f, .026f, .018f}, 1.77f}},
        {"opel_corsa_b", {{.26f, .68f, -.796f, 1.51f},
            {.624f, .151f, .034f, .032f}, {.602f, .092f, .018f, .013f}, 1.52f}},
        // The three 126p bodies sit slightly to the right of their pivots.
        {"fiat_126p_maluch_basic", {{.235f, .675f, -.85f, 1.045f},
            {.567f, -.104f, .048f, .038f}, {.567f, -.159f, .038f, .017f}, 1.36f, .034f}},
        {"fiat_126p_maluch_flat", {{.235f, .675f, -.85f, 1.045f},
            {.561f, -.11f, .048f, .038f}, {.561f, -.165f, .038f, .017f}, 1.35f, .033f}},
        {"fiat_126p_maluch_tuned", {{.26f, .716f, -.86f, 1.04f},
            {.57f, -.066f, .05f, .04f}, {.57f, -.127f, .037f, .017f}, 1.39f, .029f}},
        {"volkswagen_passat_b8", {{.352f, .743f, -1.045f, 1.86f},
            {.617f, .235f, .083f, .033f}, {.471f, .252f, .043f, .019f}, 2.01f}},
        {"suzuki_swift_2024", {{.355f, .72f, -.926f, 1.73f},
            {.65f, .148f, .106f, .032f}, {.64f, .218f, .094f, .018f}, 1.62f}},
        {"skoda_octavia_2001", {{.29f, .715f, -.974f, 1.859f},
            {.614f, .216f, .072f, .045f}, {.604f, .102f, .083f, .024f}, 1.94f}},
        {"japanese_kei_truck_1990s", {{.468f, .938f, -1.55f, -.55f},
            {.493f, -.264f, .078f, .043f}, {.44f, -.276f, .03f, .03f}, 1.51f}},
        {"ural_4320", {{1.37f, 1.905f, -2.16f, -.95f},
            {.986f, .565f, .088f, .052f}, {1.123f, .565f, .046f, .043f}, 3.43f}},
    };
    for (const auto& body : bodies) if (body.id == id) return &body.fit;
    return nullptr;
}
}
