#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
int main()
{
    const std::filesystem::path root{IIPAINTENGINE_SOURCE_DIR};
    const auto read=[](const auto &path) { std::ifstream f(path); return std::string{std::istreambuf_iterator<char>{f},{}}; };
    const auto cmake=read(root/"CMakeLists.txt");
    const auto config=read(root/"cmake/iiPaintEngineConfig.cmake.in");
    if(cmake.find("LANGUAGES CXX")==std::string::npos || cmake.find("PUBLIC cxx_std_23")==std::string::npos) return 1;
    if(config.find("iiFileProvider")!=std::string::npos
        || config.find("iiSDKCore")!=std::string::npos
        || config.find("find_dependency(Qt")!=std::string::npos) return 2;
    if(!std::filesystem::exists(root/"third_party/stb/LICENSE")) return 3;
    const auto license=read(root/"LICENSE");
    if(license.find("Apache License")==std::string::npos ||
       license.find("Version 2.0")==std::string::npos) return 4;
    if(read(root/"docs/BrushTools-LICENSE.txt").find("MIT License")==std::string::npos ||
       cmake.find("install(FILES docs/BrushTools-LICENSE.txt")==std::string::npos) return 5;
    return 0;
}
