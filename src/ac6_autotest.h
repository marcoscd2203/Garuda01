// AC6Recomp - pruebas automáticas: guion de mando, registro de rendimiento y
// detección de vuelo. Todo inactivo salvo que se pidan sus cvars.
#pragma once

#include <cstdint>

namespace rex::ui {
class Presenter;
}

namespace ac6::autotest {

// Llamado en cada frontera de cuadro del juego (hilo de la GPU).
void OnFrameBoundary();

// Llamado en cada paso de física del jugador (hilo del juego).
void NotifyFlightStep();

// True si hay un guion de mando cargado (ac6_pad_script no vacío).
bool PadScriptActive();
bool IsInFlight();
// Segundos desde el primer cuadro (el reloj de los nombres de las capturas); -1 si aún no hay.
double GameSeconds();
// Si el último vuelo detectado sigue activo (sufijo "-vuelo" de las capturas).
bool FlyingForCaptures();

// Aplica el guion sobre un XINPUT_STATE del juego (big-endian, en memoria
// invitada) tras el sondeo de user 0. `ret` es el código que devolvió el
// sondeo: si no había mando (0x48F) y hay guion, se sintetiza uno.
void ApplyPadScript(uint8_t* base, uint32_t state_ptr, uint32_t& ret);

// Pasada baja de prueba (ac6_autotest_low_pass = altura en metros sobre los objetivos): el piloto de prueba
// vuela hacia el objetivo de tierra enemigo más cercano y dispara misiles. Los objetivos salen del pase de
// marcadores del HUD (hilo del juego): posición del jugador, su orientación (filas derecha, arriba y -adelante)
// y la posición de cada objetivo.
bool LowPassActive();
struct Vec3 {
  float x, y, z;
};
void LowPassTargets(const Vec3& pos, const Vec3 rows[3], const Vec3* targets, uint32_t count);

// Con --hidden (cvar `hidden`), mantiene oculta la ventana del juego.
// Se llama al cargar la configuración, antes de abrir la ventana.
void StartHiddenWindowWatcher();

// Con ac6_screenshot_dir, guarda cada ac6_screenshot_seconds una captura BMP de
// la imagen del juego (antes de presentarla, así que funciona con --hidden).
void StartScreenshotThread(rex::ui::Presenter* presenter);
void StopScreenshotThread();
// Cierre: marca el paso en curso; si el cierre pasa de 6 s, vuelca las pilas de todos los hilos (una vez).
void ShutdownStep(const char* step);
// Pruebas: el medidor del menú F4 encendido para la línea 'AC6 medidor:' (ac6_perf_sysmon).
bool PerfSysmonActive();

}  // namespace ac6::autotest
