#pragma once

#include "Core/RasterData.h"
#include "Transform/Transform.h"
#include <array>
#include <cstdint>
#include <vector>

// Matrix maps source boundary coordinates to destination using homogeneous rows.
// Mesh maps a regular source boundary grid to explicitly owned destination points.
enum class RasterTransformKind { Matrix, Mesh };
struct RasterTransformMapping {
    RasterTransformKind kind = RasterTransformKind::Matrix;
    std::array<double,9> matrix{1,0,0, 0,1,0, 0,0,1};
    std::uint32_t columns = 0;
    std::uint32_t rows = 0;
    std::vector<DocumentPoint> points;
};

// Caller-owned state separates the initial mapping from current preview settings.
struct FreeTransformState {
    bool active = false;
    RasterTransformMapping original;
    RasterTransformMapping current;
};
// Transition a transform session without accessing an image or mutating its state.
class FreeTransformSession final {
public:
    // Begin and Update require a valid candidate; Cancel restores the original.
    [[nodiscard]] RasterResult<FreeTransformState> execute(const FreeTransformState &state,
            RasterSessionAction action, const RasterTransformMapping *candidate = nullptr) const;
};
// Resample a selection snapshot from its original state into caller-selected bounds.
class SelectionTransformSession final {
public:
    // The output owns its mask; invalid/degenerate mappings leave input unchanged.
    [[nodiscard]] RasterResult<RasterSelectionData> execute(const RasterSelectionData &source,
            const RasterTransformMapping &mapping, DevicePixelRect outputBounds,
            TransformInterpolation interpolation) const;
};
// Evaluate a matrix or mesh transform without committing to a document.
class RasterTransformPreview final {
public:
    // Pixels outside the source are transparent; bilinear uses premultiplied alpha.
    [[nodiscard]] RasterResult<RasterImageData> execute(const RasterImageData &source,
            const RasterTransformMapping &mapping, DevicePixelRect outputBounds,
            TransformInterpolation interpolation) const;
};
