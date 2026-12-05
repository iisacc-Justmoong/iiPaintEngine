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

enum class SelectionColorExpansionMode { Contiguous, Similar };
// Premultiplied RGB ignores hidden color under zero alpha and matches the
// canvas wand's straight-ARGB sampling convention; alpha remains a dimension.
enum class SelectionColorMetric { StraightRGBA, PremultipliedRGBA };
// Explicit limits bound unique colors and color-bucket probes/comparisons.
// The caller owns these values; no settings or global resources are consulted.
struct SelectionColorExpansionOptions {
    SelectionColorExpansionMode mode = SelectionColorExpansionMode::Contiguous;
    SelectionColorMetric metric = SelectionColorMetric::StraightRGBA;
    PixelConnectivity connectivity = PixelConnectivity::Four;
    double tolerance = 0; // Finite normalized maximum channel distance, 0..1.
    std::uint32_t maximumUniqueColors = 1000000;
    std::uint32_t maximumColorComparisons = 200000000;
};

// Add matching pixels relative to the fixed colors of an existing selection.
// Image and mask must have equal bounds; a nonzero mask sample is a reference.
// Original partial coverage is retained and new coverage is 255. The result
// owns its storage; inputs are borrowed for the call and never modified.
// Empty selections, invalid options, and exhausted budgets fail without output.
// Concurrent calls are safe when their borrowed inputs are not being changed.
class SelectionColorExpansion final {
public:
    [[nodiscard]] RasterResult<RasterSelectionData> execute(const RasterImageData& image,
        const RasterSelectionData& selection, const SelectionColorExpansionOptions& options = {}) const;
};
