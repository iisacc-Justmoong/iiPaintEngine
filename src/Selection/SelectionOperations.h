#pragma once

#include "Core/RasterData.h"
#include "Selection/Selection.h"
#include <cstdint>

namespace iiPaintEngineDetail {
// Shared linear-time extrema kernel; callers validate dimensions and storage first.
std::vector<std::uint8_t> selectionExtremum(const std::vector<std::uint8_t> &input,
        int width, int height, std::uint32_t radius, bool minimum);
}

// Rasterize an existing continuous/soft selection into a finite owned snapshot.
// Evaluation is synchronous; the input remains caller-owned and is never modified.
class RasterSelectionSnapshot final {
public:
    // Invalid output bounds fail before allocation; existing selection semantics apply.
    [[nodiscard]] RasterResult<RasterSelectionData> execute(const SelectionState &selection,
                                                             DevicePixelRect bounds) const;
};

// Explicit immutable-by-convention session data. Copies have independent buffers.
struct SelectionRefinementState {
    bool active = false;
    RasterSelectionData original;
    RasterSelectionData current;
};

// Transition a caller-owned refinement session without changing the supplied state.
class SelectionRefinementSession final {
public:
    // Begin/Update require a valid candidate; Commit/Cancel require an active state.
    [[nodiscard]] RasterResult<SelectionRefinementState> execute(const SelectionRefinementState &state,
            RasterSessionAction action, const RasterSelectionData *candidate = nullptr) const;
};

enum class SelectionMorphologyKind { Grow, Shrink, Border };
// Compute square-neighborhood grayscale morphology in linear time per pixel.
class SelectionMorphology final {
public:
    // The finite canvas is zero-padded; Border is the original minus its erosion.
    [[nodiscard]] RasterResult<RasterSelectionData> execute(const RasterSelectionData &selection,
            SelectionMorphologyKind kind, std::uint32_t radius) const;
};

enum class PixelConnectivity { Four, Eight };
// Grow from a seed relative to its original RGBA color, not relative to neighbors.
class ContiguousSelectionGrower final {
public:
    // Invalid images, connectivity or seeds fail without changing input pixels.
    [[nodiscard]] RasterResult<RasterSelectionData> execute(const RasterImageData &image,
            DevicePixelPoint seed, std::uint8_t tolerance, PixelConnectivity connectivity = PixelConnectivity::Four) const;
};

// Select all pixels whose maximum RGBA channel difference is at most tolerance.
class SimilarColorSelector final {
public:
    // The output has the input image extent and binary 0/255 coverage.
    [[nodiscard]] RasterResult<RasterSelectionData> execute(const RasterImageData &image,
            std::uint32_t argb, std::uint8_t tolerance) const;
};
