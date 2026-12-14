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
constexpr float kDown = 8.0f, kDownGear = 3.5f;  // bajada; más suave con el tren fuera (aterrizaje)
// Inercia: constante de tiempo (s) y aceleración máxima (m/s²) en horizontal, y constante vertical.
constexpr float kTauH = 1.2f, kAccH = 40.0f, kTauV = 0.5f;
constexpr float kYawRate = 0.8f;  // rad/s con LB/RB
// Salida en el aire: las toberas vuelven atrás y el avión acelera recto hasta esta velocidad (km/h) antes de
// devolver el control al modelo de vuelo.
constexpr float kExitSpeed = 280.0f, kExitAcc = 30.0f;
constexpr float kNozzleMax = 98.0f, kNozzleRate = 65.0f;  // grados y grados/s
// Despegue desde la pista: altura (m) sobre el punto de partida a la que el juego deja de considerarlo en tierra.
constexpr float kLiftOff = 2.0f;
constexpr uint32_t kMode = 332, kModeGround = 0x40, kModeParked = 0x80, kModeStall = 0x0C;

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

uint32_t Lw(uint8_t* base, uint32_t ea) { return rex::memory::load_and_swap<uint32_t>(base + ea); }
void Sw(uint8_t* base, uint32_t ea, uint32_t v) { rex::memory::store_and_swap<uint32_t>(base + ea, v); }

// Tren: estado en actor+10108 (1 dentro, 2 recogiendo, 3 sacando, 4 fuera) y tiempo en +10104, que el juego mueve solo.
constexpr uint32_t kGear = 10108;
constexpr float kGearMaxSpeed = 420.0f;   // km/h: por encima se recoge solo
constexpr float kGearManualSpeed = 650.0f;  // km/h: igual, si se sacó a mano (por encima, L3 no lo saca)
constexpr float kGearDownTime = 0.8f;     // s bajando en estacionario para sacarlo
std::atomic<bool> g_gear_toggle{false};

bool GearOut(uint8_t* base, uint32_t actor) { return Lw(base, actor + kGear) >= 3; }
void MoveGear(uint8_t* base, uint32_t actor, bool out) {
  if (GearOut(base, actor) == out) return;
  Sw(base, actor + kGear, out ? 3u : 2u);
  REXLOG_WARN("AC6 VTOL: tren {}", out ? "fuera" : "dentro");
}

std::atomic<float> g_nozzle{0};
std::atomic<bool> g_auto{false};  // la simulación pide entrar en el modo (frenada o falta de velocidad)

// Entrada automática, como el AV-8 de Project Wingman (sin pérdida y con una velocidad mínima de 40 km/h): frenando
// a propósito (freno solo, sin acelerador, mantenido) por debajo de esta velocidad (km/h) con el tren recogido, o al
// quedarse de verdad sin velocidad. Un giro de alta G (freno y acelerador a la vez) no cuenta: antes dejaba el avión
// parado en pleno combate.
constexpr float kAutoSpeed = 300.0f, kAutoStallSpeed = 170.0f;
constexpr float kAutoHold = 1.0f;       // s seguidos con la condición
constexpr int64_t kAutoPauseMs = 5000;  // tras salir no vuelve a entrar solo (recupera la velocidad sin pérdida)
constexpr int64_t kLeaveMs = 700;  // subida y stick adelante a fondo durante este tiempo: vuelve al vuelo normal

// Estado del paso (solo hilo de la simulación).
struct StepState {
  bool active = false;
  bool leaving = false;   // transición de salida en el aire
  bool grounded = false;  // en contacto con la pista (bit 0x40) mientras el modo está activo
  int64_t left_ms = -1000000;  // última salida del modo
  bool stalling = false;  // el juego iba a poner la pérdida en vuelo normal
  float auto_time = 0;    // s que lleva cumpliéndose la entrada automática
  float down_time = 0;    // s bajando despacio en estacionario
  bool gear_manual = false;  // sacado con L3: aguanta hasta kGearManualSpeed
  uint32_t fm = 0;
  float min_speed = 0;
  float pos[3] = {};
  float vel[3] = {};  // m/s en el mundo
  float ground_y = 0;
};
StepState s;

float StepDt() {
  double dt = ac6::GetFrameStats().frame_time_ms / 1000.0;
  if (!(dt > 0.0)) dt = 1.0 / 60.0;
  return static_cast<float>(std::clamp(dt, 0.004, 0.1));
}

// Posición y velocidad del juego como punto de partida.
void Resync(uint8_t* base, uint32_t fm, uint32_t actor) {
  for (int i = 0; i < 3; ++i) {
    s.pos[i] = Ld(base, actor + 80 + 4 * i);
    s.vel[i] = 0;
    for (int j = 0; j < 3; ++j) s.vel[i] += Ld(base, fm + 1312 + 4 * j) * Ld(base, actor + 32 + 16 * j + 4 * i) / 3.6f;
  }
}

bool Climbing() { return !s.leaving && g_vert.load(std::memory_order_relaxed) > 0.05f; }

void Finish(uint8_t* base) {
  if (!s.active) return;
  s.active = s.leaving = s.grounded = false;
  if (s.fm != 0) St(base, s.fm + 1280, s.min_speed);
  s.left_ms = NowMs();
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
  // Botones pulsados al entrar (LT de la combinación o el freno): no bajan ni giran hasta soltarlos.
  static bool s_lt_held = false;
  static uint16_t s_btn_held = 0;
  static int64_t s_leave_ms = 0;
  // Se salió empujando el stick adelante: el juego no lo ve hasta soltarlo (si no, el avión pica nada más salir).
  static bool s_push_held = false;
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
  const bool automatic = g_auto.exchange(false, std::memory_order_relaxed);
  if (toggle || (automatic && available && !on)) {
    on = !on;
    s_lt_held = on;
    s_btn_held = on ? uint16_t(btn & 0x0300) : uint16_t(0);
    s_leave_ms = 0;
  }
  g_on.store(on, std::memory_order_relaxed);
  if (!on) {
    if (s_push_held) {
      if (Axis(rex::memory::load_and_swap<int16_t>(st + 10)) > 0.05f) rex::memory::store_and_swap<int16_t>(st + 10, 0);
      else s_push_held = false;
    }
    rex::memory::store_and_swap<uint16_t>(st + 4, btn);
    return;
  }
  const float fwd = Axis(rex::memory::load_and_swap<int16_t>(st + 10));
  g_fwd.store(fwd, std::memory_order_relaxed);
  g_lat.store(Axis(rex::memory::load_and_swap<int16_t>(st + 8)), std::memory_order_relaxed);
  if (lt < 30) s_lt_held = false;
  const float vert = (int(rt) - (s_lt_held ? 0 : int(lt))) / 255.0f;
  g_vert.store(vert, std::memory_order_relaxed);
  if (vert > 0.85f && fwd > 0.85f) {
    if (s_leave_ms == 0) s_leave_ms = NowMs();
    if (NowMs() - s_leave_ms >= kLeaveMs) {
      g_on.store(false, std::memory_order_relaxed);
      s_push_held = true;
    }
  } else {
    s_leave_ms = 0;
  }
  // LB/RB giran el avión (el juego no gira sin velocidad). El juego no ve el stick izquierdo, los gatillos ni
  // LB/RB, así que da igual su tipo de control (en uno los gatillos son guiñada y LB/RB freno y acelerador): la
  // actitud y la velocidad las pone AfterStep.
  s_btn_held &= btn;
  const uint16_t turn = btn & ~s_btn_held;
  g_yaw.store(((turn & 0x0200) ? 1.0f : 0.0f) - ((turn & 0x0100) ? 1.0f : 0.0f), std::memory_order_relaxed);
  btn &= ~uint16_t(0x0300);
  rex::memory::store_and_swap<uint16_t>(st + 4, btn);
  st[6] = st[7] = 0;
  rex::memory::store_and_swap<int16_t>(st + 8, 0);
  rex::memory::store_and_swap<int16_t>(st + 10, 0);
}

void ToggleGear() { g_gear_toggle.store(true, std::memory_order_relaxed); }

void NotHarrier(uint8_t* base, uint32_t fm) {
  if (s.active && s.fm == fm) Finish(base);
  s.active = false;
  g_nozzle.store(0.0f, std::memory_order_relaxed);
}

void Tick(uint8_t* base, uint32_t fm, uint32_t actor) {
  g_harrier_ms.store(NowMs(), std::memory_order_relaxed);
  if (actor == 0) return;
  if (s.fm != fm) {  // otro avión (nueva misión)
    s = {};
    s.fm = fm;
    g_nozzle.store(0.0f, std::memory_order_relaxed);
  }
  const float dt = StepDt();
  const bool on = g_on.load(std::memory_order_relaxed);
  const bool ground = (Lw(base, fm + kMode) & kModeGround) != 0;
  if (!on && !s.active && !ground && !GearOut(base, actor) &&
      NowMs() - s.left_ms > kAutoPauseMs) {
    const float speed = -Ld(base, fm + 1320);
    const bool braking = Ld(base, fm + 364) > 0.3f && Ld(base, fm + 360) < 0.1f;
    const bool slow = (braking && speed < kAutoSpeed) || (s.stalling && speed < kAutoStallSpeed);
    s.auto_time = slow ? s.auto_time + dt : 0.0f;
    if (s.auto_time >= kAutoHold) {
      s.auto_time = 0.0f;
      g_auto.store(true, std::memory_order_relaxed);
    }
  } else {
    s.auto_time = 0.0f;
  }
  s.stalling = false;
  // Tren: a mano (L3 mantenido), solo al bajar despacio en estacionario, y dentro al salir del modo o al correr.
  const bool toggle_gear = g_gear_toggle.exchange(false, std::memory_order_relaxed);
  if (!ground) {
    const bool sinking = on && s.active && g_vert.load(std::memory_order_relaxed) < -0.2f &&
                         std::hypot(s.vel[0], s.vel[2]) < 20.0f;
    s.down_time = sinking ? s.down_time + dt : 0.0f;
    const float speed = -Ld(base, fm + 1320);
    if (toggle_gear) {
      s.gear_manual = !GearOut(base, actor) && speed < kGearManualSpeed;
      MoveGear(base, actor, s.gear_manual);
    } else if (s.down_time >= kGearDownTime) {
      MoveGear(base, actor, true);
    } else if ((s.active && !on && !s.leaving) || speed > (s.gear_manual ? kGearManualSpeed : kGearMaxSpeed)) {
      s.gear_manual = false;
      MoveGear(base, actor, false);
    }
  }
  if (on && !s.active) {
    s.active = true;
    s.min_speed = Ld(base, fm + 1280);
    Resync(base, fm, actor);
    s.ground_y = s.pos[1];
    REXLOG_WARN("AC6 VTOL: modo activado ({})", ground ? "en la pista" : "en el aire");
  }
  if (s.active) {
    s.leaving = !on;
    if (!on && ground) Finish(base);  // en la pista se sale sin más
  }
  // Giro de las toberas.
  const float target = on ? kNozzleMax : 0.0f;
  float a = g_nozzle.load(std::memory_order_relaxed);
  a += std::clamp(target - a, -kNozzleRate * dt, kNozzleRate * dt);
  g_nozzle.store(a, std::memory_order_relaxed);
  if (!s.active) return;
  St(base, fm + 1280, 0.0f);
  if (ground != s.grounded) {
    s.grounded = ground;
    if (ground) s.ground_y = Ld(base, actor + 84);
  }
  // Avión parado: el juego no ejecuta el paso de vuelo; al pedir subida se despierta.
  const uint32_t mode = Lw(base, fm + kMode);
  if ((mode & kModeParked) && Climbing() && a > 0.8f * kNozzleMax) {
    Sw(base, fm + kMode, mode & ~kModeParked);
    St(base, fm + 364, 0.0f);
  }
}

bool GroundStep(uint8_t* base, uint32_t fm, uint32_t actor) {
  if (!s.active || s.fm != fm || actor == 0) return false;
  // Sube solo con las toberas ya hacia abajo; mientras tanto rueda o frena con la física del juego.
  if (Climbing() && g_nozzle.load(std::memory_order_relaxed) > 0.8f * kNozzleMax) return true;
  Resync(base, fm, actor);
  s.vel[1] = 0;
  s.ground_y = s.pos[1];
  return false;
}

void AfterGroundState(uint8_t* base, uint32_t fm, uint32_t actor) {
  if (!s.active || s.fm != fm || actor == 0 || !s.grounded) return;
  if (!(s.vel[1] > 0.05f)) return;
  // El contacto con la pista baja el avión al suelo: subiendo manda la posición propia. El bit de suelo se
  // mantiene hasta despegarse del todo para que el juego no lo tome por un aterrizaje nuevo.
  for (int i = 0; i < 3; ++i) St(base, actor + 80 + 4 * i, s.pos[i]);
  uint32_t mode = Lw(base, fm + kMode) | kModeGround;
  if (s.pos[1] - s.ground_y > kLiftOff) {
    mode &= ~kModeGround;
    s.grounded = false;
    REXLOG_WARN("AC6 VTOL: despegue vertical");
  }
  St(base, actor + 10084, 0.0f);
  Sw(base, fm + kMode, mode);
}

void AfterStall(uint8_t* base, uint32_t fm) {
  if (s.fm != fm || fm == 0) return;
  if (!s.active) {
    // El Harrier no entra en pérdida: sigue volando y, si de verdad se queda sin velocidad, pasa al estacionario.
    if (!(Lw(base, fm + kMode) & kModeStall)) return;
    s.stalling = true;
  }
  St(base, fm + 340, 0.0f);
  St(base, fm + 344, 0.0f);
  Sw(base, fm + kMode, Lw(base, fm + kMode) & ~kModeStall);
}

float NozzleAngle() { return g_nozzle.load(std::memory_order_relaxed); }
float Lift() {
  return NozzleAngle() > 5.0f ? std::clamp(0.5f + 0.5f * g_vert.load(std::memory_order_relaxed), 0.0f, 1.0f) : 0.0f;
}

void AfterStep(uint8_t* base, uint32_t fm, uint32_t actor) {
  if (!s.active || s.fm != fm || actor == 0) return;
  const float dt = StepDt();
  // Actitud: el rumbo actual (girado con LB/RB), el cabeceo hacia 0 con suavidad y las alas niveladas.
  float fx = -Ld(base, actor + 64), fy = -Ld(base, actor + 68), fz = -Ld(base, actor + 72);
  float fl = std::sqrt(fx * fx + fz * fz);
  if (fl < 1e-3f) fx = 1, fz = 0, fl = 1;
  fx /= fl, fz /= fl;
  const float ya = s.leaving ? 0.0f : g_yaw.load(std::memory_order_relaxed) * kYawRate * dt;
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
  float want[3];
  float max_h = kAccH * dt;
  const float ahead = s.vel[0] * fx + s.vel[2] * fz;
  if (s.leaving) {
    const float v = ahead + kExitAcc * dt;
    want[0] = fx * v, want[1] = 0.0f, want[2] = fz * v;
    max_h = 1e9f;
  } else {
    const float f = g_fwd.load(std::memory_order_relaxed) * kFwd;
    const float l = g_lat.load(std::memory_order_relaxed) * kLat;
    const float v = g_vert.load(std::memory_order_relaxed);
    const bool gear = GearOut(base, actor);
    want[0] = fx * f + rx * l;
    want[1] = v * (v > 0.0f ? kVert : gear ? kDownGear : kDown);
    want[2] = fz * f + rz * l;
  }
  // En horizontal, aproximación exponencial con aceleración limitada; en la salida, la velocidad pedida.
  const float kh = s.leaving ? 1.0f : 1.0f - std::exp(-dt / kTauH);
  float dx = (want[0] - s.vel[0]) * kh, dz = (want[2] - s.vel[2]) * kh;
  const float dl = std::sqrt(dx * dx + dz * dz);
  if (dl > max_h) dx *= max_h / dl, dz *= max_h / dl;
  s.vel[0] += dx, s.vel[2] += dz;
  s.vel[1] += (want[1] - s.vel[1]) * (1.0f - std::exp(-dt / kTauV));
  const float* vw = s.vel;
  for (int i = 0; i < 3; ++i) {
    St(base, actor + 160 + 4 * i, s.pos[i]);
    s.pos[i] += vw[i] * dt;
    St(base, actor + 80 + 4 * i, s.pos[i]);
  }
  // Velocidad del modelo de vuelo en ejes del avión (km/h), coherente con el desplazamiento.
  for (int i = 0; i < 3; ++i)
    St(base, fm + 1312 + 4 * i, 3.6f * (vw[0] * r[i][0] + vw[1] * r[i][1] + vw[2] * r[i][2]));
  if (s.leaving && ahead * 3.6f >= std::max(kExitSpeed, s.min_speed * 1.6f)) Finish(base);
}

}  // namespace ac6::vtol
