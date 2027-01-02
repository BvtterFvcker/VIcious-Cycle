# VIcious Cycle: credits

Made by BvtterFvcker, together with Claude.

## Thank you, CheeseMeese6 and Anarooo

You two come before everyone else on this page. You are my friends, you helped me with the merge, and the research you shared helped me immensely. A lot of the code here was never merged from anyone: it was written from research alone, and that is why yours means so much to me. I would not have gotten this far without you. Thank you, truly.

## How it came to be

I started in Rust with VIctory. From there it grew into a megafork: the best of every build, merged into one. When I merged in HotScarlett, it became VIcious Scarlett. It was never only merging, though: a lot of the code came from no other build and was written working from the research alone.

Those early merges held my code together, but they were bloat too, and that is what led me to rewrite it all in pure Rust.

Then I tried to merge larp. It had its own way of handling memory, loading files and drawing, and so did mine, and one program can't run two engines. That is why I translated everything to C++, piece by piece, running the whole way, with larp rebuilt in my own code and logic. I called it Theseus's Code: every plank replaced, one at a time, while the ship kept sailing.

No Rust is left. That C++ is what I build on now.

## Thanks to

- larp, the very first one: a big part of how VIcious Cycle works goes back to it
- Kelvaroq, whose source code helped me immensely
- vodka
- Neptune
- Whiplash
- trustno1
- fxceless
- clankenjoyer
- LarpCeption
- SFL-Larp
- cuddlyblanket

And to everyone who keeps their work open for others to learn from.

## License and outside code

VIcious Cycle is released under the GNU General Public License, version 3 (see `LICENSE`).

Each under its own license; the notices are in the source.

- AMD addrlib (Advanced Micro Devices, MIT): `cpp/formats/texture.cpp`
- NVIDIA Image Scaling (NVIDIA, MIT): `cpp/gpu/present/nis.h`
- Valve (MIT): `cpp/shader/gfx10/names.cpp`
- FFmpeg (the FFmpeg developers, LGPL-2.1 or later)
- object (the Gimli developers, MIT or Apache-2.0)
- BLAKE3 (CC0 or Apache-2.0)
- Zydis (zyantific, MIT)
- D3D12 Memory Allocator (AMD, MIT)
- mimalloc (Microsoft, MIT)
- Opus (Xiph.Org, BSD-3-Clause)
- Tracy (BSD-3-Clause)
- SDL3 (zlib license)
- MFG Unlocker (dashdogy, MIT): in the package since 3.0, under `mfg`, with its license and notice
- NVIDIA DLSS and Streamline, Microsoft DirectStorage: under their own licenses, shipped as their makers provide them
