// AC6Recomp - lado D3D12 de rex/ui/ac6_frame_tap.h.
#pragma once

#include <native/ui/d3d12/d3d12_provider.h>

namespace rex::ui::ac6_tap {
// Copia source (en el estado dado, al que vuelve) si la grabación está activa.
void Capture(ID3D12Device* device, ID3D12CommandQueue* queue, ID3D12Resource* source,
             D3D12_RESOURCE_STATES state);
}  // namespace rex::ui::ac6_tap
