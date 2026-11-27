#pragma once

#include "Core/RasterData.h"
#include <cstdint>

// Caller-owned cut result: a non-destructive patch and selected clipboard pixels.
struct SelectionCutResult {
    RasterEditPatchData patch;
    RasterImageData clipboard;
};

// Split selected source coverage into a clipboard image and an uncommitted patch.
class SelectionCutPatch final {
public:
    // Partial selection scales alpha; hidden RGB is retained in both outputs.
    [[nodiscard]] RasterResult<SelectionCutResult> execute(const RasterImageData &image,
                                                            const RasterSelectionData &selection) const;
};
// Prepare a source patch whose selected alpha is removed without changing the source.
class SelectionClearPatch final {
public:
    // Selection outside its finite extent is zero; RGB bytes are preserved.
    [[nodiscard]] RasterResult<RasterEditPatchData> execute(const RasterImageData &image,
                                                            const RasterSelectionData &selection) const;
};
// Prepare a clipped SourceOver paste into caller-owned target pixels.
class PastePlacementPlan final {
public:
    // placement is the destination coordinate of the clipboard's top-left pixel.
    [[nodiscard]] RasterResult<RasterEditPatchData> execute(const RasterImageData &target,
            const RasterImageData &clipboard, DevicePixelPoint placement, double opacity = 1) const;
};
// Prepare a SourceOver color fill constrained by a finite soft selection.
class MaskedFillEvaluator final {
public:
    // Opacity must be finite and in [0,1]; no caller data is modified.
    [[nodiscard]] RasterResult<RasterEditPatchData> execute(const RasterImageData &target,
            const RasterSelectionData &selection, std::uint32_t argb, double opacity = 1) const;
};
// Prepare a color stroke along the inside edge of a finite selection.
class SelectionBoundaryStroker final {
public:
    // A square erosion defines the edge; radius zero produces an unchanged patch.
    [[nodiscard]] RasterResult<RasterEditPatchData> execute(const RasterImageData &target,
            const RasterSelectionData &selection, std::uint32_t radius, std::uint32_t argb,
            double opacity = 1) const;
};
// Prepare a partial application of an existing before/after raster edit.
class RasterEditFade final {
public:
    // Interpolate premultiplied color; exact endpoints preserve all original bytes.
    [[nodiscard]] RasterResult<RasterEditPatchData> execute(const RasterEditPatchData &patch,
                                                             double amount) const;
};

// Prepare an atomic before/after patch for externally applying a preview.
class RasterTransformCommit final {
public:
    // When eraseSelection is provided, remove its source alpha before compositing.
    [[nodiscard]] RasterResult<RasterEditPatchData> execute(const RasterImageData &target,
            const RasterImageData &preview, const RasterSelectionData *eraseSelection = nullptr,
            double opacity = 1) const;
};
