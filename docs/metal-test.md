# First Metal test on iOS 16.7.16 (not yet run on any phone)

1. Flash the `metal-port` kernel to BOOT only and boot once **without** `herometal=1`; check nothing broke.
2. Add `herometal=1` to the boot arguments (the line must stay under 608 characters).
3. From the `mesa-ios` artifact (`M/`), with the phone in TWRP, make `metal.allow` and write the drop zone.
   hero-run starts the test as `test`, so that is the name to allow:

```sh
printf 'test\n' > drop/metal.allow
python3 tools/herolte-drop.py adb autorun=M/hero-run test=M/hero_mtl_test metal.allow=drop/metal.allow \
  metal/HeroMetal=M/metal/HeroMetal metal/Info.plist=M/metal/Info.plist metal/test.metallib=M/metal/test.metallib \
  lib/libdrm.2.dylib=M/lib/libdrm.2.dylib lib/libhakiosair.dylib=M/lib/libhakiosair.dylib \
  lib/libhakiosmetal.dylib=M/lib/libhakiosmetal.dylib
```

Add your usual drop files (GL libraries, audio, Wi-Fi) from docs/herolte-howto.md to the same command.

4. Look for `hero_mtl_test:` and `hero-metal:` lines in the log. Steps in order: device made, buffer,
   library, pipeline, two draws with `status 4`, four pixels without `DIFFERENT`. The first line that
   fails is the thing to send back.
