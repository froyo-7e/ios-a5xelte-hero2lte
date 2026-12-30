// Our own shaders for hero_mtl_test where Apple's MercuryPoster library is missing (iOS 16).
// Same names and bindings. With nearest sampling the 32x32 result is exactly predictable.
#include <metal_stdlib>
using namespace metal;

struct V { float4 pos [[position]]; float2 uv; };

vertex V postVertex(uint id [[vertex_id]])
{
	constexpr float2 uv[6] = { {0, 0}, {1, 0}, {0, 1}, {0, 1}, {1, 0}, {1, 1} };
	V o;
	o.pos = float4(uv[id].x * 2 - 1, 1 - uv[id].y * 2, 0, 1);
	o.uv = uv[id];
	return o;
}

fragment float4 postFragment(V in [[stage_in]], texture2d<float> a [[texture(0)]], texture3d<float> b [[texture(1)]])
{
	constexpr sampler s(filter::nearest);
	return float4(a.sample(s, in.uv).xy, b.sample(s, float3(in.uv, 0.5)).z, 1);
}
