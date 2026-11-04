#include "sgn/assets.hpp"
#include "sgn/retail_material_filesystem.hpp"
#include "sgn/source_pmd_model.hpp"
#include <cstdlib>
#include <unistd.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

// NEW (porting macOS/Linux): the source names its files as Windows matches them, in any case ("Car1"
// for car1.PMD). On a file system that tells the cases apart (Linux) a missing match reads as an
// empty file, and the source then stops with "version differs from pinned V1.83". A file system
// that does not tell them apart (the Mac's default) passes without reaching the lookup.
namespace
{
using namespace sgn;
using namespace sgn::retail;
int failures = 0;
void require(bool condition, const std::string &what)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}
void write(const std::filesystem::path &path, const std::string &text)
{
    std::filesystem::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}
} // namespace

int main(int argc, char **argv)
{
    try
    {
        const auto root = std::filesystem::temp_directory_path() / ("sgn_case_" + std::to_string(::getpid()));
        std::filesystem::remove_all(root);
        write(root / "meshdata/car1.PMD", "PMD V1.83");
        write(root / "meshdata/TRACK2.pmd", "PMD V1.83!");
        write(root / "graphics24/frontend/Loose.PC", "loose");
        SourcePmdFileSystem models(root);
        require(models.size("Car1") == 9, "a model in another case");
        require(models.size("track2") == 10, "name and extension in another case");
        require(models.size("Car9") == 0, "a missing model stays missing");
        std::vector<std::uint8_t> bytes(9);
        require(models.read("CAR1", bytes).copied_bytes == 9 && bytes[0] == 'P', "its bytes");
        require(read_file(retail_model_path(root, "cAr1")).size() == 9, "the decoded path finds it too");

        // A store needs the retail archives: skipped when they are not installed.
        if (argc > 1)
        {
            AssetStore assets(argv[1]);
            RetailMaterialFileSystem materials(assets, root);
            const MaterialResourcePath loose{MaterialResourceRoot::graphics24, "frontend\\loose.pc"};
            require(materials.source_file_size(loose) == 5, "a loose material in another case");
            std::vector<std::uint8_t> text(5);
            require(materials.read_source_file(loose, text).copied_bytes == 5 && text[0] == 'l', "its bytes");
        }
        std::filesystem::remove_all(root);
    }
    catch (const std::exception &e)
    {
        require(false, e.what());
    }
    std::cout << "{\"passed\":" << (failures == 0 ? "true" : "false") << "}\n";
    return failures == 0 ? 0 : 1;
}
