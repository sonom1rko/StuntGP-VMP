#pragma once
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>

// NEW, porting macOS/Linux (Fase 3.3c): the read-only subset of WinMM multimedia file I/O the
// source music reader uses (mmioOpenA, mmioDescend, mmioAscend, mmioRead, mmioSeek, mmioClose),
// following the Microsoft documentation of those functions and of RIFF files: chunk headers are
// a FOURCC id and a little-endian DWORD size; RIFF and LIST chunks start their data with a
// FOURCC form or list type; chunk data is padded to an even length. Same return values and
// error codes as mmsystem.h. Standard C++ only.
namespace sgn::platform::mmio
{
using FOURCC = std::uint32_t;
constexpr FOURCC fourcc(char a, char b, char c, char d) noexcept
{
    return FOURCC(std::uint8_t(a)) | FOURCC(std::uint8_t(b)) << 8 | FOURCC(std::uint8_t(c)) << 16 |
           FOURCC(std::uint8_t(d)) << 24;
}
inline constexpr FOURCC FOURCC_RIFF = fourcc('R', 'I', 'F', 'F'), FOURCC_LIST = fourcc('L', 'I', 'S', 'T');
inline constexpr std::uint32_t MMIO_READ = 0x0, MMIO_ALLOCBUF = 0x10000;
inline constexpr std::uint32_t MMIO_FINDCHUNK = 0x10, MMIO_FINDRIFF = 0x20, MMIO_FINDLIST = 0x40;
inline constexpr std::int32_t SEEK_SET_ = 0, SEEK_CUR_ = 1, SEEK_END_ = 2;
inline constexpr std::uint32_t MMSYSERR_NOERROR = 0, MMSYSERR_INVALFLAG = 10, MMSYSERR_INVALPARAM = 11;
inline constexpr std::uint32_t MMIOERR_FILENOTFOUND = 257, MMIOERR_OUTOFMEMORY = 258, MMIOERR_CANNOTOPEN = 259,
                               MMIOERR_CANNOTREAD = 261, MMIOERR_CANNOTSEEK = 263, MMIOERR_CHUNKNOTFOUND = 265,
                               MMIOERR_ACCESSDENIED = 268;

struct MMCKINFO
{
    FOURCC ckid{};
    std::uint32_t cksize{};
    FOURCC fccType{};
    std::uint32_t dwDataOffset{};
    std::uint32_t dwFlags{};
};

class File final
{
  public:
    // mmioOpen for reading. Only MMIO_READ and MMIO_ALLOCBUF are accepted (the source passes
    // MMIO_ALLOCBUF; the buffer size only affects performance). Null with *error set on failure:
    // MMIOERR_FILENOTFOUND, MMIOERR_ACCESSDENIED, MMIOERR_CANNOTOPEN or MMSYSERR_INVALFLAG.
    static std::unique_ptr<File> open(const std::filesystem::path &path, std::uint32_t flags, std::uint32_t &error);
    ~File();
    File(const File &) = delete;
    File &operator=(const File &) = delete;
    // Bytes read, 0 at the end of the file, -1 on a read error.
    std::int32_t read(void *buffer, std::int32_t bytes);
    // New position, or -1 (position unchanged) for an invalid origin or a negative result.
    std::int32_t seek(std::int32_t offset, std::int32_t origin);
    std::uint32_t descend(MMCKINFO &chunk, const MMCKINFO *parent, std::uint32_t flags);
    std::uint32_t ascend(MMCKINFO &chunk, std::uint32_t flags);
    std::uint32_t close(std::uint32_t flags);

  private:
    explicit File(std::FILE *file) : file_(file) {}
    std::FILE *file_;
};
} // namespace sgn::platform::mmio
