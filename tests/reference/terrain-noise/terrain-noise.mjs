/**
 * Deterministic, dependency-free terrain height function.
 *
 * Usage (JavaScript ES module):
 *   import { createTerrainNoise } from "./terrain-noise.js";
 *   const terrain = createTerrainNoise({ seed: 42, scale: 250, height: 60 });
 *   const y = terrain(x, z);
 *
 * x and z are horizontal WORLD coordinates; the return value is elevation.
 * Use the same seed, options, and world coordinates across adjacent chunks.
 * scale, height, baseHeight, x, and z use your chosen world unit.
 *
 * Options:
 *   seed        unsigned 32-bit integer; changing it creates a new landscape
 *   scale       base feature size; larger values spread hills farther apart
 *   height      vertical amplitude bound; actual peaks usually fall inside it
 *   baseHeight  vertical offset; not a guaranteed statistical mean
 *   octaves     number of detail layers, 1–10
 *   persistence amplitude retained per finer layer, 0–1
 *   lacunarity  frequency multiplier per finer layer, 1–4
 *   warp        coordinate displacement in base-noise units, 0–2
 *   ridgeMix    blend of smooth ridges, 0–1; use 0 for ordinary rolling hills
 *
 * Output lies within [baseHeight - height, baseHeight + height], subject to
 * floating-point rounding. There is no per-tile normalization or edge falloff.
 * This is a height field, so it cannot represent caves or overhangs.
 * Mesh spacing should resolve the finest detail you choose to retain.
 */
export function createTerrainNoise({
  seed = 42,
  scale = 250,
  height = 60,
  baseHeight = 0,
  octaves = 6,
  persistence = 0.5,
  lacunarity = 2,
  warp = 0.35,
  ridgeMix = 0.15
} = {}) {
  function range(name, value, minimum, maximum) {
    if (!Number.isFinite(value) || value < minimum || value > maximum) {
      throw new RangeError(name + " must be finite and in [" + minimum + ", " + maximum + "].");
    }
  }
  range("seed", seed, 0, 0xffffffff);
  range("octaves", octaves, 1, 10);
  if (!Number.isInteger(seed) || !Number.isInteger(octaves)) {
    throw new RangeError("seed and octaves must be integers.");
  }
  if (!Number.isFinite(scale) || scale <= 0) {
    throw new RangeError("scale must be positive and finite.");
  }
  range("height", height, 0, Number.MAX_VALUE);
  range("persistence", persistence, 0, 1);
  range("lacunarity", lacunarity, 1, 4);
  range("warp", warp, 0, 2);
  range("ridgeMix", ridgeMix, 0, 1);
  if (!Number.isFinite(baseHeight) || !Number.isFinite(baseHeight + height) ||
      !Number.isFinite(baseHeight - height)) {
    throw new RangeError("baseHeight and the output bounds must be finite.");
  }

  const diagonal = Math.SQRT1_2;
  const gradients = [
    [1, 0], [-1, 0], [0, 1], [0, -1],
    [diagonal, diagonal], [-diagonal, diagonal],
    [diagonal, -diagonal], [-diagonal, -diagonal]
  ];
  const lerp = (a, b, t) => a + t * (b - a);
  const fade = t => t * t * t * (t * (t * 6 - 15) + 10);
  function hash(ix, iz, salt) {
    let h = salt ^ Math.imul(ix, 0x9e3779b1) ^ Math.imul(iz, 0x85ebca77);
    h = Math.imul(h ^ (h >>> 16), 0x7feb352d);
    h = Math.imul(h ^ (h >>> 15), 0x846ca68b);
    return (h ^ (h >>> 16)) >>> 0;
  }
  function gradientNoise(x, z, salt) {
    const ix = Math.floor(x), iz = Math.floor(z);
    const tx = x - ix, tz = z - iz;
    const dot = (a, b, dx, dz) => {
      const g = gradients[hash(a, b, salt) & 7];
      return g[0] * dx + g[1] * dz;
    };
    const a = lerp(dot(ix, iz, tx, tz), dot(ix + 1, iz, tx - 1, tz), fade(tx));
    const b = lerp(dot(ix, iz + 1, tx, tz - 1), dot(ix + 1, iz + 1, tx - 1, tz - 1), fade(tx));
    // Smooth bounded remap; avoids hard clipping of the height or its slopes.
    return Math.tanh(1.6 * lerp(a, b, fade(tz)));
  }

  const octaveSeeds = Array.from({ length: octaves }, (_, i) =>
    seed ^ Math.imul(i + 1, 0x9e3779b9));
  const warpSeedX = seed ^ 0xa511e9b3;
  const warpSeedZ = seed ^ 0x63d83595;
  const ridgeSeed = seed ^ 0xb5297a4d;
  let amplitudeSum = 0, amplitude = 1;
  for (let i = 0; i < octaves; i++) {
    amplitudeSum += amplitude;
    amplitude *= persistence;
  }
  const ridgeEpsilon = 0.08;
  const ridgeNormalizer = Math.sqrt(1 + ridgeEpsilon * ridgeEpsilon) - ridgeEpsilon;
  // Retain safe integer lattice addressing, including octave rotations/offsets.
  const coordinateLimit = 2 ** 28 / lacunarity ** (octaves - 1);

  return function terrainHeight(x, z) {
    if (!Number.isFinite(x) || !Number.isFinite(z)) {
      throw new RangeError("x and z must be finite world coordinates.");
    }
    const u = x / scale, v = z / scale;
    if (!Number.isFinite(u) || !Number.isFinite(v) ||
        Math.abs(u) > coordinateLimit || Math.abs(v) > coordinateLimit) {
      throw new RangeError("Coordinates are too large for this scale and octave count.");
    }
    if (height === 0) return baseHeight;

    // Independent, low-frequency fields bend the sampling coordinates gently.
    const qx = u + warp * gradientNoise(u * 0.45 + 23.17, v * 0.45 - 41.73, warpSeedX);
    const qz = v + warp * gradientNoise(u * 0.45 - 71.31, v * 0.45 + 17.89, warpSeedZ);
    let px = qx + 13.37, pz = qz - 29.53;
    let sum = 0, weight = 1;
    for (let i = 0; i < octaves; i++) {
      sum += weight * gradientNoise(px, pz, octaveSeeds[i]);
      weight *= persistence;
      // Rotate each layer so its lattice is not aligned with every other layer.
      const nextX = lacunarity * (0.8 * px - 0.6 * pz) + 19.19;
      pz = lacunarity * (0.6 * px + 0.8 * pz) - 7.73;
      px = nextX;
    }
    const hills = sum / amplitudeSum;

    if (ridgeMix === 0) return baseHeight + height * hills;
    const n = gradientNoise(qx * 0.7 + 51.71, qz * 0.7 - 83.23, ridgeSeed);
    const smoothAbs = (Math.sqrt(n * n + ridgeEpsilon * ridgeEpsilon) - ridgeEpsilon) / ridgeNormalizer;
    const ridge = 1 - smoothAbs;
    const ridges = 2 * ridge * ridge - 1;
    return baseHeight + height * lerp(hills, ridges, ridgeMix);
  };
}