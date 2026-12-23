#include "vehicle_appearance.hpp"

namespace viewer {
const VehicleAppearance* vehicleAppearance(std::string_view id) {
    // Includes opaque atlas windows as well as dedicated glass materials.
    static const struct {
        std::string_view id;
        VehicleAppearance fit;
    } bodies[] = {
        {"volkswagen_golf_mk1_1983", {{.224f, .649f, -.76f, 1.52f},
            {.667f, .114f, .087f, .035f}, {.587f, .114f, .027f, .023f}, 1.78f}},
        {"toyota_corolla_1999", {{.205f, .641f, -.79f, 1.86f},
            {.75f, .011f, .051f, .05f}, {.748f, .14f, .037f, .033f}, 1.93f}},
        {"volkswagen_golf_v_2006", {{.368f, .772f, -.8f, 1.88f},
            {.645f, .299f, .099f, .05f}, {.537f, .297f, .031f, .02f}, 1.84f}},
        {"mercedes_benz_s_500_1995", {{.211f, .762f, -1.035f, 1.77f},
            {.784f, -.007f, .135f, .034f}, {.784f, -.09f, .067f, .023f}, 2.4f}},
        {"volvo_v70", {{.312f, .705f, -.941f, 2.293f},
            {.826f, .166f, .032f, .073f}, {.825f, .263f, .029f, .036f}, 2.223f}},
        {"suzuki_grand_vitara_2000", {{.453f, 1.017f, -.91f, 1.825f},
            {.808f, .24f, .046f, .088f}, {.807f, .095f, .034f, .025f}, 1.77f}},
        {"ford_focus_2005", {{.298f, .664f, -1.1f, 2.18f},
            {.786f, .257f, .047f, .08f}, {.785f, .125f, .041f, .024f}, 2.06f}},
        {"lada_2107", {{.237f, .664f, -.961f, 1.29f},
            {.541f, .064f, .132f, .039f}, {.466f, -.046f, .068f, .043f}, 1.98f}},
        {"opel_astra_2008", {{.292f, .681f, -.94f, 1.87f},
            {.63f, .11f, .086f, .046f}, {.553f, .067f, .026f, .019f}, 1.77f}},
        {"opel_corsa_b", {{.258f, .675f, -.796f, 1.51f},
            {.628f, .15f, .034f, .032f}, {.606f, .091f, .018f, .013f}, 1.52f}},
        // The three 126p bodies sit slightly to the right of their pivots.
        {"fiat_126p_maluch_basic", {{.192f, .58f, -.85f, 1.045f},
            {.513f, -.106f, .043f, .035f}, {.513f, -.159f, .034f, .017f}, 1.36f, .031f}},
        {"fiat_126p_maluch_flat", {{.197f, .591f, -.85f, 1.045f},
            {.513f, -.112f, .044f, .035f}, {.513f, -.165f, .035f, .017f}, 1.35f, .03f}},
        {"fiat_126p_maluch_tuned", {{.187f, .548f, -.86f, 1.04f},
            {.499f, -.071f, .044f, .033f}, {.499f, -.127f, .032f, .017f}, 1.39f, .025f}},
        {"volkswagen_passat_b8", {{.337f, .706f, -1.045f, 1.86f},
            {.602f, .226f, .081f, .031f}, {.46f, .242f, .042f, .018f}, 2.01f}},
        {"suzuki_swift_2024", {{.344f, .699f, -.926f, 1.73f},
            {.637f, .143f, .104f, .031f}, {.627f, .211f, .092f, .017f}, 1.62f}},
        {"skoda_octavia_2001", {{.288f, .71f, -.974f, 1.859f},
            {.594f, .214f, .07f, .045f}, {.584f, .101f, .08f, .024f}, 1.94f}},
        {"japanese_kei_truck_1990s", {{.468f, .938f, -1.55f, -.55f},
            {.493f, -.264f, .078f, .043f}, {.44f, -.276f, .03f, .03f}, 1.51f}},
        {"ural_4320", {{1.37f, 1.905f, -2.16f, -.95f},
            {.986f, .565f, .088f, .052f}, {1.123f, .565f, .046f, .043f}, 3.43f}},
    };
    for (const auto& body : bodies) if (body.id == id) return &body.fit;
    return nullptr;
}
}
