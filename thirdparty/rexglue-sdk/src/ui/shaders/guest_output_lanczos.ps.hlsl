// AC6: presentación con Lanczos-2 separable y antirrebote. Al reducir, el núcleo se ensancha con la
// relación de tamaños (filtrado por área). Misma firma que guest_output_bilinear. Código propio.
// fxc /T ps_5_1 /E main /O3 [/D DITHER] /Vn guest_output_lanczos[_dither]_ps
cbuffer push_consts_xe : register(b0) {
  int2 xe_output_offset;
  float2 xe_output_size_inv;
};
Texture2D<float4> xe_source : register(t0);
float weight(float x) {
  x = abs(x);
  if (x >= 2.0) return 0.0;
  if (x < 1e-4) return 1.0;
  const float a = 3.14159265 * x;
  return 2.0 * sin(a) * sin(a * 0.5) / (a * a);
}
float4 main(float4 position : SV_Position) : SV_Target {
  uint sw, sh;
  xe_source.GetDimensions(sw, sh);
  const float2 size = float2(sw, sh);
  const int2 pixel = int2(position.xy) - xe_output_offset;
  const float2 p = (float2(pixel) + 0.5) * xe_output_size_inv * size - 0.5;
  // Texels del origen por píxel de salida (hasta 4: 16 muestras por eje).
  const float2 k = clamp(size * xe_output_size_inv, 1.0, 4.0);
  const int2 first = int2(ceil(p - 2.0 * k)), last = int2(floor(p + 2.0 * k));
  const int2 near0 = int2(floor(p));
  float3 sum = 0.0, lo = 1e9, hi = -1e9;
  float total = 0.0;
  [loop] for (int y = first.y; y <= last.y; ++y) {
    const float wy = weight((y - p.y) / k.y);
    [loop] for (int x = first.x; x <= last.x; ++x) {
      const float w = wy * weight((x - p.x) / k.x);
      const float3 c = xe_source.Load(int3(clamp(int2(x, y), 0, int2(size) - 1), 0)).rgb;
      sum += c * w;
      total += w;
      if (all(abs(float2(x, y) - p) <= k)) {
        lo = min(lo, c);
        hi = max(hi, c);
      }
    }
  }
  float3 color = total > 0.0 ? sum / total : 0.0;
  if (all(lo <= hi)) color = clamp(color, lo, hi);
#ifdef DITHER
  const float n = frac(52.9829189 * frac(dot(float2(pixel), float2(0.06711056, 0.00583715))));
  color += (n - 0.5) / 255.0;
#endif
  return float4(color, 1.0);
}
