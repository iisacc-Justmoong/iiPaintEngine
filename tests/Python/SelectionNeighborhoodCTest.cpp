#include "Python/PaintEngineC.h"
#include "Python/RasterOperationsC.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <iostream>

int main()
{
    const std::array<std::uint8_t, 9> pixels{255,255,255,255,255,255,255,255,255};
    const IIPRasterMask input{{0,0,3,3}, pixels.data(), pixels.size()};
    IIPRasterResult result{};
    char error[256]{};
    const auto status = iip_selection_neighborhood_execute(1, &input, 2, 10000, 1000000,
                                                           1000000, &result, error, sizeof(error));
    const std::array<std::uint8_t, 9> expected{255,255,255,255,0,255,255,255,255};
    if (status != IIP_OK || result.count != expected.size() || !result.mask ||
        !std::equal(expected.begin(), expected.end(), result.mask)) {
        std::cerr << "C neighborhood border failed: " << error << '\n';
        iip_raster_result_free(&result);
        return 1;
    }
    iip_raster_result_free(&result);
    iip_raster_result_free(&result);
    const auto exhausted = iip_selection_neighborhood_execute(2, &input, 1, 1, 1, 1,
                                                              &result, error, sizeof(error));
    if (exhausted != IIP_BUDGET_EXCEEDED || result.mask || result.count != 0 || pixels[4] != 255) {
        std::cerr << "C neighborhood budget failure changed data or output\n";
        iip_raster_result_free(&result);
        return 1;
    }
    const auto invalid = iip_selection_neighborhood_execute(1, &input, 0, 10000, 1000000, 1000000,
                                                            &result, error, sizeof(error));
    if (invalid != IIP_INVALID_ARGUMENT || result.mask || result.count != 0) {
        std::cerr << "C neighborhood invalid width did not fail cleanly\n";
        iip_raster_result_free(&result);
        return 1;
    }
    std::cout << "SELECTION_NEIGHBORHOOD_C_OK\n";
    return 0;
}
