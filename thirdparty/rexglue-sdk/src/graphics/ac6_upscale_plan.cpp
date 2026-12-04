// AC6Recomp: plan del reescalado temporal y jitter para la composición Vulkan (ver ac6_upscale.h). Código propio.

#include <rex/graphics/ac6_upscale.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ui/presenter.h>


REXCVAR_DECLARE(std::string, present_effect);

REXCVAR_DEFINE_STRING(ac6_fsr3_output, "", "GPU",
                      "AC6Recomp (pruebas): tamaño de salida de FSR 3.1 forzado, p. ej. "
                      "1920x1080 (vacío = tamaño de la ventana)");
REXCVAR_DEFINE_DOUBLE(ac6_fsr3_near_static, 40.0, "GPU",
                      "AC6Recomp: distancia bajo la cual los píxeles se tratan como unidos a la "
                      "cámara (el avión propio) y no se reproyectan");
REXCVAR_DEFINE_DOUBLE(ac6_fsr3_static_distance, 100.0, "GPU",
                      "AC6Recomp: distancia mínima de un objeto para usarlo como referencia de "
                      "la cámara");
REXCVAR_DEFINE_DOUBLE(ac6_fsr3_sharpness, 0.5, "GPU",
                      "AC6Recomp: nitidez adicional de FSR 3.1 (0 = ninguna, 1 = máxima)");
REXCVAR_DEFINE_DOUBLE(ac6_nis_sharpness, 0.5, "GPU",
                      "AC6Recomp: nitidez de NVIDIA Image Scaling (0 = ninguna, 1 = máxima)");
REXCVAR_DEFINE_DOUBLE(ac6_upscale_jitter_scale, 1.0, "GPU",
                      "AC6Recomp (pruebas): factor del jitter que se declara a DLSS y XeSS");
REXCVAR_DEFINE_BOOL(ac6_fsr_prehud, true, "GPU",
                    "AC6Recomp: reescala la escena sin la interfaz, que se dibuja aparte");
REXCVAR_DEFINE_BOOL(ac6_fsr_objects, true, "GPU",
                    "AC6Recomp: vectores de movimiento de cada objeto al reescalar");
REXCVAR_DEFINE_BOOL(ac6_frame_generation, false, "GPU",
                    "AC6Recomp: genera con AMD FSR 3 un cuadro intermedio entre cada dos del juego, en vuelo, "
                    "con FSR 3.1.6, DLSS o XeSS");
REXCVAR_DEFINE_BOOL(ac6_frame_generation_only, false, "GPU",
                    "AC6Recomp (pruebas): presenta solo los cuadros generados");
REXCVAR_DEFINE_BOOL(ac6_fsr_reset_without_camera, true, "GPU",
                    "Reescalado temporal: sin cámara reconocida en un cuadro con escena, sin historial (evita "
                    "los fantasmas de las cinemáticas)");
REXCVAR_DEFINE_BOOL(ac6_fsr3_log, false, "GPU",
                    "AC6Recomp: registra el estado de FSR 3.1 cada 5 s");
REXCVAR_DEFINE_BOOL(ac6_fsr_exact_camera, true, "GPU",
                    "Reescalado temporal con la cámara real de la escena (ACE_mWorldViewProj · ACE_mWorld⁻¹) en vez de "
                    "estimarla con los draws lejanos");
REXCVAR_DEFINE_DOUBLE(ac6_fsr_cut_distance, 400.0, "GPU",
                      "Corte de plano: la cámara salta más de esta distancia entre dos cuadros (reinicia el historial)");
REXCVAR_DEFINE_DOUBLE(ac6_fsr_cut_angle, 40.0, "GPU",
                      "Corte de plano: la cámara gira más de estos grados entre dos cuadros (reinicia el historial)");
REXCVAR_DEFINE_BOOL(ac6_fsr_cinematics, true, "GPU",
                    "AC6Recomp: en las cinemáticas del motor, movimiento por objeto aunque no haya "
                    "referencia lejana de cámara, sin la zona quieta del avión propio y reinicio en "
                    "los cortes de plano (quita los fantasmas)");

// Cinemática del motor en curso (src/render_hooks.cpp).
namespace ac6 {
bool CinematicPlaying();
}

namespace rex::graphics {


namespace {

struct Mat4 {
  double m[4][4];
};

bool Invert(const Mat4& in, Mat4& out) {
  double a[4][8];
  for (int r = 0; r < 4; ++r) {
    for (int c = 0; c < 4; ++c) {
      a[r][c] = in.m[r][c];
      a[r][c + 4] = r == c ? 1.0 : 0.0;
    }
  }
  for (int c = 0; c < 4; ++c) {
    int p = c;
    for (int r = c + 1; r < 4; ++r) {
      if (std::abs(a[r][c]) > std::abs(a[p][c])) p = r;
    }
    if (std::abs(a[p][c]) < 1e-30) return false;
    if (p != c) {
      for (int k = 0; k < 8; ++k) std::swap(a[p][k], a[c][k]);
    }
    double inv = 1.0 / a[c][c];
    for (int k = 0; k < 8; ++k) a[c][k] *= inv;
    for (int r = 0; r < 4; ++r) {
      if (r == c) continue;
      double f = a[r][c];
      if (f == 0.0) continue;
      for (int k = 0; k < 8; ++k) a[r][k] -= f * a[c][k];
    }
  }
  for (int r = 0; r < 4; ++r) {
    for (int c = 0; c < 4; ++c) out.m[r][c] = a[r][c + 4];
  }
  return true;
}

Mat4 Mul(const Mat4& a, const Mat4& b) {
  Mat4 o{};
  for (int r = 0; r < 4; ++r) {
    for (int c = 0; c < 4; ++c) {
      double s = 0.0;
      for (int k = 0; k < 4; ++k) s += a.m[r][k] * b.m[k][c];
      o.m[r][c] = s;
    }
  }
  return o;
}

Mat4 Identity() {
  Mat4 o{};
  for (int i = 0; i < 4; ++i) o.m[i][i] = 1.0;
  return o;
}

// Proyecta un punto de clip (vector fila) con R y devuelve el NDC anterior.
bool Reproject(const Mat4& r, double x, double y, double z, double& ox, double& oy) {
  double v[4] = {x, y, z, 1.0};
  double o[4] = {};
  for (int c = 0; c < 4; ++c) {
    for (int k = 0; k < 4; ++k) o[c] += v[k] * r.m[k][c];
  }
  if (o[3] <= 1e-9) return false;
  ox = o[0] / o[3];
  oy = o[1] / o[3];
  return true;
}

double Halton(uint32_t index, uint32_t base) {
  double f = 1.0, r = 0.0;
  while (index > 0) {
    f /= base;
    r += f * (index % base);
    index /= base;
  }
  return r;
}

struct State {
  // Draws registrados (clave → matriz) del cuadro actual y del anterior.
  std::unordered_map<uint64_t, Mat4> draws_cur, draws_prev;
  // Jitter.
  uint32_t jitter_index = 0;
  uint32_t jitter_phases = 8;
  float jitter_x = 0.0f, jitter_y = 0.0f;  // píxeles host
  bool jitter_on = false;
  // Estadística para el registro.
  uint32_t log_cuts = 0, log_exact = 0;
  uint32_t log_candidates = 0, log_inliers = 0, log_frames = 0, log_resets = 0,
           log_depth = 0, log_prehud = 0;
  std::chrono::steady_clock::time_point last_frame{}, last_log{};
};
State g_state;
std::atomic<bool> g_active{false};
std::atomic<bool> g_active_checked{false};
std::atomic<bool> g_accumulating{false};  // FSR acumuló el último cuadro
std::atomic<uint32_t> g_phases{8};
// Movimiento por objeto.
std::mutex g_dynamic_mutex;
std::shared_ptr<const std::unordered_set<uint64_t>> g_dynamic;
std::vector<std::pair<uint64_t, std::array<float, 16>>> g_all_cur, g_all_prev, g_objects;
std::unordered_map<uint64_t, uint32_t> g_dynamic_age;  // clave -> cuadros que le quedan
// Cámara exacta del cuadro actual y del anterior (vista-proyección, vector fila).
struct ExactCamera {
  bool valid = false;
  Mat4 vp{};
  double pos[3] = {}, fwd[3] = {};
  uint32_t votes = 0, seen = 0;
};
ExactCamera g_cam_cur, g_cam_prev;

}  // namespace

namespace ac6fsr {

namespace {
// Reescalador elegido (present_effect), fijo durante la ejecución.
enum class Mode { kNone, kFsr3, kDlss, kXess, kNis };
Mode Selected() {
  static const Mode mode = [] {
    const std::string e = REXCVAR_GET(present_effect);
    return e == "fsr3" ? Mode::kFsr3 : e == "dlss" ? Mode::kDlss : e == "xess" ? Mode::kXess
           : e == "nis" ? Mode::kNis : Mode::kNone;
  }();
  return mode;
}
}  // namespace

bool Active() {
  if (!g_active_checked.load(std::memory_order_acquire)) {
    g_active.store(Selected() == Mode::kFsr3 ||
                       Selected() == Mode::kDlss || Selected() == Mode::kXess,
                   std::memory_order_relaxed);
    g_active_checked.store(true, std::memory_order_release);
  }
  return g_active.load(std::memory_order_relaxed);
}

void RecordDraw(uint64_t key, const float* rows16) {
  Mat4 m;
  for (int r = 0; r < 4; ++r) {
    for (int c = 0; c < 4; ++c) m.m[r][c] = rows16[r * 4 + c];
  }
  g_state.draws_cur[key] = m;
}

bool PrehudEnabled() { return REXCVAR_GET(ac6_fsr_prehud); }

std::shared_ptr<const std::unordered_set<uint64_t>> DynamicKeys() {
  std::lock_guard lock(g_dynamic_mutex);
  return g_dynamic;
}

bool GetJitter(float& x_pixels, float& y_pixels) {
  if (!g_state.jitter_on) return false;
  x_pixels = g_state.jitter_x;
  y_pixels = g_state.jitter_y;
  return true;
}

bool NextExternalJitter(float& x_pixels, float& y_pixels) {
  static uint32_t index = 0;
  if (!Active() || !g_accumulating.load(std::memory_order_relaxed)) return false;
  index = (index + 1) % g_phases.load(std::memory_order_relaxed);
  x_pixels = float(Halton(index + 1, 2) - 0.5);
  y_pixels = float(Halton(index + 1, 3) - 0.5);
  return true;
}

}  // namespace ac6fsr


namespace ac6fsr {
namespace {

struct External {
  bool valid = false;
  bool depth = false;
  float jitter_x = 0.0f, jitter_y = 0.0f;
};
External g_ext;

// Estado del reescalado: cuadro, tamaño del último reescalado y acumulación.
struct Gpu {
  uint64_t frame = 1;
  uint32_t ctx_rw = 0, ctx_rh = 0, ctx_ow = 0, ctx_oh = 0;
  bool dispatched = false;  // se acumuló este cuadro sin reinicio (el jitter solo sigue si lo hay)
  bool reset_next = true;
};
Gpu g;

// Objetos con matriz propia por cuadro (en las cinemáticas se mueven 300-450 draws a la vez).
constexpr uint32_t kMaxObjects = 1023;

}  // namespace

bool PlanOutput(uint32_t render_width, uint32_t render_height, uint32_t& output_width,
                uint32_t& output_height) {
  const bool nis = rex::graphics::ac6fsr::Selected() == rex::graphics::ac6fsr::Mode::kNis;
  if ((!rex::graphics::ac6fsr::Active() && !nis) || !render_width || !render_height) return false;
  uint32_t sw = 0, sh = 0;
  const std::string forced = REXCVAR_GET(ac6_fsr3_output);
  if (!forced.empty()) {
    unsigned fw = 0, fh = 0;
    if (std::sscanf(forced.c_str(), "%ux%u", &fw, &fh) == 2) {
      sw = fw;
      sh = fh;
    }
  }
  if (!sw || !sh) {
    if (!rex::ui::GetPresentSurfaceSize(&sw, &sh) || !sw || !sh) return false;
  }
  // Conserva la proporción de la imagen del juego dentro de la ventana.
  uint64_t w = uint64_t(sh) * render_width / render_height;
  uint64_t h = sh;
  if (w > sw) {
    w = sw;
    h = uint64_t(sw) * render_height / render_width;
  }
  if (nis && (w > render_width * 2ull || h > render_height * 2ull)) {  // NIS amplía hasta 2x
    w = render_width * 2ull;
    h = render_height * 2ull;
  }
  if (w <= render_width || h <= render_height) {  // nada que ampliar: antialiasing temporal nativo
    w = render_width;
    h = render_height;
  }
  output_width = uint32_t(w);
  output_height = uint32_t(h);
  return true;
}

namespace {

// Elige la reproyección de cámara entre los draws que se repiten (medoide).
bool ComputeReprojection(Mat4& r_out, uint32_t& candidates, uint32_t& inliers,
                         double& fov_y) {
  struct Cand {
    Mat4 r;
    double disp[8];
    double fov = 0.0;
  };
  std::vector<Cand> cands;
  const double min_w = REXCVAR_GET(ac6_fsr3_static_distance);
  fov_y = 0.0;
  for (const auto& [key, cur] : g_state.draws_cur) {
    if (std::abs(cur.m[3][3]) < min_w) continue;  // |w| del origen: lejos = mundo, cerca = avión propio
    auto it = g_state.draws_prev.find(key);
    if (it == g_state.draws_prev.end()) continue;
    Mat4 inv;
    if (!Invert(cur, inv)) continue;
    Cand c;
    c.r = Mul(inv, it->second);
    static const double pts[4][2] = {{-0.5, -0.5}, {0.5, -0.5}, {-0.5, 0.5}, {0.5, 0.5}};
    bool ok = true;
    for (int i = 0; i < 4 && ok; ++i) {
      ok = Reproject(c.r, pts[i][0], pts[i][1], 0.002, c.disp[i * 2], c.disp[i * 2 + 1]);
      c.disp[i * 2] -= pts[i][0];
      c.disp[i * 2 + 1] -= pts[i][1];
    }
    if (!ok) continue;
    {
      double sy = std::sqrt(cur.m[0][1] * cur.m[0][1] + cur.m[1][1] * cur.m[1][1] +
                            cur.m[2][1] * cur.m[2][1]);
      if (sy > 1e-6) c.fov = 2.0 * std::atan(1.0 / sy);
    }
    cands.push_back(c);
    if (cands.size() >= 96) break;
  }
  candidates = uint32_t(cands.size());
  inliers = 0;
  // Diagnóstico: muestra de los draws registrados (distancia del origen y si coinciden).
  static auto last_dump = std::chrono::steady_clock::time_point();
  if (REXCVAR_GET(ac6_fsr3_log) &&
      std::chrono::steady_clock::now() - last_dump >= std::chrono::seconds(10)) {
    last_dump = std::chrono::steady_clock::now();
    uint32_t n = 0, matched = 0;
    std::string s;
    for (const auto& [key, cur] : g_state.draws_cur) {
      bool m = g_state.draws_prev.count(key) != 0;
      matched += m;
      if (n++ < 40) {
        char b[64];
        std::snprintf(b, sizeof(b), " %.1f%s", cur.m[3][3], m ? "" : "*");
        s += b;
      }
    }
    REXLOG_WARN("AC6 FSR 3.1 draws: {} registrados, {} repetidos; w:{}", g_state.draws_cur.size(),
                matched, s);
  }
  if (cands.empty()) return false;
  auto dist = [](const Cand& a, const Cand& b) {
    double s = 0.0;
    for (int i = 0; i < 8; ++i) s += std::abs(a.disp[i] - b.disp[i]);
    return s;
  };
  size_t best = 0;
  double best_sum = 1e300;
  for (size_t i = 0; i < cands.size(); ++i) {
    double s = 0.0;
    for (size_t j = 0; j < cands.size(); ++j) s += std::min(dist(cands[i], cands[j]), 1.0);
    if (s < best_sum) {
      best_sum = s;
      best = i;
    }
  }
  for (const Cand& c : cands) {
    if (dist(c, cands[best]) < 0.01) ++inliers;
  }
  if (inliers < 2 && cands.size() > 2) return false;
  fov_y = cands[best].fov;
  r_out = cands[best].r;
  return true;
}

}  // namespace

namespace {

bool Finite(const std::array<float, 16>& m) {
  for (const float v : m)
    if (!std::isfinite(v)) return false;
  return true;
}

Mat4 ToMat(const std::array<float, 16>& a) {
  Mat4 m;
  for (int i = 0; i < 16; ++i) m.m[i / 4][i % 4] = a[i];
  return m;
}

// Puntos del objeto (origen y un punto a 5 unidades por eje) en NDC; falso si alguno queda detrás.
bool ObjectPoints(const std::array<float, 16>& m, double (&out)[4][3]) {
  for (int i = 0; i < 4; ++i) {
    double v[4];
    for (int c = 0; c < 4; ++c) v[c] = double(m[12 + c]) + (i ? 5.0 * m[(i - 1) * 4 + c] : 0.0);
    if (v[3] < 0.1) return false;
    for (int c = 0; c < 3; ++c) out[i][c] = v[c] / v[3];
  }
  return true;
}

// Draws del cuadro anterior ordenados por clave, con sus puntos ya proyectados.
struct PrevPoints {
  uint64_t key = 0;
  uint32_t index = 0;
  bool ok = false;
  double p[4][3];
};
std::vector<PrevPoints> g_prev_points;

// Matriz del cuadro anterior del mismo objeto. Entre varios con la misma malla, el más cercano a donde
// estaría si no se moviera. disp: mayor desplazamiento propio (NDC).
const std::array<float, 16>* PreviousMatrix(uint64_t key, const std::array<float, 16>& cur, const Mat4& r,
                                            double& disp) {
  const auto first = std::lower_bound(g_prev_points.begin(), g_prev_points.end(), key,
                                      [](const PrevPoints& a, uint64_t k) { return a.key < k; });
  if (first == g_prev_points.end() || first->key != key) return nullptr;
  double p[4][3], predicted[4][2];
  if (!ObjectPoints(cur, p)) return nullptr;
  for (int i = 0; i < 4; ++i)
    if (!Reproject(r, p[i][0], p[i][1], p[i][2], predicted[i][0], predicted[i][1])) return nullptr;
  const std::array<float, 16>* best = nullptr;
  disp = 1e9;
  for (auto it = first; it != g_prev_points.end() && it->key == key; ++it) {
    if (it - first >= 64) return nullptr;  // decorado repetido
    if (!it->ok) continue;
    double d = 0.0;
    for (int k = 0; k < 4 && d < disp; ++k)
      d = std::max(d, std::max(std::abs(it->p[k][0] - predicted[k][0]), std::abs(it->p[k][1] - predicted[k][1])));
    if (d < disp) {
      disp = d;
      best = &g_all_prev[it->index].second;
      if (d <= 0.0006) break;  // quieto
    }
  }
  return best;
}

// Publica los draws que se mueven por su cuenta y escribe las matrices de los que traen número.
// max_disp: desplazamiento propio máximo (NDC) para aceptar la pareja del cuadro anterior. En vuelo 0,5
// evita emparejar mal copias de la misma malla; en cinemática la cámara sigue a aviones que respecto al
// fondo se desplazan mucho más, y si se descartan reciben el vector del fondo (fantasmas).
uint32_t UpdateObjects(const Mat4& r, bool have_r, double max_disp, float* out) {
  if (!have_r || !REXCVAR_GET(ac6_fsr_objects)) {
    std::lock_guard lock(g_dynamic_mutex);
    g_dynamic.reset();
    return 0;
  }
  g_prev_points.resize(g_all_prev.size());
  for (uint32_t i = 0; i < g_all_prev.size(); ++i) {
    g_prev_points[i].key = g_all_prev[i].first;
    g_prev_points[i].index = i;
    g_prev_points[i].ok = ObjectPoints(g_all_prev[i].second, g_prev_points[i].p);
  }
  std::sort(g_prev_points.begin(), g_prev_points.end(), [](const PrevPoints& a, const PrevPoints& b) {
    return a.key != b.key ? a.key < b.key : a.index < b.index;
  });
  for (const auto& [key, m] : g_all_cur) {
    double disp = 0.0;
    if (PreviousMatrix(key, m, r, disp) && disp > 0.0006 && disp < max_disp) g_dynamic_age[key] = 30;
  }
  auto keys = std::make_shared<std::unordered_set<uint64_t>>();
  for (auto it = g_dynamic_age.begin(); it != g_dynamic_age.end();) {
    if (!it->second--) {
      it = g_dynamic_age.erase(it);
    } else {
      keys->insert(it->first);
      ++it;
    }
  }
  {
    std::lock_guard lock(g_dynamic_mutex);
    g_dynamic = std::move(keys);
  }
  const uint32_t count = std::min<uint32_t>(uint32_t(g_objects.size()), kMaxObjects);
  for (uint32_t i = 0; i < count; ++i) {
    Mat4 o = r, inv;
    double disp = 0.0;
    if (const auto* before = PreviousMatrix(g_objects[i].first, g_objects[i].second, r, disp);
        before && disp < max_disp && Invert(ToMat(g_objects[i].second), inv))
      o = Mul(inv, ToMat(*before));
    for (int k = 0; k < 16; ++k) out[i * 16 + k] = float(o.m[k / 4][k % 4]);
  }
  return count;
}

// Cámara y reinicio del cuadro.
struct CameraPlan {
  Mat4 r;
  bool have_r = false, cinematic = false, reset = false, exact = false;
  double fov = 0.0, move = 0.0, turn = 0.0;
  uint32_t candidates = 0, inliers = 0;
};

// Ruta del último cuadro reescalado: si cambia, el historial no sirve y se reinicia.
int g_last_path = -1;

CameraPlan PlanCamera(int path) {
  CameraPlan p;
  const bool switched = g_last_path != path;
  g_last_path = path;
  p.r = Identity();
  bool cut = false;
  // La cámara real (validada con todos los draws del cuadro, ver PickCamera) va primero; si falta en este cuadro o
  // en el anterior, se estima con los draws lejanos que se repiten.
  if (REXCVAR_GET(ac6_fsr_exact_camera) && g_cam_cur.valid && g_cam_prev.valid) {
    // Cámara real: R = VP_actual⁻¹ · VP_anterior, sin estimar nada.
    Mat4 inv;
    if (Invert(g_cam_cur.vp, inv)) {
      p.r = Mul(inv, g_cam_prev.vp);
      p.have_r = p.exact = true;
      p.candidates = p.inliers = g_cam_cur.votes;
      const auto& m = g_cam_cur.vp.m;
      const double sy = std::sqrt(m[0][1] * m[0][1] + m[1][1] * m[1][1] + m[2][1] * m[2][1]);
      if (sy > 1e-6) p.fov = 2.0 * std::atan(1.0 / sy);
    }
    {
      double d2 = 0.0, dot = 0.0;
      for (int i = 0; i < 3; ++i) {
        d2 += (g_cam_cur.pos[i] - g_cam_prev.pos[i]) * (g_cam_cur.pos[i] - g_cam_prev.pos[i]);
        dot += g_cam_cur.fwd[i] * g_cam_prev.fwd[i];
      }
      const double angle = std::acos(std::clamp(dot, -1.0, 1.0)) * 57.29577951308232;
      cut = std::sqrt(d2) > REXCVAR_GET(ac6_fsr_cut_distance) || angle > REXCVAR_GET(ac6_fsr_cut_angle);
      p.move = std::sqrt(d2);
      p.turn = angle;
    }
  }
  if (!p.exact) p.have_r = ComputeReprojection(p.r, p.candidates, p.inliers, p.fov);
  p.reset = g.reset_next || switched || cut;
  if (cut) ++g_state.log_cuts;
  // Cinemáticas: la cámara suele ir cerca de los aviones, sin draws lejanos que sirvan de referencia.
  p.cinematic = REXCVAR_GET(ac6_fsr_cinematics) && ::ac6::CinematicPlaying();
  static bool prev_cinematic = false;
  if (p.cinematic != prev_cinematic) p.reset = true;  // entra o sale de la cinemática
  prev_cinematic = p.cinematic;
  // Corte de escena: había referencias de cámara y ya no se repite ninguna.
  static uint32_t prev_candidates = 0;
  if (!p.exact && !p.candidates && prev_candidates >= 4) p.reset = true;
  // En cinemática, referencias que no se ponen de acuerdo = cambio de plano.
  if (!p.exact && p.cinematic && !p.have_r && p.candidates > 2) p.reset = true;
  prev_candidates = p.candidates;
  // Draws de escena sin cámara que los explique (cinemáticas: la cámara va pegada a los aviones y todos los draws
  // quedan cerca, por debajo de ac6_fsr3_static_distance): acumular con movimiento nulo deja estelas de todo lo que
  // se mueve (fantasmas). Sin cámara, el cuadro se reescala sin historial (y sin jitter, que solo sigue si se acumula).
  if (!p.have_r && !g_state.draws_cur.empty() && REXCVAR_GET(ac6_fsr_reset_without_camera)) p.reset = true;
  if (p.have_r) {
    double x, y;
    if (!Reproject(p.r, 0.0, 0.0, 0.002, x, y) || std::abs(x) > (p.exact ? 1.5 : 0.75) ||
        std::abs(y) > (p.exact ? 1.5 : 0.75)) {
      p.reset = true;  // corte de cámara
    }
  } else {
    p.r = Identity();
  }
  return p;
}

// Constantes de ac6_fsr_motion.
void MotionConstants(uint32_t* c, const CameraPlan& p, float jx, float jy, uint32_t rw, uint32_t rh,
                     bool have_depth, bool hud_mask, uint32_t objects) {
  float* cf = reinterpret_cast<float*>(c);
  for (int i = 0; i < 4; ++i) {
    for (int k = 0; k < 4; ++k) cf[i * 4 + k] = float(p.r.m[i][k]);
  }
  cf[16] = 2.0f * jx / float(rw);
  cf[17] = -2.0f * jy / float(rh);
  cf[18] = 1.0f / float(rw);
  cf[19] = 1.0f / float(rh);
  c[20] = rw;
  c[21] = rh;
  // Profundidad invertida e infinita: d ≈ 1 / distancia.
  cf[22] = float(1.0 / std::max(1.0, double(REXCVAR_GET(ac6_fsr3_near_static))));
  // En cinemática no hay avión propio pegado a la cámara: todo se reproyecta.
  if (p.cinematic) cf[22] = 1.0e30f;
  if (!have_depth) cf[22] = -1.0f;  // sin profundidad: todos los vectores a cero
  c[23] = hud_mask ? 1u : 0u;
  c[24] = objects;
}

float FrameDeltaMs() {
  float dt_ms = 16.67f;
  if (g_state.last_frame.time_since_epoch().count()) {
    dt_ms = std::clamp(
        std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - g_state.last_frame).count(),
        1.0f, 100.0f);
  }
  return dt_ms;
}

}  // namespace

namespace {
void PickCamera(const std::vector<std::array<float, 16>>& cams, const ExternalDraws& draws);
}  // namespace

void SetExternalFrame(bool depth,
                      float jitter_x, float jitter_y, const ExternalDraws& draws, const ExternalDraws& objects,
                      const std::vector<std::array<float, 16>>& cameras) {
  g_ext = {true, depth, jitter_x, jitter_y};
  PickCamera(cameras, draws);
  g_all_cur.clear();
  for (const auto& d : draws)
    if (Finite(d.second)) g_all_cur.push_back(d);
  g_objects = objects;
  g_state.draws_cur.clear();
  for (const auto& [key, m] : draws) rex::graphics::ac6fsr::RecordDraw(key, m.data());
  if (depth) ++g_state.log_depth;
}

namespace {
// Centro de la cámara (x = y = w = 0 en clip) y dirección de la vista (columna w).
bool CameraPose(const Mat4& vp, double (&pos)[3], double (&fwd)[3]) {
  const int cols[3] = {0, 1, 3};
  double a[3][4];
  for (int r = 0; r < 3; ++r) {
    for (int k = 0; k < 3; ++k) a[r][k] = vp.m[k][cols[r]];
    a[r][3] = -vp.m[3][cols[r]];
  }
  for (int c = 0; c < 3; ++c) {
    int p = c;
    for (int r = c + 1; r < 3; ++r)
      if (std::abs(a[r][c]) > std::abs(a[p][c])) p = r;
    if (!(std::abs(a[p][c]) > 1e-12)) return false;
    for (int k = 0; k < 4; ++k) std::swap(a[p][k], a[c][k]);
    for (int r = 0; r < 3; ++r) {
      if (r == c) continue;
      const double f = a[r][c] / a[c][c];
      for (int k = 0; k < 4; ++k) a[r][k] -= f * a[c][k];
    }
  }
  for (int i = 0; i < 3; ++i) pos[i] = a[i][3] / a[i][i];
  const double len = std::sqrt(vp.m[0][3] * vp.m[0][3] + vp.m[1][3] * vp.m[1][3] + vp.m[2][3] * vp.m[2][3]);
  if (!(len > 1e-12)) return false;
  for (int i = 0; i < 3; ++i) fwd[i] = vp.m[i][3] / len;
  return std::isfinite(pos[0]) && std::isfinite(pos[1]) && std::isfinite(pos[2]);
}

// La vista-proyección de la escena. Candidatas: WVP · World⁻¹ de los draws que traen las dos matrices; hay pasadas con
// matrices sueltas (24 que giran de 20 en 20° en vuelo y en el hangar) y la interfaz tiene su propia cámara. Se agrupan
// las iguales y cada grupo se valida con todos los draws del cuadro: con la VP buena, WVP · VP⁻¹ es la matriz del mundo
// de cada draw de la escena, afín (última columna 0, 0, 0, 1). Gana el grupo que explica más draws.
void PickCamera(const std::vector<std::array<float, 16>>& cams, const ExternalDraws& draws) {
  g_cam_cur = ExactCamera{};
  g_cam_cur.seen = uint32_t(cams.size());
  if (cams.empty()) return;
  auto close = [](const std::array<float, 16>& a, const std::array<float, 16>& b) {
    double scale = 0.0, diff = 0.0;
    for (int i = 0; i < 16; ++i) {
      scale = std::max(scale, double(std::abs(a[i])));
      diff = std::max(diff, double(std::abs(a[i] - b[i])));
    }
    return diff <= 1e-3 * std::max(scale, 1e-6);
  };
  // Grupos de candidatas iguales (representante y votos).
  std::vector<std::pair<size_t, uint32_t>> groups;
  for (size_t i = 0; i < cams.size(); ++i) {
    if (!Finite(cams[i])) continue;
    bool found = false;
    for (auto& g : groups)
      if (close(cams[g.first], cams[i])) {
        ++g.second;
        found = true;
        break;
      }
    if (!found && groups.size() < 32) groups.emplace_back(i, 1u);
  }
  // Draws de muestra (repartidos por el cuadro).
  const size_t step = std::max<size_t>(1, draws.size() / 96);
  uint32_t sampled = 0;
  size_t best = 0;
  uint32_t best_score = 0, best_votes = 0;
  for (const auto& [index, votes] : groups) {
    Mat4 inv;
    if (!Invert(ToMat(cams[index]), inv)) continue;
    uint32_t score = 0, n = 0;
    for (size_t d = 0; d < draws.size(); d += step) {
      if (!Finite(draws[d].second)) continue;
      ++n;
      const Mat4 w = Mul(ToMat(draws[d].second), inv);
      double scale = 0.0;
      for (int r = 0; r < 4; ++r)
        for (int c = 0; c < 3; ++c) scale = std::max(scale, std::abs(w.m[r][c]));
      const double tol = 2e-3 * std::max(scale, 1.0);
      if (std::abs(w.m[0][3]) < tol && std::abs(w.m[1][3]) < tol && std::abs(w.m[2][3]) < tol &&
          std::abs(w.m[3][3] - 1.0) < 2e-2)
        ++score;
    }
    sampled = n;
    if (score > best_score || (score == best_score && votes > best_votes)) {
      best_score = score;
      best_votes = votes;
      best = index;
    }
  }
  static auto last_dump = std::chrono::steady_clock::time_point();
  if (REXCVAR_GET(ac6_fsr3_log) && std::chrono::steady_clock::now() - last_dump >= std::chrono::seconds(10)) {
    last_dump = std::chrono::steady_clock::now();
    REXLOG_WARN("AC6 cámara exacta: {} candidatas en {} grupos; la mejor explica {} de {} draws (la eligen {})",
                cams.size(), groups.size(), best_score, sampled, best_votes);
  }
  // Que explique al menos 4 draws y la cuarta parte de los de muestra.
  if (best_score < 4 || best_score * 4 < sampled) return;
  g_cam_cur.vp = ToMat(cams[best]);
  g_cam_cur.votes = best_score;
  g_cam_cur.valid = CameraPose(g_cam_cur.vp, g_cam_cur.pos, g_cam_cur.fwd);
}
}  // namespace

uint32_t VulkanMode() {
  using M = rex::graphics::ac6fsr::Mode;
  switch (rex::graphics::ac6fsr::Selected()) {
    case M::kFsr3: return ::ac6::vk::compose::kFsr3;
    case M::kDlss: return ::ac6::vk::compose::kDlss;
    case M::kXess: return ::ac6::vk::compose::kXess;
    case M::kNis: return ::ac6::vk::compose::kNis;
    default: return ::ac6::vk::compose::kNone;
  }
}

bool FrameGenerationWanted() { return REXCVAR_GET(ac6_frame_generation); }

namespace {
bool DisplayFitsGeneration();
}  // namespace

bool PlanVulkan(uint32_t render_width, uint32_t render_height, uint32_t output_width, uint32_t output_height,
                bool have_depth, bool have_ids, bool pwl, bool spatial_movie, ::ac6::vk::compose::TemporalPlan& out) {
  out = {};
  out.mode = spatial_movie ? ::ac6::vk::compose::kNis : VulkanMode();
  out.rw = render_width;
  out.rh = render_height;
  out.ow = output_width;
  out.oh = output_height;
  out.pwl = pwl;
  out.dt = FrameDeltaMs();
  if (out.mode == ::ac6::vk::compose::kNis) {
    out.sharpness = float(std::clamp(double(REXCVAR_GET(ac6_nis_sharpness)), 0.0, spatial_movie ? 0.2 : 1.0));
    if (spatial_movie) g.reset_next = true;
    return true;
  }
  if (out.mode == ::ac6::vk::compose::kNone) return false;
  // Sin datos del renderer (g_ext): sin profundidad, sin jitter y con reinicio en cada cuadro, como en los menús.
  if (!g_ext.valid) have_depth = have_ids = false;
  const CameraPlan plan = PlanCamera(1);
  bool reset = plan.reset || !have_depth;
  out.matrices.resize(size_t(kMaxObjects) * 16);
  const uint32_t objects = UpdateObjects(plan.r, plan.have_r || plan.cinematic, plan.cinematic ? 2.0 : 0.5,
                                         out.matrices.data());
  out.matrices.resize(size_t(objects) * 16);
  out.jx = g_ext.valid ? g_ext.jitter_x : 0.0f;
  out.jy = g_ext.valid ? g_ext.jitter_y : 0.0f;
  MotionConstants(out.constants, plan, out.jx, out.jy, render_width, render_height, have_depth, false,
                  have_ids && have_depth ? objects : 0u);
  out.fov = plan.fov > 0.05 && plan.fov < 3.0 ? float(plan.fov) : 0.66f;
  out.sharpness = float(std::clamp(double(REXCVAR_GET(ac6_fsr3_sharpness)), 0.0, 1.0));
  out.reset = reset;
  out.have_depth = have_depth;
  out.frame = g.frame;
  // E3: generación de cuadros, con profundidad y si el monitor muestra el doble de cuadros.
  out.generate = REXCVAR_GET(ac6_frame_generation) && have_depth && ::ac6::vk::compose::FrameGenerationAvailable() &&
                 DisplayFitsGeneration();
  if (REXCVAR_GET(ac6_frame_generation)) {
    // Por qué no se genera (una vez por cambio): sin profundidad, sin FidelityFX o el monitor no llega.
    const int why = out.generate ? 0 : !have_depth ? 1 : !::ac6::vk::compose::FrameGenerationAvailable() ? 2 : 3;
    static int last_why = -1;
    if (why != last_why) {
      last_why = why;
      static const char* const kWhy[] = {"se genera", "sin profundidad de la escena", "FidelityFX no disponible",
                                         "el monitor no llega al doble de FPS"};
      REXLOG_WARN("AC6 generación de cuadros (plan): {}", kWhy[why]);
    }
  }
  // Estado del cuadro (lo mismo que Dispatch): fases del jitter y acumulación.
  g.ctx_rw = render_width;
  g.ctx_rh = render_height;
  g.ctx_ow = output_width;
  g.ctx_oh = output_height;
  g.reset_next = false;
  g.dispatched = !reset;
  ++g_state.log_frames;
  if (reset) ++g_state.log_resets;
  if (plan.exact) ++g_state.log_exact;
  g_state.log_candidates += plan.candidates;
  g_state.log_inliers += plan.inliers;
  const auto now = std::chrono::steady_clock::now();
  if (REXCVAR_GET(ac6_fsr3_log) && now - g_state.last_log >= std::chrono::seconds(5)) {
    REXLOG_WARN("AC6 reescalado Vulkan: {} cuadros, modo {}, {}x{} -> {}x{}, referencias {:.1f} (coinciden {:.1f}), "
                "reinicios {} (cortes {}), cámara exacta {} de {} cuadros, fov {:.3f}, jitter ({:.3f},{:.3f}), "
                "objetos {}; cámara en ({:.1f},{:.1f},{:.1f}), se movió {:.2f} y giró {:.2f}°",
                g_state.log_frames, out.mode, render_width, render_height, output_width, output_height,
                double(g_state.log_candidates) / g_state.log_frames,
                double(g_state.log_inliers) / g_state.log_frames, g_state.log_resets, g_state.log_cuts,
                g_state.log_exact, g_state.log_frames, plan.fov, out.jx, out.jy, objects, g_cam_cur.pos[0],
                g_cam_cur.pos[1], g_cam_cur.pos[2], plan.move, plan.turn);
    g_state.log_cuts = g_state.log_exact = 0;
    g_state.last_log = now;
    g_state.log_frames = g_state.log_candidates = g_state.log_inliers = g_state.log_resets = 0;
  }
  return true;
}

namespace {
// Generar cuadros solo sirve si el monitor puede mostrarlos todos: refresco de al menos el doble
// del ritmo del juego. Sin ese margen, los intermedios tapan a los reales y la imagen va a saltos.
bool DisplayFitsGeneration() {
  if (REXCVAR_GET(ac6_frame_generation_only)) return true;
  using Clock = std::chrono::steady_clock;
  static Clock::time_point last{};
  static double interval = 0.0;
  static bool fits = false, logged = false;
  static double refresh = 0.0;
  if (refresh == 0.0) {
    DEVMODEW dm{};
    dm.dmSize = sizeof(dm);
    refresh = EnumDisplaySettingsW(nullptr, ENUM_CURRENT_SETTINGS, &dm) && dm.dmDisplayFrequency > 1
                  ? double(dm.dmDisplayFrequency) : 60.0;
  }
  const auto now = Clock::now();
  const double gap = std::chrono::duration<double, std::milli>(now - last).count();
  last = now;
  if (gap > 100.0) return fits;
  interval = interval == 0.0 ? gap : interval + (gap - interval) * 0.03;
  const double ratio = refresh * interval / 1000.0;
  const bool was = fits;
  fits = ratio >= (fits ? 1.7 : 1.9);
  if (fits != was || !logged) {
    logged = true;
    REXLOG_WARN("AC6 generación de cuadros: {} (monitor {:.0f} Hz, juego {:.1f} FPS)",
                fits ? "activa" : "en pausa, el monitor no llega al doble de FPS", refresh, 1000.0 / interval);
  }
  return fits;
}
}  // namespace

void EndFrame() {
  g_state.last_frame = std::chrono::steady_clock::now();
  std::swap(g_state.draws_prev, g_state.draws_cur);
  g_state.draws_cur.clear();
  std::swap(g_all_prev, g_all_cur);
  g_all_cur.clear();
  // Sin cámara este cuadro (menús, pantallas de carga): la siguiente no se compara con una vieja.
  g_cam_prev = g_cam_cur;
  g_cam_cur = ExactCamera{};
  g_objects.clear();
  ++g.frame;
  g_ext = External{};
  g_accumulating.store(g.dispatched, std::memory_order_relaxed);
  if (!rex::graphics::ac6fsr::Active()) {
    g_state.jitter_on = false;
    return;
  }
  // Secuencia Halton(2,3) con 8·(escala)² fases, como recomienda AMD.
  uint32_t phases = 8;
  if (g.ctx_rw && g.ctx_ow) {
    double s = double(g.ctx_ow) / double(g.ctx_rw);
    phases = std::max<uint32_t>(8, uint32_t(std::ceil(8.0 * s * s)));
  }
  g_state.jitter_phases = phases;
  g_phases.store(phases, std::memory_order_relaxed);
  g_state.jitter_index = (g_state.jitter_index + 1) % phases;
  g_state.jitter_x = float(Halton(g_state.jitter_index + 1, 2) - 0.5);
  g_state.jitter_y = float(Halton(g_state.jitter_index + 1, 3) - 0.5);
  // Solo se desplaza la escena si FSR resolvió el cuadro anterior.
  g_state.jitter_on = g.dispatched;
  g.dispatched = false;
}

}  // namespace ac6fsr
}  // namespace rex::graphics
