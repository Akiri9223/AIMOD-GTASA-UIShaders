#pragma once

#include <d3d9.h>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace uipbr {

// Normalize a D3D9 UI index stream to zero-based 16-bit indices.
// D3D9 MinVertexIndex is a zero-based offset: indices must be in
// [minVertexIndex, minVertexIndex + numVertices). The adapter's PbrRenderer
// consumes 16-bit indices, so larger relative indices are rejected.
inline bool NormalizeUiIndices(const void* data, bool index32, std::size_t indexCount,
                               std::uint32_t minVertexIndex, std::uint32_t numVertices,
                               std::vector<std::uint16_t>& out) {
    out.clear();
    if (!data || indexCount == 0 || numVertices == 0) {
        return false;
    }
    const std::uint64_t begin = minVertexIndex;
    const std::uint64_t end = begin + numVertices;
    if (end < begin) {
        return false;
    }
    out.resize(indexCount);
    for (std::size_t i = 0; i < indexCount; ++i) {
        const std::uint64_t index =
            index32 ? static_cast<const std::uint32_t*>(data)[i]
                    : static_cast<const std::uint16_t*>(data)[i];
        if (index < begin || index >= end) {
            out.clear();
            return false;
        }
        const std::uint64_t relative = index - begin;
        if (relative > 0xFFFFu) {
            out.clear();
            return false;
        }
        out[i] = static_cast<std::uint16_t>(relative);
    }
    return true;
}

inline std::size_t UiPrimitiveIndexCount(D3DPRIMITIVETYPE primitiveType, UINT primitiveCount) {
    if (primitiveType == D3DPT_TRIANGLELIST) {
        return static_cast<std::size_t>(primitiveCount) * 3;
    }
    if (primitiveType == D3DPT_TRIANGLESTRIP || primitiveType == D3DPT_TRIANGLEFAN) {
        return primitiveCount == 0 ? 0 : static_cast<std::size_t>(primitiveCount) + 2;
    }
    return 0;
}

inline bool ExpandUiTriangles(const std::vector<std::uint16_t>& indices,
                              D3DPRIMITIVETYPE primitiveType,
                              std::vector<std::uint16_t>& out) {
    out.clear();
    if (indices.size() < 3) {
        return false;
    }
    if (primitiveType == D3DPT_TRIANGLELIST) {
        out = indices;
        return true;
    }
    if (primitiveType != D3DPT_TRIANGLESTRIP && primitiveType != D3DPT_TRIANGLEFAN) {
        return false;
    }
    if (primitiveType == D3DPT_TRIANGLESTRIP) {
        out.reserve((indices.size() - 2) * 3);
        for (std::size_t i = 0; i + 2 < indices.size(); ++i) {
            if ((i & 1u) == 0) {
                out.push_back(indices[i]);
                out.push_back(indices[i + 1]);
                out.push_back(indices[i + 2]);
            } else {
                out.push_back(indices[i + 1]);
                out.push_back(indices[i]);
                out.push_back(indices[i + 2]);
            }
        }
    } else {
        out.reserve((indices.size() - 2) * 3);
        for (std::size_t i = 1; i + 1 < indices.size(); ++i) {
            out.push_back(indices[0]);
            out.push_back(indices[i]);
            out.push_back(indices[i + 1]);
        }
    }
    return true;
}

} // namespace uipbr
