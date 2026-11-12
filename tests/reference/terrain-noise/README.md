# Original terrain function reference

`terrain-noise.mjs` is the user's complete JavaScript attachment, preserved byte
for byte. Its SHA-256 is recorded in `samples.csv`; the local `.gitattributes`
keeps those bytes in LF form on Windows as well.

`generate-reference.mjs` imports that original module directly. It does not use
the C++ implementation. Reproduce the fixture with Node:

```bash
node tests/reference/terrain-noise/generate-reference.mjs
```

An optional output path writes a comparison file without replacing the fixture.
Normal CTest execution reads the committed CSV and does not require Node.

The CSV contains 4,405 samples using the original default parameters: the full
65×65 seed-42 grid over `[-500,500]` in both horizontal axes, followed by 180
probes for seeds 0, 42, and 4,294,967,295. The probes include negative coordinates,
both sides of base-noise lattice boundaries, off-grid positions, and the default
coordinate limit of ±2,097,152,000 world units. This is the analytic terrain
before race-road sculpting.

The comment metadata records the grid's minimum, maximum, origin height, and
`c50`/`c75`: respectively `min + (max-min)*0.50` and
`min + (max-min)*0.75`. These levels use only the original 65×65 grid and are
range fractions, not percentiles. The C++ regression compares every reference
sample and these summary values with an absolute tolerance of `1e-8`, then checks
amplitude bounds and rejection of nonfinite or out-of-range coordinates.
