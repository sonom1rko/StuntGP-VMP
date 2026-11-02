#pragma once
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

// NEW test oracle (porting macOS/Linux, Fase 2). Runs one PROC of a MASM x64
// source file literally, instruction by instruction, on host memory, so a
// portable C++ translation is compared with the assembly text that Windows
// executes rather than with a second reading of it. Only the instructions the
// ported files use are implemented; anything else stops the test.
//
// x87 model: precision control 53 bits, round to nearest (the source control
// word, see include/sgn/source_sprite_packet_portable.hpp). Each x87 result is
// therefore a binary64 result; FLD DWORD is exact; FSTP DWORD rounds to binary32.
namespace sgn::test::x87
{
class AsmProcedure
{
  public:
    static AsmProcedure load(const std::filesystem::path &file, std::string_view name)
    {
        std::ifstream in(file);
        if (!in)
            throw std::runtime_error("cannot open " + file.string());
        AsmProcedure result;
        bool inside = false;
        std::string line;
        unsigned number = 0;
        while (std::getline(in, line))
        {
            ++number;
            if (const auto comment = line.find(';'); comment != std::string::npos)
                line.erase(comment);
            const auto text = trim(line);
            if (text.empty())
                continue;
            if (!inside)
            {
                inside = text.starts_with(std::string(name) + " PROC");
                continue;
            }
            if (text.starts_with(std::string(name) + " ENDP"))
                return result;
            if (text.front() == '.') // .allocstack / .endprolog: unwind data only
                continue;
            result.code_.push_back(parse(text, number));
        }
        throw std::runtime_error("procedure " + std::string(name) + " not found in " + file.string());
    }
    // RCX, RDX, R8, R9 as in the Windows x64 calling convention.
    void run(std::uint64_t rcx, std::uint64_t rdx = 0, std::uint64_t r8 = 0, std::uint64_t r9 = 0) const
    {
        State s;
        s.gpr[reg_index("rcx")] = rcx;
        s.gpr[reg_index("rdx")] = rdx;
        s.gpr[reg_index("r8")] = r8;
        s.gpr[reg_index("r9")] = r9;
        s.gpr[reg_index("rsp")] = reinterpret_cast<std::uint64_t>(s.frame.data() + s.frame.size() / 2);
        for (const auto &i : code_)
        {
            if (i.op == "ret")
            {
                if (s.depth != 0)
                    fail(i, "x87 stack not empty at RET");
                return;
            }
            execute(s, i);
        }
        throw std::runtime_error("procedure ended without RET");
    }
    std::size_t size() const noexcept
    {
        return code_.size();
    }

  private:
    enum class Kind
    {
        none,
        gpr,
        st,
        mem,
        imm
    };
    struct Operand
    {
        Kind kind = Kind::none;
        unsigned width = 0; // memory: bytes
        unsigned reg = 0;   // gpr index, st index, or memory base
        std::int64_t value = 0;
    };
    struct Instruction
    {
        std::string op;
        Operand a, b;
        unsigned line = 0;
    };
    struct State
    {
        std::array<std::uint64_t, 16> gpr{};
        std::array<double, 8> st{};
        unsigned depth = 0;
        alignas(16) std::array<std::uint8_t, 512> frame{};
    };
    std::vector<Instruction> code_;

    static std::string_view trim(std::string_view s)
    {
        while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r'))
            s.remove_prefix(1);
        while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r'))
            s.remove_suffix(1);
        return s;
    }
    static std::string lower(std::string_view s)
    {
        std::string r(s);
        for (auto &c : r)
            if (c >= 'A' && c <= 'Z')
                c = static_cast<char>(c - 'A' + 'a');
        return r;
    }
    struct Register
    {
        unsigned index, width;
    };
    // General registers by name: 64-bit, 32-bit (eax, r8d), 16-bit (ax, r8w), 8-bit (al, r8b).
    static Register reg(std::string_view name)
    {
        static constexpr std::array<std::string_view, 16> q{"rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi",
                                                             "r8",  "r9",  "r10", "r11", "r12", "r13", "r14", "r15"};
        static constexpr std::array<std::string_view, 8> d{"eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi"};
        static constexpr std::array<std::string_view, 8> w{"ax", "cx", "dx", "bx", "sp", "bp", "si", "di"};
        static constexpr std::array<std::string_view, 8> b{"al", "cl", "dl", "bl", "spl", "bpl", "sil", "dil"};
        for (unsigned i = 0; i < 16; ++i)
            if (q[i] == name)
                return {i, 8};
        for (unsigned i = 0; i < 8; ++i)
        {
            if (d[i] == name)
                return {i, 4};
            if (w[i] == name)
                return {i, 2};
            if (b[i] == name)
                return {i, 1};
        }
        if (name.size() >= 3 && name[0] == 'r' && name[1] >= '0' && name[1] <= '9')
        {
            const auto suffix = name.back();
            const auto digits = suffix >= '0' && suffix <= '9' ? name.substr(1) : name.substr(1, name.size() - 2);
            const auto n = static_cast<unsigned>(std::stoul(std::string(digits)));
            if (n >= 8 && n <= 15)
                switch (suffix)
                {
                case 'd': return {n, 4};
                case 'w': return {n, 2};
                case 'b': return {n, 1};
                default: return {n, 8};
                }
        }
        throw std::runtime_error("unknown register " + std::string(name));
    }
    static unsigned reg_index(std::string_view name)
    {
        const auto r = reg(name);
        if (r.width != 8)
            throw std::runtime_error("address register must be 64-bit: " + std::string(name));
        return r.index;
    }
    static Operand operand(std::string_view raw, unsigned line)
    {
        auto t = lower(trim(raw));
        Operand o;
        if (t.empty())
            return o;
        if (t == "st")
            return {Kind::st, 0, 0, 0};
        if (t.starts_with("st(") && t.size() == 5 && t[4] == ')')
            return {Kind::st, 0, static_cast<unsigned>(t[3] - '0'), 0};
        if (const auto bracket = t.find('['); bracket != std::string::npos)
        {
            o.kind = Kind::mem;
            if (t.starts_with("dword ptr"))
                o.width = 4;
            else if (t.starts_with("qword ptr"))
                o.width = 8;
            else if (t.starts_with("word ptr"))
                o.width = 2;
            else if (t.starts_with("byte ptr"))
                o.width = 1;
            else
                throw std::runtime_error("line " + std::to_string(line) + ": unsized memory operand");
            auto inside = t.substr(bracket + 1, t.find(']') - bracket - 1);
            const auto plus = inside.find('+');
            o.reg = reg_index(trim(inside.substr(0, plus)));
            if (plus != std::string::npos)
                o.value = std::stoll(std::string(trim(inside.substr(plus + 1))), nullptr, 0);
            return o;
        }
        if (t.front() >= '0' && t.front() <= '9')
            return {Kind::imm, 0, 0, std::stoll(t, nullptr, 0)};
        const auto r = reg(t);
        return {Kind::gpr, r.width, r.index, 0};
    }
    static Instruction parse(std::string_view text, unsigned line)
    {
        Instruction i;
        i.line = line;
        const auto space = text.find_first_of(" \t");
        i.op = lower(text.substr(0, space));
        if (space != std::string_view::npos)
        {
            const auto rest = text.substr(space + 1);
            const auto comma = rest.find(',');
            i.a = operand(rest.substr(0, comma), line);
            if (comma != std::string_view::npos)
                i.b = operand(rest.substr(comma + 1), line);
        }
        return i;
    }
    [[noreturn]] static void fail(const Instruction &i, const std::string &why)
    {
        throw std::runtime_error("asm line " + std::to_string(i.line) + " (" + i.op + "): " + why);
    }
    static std::uint8_t *address(const State &s, const Operand &m)
    {
        return reinterpret_cast<std::uint8_t *>(s.gpr[m.reg] + static_cast<std::uint64_t>(m.value));
    }
    static double load(const State &s, const Instruction &i, const Operand &m)
    {
        if (m.kind != Kind::mem || m.width != 4)
            fail(i, "x87 memory operand must be DWORD");
        float v;
        std::memcpy(&v, address(s, m), 4);
        return v;
    }
    static std::uint64_t mask(unsigned width)
    {
        return width == 8 ? ~std::uint64_t{0} : (std::uint64_t{1} << (8 * width)) - 1;
    }
    static std::uint64_t read_int(const State &s, const Instruction &i, const Operand &o)
    {
        switch (o.kind)
        {
        case Kind::gpr: return s.gpr[o.reg] & mask(o.width);
        case Kind::imm: return static_cast<std::uint64_t>(o.value);
        case Kind::mem: {
            std::uint64_t v = 0;
            std::memcpy(&v, address(s, o), o.width); // little-endian host
            return v;
        }
        default: fail(i, "unsupported integer operand");
        }
    }
    // x86-64: a 32-bit register write clears bits 32..63; 8/16-bit writes keep the rest.
    static void write_int(State &s, const Instruction &i, const Operand &o, std::uint64_t v)
    {
        if (o.kind == Kind::gpr)
        {
            auto &r = s.gpr[o.reg];
            r = o.width >= 4 ? v & mask(o.width) : (r & ~mask(o.width)) | (v & mask(o.width));
        }
        else if (o.kind == Kind::mem)
            std::memcpy(address(s, o), &v, o.width);
        else
            fail(i, "unsupported integer destination");
    }
    static double &st(State &s, const Instruction &i, unsigned k)
    {
        if (k >= s.depth)
            fail(i, "x87 stack underflow");
        return s.st[s.depth - 1 - k];
    }
    static void push(State &s, const Instruction &i, double v)
    {
        if (s.depth == 8)
            fail(i, "x87 stack overflow");
        s.st[s.depth++] = v;
    }
    static void pop(State &s, const Instruction &i)
    {
        if (s.depth == 0)
            fail(i, "x87 stack underflow");
        --s.depth;
    }
    // FADD/FMUL/FSUB family, Intel operand order: destination = destination OP source.
    template <class Op> static void arith(State &s, const Instruction &i, bool pop_after, Op op)
    {
        if (i.a.kind == Kind::mem && i.b.kind == Kind::none && !pop_after)
            st(s, i, 0) = op(st(s, i, 0), load(s, i, i.a));
        else if (i.a.kind == Kind::st && i.b.kind == Kind::st && (i.a.reg == 0 || i.b.reg == 0))
        {
            if (pop_after && i.b.reg != 0)
                fail(i, "pop form must use ST(0) as source");
            auto &dst = st(s, i, i.a.reg);
            dst = op(dst, st(s, i, i.b.reg));
            if (pop_after)
                pop(s, i);
        }
        else
            fail(i, "unsupported operand form");
    }
    static void execute(State &s, const Instruction &i)
    {
        const auto &op = i.op;
        if (op == "mov")
        {
            if (i.a.kind != Kind::imm && i.b.kind != Kind::imm && i.a.width != i.b.width)
                fail(i, "MOV operand widths differ");
            write_int(s, i, i.a, read_int(s, i, i.b));
        }
        else if (op == "add" || op == "sub" || op == "and" || op == "or" || op == "xor" || op == "shr" || op == "shl")
        {
            const auto a = read_int(s, i, i.a), b = read_int(s, i, i.b);
            std::uint64_t r = 0;
            if (op == "add") r = a + b;
            else if (op == "sub") r = a - b;
            else if (op == "and") r = a & b;
            else if (op == "or") r = a | b;
            else if (op == "xor") r = a ^ b;
            else if (op == "shr") r = a >> (b & (i.a.width == 8 ? 63 : 31));
            else r = a << (b & (i.a.width == 8 ? 63 : 31));
            write_int(s, i, i.a, r); // flags are not modelled: no branch reads them yet
        }
        else if (op == "fld")
        {
            if (i.a.kind == Kind::st)
            {
                const auto v = st(s, i, i.a.reg);
                push(s, i, v);
            }
            else
                push(s, i, load(s, i, i.a));
        }
        else if (op == "fst" || op == "fstp")
        {
            if (i.a.kind == Kind::st)
                st(s, i, i.a.reg) = st(s, i, 0);
            else if (i.a.kind == Kind::mem && i.a.width == 4)
            {
                const auto v = static_cast<float>(st(s, i, 0));
                std::memcpy(address(s, i.a), &v, 4);
            }
            else
                fail(i, "unsupported FST(P) destination");
            if (op == "fstp")
                pop(s, i);
        }
        else if (op == "fchs")
            st(s, i, 0) = -st(s, i, 0);
        else if (op == "fxch")
            std::swap(st(s, i, 0), st(s, i, i.a.kind == Kind::st ? i.a.reg : 1));
        else if (op == "fmul" || op == "fmulp")
            arith(s, i, op == "fmulp", [](double x, double y) { return x * y; });
        else if (op == "fadd" || op == "faddp")
            arith(s, i, op == "faddp", [](double x, double y) { return x + y; });
        else if (op == "fsub" || op == "fsubp")
            arith(s, i, op == "fsubp", [](double x, double y) { return x - y; });
        else
            fail(i, "instruction not implemented by the test interpreter");
    }
};
} // namespace sgn::test::x87
