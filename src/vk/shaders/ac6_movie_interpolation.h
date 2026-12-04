#pragma once

// El primer pase busca movimiento por bloques de 24 px. El segundo reproyecta
// ambas imágenes a medio camino. Solo hacen falta dos imágenes del video.
inline constexpr char kMovieInterpolationHlsl[] = R"hlsl(
[[vk::binding(0, 0)]] Texture2D<float4> previousFrame : register(t0);
[[vk::binding(1, 0)]] Texture2D<float4> currentFrame : register(t1);
[[vk::binding(2, 0)]] Texture2D<float4> motionField : register(t2);
[[vk::binding(3, 0)]] SamplerState linearClamp : register(s3);
struct Parameters { float2 size; float2 fieldSize; };
[[vk::push_constant]] Parameters parameters;

float3 Previous(float2 uv) { return previousFrame.SampleLevel(linearClamp, uv, 0).rgb; }
float3 Current(float2 uv) { return currentFrame.SampleLevel(linearClamp, uv, 0).rgb; }
float Luma(float3 rgb) { return dot(rgb, float3(0.299, 0.587, 0.114)); }

#ifdef AC6_MOVIE_MOTION
float Match(float2 center, float2 offset) {
  float error = 0;
  [unroll] for (int y = -1; y <= 1; ++y) {
    [unroll] for (int x = -1; x <= 1; ++x) {
      float2 uv = center + float2(x, y) * 7.0 / parameters.size;
      // El centro representa la posición a medio camino, lo que permite
      // muestrear simétricamente durante la reconstrucción.
      error += abs(Luma(Previous(uv - offset)) - Luma(Current(uv + offset)));
    }
  }
  return error / 9.0;
}

float4 main(float4 pos : SV_Position) : SV_Target {
  float change = 0;
  [unroll] for (int y = 0; y < 3; ++y) {
    [unroll] for (int x = 0; x < 4; ++x) {
      float2 uv = (float2(x, y) + 0.5) / float2(4, 3);
      float3 delta = abs(Previous(uv) - Current(uv));
      change += max(delta.r, max(delta.g, delta.b));
    }
  }
  if (change > 2.85) return float4(0, 0, 0, 1);

  float2 center = pos.xy / parameters.fieldSize;
  float2 best = 0;
  float still = Match(center, 0);
  if (still < 0.006) return float4(0, 0, 1, 0);
  float score = still;
  [loop] for (int stride = 12; stride > 0; stride /= 2) {
    float2 origin = best;
    [unroll] for (int y = -1; y <= 1; ++y) {
      [unroll] for (int x = -1; x <= 1; ++x) {
        if (x == 0 && y == 0) continue;
        float2 candidate = origin + float2(x, y) * stride;
        float cost = Match(center, candidate / parameters.size) + 0.00035 * length(candidate);
        if (cost < score) {
          score = cost;
          best = candidate;
        }
      }
    }
  }
  float confidence = (1.0 - smoothstep(0.035, 0.12, score)) *
                     smoothstep(0.003, 0.025, still - score);
  return float4(best * confidence / parameters.size, confidence, 0);
}
#else
float WhiteStroke(float3 rgb) {
  float high = max(rgb.r, max(rgb.g, rgb.b));
  float low = min(rgb.r, min(rgb.g, rgb.b));
  return smoothstep(0.66, 0.89, low) * (1.0 - smoothstep(0.04, 0.15, high - low));
}

float4 main(float4 pos : SV_Position) : SV_Target {
  float2 uv = pos.xy / parameters.size;
  float4 motion = motionField.SampleLevel(linearClamp, uv, 0);
  float3 old = Previous(uv);
  if (motion.w > 0.5) return float4(old, 1);

  float3 before = Previous(uv - motion.xy);
  float3 after = Current(uv + motion.xy);
  float3 delta = abs(before - after);
  float blend = 0.5 * (1.0 - smoothstep(0.055, 0.19, max(delta.r, max(delta.g, delta.b))));
  float3 interpolated = lerp(before, after, blend);
  // Los subtítulos tienen relleno blanco y contorno oscuro. Conserva el
  // texto anterior hasta el cuadro real, incluyendo los bordes del glifo.
  if (uv.y > 0.76) {
    float text = max(WhiteStroke(old), WhiteStroke(Current(uv)));
    [unroll] for (int i = 0; i < 4; ++i) {
      float2 offset = (i < 2 ? float2(i == 0 ? -2 : 2, 0) :
                               float2(0, i == 2 ? -2 : 2)) / parameters.size;
      text = max(text, max(WhiteStroke(Previous(uv + offset)), WhiteStroke(Current(uv + offset))));
    }
    interpolated = lerp(interpolated, old, text);
  }
  return float4(interpolated, 1);
}
#endif
)hlsl";
