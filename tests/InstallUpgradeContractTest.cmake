cmake_minimum_required(VERSION 3.31)
if(NOT DEFINED IIPAINTENGINE_BINARY_DIR)
    message(FATAL_ERROR "IIPAINTENGINE_BINARY_DIR is required")
endif()
if(NOT DEFINED IIPAINTENGINE_PACKAGE_VERSION)
    message(FATAL_ERROR "IIPAINTENGINE_PACKAGE_VERSION is required")
endif()
# Keep the isolated installation and consumer build inside this build tree.
if(NOT IS_DIRECTORY "${IIPAINTENGINE_BINARY_DIR}" OR IS_SYMLINK "${IIPAINTENGINE_BINARY_DIR}")
    message(FATAL_ERROR "The test build directory is unavailable or redirected")
endif()
file(REAL_PATH "${IIPAINTENGINE_BINARY_DIR}" binary_root)
string(RANDOM LENGTH 16 ALPHABET 0123456789abcdef test_suffix)
set(test_root "${binary_root}/install-upgrade-${IIPAINTENGINE_PACKAGE_VERSION}-${test_suffix}")
set(test_prefix "${test_root}/prefix")
if(EXISTS "${test_root}" OR IS_SYMLINK "${test_root}")
    message(FATAL_ERROR "Upgrade test staging directory already exists: ${test_root}")
endif()
file(MAKE_DIRECTORY "${test_prefix}/include/iiPaintEngine/QtAdapter")
file(WRITE "${test_prefix}/include/iiPaintEngine/QtAdapter/BitmapFileItem.h" "retired header\n")
file(WRITE "${test_prefix}/include/iiPaintEngine/obsolete.h" "retired header\n")
if(IIPAINTENGINE_PYTHON_EXECUTABLE)
    # Exercise the module's installer against this isolated prefix.
    set(install_command "${IIPAINTENGINE_PYTHON_EXECUTABLE}" -B "${CMAKE_CURRENT_LIST_DIR}/../install.py"
        --prefix "${test_prefix}")
else()
    set(install_command "${CMAKE_COMMAND}" --install "${IIPAINTENGINE_BINARY_DIR}" --prefix "${test_prefix}")
endif()
if(IIPAINTENGINE_INSTALL_CONFIG)
    list(APPEND install_command --config "${IIPAINTENGINE_INSTALL_CONFIG}")
endif()
execute_process(COMMAND ${install_command} RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "Upgrade install failed (${result}):\n${output}\n${error}")
endif()
if(CMAKE_HOST_APPLE AND EXISTS "${test_prefix}/lib/libiiPaintEngine.dylib")
    execute_process(COMMAND /usr/bin/otool -D "${test_prefix}/lib/libiiPaintEngine.dylib"
        RESULT_VARIABLE id_result OUTPUT_VARIABLE install_id ERROR_VARIABLE id_error)
    if(NOT id_result EQUAL 0 OR NOT install_id MATCHES "\n@rpath/libiiPaintEngine[.]dylib\n")
        message(FATAL_ERROR "Staged SDK dylib must have a relocatable install ID: ${install_id} ${id_error}")
    endif()
endif()
if(EXISTS "${test_prefix}/include/iiPaintEngine/QtAdapter" OR EXISTS "${test_prefix}/include/iiPaintEngine/obsolete.h")
    message(FATAL_ERROR "Upgrade retained retired public headers")
endif()
if(NOT EXISTS "${test_prefix}/include/iiPaintEngine/Application/BitmapPaintSession.h")
    message(FATAL_ERROR "Upgrade did not install the C++ painting session")
endif()
if(IIPAINTENGINE_PYTHON_EXECUTABLE AND (NOT EXISTS "${test_prefix}/include/iiPaintEngine/Python/PaintEngineC.h"
        OR NOT EXISTS "${test_prefix}/include/iiPaintEngine/Python/RasterOperationsC.h"))
    message(FATAL_ERROR "Upgrade did not install the public C ABI header")
endif()
set(hardening_doc "${test_prefix}/share/iiPaintEngine/docs/PAINT_ENGINE_HARDENING.md")
set(hardening_projection "${test_prefix}/share/iiPaintEngine/docs/PAINT_ENGINE_HARDENING.agent.json")
if(NOT EXISTS "${hardening_doc}" OR NOT EXISTS "${hardening_projection}")
    message(FATAL_ERROR "Upgrade did not install the paired hardening documentation")
endif()
file(SHA256 "${hardening_doc}" hardening_sha256)
file(READ "${hardening_projection}" hardening_json)
string(JSON projection_sha256 GET "${hardening_json}" source sha256)
if(NOT hardening_sha256 STREQUAL projection_sha256)
    message(FATAL_ERROR "Installed hardening documentation and agent projection differ")
endif()
set(agent_source "${CMAKE_CURRENT_LIST_DIR}/../AGENTS.md")
set(legacy_agent_source "${CMAKE_CURRENT_LIST_DIR}/../AGENT.md")
if(NOT EXISTS "${legacy_agent_source}")
    set(legacy_agent_source "${agent_source}")
endif()
foreach(agent_name IN ITEMS AGENTS AGENT)
    if(agent_name STREQUAL "AGENT")
        set(expected_agent "${legacy_agent_source}")
    else()
        set(expected_agent "${agent_source}")
    endif()
    set(installed_agent "${test_prefix}/share/iiPaintEngine/${agent_name}.md")
    if(NOT EXISTS "${installed_agent}")
        message(FATAL_ERROR "Upgrade did not install ${agent_name}.md")
    endif()
    file(SHA256 "${expected_agent}" expected_agent_sha256)
    file(SHA256 "${installed_agent}" installed_agent_sha256)
    if(NOT expected_agent_sha256 STREQUAL installed_agent_sha256)
        message(FATAL_ERROR "Installed ${agent_name}.md differs from its source")
    endif()
endforeach()
foreach(relative_path IN ITEMS
        include/iiPaintEngine/Core/RasterData.h
        include/iiPaintEngine/Selection/SelectionOperations.h
        include/iiPaintEngine/Tool/RasterEditOperations.h
        include/iiPaintEngine/Transform/RasterTransformOperations.h
        include/iiPaintEngine/Brush/BrushPresetCapture.h
        share/iiPaintEngine/docs/RASTER_OPERATIONS.md
        share/iiPaintEngine/docs/RASTER_OPERATIONS.agent.json
        include/iiPaintEngine/History/RasterEditHistory.h
        share/iiPaintEngine/RASTER_HISTORY.md
        share/iiPaintEngine/docs/RASTER_HISTORY.md
        share/iiPaintEngine/docs/RASTER_HISTORY.agent.json
        share/iiPaintEngine/docs/agent-index.json
        share/iiPaintEngine/docs/agent-document.schema.json
        share/iiPaintEngine/AGENT.md
        share/iiPaintEngine/WET_BRUSH_SAMPLING.md
        share/iiPaintEngine/SELECTION_RASTER_EDIT.md
        include/iiPaintEngine/Brush/AbrBrushImporter.h
        include/iiPaintEngine/Stroke/BrushSymmetry.h
        share/iiPaintEngine/BRUSH_EXPANSION.md
        share/iiPaintEngine/BRUSH_EXPANSION_VALIDATION.md
        share/iiPaintEngine/brush-expansion-provenance.json)
    if(NOT EXISTS "${test_prefix}/${relative_path}")
        message(FATAL_ERROR "Upgrade did not install brush expansion artifact: ${relative_path}")
    endif()
endforeach()
if(NOT EXISTS "${test_prefix}/include/iiPaintEngine/Application/MaskPaintSession.h"
        OR NOT EXISTS "${test_prefix}/include/iiPaintEngine/Core/PixelMask.h"
        OR NOT EXISTS "${test_prefix}/include/iiPaintEngine/Brush/LocalMaskBrush.h"
        OR NOT EXISTS "${test_prefix}/include/iiPaintEngine/Brush/LocalizedBrushMath.h"
        OR NOT EXISTS "${test_prefix}/share/iiPaintEngine/LOCAL_MASK_BRUSH.md"
        OR NOT EXISTS "${test_prefix}/share/iiPaintEngine/LOCALIZED_BRUSH_MATH.md"
        OR NOT EXISTS "${test_prefix}/share/iiPaintEngine/localized-brush-math-provenance.json"
        OR NOT EXISTS "${test_prefix}/share/iiPaintEngine/localized-brush-vectors.json")
    message(FATAL_ERROR "Upgrade did not install the local mask brush API and documentation")
endif()
set(consumer_source_dir "${test_root}/consumer")
set(consumer_build_dir "${consumer_source_dir}/build")
file(MAKE_DIRECTORY "${consumer_source_dir}")
set(iip_find_components "")
if(IIPAINTENGINE_PYTHON_EXECUTABLE)
    set(iip_find_components "COMPONENTS C")
    file(WRITE "${consumer_source_dir}/capi.c" [=[
#include <Python/PaintEngineC.h>
#include <Python/RasterOperationsC.h>
int main(void) {
    uint32_t pixel = 0xff000000U;
    uint8_t alpha = 255;
    IIPRasterRequest request = {0};
    IIPRasterResult result = {0};
    IIPRasterPixels image = {{0,0,1,1}, &pixel, 1};
    IIPRasterMask mask = {{0,0,1,1}, &alpha, 1};
    request.operation = IIP_RASTER_FILL;
    request.image = image;
    request.mask = mask;
    request.color = 0xffff0000U;
    request.amount = 1;
    int status = iip_raster_execute(&request, &result, 0, 0);
    int valid = status == IIP_OK && result.pixels && result.pixels[0] == 0xffff0000U;
    iip_raster_result_free(&result);
    return iip_abi_version() == 1 && valid ? 0 : 1;
}
]=])
endif()
file(WRITE "${consumer_source_dir}/CMakeLists.txt" [=[
cmake_minimum_required(VERSION 3.31)
project(iiPaintEngineInstalledConsumer LANGUAGES CXX)
set(CMAKE_DISABLE_FIND_PACKAGE_Qt5 ON)
set(CMAKE_DISABLE_FIND_PACKAGE_Qt6 ON)
find_package(iiPaintEngine @IIPAINTENGINE_PACKAGE_VERSION@ EXACT CONFIG REQUIRED @iip_find_components@)
add_executable(iiPaintEngineInstalledConsumer main.cpp)
target_link_libraries(iiPaintEngineInstalledConsumer PRIVATE iiPaintEngine::iiPaintEngine)
set_target_properties(iiPaintEngineInstalledConsumer PROPERTIES CXX_EXTENSIONS OFF)
add_executable(iiPaintEngineInstalledSelection selection.cpp)
target_link_libraries(iiPaintEngineInstalledSelection PRIVATE iiPaintEngine::iiPaintEngine)
set_target_properties(iiPaintEngineInstalledSelection PROPERTIES CXX_EXTENSIONS OFF)
add_executable(iiPaintEngineInstalledWet wet.cpp)
target_link_libraries(iiPaintEngineInstalledWet PRIVATE iiPaintEngine::iiPaintEngine)
set_target_properties(iiPaintEngineInstalledWet PROPERTIES CXX_EXTENSIONS OFF)
add_executable(iiPaintEngineInstalledHistory history.cpp)
target_link_libraries(iiPaintEngineInstalledHistory PRIVATE iiPaintEngine::iiPaintEngine)
set_target_properties(iiPaintEngineInstalledHistory PROPERTIES CXX_EXTENSIONS OFF)
add_executable(iiPaintEngineInstalledHistoryLarge history-large.cpp)
target_link_libraries(iiPaintEngineInstalledHistoryLarge PRIVATE iiPaintEngine::iiPaintEngine)
set_target_properties(iiPaintEngineInstalledHistoryLarge PROPERTIES CXX_EXTENSIONS OFF)
if(WIN32)
    foreach(consumer IN ITEMS iiPaintEngineInstalledConsumer iiPaintEngineInstalledSelection iiPaintEngineInstalledWet iiPaintEngineInstalledHistory iiPaintEngineInstalledHistoryLarge)
    add_custom_command(TARGET ${consumer} POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "$<TARGET_FILE:iiPaintEngine::iiPaintEngine>"
            "$<TARGET_FILE_DIR:${consumer}>")
    endforeach()
endif()
if(TARGET iiPaintEngine::C)
    enable_language(C)
    add_executable(iiPaintEngineInstalledCApi capi.c)
    target_link_libraries(iiPaintEngineInstalledCApi PRIVATE iiPaintEngine::C)
    if(WIN32)
        add_custom_command(TARGET iiPaintEngineInstalledCApi POST_BUILD
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:iiPaintEngine::C>"
                "$<TARGET_FILE_DIR:iiPaintEngineInstalledCApi>"
            COMMAND "${CMAKE_COMMAND}" -E copy_if_different "$<TARGET_FILE:iiPaintEngine::iiPaintEngine>"
                "$<TARGET_FILE_DIR:iiPaintEngineInstalledCApi>")
    endif()
    add_custom_target(runInstalledCApi ALL
        COMMAND "${CMAKE_COMMAND}" -E env
            "DYLD_LIBRARY_PATH=$<TARGET_FILE_DIR:iiPaintEngine::C>"
            "LD_LIBRARY_PATH=$<TARGET_FILE_DIR:iiPaintEngine::C>"
            "$<TARGET_FILE:iiPaintEngineInstalledCApi>"
        DEPENDS iiPaintEngineInstalledCApi VERBATIM)
endif()
add_custom_target(runInstalledHistory ALL
    COMMAND "${CMAKE_COMMAND}" -E env
        "DYLD_LIBRARY_PATH=$<TARGET_FILE_DIR:iiPaintEngine::iiPaintEngine>"
        "LD_LIBRARY_PATH=$<TARGET_FILE_DIR:iiPaintEngine::iiPaintEngine>"
        "$<TARGET_FILE:iiPaintEngineInstalledHistory>"
    DEPENDS iiPaintEngineInstalledHistory VERBATIM)
add_custom_target(runInstalledHistoryLarge ALL
    COMMAND "${CMAKE_COMMAND}" -E env
        "DYLD_LIBRARY_PATH=$<TARGET_FILE_DIR:iiPaintEngine::iiPaintEngine>"
        "LD_LIBRARY_PATH=$<TARGET_FILE_DIR:iiPaintEngine::iiPaintEngine>"
        "$<TARGET_FILE:iiPaintEngineInstalledHistoryLarge>"
    DEPENDS iiPaintEngineInstalledHistoryLarge VERBATIM)
add_custom_target(runInstalledWet ALL
    COMMAND "${CMAKE_COMMAND}" -E env
        "DYLD_LIBRARY_PATH=$<TARGET_FILE_DIR:iiPaintEngine::iiPaintEngine>"
        "LD_LIBRARY_PATH=$<TARGET_FILE_DIR:iiPaintEngine::iiPaintEngine>"
        "$<TARGET_FILE:iiPaintEngineInstalledWet>"
    DEPENDS iiPaintEngineInstalledWet VERBATIM)
add_custom_target(runInstalledSelection ALL
    COMMAND "${CMAKE_COMMAND}" -E env
        "DYLD_LIBRARY_PATH=$<TARGET_FILE_DIR:iiPaintEngine::iiPaintEngine>"
        "LD_LIBRARY_PATH=$<TARGET_FILE_DIR:iiPaintEngine::iiPaintEngine>"
        "$<TARGET_FILE:iiPaintEngineInstalledSelection>"
    DEPENDS iiPaintEngineInstalledSelection VERBATIM)
add_custom_target(runInstalledConsumer ALL
    COMMAND "${CMAKE_COMMAND}" -E env
        "DYLD_LIBRARY_PATH=$<TARGET_FILE_DIR:iiPaintEngine::iiPaintEngine>"
        "LD_LIBRARY_PATH=$<TARGET_FILE_DIR:iiPaintEngine::iiPaintEngine>"
        "$<TARGET_FILE:iiPaintEngineInstalledConsumer>" "${CMAKE_CURRENT_BINARY_DIR}/paint.png"
    DEPENDS iiPaintEngineInstalledConsumer VERBATIM)
]=])
file(READ "${consumer_source_dir}/CMakeLists.txt" consumer_cmake_template)
string(CONFIGURE "${consumer_cmake_template}" consumer_cmake @ONLY)
file(WRITE "${consumer_source_dir}/CMakeLists.txt" "${consumer_cmake}")
configure_file("${CMAKE_CURRENT_LIST_DIR}/SelectionRasterEditContractTest.cpp"
    "${consumer_source_dir}/selection.cpp" COPYONLY)
configure_file("${CMAKE_CURRENT_LIST_DIR}/WetBrushSimulationContractTest.cpp"
    "${consumer_source_dir}/wet.cpp" COPYONLY)
configure_file("${CMAKE_CURRENT_LIST_DIR}/RasterDabTestUtils.h"
    "${consumer_source_dir}/RasterDabTestUtils.h" COPYONLY)
configure_file("${CMAKE_CURRENT_LIST_DIR}/RasterEditHistoryContractTest.cpp"
    "${consumer_source_dir}/history.cpp" COPYONLY)
configure_file("${CMAKE_CURRENT_LIST_DIR}/RasterEditHistoryLargeDocumentTest.cpp"
    "${consumer_source_dir}/history-large.cpp" COPYONLY)
configure_file("${CMAKE_CURRENT_LIST_DIR}/RasterHistoryTestUtils.h"
    "${consumer_source_dir}/RasterHistoryTestUtils.h" COPYONLY)
file(WRITE "${consumer_source_dir}/main.cpp" [=[
#include <iiPaintEngine>
#include <iostream>
#include <map>
#include <memory>
static_assert(__cplusplus > 202002L);
struct MemoryIO final : BitmapFileIO {
    std::map<std::filesystem::path,Bytes> files;
    std::expected<Bytes,std::string> read(const std::filesystem::path &path,std::size_t limit) override {
        auto found=files.find(path);
        if (found==files.end() || found->second.size()>limit) return std::unexpected("Not found or too large");
        return found->second;
    }
    std::expected<void,std::string> write(const std::filesystem::path &path,std::span<const unsigned char> bytes) override {
        files[path]=Bytes(bytes.begin(),bytes.end()); return {};
    }
};
int main(int argc, char **argv)
{
    if(argc != 2) return 1;
    auto io=std::make_shared<MemoryIO>();
    BitmapPaintSession session(io);
    if(!session.createFile(argv[1],32,32)) return 2;
    auto preset = builtInBrushPresets().front();
    preset.size = 8;
    preset.dynamics.sizeVariation.enabled = true;
    preset.dynamics.sizeVariation.control = BrushDynamicsControl::PenPressure;
    preset.stroke.symmetry.mode = BrushSymmetryMode::Vertical;
    preset.stroke.symmetry.center = {16,16};
    preset.stroke.smoothingEnabled = true;
    preset.stroke.smoothingMode = BrushSmoothingMode::PulledString;
    preset.stroke.smoothingCatchUpOnEnd = true;
    if(importAbrBrushes({})) return 13;
    if(!session.setBrushPresetData(serializeBrushPreset(preset))) return 3;
    PointerEvent point;
    point.phase = PointerEventPhase::Press;
    point.button = PointerButton::Primary;
    point.primaryButtonDown = true;
    point.documentPosition = {16,16};
    point.pressure = 0.8;
    if(!session.processPointerEvent(point).accepted) return 4;
    point.phase = PointerEventPhase::Release;
    point.primaryButtonDown = false;
    if(!session.processPointerEvent(point).committed || !session.save()) return 5;
    BitmapFile reopened(io);
    if(!reopened.open(argv[1]) || reopened.pixels().pixels != session.file().pixels().pixels) return 6;
    if(!session.undo() || !session.redo()) return 7;
    MaskPaintSession mask;
    if(!mask.createMask(8,8)) return 8;
    LocalMaskBrushOptions options; options.sizePixels=4; options.feather=0; options.density=.6;
    if(!mask.setBrushOptions(options)) return 9;
    point.phase=PointerEventPhase::Press; point.primaryButtonDown=true; point.button=PointerButton::Primary;
    point.documentPosition={4,4};
    if(!mask.processPointerEvent(point).accepted || mask.mask().coverage[36]!=0) return 10;
    point.phase=PointerEventPhase::Release; point.primaryButtonDown=false;
    if(!mask.processPointerEvent(point).committed || mask.mask().coverage[36]<.59F || mask.mask().coverage[36]>.61F) return 11;
    if(!mask.undo() || mask.mask().coverage[36]!=0 || !mask.redo()) return 12;
    RasterImageData raster{{{0,0},1,1},{0xff000000U}};
    RasterSelectionData selected{{{0,0},1,1},{255}};
    auto fill = MaskedFillEvaluator{}.execute(raster, selected, 0xffff0000U);
    if(!fill || fill->after.argb[0]!=0xffff0000U || raster.argb[0]!=0xff000000U) return 14;
    std::cout << "Installed C++23 bitmap consumer passed\n";
}
]=])
set(configure_command "${CMAKE_COMMAND}" -S "${consumer_source_dir}" -B "${consumer_build_dir}"
    "-DiiPaintEngine_DIR=${test_prefix}/lib/cmake/iiPaintEngine" -DCMAKE_BUILD_TYPE=Release)
list(APPEND configure_command "-DCMAKE_DISABLE_FIND_PACKAGE_iiFileProviderNative=ON")
if(IIPAINTENGINE_GENERATOR)
    list(APPEND configure_command -G "${IIPAINTENGINE_GENERATOR}")
endif()
if(IIPAINTENGINE_CXX_COMPILER)
    list(APPEND configure_command "-DCMAKE_CXX_COMPILER=${IIPAINTENGINE_CXX_COMPILER}")
endif()
execute_process(COMMAND ${configure_command} RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "Installed consumer configure failed (${result}):\n${output}\n${error}")
endif()
set(build_command "${CMAKE_COMMAND}" --build "${consumer_build_dir}")
if(IIPAINTENGINE_INSTALL_CONFIG)
    list(APPEND build_command --config "${IIPAINTENGINE_INSTALL_CONFIG}")
endif()
execute_process(COMMAND ${build_command} RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE error)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "Installed consumer build or load failed (${result}):\n${output}\n${error}")
endif()
if(NOT output MATCHES "Installed C[+][+]23 bitmap consumer passed")
    message(FATAL_ERROR "Installed consumer did not execute successfully:\n${output}")
endif()
if(NOT output MATCHES "RASTER_HISTORY_OK" OR NOT output MATCHES "RASTER_HISTORY_8K_OK")
    message(FATAL_ERROR "Installed raster history consumers did not execute successfully:\n${output}")
endif()
if(IIPAINTENGINE_PYTHON_EXECUTABLE)
    # Resolve the adapter from the staged installation, not from the source or current SDK.
    execute_process(COMMAND "${CMAKE_COMMAND}" -E env
        "PYTHONPATH=${test_prefix}/${IIPAINTENGINE_INSTALL_LIBDIR}/python" "IIPAINTENGINE_LIBRARY="
        "DYLD_LIBRARY_PATH=${test_prefix}/${IIPAINTENGINE_INSTALL_LIBDIR}"
        "LD_LIBRARY_PATH=${test_prefix}/${IIPAINTENGINE_INSTALL_LIBDIR}"
        "${IIPAINTENGINE_PYTHON_EXECUTABLE}" -B "${CMAKE_CURRENT_LIST_DIR}/PythonApiTest.py"
        RESULT_VARIABLE python_result OUTPUT_VARIABLE python_output ERROR_VARIABLE python_error)
    if(NOT python_result EQUAL 0)
        message(FATAL_ERROR "Installed Python bitmap API failed (${python_result}):\n${python_output}\n${python_error}")
    endif()
    message(STATUS "Installed Python bitmap API: ${python_output}${python_error}")
endif()
# CTest retains the output; remove only the staging tree created by this run.
message(STATUS "${output}")
if(IS_SYMLINK "${test_root}")
    message(FATAL_ERROR "The upgrade test directory was redirected")
endif()
file(REAL_PATH "${test_root}" resolved_root)
cmake_path(IS_PREFIX binary_root "${resolved_root}" NORMALIZE inside_build)
if(NOT inside_build OR resolved_root STREQUAL binary_root OR NOT resolved_root STREQUAL test_root)
    message(FATAL_ERROR "The upgrade test directory escaped the build tree")
endif()
file(REMOVE_RECURSE "${resolved_root}")
