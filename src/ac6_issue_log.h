// AC6Recomp - registro de rendimiento y de errores gráficos para ir
// resolviéndolos. Activo solo si ac6_issue_log_dir no está vacío.
//
// Archivos en esa carpeta (se escriben mientras el juego corre, así que
// sirven aunque el proceso se cierre a la fuerza):
//   rendimiento.csv      cada ac6_perf_log_seconds: FPS, media, 1 % más lento,
//                        peor cuadro, tirones, vuelo
//   tirones.csv          cada cuadro de más de ac6_issue_hitch_ms
//   problemas.log        primera aparición de cada aviso/error distinto
//   problemas-resumen.csv  todos los avisos/errores distintos con sus veces
#pragma once

namespace ac6::issues {

bool Active();

// Después de iniciar el registro del SDK (OnPreSetup).
void Init();

// En cada frontera de cuadro. `t` = segundos desde el primer cuadro.
void OnFrameBoundary(double t, bool flying);

// Para ac6_performance_mode: nivel de registro mínimo que necesita este módulo.
const char* RequiredLogLevel();

}  // namespace ac6::issues
