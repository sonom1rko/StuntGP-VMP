#include "sgn/platform/host_path.hpp"
#include "sgn/source_boot_config.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <vector>

// NEW (porting macOS/Linux, Fase 3.3c): the native loose-file edge outside Windows. Source
// spellings use backslashes and Windows case rules; files are found whatever the host case,
// a missing file reads as size 0 (open failure), sizes and bytes match the file.
namespace
{
using namespace sgn;
using namespace sgn::retail;
int failures = 0;
void require(bool condition, const char *what)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}
} // namespace
int main()
{
    const auto root = std::filesystem::temp_directory_path() / ("sgn_paths_" + std::to_string(std::random_device{}()));
    std::filesystem::create_directories(root / "Sound" / "Music");
    std::vector<std::uint8_t> bytes(1234);
    for (std::size_t i = 0; i < bytes.size(); ++i)
        bytes[i] = std::uint8_t(i * 13);
    std::ofstream(root / "Sound" / "Music" / "Track1.WAV", std::ios::binary)
        .write(reinterpret_cast<const char *>(bytes.data()), std::streamsize(bytes.size()));

    const auto mapped = platform::host_path(root, "SOUND\\music\\track1.wav");
    require(std::filesystem::exists(mapped), "case-insensitive backslash spelling finds the file");
    require(platform::host_path(root, ".\\Sound/Music\\Track1.WAV") == root / "Sound" / "Music" / "Track1.WAV",
            "mixed separators and . components");
    require(platform::host_path(root, "Sound\\Missing\\x.wav") == root / "Sound" / "Missing" / "x.wav",
            "missing components kept as spelled");

    NativeSourceBootFilePlatform files(std::filesystem::absolute(root));
    require(files.size_loose_44af60("sound\\MUSIC\\TRACK1.wav") == bytes.size(), "44AF60 size");
    require(files.size_loose_44af60("Sound\\Music\\Track9.wav") == 0, "missing file: size 0");
    require(files.size_loose_44af60("R:\\SGP\\Sound\\Music\\Track1.wav") == 0, "unmapped Windows drive: open fails");
    std::vector<std::uint8_t> read(2000);
    std::size_t copied = 0;
    require(files.read_loose_44afa0("Sound\\Music\\Track1.wav", 1234, read, copied) == 1234 && copied == 1234 &&
                std::equal(bytes.begin(), bytes.end(), read.begin()),
            "44AFA0 read");
    require(std::filesystem::equivalent(files.native_path("Sound\\Music\\Track1.wav"), mapped), "native_path is the mapped file");
    std::error_code ignored;
    std::filesystem::remove_all(root, ignored);
    std::cout << "{\"passed\":" << (failures == 0 ? "true" : "false") << "}\n";
    return failures == 0 ? 0 : 1;
}
