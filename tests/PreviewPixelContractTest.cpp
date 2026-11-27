#include "Layer/RasterLayer.h"
#include <iostream>

int main()
{
    auto committed=makeRasterLayer(4,4,0x804488CCU);
    committed.pixels[0]=0x00112233U;
    auto pending=makeStrokeCompositeBuffer(4,4);
    const std::vector<RasterSample> samples{{{1,1},0x8066AA44U,0xBBU},{{1,1},0x4066AA44U,0xBBU},{{2,2},0x80112233U,0xFFU},{{0,0},0x00ABCDEFU,0xFFU}};
    accumulateStrokeSamples(pending,samples);
    for(bool erase:{false,true}) {
        auto preview=committed;
        copyStrokePreviewSamplePixels(preview,committed,pending,samples,erase);
        auto reference=committed;
        if(erase) eraseStrokeBufferFromLayer(reference,pending); else compositeStrokeBufferOntoLayer(reference,pending);
        if(preview.pixels!=reference.pixels) return 1;
        copyStrokePreviewSamplePixels(preview,committed,pending,samples,erase);
        if(preview.pixels!=reference.pixels) return 2;

        auto target=committed;
        if(!writeStrokeSamplePixels(target,committed,pending,samples,erase)) return 3;
        if(target.pixels!=reference.pixels) return 4;
        if(writeStrokeSamplePixels(target,committed,pending,samples,erase)) return 5;

        // Mismatched or malformed storage must never write outside the target.
        auto malformed=committed;
        malformed.pixels.resize(1);
        const auto before=malformed.pixels;
        if(writeStrokeSamplePixels(malformed,committed,pending,samples,erase)
           || malformed.pixels!=before) return 6;
        auto wrongSize=makeRasterLayer(2,2);
        const auto wrongBefore=wrongSize.pixels;
        if(writeStrokeSamplePixels(wrongSize,committed,pending,samples,erase)
           || wrongSize.pixels!=wrongBefore) return 7;
        auto alias=committed;
        if(writeStrokeSamplePixels(alias,alias,pending,samples,erase)
           || alias.pixels!=committed.pixels) return 8;
    }
    return 0;
}
