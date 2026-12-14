#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace ac6::ammo {

float HealthFraction();

struct SpeedBar {
  float fill;
  uint32_t color;
};
SpeedBar GetSpeedBar();
void SampleSpeedBar(const uint8_t* base, uint32_t flight_model);

struct AircraftMarker {
  float x, y, health;
  bool friendly;
};
struct AircraftMarkers {
  std::array<AircraftMarker, 128> slots{};
  std::size_t count = 0;
};
AircraftMarkers GetAircraftMarkers();
// Munición especial con el porcentaje extra de los ajustes.
uint32_t ExtraSpecial(uint32_t count);

// Normalized coordinates shared by the live HUD and the hidden capture path.
template <typename DrawRect>
void DrawHealthBar(DrawRect draw) {
  const float fill = HealthFraction();
  if (fill < 0.0f) return;

  draw(0.840f, 0.953f, 0.940f, 0.974f, 0x173C2A);
  draw(0.843f, 0.958f, 0.937f, 0.969f, 0x0A1E15);
  if (fill > 0.0f) {
    draw(0.843f, 0.958f, 0.843f + 0.094f * fill, 0.969f, fill <= 0.25f ? 0xFF5D5D : fill <= 0.5f ? 0xFFC266 : 0x87F9DA);
  }
}

template <typename DrawRect>
void DrawAircraftBars(DrawRect draw) {
  DrawHealthBar(draw);
  const auto markers = GetAircraftMarkers();
  for (std::size_t i = 0; i < markers.count; ++i) {
    const auto& marker = markers.slots[i];
    const float left = marker.x - 0.011f;
    const float top = marker.y + 0.018f;
    draw(left, top, left + 0.022f, top + 0.006f, 0x121822);
    draw(left + 0.001f, top + 0.001f, left + 0.001f + 0.020f * marker.health,
         top + 0.005f, marker.friendly ? 0x68DCFF : 0xFF6060);
  }
  const SpeedBar speed = GetSpeedBar();
  if (speed.fill < 0.0f) return;
  draw(0.073f, 0.953f, 0.173f, 0.974f, 0x263738);
  draw(0.076f, 0.958f, 0.170f, 0.969f, 0x0A1E15);
  if (speed.fill > 0.0f) {
    draw(0.076f, 0.958f, 0.076f + 0.094f * speed.fill, 0.969f, speed.color);
  }
}

}  // namespace ac6::ammo
