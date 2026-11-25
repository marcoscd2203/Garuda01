// AC6Recomp: la interfaz (color premultiplicado y transmitancia en alfa) sobre la escena reescalada.
// fxc /T cs_5_1 /Vn ac6_fsr_compose_cs /Fh bytecode/d3d12_5_1/ac6_fsr_compose_cs.h ac6_fsr_compose.cs.hlsl
cbuffer Ac6FsrConstants : register(b0) {
  float4 ac6_unused[5];
  uint2 ac6_size;
};
Texture2D<float4> ac6_scene : register(t0);
Texture2D<float4> ac6_hud : register(t1);
SamplerState ac6_linear : register(s0);
RWTexture2D<float4> ac6_out : register(u0);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= ac6_size)) return;
  float4 h = ac6_hud.SampleLevel(ac6_linear, (float2(id.xy) + 0.5) / float2(ac6_size), 0.0);
  ac6_out[id.xy] = float4(saturate(ac6_scene.Load(int3(id.xy, 0)).rgb * h.a + h.rgb), 1.0);
}
