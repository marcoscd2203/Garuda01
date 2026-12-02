#ifndef SHADER_COMMON_H_INCLUDED
#define SHADER_COMMON_H_INCLUDED

// AC6Recomp: en el shader de vértices no hay LOD implícito (Vulkan); se muestrea el nivel 0.
#ifdef AC6_VERTEX_STAGE
#define AC6_SAMPLE(TEX, SMP, UV) (TEX).SampleLevel(SMP, UV, max(ac6Lod, 0.0))
#else
#define AC6_SAMPLE(TEX, SMP, UV) (ac6LodMode == 2 ? (TEX).SampleGrad(SMP, UV, ac6Grad(UV, ac6GradH), ac6Grad(UV, ac6GradV)) : ac6LodMode == 1 ? (TEX).SampleLevel(SMP, UV, max(ac6Lod, 0.0)) : (TEX).SampleBias(SMP, UV, ac6Lod))
#endif

#define SPEC_CONSTANT_R11G11B10_NORMAL  (1 << 0)
#define SPEC_CONSTANT_ALPHA_TEST        (1 << 1)

#ifdef UNLEASHED_RECOMP
    #define SPEC_CONSTANT_BICUBIC_GI_FILTER (1 << 2)
    #define SPEC_CONSTANT_ALPHA_TO_COVERAGE (1 << 3)
    #define SPEC_CONSTANT_REVERSE_Z         (1 << 4)
#endif

#if !defined(__cplusplus) || defined(__INTELLISENSE__)

// AC6Recomp: LOD de la siguiente lectura de textura (0: sesgo, 1: nivel absoluto, 2: gradientes).
static float ac6Lod = 0.0;
static uint ac6LodMode = 0;
static float3 ac6GradH = 0.0, ac6GradV = 0.0;
float2 ac6Grad(float2 uv, float3 g) { return g.xy; }
float3 ac6Grad(float3 uv, float3 g) { return g; }

#define FLT_MIN asfloat(0xff7fffff)
#define FLT_MAX asfloat(0x7f7fffff)

#ifdef __spirv__

struct PushConstants
{
    uint64_t VertexShaderConstants;
    uint64_t PixelShaderConstants;
    uint64_t SharedConstants;
};

[[vk::push_constant]] ConstantBuffer<PushConstants> g_PushConstants;

#define g_Booleans                 vk::RawBufferLoad<uint>(g_PushConstants.SharedConstants + 512)
#define g_SwappedTexcoords         vk::RawBufferLoad<uint>(g_PushConstants.SharedConstants + 516)
#define g_HalfPixelOffset          vk::RawBufferLoad<float2>(g_PushConstants.SharedConstants + 520)
#define g_AlphaThreshold           vk::RawBufferLoad<float>(g_PushConstants.SharedConstants + 528)
// AC6Recomp: función de la prueba alfa (bits de PA: 1 menor, 2 igual, 4 mayor), escala del color de
// salida (sesgo de exponente de RB_COLOR_INFO), signos y exponente por textura, y swizzle y formato de
// cada vfetch tal como los parchea D3D.
#define g_AlphaFunction            vk::RawBufferLoad<uint>(g_PushConstants.SharedConstants + 532)
#define g_ColorScale               vk::RawBufferLoad<float>(g_PushConstants.SharedConstants + 536)
#define g_TextureInfo(SLOT)        vk::RawBufferLoad<uint>(g_PushConstants.SharedConstants + 544 + (SLOT) * 4)
// AC6Recomp: puntos ampliados a quads: {2 / ancho, 2 / alto del viewport, tamaño por defecto, activo}.
#define g_Point                    vk::RawBufferLoad<float4>(g_PushConstants.SharedConstants + 1312)
#define g_PointLimits              vk::RawBufferLoad<float2>(g_PushConstants.SharedConstants + 1328)
// Escala de render: la posición de pantalla se da en píxeles del juego.
#define g_Scale                    vk::RawBufferLoad<float>(g_PushConstants.SharedConstants + 1336)
#define g_VertexInfo(INDEX)        vk::RawBufferLoad<uint>(g_PushConstants.SharedConstants + 672 + (INDEX) * 4)

[[vk::constant_id(0)]] const uint g_SpecConstants = 0;

#define g_SpecConstants() g_SpecConstants

#else

#define DEFINE_SHARED_CONSTANTS() \
    uint g_Booleans : packoffset(c16.x); \
    uint g_SwappedTexcoords : packoffset(c16.y); \
    float2 g_HalfPixelOffset : packoffset(c16.z); \
    float g_AlphaThreshold : packoffset(c17.x);

uint g_SpecConstants();

#endif

Texture2D<float4> g_Texture2DDescriptorHeap[] : register(t0, space0);
Texture3D<float4> g_Texture3DDescriptorHeap[] : register(t0, space1);
TextureCube<float4> g_TextureCubeDescriptorHeap[] : register(t0, space2);
SamplerState g_SamplerDescriptorHeap[] : register(s0, space3);

uint2 getTexture2DDimensions(Texture2D<float4> texture)
{
    uint2 dimensions;
    texture.GetDimensions(dimensions.x, dimensions.y);
    return dimensions;
}

// Bit 14 de g_TextureInfo: imagen dibujada a la escala de render.
float ac6TexelScale(uint info)
{
#ifdef AC6_HOST_TEXELS
    return 1.0;
#else
    return (info & 0x4000) != 0 ? g_Scale : 1.0;
#endif
}

float4 tfetch2D(uint resourceDescriptorIndex, uint samplerDescriptorIndex, float2 texCoord, float2 offset)
{
    Texture2D<float4> texture = g_Texture2DDescriptorHeap[resourceDescriptorIndex];
    float2 uv = texCoord + offset / getTexture2DDimensions(texture);
    // AC6Recomp: arreglos del desenfoque a escala mayor que 1 (las texturas leídas están a la escala de
    // render): media del texel del juego, o media de 4*escala muestras a lo largo del eje de la pasada.
#ifdef AC6_LUM
    // Cadena de luminancia (64x64 -> 16x16 -> 4x4 -> 1x1): cada píxel del juego lee los mismos texeles del
    // juego que a 1x, sea cual sea la escala. AC6_LUM: lado del destino (0: un cuarto del de la textura).
    if (g_Scale > 1.0)
    {
        float2 host = getTexture2DDimensions(texture);
        float2 guest = max(round(host / g_Scale), 1.0);
        float2 cells = AC6_LUM > 0 ? float2(AC6_LUM, AC6_LUM) : max(guest / 4.0, 1.0);
        float2 p = (floor(saturate(texCoord) * cells + 0.001) + 0.5) / cells * guest + offset - 0.5;
        float2 f = frac(p);
        float4 sum = 0.0;
        for (uint i = 0; i < 4; i++)
        {
            float2 c = clamp(floor(p) + float2(i & 1, i >> 1), 0.0, guest - 1.0);
            float2 w = float2((i & 1) != 0 ? f.x : 1.0 - f.x, (i >> 1) != 0 ? f.y : 1.0 - f.y);
            sum += texture.Load(int3(min(int2((c + 0.5) * host / guest), int2(host) - 1), 0)) * w.x * w.y;
        }
        return sum;
    }
#endif
#ifdef AC6_SNAP
    if (g_Scale > 1.0)
    {
        float2 guest = getTexture2DDimensions(texture) / g_Scale;
        // Media de un texel del juego centrada en la lectura. Ajustar al texel (floor) deja rayas con
        // escalas no enteras: el centro de algunos píxeles cae justo entre dos texeles.
        float4 sum = 0.0;
        for (uint i = 0; i < 4; i++)
            sum += AC6_SAMPLE(texture, g_SamplerDescriptorHeap[samplerDescriptorIndex],
                              uv + float2((i & 1) != 0 ? 0.25 : -0.25, i > 1 ? 0.25 : -0.25) / guest);
        return sum * 0.25;
    }
#endif
#ifdef AC6_DENSIFY
    if (g_Scale > 1.0)
    {
        float2 guest = getTexture2DDimensions(texture) / g_Scale;
        uint n = min(uint(4.0 * g_Scale + 0.5), 10);  // las muestras del juego van cada 4 texeles: media de ese tramo
        float4 sum = 0.0;
        for (uint i = 0; i < n; i++)
            sum += AC6_SAMPLE(texture, g_SamplerDescriptorHeap[samplerDescriptorIndex], uv + AC6_DENSIFY * ((float(i) + 0.5) * 4.0 / float(n) - 2.0) / guest);
        return sum / float(n);
    }
#endif
    return AC6_SAMPLE(texture, g_SamplerDescriptorHeap[samplerDescriptorIndex], uv);
}

float2 getWeights2D(uint resourceDescriptorIndex, uint samplerDescriptorIndex, float2 texCoord, float2 offset)
{
    Texture2D<float4> texture = g_Texture2DDescriptorHeap[resourceDescriptorIndex];
    return select(isnan(texCoord), 0.0, frac(texCoord * getTexture2DDimensions(texture) + offset - 0.5));
}

float w0(float a)
{
    return (1.0f / 6.0f) * (a * (a * (-a + 3.0f) - 3.0f) + 1.0f);
}

float w1(float a)
{
    return (1.0f / 6.0f) * (a * a * (3.0f * a - 6.0f) + 4.0f);
}

float w2(float a)
{
    return (1.0f / 6.0f) * (a * (a * (-3.0f * a + 3.0f) + 3.0f) + 1.0f);
}

float w3(float a)
{
    return (1.0f / 6.0f) * (a * a * a);
}

float g0(float a)
{
    return w0(a) + w1(a);
}

float g1(float a)
{
    return w2(a) + w3(a);
}

float h0(float a)
{
    return -1.0f + w1(a) / (w0(a) + w1(a)) + 0.5f;
}

float h1(float a)
{
    return 1.0f + w3(a) / (w2(a) + w3(a)) + 0.5f;
}

float4 tfetch2DBicubic(uint resourceDescriptorIndex, uint samplerDescriptorIndex, float2 texCoord, float2 offset)
{
    Texture2D<float4> texture = g_Texture2DDescriptorHeap[resourceDescriptorIndex];
    SamplerState samplerState = g_SamplerDescriptorHeap[samplerDescriptorIndex];
    uint2 dimensions = getTexture2DDimensions(texture);
    
    float x = texCoord.x * dimensions.x + offset.x;
    float y = texCoord.y * dimensions.y + offset.y;

    x -= 0.5f;
    y -= 0.5f;
    float px = floor(x);
    float py = floor(y);
    float fx = x - px;
    float fy = y - py;

    float g0x = g0(fx);
    float g1x = g1(fx);
    float h0x = h0(fx);
    float h1x = h1(fx);
    float h0y = h0(fy);
    float h1y = h1(fy);

    float4 r =
        g0(fy) * (g0x * AC6_SAMPLE(texture, samplerState, float2(px + h0x, py + h0y) / float2(dimensions)) +
            g1x * AC6_SAMPLE(texture, samplerState, float2(px + h1x, py + h0y) / float2(dimensions))) +
        g1(fy) * (g0x * AC6_SAMPLE(texture, samplerState, float2(px + h0x, py + h1y) / float2(dimensions)) +
            g1x * AC6_SAMPLE(texture, samplerState, float2(px + h1x, py + h1y) / float2(dimensions)));

    return r;
}

float4 tfetch3D(uint resourceDescriptorIndex, uint samplerDescriptorIndex, float3 texCoord)
{
    return AC6_SAMPLE(g_Texture3DDescriptorHeap[resourceDescriptorIndex], g_SamplerDescriptorHeap[samplerDescriptorIndex], texCoord);
}

struct CubeMapData
{
    float3 cubeMapDirections[2];
    uint cubeMapIndex;
};

float4 tfetchCube(uint resourceDescriptorIndex, uint samplerDescriptorIndex, float3 texCoord, inout CubeMapData cubeMapData)
{
    return AC6_SAMPLE(g_TextureCubeDescriptorHeap[resourceDescriptorIndex], g_SamplerDescriptorHeap[samplerDescriptorIndex], cubeMapData.cubeMapDirections[texCoord.z]);
}

float4 tfetchR11G11B10(uint4 value)
{
    if (g_SpecConstants() & SPEC_CONSTANT_R11G11B10_NORMAL)
    {
        return float4(
            (value.x & 0x00000400 ? -1.0 : 0.0) + ((value.x & 0x3FF) / 1024.0),
            (value.x & 0x00200000 ? -1.0 : 0.0) + (((value.x >> 11) & 0x3FF) / 1024.0),
            (value.x & 0x80000000 ? -1.0 : 0.0) + (((value.x >> 22) & 0x1FF) / 512.0),
            0.0);
    }
    else
    {
        return asfloat(value);
    }
}

bool ac6AlphaPass(float a)
{
    uint f = g_AlphaFunction;
    float t = g_AlphaThreshold;
    return ((f & 1) && a < t) || ((f & 2) && a == t) || ((f & 4) && a > t);
}

float ac6Degamma(float v)
{
    // Curva por tramos de Xenos (PWL).
    v = saturate(v);
    return v < 64.0 / 255.0 ? v * 0.25 : v < 96.0 / 255.0 ? v * 0.5 - 16.0 / 255.0
         : v < 192.0 / 255.0 ? v - 64.0 / 255.0 : min(1.0, v * 2.0 - 256.0 / 255.0);
}

float ac6Flush(float v) { return isinf(v) ? 0.0 : v; }

float4 ac6Texel(float4 v, uint info)
{
    if ((info & 0x3FFF) == 0) return v;
    for (uint i = 0; i < 4; i++)
    {
        uint sign = (info >> (i * 2)) & 3;
        if (sign == 2) v[i] = v[i] * 2.0 - 1.0;
        else if (sign == 3) v[i] = ac6Degamma(v[i]);
    }
    int e = int(info << 18) >> 26;  // bits 8-13
    return e != 0 ? v * exp2(float(e)) : v;
}

float ac6Bits(uint word, uint shift, uint bits, bool sgn, bool nrm)
{
    uint u = (word >> shift) & ((1u << bits) - 1u);
    if (sgn)
    {
        int i = int(u << (32 - bits)) >> (32 - bits);
        return nrm ? max(float(i) / float((1 << (bits - 1)) - 1), -1.0) : float(i);
    }
    return nrm ? float(u) / float((1u << bits) - 1u) : float(u);
}

// AC6Recomp: lectura de vértices desde el búfer (con cualquier índice, también calculado). Cada
// vfetch tiene {dirección, bytes, zancada << 24 | desplazamiento en palabras}.
uint4 ac6FetchRaw(uint i, float index, uint info)
{
    uint4 f = vk::RawBufferLoad<uint4>(g_PushConstants.SharedConstants + 800 + i * 16);
    uint64_t address = f.x | (uint64_t(f.y) << 32);
    // Índice truncado hacia abajo (la consola no redondea: ninguna vfetch del juego lleva is_index_rounded) con
    // un margen de 0,0005. Los módulos calculados en float, p. ej. frac((v + 1) * rcp(40)) * 40 en la malla del
    // oleaje, quedan por debajo del entero (41 -> 0,999999; hasta -2,4e-4 con 400 filas): sin margen, o con el
    // 0,00025 de Xenia, salen dientes de sierra en el mar. Un margen de 0,00077 o más (antes 1/256) pasa el último
    // vértice de cada instancia por número de vértice (v / 564 + 0.001 = 18,99923) a la siguiente: franja negra
    // hasta el horizonte en la misión 1.
    int o = int(floor(index + 0.0005)) * int(f.w >> 24) + (int(f.w << 8) >> 8);
    uint format = (info >> 12) & 63;
    uint n = 1;
    if (format == 26 || format == 32 || format == 34 || format == 37) n = 2;
    else if (format == 57) n = 3;
    else if (format == 35 || format == 38) n = 4;
    uint4 v = 0;
    if (o < 0 || (uint(o) + n) * 4 > f.z) return v;
    address += uint64_t(uint(o)) * 4;
    v.x = vk::RawBufferLoad<uint>(address);
    if (n > 1) v.y = vk::RawBufferLoad<uint>(address + 4);
    if (n > 2) v.z = vk::RawBufferLoad<uint>(address + 8);
    if (n > 3) v.w = vk::RawBufferLoad<uint>(address + 12);
    return v;
}

float2 ac6Corner(uint vertexId)
{
    const uint k = vertexId % 6;
    return float2(k == 1 || k == 3 || k == 4, k == 2 || k == 4 || k == 5);
}

float4 ac6ExpandPoint(float4 pos, float size, uint vertexId)
{
    const float4 p = g_Point;
    if (p.w == 0.0) return pos;
    if (size < 0.0) size = p.z;
    else size = clamp(size, g_PointLimits.x, g_PointLimits.y);
    const float2 c = ac6Corner(vertexId) * float2(1.0, -1.0) + float2(-0.5, 0.5);
    pos.xy += c * size * p.xy * pos.w;
    return pos;
}

float4 ac6Vertex(uint4 v, uint info)
{
    uint format = (info >> 12) & 63;
    bool sgn = (info >> 18) & 1, nrm = (info >> 19) & 1;
    float4 r = 0.0;
    switch (format)
    {
    case 6: r = float4(ac6Bits(v.x, 0, 8, sgn, nrm), ac6Bits(v.x, 8, 8, sgn, nrm), ac6Bits(v.x, 16, 8, sgn, nrm), ac6Bits(v.x, 24, 8, sgn, nrm)); break;
    case 7: r = float4(ac6Bits(v.x, 0, 10, sgn, nrm), ac6Bits(v.x, 10, 10, sgn, nrm), ac6Bits(v.x, 20, 10, sgn, nrm), ac6Bits(v.x, 30, 2, sgn, nrm)); break;
    case 16: r.xyz = float3(ac6Bits(v.x, 0, 11, sgn, nrm), ac6Bits(v.x, 11, 11, sgn, nrm), ac6Bits(v.x, 22, 10, sgn, nrm)); break;
    case 17: r.xyz = float3(ac6Bits(v.x, 0, 10, sgn, nrm), ac6Bits(v.x, 10, 11, sgn, nrm), ac6Bits(v.x, 21, 11, sgn, nrm)); break;
    case 25: r.xy = float2(ac6Bits(v.x, 0, 16, sgn, nrm), ac6Bits(v.x, 16, 16, sgn, nrm)); break;
    case 26: r = float4(ac6Bits(v.x, 0, 16, sgn, nrm), ac6Bits(v.x, 16, 16, sgn, nrm), ac6Bits(v.y, 0, 16, sgn, nrm), ac6Bits(v.y, 16, 16, sgn, nrm)); break;
    case 31: r.xy = float2(f16tof32(v.x), f16tof32(v.x >> 16)); break;
    case 32: r = float4(f16tof32(v.x), f16tof32(v.x >> 16), f16tof32(v.y), f16tof32(v.y >> 16)); break;
    case 33: r.x = sgn ? float(int(v.x)) : float(v.x); break;
    case 34: r.xy = sgn ? float2(int2(v.xy)) : float2(v.xy); break;
    case 35: r = sgn ? float4(int4(v)) : float4(v); break;
    case 36: r.x = asfloat(v.x); break;
    case 37: r.xy = asfloat(v.xy); break;
    case 57: r.xyz = asfloat(v.xyz); break;
    case 38: r = asfloat(v); break;
    }
    int e = int(info << 6) >> 26;  // bits 20-25
    if (e != 0) r *= exp2(float(e));
    float4 o;
    for (uint i = 0; i < 4; i++)
    {
        uint s = (info >> (i * 3)) & 7;
        o[i] = s < 4 ? r[s] : (s == 5 ? 1.0 : 0.0);
    }
    return o;
}

float4 tfetchTexcoord(uint swappedTexcoords, float4 value, uint semanticIndex)
{
    return (swappedTexcoords & (1ull << semanticIndex)) != 0 ? value.yxwz : value;
}

float4 cube(float4 value, inout CubeMapData cubeMapData)
{
    uint index = cubeMapData.cubeMapIndex;
    cubeMapData.cubeMapDirections[index] = value.xyz;
    ++cubeMapData.cubeMapIndex;
    
    return float4(0.0, 0.0, 0.0, index);
}

float4 dst(float4 src0, float4 src1)
{
    float4 dest;
    dest.x = 1.0;
    dest.y = src0.y * src1.y;
    dest.z = src0.z;
    dest.w = src1.w;
    return dest;
}

float4 max4(float4 src0)
{
    return max(max(src0.x, src0.y), max(src0.z, src0.w));
}

float2 getPixelCoord(uint resourceDescriptorIndex, float2 texCoord)
{
    return getTexture2DDimensions(g_Texture2DDescriptorHeap[resourceDescriptorIndex]) * texCoord;
}

float computeMipLevel(float2 pixelCoord)
{
    float2 dx = ddx(pixelCoord);
    float2 dy = ddy(pixelCoord);
    float deltaMaxSqr = max(dot(dx, dx), dot(dy, dy));
    return max(0.0, 0.5 * log2(deltaMaxSqr));
}

#endif

#endif
