# Where the Metal port comes from

`gpu/metal/*`, `gpu/mesa/air-herolte.py`, `gpu/mesa/hero-metal-test.c`, the AIR
part of `gpu/mesa/build-mesa.sh`, `install_metal_plugin()` in hero-run and
`docs/herolte-metal.md` come from https://github.com/wardevsa/ios-a5xelte
(branch `herolte`, 2026-11-23); xnu patch 0421 adapts its patch 9198.

The build downloads, at pinned commits:

- Scion-Project/hackios-xnu-kernel, `tools/mesa` (MIT): the AIR to NIR frontend.
- malthiscode/ios-b1lte, `userspace/mesa/air-b2l`, `userspace/metal` (BSD-2-Clause):
  Panfrost fixes and the Metal device.
