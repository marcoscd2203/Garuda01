// AC6Recomp: vectores de movimiento (UV anterior - UV actual) y máscara de la interfaz.
// fxc /T cs_5_1 /Vn ac6_fsr_motion_cs /Fh bytecode/d3d12_5_1/ac6_fsr_motion_cs.h ac6_fsr_motion.cs.hlsl
cbuffer Ac6FsrConstants : register(b0) {
  float4 ac6_reproj[4];
  float2 ac6_jitter_ndc;
  float2 ac6_inv_size;
  uint2 ac6_size;
  float ac6_near_depth;
  uint ac6_has_prehud;
  uint ac6_objects;  // matrices en ac6_matrices
};
Texture2D<float> ac6_depth : register(t0);
Texture2D<float4> ac6_final : register(t1);
Texture2D<float4> ac6_prehud : register(t2);
Texture2D<float2> ac6_ids : register(t3);  // número de objeto y su profundidad
StructuredBuffer<float4> ac6_matrices : register(t4);
RWTexture2D<float2> ac6_mv : register(u0);
RWTexture2D<float> ac6_mask : register(u1);

float2 Motion(float2 ndc, float z, float4 r0, float4 r1, float4 r2, float4 r3) {
  float4 p = ndc.x * r0 + ndc.y * r1 + z * r2 + r3;
  if (p.w <= 0.000001) return 0.0;
  return (p.xy / p.w - ndc) * float2(0.5, -0.5);
}

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= ac6_size)) return;
  float2 uv = (float2(id.xy) + 0.5) * ac6_inv_size;
  float2 ndc = float2(uv.x * 2.0 - 1.0, 1.0 - uv.y * 2.0) - ac6_jitter_ndc;
  float z = ac6_depth.Load(int3(id.xy, 0));
  float2 mv = 0.0;
  uint object = 0;
  if (ac6_objects != 0 && ac6_near_depth >= 0.0) {
    float2 o = ac6_ids.Load(int3(id.xy, 0));
    if (o.x > 0.5 && o.x < float(ac6_objects) + 0.5 && abs(o.y - z) <= 0.03 * max(o.y, z)) object = uint(o.x + 0.5);
  }
  if (object != 0) {
    uint m = (object - 1) * 4;
    mv = Motion(ndc, z, ac6_matrices[m], ac6_matrices[m + 1], ac6_matrices[m + 2], ac6_matrices[m + 3]);
    if (any(abs(mv) > 0.25)) mv = 0.0;
  } else if (z < ac6_near_depth) {
    mv = Motion(ndc, z, ac6_reproj[0], ac6_reproj[1], ac6_reproj[2], ac6_reproj[3]);
  }
  float mask = 0.0;
  if (ac6_has_prehud != 0) {
    float3 d = abs(ac6_final.Load(int3(id.xy, 0)).rgb - ac6_prehud.Load(int3(id.xy, 0)).rgb);
    if (max(d.x, max(d.y, d.z)) > 3.0 / 255.0) {
      mask = 1.0;
      mv = 0.0;
    }
  }
  ac6_mv[id.xy] = mv;
  ac6_mask[id.xy] = mask;
}
