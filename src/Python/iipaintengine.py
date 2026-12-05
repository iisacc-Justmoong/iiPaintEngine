"""Python access to iiPaintEngine's native in-memory bitmap painting session.

ARGB pixels and encoded files returned by this module are owned by the caller.
The native session never opens a host file; applications control file I/O.
"""

from __future__ import annotations

from array import array
import ctypes
import ctypes.util
from dataclasses import dataclass
import math
import os
from pathlib import Path
import sys
import threading


class EngineError(RuntimeError):
    """Native failure; input errors expose the update, including a committed edit on I/O failure."""

    def __init__(self, code: str, message: str):
        super().__init__(message)
        self.code = code
        self.update = None


@dataclass(frozen=True)
class Limits:
    """Per-event work and shared undo/redo retention limits for a session."""

    max_dabs_per_event: int = 4096
    max_projected_pixels: int = 1_048_576
    max_history_bytes: int = 64 * 1024 * 1024
    max_history_entries: int = 32


@dataclass(frozen=True)
class Update:
    """Pointer update and affected bitmap rectangle in pixels."""

    committed: bool
    stroke_active: bool
    dirty_bounds: tuple[int, int, int, int]


class _Limits(ctypes.Structure):
    """Mirror the native event and history policy without Python-owned pointers."""

    _fields_ = [(name, ctypes.c_size_t) for name in (
        "max_dabs_per_event", "max_projected_pixels", "max_history_bytes", "max_history_entries")]


class _Pointer(ctypes.Structure):
    """Length-independent tablet input sent to the C ABI."""

    _fields_ = [("x", ctypes.c_double), ("y", ctypes.c_double), ("time", ctypes.c_double),
                ("pressure", ctypes.c_double), ("phase", ctypes.c_int)]


class _Update(ctypes.Structure):
    """Native update values copied into an immutable Python object."""

    _fields_ = [("committed", ctypes.c_int), ("stroke_active", ctypes.c_int),
                ("dirty_x", ctypes.c_int32), ("dirty_y", ctypes.c_int32),
                ("dirty_width", ctypes.c_int32), ("dirty_height", ctypes.c_int32)]


def _load_library():
    """Find an explicit library, an installed sibling, or a system library."""
    explicit = os.environ.get("IIPAINTENGINE_LIBRARY")
    if explicit:
        library = Path(explicit).expanduser()
    else:
        extension = ".dll" if sys.platform == "win32" else ".dylib" if sys.platform == "darwin" else ".so"
        name = ("iiPaintEngineC" if sys.platform == "win32" else "libiiPaintEngineC") + extension
        root = Path(__file__).resolve().parent.parent
        candidates = [root / name]
        if sys.platform == "win32":
            candidates.insert(0, root.parent / "bin" / name)
        library = next((candidate for candidate in candidates if candidate.is_file()), None)
        if library is None:
            library = ctypes.util.find_library("iiPaintEngineC")
        if not library:
            raise OSError("iiPaintEngine native library was not found; set IIPAINTENGINE_LIBRARY")
    # Keep the directory handle alive while Windows resolves this DLL's engine dependency.
    directory = None
    if sys.platform == "win32" and hasattr(os, "add_dll_directory"):
        directory = os.add_dll_directory(str(Path(library).resolve().parent))
    return ctypes.CDLL(str(library)), directory


_lib, _dll_directory = _load_library()
_void = ctypes.c_void_p
_error = ctypes.c_char_p
_size = ctypes.c_size_t
_u32 = ctypes.c_uint32
_limits_ptr = ctypes.POINTER(_Limits)
_output = ctypes.POINTER(_void)
_size_out = ctypes.POINTER(_size)


def _declare(name, arguments, result=ctypes.c_int):
    """Bind an exact ABI signature before any native invocation."""
    function = getattr(_lib, name)
    function.argtypes = arguments
    function.restype = result
    return function


_version = _declare("iip_abi_version", [], _u32)
if _version() != 1:
    raise ImportError("iiPaintEngine Python module and native ABI versions do not match")
_create = _declare("iip_paint_create", [ctypes.c_int32, ctypes.c_int32, _u32, _limits_ptr, _output, _error, _size])
_open = _declare("iip_paint_open", [_void, _size, _limits_ptr, _output, _error, _size])
_destroy = _declare("iip_paint_destroy", [_void], None)
_dimensions = _declare("iip_paint_dimensions", [_void, ctypes.POINTER(ctypes.c_int32), ctypes.POINTER(ctypes.c_int32), _error, _size])
_brush = _declare("iip_paint_set_brush", [_void, ctypes.c_float, ctypes.c_float, ctypes.c_float,
                                          ctypes.c_float, _u32, ctypes.c_int, _error, _size])
_set_preset = _declare("iip_paint_set_preset", [_void, ctypes.c_char_p, _size, _error, _size])
_get_preset = _declare("iip_paint_get_preset", [_void, _output, _size_out, _error, _size])
_event = _declare("iip_paint_event", [_void, ctypes.POINTER(_Pointer), ctypes.POINTER(_Update), _error, _size])
_advance = _declare("iip_paint_advance_time", [_void, ctypes.c_double, ctypes.POINTER(_Update), _error, _size])
_cancel = _declare("iip_paint_cancel", [_void, _error, _size])
_clear = _declare("iip_paint_clear", [_void, _u32, _error, _size])
_history = _declare("iip_paint_history", [_void, ctypes.c_int, _error, _size])
_pixels = _declare("iip_paint_copy_pixels", [_void, ctypes.c_int, ctypes.POINTER(_u32), _size, _error, _size])
_encode = _declare("iip_paint_encode", [_void, ctypes.c_char_p, _size, _output, _size_out, _error, _size])
_free = _declare("iip_buffer_free", [_void], None)
_status_names = {1: "invalid_argument", 2: "engine_error", 3: "budget_exceeded", 5: "out_of_memory", 6: "io_failure"}


def _call(function, *arguments, allow_no_history=False):
    """Return normally for success and translate native errors to Python exceptions."""
    message = ctypes.create_string_buffer(1024)
    status = function(*arguments, message, len(message))
    if status == 4 and allow_no_history:
        return False
    if status:
        raise EngineError(_status_names.get(status, "unknown"), message.value.decode("utf-8", "replace"))
    return True


def _native_limits(limits):
    """Validate representability before passing optional policy values to C++."""
    if limits is None:
        return None
    if not isinstance(limits, Limits):
        raise TypeError("limits must be a Limits instance")
    values = tuple(getattr(limits, name) for name, _ in _Limits._fields_)
    maximum = (1 << (ctypes.sizeof(_size) * 8)) - 1
    if any(not isinstance(value, int) or isinstance(value, bool) or value < 0 or value > maximum for value in values):
        raise ValueError("limits must be nonnegative integers representable by size_t")
    return _Limits(*values)


def _argb(value):
    """Reject implicit integer wrapping at the unsigned ARGB32 boundary."""
    if not isinstance(value, int) or isinstance(value, bool) or not 0 <= value <= 0xFFFFFFFF:
        raise ValueError("ARGB must be an integer between 0 and 0xFFFFFFFF")
    return value


def _as_bytes(value, maximum):
    """Check a byte limit before copying a caller's buffer; retain existing bytes."""
    try:
        view = memoryview(value)
    except TypeError as error:
        raise TypeError("a bytes-like object is required") from error
    if view.nbytes > maximum:
        raise ValueError("input exceeds the native encoded-byte limit")
    return value if isinstance(value, bytes) else view.tobytes()


def _update(value):
    """Convert a native rectangle and flags without exposing native storage."""
    return Update(bool(value.committed), bool(value.stroke_active),
                  (value.dirty_x, value.dirty_y, value.dirty_width, value.dirty_height))


class PaintSession:
    """Own a native bitmap, its streaming stroke state, and undo/redo history.

    All public operations on this object are serialized. Live pixels are returned
    as independent row-major arrays of unsigned ARGB32 words.
    """

    def __init__(self, width, height, *, clear_argb=0, limits=None):
        """Create a blank in-memory bitmap using the requested work limits."""
        if any(not isinstance(v, int) or isinstance(v, bool) or not 0 < v < 2**31 for v in (width, height)):
            raise ValueError("width and height must be positive 32-bit integers")
        self._lock = threading.RLock()
        self._handle = _void()
        policy = _native_limits(limits)
        _call(_create, width, height, _argb(clear_argb), policy, ctypes.byref(self._handle))
        self._width, self._height = width, height

    @classmethod
    def from_bytes(cls, data, *, limits=None):
        """Decode one complete encoded bitmap without reading a host file."""
        payload = _as_bytes(data, 256 * 1024 * 1024)
        result = cls.__new__(cls)
        result._lock = threading.RLock()
        result._handle = _void()
        policy = _native_limits(limits)
        _call(_open, ctypes.c_char_p(payload), len(payload), policy, ctypes.byref(result._handle))
        width, height = ctypes.c_int32(), ctypes.c_int32()
        try:
            _call(_dimensions, result._handle, ctypes.byref(width), ctypes.byref(height))
        except Exception:
            result.close()
            raise
        result._width, result._height = width.value, height.value
        return result

    @property
    def width(self):
        """Return the immutable native bitmap width in pixels."""
        return self._width

    @property
    def height(self):
        """Return the immutable native bitmap height in pixels."""
        return self._height

    def _session(self):
        """Return the live handle while the caller holds this session's lock."""
        if not self._handle or not self._handle.value:
            raise RuntimeError("paint session is closed")
        return self._handle

    def close(self):
        """Release the native session; subsequent operations fail and repeated closes are safe."""
        with self._lock:
            if self._handle and self._handle.value:
                _destroy(self._handle)
                self._handle = _void()

    def __enter__(self):
        """Return the live session for use as a context manager."""
        with self._lock:
            self._session()
        return self

    def __exit__(self, exception_type, exception, traceback):
        """Release the session even when the context body raises."""
        self.close()

    def __del__(self):
        """Release a forgotten live handle when Python destroys its owner."""
        handle = getattr(self, "_handle", None)
        if handle and handle.value:
            _destroy(handle)
            self._handle = _void()

    def set_brush(self, *, size=16, opacity=1, hardness=1, flow=1, color=0xFF000000, eraser=False):
        """Set basic brush properties for the next stroke, preserving other preset settings."""
        with self._lock:
            _call(_brush, self._session(), size, opacity, hardness, flow, _argb(color), bool(eraser))

    def set_brush_preset_data(self, data):
        """Restore a native versioned brush preset, rejecting invalid data atomically."""
        payload = _as_bytes(data, 40 * 1024 * 1024)
        with self._lock:
            _call(_set_preset, self._session(), payload, len(payload))

    def _bytes_result(self, function, *arguments):
        """Copy and release one native byte buffer even if Python allocation fails."""
        result, size = _void(), _size()
        _call(function, *arguments, ctypes.byref(result), ctypes.byref(size))
        try:
            return ctypes.string_at(result, size.value)
        finally:
            _free(result)

    def brush_preset_data(self):
        """Return the current native preset as independently owned UTF-8 bytes."""
        with self._lock:
            return self._bytes_result(_get_preset, self._session())

    def pointer(self, phase, x, y, time, *, pressure=1.0):
        """Submit a tablet press, move, release or cancel at a monotonic time in seconds."""
        phases = {"press": 0, "move": 1, "release": 2, "cancel": 3}
        if phase not in phases:
            raise ValueError("phase must be press, move, release, or cancel")
        event, update = _Pointer(x, y, time, pressure, phases[phase]), _Update()
        with self._lock:
            try:
                _call(_event, self._session(), ctypes.byref(event), ctypes.byref(update))
            except EngineError as error:
                error.update = _update(update)
                raise
        return _update(update)

    def advance_time(self, seconds):
        """Advance an active time-based brush using the caller's monotonic clock."""
        update = _Update()
        with self._lock:
            try:
                _call(_advance, self._session(), seconds, ctypes.byref(update))
            except EngineError as error:
                error.update = _update(update)
                raise
        return _update(update)

    def cancel(self):
        """Cancel an unfinished stroke and restore its stroke-start bitmap."""
        with self._lock:
            _call(_cancel, self._session())

    def clear(self, argb=0):
        """Fill the canvas as one undoable edit."""
        with self._lock:
            _call(_clear, self._session(), _argb(argb))

    def undo(self):
        """Undo one edit; return False if no undo entry is available."""
        with self._lock:
            return _call(_history, self._session(), 0, allow_no_history=True)

    def redo(self):
        """Redo one edit; return False if no redo entry is available."""
        with self._lock:
            return _call(_history, self._session(), 1, allow_no_history=True)

    def pixels(self, *, preview=True):
        """Return live ARGB32 pixels; ``preview`` is a compatibility-only argument."""
        with self._lock:
            session = self._session()
            result = array("I", [0]) * (self.width * self.height)
            if result.itemsize != ctypes.sizeof(_u32):
                raise RuntimeError("Python unsigned-int array is not 32 bits on this platform")
            buffer = (_u32 * len(result)).from_buffer(result)
            _call(_pixels, session, bool(preview), buffer, len(result))
        return result

    def encode(self, format="png"):
        """Encode current bitmap pixels to bytes in an engine-supported writer format."""
        if not isinstance(format, str):
            raise TypeError("format must be a string")
        try:
            encoded_format = format.encode("ascii")
        except UnicodeEncodeError as error:
            raise ValueError("format must be an ASCII writer name") from error
        with self._lock:
            return self._bytes_result(_encode, self._session(), encoded_format, len(encoded_format))

# Raster editing values are immutable Python-owned copies. The native bridge
# borrows temporary C arrays only for each synchronous operation.
@dataclass(frozen=True)
class RasterImage:
    """Absolute (x, y, width, height) bounds and owned row-major straight ARGB32 pixels."""
    bounds: tuple
    pixels: tuple

    def __post_init__(self):
        object.__setattr__(self, "bounds", tuple(self.bounds))
        object.__setattr__(self, "pixels", tuple(self.pixels))
        _raster_rect(self.bounds)
        for pixel in self.pixels:
            _argb(pixel)


@dataclass(frozen=True)
class RasterSelection:
    """Finite byte coverage at absolute pixel coordinates; outside coverage is zero."""
    bounds: tuple
    alpha: tuple

    def __post_init__(self):
        object.__setattr__(self, "bounds", tuple(self.bounds))
        object.__setattr__(self, "alpha", tuple(self.alpha))
        _raster_rect(self.bounds)
        if any(not isinstance(a, int) or isinstance(a, bool) or not 0 <= a <= 255 for a in self.alpha):
            raise ValueError("selection samples must be bytes")


@dataclass(frozen=True)
class RasterEditPatch:
    """Independent before and after values; caller applies and records the patch."""
    before: RasterImage
    after: RasterImage


@dataclass(frozen=True)
class SelectionCutResult:
    """Uncommitted source patch and independently owned clipboard image."""
    patch: RasterEditPatch
    clipboard: RasterImage


@dataclass(frozen=True)
class SelectionRefinementState:
    """Externally owned selection session state for begin/update/commit/cancel."""
    active: bool = False
    original: RasterSelection | None = None
    current: RasterSelection | None = None


@dataclass(frozen=True)
class RasterTransformMapping:
    """Source-to-destination 3x3 matrix or a regular source-grid destination mesh."""
    kind: str = "matrix"
    matrix: tuple = (1, 0, 0, 0, 1, 0, 0, 0, 1)
    columns: int = 0
    rows: int = 0
    points: tuple = ()

    def __post_init__(self):
        object.__setattr__(self, "matrix", tuple(self.matrix))
        object.__setattr__(self, "points", tuple(tuple(p) for p in self.points))


@dataclass(frozen=True)
class FreeTransformState:
    """Caller-owned free-transform session with independent original and current mappings."""
    active: bool = False
    original: RasterTransformMapping | None = None
    current: RasterTransformMapping | None = None


class _RasterRect(ctypes.Structure):
    _fields_ = [(name, ctypes.c_int32) for name in ("x", "y", "width", "height")]


class _RasterPixels(ctypes.Structure):
    _fields_ = [("bounds", _RasterRect), ("data", ctypes.POINTER(_u32)), ("count", _size)]


class _RasterMask(ctypes.Structure):
    _fields_ = [("bounds", _RasterRect), ("data", ctypes.POINTER(ctypes.c_uint8)), ("count", _size)]


class _RasterMapping(ctypes.Structure):
    _fields_ = [("kind", ctypes.c_int), ("matrix", ctypes.c_double * 9),
                ("columns", _u32), ("rows", _u32), ("points", ctypes.POINTER(ctypes.c_double)),
                ("point_values", _size)]


class _RasterRequest(ctypes.Structure):
    _fields_ = [("operation", ctypes.c_int), ("action", ctypes.c_int), ("flag", ctypes.c_int), ("mode", ctypes.c_int),
                ("radius", _u32), ("color", _u32), ("tolerance", _u32),
                ("amount", ctypes.c_double), ("feather", ctypes.c_double), ("rectangle", ctypes.c_double * 4),
                ("bounds", _RasterRect), ("x", ctypes.c_int32), ("y", ctypes.c_int32),
                ("image", _RasterPixels), ("other", _RasterPixels), ("mask", _RasterMask),
                ("original_mask", _RasterMask), ("candidate_mask", _RasterMask),
                ("mapping", _RasterMapping), ("original_mapping", _RasterMapping), ("candidate_mapping", _RasterMapping),
                ("preset", ctypes.c_char_p), ("preset_size", _size)]


class _RasterResult(ctypes.Structure):
    _fields_ = [("bounds", _RasterRect), ("original_bounds", _RasterRect), ("extra_bounds", _RasterRect),
                ("before", ctypes.POINTER(_u32)), ("pixels", ctypes.POINTER(_u32)),
                ("extra_pixels", ctypes.POINTER(_u32)), ("mask", ctypes.POINTER(ctypes.c_uint8)),
                ("original_mask", ctypes.POINTER(ctypes.c_uint8)), ("count", _size), ("original_count", _size),
                ("extra_count", _size), ("data", _void), ("data_size", _size), ("active", ctypes.c_int)]


_raster_native = _declare("iip_raster_execute", [ctypes.POINTER(_RasterRequest), ctypes.POINTER(_RasterResult), _error, _size])
_raster_free = _declare("iip_raster_result_free", [ctypes.POINTER(_RasterResult)], None)


def _raster_rect(bounds):
    """Reject integer wrapping before crossing the ABI; native code validates extents."""
    if len(bounds) != 4 or any(not isinstance(v, int) or isinstance(v, bool) or not -(2**31) <= v < 2**31 for v in bounds):
        raise ValueError("bounds must contain four signed 32-bit integers")
    return _RasterRect(*bounds)


def _rect_tuple(rect):
    """Detach coordinates from a native result before its buffers are released."""
    return (rect.x, rect.y, rect.width, rect.height)


def _point(point):
    """Reject coordinate wrapping before constructing a signed native point."""
    if len(point) != 2 or any(not isinstance(v, int) or isinstance(v, bool) or not -(2**31) <= v < 2**31 for v in point):
        raise ValueError("point must contain two signed 32-bit integers")
    return point


def _uint(value, maximum=2**32-1):
    """Keep Python integers inside the unsigned range accepted by the ABI."""
    if not isinstance(value, int) or isinstance(value, bool) or not 0 <= value <= maximum:
        raise ValueError("unsigned parameter out of range")
    return value


def _image_view(value, keep):
    """Borrow a copied native array until the synchronous operation returns."""
    if not isinstance(value, RasterImage):
        raise TypeError("expected RasterImage")
    storage = (_u32 * len(value.pixels))(*value.pixels)
    keep.append(storage)
    return _RasterPixels(_raster_rect(value.bounds), storage, len(value.pixels))


def _mask_view(value, keep):
    """Borrow a byte array without exposing Python-owned state to mutation."""
    if not isinstance(value, RasterSelection):
        raise TypeError("expected RasterSelection")
    storage = (ctypes.c_uint8 * len(value.alpha))(*value.alpha)
    keep.append(storage)
    return _RasterMask(_raster_rect(value.bounds), storage, len(value.alpha))


def _mapping_view(value, keep):
    """Flatten an immutable transform and retain control points for the call."""
    if not isinstance(value, RasterTransformMapping) or value.kind not in ("matrix", "mesh") or len(value.matrix) != 9:
        raise ValueError("expected a matrix or mesh mapping with nine matrix values")
    if any(len(p) != 2 for p in value.points):
        raise ValueError("each mesh control point must have two coordinates")
    flat = [coordinate for point in value.points for coordinate in point]
    storage = (ctypes.c_double * len(flat))(*flat)
    keep.append(storage)
    return _RasterMapping(value.kind == "mesh", (ctypes.c_double * 9)(*value.matrix),
                          _uint(value.columns), _uint(value.rows), storage, len(flat))


def _request(operation):
    """Initialize unused request fields to zero and opacity to its neutral value."""
    request = _RasterRequest()
    request.operation = operation
    request.amount = 1.0
    return request


def _run_raster(request):
    """Copy every native output before releasing all native allocations."""
    result = _RasterResult()
    try:
        _call(_raster_native, ctypes.byref(request), ctypes.byref(result))
        bounds, original_bounds, extra_bounds = map(_rect_tuple, (result.bounds, result.original_bounds, result.extra_bounds))
        pixels = RasterImage(bounds, tuple(result.pixels[:result.count])) if result.pixels else None
        before = RasterImage(bounds, tuple(result.before[:result.count])) if result.before else None
        extra = RasterImage(extra_bounds, tuple(result.extra_pixels[:result.extra_count])) if result.extra_pixels else None
        mask = RasterSelection(bounds, tuple(result.mask[:result.count])) if result.mask else None
        original = RasterSelection(original_bounds, tuple(result.original_mask[:result.original_count])) if result.original_mask else None
        data = ctypes.string_at(result.data, result.data_size) if result.data else b""
        return pixels, before, extra, mask, original, data, bool(result.active)
    finally:
        _raster_free(ctypes.byref(result))


def _patch(result):
    """Combine independently copied native before and after images."""
    return RasterEditPatch(result[1], result[0])


def _session_action(value):
    """Map stable public action names to the checked native transition enum."""
    actions = {"begin": 0, "update": 1, "commit": 2, "cancel": 3}
    if value not in actions:
        raise ValueError("action must be begin, update, commit or cancel")
    return actions[value]


def _interpolation(value):
    """Map supported interpolation names without silently choosing a fallback."""
    choices = {"nearest": 0, "bilinear": 1}
    if value not in choices:
        raise ValueError("interpolation must be nearest or bilinear")
    return choices[value]


class RasterSelectionSnapshot:
    """Rasterize an existing rectangle, mask, or inactive selection to finite bounds."""
    def execute(self, bounds, *, rectangle=None, mask=None, feather=0, inverted=False):
        request, keep = _request(1), []
        request.bounds = _raster_rect(bounds)
        request.feather, request.flag = feather, bool(inverted)
        if rectangle is not None and mask is not None:
            raise ValueError("choose a rectangle or mask")
        if rectangle is not None:
            if len(rectangle) != 4:
                raise ValueError("rectangle requires x, y, width, height")
            request.mode, request.rectangle = 1, (ctypes.c_double * 4)(*rectangle)
        elif mask is not None:
            request.mode, request.mask = 2, _mask_view(mask, keep)
        return _run_raster(request)[3]


class SelectionRefinementSession:
    """Apply one transition to an externally owned refinement state."""
    def execute(self, state, action, candidate=None):
        if not isinstance(state, SelectionRefinementState):
            raise TypeError("expected SelectionRefinementState")
        request, keep = _request(2), []
        request.action, request.flag = _session_action(action), state.active
        if state.active:
            request.mask, request.original_mask = _mask_view(state.current, keep), _mask_view(state.original, keep)
        if candidate is not None:
            request.candidate_mask = _mask_view(candidate, keep)
        result = _run_raster(request)
        return SelectionRefinementState(result[6], result[4], result[3])


class SelectionMorphology:
    """Grow, shrink, or extract the inner border using square neighborhoods."""
    def execute(self, selection, operation, radius):
        choices = {"grow": 0, "shrink": 1, "border": 2}
        if operation not in choices:
            raise ValueError("operation must be grow, shrink or border")
        request, keep = _request(3), []
        request.mask, request.mode, request.radius = _mask_view(selection, keep), choices[operation], _uint(radius)
        return _run_raster(request)[3]


@dataclass(frozen=True)
class SelectionNeighborhoodBudget:
    """Caller-supplied pixel, operation and temporary-buffer limits."""
    maximum_pixels: int
    maximum_operations: int
    maximum_scratch_bytes: int


def _selection_neighborhood(operation, selection, parameter, budget):
    """Borrow a mask for one bounded call and return an independently owned value."""
    if not isinstance(budget, SelectionNeighborhoodBudget):
        raise TypeError("expected SelectionNeighborhoodBudget")
    keep = []
    view = _mask_view(selection, keep)
    limits = tuple(_uint(value, 2**64 - 1) for value in
                   (budget.maximum_pixels, budget.maximum_operations, budget.maximum_scratch_bytes))
    # A per-call function wrapper avoids mutating a shared ctypes function's
    # argument metadata while independent threads are making native calls.
    prototype = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_int, ctypes.POINTER(_RasterMask), _u32,
                                 ctypes.c_uint64, ctypes.c_uint64, ctypes.c_uint64,
                                 ctypes.POINTER(_RasterResult), _error, _size)
    function = prototype(("iip_selection_neighborhood_execute", _lib))
    result = _RasterResult()
    try:
        _call(function, operation, ctypes.byref(view), _uint(parameter), *limits, ctypes.byref(result))
        return RasterSelection(_rect_tuple(result.bounds), tuple(result.mask[:result.count]))
    finally:
        _raster_free(ctypes.byref(result))


class SelectionCenteredBorder:
    """Select a centered band around an existing finite selection boundary."""
    def execute(self, selection, width, budget):
        return _selection_neighborhood(1, selection, width, budget)


class SelectionMedianSmoother:
    """Smooth selection coverage using the bounded square-neighborhood median."""
    def execute(self, selection, radius, budget):
        return _selection_neighborhood(2, selection, radius, budget)


class ContiguousSelectionGrower:
    """Select the seed-relative RGBA color region with four- or eight-way connectivity."""
    def execute(self, image, seed, tolerance, connectivity=4):
        request, keep = _request(4), []
        request.image, request.tolerance, request.mode = _image_view(image, keep), _uint(tolerance, 255), connectivity
        request.x, request.y = _point(seed)
        return _run_raster(request)[3]


class SimilarColorSelector:
    """Select matching RGBA pixels anywhere in the image."""
    def execute(self, image, color, tolerance):
        request, keep = _request(5), []
        request.image, request.color, request.tolerance = _image_view(image, keep), _argb(color), _uint(tolerance, 255)
        return _run_raster(request)[3]


class SelectionColorExpansion:
    """Expand existing colors while preserving the caller-owned source mask.

    Grow uses fixed reference colors and the requested connectivity; similar
    searches the entire image. Explicit limits bound unique colors and search
    probes. Errors leave both immutable inputs unchanged.
    """
    def execute(self, image, selection, operation, tolerance=0.0, connectivity=4, metric="straight",
                maximum_unique_colors=1000000, maximum_color_comparisons=200000000):
        if (operation not in ("contiguous", "similar") or connectivity not in (4, 8) or
                metric not in ("straight", "premultiplied") or isinstance(tolerance, bool) or
                not isinstance(tolerance, (int, float)) or not math.isfinite(tolerance) or not 0 <= tolerance <= 1):
            raise ValueError("invalid color expansion operation, connectivity, metric, or tolerance")
        request, keep = _request(17), []
        request.image, request.mask = _image_view(image, keep), _mask_view(selection, keep)
        request.mode = 0 if operation == "similar" else connectivity
        request.amount, request.flag = float(tolerance), int(metric == "premultiplied")
        request.radius = _uint(maximum_unique_colors)
        request.color = _uint(maximum_color_comparisons)
        return _run_raster(request)[3]


class SelectionTransformSession:
    """Transform a retained original selection into a new preview mask."""
    def execute(self, selection, mapping, bounds, interpolation="nearest"):
        request, keep = _request(6), []
        request.mask, request.mapping = _mask_view(selection, keep), _mapping_view(mapping, keep)
        request.bounds, request.mode = _raster_rect(bounds), _interpolation(interpolation)
        return _run_raster(request)[3]


class SelectionCutPatch:
    """Prepare selected clipboard pixels and the corresponding clear patch."""
    def execute(self, image, selection):
        request, keep = _request(7), []
        request.image, request.mask = _image_view(image, keep), _mask_view(selection, keep)
        result = _run_raster(request)
        return SelectionCutResult(_patch(result), result[2])


class SelectionClearPatch:
    """Prepare a non-destructive alpha removal patch."""
    def execute(self, image, selection):
        request, keep = _request(8), []
        request.image, request.mask = _image_view(image, keep), _mask_view(selection, keep)
        return _patch(_run_raster(request))


class PastePlacementPlan:
    """Prepare clipped SourceOver paste at the requested destination origin."""
    def execute(self, target, clipboard, placement, opacity=1):
        request, keep = _request(9), []
        request.image, request.other = _image_view(target, keep), _image_view(clipboard, keep)
        request.x, request.y = _point(placement)
        request.amount = opacity
        return _patch(_run_raster(request))


class MaskedFillEvaluator:
    """Prepare a soft-selection SourceOver fill."""
    def execute(self, target, selection, color, opacity=1):
        request, keep = _request(10), []
        request.image, request.mask = _image_view(target, keep), _mask_view(selection, keep)
        request.color, request.amount = _argb(color), opacity
        return _patch(_run_raster(request))


class SelectionBoundaryStroker:
    """Prepare a stroke along the inside boundary of a selection."""
    def execute(self, target, selection, radius, color, opacity=1):
        request, keep = _request(11), []
        request.image, request.mask = _image_view(target, keep), _mask_view(selection, keep)
        request.radius, request.color, request.amount = _uint(radius), _argb(color), opacity
        return _patch(_run_raster(request))


class RasterEditFade:
    """Interpolate an edit in premultiplied-alpha space without applying it."""
    def execute(self, patch, amount):
        if not isinstance(patch, RasterEditPatch):
            raise TypeError("expected RasterEditPatch")
        request, keep = _request(12), []
        request.image, request.other = _image_view(patch.before, keep), _image_view(patch.after, keep)
        request.amount = amount
        return _patch(_run_raster(request))


class FreeTransformSession:
    """Validate and transition an externally owned transform session."""
    def execute(self, state, action, candidate=None):
        if not isinstance(state, FreeTransformState):
            raise TypeError("expected FreeTransformState")
        request, keep = _request(13), []
        request.action, request.flag = _session_action(action), state.active
        if state.active:
            request.original_mapping = _mapping_view(state.original, keep)
            request.mapping = _mapping_view(state.current, keep)
        if candidate is not None:
            request.candidate_mapping = _mapping_view(candidate, keep)
        result = _run_raster(request)
        if action == "begin":
            return FreeTransformState(result[6], candidate, candidate)
        if action == "update":
            return FreeTransformState(result[6], state.original, candidate)
        return FreeTransformState(result[6], state.original, state.original if action == "cancel" else state.current)


class RasterTransformPreview:
    """Resample an image through a matrix, perspective transform or mesh."""
    def execute(self, image, mapping, bounds, interpolation="nearest"):
        request, keep = _request(14), []
        request.image, request.mapping = _image_view(image, keep), _mapping_view(mapping, keep)
        request.bounds, request.mode = _raster_rect(bounds), _interpolation(interpolation)
        return _run_raster(request)[0]


class RasterTransformCommit:
    """Prepare a composite patch from a preview and optional source selection."""
    def execute(self, target, preview, erase_selection=None, opacity=1):
        request, keep = _request(15), []
        request.image, request.other = _image_view(target, keep), _image_view(preview, keep)
        if erase_selection is not None:
            request.flag, request.mask = 1, _mask_view(erase_selection, keep)
        request.amount = opacity
        return _patch(_run_raster(request))


class BrushPresetCapture:
    """Copy native preset bytes, optionally deriving a tip from canvas pixels."""
    def execute(self, preset, image=None, mode="alpha"):
        choices = {"alpha": 0, "inverted_luminance": 1}
        if mode not in choices:
            raise ValueError("mode must be alpha or inverted_luminance")
        payload = _as_bytes(preset, 40 * 1024 * 1024)
        request, keep = _request(16), []
        request.preset, request.preset_size, request.mode = payload, len(payload), choices[mode]
        if image is not None:
            request.flag, request.image = 1, _image_view(image, keep)
        return _run_raster(request)[5]
