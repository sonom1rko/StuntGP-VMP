#include "sgn/platform/mmio.hpp"
#include <cerrno>
#include <cstring>
#include <limits>
#include <system_error>

// NEW, porting macOS/Linux (Fase 3.3c): see include/sgn/platform/mmio.hpp.
namespace sgn::platform::mmio
{
namespace
{
constexpr std::uint32_t MMIOERR_CANNOTCLOSE = 260;
std::uint32_t little(const std::uint8_t *p) noexcept
{
    return std::uint32_t(p[0]) | std::uint32_t(p[1]) << 8 | std::uint32_t(p[2]) << 16 | std::uint32_t(p[3]) << 24;
}
} // namespace

std::unique_ptr<File> File::open(const std::filesystem::path &path, std::uint32_t flags, std::uint32_t &error)
{
    error = MMSYSERR_NOERROR;
    if (flags & ~MMIO_ALLOCBUF) // read-only subset: no write, create, parse, exist or delete modes
    {
        error = MMSYSERR_INVALFLAG;
        return nullptr;
    }
    std::error_code ignored;
    if (!std::filesystem::is_regular_file(path, ignored))
    {
        error = std::filesystem::exists(path, ignored) ? MMIOERR_CANNOTOPEN : MMIOERR_FILENOTFOUND;
        return nullptr;
    }
    std::FILE *file = std::fopen(path.string().c_str(), "rb");
    if (!file)
    {
        error = errno == EACCES ? MMIOERR_ACCESSDENIED : MMIOERR_CANNOTOPEN;
        return nullptr;
    }
    return std::unique_ptr<File>(new File(file));
}
File::~File()
{
    if (file_)
        std::fclose(file_);
}
std::int32_t File::read(void *buffer, std::int32_t bytes)
{
    if (bytes < 0 || (!buffer && bytes > 0))
        return -1;
    const auto count = std::fread(buffer, 1, std::size_t(bytes), file_);
    if (count < std::size_t(bytes) && std::ferror(file_))
    {
        std::clearerr(file_);
        return -1;
    }
    return std::int32_t(count);
}
std::int32_t File::seek(std::int32_t offset, std::int32_t origin)
{
    long base = 0;
    if (origin == SEEK_CUR_)
        base = std::ftell(file_);
    else if (origin == SEEK_END_)
    {
        const long here = std::ftell(file_);
        if (std::fseek(file_, 0, SEEK_END) != 0)
            return -1;
        base = std::ftell(file_);
        std::fseek(file_, here, SEEK_SET);
    }
    else if (origin != SEEK_SET_)
        return -1;
    const long long target = (long long)base + offset;
    if (base < 0 || target < 0 || target > std::numeric_limits<std::int32_t>::max())
        return -1;
    std::clearerr(file_);
    if (std::fseek(file_, long(target), SEEK_SET) != 0)
        return -1;
    return std::int32_t(target);
}
std::uint32_t File::descend(MMCKINFO &chunk, const MMCKINFO *parent, std::uint32_t flags)
{
    if (flags != 0 && flags != MMIO_FINDCHUNK && flags != MMIO_FINDRIFF && flags != MMIO_FINDLIST)
        return MMSYSERR_INVALFLAG;
    // The searched identifiers are inputs; every other member is an output.
    const FOURCC wanted_id = chunk.ckid, wanted_type = chunk.fccType;
    // doc: with a parent the search stays inside the parent's data.
    const long long end = parent ? (long long)parent->dwDataOffset + parent->cksize
                                 : std::numeric_limits<long long>::max();
    for (;;)
    {
        const long position = std::ftell(file_);
        if (position < 0 || position + 8LL > end)
            return MMIOERR_CHUNKNOTFOUND;
        std::uint8_t header[8];
        if (std::fread(header, 1, 8, file_) != 8)
            return MMIOERR_CHUNKNOTFOUND;
        MMCKINFO found{little(header), little(header + 4), 0, std::uint32_t(position + 8), 0};
        bool form = found.ckid == FOURCC_RIFF || found.ckid == FOURCC_LIST;
        if (form)
        {
            std::uint8_t type[4];
            if (std::fread(type, 1, 4, file_) != 4)
                return MMIOERR_CHUNKNOTFOUND;
            found.fccType = little(type);
        }
        const bool match = flags == 0 || (flags == MMIO_FINDCHUNK && found.ckid == wanted_id) ||
                           (flags == MMIO_FINDRIFF && found.ckid == FOURCC_RIFF && found.fccType == wanted_type) ||
                           (flags == MMIO_FINDLIST && found.ckid == FOURCC_LIST && found.fccType == wanted_type);
        if (match)
        {
            // doc: the file is positioned at the start of the data (after the form or list
            // type for RIFF and LIST chunks).
            chunk = found;
            return MMSYSERR_NOERROR;
        }
        // doc: chunk data is padded to an even size.
        const long long next = (long long)found.dwDataOffset + found.cksize + (found.cksize & 1u);
        if (next > std::numeric_limits<std::int32_t>::max() || std::fseek(file_, long(next), SEEK_SET) != 0)
            return MMIOERR_CHUNKNOTFOUND;
    }
}
std::uint32_t File::ascend(MMCKINFO &chunk, std::uint32_t flags)
{
    (void)flags; // MMIO_DIRTY only matters for files open for writing
    // doc: positioned after the end of the chunk, past its pad byte.
    const long long next = (long long)chunk.dwDataOffset + chunk.cksize + (chunk.cksize & 1u);
    if (next > std::numeric_limits<std::int32_t>::max() || std::fseek(file_, long(next), SEEK_SET) != 0)
        return MMIOERR_CANNOTSEEK;
    return MMSYSERR_NOERROR;
}
std::uint32_t File::close(std::uint32_t flags)
{
    (void)flags;
    std::FILE *file = file_;
    file_ = nullptr;
    return std::fclose(file) == 0 ? MMSYSERR_NOERROR : MMIOERR_CANNOTCLOSE;
}
} // namespace sgn::platform::mmio
