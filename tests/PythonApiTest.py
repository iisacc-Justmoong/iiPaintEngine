"""Exercise the Python binding through real native bitmap sessions."""

from array import array
import math
import unittest
from concurrent.futures import ThreadPoolExecutor
import iipaintengine as pe

from iipaintengine import EngineError, Limits, PaintSession


class RasterOperationsTest(unittest.TestCase):
    """Exercise native raster operations and independently owned Python values."""

    def test_selection_and_edits(self):
        bounds = (0, 0, 3, 1)
        mask = pe.RasterSelection(bounds, (0, 128, 255))
        image = pe.RasterImage(bounds, (0xFF000000,) * 3)
        snapshot = pe.RasterSelectionSnapshot().execute(bounds, rectangle=(1, 0, 2, 1))
        self.assertEqual(snapshot.alpha, (0, 255, 255))
        self.assertEqual(pe.SelectionMorphology().execute(snapshot, "grow", 1).alpha, (255, 255, 255))
        state = pe.SelectionRefinementSession().execute(pe.SelectionRefinementState(), "begin", mask)
        state = pe.SelectionRefinementSession().execute(state, "update", snapshot)
        state = pe.SelectionRefinementSession().execute(state, "cancel")
        self.assertEqual(state.current, mask)
        self.assertFalse(state.active)
        self.assertEqual(pe.SimilarColorSelector().execute(image, 0xFF000000, 0).alpha, (255,) * 3)
        self.assertEqual(pe.ContiguousSelectionGrower().execute(image, (0, 0), 0).alpha, (255,) * 3)
        selected_colors = pe.RasterImage((5, 9, 7, 1),
            (0xFF112233, 0xFF112233, 0xFF998877, 0xFF112233, 0xFF998877, 0xFF44BB55, 0xFF44BB55))
        seeds = pe.RasterSelection((5, 9, 7, 1), (128, 0, 0, 0, 0, 255, 0))
        self.assertEqual(pe.SelectionColorExpansion().execute(selected_colors, seeds, "contiguous").alpha,
                         (128, 255, 0, 0, 0, 255, 255))
        self.assertEqual(pe.SelectionColorExpansion().execute(selected_colors, seeds, "similar").alpha,
                         (128, 255, 0, 255, 0, 255, 255))
        diagonal = pe.RasterImage((0, 0, 3, 3), (0xFF000000, 0xFFFFFFFF, 0xFFFFFFFF,
                                                  0xFFFFFFFF, 0xFF000000, 0xFFFFFFFF,
                                                  0xFFFFFFFF, 0xFFFFFFFF, 0xFF000000))
        one = pe.RasterSelection((0, 0, 3, 3), (128, 0, 0, 0, 0, 0, 0, 0, 0))
        self.assertEqual(pe.SelectionColorExpansion().execute(diagonal, one, "contiguous", connectivity=4).alpha,
                         one.alpha)
        self.assertEqual(pe.SelectionColorExpansion().execute(diagonal, one, "contiguous", connectivity=8).alpha,
                         (128, 0, 0, 0, 255, 0, 0, 0, 255))
        transparent = pe.RasterImage((0, 0, 3, 1), (0x00FF0000, 0x000000FF, 0xFF000000))
        transparent_seed = pe.RasterSelection((0, 0, 3, 1), (128, 0, 0))
        self.assertEqual(pe.SelectionColorExpansion().execute(transparent, transparent_seed, "similar",
                                                              metric="premultiplied").alpha, (128, 255, 0))
        with self.assertRaises(EngineError):
            pe.SelectionColorExpansion().execute(selected_colors, seeds, "similar", maximum_color_comparisons=1)
        with self.assertRaises(ValueError):
            pe.SelectionColorExpansion().execute(selected_colors, seeds, "contiguous", connectivity=6)
        filled = pe.MaskedFillEvaluator().execute(image, mask, 0xFFFF0000)
        self.assertEqual(filled.after.pixels, (0xFF000000, 0xFF800000, 0xFFFF0000))
        clear = pe.SelectionClearPatch().execute(image, mask)
        cut = pe.SelectionCutPatch().execute(image, mask)
        self.assertEqual(cut.patch, clear)
        pasted = pe.PastePlacementPlan().execute(image, cut.clipboard, (0, 0))
        self.assertEqual(pasted.after.pixels, image.pixels)
        faded = pe.RasterEditFade().execute(filled, 0)
        self.assertEqual(faded.after, image)
        edge = pe.SelectionBoundaryStroker().execute(image, snapshot, 1, 0xFFFFFFFF)
        self.assertEqual(edge.after.pixels, (0xFF000000, 0xFFFFFFFF, 0xFFFFFFFF))

    def test_transforms_and_brush_capture(self):
        image = pe.RasterImage((0, 0, 2, 1), (0xFFFF0000, 0xFF00FF00))
        mapping = pe.RasterTransformMapping(matrix=(1, 0, 1, 0, 1, 0, 0, 0, 1))
        preview = pe.RasterTransformPreview().execute(image, mapping, (0, 0, 3, 1))
        self.assertEqual(preview.pixels, (0, 0xFFFF0000, 0xFF00FF00))
        mesh = pe.RasterTransformMapping(kind="mesh", columns=2, rows=2,
                                         points=((0, 0), (4, 0), (0, 1), (4, 1)))
        warped = pe.RasterTransformPreview().execute(image, mesh, (0, 0, 4, 1))
        self.assertEqual(warped.pixels, (0xFFFF0000, 0xFFFF0000, 0xFF00FF00, 0xFF00FF00))
        selection = pe.RasterSelection((0, 0, 2, 1), (255, 0))
        moved = pe.SelectionTransformSession().execute(selection, mapping, (0, 0, 3, 1))
        self.assertEqual(moved.alpha, (0, 255, 0))
        state = pe.FreeTransformSession().execute(pe.FreeTransformState(), "begin", mapping)
        state = pe.FreeTransformSession().execute(state, "update", mesh)
        cancelled = pe.FreeTransformSession().execute(state, "cancel")
        self.assertFalse(cancelled.active)
        self.assertEqual(cancelled.current, mapping)
        target = pe.RasterImage((0, 0, 3, 1), (0xFF000000,) * 3)
        patch = pe.RasterTransformCommit().execute(target, preview, selection)
        self.assertEqual(patch.after.pixels, (0, 0xFFFF0000, 0xFF00FF00))
        with pe.PaintSession(2, 1) as session:
            preset = session.brush_preset_data()
            captured = pe.BrushPresetCapture().execute(preset, image, mode="alpha")
            session.set_brush_preset_data(captured)
            self.assertEqual(pe.BrushPresetCapture().execute(captured), captured)
            oversized = pe.RasterImage((0, 0, 4097, 1), (0xFFFFFFFF,) * 4097)
            with self.assertRaises(pe.EngineError):
                pe.BrushPresetCapture().execute(preset, oversized)

    def test_invalid_transform_is_reported(self):
        image = pe.RasterImage((0, 0, 1, 1), (0xFFFFFFFF,))
        mapping = pe.RasterTransformMapping(matrix=(0,) * 9)
        with self.assertRaises(pe.EngineError):
            pe.RasterTransformPreview().execute(image, mapping, (0, 0, 1, 1))


class PaintSessionTest(unittest.TestCase):
    """Check owned pixels, input, history, file bytes, and event budgets."""

    def test_paint_history_and_png_round_trip(self):
        with PaintSession(16, 12, clear_argb=0xFF102030) as session:
            self.assertEqual((session.width, session.height), (16, 12))
            with self.assertRaises(AttributeError):
                session.width = 1
            original = session.pixels()
            self.assertIsInstance(original, array)
            self.assertEqual(original.tolist(), [0xFF102030] * 192)
            session.set_brush(size=5, color=0xFFFF0000)
            preset = session.brush_preset_data()
            session.set_brush_preset_data(preset)
            first = session.pointer("press", 5, 5, 0.0, pressure=1.0)
            self.assertTrue(first.stroke_active)
            self.assertNotEqual(session.pixels(), original)
            self.assertEqual(session.pixels(preview=False), session.pixels())
            session.pointer("move", 9, 5, 0.1, pressure=0.7)
            last = session.pointer("release", 9, 5, 0.2, pressure=0.7)
            self.assertTrue(last.committed)
            painted = session.pixels(preview=False)
            self.assertEqual(session.pixels(), painted)
            self.assertTrue(session.undo())
            self.assertEqual(session.pixels(), original)
            self.assertTrue(session.redo())
            self.assertEqual(session.pixels(), painted)
            painted[0] = 0  # Python owns this array; changing it cannot change the engine.
            self.assertEqual(session.pixels()[0], original[0])
            encoded = session.encode("png")
            self.assertTrue(encoded.startswith(b"\x89PNG\r\n\x1a\n"))
            with PaintSession.from_bytes(encoded) as reopened:
                self.assertEqual((reopened.width, reopened.height), (16, 12))
                self.assertEqual(reopened.pixels(), session.pixels())
            session.clear(0xFFFFFFFF)
            self.assertEqual(session.pixels().tolist(), [0xFFFFFFFF] * 192)
            self.assertTrue(session.undo())
        with self.assertRaises(RuntimeError):
            session.pixels()

    def test_rejected_input_preserves_preview_and_can_resume(self):
        with PaintSession(16, 16, limits=Limits(max_dabs_per_event=4, max_projected_pixels=4096)) as session:
            session.set_brush(size=2, color=0xFF00FF00)
            session.pointer("press", 4, 4, 0.0)
            before = session.pixels()
            with self.assertRaises(EngineError) as caught:
                session.pointer("move", 1e9, 4, 1.0)
            self.assertEqual(caught.exception.code, "budget_exceeded")
            self.assertEqual(session.pixels(), before)
            session.pointer("release", 4, 4, 0.1)
            self.assertFalse(session.redo())

    def test_history_budget_and_empty_undo_restore_preview(self):
        policy = Limits(max_history_bytes=0, max_history_entries=0)
        with PaintSession(8, 8, limits=policy) as session:
            session.set_brush(size=3, color=0xFFFFFFFF)
            original = session.pixels()
            session.pointer("press", 4, 4, 0.0)
            self.assertNotEqual(session.pixels(), original)
            with self.assertRaises(EngineError) as caught:
                session.pointer("release", 4, 4, 0.1)
            self.assertEqual(caught.exception.code, "budget_exceeded")
            self.assertEqual(session.pixels(), original)
            session.pointer("press", 4, 4, 1.0)
            self.assertFalse(session.undo())
            self.assertEqual(session.pixels(), original)

    def test_auto_save_failure_reports_committed_live_pixels(self):
        # This readable 1x1 GIF has no writer; its stroke must survive failed auto-save.
        gif = bytes([71, 73, 70, 56, 57, 97, 1, 0, 1, 0, 128, 0, 0, 0, 0, 0,
                     255, 255, 255, 44, 0, 0, 0, 0, 1, 0, 1, 0, 0, 2, 2, 68, 1, 0, 59])
        with PaintSession.from_bytes(gif) as session:
            original = session.pixels()
            session.set_brush(size=1, color=0xFFFFFFFF)
            session.pointer("press", 0, 0, 0)
            with self.assertRaises(EngineError) as caught:
                session.pointer("release", 0, 0, 0.1)
            self.assertEqual(caught.exception.code, "io_failure")
            self.assertTrue(caught.exception.update.committed)
            self.assertNotEqual(session.pixels(), original)
            self.assertTrue(session.encode("png").startswith(b"\x89PNG"))
            self.assertTrue(session.undo())
            self.assertEqual(session.pixels(), original)

    def test_invalid_inputs_and_lifetimes(self):
        with self.assertRaises((ValueError, EngineError)):
            PaintSession(0, 8)
        with self.assertRaises((ValueError, EngineError)):
            PaintSession.from_bytes(b"not an image")
        with PaintSession(8, 8) as session:
            with self.assertRaises(ValueError):
                session.pointer("wrong-phase", 1, 1, 0)
            with self.assertRaises(EngineError):
                session.pointer("press", math.nan, 1, 0)
            with self.assertRaises(EngineError):
                session.set_brush_preset_data(b"invalid")
            session.close()
            session.close()
            with self.assertRaises(RuntimeError):
                session.clear()


class SelectionNeighborhoodPythonTest(unittest.TestCase):
    def test_border_smooth_and_failures(self):
        budget = pe.SelectionNeighborhoodBudget(10000, 1000000, 1000000)
        original = pe.RasterSelection((0, 0, 3, 3), (255,) * 9)
        border = pe.SelectionCenteredBorder().execute(original, 2, budget)
        self.assertEqual(border.bounds, original.bounds)
        self.assertEqual(border.alpha, (255, 255, 255, 255, 0, 255, 255, 255, 255))
        self.assertEqual(original.alpha, (255,) * 9)
        binary = pe.RasterSelection((0, 0, 3, 3), (255, 255, 255, 255, 255, 0, 0, 0, 0))
        self.assertEqual(pe.SelectionMedianSmoother().execute(binary, 1, budget).alpha[4], 255)
        with self.assertRaises(pe.EngineError) as invalid:
            pe.SelectionCenteredBorder().execute(original, 0, budget)
        self.assertEqual(invalid.exception.code, "invalid_argument")
        with self.assertRaises(pe.EngineError) as exceeded:
            pe.SelectionMedianSmoother().execute(original, 1, pe.SelectionNeighborhoodBudget(1, 1, 1))
        self.assertEqual(exceeded.exception.code, "budget_exceeded")
        self.assertEqual(original.alpha, (255,) * 9)
        with ThreadPoolExecutor(max_workers=4) as pool:
            results = list(pool.map(lambda _: pe.SelectionCenteredBorder().execute(original, 2, budget), range(32)))
        self.assertTrue(all(value == border for value in results))
        self.assertEqual(original.alpha, (255,) * 9)



if __name__ == "__main__":
    unittest.main()
