#include "RasterOperationsC.h"
#include "PaintEngineC.h"
#include "Brush/BrushPresetCapture.h"
#include "Brush/BrushPresetSerializer.h"
#include "Selection/SelectionOperations.h"
#include "Selection/SelectionNeighborhood.h"
#include "Tool/RasterEditOperations.h"
#include "Transform/RasterTransformOperations.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <new>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
// Bridge failures carry only a stable status and static diagnostic across the ABI.
struct BridgeFailure { int status; const char *message; };
[[noreturn]] void invalid(const char *message) { throw BridgeFailure{IIP_INVALID_ARGUMENT,message}; }
void errorText(char *out, std::size_t capacity, const char *message) noexcept
{
    if (!out || !capacity) return;
    const auto size=std::min(capacity-1,std::strlen(message));
    if (size) std::memcpy(out,message,size);
    out[size]='\0';
}
DevicePixelRect rect(IIPRasterRect value) { return {{value.x,value.y},value.width,value.height}; }
IIPRasterRect rect(DevicePixelRect value) { return {value.origin.x,value.origin.y,value.width,value.height}; }
RasterImageData image(IIPRasterPixels input)
{
    const auto bounds=rect(input.bounds);
    if (!rasterBoundsValid(bounds) || !input.data
            || input.count != std::size_t(bounds.width)*bounds.height) invalid("Invalid raster image view.");
    return {bounds,std::vector<std::uint32_t>(input.data,input.data+input.count)};
}
RasterSelectionData mask(IIPRasterMask input)
{
    const auto bounds=rect(input.bounds);
    if (!rasterBoundsValid(bounds) || !input.data
            || input.count != std::size_t(bounds.width)*bounds.height) invalid("Invalid raster selection view.");
    return {bounds,std::vector<std::uint8_t>(input.data,input.data+input.count)};
}
RasterTransformMapping mapping(IIPRasterMapping input)
{
    if (input.kind != 0 && input.kind != 1) invalid("Invalid transform kind.");
    RasterTransformMapping value;
    value.kind=input.kind ? RasterTransformKind::Mesh : RasterTransformKind::Matrix;
    std::copy(std::begin(input.matrix),std::end(input.matrix),value.matrix.begin());
    value.columns=input.columns; value.rows=input.rows;
    if (input.kind == 1) {
        if (input.point_values > 65U*65U*2U || input.point_values % 2 || (!input.points && input.point_values))
            invalid("Invalid transform control points.");
        value.points.reserve(input.point_values/2);
        for (std::size_t i=0;i<input.point_values;i+=2) value.points.push_back({input.points[i],input.points[i+1]});
    }
    return value;
}
RasterSessionAction action(int value)
{
    if (value < 0 || value > 3) invalid("Invalid session action.");
    return static_cast<RasterSessionAction>(value);
}
TransformInterpolation interpolation(int value)
{
    if (value < 0 || value > 1) invalid("Invalid interpolation.");
    return static_cast<TransformInterpolation>(value);
}
template <typename T> T take(RasterResult<T> result)
{
    if (result) return std::move(*result);
    switch (result.error()) {
    case RasterOperationError::InvalidArgument: throw BridgeFailure{IIP_INVALID_ARGUMENT,"Invalid raster operation input."};
    case RasterOperationError::InvalidState: throw BridgeFailure{IIP_ENGINE_ERROR,"Invalid raster session state."};
    case RasterOperationError::InvalidTransform: throw BridgeFailure{IIP_ENGINE_ERROR,"Invalid or degenerate transform."};
    case RasterOperationError::BudgetExceeded: throw BridgeFailure{IIP_BUDGET_EXCEEDED,"Raster operation work budget exceeded."};
    case RasterOperationError::AllocationFailure: throw BridgeFailure{IIP_OUT_OF_MEMORY,"Out of memory."};
    }
    throw BridgeFailure{IIP_ENGINE_ERROR,"Unknown raster operation failure."};
}
template <typename T> T *copy(const std::vector<T> &data)
{
    if (data.empty()) return nullptr;
    auto *pointer=static_cast<T *>(std::malloc(data.size()*sizeof(T)));
    if (!pointer) throw std::bad_alloc();
    std::memcpy(pointer,data.data(),data.size()*sizeof(T));
    return pointer;
}
// Any partially allocated output is freed on every failure path.
struct OutputGuard {
    IIPRasterResult value{};
    ~OutputGuard() { iip_raster_result_free(&value); }
    void release(IIPRasterResult *destination) { *destination=value; value={}; }
    void setImage(const RasterImageData &input) {
        value.bounds=rect(input.bounds); value.count=input.argb.size(); value.pixels=copy(input.argb);
    }
    void setMask(const RasterSelectionData &input) {
        value.bounds=rect(input.bounds); value.count=input.alpha.size(); value.mask=copy(input.alpha);
    }
    void setPatch(const RasterEditPatchData &input) {
        setImage(input.after); value.before=copy(input.before.argb);
    }
    void setOriginal(const RasterSelectionData &input) {
        value.original_bounds=rect(input.bounds); value.original_count=input.alpha.size(); value.original_mask=copy(input.alpha);
    }
};
}

extern "C" void iip_raster_result_free(IIPRasterResult *result) noexcept
{
    if (!result) return;
    std::free(result->before); std::free(result->pixels); std::free(result->extra_pixels);
    std::free(result->mask); std::free(result->original_mask); std::free(result->data);
    *result={};
}
extern "C" int iip_raster_execute(const IIPRasterRequest *request, IIPRasterResult *result,
                                   char *error, size_t capacity) noexcept
{
    if (result) *result={};
    errorText(error,capacity,"");
    try {
        if (!request || !result) invalid("Missing raster request or output.");
        const auto &r=*request;
        OutputGuard output;
        switch (r.operation) {
        case IIP_RASTER_SNAPSHOT: {
            if (r.mode < 0 || r.mode > 2) invalid("Invalid selection shape.");
            SelectionState s; s.inverted=r.flag != 0; s.featherRadius=r.feather;
            if (r.mode == 1) {
                const auto &v=r.rectangle;
                if (!std::isfinite(v[0]) || !std::isfinite(v[1]) || !std::isfinite(v[2]) || !std::isfinite(v[3])
                        || !std::isfinite(v[0]+v[2]) || !std::isfinite(v[1]+v[3]) || v[2]<=0 || v[3]<=0)
                    invalid("Invalid selection rectangle.");
                s=makeRectangularSelection({{v[0],v[1]},v[2],v[3]}); s.inverted=r.flag != 0; s.featherRadius=r.feather;
            } else if (r.mode == 2) {
                auto input=mask(r.mask); s.active=true; s.shape=SelectionShape::Mask;
                s.mask.bounds=input.bounds; s.mask.alpha=std::move(input.alpha);
            }
            output.setMask(take(RasterSelectionSnapshot{}.execute(s,rect(r.bounds)))); break;
        }
        case IIP_RASTER_REFINEMENT: {
            SelectionRefinementState state;
            state.active=r.flag != 0;
            if (state.active) { state.current=mask(r.mask); state.original=mask(r.original_mask); }
            RasterSelectionData candidate;
            const auto transition=action(r.action);
            if (transition == RasterSessionAction::Begin || transition == RasterSessionAction::Update)
                candidate=mask(r.candidate_mask);
            auto next=take(SelectionRefinementSession{}.execute(state,transition,
                       transition == RasterSessionAction::Begin || transition == RasterSessionAction::Update ? &candidate : nullptr));
            output.value.active=next.active; output.setMask(next.current); output.setOriginal(next.original); break;
        }
        case IIP_RASTER_MORPHOLOGY:
            if (r.mode < 0 || r.mode > 2) invalid("Invalid morphology mode.");
            output.setMask(take(SelectionMorphology{}.execute(mask(r.mask),static_cast<SelectionMorphologyKind>(r.mode),r.radius))); break;
        case IIP_RASTER_GROW:
            if (r.tolerance>255 || (r.mode!=4 && r.mode!=8)) invalid("Invalid region policy.");
            output.setMask(take(ContiguousSelectionGrower{}.execute(image(r.image),{r.x,r.y},
                    static_cast<std::uint8_t>(r.tolerance),r.mode==4 ? PixelConnectivity::Four : PixelConnectivity::Eight))); break;
        case IIP_RASTER_SIMILAR:
            if (r.tolerance>255) invalid("Invalid color tolerance.");
            output.setMask(take(SimilarColorSelector{}.execute(image(r.image),r.color,static_cast<std::uint8_t>(r.tolerance)))); break;
        case IIP_RASTER_SELECTION_COLOR_EXPANSION: {
            if ((r.mode!=0 && r.mode!=4 && r.mode!=8) || (r.flag!=0 && r.flag!=1) ||
                !std::isfinite(r.amount) || r.amount<0 || r.amount>1 || !r.radius || !r.color)
                invalid("Invalid selection color expansion policy.");
            SelectionColorExpansionOptions options;
            options.mode=r.mode==0 ? SelectionColorExpansionMode::Similar : SelectionColorExpansionMode::Contiguous;
            options.metric=r.flag ? SelectionColorMetric::PremultipliedRGBA : SelectionColorMetric::StraightRGBA;
            options.connectivity=r.mode==8 ? PixelConnectivity::Eight : PixelConnectivity::Four;
            options.tolerance=r.amount;
            options.maximumUniqueColors=r.radius; options.maximumColorComparisons=r.color;
            output.setMask(take(SelectionColorExpansion{}.execute(image(r.image),mask(r.mask),options))); break;
        }
        case IIP_RASTER_SELECTION_TRANSFORM:
            output.setMask(take(SelectionTransformSession{}.execute(mask(r.mask),mapping(r.mapping),rect(r.bounds),interpolation(r.mode)))); break;
        case IIP_RASTER_CUT: {
            auto cut=take(SelectionCutPatch{}.execute(image(r.image),mask(r.mask)));
            output.setPatch(cut.patch); output.value.extra_bounds=rect(cut.clipboard.bounds);
            output.value.extra_count=cut.clipboard.argb.size(); output.value.extra_pixels=copy(cut.clipboard.argb); break;
        }
        case IIP_RASTER_CLEAR: output.setPatch(take(SelectionClearPatch{}.execute(image(r.image),mask(r.mask)))); break;
        case IIP_RASTER_PASTE: output.setPatch(take(PastePlacementPlan{}.execute(image(r.image),image(r.other),{r.x,r.y},r.amount))); break;
        case IIP_RASTER_FILL: output.setPatch(take(MaskedFillEvaluator{}.execute(image(r.image),mask(r.mask),r.color,r.amount))); break;
        case IIP_RASTER_STROKE: output.setPatch(take(SelectionBoundaryStroker{}.execute(image(r.image),mask(r.mask),r.radius,r.color,r.amount))); break;
        case IIP_RASTER_FADE: output.setPatch(take(RasterEditFade{}.execute({image(r.image),image(r.other)},r.amount))); break;
        case IIP_RASTER_FREE_TRANSFORM: {
            FreeTransformState state; state.active=r.flag != 0;
            if (state.active) { state.original=mapping(r.original_mapping); state.current=mapping(r.mapping); }
            RasterTransformMapping candidate;
            const auto transition=action(r.action);
            if (transition == RasterSessionAction::Begin || transition == RasterSessionAction::Update)
                candidate=mapping(r.candidate_mapping);
            auto next=take(FreeTransformSession{}.execute(state,transition,
                       transition == RasterSessionAction::Begin || transition == RasterSessionAction::Update ? &candidate : nullptr));
            output.value.active=next.active; break;
        }
        case IIP_RASTER_PREVIEW:
            output.setImage(take(RasterTransformPreview{}.execute(image(r.image),mapping(r.mapping),rect(r.bounds),interpolation(r.mode)))); break;
        case IIP_RASTER_COMMIT: {
            RasterSelectionData selection;
            if (r.flag) selection=mask(r.mask);
            output.setPatch(take(RasterTransformCommit{}.execute(image(r.image),image(r.other),r.flag ? &selection : nullptr,r.amount))); break;
        }
        case IIP_RASTER_BRUSH_CAPTURE: {
            if (!r.preset || !r.preset_size || r.preset_size>40U*1024*1024 || r.mode<0 || r.mode>1)
                invalid("Invalid brush preset input.");
            auto decoded=readBrushPreset(std::string(r.preset,r.preset_size));
            if (!decoded.preset) invalid("Invalid brush preset data.");
            RasterImageData source;
            if (r.flag) source=image(r.image);
            auto captured=take(BrushPresetCapture{}.execute(*decoded.preset,r.flag ? &source : nullptr,static_cast<BrushTipCaptureMode>(r.mode)));
            auto bytes=serializeBrushPreset(captured);
            output.value.data_size=bytes.size();
            output.value.data=static_cast<unsigned char *>(std::malloc(bytes.size()));
            if (!output.value.data && !bytes.empty()) throw std::bad_alloc();
            if (!bytes.empty()) std::memcpy(output.value.data,bytes.data(),bytes.size());
            break;
        }
        default: invalid("Unknown raster operation.");
        }
        output.release(result);
        return IIP_OK;
    } catch (const BridgeFailure &failure) {
        errorText(error,capacity,failure.message); return failure.status;
    } catch (const std::bad_alloc &) {
        errorText(error,capacity,"Out of memory."); return IIP_OUT_OF_MEMORY;
    } catch (const std::exception &exception) {
        errorText(error,capacity,exception.what()); return IIP_ENGINE_ERROR;
    } catch (...) {
        errorText(error,capacity,"Unknown raster bridge error."); return IIP_ENGINE_ERROR;
    }
}

extern "C" int iip_selection_neighborhood_execute(int operation, const IIPRasterMask *selection,
    std::uint32_t parameter, std::uint64_t maximumPixels, std::uint64_t maximumOperations,
    std::uint64_t maximumScratchBytes, IIPRasterResult *result, char *error, std::size_t capacity) noexcept
{
    if (result) *result = {};
    errorText(error, capacity, "");
    try {
        if (!selection || !result || (operation != 1 && operation != 2) ||
            !maximumPixels || !maximumOperations || !maximumScratchBytes)
            invalid("Invalid selection neighborhood request.");
        const auto bounds = rect(selection->bounds);
        if (!rasterBoundsValid(bounds) || !selection->data ||
            selection->count != std::size_t(bounds.width) * std::size_t(bounds.height))
            invalid("Invalid raster selection view.");
        const auto count = static_cast<std::uint64_t>(selection->count);
        // The C ABI copies the input and returns a separately allocated output.
        // Reserve both payloads before allowing the C++ kernel any scratch.
        if (count > maximumPixels || count > maximumScratchBytes / 2 ||
            maximumScratchBytes - 2 * count == 0)
            throw BridgeFailure{IIP_BUDGET_EXCEEDED,"Selection neighborhood budget exceeded."};
        const SelectionNeighborhoodBudget budget{maximumPixels, maximumOperations, maximumScratchBytes - 2 * count};
        const auto input = mask(*selection);
        const auto filtered = operation == 1 ? take(SelectionCenteredBorder{}.execute(input, parameter, budget))
                                             : take(SelectionMedianSmoother{}.execute(input, parameter, budget));
        OutputGuard output;
        output.setMask(filtered);
        output.release(result);
        return IIP_OK;
    } catch (const BridgeFailure &failure) {
        errorText(error, capacity, failure.message); return failure.status;
    } catch (const std::bad_alloc &) {
        errorText(error, capacity, "Out of memory."); return IIP_OUT_OF_MEMORY;
    } catch (const std::exception &exception) {
        errorText(error, capacity, exception.what()); return IIP_ENGINE_ERROR;
    } catch (...) {
        errorText(error, capacity, "Unknown selection neighborhood error."); return IIP_ENGINE_ERROR;
    }
}
