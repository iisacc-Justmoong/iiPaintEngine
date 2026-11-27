#include <iiPaintEngine>
#include "Selection/SelectionOperations.h"
#include "Tool/RasterEditOperations.h"
#include "Transform/RasterTransformOperations.h"
#include "Brush/BrushPresetCapture.h"
#include "RasterHistoryTestUtils.h"

#include <cstdint>
#include <iostream>
#include <vector>

namespace {
int failures = 0;
void check(bool value, const char *name)
{
    if (!value) { std::cerr << name << '\n'; ++failures; }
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
