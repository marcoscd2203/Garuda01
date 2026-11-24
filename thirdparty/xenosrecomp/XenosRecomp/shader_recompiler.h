#pragma once
#include <vector>

#include "shader.h"
#include "shader_code.h"

struct StringBuffer
{
    std::string out;

    template<class... Args>
    void print(fmt::format_string<Args...> fmt, Args&&... args)
    {
        fmt::vformat_to(std::back_inserter(out), fmt.get(), fmt::make_format_args(args...));
    }

    template<class... Args>
    void println(fmt::format_string<Args...> fmt, Args&&... args)
    {
        fmt::vformat_to(std::back_inserter(out), fmt.get(), fmt::make_format_args(args...));
        out += '\n';
    }
};

struct ShaderRecompiler : StringBuffer
{
    uint32_t indentation = 0;
    bool isPixelShader = false;
    const uint8_t* constantTableData = nullptr;
    std::unordered_map<uint32_t, VertexElement> vertexElements;
    std::unordered_map<uint32_t, std::string> interpolators;
    std::unordered_map<uint32_t, const ConstantInfo*> float4Constants;
    std::unordered_map<uint32_t, const char*> boolConstants;
    std::unordered_map<uint32_t, const char*> samplers;
    std::unordered_map<uint32_t, uint32_t> ifEndLabels;
    uint32_t specConstantsMask = 0;

    // AC6Recomp: entradas de vértice para la descripción de Vulkan (una por ubicación, de la
    // primera vfetch que la lee). fetchSlot = constante de fetch de vértices (0-95).
    struct VertexInput
    {
        uint32_t location, fetchSlot, offset, stride, format;
        bool isSigned, isNormalized, isUint;
        uint32_t usage, usageIndex;
        // AC6Recomp: posición (en instrucciones) de esta vfetch y de la última completa. D3D
        // parchea formato, offset y zancada al enlazar la declaración: se leen en cada draw.
        uint32_t instr, fetchInstr;
    };
    std::vector<VertexInput> vertexInputs;
    // AC6Recomp: posición de cada vfetch, en el orden de g_VertexInfo.
    std::vector<uint32_t> vertexFetches;
    bool lastFetchIndirect = false, indexOverwritten = false;
    size_t indexScan = 0;
    void printShaderEnd();
    bool hasColor0 = false;
    // AC6Recomp: constantes de fetch de textura que usa el shader (constIndex, dimensión).
    std::vector<std::pair<uint32_t, uint32_t>> textureFetches;
    std::unordered_map<uint32_t, uint32_t> inputLocations;  // (uso << 4 | índice) -> ubicación
    std::unordered_map<uint32_t, bool> inputIsUint;
    uint32_t lastFetchSlot = 0, lastFetchStride = 0, lastFetchInstr = 0;

#ifdef UNLEASHED_RECOMP
    bool hasMtxProjection = false;
    bool hasMtxPrevInvViewProjection = false;
#endif

    void indent()
    {
        for (uint32_t i = 0; i < indentation; i++)
            out += '\t';
    }

    void printDstSwizzle(uint32_t dstSwizzle, bool operand);
    void printDstSwizzle01(uint32_t dstRegister, uint32_t dstSwizzle);

    void recompile(const VertexFetchInstruction& instr, uint32_t address);
    void recompile(const TextureFetchInstruction& instr, bool bicubic);
    void recompile(const AluInstruction& instr);

    void recompile(const uint8_t* shaderData, const std::string_view& include);
};
