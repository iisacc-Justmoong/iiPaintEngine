#include <Python/PaintEngineC.h>
#include <Python/RasterOperationsC.h>
#include <array>
#include <cstdint>
#include <iostream>

int main()
{
    std::array<std::uint32_t,2> pixels{0xff000000,0xff000000};
    std::array<std::uint8_t,2> alpha{0,128};
    IIPRasterRequest request{};
    request.operation=IIP_RASTER_FILL;
    request.image={{0,0,2,1},pixels.data(),pixels.size()};
    request.mask={{0,0,2,1},alpha.data(),alpha.size()};
    request.color=0xffff0000; request.amount=1;
    IIPRasterResult result{};
    std::array<char,256> message{};
    if (iip_raster_execute(&request,&result,message.data(),message.size()) != IIP_OK
            || !result.before || !result.pixels || result.count != 2
            || result.before[1] != 0xff000000 || result.pixels[1] != 0xff800000
            || pixels[1] != 0xff000000) {
        std::cerr << "C raster fill contract: " << message.data() << '\n';
        iip_raster_result_free(&result); return 1;
    }
    iip_raster_result_free(&result);
    iip_raster_result_free(&result);
    request.image.count=1;
    if (iip_raster_execute(&request,&result,message.data(),message.size()) != IIP_INVALID_ARGUMENT
            || result.pixels || result.before || result.count) {
        std::cerr << "C raster input validation or failure cleanup failed\n";
        iip_raster_result_free(&result); return 1;
    }
    std::array<std::uint8_t,2> seeds{128,0};
    request={}; request.operation=IIP_RASTER_SELECTION_COLOR_EXPANSION;
    request.image={{0,0,2,1},pixels.data(),pixels.size()};
    request.mask={{0,0,2,1},seeds.data(),seeds.size()};
    request.mode=0; request.radius=10; request.color=10;
    if (iip_raster_execute(&request,&result,message.data(),message.size()) != IIP_OK ||
        !result.mask || result.count!=2 || result.mask[0]!=128 || result.mask[1]!=255 || seeds[0]!=128) {
        std::cerr << "C selection color expansion contract: " << message.data() << '\n';
        iip_raster_result_free(&result); return 1;
    }
    iip_raster_result_free(&result);
    return 0;
}
