# Replacement shaders not loaded

The build compiles only `shaders\replace`. These rewrites stay here until they are correct.

- `f0c91b4d2578f5bf.compute.hlsl`: the deferred material pass. It runs as 32-lane waves, but the console code decides once for each 8 x 8 tile, over 64 lanes (ballots, reductions, first-lane reads, the mirror plane's test). As written, each half of a tile decides on its own and leaves flat 8 x 4-pixel blocks. In the mirror, skin and hair came out dark, glossy and smeared. The translation runs it instead, with the tile-wide rule (`by_hash_tables.cpp`, `Rule::WaveWide`).
