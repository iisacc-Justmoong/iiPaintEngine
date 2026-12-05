#pragma once

#include "Core/EngineError.h"
#include "Core/PaintRect.h"
#include <cstdint>
#include <expected>
#include <vector>

// Owned, row-major straight ARGB32 samples in absolute device-pixel coordinates.
// Buffers are independent values; callers control lifetime and synchronization.
struct RasterImageData {
    DevicePixelRect bounds{};
    std::vector<std::uint32_t> argb;
};

// Owned row-major byte coverage; outside the finite bounds the coverage is zero.
struct RasterSelectionData {
    DevicePixelRect bounds{};
    std::vector<std::uint8_t> alpha;
};

// Independent before and after values for an externally applied, undoable edit.
struct RasterEditPatchData {
    RasterImageData before;
    RasterImageData after;
};

// All failures leave supplied data unchanged. Existing operations may still
// throw on allocation failure; operations documenting AllocationFailure
// instead return it explicitly.
enum class RasterOperationError { InvalidArgument, InvalidState, InvalidTransform, BudgetExceeded, AllocationFailure };
template<class T> using RasterResult = std::expected<T, RasterOperationError>;

// Session transitions operate on caller-owned values; no implicit session registry exists.
enum class RasterSessionAction { Begin, Update, Commit, Cancel };

// Validate the finite extent and count before allocating or indexing pixel data.
// The final included coordinate must fit the signed pixel coordinate type.
bool rasterBoundsValid(DevicePixelRect bounds) noexcept;
// Validate exact image storage and bounded dimensions without changing the input.
bool rasterImageValid(const RasterImageData &image) noexcept;
// Validate exact mask storage and bounded dimensions without changing the input.
bool rasterSelectionValid(const RasterSelectionData &selection) noexcept;
// Read coverage in absolute coordinates. Outside the validated mask returns zero.
std::uint8_t rasterSelectionAt(const RasterSelectionData &selection, DevicePixelPoint point) noexcept;
// Read a straight ARGB32 sample in absolute coordinates; outside is transparent.
std::uint32_t rasterImageAt(const RasterImageData &image, DevicePixelPoint point) noexcept;
