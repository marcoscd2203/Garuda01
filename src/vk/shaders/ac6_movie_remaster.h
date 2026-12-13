#pragma once

// Remasterización de los videos del disco (720p comprimidos): antes de ampliarlos, quita el bandeo de los
// degradados (cielo, fundidos) y los bloques de compresión de las zonas lisas, y añade un tramado fino para que
// el degradado no vuelva a escalonarse al pasar a 8 o 10 bits. Los bordes y el detalle no se tocan: solo se
// promedia donde todas las muestras se parecen al píxel (diferencia menor que el umbral).
inline constexpr char kMovieRemasterHlsl[] = R"hlsl(
[[vk::binding(0, 0)]] Texture2D<float4> frame : register(t0);
[[vk::binding(1, 0)]] SamplerState linearClamp : register(s1);
struct Parameters { float2 size; float strength; float seed; };
[[vk::push_constant]] Parameters parameters;

float Hash(float2 p) {
  p = frac(p * float2(0.1031, 0.1030));
  p += dot(p, p.yx + 33.33);
  return frac((p.x + p.y) * p.x);
}

float3 Fetch(float2 uv) { return frame.SampleLevel(linearClamp, uv, 0).rgb; }

// Un anillo de 4 muestras a `radius` píxeles, girado al azar por píxel. Devuelve true si todas se parecen al
// centro y deja en `sum` su promedio con él.
bool Ring(float2 uv, float3 center, float radius, float angle, float threshold, out float3 sum) {
  float2 texel = 1.0 / parameters.size;
  float s, c;
  sincos(angle, s, c);
  float2 a = float2(c, s) * radius * texel, b = float2(-s, c) * radius * texel;
  float3 p0 = Fetch(uv + a), p1 = Fetch(uv - a), p2 = Fetch(uv + b), p3 = Fetch(uv - b);
  float3 d = max(max(abs(p0 - center), abs(p1 - center)), max(abs(p2 - center), abs(p3 - center)));
  sum = (p0 + p1 + p2 + p3 + center) * 0.2;
  return max(d.r, max(d.g, d.b)) < threshold;
}

float4 main(float4 pos : SV_Position) : SV_Target {
  float2 uv = pos.xy / parameters.size;
  float3 center = Fetch(uv);
  float angle = Hash(pos.xy + parameters.seed) * 6.2831853;
  float threshold = 0.010 + 0.008 * parameters.strength;  // ~2,5-4,6 niveles de 255
  float3 result = center;
  float3 near, far;
  // Primero un radio corto (bloques de 8 px); si la zona sigue lisa más lejos, el largo (bandas anchas).
  if (Ring(uv, center, 6.0 * parameters.size.y / 720.0, angle, threshold, near)) {
    result = near;
    if (Ring(uv, center, 16.0 * parameters.size.y / 720.0, angle + 0.7853982, threshold * 1.25, far))
      result = lerp(near, far, 0.6);
  }
  // Tramado triangular de ±1 nivel de 255 (invisible) para que el degradado limpio no vuelva a escalonarse.
  float noise = Hash(pos.xy * 1.37 + parameters.seed * 7.0) + Hash(pos.xy * 0.71 - parameters.seed) - 1.0;
  result += noise / 255.0;
  return float4(saturate(result), 1);
}
)hlsl";
