// AC6Recomp: atajo resolve → textura. Copia la región escalada de un render target RGBA8
// sin MSAA a la textura que lee el resolve, intercambiando rojo y azul si el resolve lo hace
// (RB_COPY_DEST_INFO.copy_dest_swap).

cbuffer Ac6ResolveToTextureConstants : register(b0) {
  uint2 ac6_size;  // Píxeles del host (ya escalados).
  uint ac6_swap_red_blue;
  // Relleno del medio píxel (fill_half_pixel_offset): las primeras columnas y filas del host
  // repiten la primera que está cubierta seguro (escala / 2). 0 = sin relleno.
  uint2 ac6_fill_half_pixel;
};

Texture2D<float4> ac6_source : register(t0);
RWTexture2D<unorm float4> ac6_dest : register(u0);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID) {
  if (any(id.xy >= ac6_size)) {
    return;
  }
  float4 color = ac6_source.Load(int3(max(id.xy, ac6_fill_half_pixel), 0));
  ac6_dest[id.xy] = ac6_swap_red_blue ? color.bgra : color;
}
