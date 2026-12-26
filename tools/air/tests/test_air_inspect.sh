#!/bin/sh
# Builds an AIR-shaped module by hand, wraps it in a fake container with junk
# padding and a second module, and checks air_inspect finds both.
set -e
cd "$(dirname "$0")"
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
cat > $T/frag.ll <<'LL'
target triple = "air64-apple-ios16.0.0"
declare <4 x float> @air.sample_texture_2d.v4f32(ptr, ptr, <2 x float>)
declare float @air.fast_fmax.f32(float, float)
define <4 x float> @frag_main(<2 x float> %uv, ptr %tex, ptr %smp) {
  %c = call <4 x float> @air.sample_texture_2d.v4f32(ptr %tex, ptr %smp, <2 x float> %uv)
  ret <4 x float> %c
}
!air.fragment = !{!1}
!1 = !{ptr @frag_main}
LL
cat > $T/vert.ll <<'LL'
target triple = "air64-apple-ios16.0.0"
declare float @air.fast_fmax.f32(float, float)
define <4 x float> @vert_main(<4 x float> %p) {
  ret <4 x float> %p
}
!air.vertex = !{!1}
!1 = !{ptr @vert_main}
LL
llvm-as $T/frag.ll -o $T/frag.bc; llvm-as $T/vert.ll -o $T/vert.bc
{ printf 'MTLBxxxxxxxxxxxx'; head -c 37 /dev/zero; cat $T/frag.bc; head -c 11 /dev/zero; cat $T/vert.bc; printf 'TRAILINGJUNK!'; head -c 30 /dev/zero; } > $T/fake.metallib
OUT=$(python3 ../air_inspect.py $T/fake.metallib)
echo "$OUT"
echo "$OUT" | grep -q "entry: fragment frag_main"
echo "$OUT" | grep -q "entry: vertex vert_main"
echo "$OUT" | grep -q "air.sample_texture_2d.v4f32"
echo "$OUT" | grep -q "air64-apple-ios16.0.0"
[ "$(echo "$OUT" | grep -c '^module')" = 2 ]
echo ALL PASSED
