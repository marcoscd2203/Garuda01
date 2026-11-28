# Garuda01 — Ace Combat 6 en PC con motor Vulkan propio

Port recompilado de *Ace Combat 6: Fires of Liberation* (Xbox 360) con un renderer Vulkan propio, sin
D3D12. Hace falta **tu propia ISO** del juego: aquí no hay nada sacado de él (ni código, ni texturas,
ni textos). Todo lo que el port usa se genera desde tu disco en tu PC.

## Ramas

- **`proyecto`** (esta): herramientas, documentos, la traducción propia al español neutro y las recetas
  y listas de claves para generar el contenido desde la ISO.
- **`vulkan-propio`**: el código (`Source`): el juego recompilado con ReXGlue, el renderer Vulkan
  (plume + XenosRecomp), la composición final (FSR 3.1, DLSS, XeSS, generación de cuadros) y el launcher
  (`Source/packaging/ac6/config`).

## Uso

1. Compila el launcher (`Source/packaging/ac6/config/build-config.ps1 -Vulkan -Destino <carpeta>`) o usa
   uno ya compilado: `AC6 Vulkan.exe` lleva dentro todo el código y las herramientas.
2. La primera vez, el launcher busca la ISO (o la pide), compila `Garuda.exe` para tu procesador y genera
   desde el disco las texturas HD (Real-ESRGAN), la traducción y la caché de shaders. Lo que ya existe
   se omite. Las siguientes compilaciones solo recompilan lo que cambió.
3. **JUGAR**. F4 abre los ajustes dentro del juego.

## Desarrollo

- `herramientas/compilar.ps1`, `instalar.ps1` y `probar.ps1` (pruebas sin ventana ni sonido).
- `herramientas/contenido/generar.py --iso <iso>`: contenido desde el disco (cada paso se salta si ya está).
- `PENDIENTES.md`: estado y decisiones; `documentos/PLAN-VULKAN.md`: el plan del motor.

Créditos: `CREDITOS.md`. Licencias de terceros: `documentos/ATTRIBUTION.txt` y las de cada SDK.
