// Modo VTOL del Harrier (ver ac6_vtol.h).
//
// Datos del jugador (volcado del 13/12/2026, misión 01):
//   - actor+32/+48/+64: filas de la orientación (4x4, filas de 16 bytes); fila 0 = derecha, fila 1 = arriba,
//     fila 2 = −adelante. actor+80: posición en el mundo (metros, Y = altura). actor+160: posición del cuadro
//     anterior.
//   - modelo de vuelo: [16] cabeceo y [20] rumbo (radianes; rumbo = atan2(−adelante.x, −adelante.z)), [256..]
//     la misma matriz que actor+32 (copiada también en actor+112 y actor+3792); [1312..1320]: velocidad en ejes del avión (km/h; [1320] = −adelante), [1280]: velocidad
//     mínima.
// El mando se lee en el hilo de entrada y el paso en el de la simulación: se comunican por atómicos.
#include "ac6_vtol.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>

#include <rex/logging.h>
#include <rex/memory/utils.h>

#include "ac6_aircraft16.h"
#include "render_hooks.h"

namespace ac6::vtol {
namespace {

std::atomic<bool> g_on{false};
std::atomic<int64_t> g_harrier_ms{-1000000};  // último paso del Harrier del jugador
std::atomic<float> g_fwd{0}, g_lat{0}, g_vert{0}, g_yaw{0};

// Velocidades máximas del vuelo estacionario (m/s).
constexpr float kFwd = 25.0f, kLat = 14.0f, kVert = 12.0f;
constexpr float kYawRate = 0.8f;  // rad/s con LB/RB
constexpr float kExitSpeed = 260.0f;  // km/h al salir del modo

int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

float Axis(int16_t v) {
  float a = v / 32767.0f;
  if (std::fabs(a) < 0.2f) return 0.0f;
  return std::clamp((a - std::copysign(0.2f, a)) / 0.8f, -1.0f, 1.0f);
}

float Ld(uint8_t* base, uint32_t ea) { return rex::memory::load_and_swap<float>(base + ea); }
void St(uint8_t* base, uint32_t ea, float v) { rex::memory::store_and_swap<float>(base + ea, v); }

// Estado del paso (solo hilo de la simulación).
struct StepState {
  bool active = false;
  uint32_t fm = 0;
  float min_speed = 0;
  float pos[3] = {};
};
StepState s;

void Leave(uint8_t* base, bool boost) {
  if (!s.active) return;
  s.active = false;
  if (s.fm == 0) return;
  St(base, s.fm + 1280, s.min_speed);
  if (boost) {
    St(base, s.fm + 1312, 0.0f);
    St(base, s.fm + 1316, 0.0f);
    St(base, s.fm + 1320, -std::max(kExitSpeed, s.min_speed * 2.0f));
  }
  REXLOG_WARN("AC6 VTOL: modo desactivado");
}

}  // namespace

void OnPad(uint8_t* base, uint32_t state_ptr, bool key_held) {
  if (state_ptr == 0) return;
  uint8_t* st = base + state_ptr;
  const bool available = NowMs() - g_harrier_ms.load(std::memory_order_relaxed) < 500;
  uint16_t btn = rex::memory::load_and_swap<uint16_t>(st + 4);
  const uint8_t lt = st[6], rt = st[7];
  ac6::aircraft16::PadSelector(btn, lt);  // selector de especiales: L3 sin LT y la cruceta
  const bool l3 = (btn & 0x0040) != 0;
  static bool s_l3 = false, s_key = false;
  bool toggle = false;
  if (available && lt >= 200) {
    if (l3 && !s_l3) toggle = true;
    btn &= ~uint16_t(0x0040);  // la combinación no saca el tren
  }
  if (key_held && !s_key && available) toggle = true;
  s_l3 = l3;
  s_key = key_held;
  bool on = g_on.load(std::memory_order_relaxed);
  if (!available) on = false;
  if (toggle) on = !on;
  g_on.store(on, std::memory_order_relaxed);
  if (!on) {
    rex::memory::store_and_swap<uint16_t>(st + 4, btn);
    return;
  }
  g_fwd.store(Axis(rex::memory::load_and_swap<int16_t>(st + 10)), std::memory_order_relaxed);
  g_lat.store(Axis(rex::memory::load_and_swap<int16_t>(st + 8)), std::memory_order_relaxed);
  g_vert.store((int(rt) - int(lt)) / 255.0f, std::memory_order_relaxed);
  // LB/RB giran el avión (el juego no gira sin velocidad). El juego no ve el stick izquierdo ni los gatillos y
  // recibe siempre LB+RB: su piloto automático, que mantiene las alas niveladas.
  g_yaw.store(((btn & 0x0200) ? 1.0f : 0.0f) - ((btn & 0x0100) ? 1.0f : 0.0f), std::memory_order_relaxed);
  btn |= 0x0300;
  rex::memory::store_and_swap<uint16_t>(st + 4, btn);
  st[6] = st[7] = 0;
  rex::memory::store_and_swap<int16_t>(st + 8, 0);
  rex::memory::store_and_swap<int16_t>(st + 10, 0);
}

void NotHarrier(uint8_t* base, uint32_t fm) {
  if (s.active && s.fm == fm) Leave(base, false);
  s.active = false;
}

void BeforeStep(uint8_t* base, uint32_t fm) {
  g_harrier_ms.store(NowMs(), std::memory_order_relaxed);
  if (s.active && s.fm != fm) s.active = false;  // otro avión (nueva misión)
  const bool on = g_on.load(std::memory_order_relaxed);
  if (!on) {
    Leave(base, true);
    return;
  }
  if (!s.active) {
    s.active = true;
    s.fm = fm;
    s.min_speed = Ld(base, fm + 1280);
    s.pos[0] = std::nanf("");
    REXLOG_WARN("AC6 VTOL: modo activado (velocidad mínima {:.0f} anulada)", s.min_speed);
  }
  St(base, fm + 1280, 0.0f);
}

void AfterStep(uint8_t* base, uint32_t fm, uint32_t actor) {
  if (!s.active || s.fm != fm || actor == 0) return;
  double dt = ac6::GetFrameStats().frame_time_ms / 1000.0;
  if (!(dt > 0.0)) dt = 1.0 / 60.0;
  dt = std::clamp(dt, 0.004, 0.1);
  // Actitud: el rumbo actual (girado con LB/RB), el cabeceo hacia 0 con suavidad y las alas niveladas.
  float fx = -Ld(base, actor + 64), fy = -Ld(base, actor + 68), fz = -Ld(base, actor + 72);
  float fl = std::sqrt(fx * fx + fz * fz);
  if (fl < 1e-3f) fx = 1, fz = 0, fl = 1;
  fx /= fl, fz /= fl;
  const float ya = static_cast<float>(g_yaw.load(std::memory_order_relaxed) * kYawRate * dt);
  {
    const float c = std::cos(ya), sn = std::sin(ya);
    const float nx = fx * c - fz * sn, nz = fx * sn + fz * c;  // a la derecha con ya > 0
    fx = nx, fz = nz;
  }
  float pitch = std::asin(std::clamp(fy, -1.0f, 1.0f));
  pitch *= static_cast<float>(std::exp(-2.5 * dt));
  const float cp = std::cos(pitch), sp = std::sin(pitch);
  const float fw[3] = {fx * cp, sp, fz * cp};
  const float rx = -fz, rz = fx;  // derecha = adelante × arriba (fila 0; comprobado en el volcado)
  const float up[3] = {-sp * fx, cp, -sp * fz};  // derecha × adelante
  const float r[3][3] = {{rx, 0.0f, rz}, {up[0], up[1], up[2]}, {-fw[0], -fw[1], -fw[2]}};
  for (uint32_t m : {fm + 256, actor + 32, actor + 112, actor + 3792})
    for (int i = 0; i < 3; ++i)
      for (int j = 0; j < 3; ++j) St(base, m + 16 * i + 4 * j, r[i][j]);
  St(base, fm + 16, pitch);
  St(base, fm + 20, std::atan2(-fw[0], -fw[2]));
  const float f = g_fwd.load(std::memory_order_relaxed) * kFwd;
  const float l = g_lat.load(std::memory_order_relaxed) * kLat;
  const float v = g_vert.load(std::memory_order_relaxed) * kVert;
  const float vw[3] = {fx * f + rx * l, v, fz * f + rz * l};
  if (std::isnan(s.pos[0]))
    for (int i = 0; i < 3; ++i) s.pos[i] = Ld(base, actor + 80 + 4 * i);
  for (int i = 0; i < 3; ++i) {
    St(base, actor + 160 + 4 * i, s.pos[i]);
    s.pos[i] += static_cast<float>(vw[i] * dt);
    St(base, actor + 80 + 4 * i, s.pos[i]);
  }
  // Velocidad del modelo de vuelo en ejes del avión (km/h), coherente con el desplazamiento.
  for (int i = 0; i < 3; ++i)
    St(base, fm + 1312 + 4 * i, 3.6f * (vw[0] * r[i][0] + vw[1] * r[i][1] + vw[2] * r[i][2]));
}

}  // namespace ac6::vtol
