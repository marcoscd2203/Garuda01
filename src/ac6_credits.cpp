// AC6Recomp - créditos de la campaña (dinero del hangar) a gusto del jugador. Trabajo propio.
//
// ac6_credits = 0 (por defecto): no se toca nada; los créditos son los del juego (una campaña nueva empieza
// en 0). Con otro valor, la cuenta del hangar ([ACCOUNT]) pasa a tener esa cantidad: al aplicarlo, al cargar
// una partida y al empezar una campaña nueva. Comprar y vender siguen cambiándola con normalidad.
//
// Dónde están (ingeniería inversa del 28/11/2026, herramientas\re_creditos.ps1): el objeto global de la
// partida (puntero en 0x82765B08, con tabla virtual) lleva en +0x27B84 el bloque de datos de la campaña
// (el mismo formato que save.dat a partir de su cabecera: empieza con 6, 1) y en +0x2DD34 los créditos,
// u32 big-endian (en save.dat, en 0x61B0). La copia de la partida, la que muestra el hangar, está en el bloque
// al que apunta 0x8265F548 (menos 0x60), con los créditos en +0x61B0. Solo se escribe si el bloque tiene esa
// firma.
#include "ac6_credits.h"

#include <algorithm>
#include <cstdint>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/memory.h>
#include <rex/memory/utils.h>

#include "ac6_native_graphics.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

REXCVAR_DEFINE_INT32(ac6_credits, 0, "AC6/Ammo",
                     "Créditos de la campaña: 0 = los del juego (sin cambios); otro valor = la cuenta del "
                     "hangar pasa a tener esa cantidad al aplicarlo, al cargar la partida y en campaña nueva");

namespace ac6::credits {
namespace {

constexpr uint32_t kGameObject = 0x82765B08;
constexpr uint32_t kSaveObject = 0x8265F548;   // apunta 0x60 bytes dentro del bloque de la partida
constexpr uint32_t kCampaignBlock = 0x27B84;
constexpr uint32_t kCredits = 0x2DD34;
constexpr int kMaximum = 99999999;   // ocho cifras, las que caben en [ACCOUNT]

int g_applied = 0;          // valor de ac6_credits aplicado por última vez
uint32_t g_seen = 0;        // créditos vistos en el último sondeo
uint32_t g_replaced = 0;    // créditos de la partida que se sustituyeron (los del juego)

bool Readable(uint8_t* p, size_t n) {
  MEMORY_BASIC_INFORMATION mbi{};
  if (!VirtualQuery(p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT ||
      (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)))
    return false;
  return p + n <= static_cast<uint8_t*>(mbi.BaseAddress) + mbi.RegionSize;
}

}  // namespace

// Dirección (en la memoria del juego) de los créditos de una copia, o 0 si no está o no tiene la firma.
uint32_t CreditsAt(uint8_t* base, uint32_t global, int32_t to_block, uint32_t block_to_credits) {
  if (!Readable(base + global, 4)) return 0;
  const uint32_t ptr = rex::memory::load_and_swap<uint32_t>(base + global);
  if (ptr < 0x40000000 || ptr >= 0xC0000000) return 0;
  const uint32_t block = uint32_t(int64_t(ptr) + to_block);
  if (!Readable(base + block, 8) || !Readable(base + block + block_to_credits, 4)) return 0;
  if (rex::memory::load_and_swap<uint32_t>(base + block) != 6 ||
      rex::memory::load_and_swap<uint32_t>(base + block + 4) != 1)
    return 0;
  return block + block_to_credits;
}

void Poll() {
  const int target = std::clamp(REXCVAR_GET(ac6_credits), 0, kMaximum);
  if (target == 0) {
    g_applied = 0;
    return;
  }
  auto* memory = ac6::graphics::GetCapturedMemory();
  uint8_t* base = memory ? memory->virtual_membase() : nullptr;
  if (!base) return;
  // Las dos copias de los datos de la campaña: la de la partida (la que muestra y usa el hangar) y la del
  // juego en curso. Bloque = 6, 1, ...; créditos 0x61A0 bytes después.
  const uint32_t copies[] = {
      CreditsAt(base, kSaveObject, -0x60 + 0x10, 0x61A0),
      CreditsAt(base, kGameObject, int32_t(kCampaignBlock), kCredits - kCampaignBlock),
  };
  const uint32_t main = copies[0] ? copies[0] : copies[1];
  if (!main) return;
  const uint32_t current = rex::memory::load_and_swap<uint32_t>(base + main);
  const bool changed_setting = g_applied != target;
  const bool new_campaign = current == 0;
  const bool loaded_save = g_seen == 0 && current != 0 && current != uint32_t(target);
  // Mientras se carga, el juego vuelve a copiar los datos de la partida: si una copia vuelve a tener los
  // créditos que se sustituyeron, se aplica otra vez. Comprar (baja) o ganar créditos (sube) no lo dispara.
  bool reloaded = false;
  for (uint32_t at : copies)
    if (at && g_replaced != 0 && rex::memory::load_and_swap<uint32_t>(base + at) == g_replaced &&
        g_replaced != uint32_t(target))
      reloaded = true;
  if (changed_setting || new_campaign || loaded_save || reloaded) {
    if (current != uint32_t(target) && !reloaded) g_replaced = current;
    for (uint32_t at : copies)
      if (at) rex::memory::store_and_swap<uint32_t>(base + at, uint32_t(target));
    if (current != uint32_t(target) && !reloaded)
      REXLOG_ERROR("AC6 créditos: cuenta {} -> {} (ac6_credits)", current, target);
    g_applied = target;
    g_seen = uint32_t(target);
    return;
  }
  g_seen = current;
}

}  // namespace ac6::credits
