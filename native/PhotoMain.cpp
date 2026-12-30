#include <cpl_conv.h>
#include <gdal.h>
#include <ogr_srs_api.h>
#include <filesystem>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

std::string previewPhoto(const std::vector<std::string> &args);
std::string matchPhotos(const std::string &a, const std::string &b);
std::string stereoPhotos(const std::vector<std::string> &args);
void warpPhoto(const std::string &a, const std::string &b, const std::string &output, const std::string &matrix);

// Each request has its own GDAL cache and error state. stdout is reserved for JSON.
int wmain(int argc, wchar_t **argv)
{
    namespace fs = std::filesystem;
    try {
        const auto dir = fs::absolute(argv[0]).parent_path();
        if (fs::exists(dir / "proj.db")) {
            const auto path = dir.u8string();
            const char *paths[] = {path.c_str(), nullptr};
            OSRSetPROJSearchPaths(paths);
        }
        if (fs::exists(dir / "gdal-data"))
            CPLSetConfigOption("GDAL_DATA", (dir / "gdal-data").u8string().c_str());
        CPLSetConfigOption("GDAL_TIFF_INTERNAL_MASK", "YES");
        GDALSetCacheMax64(64 * 1024 * 1024);
        GDALAllRegister();
        std::vector<std::string> args;
        for (int i = 1; i < argc; ++i) args.push_back(fs::path(argv[i]).u8string());
        if (args.size() == 3 && args[0] == "match")
            std::cout << matchPhotos(args[1], args[2]);
        else if (args.size() == 5 && args[0] == "stereo")
            std::cout << stereoPhotos(args);
        else if (args.size() == 5 && args[0] == "warp")
            warpPhoto(args[1], args[2], args[3], args[4]);
        else if ((args.size() == 3 && args[0] == "info") || (args.size() == 9 && args[0] == "tile"))
            std::cout << previewPhoto(args);
        else
            throw std::invalid_argument("Expected info, tile, match, stereo or warp with image paths");
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
    return 0;
}
