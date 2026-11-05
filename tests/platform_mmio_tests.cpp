#include "sgn/platform/mmio.hpp"
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <vector>

// NEW (porting macOS/Linux, Fase 3.3c): the read-only MMIO subset against the documented RIFF
// rules, on a WAV file built here: RIFF/WAVE, "fmt ", an odd-sized LIST/INFO chunk (padded),
// an odd-sized JUNK chunk, then "data". The calls are the ones the source music reader makes (45FFD0, 4604E0).
namespace
{
using namespace sgn::platform::mmio;
int failures = 0;
void require(bool condition, const char *what)
{
    if (!condition)
    {
        std::cerr << "FAILED: " << what << '\n';
        ++failures;
    }
}
void put32(std::vector<std::uint8_t> &out, std::uint32_t v)
{
    for (int i = 0; i < 4; ++i)
        out.push_back(std::uint8_t(v >> (8 * i)));
}
void chunk(std::vector<std::uint8_t> &out, FOURCC id, const std::vector<std::uint8_t> &data)
{
    put32(out, id);
    put32(out, std::uint32_t(data.size()));
    out.insert(out.end(), data.begin(), data.end());
    if (data.size() & 1)
        out.push_back(0); // pad byte
}
} // namespace

int main()
{
    const auto dir = std::filesystem::temp_directory_path() / ("sgn_mmio_" + std::to_string(std::random_device{}()));
    std::filesystem::create_directories(dir);
    const auto wav = dir / "Track1.wav";
    std::vector<std::uint8_t> fmt;
    for (std::uint32_t w : {0x00020001u, 22050u, 88200u, 0x00100004u}) // PCM, 2 ch, 22050 Hz, 16 bit
        put32(fmt, w);
    std::vector<std::uint8_t> info;
    put32(info, fourcc('I', 'N', 'F', 'O'));
    chunk(info, fourcc('I', 'N', 'A', 'M'), {'S', 'G', 'P'}); // odd size: padded
    std::vector<std::uint8_t> pcm(4000);
    for (std::size_t i = 0; i < pcm.size(); ++i)
        pcm[i] = std::uint8_t(i * 7);
    std::vector<std::uint8_t> body;
    put32(body, fourcc('W', 'A', 'V', 'E'));
    chunk(body, fourcc('f', 'm', 't', ' '), fmt);
    chunk(body, FOURCC_LIST, info);
    chunk(body, fourcc('J', 'U', 'N', 'K'), {1, 2, 3}); // odd size at the RIFF level: padded
    chunk(body, fourcc('d', 'a', 't', 'a'), pcm);
    std::vector<std::uint8_t> file;
    chunk(file, FOURCC_RIFF, body);
    chunk(file, fourcc('c', 'u', 'e', ' '), {9, 9, 9, 9}); // outside the RIFF chunk
    std::ofstream(wav, std::ios::binary).write(reinterpret_cast<const char *>(file.data()), std::streamsize(file.size()));

    std::uint32_t error = 7;
    require(!File::open(dir / "missing.wav", MMIO_ALLOCBUF, error) && error == MMIOERR_FILENOTFOUND,
            "missing file: MMIOERR_FILENOTFOUND");
    require(!File::open(dir, MMIO_ALLOCBUF, error) && error == MMIOERR_CANNOTOPEN, "directory: MMIOERR_CANNOTOPEN");
    require(!File::open(wav, 0x1 /* MMIO_WRITE */, error) && error == MMSYSERR_INVALFLAG, "read-only subset");
    auto f = File::open(wav, MMIO_ALLOCBUF, error);
    require(f && error == 0, "open for reading");
    if (!f)
        return 1;

    // 45FFD0: descend into RIFF/WAVE, then "fmt " inside it.
    MMCKINFO riff{};
    riff.fccType = fourcc('W', 'A', 'V', 'E');
    require(f->descend(riff, nullptr, MMIO_FINDRIFF) == 0 && riff.ckid == FOURCC_RIFF &&
                riff.cksize == body.size() && riff.dwDataOffset == 8 && riff.dwFlags == 0,
            "FINDRIFF WAVE");
    require(f->seek(0, SEEK_CUR_) == 12, "positioned after the form type");
    MMCKINFO sub{};
    sub.ckid = fourcc('f', 'm', 't', ' ');
    require(f->descend(sub, &riff, MMIO_FINDCHUNK) == 0 && sub.cksize == 16 && sub.dwDataOffset == 20 &&
                sub.fccType == 0,
            "FINDCHUNK fmt inside RIFF");
    std::uint8_t format[16]{};
    require(f->read(format, 16) == 16 && std::memcmp(format, fmt.data(), 16) == 0, "read the format");
    require(f->ascend(sub, 0) == 0 && f->seek(0, SEEK_CUR_) == 36, "ascend to the end of fmt");
    // "data" lies after LIST and an odd-sized JUNK chunk: the search skips the pad byte.
    sub = {};
    sub.ckid = fourcc('d', 'a', 't', 'a');
    require(f->descend(sub, &riff, MMIO_FINDCHUNK) == 0 && sub.cksize == pcm.size(), "FINDCHUNK data");
    const auto data_offset = sub.dwDataOffset;
    require(data_offset == 36 + 8 + info.size() + 8 + 3 + 1 + 8, "data offset after LIST and the padded JUNK");
    std::vector<std::uint8_t> read(pcm.size() + 100);
    require(f->read(read.data(), 1000) == 1000 && std::memcmp(read.data(), pcm.data(), 1000) == 0, "read PCM");
    // 4604E0 loops: seek back to the data start and read again; reading past the end is short.
    require(f->seek(std::int32_t(data_offset), SEEK_SET_) == std::int32_t(data_offset), "seek to the data");
    require(f->read(read.data(), std::int32_t(read.size())) == std::int32_t(file.size() - data_offset) &&
                std::memcmp(read.data(), pcm.data(), pcm.size()) == 0,
            "short read at the end of the file (data, then the trailing cue chunk)");
    require(f->read(read.data(), 10) == 0, "0 at the end of the file");
    require(f->seek(-1, SEEK_SET_) == -1 && f->seek(0, 9) == -1, "invalid seeks");
    require(f->seek(0, SEEK_END_) == std::int32_t(file.size()), "SEEK_END");
    // Not found: a chunk absent from the parent.
    require(f->seek(12, SEEK_SET_) == 12, "back to the first sub-chunk");
    sub = {};
    sub.ckid = fourcc('c', 'u', 'e', ' ');
    require(f->descend(sub, &riff, MMIO_FINDCHUNK) == MMIOERR_CHUNKNOTFOUND, "the search stays inside the parent");
    require(f->seek(0, SEEK_SET_) == 0 && f->descend(sub, nullptr, MMIO_FINDCHUNK) == 0 && sub.cksize == 4,
            "no parent from the file start: the chunk after RIFF");
    // Ascend from an odd-sized chunk lands after its pad byte.
    require(f->seek(36, SEEK_SET_) == 36, "at LIST");
    MMCKINFO junk{};
    junk.ckid = fourcc('J', 'U', 'N', 'K');
    require(f->descend(junk, &riff, MMIO_FINDCHUNK) == 0 && junk.cksize == 3 && f->ascend(junk, 0) == 0 &&
                f->seek(0, SEEK_CUR_) == std::int32_t(junk.dwDataOffset + 4),
            "ascend skips the pad byte");
    // Plain descend reads whatever chunk comes next; LIST reports its list type.
    require(f->seek(36, SEEK_SET_) == 36, "at the LIST chunk");
    sub = {};
    require(f->descend(sub, &riff, 0) == 0 && sub.ckid == FOURCC_LIST && sub.fccType == fourcc('I', 'N', 'F', 'O'),
            "descend without flags into LIST");
    require(f->descend(sub, &riff, 0x30) == MMSYSERR_INVALFLAG, "flags are exclusive");
    require(f->close(0) == 0, "close");
    f.reset();

    // A truncated file: the header claims more than there is.
    const auto cut = dir / "cut.wav";
    std::ofstream(cut, std::ios::binary).write(reinterpret_cast<const char *>(file.data()), 30);
    auto g = File::open(cut, MMIO_ALLOCBUF, error);
    MMCKINFO r2{};
    r2.fccType = fourcc('W', 'A', 'V', 'E');
    MMCKINFO d2{};
    d2.ckid = fourcc('d', 'a', 't', 'a');
    require(g && g->descend(r2, nullptr, MMIO_FINDRIFF) == 0 && g->descend(d2, &r2, MMIO_FINDCHUNK) == MMIOERR_CHUNKNOTFOUND,
            "truncated file: chunk not found");
    g.reset();
    std::error_code ignored;
    std::filesystem::remove_all(dir, ignored);
    std::cout << "{\"passed\":" << (failures == 0 ? "true" : "false") << "}\n";
    return failures == 0 ? 0 : 1;
}
