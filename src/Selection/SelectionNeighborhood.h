#pragma once

#include "Core/RasterData.h"
#include <cstdint>

// Caller-owned limits bound one synchronous operation. Scratch bytes count
// pixel-buffer payloads, candidate indices and fixed histograms, including the
// returned mask; allocator bookkeeping and borrowed input are not counted.
// Work is a conservative upper bound on sample and histogram operations.
struct SelectionNeighborhoodBudget {
    std::uint64_t maximumPixels = 0;
    std::uint64_t maximumOperations = 0;
    std::uint64_t maximumScratchBytes = 0;
};

// Produce a square-neighborhood band centered on a finite selection boundary.
// Input is borrowed until return; output owns its pixels. Calls on immutable
// inputs are independent and perform no file, process or global-state access.
class SelectionCenteredBorder final {
public:
    // Width must be 1..200. Odd widths assign their extra pixel outside the
    // original selection; outside the input extent has zero coverage. Invalid
    // input, exhausted budgets and allocation failure return explicit errors.
    [[nodiscard]] RasterResult<RasterSelectionData> execute(
        const RasterSelectionData& selection, std::uint32_t width,
        const SelectionNeighborhoodBudget& budget) const;
};

// Replace each pixel by the median coverage of its square neighborhood.
// Binary input therefore follows majority selection, while partial alpha is
// preserved as an input-derived value. No caller state or file is modified.
class SelectionMedianSmoother final {
public:
    // Radius must be 1..100. Zero padding defines the finite boundary. The
    // result owns its pixels; callers synchronize any concurrent input writes.
    // Invalid input, exhausted budgets and allocation failure return errors.
    [[nodiscard]] RasterResult<RasterSelectionData> execute(
        const RasterSelectionData& selection, std::uint32_t radius,
        const SelectionNeighborhoodBudget& budget) const;
};
