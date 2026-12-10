// Sky colors are already in display RGB. All layers share the same sightline
// so they can be composited with their original coverage after fogging.
uniform vec3 uHorizon;
uniform vec3 uSkyGround; // Layer heights to top and clear distance, then full-density optical depth per layer.
uniform vec2 uSkyHaze;   // Clear distance in meters and density per meter.

float skyTransmission(float elevation) {
    float up = max(elevation, 0.001);
    float path = 1.0 / up;
    // Integrate the ground profile from the end of the clear foreground to
    // the layer top. Below the linear ramp the density stays constant.
    float remaining = max(uSkyGround.x - up * uSkyGround.y, 0.0);
    float ramp = min(remaining, 1.0);
    float column = max(remaining - 1.0, 0.0) + 0.5 * ramp * ramp;
    // Uniform scene haze cannot extend to infinity. Model a shallow 60 m
    // column of hazy air with a maximum path of 1 km at the horizon.
    float haze = max(min(60.0 * path, 1000.0) - uSkyHaze.x, 0.0) * uSkyHaze.y;
    return exp(-(column * uSkyGround.z * path + haze));
}
