#include <Python/PaintEngineC.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <limits>
#include <vector>

namespace {
// Report the violated C ABI contract without depending on assertions in Release builds.
bool check(bool value, const char *message)
{
    if (!value) std::cerr << message << '\n';
    return value;
}
}

int main()
{
    std::array<char, 16> error{};
    if (!check(iip_abi_version() == 1, "unexpected ABI version")
            || !check(iip_paint_create(2, 2, 0, nullptr, nullptr, error.data(), error.size())
                              == IIP_INVALID_ARGUMENT && error.back() == '\0', "missing output was not rejected")) return 1;

    IIPPaintSession *session = nullptr;
    std::array<char, 512> diagnostic{};
    if (!check(iip_paint_create(8, 8, 0xFF112233U, nullptr, &session, diagnostic.data(), diagnostic.size()) == IIP_OK
                       && session, "valid session could not be created")) return 2;
    const auto finish = [&] { iip_paint_destroy(session); };
    int32_t width = 0, height = 0;
    if (!check(iip_paint_dimensions(session, &width, &height, nullptr, 0) == IIP_OK && width == 8 && height == 8,
               "wrong image dimensions")) { finish(); return 3; }

    std::array<std::uint32_t, 64> pixels;
    pixels.fill(0xDEADBEEFU);
    if (!check(iip_paint_copy_pixels(session, 1, pixels.data(), pixels.size() - 1, diagnostic.data(), diagnostic.size())
                       == IIP_INVALID_ARGUMENT && pixels.front() == 0xDEADBEEFU,
               "short destination was modified")
            || !check(iip_paint_copy_pixels(session, 1, pixels.data(), pixels.size(), nullptr, 0) == IIP_OK
                              && pixels.front() == 0xFF112233U, "pixel copy differs")) { finish(); return 4; }

    unsigned char *preset = nullptr;
    size_t presetSize = 0;
    if (!check(iip_paint_get_preset(session, &preset, &presetSize, nullptr, 0) == IIP_OK && preset && presetSize,
               "preset export failed")) { finish(); return 5; }
    const std::vector<unsigned char> originalPreset(preset, preset + presetSize);
    iip_buffer_free(preset);
    if (!check(iip_paint_set_brush(session, std::numeric_limits<float>::quiet_NaN(), 1, 1, 1, 0, 0,
                                   diagnostic.data(), diagnostic.size()) == IIP_ENGINE_ERROR,
               "invalid brush was accepted")
            || !check(iip_paint_get_preset(session, &preset, &presetSize, nullptr, 0) == IIP_OK
                              && presetSize == originalPreset.size()
                              && std::memcmp(preset, originalPreset.data(), presetSize) == 0,
                      "failed brush selection changed the preset")) {
        iip_buffer_free(preset); finish(); return 6;
    }
    iip_buffer_free(preset);

    IIPPointerEvent point{4, 4, 0, 1, 0};
    IIPPaintUpdate update{};
    if (!check(iip_paint_set_brush(session, 4, 1, 1, 1, 0xFFFF0000U, 0, nullptr, 0) == IIP_OK,
               "valid brush was rejected")
            || !check(iip_paint_event(session, &point, &update, nullptr, 0) == IIP_OK && update.stroke_active,
                      "press was not accepted")) { finish(); return 7; }
    point.phase = 2;
    point.time = 0.1;
    if (!check(iip_paint_event(session, &point, &update, nullptr, 0) == IIP_OK && update.committed,
               "release did not commit")
            || !check(iip_paint_history(session, 0, nullptr, 0) == IIP_OK
                              && iip_paint_history(session, 1, nullptr, 0) == IIP_OK,
                      "undo/redo failed")) { finish(); return 8; }

    unsigned char *encoded = nullptr;
    size_t encodedSize = 0;
    if (!check(iip_paint_encode(session, "png", 3, &encoded, &encodedSize, diagnostic.data(), diagnostic.size())
                       == IIP_OK && encodedSize > 8 && encoded[0] == 0x89 && encoded[1] == 'P',
               "PNG export failed")) { finish(); return 9; }
    IIPPaintSession *reopened = nullptr;
    const auto opened = iip_paint_open(encoded, encodedSize, nullptr, &reopened, diagnostic.data(), diagnostic.size());
    iip_buffer_free(encoded);
    if (!check(opened == IIP_OK && reopened, "PNG input failed")
            || !check(iip_paint_copy_pixels(session, 0, pixels.data(), pixels.size(), nullptr, 0) == IIP_OK,
                      "committed output failed")) {
        iip_paint_destroy(reopened); finish(); return 10;
    }
    std::array<std::uint32_t, 64> decoded{};
    const bool same = iip_paint_copy_pixels(reopened, 0, decoded.data(), decoded.size(), nullptr, 0) == IIP_OK
                      && decoded == pixels;
    iip_paint_destroy(reopened);
    finish();
    if (!check(same, "PNG round-trip changed ARGB pixels")) return 11;

    // GIF is readable but not writable: the C error still reports the committed live edit.
    const unsigned char gif[]{'G','I','F','8','9','a',1,0,1,0,0x80,0,0,0,0,0,255,255,255,
                              0x2c,0,0,0,0,1,0,1,0,0,2,2,0x44,0x01,0,0x3b};
    IIPPaintSession *readOnly = nullptr;
    if (!check(iip_paint_open(gif, sizeof(gif), nullptr, &readOnly, diagnostic.data(), diagnostic.size()) == IIP_OK,
               "GIF input failed")) return 12;
    IIPPointerEvent dot{0, 0, 0, 1, 0};
    if (!check(iip_paint_set_brush(readOnly, 1, 1, 1, 1, 0xFFFFFFFFU, 0, nullptr, 0) == IIP_OK
                       && iip_paint_event(readOnly, &dot, &update, nullptr, 0) == IIP_OK,
               "GIF stroke start failed")) { iip_paint_destroy(readOnly); return 13; }
    dot.phase = 2;
    dot.time = .1;
    const auto failedSave = iip_paint_event(readOnly, &dot, &update, diagnostic.data(), diagnostic.size());
    std::uint32_t live = 0;
    const bool preserved = failedSave == IIP_IO_FAILURE && update.committed && !update.stroke_active
            && iip_paint_copy_pixels(readOnly, 0, &live, 1, nullptr, 0) == IIP_OK && live != 0xFF000000U
            && iip_paint_history(readOnly, 0, nullptr, 0) == IIP_OK
            && iip_paint_copy_pixels(readOnly, 0, &live, 1, nullptr, 0) == IIP_OK && live == 0xFF000000U;
    iip_paint_destroy(readOnly);
    return check(preserved, "failed auto-save lost the live edit or its undo history") ? 0 : 14;
}
