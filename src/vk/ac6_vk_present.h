#pragma once
// AC6 Vulkan, paso 18: entrega de la imagen del renderer propio al presentador del SDK (D3D12). Un
// anillo de texturas D3D12 compartidas, importadas en Vulkan, y una barrera D3D12 compartida. Así se
// conservan la ventana, los menús del port, la gamma y las capturas. Código propio.

#include <cstdint>

struct ID3D12Device;
struct ID3D12CommandQueue;
struct ID3D12Resource;
namespace plume {
struct RenderDevice;
struct RenderCommandList;
struct RenderCommandQueue;
struct RenderTexture;
}

namespace ac6::vk::present {

// Hilo de grabación: copia `source` (en SHADER_READ; R8G8B8A8 o R10G10B10A2) a la siguiente textura
// del anillo. Falso si el CP aún no ha dado su dispositivo o no se pudo compartir.
bool Copy(plume::RenderDevice* device, plume::RenderCommandList* list, plume::RenderTexture* source,
          uint32_t width, uint32_t height, bool ten_bits);
// Tras enviar el cuadro: señala la barrera y publica la imagen (o un cuadro sin imagen).
void Submitted(plume::RenderCommandQueue* queue, bool copied);
void Shutdown(plume::RenderDevice* device);

// Hilo del CP, en cada intercambio: imagen del cuadro correspondiente; deja en la cola D3D12 la
// espera a que Vulkan la termine. nullptr: no hay imagen propia.
ID3D12Resource* Acquire(ID3D12Device* device, ID3D12CommandQueue* queue, bool& ten_bits);

}  // namespace ac6::vk::present
