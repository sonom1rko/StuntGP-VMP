#pragma once
#include "x87_asm_interpreter.hpp"
#include "x87_differential.hpp"
#include <functional>

// NEW (porting macOS/Linux, Fase 2): shared driver for the small menu leaves that take a DWORD
// input array and write a DWORD output array, (const std::uint32_t *, std::uint32_t *).
namespace sgn::test::x87
{
// Input slot kinds: a binary32 drawn by family, or a signed integer (small, wide, limits).
enum class Slot { f32, i32 };
inline std::uint32_t draw_slot(Inputs &in, Family family, Slot slot)
{
    if (slot == Slot::f32)
        return std::bit_cast<std::uint32_t>(in.draw(family));
    const auto r = in.next();
    switch (r % 4)
    {
    case 0: return static_cast<std::uint32_t>(r >> 32);
    case 1: return (r >> 3) % 2 ? 0x7fffffffu : 0x80000000u;
    default: return static_cast<std::uint32_t>(static_cast<std::int32_t>(r >> 40) % 64);
    }
}
template <std::size_t In, std::size_t Out>
void check_word_leaf(Tally &tally, Inputs &in, const AsmProcedure &procedure,
                     void (*ours)(const std::uint32_t *, std::uint32_t *) noexcept,
                     const std::function<void(const std::uint32_t *, std::uint32_t *)> &real,
                     const std::array<Slot, In> &slots, const char *what, unsigned per_family = 60000,
                     const std::vector<std::array<std::uint32_t, In>> &directed = {})
{
    std::array<unsigned, Out> words{};
    for (unsigned k = 0; k < Out; ++k)
        words[k] = k;
    const auto one = [&](const std::array<std::uint32_t, In> &input) {
        std::array<std::uint32_t, Out> start{};
        for (auto &w : start)
            w = static_cast<std::uint32_t>(in.next());
        auto mine = start, reference = start;
        ours(input.data(), mine.data());
        procedure.run(address(input.data()), address(reference.data()));
        const auto bytes = [](const auto &a) { return std::span(reinterpret_cast<const std::uint8_t *>(a.data()), a.size() * 4); };
        tally.compare_words(bytes(reference), bytes(mine), [](unsigned) { return true; }, what);
        if (real)
        {
            auto native = start;
            real(input.data(), native.data());
            tally.compare_words(bytes(native), bytes(mine), [](unsigned) { return true; }, what);
        }
    };
    for (const auto &input : directed)
        one(input);
    for (const auto family : all_families)
        for (unsigned n = 0; n < per_family; ++n)
        {
            std::array<std::uint32_t, In> input{};
            for (unsigned k = 0; k < In; ++k)
                input[k] = draw_slot(in, family, slots[k]);
            one(input);
        }
}
} // namespace sgn::test::x87
