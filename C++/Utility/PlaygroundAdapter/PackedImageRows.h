#pragma once

#include "engine/GraphicsImageWriter.h"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>

namespace CameraAdapterDetail {

/** Pack the SDK bytes into a region reserved for layout, leaving short and missing rows zero-padded. */
inline void copyPackedRows(GraphicsWriteRegion<std::uint8_t>& region, const GraphicsImageWriteLayout& layout,
                           const void* data, std::size_t readable, std::size_t stride) noexcept
{
    const auto rowBytes = static_cast<std::size_t>(layout.strideBytes);
    if (!stride) stride = rowBytes;
    const auto copyBytes = (std::min)(rowBytes, stride);
    const auto* input = static_cast<const std::uint8_t*>(data);
    std::memset(region.data(), 0, region.size());
    for (int y = 0; y < layout.height; ++y) {
        std::memcpy(region.data() + y * rowBytes, input, (std::min)(copyBytes, readable));
        if (readable <= stride) break;
        input += stride;
        readable -= stride;
    }
}

} // namespace CameraAdapterDetail
