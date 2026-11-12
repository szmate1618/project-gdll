// Reproduce the committed independent JavaScript samples with:
// node tests/reference/terrain-noise/generate-reference.mjs [output.csv]
// terrain-noise.mjs preserves the user's original source byte for byte.
import { createHash } from "node:crypto";
import { readFileSync, writeFileSync } from "node:fs";
import { fileURLToPath } from "node:url";
import { createTerrainNoise } from "./terrain-noise.mjs";

const gridSide = 65, halfExtent = 500, step = 2 * halfExtent / (gridSide - 1);
const rows = [], grid = [];
const terrain = createTerrainNoise({ seed: 42 });
for (let z = 0; z < gridSide; ++z) {
  for (let x = 0; x < gridSide; ++x) {
    const px = -halfExtent + x * step, pz = -halfExtent + z * step;
    const value = terrain(px, pz);
    grid.push(value);
    rows.push(["grid", 42, px, pz, value]);
  }
}

const coordinateLimit = 2 ** 28 / 2 ** 5 * 250;
const points = [
  [0, 0], [50, 75], [75, 50], [1, 1], [-1, -1], [1, -1], [-1, 1],
  [125, 125], [250, 0], [0, 250], [-250, 0], [0, -250],
  [250, -250], [-250, 250], [500, -500], [-500, 500],
  [1.125, -3.875], [-17.73, 29.53], [123.456, -78.901],
  [-0.0000001, 0.0000001], [0.0000001, -0.0000001],
  [10000.25, -20000.75], [-123456.75, 98765.125],
  [coordinateLimit, 0], [-coordinateLimit, 0],
  [0, coordinateLimit], [0, -coordinateLimit],
  [coordinateLimit, coordinateLimit], [-coordinateLimit, -coordinateLimit],
  [coordinateLimit - 1, -coordinateLimit + 1],
];
// Probe both sides of positive and negative base-noise lattice boundaries.
for (const lattice of [-2, -1, 0, 1, 2]) {
  for (const delta of [-(2 ** -30), 0, 2 ** -30]) {
    points.push([(lattice + delta) * 250, -125.125]);
    points.push([125.125, (lattice + delta) * 250]);
  }
}
for (const seed of [0, 42, 0xffffffff]) {
  const sample = createTerrainNoise({ seed });
  for (const [x, z] of points) rows.push(["point", seed, x, z, sample(x, z)]);
  for (const [x, z] of [[Infinity, 0], [0, NaN], [coordinateLimit + 1, 0], [0, -coordinateLimit - 1]]) {
    let rejected = false;
    try { sample(x, z); } catch (error) { rejected = error instanceof RangeError; }
    if (!rejected) throw new Error("Original reference accepted invalid coordinates");
  }
}
if (rows.length > 4500) throw new Error("Reference sample budget exceeded");
const minimum = Math.min(...grid), maximum = Math.max(...grid);
const summary = {
  grid_seed: 42, grid_side: gridSide, grid_half_extent: halfExtent,
  grid_count: grid.length, point_count: rows.length - grid.length,
  grid_min: minimum, grid_max: maximum,
  grid_c50: minimum + (maximum - minimum) * 0.5,
  grid_c75: minimum + (maximum - minimum) * 0.75,
  height_0_0: terrain(0, 0), coordinate_limit: coordinateLimit,
};
const source = readFileSync(new URL("./terrain-noise.mjs", import.meta.url));
const lines = [
  "# Original terrain-noise.mjs, defaults except the recorded seed; no race-track sculpting.",
  `# source_sha256=${createHash("sha256").update(source).digest("hex")}`,
  ...Object.entries(summary).map(([key, value]) => `# ${key}=${value}`),
  "kind,seed,x,z,height",
  ...rows.map(row => row.join(",")),
];
const output = process.argv[2] ?? fileURLToPath(new URL("./samples.csv", import.meta.url));
writeFileSync(output, lines.join("\n") + "\n");
console.log(JSON.stringify({ samples: rows.length, ...summary }));
