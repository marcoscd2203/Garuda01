// AC6Recomp: entradas de FSR 3.1 (profundidad de escena, color antes del HUD y
// vectores de movimiento de cámara). Variantes por define:
//   AC6_COPY_DEPTH (+AC6_MS): copia la profundidad del render target a R32_FLOAT.
//   AC6_COPY_COLOR: copia el color del render target.
//   AC6_MOTION: vectores de movimiento desde la profundidad y máscara del HUD.

cbuffer Ac6FsrConstants : register(b0) {
  float4 ac6_reproj[4];   // filas: clip_prev = clip_actual · R (vector fila)
  float2 ac6_jitter_ndc;  // jitter aplicado a la escena, en NDC
  float2 ac6_inv_size;
  uint2 ac6_size;
  float ac6_near_depth;   // profundidad (invertida) a partir de la cual MV = 0
  uint ac6_has_prehud;
  uint2 ac6_src_offset;   // copias
  uint2 ac6_dst_offset;
};

#if defined(AC6_COPY_DEPTH)
#if defined(AC6_MS)
Texture2DMS<float> ac6_src : register(t0);
#else
Texture2D<float> ac6_src : register(t0);
#endif
RWTexture2D<float> ac6_dst : register(u0);
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= ac6_size)) return;
#if defined(AC6_MS)
  ac6_dst[ac6_dst_offset + id.xy] = ac6_src.Load(int2(ac6_src_offset + id.xy), 0);
#else
  ac6_dst[ac6_dst_offset + id.xy] = ac6_src.Load(int3(ac6_src_offset + id.xy, 0));
#endif
}
#elif defined(AC6_COPY_COLOR)
Texture2D<float4> ac6_src : register(t0);
RWTexture2D<float4> ac6_dst : register(u0);
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= ac6_size)) return;
  ac6_dst[ac6_dst_offset + id.xy] = ac6_src.Load(int3(ac6_src_offset + id.xy, 0));
}
#else
Texture2D<float> ac6_depth : register(t0);
Texture2D<float4> ac6_final : register(t1);
Texture2D<float4> ac6_prehud : register(t2);
RWTexture2D<float2> ac6_mv : register(u0);
RWTexture2D<float> ac6_mask : register(u1);
[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= ac6_size)) return;
  float2 uv = (float2(id.xy) + 0.5f) * ac6_inv_size;
  float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f) - ac6_jitter_ndc;
  float d = ac6_depth[id.xy];
  float2 mv = 0.0f;
  if (d < ac6_near_depth) {
    float4 clip = float4(ndc, d, 1.0f);
    float4 prev = clip.x * ac6_reproj[0] + clip.y * ac6_reproj[1] + clip.z * ac6_reproj[2] +
                  ac6_reproj[3];
    if (prev.w > 1e-6f) {
      float2 prev_ndc = prev.xy / prev.w;
      float2 prev_uv = float2(prev_ndc.x * 0.5f + 0.5f, 0.5f - prev_ndc.y * 0.5f);
      // Mismo origen que uv (sin jitter) para que solo quede el movimiento de cámara.
      float2 cur_uv = float2(ndc.x * 0.5f + 0.5f, 0.5f - ndc.y * 0.5f);
      mv = prev_uv - cur_uv;
    }
  }
  float mask = 0.0f;
  if (ac6_has_prehud) {
    float3 diff = abs(ac6_final[id.xy].rgb - ac6_prehud[id.xy].rgb);
    mask = max(max(diff.r, diff.g), diff.b) > (3.0f / 255.0f) ? 1.0f : 0.0f;
    if (mask > 0.0f) mv = 0.0f;  // el HUD no se mueve con la cámara
  }
  ac6_mv[id.xy] = mv;
  ac6_mask[id.xy] = mask;
}
#endif
