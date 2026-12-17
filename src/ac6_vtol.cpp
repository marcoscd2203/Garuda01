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

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/memory/utils.h>

#include "ac6_aircraft16.h"
#include "render_hooks.h"

REXCVAR_DECLARE(bool, ac6_flight_probe);

namespace ac6::vtol {
namespace {

std::atomic<bool> g_on{false};
std::atomic<int64_t> g_harrier_ms{-1000000};  // último paso del Harrier del jugador
std::atomic<float> g_fwd{0}, g_lat{0}, g_vert{0}, g_yaw{0};
std::atomic<float> g_ahead{0};  // velocidad hacia adelante (m/s) en el modo

// Control de helicóptero (pedido del usuario, 17/12/2026; hasta el 16/12 el stick pedía una velocidad y el avión la tomaba):
//   - stick izquierdo = cíclico: pide una inclinación. La inclinación que el avión tiene de verdad es la que acelera
//     (g·tan), y la resistencia del aire pone la velocidad máxima. Más stick, más inclinación y más aceleración.
//   - con velocidad hacia adelante, el stick a un lado alabea y vira (viraje coordinado): el avión sigue a su morro.
//     Parado o despacio, el mismo stick lo desliza de lado.
//   - RB y LB = colectivo (sube y baja); LT y RT = pedales: giran el morro sin cambiar la trayectoria.
//   - al soltar el stick se inclina en contra de la marcha, frena y queda quieto en el aire (estabilizador, 14/12).
// Velocidades máximas (m/s) con el stick a fondo.
constexpr float kFwd = 60.0f, kBack = 25.0f, kLat = 30.0f, kVert = 35.0f;
constexpr float kDown = 32.0f, kDownGear = 10.0f;  // bajada; más suave con el tren fuera (aterrizaje)
// Inclinación (radianes) con el stick a fondo: morro abajo, morro arriba y alabeo; y el alabeo máximo en viraje.
constexpr float kNoseDown = 0.42f, kNoseUp = 0.34f, kBank = 0.56f, kBankMax = 0.78f;
constexpr float kTiltGear = 0.5f;  // con el tren fuera se inclina la mitad
// Muelle de la actitud: frecuencia (rad/s) y amortiguación (cerca de 1: llega sin pasarse ni rebotar).
constexpr float kPitchW = 3.0f, kRollW = 3.4f, kDamp = 0.9f;
// Empuje horizontal por inclinación: g·tan(ángulo) por esta ganancia (un helicóptero real tarda demasiado en un juego).
constexpr float kGravity = 9.8f, kTiltGain = 2.2f;
// Viraje coordinado: empieza y se completa a estas velocidades de avance (m/s); giro con el stick a fondo (rad/s).
constexpr float kTurnFrom = 10.0f, kTurnFull = 30.0f, kTurnRate = 0.5f;
// Constantes de tiempo (s) y aceleraciones máximas (m/s²): frenada al soltar el stick (hasta kAccMax si se entra en el
// modo con velocidad de vuelo), y subida y bajada.
constexpr float kTauBrake = 1.1f, kAccBrake = 11.0f, kAccMax = 22.0f, kTauV = 0.3f, kAccUp = 26.0f, kAccDown = 28.0f;
// Estabilizador: sin mando, la velocidad que queda se anula con al menos esta deceleración (m/s²), así que el avión
// se queda quieto del todo en vez de ir arrastrándose cada vez más despacio.
constexpr float kAccHold = 2.5f;
constexpr float kYawRate = 1.1f, kTauYaw = 0.35f;  // rad/s con los gatillos a fondo, y lo que tarda en coger el giro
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
constexpr float kGearDownTime = 0.3f;     // s en VTOL por debajo de kGearHeight para sacarlo
// ...y solo a menos de esta altura (m) sobre el suelo (pedido del usuario, 15/12). El juego no da el terreno bajo el
// avión: se toma la última pista que tocó o, si no tocó ninguna, el nivel del mar (aproximado sobre montañas).
constexpr float kGearHeight = 200.0f;
float g_ground_ref = 0.0f;
std::atomic<bool> g_gear_toggle{false};

bool GearOut(uint8_t* base, uint32_t actor) { return Lw(base, actor + kGear) >= 3; }
void MoveGear(uint8_t* base, uint32_t actor, bool out) {
  if (GearOut(base, actor) == out) return;
  Sw(base, actor + kGear, out ? 3u : 2u);
  REXLOG_WARN("AC6 VTOL: tren {}", out ? "fuera" : "dentro");
}

std::atomic<float> g_nozzle{0};

// Estado del paso (solo hilo de la simulación).
struct StepState {
  bool active = false;
  bool leaving = false;   // transición de salida en el aire
  bool grounded = false;  // en contacto con la pista (bit 0x40) mientras el modo está activo
  int64_t left_ms = -1000000;  // última salida del modo
  float down_time = 0;    // s bajando despacio en estacionario
  bool gear_manual = false;  // sacado con L3: aguanta hasta kGearManualSpeed
  uint32_t fm = 0;
  float min_speed = 0;
  float pos[3] = {};
  float vel[3] = {};  // m/s en el mundo
  float ground_y = 0;
  // Posado en el terreno (fuera de la pista): suelo donde tocó y punto del contacto (x, z). Vale mientras el avión siga
  // cerca de ese punto y a poca altura; otro contacto lo vuelve a poner.
  bool on_terrain = false;
  float floor_y = 0, floor_x = 0, floor_z = 0;
  float pitch = 0, roll = 0;                         // actitud (rad): morro arriba y ala derecha abajo, positivos
  float pitch_rate = 0, roll_rate = 0, yaw_rate = 0;  // rad/s
  double t = 0;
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
  s.pitch = std::asin(std::clamp(-Ld(base, actor + 68), -1.0f, 1.0f));
  s.roll = std::atan2(-Ld(base, actor + 36), Ld(base, actor + 52));
  s.pitch_rate = s.roll_rate = s.yaw_rate = 0;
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
  ac6::aircraft16::PadWeapon(btn);  // SELECT: cambio de arma
  ac6::aircraft16::PadHangar(base, btn);  // WEAPON SELECT del Harrier en dos pasos
  static bool s_key = false;
  // Botones pulsados al entrar (el freno): no bajan ni giran hasta soltarlos.
  static bool s_lt_held = false, s_rt_held = false;
  static uint16_t s_btn_held = 0;
  // Se salió empujando el stick adelante: el juego no lo ve hasta soltarlo (si no, el avión pica nada más salir).
  static bool s_push_held = false;
  // L3: un toque entra y sale del modo; mantenido medio segundo saca o recoge el tren. La cruceta queda para el juego
  // (pedido del usuario, 15/12; del 14 al 15/12 el modo iba en la cruceta derecha). El mismo estado puede pasar por aquí
  // más de una vez ya sin el botón: se da por soltado tras 80 ms sin verlo.
  static int64_t s_l3_first = 0, s_l3_last = 0;
  static bool s_l3_done = true;
  bool toggle = false;
  const int64_t now = NowMs();
  if (available && (btn & 0x0040)) {
    if (now - s_l3_last > 80) s_l3_first = now, s_l3_done = false;
    s_l3_last = now;
    if (!s_l3_done && now - s_l3_first >= 500) {
      s_l3_done = true;
      ToggleGear();
    }
    btn &= ~uint16_t(0x0040);
  } else if (!s_l3_done && now - s_l3_last > 80) {
    s_l3_done = true;
    toggle = available;  // soltado antes del medio segundo: toque
  }
  if (key_held && !s_key && available) toggle = true;
  s_key = key_held;
  bool on = g_on.load(std::memory_order_relaxed);
  if (!available) on = false;
  if (toggle) {
    on = !on;
    s_lt_held = s_rt_held = on;  // acelerando al entrar, RT haría girar el avión (prueba-20261214-234459)
    s_btn_held = on ? uint16_t(btn & 0x0300) : uint16_t(0);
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
  // El stick izquierdo lo mueve; RB sube y LB baja; los gatillos giran. Los botones y el gatillo que se tenían pulsados
  // al entrar (el freno) no cuentan hasta soltarlos.
  s_btn_held &= btn;
  const uint16_t push = btn & ~s_btn_held;
  g_fwd.store(Axis(rex::memory::load_and_swap<int16_t>(st + 10)), std::memory_order_relaxed);
  g_lat.store(Axis(rex::memory::load_and_swap<int16_t>(st + 8)), std::memory_order_relaxed);
  g_vert.store(((push & 0x0200) ? 1.0f : 0.0f) - ((push & 0x0100) ? 1.0f : 0.0f), std::memory_order_relaxed);
  if (lt < 30) s_lt_held = false;
  if (rt < 30) s_rt_held = false;
  g_yaw.store(((s_rt_held ? 0 : int(rt)) - (s_lt_held ? 0 : int(lt))) / 255.0f, std::memory_order_relaxed);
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
  // Sin entrada automática: frenando en vuelo normal el Harrier entra en pérdida como los demás (pedido del usuario,
  // 15/12). El modo solo se activa con L3.
  // Tren: a mano (L3 mantenido), solo en VTOL a menos de 200 m del suelo, y dentro al salir del modo o al correr.
  const bool toggle_gear = g_gear_toggle.exchange(false, std::memory_order_relaxed);
  if (ground) g_ground_ref = Ld(base, actor + 84);
  if (!ground) {
    // En VTOL, a menos de 200 m del suelo el tren sale solo para aterrizar (pedido del usuario, 15/12).
    const bool sinking = on && s.active && Ld(base, actor + 84) - g_ground_ref < kGearHeight;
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

uint32_t DamageRequest(uint8_t* base, uint32_t actor) { return Lw(base, actor + 548) & 1u; }

void AfterContacts(uint8_t* base, uint32_t actor, uint32_t damage_before) {
  if (damage_before || !DamageRequest(base, actor)) return;
  if (!s.active || s.fm == 0 || Lw(base, actor + 4912) != s.fm) return;
  // Saliendo del modo con velocidad ya de vuelo, el choque es el del juego.
  if (s.leaving && std::hypot(s.vel[0], s.vel[2]) > 40.0f) return;
  Sw(base, actor + 548, Lw(base, actor + 548) & ~1u);
  St(base, actor + 556, 0.0f);
  if (!s.on_terrain)
    REXLOG_WARN("AC6 VTOL: posado en el terreno (bajaba a {:.1f} m/s, altura {:.0f} m)", -s.vel[1], s.pos[1]);
  // Se apoya donde tocó; el contacto se repite en cada paso mientras está posado, así que el suelo no sube.
  s.floor_y = s.on_terrain ? std::max(s.floor_y, s.pos[1]) : s.pos[1];
  s.floor_x = s.pos[0];
  s.floor_z = s.pos[2];
  s.on_terrain = true;
  if (s.vel[1] < 0.0f) s.vel[1] = 0.0f;
}

void AfterStall(uint8_t* base, uint32_t fm) {
  // Solo en el modo: en vuelo normal la pérdida es la del juego (pedido del usuario, 15/12).
  if (s.fm != fm || fm == 0 || !s.active) return;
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
  s.t += dt;
  const float f = s.leaving ? 0.0f : g_fwd.load(std::memory_order_relaxed);
  const float l = s.leaving ? 0.0f : g_lat.load(std::memory_order_relaxed);
  const bool gear = GearOut(base, actor);
  // Rumbo actual: lo giran los pedales (LT y RT) y, con velocidad de avance, el alabeo (viraje coordinado).
  float fx = -Ld(base, actor + 64), fz = -Ld(base, actor + 72);
  float fl = std::sqrt(fx * fx + fz * fz);
  if (fl < 1e-3f) fx = 1, fz = 0, fl = 1;
  fx /= fl, fz /= fl;
  float turn = std::clamp((s.vel[0] * fx + s.vel[2] * fz - kTurnFrom) / (kTurnFull - kTurnFrom), 0.0f, 1.0f);
  turn = s.leaving ? 0.0f : turn * turn * (3.0f - 2.0f * turn);
  // Más deprisa que la velocidad máxima del modo (al entrar volando), el viraje se abre.
  const float speed = std::hypot(s.vel[0], s.vel[2]);
  if (speed > kFwd) turn *= kFwd / speed;
  const float want_yaw =
      s.leaving ? 0.0f : g_yaw.load(std::memory_order_relaxed) * kYawRate + l * turn * kTurnRate;
  s.yaw_rate += (want_yaw - s.yaw_rate) * (1.0f - std::exp(-dt / kTauYaw));
  {
    const auto rotate = [](float& x, float& z, float by) {  // a la derecha con by > 0
      const float c = std::cos(by), sn = std::sin(by), nx = x * c - z * sn;
      z = x * sn + z * c;
      x = nx;
    };
    rotate(fx, fz, s.yaw_rate * dt);
    // En viraje la trayectoria acompaña al morro; parado, los pedales giran el avión sobre sí mismo.
    if (turn > 0.0f) rotate(s.vel[0], s.vel[2], s.yaw_rate * dt * turn);
  }
  const float rx = -fz, rz = fx;  // derecha = adelante × arriba (fila 0; comprobado en el volcado)
  const float ahead = s.vel[0] * fx + s.vel[2] * fz, side = s.vel[0] * rx + s.vel[2] * rz;
  g_ahead.store(ahead, std::memory_order_relaxed);
  // Actitud pedida. Con el eje suelto se inclina en contra de la velocidad que queda (levanta el morro para frenar) y se
  // nivela al pararse. Siempre se mueve un poco, más cuanto más parado está.
  float want_pitch = f > 0.0f ? -f * kNoseDown : -f * kNoseUp;
  float want_roll = l * kBank;
  if (!s.leaving) {
    if (f == 0.0f) want_pitch = ahead > 0.0f ? std::min(ahead / 22.0f, 1.0f) * kNoseUp : std::max(ahead / 18.0f, -1.0f) * 0.25f;
    if (l == 0.0f) want_roll = -std::clamp(side / 18.0f, -1.0f, 1.0f) * 0.30f;
    want_roll = std::clamp(want_roll + std::clamp(s.yaw_rate * ahead / 60.0f, -0.35f, 0.35f), -kBankMax, kBankMax);
    if (gear) want_pitch *= kTiltGear, want_roll *= kTiltGear;
    const float still = (s.grounded || s.on_terrain ? 0.0f : 1.0f) * (1.0f - 0.6f * std::min(1.0f, std::hypot(ahead, side) / 20.0f));
    const float t = float(std::fmod(s.t, 4000.0));
    want_pitch += still * (0.010f * std::sin(0.83f * t) + 0.006f * std::sin(1.9f * t + 1.0f));
    want_roll += still * (0.014f * std::sin(0.67f * t + 2.0f) + 0.008f * std::sin(1.63f * t));
  }
  const auto spring = [dt](float& x, float& v, float target, float w) {
    v += (w * w * (target - x) - 2.0f * kDamp * w * v) * dt;
    x += v * dt;
  };
  spring(s.pitch, s.pitch_rate, want_pitch, kPitchW);
  spring(s.roll, s.roll_rate, want_roll, kRollW);
  s.pitch = std::clamp(s.pitch, -1.2f, 1.2f);
  const float cp = std::cos(s.pitch), sp = std::sin(s.pitch), cr = std::cos(s.roll), sr = std::sin(s.roll);
  const float fw[3] = {fx * cp, sp, fz * cp};
  const float up[3] = {-sp * fx, cp, -sp * fz};  // derecha × adelante, con las alas niveladas
  const float ri[3] = {rx, 0.0f, rz};
  float r[3][3];
  for (int i = 0; i < 3; ++i) {
    r[0][i] = ri[i] * cr - up[i] * sr;
    r[1][i] = up[i] * cr + ri[i] * sr;
    r[2][i] = -fw[i];
  }
  for (uint32_t m : {fm + 256, actor + 32, actor + 112, actor + 3792})
    for (int i = 0; i < 3; ++i)
      for (int j = 0; j < 3; ++j) St(base, m + 16 * i + 4 * j, r[i][j]);
  St(base, fm + 16, s.pitch);
  St(base, fm + 20, std::atan2(-fw[0], -fw[2]));
  if (s.leaving) {
    // Toberas atrás: acelera de frente, recoge la deriva y la velocidad vertical poco a poco.
    const float v = ahead + kExitAcc * dt, k = static_cast<float>(std::exp(-dt / 0.9));
    s.vel[0] = fx * v + rx * side * k;
    s.vel[2] = fz * v + rz * side * k;
    s.vel[1] *= k;
  } else {
    // Con el eje en uso, acelera lo que el avión está inclinado de verdad (llega con el retraso con que se inclina) y lo
    // limita la resistencia del aire, que iguala al empuje a la velocidad máxima. Con el eje suelto, frena hasta pararse.
    const auto drive = [&](float now, float stick, float tilt, float tilt_max, float top) {
      if (stick == 0.0f) {
        const float d = -now, limit = std::clamp(0.2f * std::fabs(now), kAccBrake, kAccMax) * dt;
        float step = std::clamp(d * (1.0f - std::exp(-dt / kTauBrake)), -limit, limit);
        const float least = std::min(std::fabs(d), kAccHold * dt);  // el final, sin cola
        if (std::fabs(step) < least) step = std::copysign(least, d);
        return now + step;
      }
      const float push = kGravity * kTiltGain * std::tan(tilt);
      const float drag = kGravity * kTiltGain * std::tan(tilt_max) / top;
      return now + std::clamp(push - drag * now, -kAccMax, kAccMax) * dt;
    };
    const float pitch_now = std::clamp(-s.pitch, -kNoseUp, kNoseDown), roll_now = std::clamp(s.roll, -kBank, kBank);
    const float nf = drive(ahead, f, pitch_now, f > 0.0f ? kNoseDown : kNoseUp, f > 0.0f ? kFwd : kBack);
    // En viraje el alabeo se gasta en girar, no en deslizar de lado.
    const float nl = drive(side, turn > 0.98f || ahead > kFwd ? 0.0f : l, roll_now * (1.0f - turn), kBank, kLat);
    s.vel[0] = fx * nf + rx * nl;
    s.vel[2] = fz * nf + rz * nl;
    const float v = g_vert.load(std::memory_order_relaxed);
    float want_v = v * (v > 0.0f ? kVert : gear ? kDownGear : kDown);
    if (!s.grounded && !s.on_terrain && std::fabs(v) < 0.05f)
      want_v = 0.25f * std::sin(0.71f * float(std::fmod(s.t, 4000.0)));
    s.vel[1] += std::clamp((want_v - s.vel[1]) * (1.0f - std::exp(-dt / kTauV)), -kAccDown * dt, kAccUp * dt);
  }
  const float* vw = s.vel;
  if (REXCVAR_GET(ac6_flight_probe)) {
    static double s_log = 0;
    if (s.t < s_log || s.t - s_log > 0.5) {
      s_log = s.t;
      REXLOG_WARN("AC6 VTOL: delante {:.1f} lado {:.1f} arriba {:.1f} m/s, morro {:.1f} alabeo {:.1f} grados", ahead, side,
                  s.vel[1], s.pitch * 57.3f, s.roll * 57.3f);
    }
  }
  for (int i = 0; i < 3; ++i) {
    St(base, actor + 160 + 4 * i, s.pos[i]);
    s.pos[i] += vw[i] * dt;
  }
  // Posado en el terreno: no baja del suelo donde tocó. Lejos del punto de contacto o subiendo, el suelo se olvida
  // (el terreno puede ser otro); si vuelve a tocar, el juego avisa otra vez (TerrainContact).
  if (s.on_terrain) {
    if (std::hypot(s.pos[0] - s.floor_x, s.pos[2] - s.floor_z) > 6.0f || s.pos[1] > s.floor_y + 3.0f) {
      s.on_terrain = false;
    } else if (s.pos[1] < s.floor_y) {
      s.pos[1] = s.floor_y;
      if (s.vel[1] < 0.0f) s.vel[1] = 0.0f;
    }
  }
  for (int i = 0; i < 3; ++i) St(base, actor + 80 + 4 * i, s.pos[i]);
  // Velocidad del modelo de vuelo en ejes del avión (km/h), coherente con el desplazamiento.
  for (int i = 0; i < 3; ++i)
    St(base, fm + 1312 + 4 * i, 3.6f * (vw[0] * r[i][0] + vw[1] * r[i][1] + vw[2] * r[i][2]));
  if (s.leaving && ahead * 3.6f >= std::max(kExitSpeed, s.min_speed * 1.6f)) Finish(base);
}

}  // namespace ac6::vtol
