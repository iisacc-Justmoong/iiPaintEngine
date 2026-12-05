#include <iiPaintEngine>
#include "Selection/SelectionOperations.h"
#include "Tool/RasterEditOperations.h"
#include "Transform/RasterTransformOperations.h"
#include "Brush/BrushPresetCapture.h"
#include "RasterHistoryTestUtils.h"

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <random>
#include <vector>

namespace {
int failures = 0;
void check(bool value, const char *name)
{
    if (!value) { std::cerr << name << '\n'; ++failures; }
}
// Deliberately direct reference implementation for small randomized images.
// It compares every candidate against all original selected samples.
std::vector<std::uint8_t> reference_color_expansion(const RasterImageData& image,
        const RasterSelectionData& selection, bool connected, int connectivity, int tolerance, bool premultiplied)
{
    auto result = selection.alpha;
    std::vector<std::uint32_t> colors;
    std::vector<std::size_t> queue;
    for (std::size_t i = 0; i < result.size(); ++i) if (result[i]) {
        colors.push_back(image.argb[i]);
        queue.push_back(i);
    }
    const auto matches = [&](std::uint32_t pixel) {
        for (auto seed : colors) {
            bool equal = true;
            for (unsigned shift : {0U,8U,16U,24U}) {
                const int pixelChannel=int((pixel>>shift)&255U), seedChannel=int((seed>>shift)&255U);
                const int pixelScale=premultiplied && shift!=24 ? int(pixel>>24) : 255;
                const int seedScale=premultiplied && shift!=24 ? int(seed>>24) : 255;
                equal &= std::abs(pixelChannel*pixelScale-seedChannel*seedScale) <= tolerance*255;
            }
            if (equal) return true;
        }
        return false;
    };
    if (!connected) {
        for (std::size_t i = 0; i < result.size(); ++i)
            if (!result[i] && matches(image.argb[i])) result[i] = 255;
        return result;
    }
    for (std::size_t cursor = 0; cursor < queue.size(); ++cursor) {
        const int x = int(queue[cursor] % image.bounds.width), y = int(queue[cursor] / image.bounds.width);
        for (int dy = -1; dy <= 1; ++dy) for (int dx = -1; dx <= 1; ++dx) {
            if ((!dx && !dy) || (connectivity == 4 && dx && dy)) continue;
            const int nx=x+dx, ny=y+dy;
            if (nx<0 || ny<0 || nx>=image.bounds.width || ny>=image.bounds.height) continue;
            const auto next=std::size_t(ny)*image.bounds.width+nx;
            if (!result[next] && matches(image.argb[next])) { result[next]=255; queue.push_back(next); }
        }
    }
    return result;
}
}

int main()
{
    const DevicePixelRect bounds{{0, 0}, 3, 3};
    SelectionState selection = makeRectangularSelection({{1, 1}, 1, 1});
    auto snapshot = RasterSelectionSnapshot{}.execute(selection, bounds);
    check(snapshot && snapshot->alpha == std::vector<std::uint8_t>({0,0,0,0,255,0,0,0,0}),
          "snapshot must sample finite selection in absolute coordinates");
    auto inverted = selection;
    inverted.inverted = true;
    auto negative = RasterSelectionSnapshot{}.execute(inverted, bounds);
    check(negative && negative->alpha[0] == 255 && negative->alpha[4] == 0,
          "snapshot must apply selection inversion once");
    auto all = RasterSelectionSnapshot{}.execute({}, bounds);
    check(all && all->alpha == std::vector<std::uint8_t>(9, 255), "inactive selection covers all pixels");
    auto feathered = makeRectangularSelection({{1,1},3,3});
    feathered.featherRadius = 1;
    auto featheredSnapshot = RasterSelectionSnapshot{}.execute(feathered,{{0,0},3,3});
    check(featheredSnapshot && featheredSnapshot->alpha[4] == 113,
          "snapshot rounds the existing box-feather coverage once");
    check(!RasterSelectionSnapshot{}.execute({}, {{0,0}, 0, 2}), "empty snapshot bounds must fail");

    SelectionRefinementState state;
    auto started = SelectionRefinementSession{}.execute(state, RasterSessionAction::Begin, &*snapshot);
    check(started && started->active, "refinement begin");
    auto updated = SelectionRefinementSession{}.execute(*started, RasterSessionAction::Update, &*all);
    auto cancelled = SelectionRefinementSession{}.execute(*updated, RasterSessionAction::Cancel);
    check(cancelled && !cancelled->active && cancelled->current.alpha == snapshot->alpha,
          "refinement cancellation must restore original snapshot");
    check(!SelectionRefinementSession{}.execute(state, RasterSessionAction::Commit),
          "cannot commit an inactive refinement");
    check(!SelectionRefinementSession{}.execute(*started, RasterSessionAction::Begin, &*all),
          "cannot restart an active refinement");

    auto grown = SelectionMorphology{}.execute(*snapshot, SelectionMorphologyKind::Grow, 1);
    check(grown && grown->alpha == std::vector<std::uint8_t>(9, 255), "square dilation radius one");
    auto shrunk = SelectionMorphology{}.execute(*all, SelectionMorphologyKind::Shrink, 1);
    check(shrunk && shrunk->alpha == snapshot->alpha, "erosion zero-pads domain boundaries");
    auto border = SelectionMorphology{}.execute(*all, SelectionMorphologyKind::Border, 1);
    check(border && border->alpha == std::vector<std::uint8_t>({255,255,255,255,0,255,255,255,255}),
          "boundary is inside original mask");
    auto zeroRadius = SelectionMorphology{}.execute(*snapshot, SelectionMorphologyKind::Border, 0);
    check(zeroRadius && zeroRadius->alpha == std::vector<std::uint8_t>(9, 0), "zero radius boundary");
    RasterSelectionData softLine{{{0,0},3,1},{0,128,0}};
    auto softGrow=SelectionMorphology{}.execute(softLine,SelectionMorphologyKind::Grow,1);
    check(softGrow && softGrow->alpha == std::vector<std::uint8_t>({128,128,128}),
          "morphology preserves fractional mask coverage");

    RasterImageData image{bounds, {0xff102030,0xff102031,0xff102030,
                                  0xff102031,0xff102030,0xff102031,
                                  0xff102030,0xff102031,0xfe102030}};
    auto similar = SimilarColorSelector{}.execute(image, 0xff102030, 0);
    check(similar && similar->alpha == std::vector<std::uint8_t>({255,0,255,0,255,0,255,0,0}),
          "similar color compares alpha and every RGB channel");
    auto four = ContiguousSelectionGrower{}.execute(image, {0,0}, 0, PixelConnectivity::Four);
    auto eight = ContiguousSelectionGrower{}.execute(image, {0,0}, 0, PixelConnectivity::Eight);
    check(four && four->alpha == std::vector<std::uint8_t>({255,0,0,0,0,0,0,0,0}), "four-way region");
    check(eight && eight->alpha == similar->alpha, "eight-way region");
    auto tolerance = SimilarColorSelector{}.execute(image, 0xff102030, 1);
    check(tolerance && tolerance->alpha == std::vector<std::uint8_t>(9,255), "channel maximum tolerance");
    check(!ContiguousSelectionGrower{}.execute(image, {-1,0}, 0), "out-of-bounds seed");
    RasterImageData gradual{{{0,0},3,1},{0xff000000,0xff000001,0xff000002}};
    auto seedRelative=ContiguousSelectionGrower{}.execute(gradual,{0,0},1);
    check(seedRelative && seedRelative->alpha == std::vector<std::uint8_t>({255,255,0}),
          "connected color comparison is relative to the seed rather than chaining");

    // Existing selections may contain several disconnected reference colors.
    // A soft original selection remains soft when newly matched pixels are added.
    RasterImageData selectedColors{{{5,9},7,1},
        {0xff112233,0xff112233,0xff998877,0xff112233,0xff998877,0xff44bb55,0xff44bb55}};
    RasterSelectionData seedColors{{{5,9},7,1},{128,0,0,0,0,255,0}};
    SelectionColorExpansionOptions expansion;
    expansion.mode = SelectionColorExpansionMode::Contiguous;
    auto grownColors = SelectionColorExpansion{}.execute(selectedColors, seedColors, expansion);
    check(grownColors && grownColors->alpha == std::vector<std::uint8_t>({128,255,0,0,0,255,255}),
          "grow must extend every selected color only through connected matching pixels");
    expansion.mode = SelectionColorExpansionMode::Similar;
    auto similarColors = SelectionColorExpansion{}.execute(selectedColors, seedColors, expansion);
    check(similarColors && similarColors->alpha == std::vector<std::uint8_t>({128,255,0,255,0,255,255}),
          "similar must find matching colors outside connected regions");
    check(seedColors.alpha == std::vector<std::uint8_t>({128,0,0,0,0,255,0}),
          "selection color expansion must preserve its input");
    auto emptyColors=seedColors; emptyColors.alpha.assign(7,0);
    check(!SelectionColorExpansion{}.execute(selectedColors,emptyColors,expansion), "color expansion requires an existing selection");
    auto wrongColors=seedColors; ++wrongColors.bounds.origin.x;
    check(!SelectionColorExpansion{}.execute(selectedColors,wrongColors,expansion), "color expansion requires matching bounds");
    expansion.maximumColorComparisons = 1;
    auto exceeded=SelectionColorExpansion{}.execute(selectedColors,seedColors,expansion);
    check(!exceeded && exceeded.error()==RasterOperationError::BudgetExceeded, "color expansion work budget must fail closed");
    expansion.maximumColorComparisons = 200000000;
    expansion.maximumUniqueColors = 1;
    auto tooMany=SelectionColorExpansion{}.execute(selectedColors,seedColors,expansion);
    check(!tooMany && tooMany.error()==RasterOperationError::BudgetExceeded, "unique color limit must fail closed");
    auto complete=seedColors; complete.alpha.assign(complete.alpha.size(),128);
    const auto completeResult=SelectionColorExpansion{}.execute(selectedColors,complete,expansion);
    check(completeResult && completeResult->alpha==complete.alpha,
          "a fully covered selection must remain a no-op without exhausting color limits");
    RasterImageData transparentColors{{{0,0},3,1},{0x00ff0000,0x000000ff,0xff000000}};
    RasterSelectionData transparentSeed{{{0,0},3,1},{128,0,0}};
    expansion.maximumUniqueColors=1000000;
    expansion.metric=SelectionColorMetric::PremultipliedRGBA;
    expansion.tolerance=0;
    auto transparentMatch=SelectionColorExpansion{}.execute(transparentColors,transparentSeed,expansion);
    check(transparentMatch && transparentMatch->alpha==std::vector<std::uint8_t>({128,255,0}),
          "premultiplied color metric must ignore hidden RGB but retain alpha differences");
    RasterImageData fractional{{{0,0},2,1},{0x80ff0000,0x80fe0000}};
    RasterSelectionData fractionalSeed{{{0,0},2,1},{128,0}};
    expansion.tolerance=127.5/65025.;
    auto below=SelectionColorExpansion{}.execute(fractional,fractionalSeed,expansion);
    expansion.tolerance=128./65025.;
    auto boundary=SelectionColorExpansion{}.execute(fractional,fractionalSeed,expansion);
    check(below && boundary && below->alpha==fractionalSeed.alpha &&
          boundary->alpha==std::vector<std::uint8_t>({128,255}),
          "premultiplied tolerance must compare fractional color distances without 8-bit rounding");
    expansion.metric=SelectionColorMetric::StraightRGBA;
    std::mt19937 random(8203);
    for (int trial=0; trial<48; ++trial) {
        RasterImageData sample{{{-11,17},6,5},std::vector<std::uint32_t>(30)};
        RasterSelectionData seeds{sample.bounds,std::vector<std::uint8_t>(30)};
        for (auto& pixel:sample.argb) pixel=random();
        for (auto& coverage:seeds.alpha) if (random()%5==0) coverage=std::uint8_t(1+random()%255);
        seeds.alpha[0]=128;
        expansion.maximumUniqueColors=1000000;
        const int toleranceByte=std::array<int,5>{0,1,31,127,255}[trial%5];
        expansion.tolerance=double(toleranceByte)/255.0;
        for (int metric=0; metric<2; ++metric) for (int mode=0; mode<3; ++mode) {
            expansion.mode=mode==0 ? SelectionColorExpansionMode::Similar : SelectionColorExpansionMode::Contiguous;
            expansion.metric=metric ? SelectionColorMetric::PremultipliedRGBA : SelectionColorMetric::StraightRGBA;
            expansion.connectivity=mode==2 ? PixelConnectivity::Eight : PixelConnectivity::Four;
            const auto actual=SelectionColorExpansion{}.execute(sample,seeds,expansion);
            const auto reference=reference_color_expansion(sample,seeds,mode!=0,mode==2 ? 8 : 4,toleranceByte,metric!=0);
            check(actual && actual->alpha==reference, "color expansion differs from the exhaustive reference");
        }
    }
    image.argb.pop_back();
    check(!SimilarColorSelector{}.execute(image, 0xff102030, 0), "truncated image is rejected");

    RasterImageData pixels{{{0,0},3,1}, {0xff112233,0x80112233,0xff445566}};
    RasterSelectionData soft{{{0,0},3,1}, {0,128,255}};
    auto clear = SelectionClearPatch{}.execute(pixels, soft);
    check(clear && clear->before.argb == pixels.argb
          && clear->after.argb == std::vector<std::uint32_t>({0xff112233,0x40112233,0x00445566}),
          "clear scales alpha while preserving hidden RGB and original pixels");
    auto cut = SelectionCutPatch{}.execute(pixels, soft);
    check(cut && cut->patch.after.argb == clear->after.argb
          && cut->clipboard.argb == std::vector<std::uint32_t>({0x00112233,0x40112233,0xff445566}),
          "cut produces separately owned selected pixels and source patch");
    RasterImageData background{{{0,0},3,1}, {0xff000000,0xff000000,0xff000000}};
    auto fill = MaskedFillEvaluator{}.execute(background, soft, 0xffff0000, 1.0);
    check(fill && fill->after.argb == std::vector<std::uint32_t>({0xff000000,0xff800000,0xffff0000}),
          "fill uses fractional selection coverage and source over");
    check(background.argb == std::vector<std::uint32_t>(3,0xff000000), "fill leaves input untouched");
    check(!MaskedFillEvaluator{}.execute(background, soft, 0xffff0000, -0.1), "invalid fill opacity rejected");
    RasterImageData clipboard{{{10,20},2,1}, {0xffff0000,0xff00ff00}};
    auto paste = PastePlacementPlan{}.execute(background, clipboard, {2,0}, 1.0);
    check(paste && paste->after.argb == std::vector<std::uint32_t>({0xff000000,0xff000000,0xffff0000}),
          "paste placement clips to target bounds");
    RasterImageData dark{bounds, std::vector<std::uint32_t>(9,0xff000000)};
    auto stroked = SelectionBoundaryStroker{}.execute(dark, *all, 1, 0xffffffff, 1.0);
    check(stroked && stroked->after.argb == std::vector<std::uint32_t>({0xffffffff,0xffffffff,0xffffffff,
          0xffffffff,0xff000000,0xffffffff,0xffffffff,0xffffffff,0xffffffff}), "stroke follows inner edge");
    RasterImageData transparent{{{0,0},1,1}, {0x00ff0000}};
    RasterImageData blue{{{0,0},1,1}, {0xff0000ff}};
    RasterEditPatchData change{transparent,blue};
    auto half = RasterEditFade{}.execute(change, 0.5);
    auto none = RasterEditFade{}.execute(change, 0.0);
    auto full = RasterEditFade{}.execute(change, 1.0);
    check(half && half->after.argb[0] == 0x800000ff, "fade interpolates premultiplied alpha");
    check(none && none->after.argb == transparent.argb && full && full->after.argb == blue.argb,
          "fade endpoints preserve bytes");

    RasterImageData grid{{{0,0},2,2}, {0xffff0000,0xff00ff00,0xff0000ff,0xffffffff}};
    RasterTransformMapping identity;
    auto identityPreview = RasterTransformPreview{}.execute(grid,identity,grid.bounds,TransformInterpolation::Nearest);
    check(identityPreview && identityPreview->argb == grid.argb, "identity transform preserves pixels");
    auto translated = identity;
    translated.matrix[2] = 1;
    auto moving = RasterTransformPreview{}.execute(grid,translated,{{0,0},3,2},TransformInterpolation::Nearest);
    check(moving && moving->argb == std::vector<std::uint32_t>({0,0xffff0000,0xff00ff00,
                      0,0xff0000ff,0xffffffff}), "affine translation inverse samples pixels");
    auto projected = identity;
    projected.matrix = {2,0,0, 0,1,0, 0.5,0,1};
    auto perspective = RasterTransformPreview{}.execute(grid,projected,{{0,0},2,2},TransformInterpolation::Nearest);
    check(perspective && perspective->argb == std::vector<std::uint32_t>({0xffff0000,0xff00ff00,
                         0xff0000ff,0}), "projective mapping uses homogeneous division");
    auto scaledIdentity = identity;
    for (auto &component : scaledIdentity.matrix) component *= 1e-20;
    auto rescaled = RasterTransformPreview{}.execute(grid,scaledIdentity,grid.bounds,TransformInterpolation::Nearest);
    check(rescaled && rescaled->argb == grid.argb, "homogeneous matrix scaling must not change a transform");
    RasterImageData alphaEdge{{{0,0},2,1},{0xffff0000,0x000000ff}};
    auto halfShift = identity; halfShift.matrix[2] = .5;
    auto smooth = RasterTransformPreview{}.execute(alphaEdge,halfShift,{{1,0},1,1},TransformInterpolation::Bilinear);
    check(smooth && smooth->argb[0] == 0x80ff0000, "bilinear samples premultiplied colors without transparent fringes");
    RasterTransformMapping mesh;
    mesh.kind = RasterTransformKind::Mesh;
    mesh.columns = 2; mesh.rows = 2;
    mesh.points = {{0,0},{4,0},{0,2},{4,2}};
    auto warped = RasterTransformPreview{}.execute(grid,mesh,{{0,0},4,2},TransformInterpolation::Nearest);
    check(warped && warped->argb == std::vector<std::uint32_t>({0xffff0000,0xffff0000,0xff00ff00,0xff00ff00,
                     0xff0000ff,0xff0000ff,0xffffffff,0xffffffff}), "mesh warp maps triangle interiors");
    auto nonAffine = mesh;
    nonAffine.columns = 3; nonAffine.rows = 2;
    nonAffine.points = {{0,0},{1,0},{2,0},{0,2},{1,4},{2,2}};
    auto bent = RasterTransformPreview{}.execute(grid,nonAffine,{{0,0},2,3},TransformInterpolation::Nearest);
    check(bent && bent->argb[4] == 0xff0000ff && bent->argb[5] == 0xffffffff,
          "non-affine interior mesh control point warps the lower edge");
    auto maskMoved = SelectionTransformSession{}.execute(*snapshot,translated,{{0,0},4,3},TransformInterpolation::Nearest);
    check(maskMoved && maskMoved->alpha[1 * 4 + 2] == 255 && maskMoved->alpha[1 * 4 + 1] == 0,
          "selection transform moves mask pixels");
    auto invalidMapping = identity;
    invalidMapping.matrix = {0,0,0, 0,0,0, 0,0,0};
    check(!RasterTransformPreview{}.execute(grid,invalidMapping,grid.bounds,TransformInterpolation::Nearest),
          "singular projective mapping is rejected");
    auto badMesh = mesh; badMesh.points[3] = badMesh.points[2];
    check(!RasterTransformPreview{}.execute(grid,badMesh,{{0,0},4,2},TransformInterpolation::Nearest),
          "degenerate mesh is rejected");
    auto extremeMesh=mesh;
    extremeMesh.points={{0,0},{1e308,0},{0,1e-300},{1e308,1e-300}};
    auto outsideExtreme=RasterTransformPreview{}.execute(grid,extremeMesh,{{0,2147483646},1,1},TransformInterpolation::Nearest);
    check(!outsideExtreme || outsideExtreme->argb[0] == 0,
          "extreme finite mesh coordinates do not cast non-finite samples to integers");
    FreeTransformState transformState;
    auto transformBegin = FreeTransformSession{}.execute(transformState,RasterSessionAction::Begin,&identity);
    auto transformUpdate = FreeTransformSession{}.execute(*transformBegin,RasterSessionAction::Update,&mesh);
    auto transformCancel = FreeTransformSession{}.execute(*transformUpdate,RasterSessionAction::Cancel);
    check(transformCancel && !transformCancel->active && transformCancel->current.kind == RasterTransformKind::Matrix,
          "free transform cancel restores original mapping");
    RasterImageData sourceTarget{{{0,0},3,1},{0xff000000,0xff000000,0xff000000}};
    RasterImageData overlay{{{1,0},1,1},{0xffff0000}};
    RasterSelectionData remove{{{0,0},1,1},{255}};
    auto committed = RasterTransformCommit{}.execute(sourceTarget,overlay,&remove,1);
    check(committed && committed->after.argb == std::vector<std::uint32_t>({0x00000000,0xffff0000,0xff000000})
          && committed->before.argb == sourceTarget.argb, "transform commit prepares clearing and compositing patch");

    historytest::Planes planes;
    planes.add("paint",3,1);
    std::memcpy(planes.values.at("paint").data.data(),background.argb.data(),background.argb.size()*sizeof(std::uint32_t));
    RasterEditHistory history;
    const auto historyPatch = historytest::patch<std::uint32_t>("paint",fill->after.bounds,fill->after.argb);
    auto recorded = history.apply(std::span(&historyPatch,1),planes.reader(),planes.writer(),"masked fill");
    check(recorded.ok() && recorded.changed && planes.at<std::uint32_t>("paint",1,0) == 0xff800000,
          "prepared patch can be applied through raster history");
    check(history.undo(planes.reader(),planes.writer()).ok() && planes.at<std::uint32_t>("paint",1,0) == 0xff000000,
          "raster history undoes the prepared edit");
    check(history.redo(planes.reader(),planes.writer()).ok() && planes.at<std::uint32_t>("paint",1,0) == 0xff800000,
          "raster history redoes the prepared edit");

    BrushPreset preset;
    preset.name = "captured"; preset.size = 37; preset.tipSequence.tips.push_back({});
    RasterImageData tipPixels{{{0,0},2,1},{0x80ffffff,0x80000000}};
    auto captured = BrushPresetCapture{}.execute(preset,&tipPixels,BrushTipCaptureMode::InvertedLuminance);
    check(captured && captured->name == preset.name && captured->size == 37
          && captured->tip.width == 2 && captured->tip.height == 1
          && captured->tip.mask == std::vector<std::byte>({std::byte{0},std::byte{128}})
          && captured->tipSequence.tips.empty(), "brush capture keeps settings and builds usable tip");
    auto settingsOnly = BrushPresetCapture{}.execute(preset);
    check(settingsOnly && settingsOnly->tipSequence.tips.size() == 1, "settings-only capture preserves sequence");
    RasterImageData oversizedTip{{{0,0},4097,1},std::vector<std::uint32_t>(4097,0xffffffff)};
    check(!BrushPresetCapture{}.execute(preset,&oversizedTip),
          "capture rejects tip dimensions that the brush preset cannot paint");

    return failures == 0 ? 0 : 1;
}
