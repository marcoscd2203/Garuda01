// Player aircraft inventory and weapon updates (US disc).
#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ppc.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstdint>
#include <cmath>
#include <chrono>
#include <mutex>
#include <numbers>

#include "ac6_aircraft16.h"
#include "ac6_ammo.h"
#include "ac6_autotest.h"

REXCVAR_DEFINE_BOOL(ac6_ammo_infinite_gun, false, "AC6/Ammo", "Keep the player's gun ammunition");
REXCVAR_DEFINE_BOOL(ac6_health_bar, false, "AC6/HUD", "Show the player aircraft health bar");
REXCVAR_DEFINE_BOOL(ac6_speed_bar, false, "AC6/HUD", "Show the player aircraft speed bar");
REXCVAR_DEFINE_BOOL(ac6_target_health_bars, false, "AC6/HUD", "Show health bars on allied and enemy aircraft");
REXCVAR_DEFINE_BOOL(ac6_ammo_infinite_missiles, false, "AC6/Ammo", "Keep the player's standard missiles");
REXCVAR_DEFINE_BOOL(ac6_ammo_infinite_special, false, "AC6/Ammo", "Keep the player's special weapons");
REXCVAR_DEFINE_INT32(ac6_ammo_extra_gun, 0, "AC6/Ammo", "Extra gun rounds at mission start, percent (limited-gun difficulties)");
REXCVAR_DEFINE_INT32(ac6_ammo_extra_missiles, 0, "AC6/Ammo", "Extra standard missiles at mission start, percent");
REXCVAR_DEFINE_INT32(ac6_ammo_extra_special, 0, "AC6/Ammo", "Extra special weapons at mission start, percent");
REXCVAR_DEFINE_BOOL(ac6_ammo_log, false, "AC6/Ammo", "Log player weapon inventory changes");

REXCVAR_DEFINE_BOOL(ac6_missile_mod_enabled, false, "AC6/Ammo",
                    "Enable player missile guidance and lock-on distance adjustments");
REXCVAR_DEFINE_INT32(ac6_missile_guidance_percent, 100, "AC6/Ammo",
                    "Player missile steering and tracking cone as a percentage of stock (100 = stock)");

REXCVAR_DEFINE_INT32(ac6_missile_lock_range_percent, 100, "AC6/Ammo",
                    "Player weapon lock-on distance as a percentage of its original value");

namespace {

constexpr uint32_t kGun = 6004;
constexpr uint32_t kMissiles = 6008;
constexpr uint32_t kSpecial = 6012;
constexpr uint32_t kUnlimitedGun = 0xFFFFFFFF;

// Negative means the game has not supplied a HUD health sample.
std::atomic<float> g_health_fraction{-1.0f};
std::atomic<ac6::ammo::SpeedBar> g_speed_bar{ac6::ammo::SpeedBar{-1.0f, 0}};
std::mutex g_marker_mutex;
ac6::ammo::AircraftMarkers g_markers;
std::chrono::steady_clock::time_point g_marker_time;
thread_local ac6::ammo::AircraftMarkers* t_marker_pass = nullptr;
uint32_t g_player = 0;

void InvalidateInventory(uint32_t actor) {
  if (actor != 0 && actor == g_player) {
    g_player = 0;
  }
}

uint32_t PlayerActor(uint8_t* base) {
  const uint32_t system = PPC_LOAD_U32(0x826E4E54);
  const uint32_t manager = system ? PPC_LOAD_U32(system + 0x29FC4) : 0;
  return manager ? PPC_LOAD_U32(manager + 0x1008) : 0;
}

// The counters are 32-bit (the game loads and stores them with lwz/stw, and some aircraft
// carry 300 missiles natively); 9999 keeps them within the four HUD digits.
uint32_t AddAmmo(uint32_t count, int percent) {
  if (count == 0 || count >= 9999 || percent <= 0) {
    return count;
  }
  return std::min<uint32_t>(9999, count + count * std::min(percent, 800) / 100);
}

// The gun counter is not a byte like the missiles (800 rounds in HARD); 9999 keeps it within
// the four HUD digits.
uint32_t AddGunAmmo(uint32_t count, int percent) {
  if (count == 0 || count == kUnlimitedGun || count >= 9999 || percent <= 0) {
    return count;
  }
  return std::min<uint32_t>(9999, count + uint32_t(uint64_t(count) * std::min(percent, 1000) / 100));
}

}  // namespace

namespace ac6::ammo {
float HealthFraction() {
  return REXCVAR_GET(ac6_health_bar) ? g_health_fraction.load(std::memory_order_relaxed) : -1.0f;
}

SpeedBar GetSpeedBar() {
  return REXCVAR_GET(ac6_speed_bar) ? g_speed_bar.load(std::memory_order_relaxed)
                                  : SpeedBar{-1.0f, 0};
}

AircraftMarkers GetAircraftMarkers() {
  if (!REXCVAR_GET(ac6_target_health_bars)) return {};
  std::lock_guard lock(g_marker_mutex);
  if (std::chrono::steady_clock::now() - g_marker_time > std::chrono::milliseconds(150)) return {};
  return g_markers;
}

uint32_t ExtraSpecial(uint32_t count) { return AddAmmo(count, REXCVAR_GET(ac6_ammo_extra_special)); }

void SampleSpeedBar(const uint8_t* base, uint32_t flight_model) {
  constexpr uint32_t kSpeed = 32;
  constexpr uint32_t kHighSpeedReference = 1268;
  constexpr uint32_t kMinimumSpeed = 1280;
  const float speed = std::bit_cast<float>(PPC_LOAD_U32(flight_model + kSpeed));
  const float minimum = std::bit_cast<float>(PPC_LOAD_U32(flight_model + kMinimumSpeed));
  const float maximum = std::bit_cast<float>(PPC_LOAD_U32(flight_model + kHighSpeedReference));
  constexpr float kLowSpeedMargin = 2.5f;
  const float low_speed_warning = std::min(minimum * kLowSpeedMargin, maximum * 0.5f);
  SpeedBar sample{-1.0f, 0};
  if (std::isfinite(speed) && std::isfinite(minimum) && std::isfinite(maximum) &&
      minimum > 0.0f && maximum > minimum) {
    sample.fill = std::clamp(speed / maximum, 0.0f, 1.0f);
    // The correction point is below the speed at which the F-16C can stall.
    sample.color = speed <= low_speed_warning ? 0xFF5D5D
                  : sample.fill >= 0.80f ? 0x87F9A0 : 0xFFC266;
  }
  g_speed_bar.store(sample, std::memory_order_relaxed);
}
}  // namespace ac6::ammo

PPC_EXTERN_FUNC(__imp__rex_sub_822991F8);  // aircraft maximum hit points
PPC_EXTERN_FUNC(__imp__rex_sub_8223EE08);  // HUD world marker pass
PPC_EXTERN_FUNC(__imp__rex_sub_8224EC20);  // clip space to HUD pixels

namespace {
// Pruebas (ac6_autotest_low_pass): objetivos de tierra enemigos vistos en el pase de marcadores.
struct GroundTargets {
  std::array<ac6::autotest::Vec3, 256> pos;
  uint32_t count = 0;
};
thread_local GroundTargets* t_ground = nullptr;
ac6::autotest::Vec3 Vec(uint8_t* base, uint32_t ea) {
  return {std::bit_cast<float>(PPC_LOAD_U32(ea)), std::bit_cast<float>(PPC_LOAD_U32(ea + 4)),
          std::bit_cast<float>(PPC_LOAD_U32(ea + 8))};
}
}  // namespace

PPC_FUNC_IMPL(rex_sub_8223EE08) {
  PPC_FUNC_PROLOGUE();
  const bool bars = REXCVAR_GET(ac6_target_health_bars) && !t_marker_pass;
  const bool low = ac6::autotest::LowPassActive() && !t_ground;
  if (!bars && !low) {
    __imp__rex_sub_8223EE08(ctx, base);
    return;
  }
  ac6::ammo::AircraftMarkers frame;
  GroundTargets ground;
  if (bars) t_marker_pass = &frame;
  if (low) t_ground = &ground;
  __imp__rex_sub_8223EE08(ctx, base);
  if (bars) t_marker_pass = nullptr;
  if (low) {
    t_ground = nullptr;
    if (const uint32_t player = PlayerActor(base)) {
      const ac6::autotest::Vec3 rows[3] = {Vec(base, player + 32), Vec(base, player + 48), Vec(base, player + 64)};
      ac6::autotest::LowPassTargets(Vec(base, player + 80), rows, ground.pos.data(), ground.count);
    }
  }
  if (!bars) return;
  std::lock_guard lock(g_marker_mutex);
  g_markers = frame;
  g_marker_time = std::chrono::steady_clock::now();
}

PPC_FUNC_IMPL(rex_sub_8224EC20) {
  PPC_FUNC_PROLOGUE();
  // This call in the world marker loop still owns both the actor and its projection.
  const bool in_loop = ctx.lr == 0x8223F5A8;
  const bool collect = t_marker_pass && in_loop;
  const uint32_t actor = ctx.r30.u32;
  const uint32_t point = ctx.r3.u32;
  __imp__rex_sub_8224EC20(ctx, base);
  constexpr uint32_t kActorType = 180;
  constexpr uint32_t kActorTeam = 196;
  constexpr uint32_t kCurrentHitPoints = 272;
  if (t_ground && in_loop && actor && t_ground->count < t_ground->pos.size()) {
    const uint32_t player = PlayerActor(base);
    const uint32_t type = PPC_LOAD_U32(actor + kActorType);
    const uint32_t team = PPC_LOAD_U32(actor + kActorTeam);
    const float hp = std::bit_cast<float>(PPC_LOAD_U32(actor + kCurrentHitPoints));
    // Tipos vistos en la misión 4: 1000-1004 y 10200 (tierra), 405/407/409 (aviones), 0 (base propia).
    if (player && actor != player && team && team != PPC_LOAD_U32(player + kActorTeam) && (type < 400 || type >= 500) &&
        std::isfinite(hp) && hp > 0.0f)
      t_ground->pos[t_ground->count++] = Vec(base, actor + 80);
  }
  if (!collect || !actor || t_marker_pass->count == t_marker_pass->slots.size()) return;
  const uint32_t player = PlayerActor(base);
  if (!player || player == actor) return;
  const uint32_t type = PPC_LOAD_U32(actor + kActorType);
  const uint32_t team = PPC_LOAD_U32(actor + kActorTeam);
  // The 4xx actor types are mission aircraft. Exclude scenery, ships and projectiles.
  if (type < 400 || type >= 500 || !team) return;
  const float px = std::bit_cast<float>(PPC_LOAD_U32(point));
  const float py = std::bit_cast<float>(PPC_LOAD_U32(point + 4));
  constexpr float kHudWidth = 1280.0f;
  constexpr float kHudHeight = 720.0f;
  const float x = px / kHudWidth;
  const float y = py / kHudHeight;
  if (!(x >= 0.012f && x <= 0.988f && y >= 0.0f && y <= 0.975f)) return;
  const float current = std::bit_cast<float>(PPC_LOAD_U32(actor + kCurrentHitPoints));
  if (!std::isfinite(current) || current <= 0.0f) return;
  PPCContext health = ctx;
  health.r3.u64 = actor;
  __imp__rex_sub_822991F8(health, base);
  if (!std::isfinite(health.f1.f64) || health.f1.f64 <= 0.0) return;
  const float fraction = static_cast<float>(std::clamp(current / health.f1.f64, 0.0, 1.0));
  const bool friendly = team == PPC_LOAD_U32(player + kActorTeam);
  t_marker_pass->slots[t_marker_pass->count++] = {x, y, fraction, friendly};
}

PPC_FUNC_IMPL(rex_sub_822991F8) {
  PPC_FUNC_PROLOGUE();
  // The native player damage indicator obtains its denominator here.
  const bool sample = ctx.lr == 0x82308A10 && REXCVAR_GET(ac6_health_bar);
  const uint32_t actor = ctx.r3.u32;
  __imp__rex_sub_822991F8(ctx, base);
  if (sample) {
    constexpr uint32_t kCurrentHitPoints = 272;
    const float current = std::bit_cast<float>(PPC_LOAD_U32(actor + kCurrentHitPoints));
    const double maximum = ctx.f1.f64;
    const float fraction = std::isfinite(current) && std::isfinite(maximum) && maximum > 0.0
        ? static_cast<float>(std::clamp(current / maximum, 0.0, 1.0)) : -1.0f;
    g_health_fraction.store(fraction, std::memory_order_relaxed);
  }
}

PPC_EXTERN_FUNC(__imp__rex_sub_8222CF38);  // aircraft inventory initialization
PPC_EXTERN_FUNC(__imp__rex_sub_822322E0);  // loads the stock loadout
PPC_EXTERN_FUNC(__imp__rex_sub_82233E18);  // player weapon update: gun, missiles, special
PPC_EXTERN_FUNC(__imp__rex_sub_8214DE20);  // aircraft selection stats
PPC_EXTERN_FUNC(__imp__rex_sub_821534F8);  // special weapon selection stats

PPC_FUNC_IMPL(rex_sub_8214DE20) {
  PPC_FUNC_PROLOGUE();
  const uint32_t category = ctx.r4.u32;
  const uint32_t stat = ctx.r6.u32;
  const uint32_t result = ctx.r5.u32;
  // El avión 16 responde aquí con sus propios datos.
  if (!ac6::aircraft16::SelectionStat(ctx, base, __imp__rex_sub_8214DE20)) __imp__rex_sub_8214DE20(ctx, base);
  // Only the numeric ammo fields of the current aircraft preview.
  if (category != 231 || stat < 6 || stat > 11 || !result) return;
  const uint32_t stock = PPC_LOAD_U32(result);
  const uint32_t count = stat == 6
      ? AddGunAmmo(stock, REXCVAR_GET(ac6_ammo_extra_gun))
      : AddAmmo(stock, stat == 7 ? REXCVAR_GET(ac6_ammo_extra_missiles)
                                : REXCVAR_GET(ac6_ammo_extra_special));
  if (count != stock) PPC_STORE_U32(result, count);
}

PPC_FUNC_IMPL(rex_sub_821534F8) {
  PPC_FUNC_PROLOGUE();
  const bool preview_count = ctx.r6.u32 != 0 && ctx.r8.u32 == 26;
  const uint32_t result = ctx.r5.u32;
  __imp__rex_sub_821534F8(ctx, base);
  if (preview_count && result) {
    const uint32_t stock = PPC_LOAD_U32(result);
    const uint32_t count = AddAmmo(stock, REXCVAR_GET(ac6_ammo_extra_special));
    if (count != stock) PPC_STORE_U32(result, count);
  }
}

PPC_EXTERN_FUNC(__imp__rex_sub_822D1718);

PPC_FUNC_IMPL(rex_sub_822D1718) {
  PPC_FUNC_PROLOGUE();
  constexpr uint32_t kMissileModelVtable = 0x82063194;
  constexpr uint32_t kProjectileType = 1004;
  constexpr uint32_t kModelOffset = 464;
  constexpr uint32_t kTypeOffset = 180;
  constexpr uint32_t kLaunchActorOffset = 224;
  constexpr uint32_t kAngularSpeed = 104;
  constexpr uint32_t kTrackingCone = 124;
  constexpr uint32_t kTargetAngle = 132;
  constexpr uint32_t kGuidanceFlags = 156;
  const uint32_t missile = ctx.r3.u32;
  const int percent = std::clamp(REXCVAR_GET(ac6_missile_guidance_percent), 100, 300);
  const uint32_t player = percent != 100 && REXCVAR_GET(ac6_missile_mod_enabled) ? PlayerActor(base) : 0;
  const uint32_t projectile = missile - kModelOffset;
  // The steering model is embedded in the projectile. Only the outer actor
  // retains the firing aircraft pointer.
  if (!player || PPC_LOAD_U32(missile) != kMissileModelVtable ||
      PPC_LOAD_U32(projectile + kTypeOffset) != kProjectileType ||
      PPC_LOAD_U32(projectile + kLaunchActorOffset) != player) {
    __imp__rex_sub_822D1718(ctx, base);
    return;
  }

  // The engine rejects steering before it applies the turn-rate clamp if the
  // target falls outside the tracking cone. Widen the cone as well as the rate.
  const uint32_t speed_address = missile + kAngularSpeed;
  const uint32_t cone_address = missile + kTrackingCone;
  const uint32_t original_speed = PPC_LOAD_U32(speed_address);
  const uint32_t original_cone = PPC_LOAD_U32(cone_address);
  const float speed = std::bit_cast<float>(original_speed);
  const float cone = std::bit_cast<float>(original_cone);
  const float factor = percent / 100.0f;
  const float adjusted_speed = speed * factor;
  const float adjusted_cone = std::max(cone, std::min(cone * factor, std::numbers::pi_v<float>));
  PPC_STORE_U32(speed_address, std::bit_cast<uint32_t>(adjusted_speed));
  PPC_STORE_U32(cone_address, std::bit_cast<uint32_t>(adjusted_cone));
  __imp__rex_sub_822D1718(ctx, base);
  PPC_STORE_U32(speed_address, original_speed);
  PPC_STORE_U32(cone_address, original_cone);

  if (REXCVAR_GET(ac6_ammo_log) && speed > 0.0f) {
    static std::atomic<bool> logged{false};
    if (!logged.exchange(true, std::memory_order_relaxed)) {
      REXLOG_ERROR("AC6 missile guidance: angular speed {} -> {}, tracking cone {} -> {}",
                   speed, adjusted_speed, cone, adjusted_cone);
    }
    static std::atomic<bool> logged_outside_stock_cone{false};
    const float angle = std::bit_cast<float>(PPC_LOAD_U32(missile + kTargetAngle));
    if (!(PPC_LOAD_U32(missile + kGuidanceFlags) & 1) &&
        angle >= cone && angle < adjusted_cone &&
        !logged_outside_stock_cone.exchange(true, std::memory_order_relaxed)) {
      REXLOG_ERROR("AC6 missile guidance: tracking at {} rad outside stock cone {}", angle, cone);
    }
  }
}

PPC_EXTERN_FUNC(__imp__rex_sub_82300668);

PPC_FUNC_IMPL(rex_sub_82300668) {
  PPC_FUNC_PROLOGUE();
  constexpr uint32_t kLockComponent = 672;
  const bool acquiring = ctx.lr == 0x82301850 || ctx.lr == 0x82301FF8;
  const int percent = std::clamp(REXCVAR_GET(ac6_missile_lock_range_percent), 100, 300);
  const uint32_t player = acquiring && percent != 100 && REXCVAR_GET(ac6_missile_mod_enabled)
                              ? PlayerActor(base) : 0;
  if (player && ctx.r3.u32 == player + kLockComponent && ctx.f2.f64 > 0.0) {
    // f2 is the maximum distance; f1 holds the separate acquisition angle.
    const double original = ctx.f2.f64;
    ctx.f2.f64 *= percent / 100.0;
    if (REXCVAR_GET(ac6_ammo_log)) {
      static double last_original = 0.0;
      static int last_percent = 0;
      if (original != last_original || percent != last_percent) {
        last_original = original;
        last_percent = percent;
        REXLOG_ERROR("AC6 missile lock range: {} -> {}", original, ctx.f2.f64);
      }
    }
  }
  __imp__rex_sub_82300668(ctx, base);
}

PPC_FUNC_IMPL(rex_sub_8222CF38) {
  PPC_FUNC_PROLOGUE();
  // These callers rebuild weapon state using the current inventory, including
  // during the transition into flight. The other callers supply fresh counts.
  const bool preserves_inventory =
      ctx.lr == 0x822327D0 || ctx.lr == 0x82232960 || ctx.lr == 0x82233854;
  if (!preserves_inventory) {
    InvalidateInventory(ctx.r3.u32);
  }
  __imp__rex_sub_8222CF38(ctx, base);
}

PPC_FUNC_IMPL(rex_sub_822322E0) {
  PPC_FUNC_PROLOGUE();
  // These two callers save the current counts and restore them via 8222CF38.
  // Other callers keep the stock loadout, including when restarting a mission
  // with the same player actor.
  if (ctx.lr != 0x8223294C && ctx.lr != 0x82233840) {
    InvalidateInventory(ctx.r3.u32);
    ac6::aircraft16::OnRearm(base, ctx.r3.u32);
  }
  __imp__rex_sub_822322E0(ctx, base);
}

PPC_FUNC_IMPL(rex_sub_82233E18) {
  PPC_FUNC_PROLOGUE();
  const uint32_t actor = ctx.r3.u32;
  const struct AfterUpdate {  // se sale por dos sitios
    uint8_t* base;
    uint32_t actor;
    ~AfterUpdate() { ac6::aircraft16::AfterWeaponUpdate(base, actor); }
  } after{base, actor != 0 && actor == PlayerActor(base) ? actor : 0};
  if (after.actor) ac6::aircraft16::BeforeWeaponUpdate(ctx, base, actor);
  const bool log = REXCVAR_GET(ac6_ammo_log);
  const std::array infinite = {REXCVAR_GET(ac6_ammo_infinite_gun),
                               REXCVAR_GET(ac6_ammo_infinite_missiles),
                               REXCVAR_GET(ac6_ammo_infinite_special)};
  const int extra_gun = REXCVAR_GET(ac6_ammo_extra_gun);
  const int extra_missiles = REXCVAR_GET(ac6_ammo_extra_missiles);
  const int extra_special = REXCVAR_GET(ac6_ammo_extra_special);
  if ((!log && !infinite[0] && !infinite[1] && !infinite[2] &&
       extra_gun <= 0 && extra_missiles <= 0 && extra_special <= 0) ||
      actor == 0 || actor != PlayerActor(base)) {
    __imp__rex_sub_82233E18(ctx, base);
    return;
  }

  constexpr std::array offsets = {kGun, kMissiles, kSpecial};
  constexpr std::array names = {"gun", "missile", "special"};
  std::array counts = {PPC_LOAD_U32(actor + kGun), PPC_LOAD_U32(actor + kMissiles),
                       PPC_LOAD_U32(actor + kSpecial)};
  if (actor != g_player) {
    g_player = actor;
    counts[0] = AddGunAmmo(counts[0], extra_gun);
    PPC_STORE_U32(actor + kGun, counts[0]);
    counts[1] = AddAmmo(counts[1], extra_missiles);
    counts[2] = AddAmmo(counts[2], extra_special);
    PPC_STORE_U32(actor + kMissiles, counts[1]);
    PPC_STORE_U32(actor + kSpecial, counts[2]);
    if (log) {
      REXLOG_ERROR("AC6 ammo: player {:08X} gun={} missile={} special={}", actor,
                   static_cast<int32_t>(counts[0]), counts[1], counts[2]);
    }
  }

  // Use the native unlimited gun path while firing. Keep the finite inventory
  // for the HUD and for later changes to the option.
  if (infinite[0] && counts[0] != kUnlimitedGun) {
    PPC_STORE_U32(actor + kGun, kUnlimitedGun);
  }
  // The missile paths have no unlimited sentinel. Supply enough rounds for
  // a complete salvo, even when the visible inventory is nearly empty.
  auto firing_counts = counts;
  for (size_t i = 1; i < offsets.size(); ++i) {
    const uint32_t minimum = i == 1 ? 2 : 16;
    if (infinite[i] && counts[i] > 0 && counts[i] < minimum) {
      firing_counts[i] = minimum;
      PPC_STORE_U32(actor + offsets[i], minimum);
    }
  }

  __imp__rex_sub_82233E18(ctx, base);

  for (size_t i = 0; i < offsets.size(); ++i) {
    const uint32_t after = PPC_LOAD_U32(actor + offsets[i]);
    if (infinite[i] && after != counts[i]) {
      PPC_STORE_U32(actor + offsets[i], counts[i]);
    }
    if (log && (i != 0 || !infinite[i]) && after != firing_counts[i]) {
      REXLOG_ERROR("AC6 ammo: {} {} -> {}{}", names[i], firing_counts[i], after,
                   infinite[i] ? " (restored)" : "");
    }
  }
}
