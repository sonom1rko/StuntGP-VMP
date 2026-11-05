#pragma once
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <functional>
#include <fstream>
#include <initializer_list>
#include <limits>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "sgn/detail/x87_binary64.hpp"

// NEW test oracle (porting macOS/Linux, Fase 2). Runs one PROC of a MASM x64
// source file literally, instruction by instruction, on host memory, so a C++
// translation is compared with the assembly text that Windows executes rather
// than with a second reading of it. Only what the ported files use is
// implemented; anything else stops the test with the .asm line number.
//
// Model:
//  - x87 values are binary64: the source runs with precision control 53 bits
//    (429510). Arithmetic requires PC=53 and RC=nearest in the control word and
//    fails otherwise; FISTP honours the RC field (the source sets chop around it).
//  - FCOM/FCOMP set C3/C2/C0 (>: 000, <: 001, =: 100, unordered: 111); FNSTSW
//    copies them with TOP into AX. FLD leaves C0/C2/C3 unchanged, as hardware does.
//  - Status word: exception flags as loaded by FLDENV/FNINIT, C1 (0 after FLD, FXCH,
//    FCOM, FCHS; "rounded up" after a store). After arithmetic or an inexact store the
//    flags are not modelled and FNSTSW/FNSTENV fail. TBYTE/QWORD operands must hold
//    binary64 values; FNSTENV/FLDENV use the 28-byte layout (CW +0, SW +4, TW +8).
//  - Transcendental instructions fail on purpose (decision A, docs/PORTING-STATUS.md).
//  - Integer instructions on 64/32/16/8-bit registers (AH included), with ZF and
//    CF (CMP/SUB/ADD set it, TEST/AND/OR/XOR clear it, INC/DEC keep it; shifts
//    leave it unmodelled and a jump that then reads it fails).
//    A 32-bit write clears bits 32..63, also for a CMOVcc whose condition fails.
//  - MACRO p1,p2/ENDM are expanded everywhere (also file-level PROC generators); .const DWORD data is addressable
//    by label; arguments after the fourth are placed at [RSP+40...] on entry.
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
        result.data_ = std::make_shared<std::map<std::string, std::vector<std::uint8_t>>>();
        // Pass 1: comment-free lines; MACRO p1,p2 ... ENDM definitions are set aside.
        struct Macro
        {
            std::vector<std::string> params;
            std::vector<std::pair<std::string, unsigned>> body;
        };
        std::map<std::string, Macro> macros;
        std::vector<std::pair<std::string, unsigned>> lines;
        {
            std::string line, current;
            unsigned number = 0;
            while (std::getline(in, line))
            {
                ++number;
                if (const auto comment = line.find(';'); comment != std::string::npos)
                    line.erase(comment);
                const std::string text(trim(line));
                if (text.empty())
                    continue;
                const auto rest = trim(std::string_view(text).substr(first_word(text).size()));
                if (!current.empty())
                {
                    if (lower(first_word(text)) == "endm")
                        current.clear();
                    else
                        macros[current].body.emplace_back(text, number);
                    continue;
                }
                if (lower(first_word(rest)) == "macro")
                {
                    current = lower(first_word(text));
                    for (const auto &p : split(trim(rest.substr(first_word(rest).size()))))
                        macros[current].params.push_back(lower(p));
                    continue;
                }
                lines.emplace_back(text, number);
            }
        }
        // Pass 2: expand macro uses (also at file level, where they generate PROCs).
        std::vector<std::pair<std::string, unsigned>> expanded;
        std::function<void(const std::string &, unsigned, unsigned)> emit = [&](const std::string &text, unsigned at,
                                                                                 unsigned depth) {
            const auto found = macros.find(lower(first_word(text)));
            if (found == macros.end())
                return expanded.emplace_back(text, at), void();
            if (depth > 16)
                throw std::runtime_error("line " + std::to_string(at) + ": macro recursion");
            auto params = found->second.params;
            auto args = split(trim(std::string_view(text).substr(first_word(text).size())));
            static unsigned expansion = 0;
            ++expansion;
            for (const auto &[body, body_at] : found->second.body)
            {
                if (lower(first_word(body)) == "local") // LOCAL labels: unique per expansion
                {
                    for (const auto &label : split(trim(std::string_view(body).substr(first_word(body).size()))))
                    {
                        params.push_back(lower(label));
                        args.push_back(lower(label) + "_l" + std::to_string(expansion));
                    }
                    continue;
                }
                emit(substitute(body, params, args), body_at, depth + 1);
            }
        };
        for (const auto &[text, at] : lines)
            emit(text, at, 0);
        // Conditional assembly: NAME EQU n, IFDEF/IFNDEF NAME, IF NAME EQ|NE|GT|LT n, ELSE, ENDIF, .ERR.
        {
            std::map<std::string, std::int64_t> defines;
            std::vector<bool> active{true};
            std::vector<std::pair<std::string, unsigned>> kept;
            const auto all_active = [&] {
                for (const bool a : active)
                    if (!a)
                        return false;
                return true;
            };
            for (const auto &[text, at] : expanded)
            {
                const auto word = lower(first_word(text));
                const auto rest = std::string(trim(std::string_view(text).substr(first_word(text).size())));
                const auto second = lower(first_word(rest));
                if (word == "ifdef" || word == "ifndef")
                {
                    const bool defined = defines.count(lower(rest)) != 0;
                    active.push_back(word == "ifdef" ? defined : !defined);
                }
                else if (word == "if")
                {
                    const auto parts = split_words(rest);
                    if (parts.size() != 3)
                        throw std::runtime_error("line " + std::to_string(at) + ": unsupported IF");
                    const auto found_define = defines.find(lower(parts[0]));
                    if (found_define == defines.end())
                        throw std::runtime_error("line " + std::to_string(at) + ": IF of an undefined name");
                    const auto a = found_define->second, b = number_value(parts[2], at);
                    const auto op = lower(parts[1]);
                    active.push_back(op == "eq" ? a == b : op == "ne" ? a != b : op == "gt" ? a > b : op == "lt" ? a < b
                                     : throw std::runtime_error("line " + std::to_string(at) + ": unsupported IF operator"));
                }
                else if (word == "else")
                    active.back() = !active.back();
                else if (word == "endif")
                    active.pop_back();
                else if (!all_active())
                    continue;
                else if (word == ".err")
                    throw std::runtime_error("line " + std::to_string(at) + ": .ERR reached");
                else if (second == "equ")
                    defines[word] = number_value(trim(std::string_view(rest).substr(first_word(rest).size())), at);
                else
                    kept.emplace_back(text, at);
            }
            expanded = std::move(kept);
        }
        // Pass 3: .const data and the requested PROC.
        bool inside = false, in_const = false, found = false;
        std::vector<std::pair<std::string, unsigned>> body;
        for (const auto &[text, number] : expanded)
        {
            const auto word = lower(first_word(text));
            const auto second = lower(first_word(trim(std::string_view(text).substr(first_word(text).size()))));
            if (word == ".const")
            {
                in_const = true;
                continue;
            }
            if (word == ".code")
            {
                in_const = false;
                continue;
            }
            if (in_const && (second == "dword" || second == "qword"))
            {
                const auto value = trim(std::string_view(text).substr(text.find_first_of(" \t")));
                const auto number_bits =
                    static_cast<std::uint64_t>(number_value(trim(value.substr(value.find_first_of(" \t"))), number));
                std::vector<std::uint8_t> bytes(second == "dword" ? 4 : 8);
                std::memcpy(bytes.data(), &number_bits, bytes.size()); // little-endian host
                (*result.data_)[word] = std::move(bytes);
                continue;
            }
            if (!inside)
            {
                inside = word == lower(name) && second == "proc";
                continue;
            }
            if (word == lower(name) && second == "endp")
            {
                inside = false;
                found = true;
                continue;
            }
            if (!found)
                body.emplace_back(text, number);
        }
        // .const data may follow the procedure: the whole file has been read before building it.
        if (!found)
            throw std::runtime_error("procedure " + std::string(name) + " not found in " + file.string());
        for (const auto &[text_line, at] : body)
            result.add(text_line, at);
        return result;
    }
    // RCX, RDX, R8, R9, then stack arguments, as in the Windows x64 calling convention.
    std::uint64_t run(std::initializer_list<std::uint64_t> arguments) const
    {
        State s;
        return run_in(s, arguments, true);
    }
    std::uint64_t run(std::uint64_t rcx, std::uint64_t rdx = 0, std::uint64_t r8 = 0, std::uint64_t r9 = 0) const
    {
        return run({rcx, rdx, r8, r9});
    }
    std::size_t size() const noexcept
    {
        return code_.size();
    }
    // Procedures that return a float: the low DWORD of XMM0 at RET.
    std::uint32_t run_float(std::initializer_list<std::uint64_t> arguments) const
    {
        State s;
        run_in(s, arguments, true);
        return s.xmm0;
    }
    class Session;
    // FSIN/FCOS: the test supplies the function the translation uses (decision A: correctly
    // rounded CORE-MATH). The interpreter adds the x87 rules around it on its own: an operand
    // with |x| >= 2^63 stays unchanged (C2 = 1), infinity is invalid, NaN propagates.
    void set_transcendentals(std::function<double(double)> sine, std::function<double(double)> cosine)
    {
        transcendentals_ = std::make_shared<Transcendentals>(Transcendentals{std::move(sine), std::move(cosine)});
    }
    // Runs the procedure on an x87 state that persists across calls (registers, depth,
    // control word, condition codes), as the live host FPU does between the native
    // RingX87 leaf procedures. The stack does not have to be empty at RET.
    std::uint64_t run(Session &session, std::uint64_t rcx) const;
    std::uint64_t run(Session &session, std::initializer_list<std::uint64_t> arguments) const;

  private:
    struct State;
    struct Transcendentals
    {
        std::function<double(double)> sine, cosine;
    };
    std::shared_ptr<const Transcendentals> transcendentals_;
    std::uint64_t run_in(State &s, std::initializer_list<std::uint64_t> arguments, bool empty_at_ret) const
    {
        s.data = data_.get();
        s.transcendentals = transcendentals_.get();
        const std::array<unsigned, 4> registers{1, 2, 8, 9};
        const auto entry = reinterpret_cast<std::uint64_t>(s.frame.data() + s.frame.size() / 2);
        unsigned k = 0;
        for (const auto value : arguments)
        {
            if (k < 4)
                s.gpr[registers[k]] = value;
            else
                std::memcpy(reinterpret_cast<void *>(entry + 40 + 8 * (k - 4)), &value, 8);
            ++k;
        }
        s.gpr[4] = entry;
        for (std::size_t pc = 0; pc < code_.size();)
        {
            const auto &i = code_[pc];
            if (i.op == "ret")
            {
                if (empty_at_ret && s.depth != 0)
                    fail(i, "x87 stack not empty at RET");
                if (s.gpr[4] != entry)
                    fail(i, "RSP not restored at RET");
                return s.gpr[0];
            }
            pc = execute(s, i, pc);
        }
        throw std::runtime_error("procedure ended without RET");
    }
    enum class Kind
    {
        none,
        gpr,
        st,
        mem,
        imm,
        xmm0 // MOVSS XMM0,m32 only: a float return value
    };
    struct Operand
    {
        Kind kind = Kind::none;
        unsigned width = 0;  // bytes (register or memory)
        unsigned reg = 0;    // gpr index, st index, or memory base (16 = .const label)
        unsigned shift = 0;  // 8 for AH/CH/DH/BH
        unsigned index = 0, scale = 0; // [base+index*scale+disp]; scale 0: no index register
        std::int64_t value = 0;
        std::string label;
    };
    struct Instruction
    {
        std::string op;
        Operand a, b, c;
        unsigned line = 0;
        std::size_t target = 0; // jump destination index
        std::string target_label;
    };
    struct State
    {
        std::array<std::uint64_t, 16> gpr{};
        std::array<double, 8> st{};
        unsigned depth = 0;
        std::uint16_t control = 0x027f; // Windows x64 / 429510: PC53, RC nearest, all masked
        bool c0 = false, c2 = false, c3 = false, zf = false, cf = false, cf_known = false;
        bool less = false, less_known = false; // signed "less" (SF != OF), after CMP only
        const std::map<std::string, std::vector<std::uint8_t>> *data = nullptr;
        std::uint8_t sticky = 0; // status word bits 0..7 (exception flags, SF, ES)
        bool c1 = false, c1_known = true, sticky_known = true;
        bool al_unknown = false; // AL holds exception flags that are not modelled
        bool lenient_status = false; // Session: unmodelled C1/flags read as 0 instead of failing
        const Transcendentals *transcendentals = nullptr;
        std::uint32_t xmm0 = 0; // low DWORD
        std::uint32_t mxcsr = 0x1f80; // STMXCSR only: the default, not modelled further
        alignas(16) std::array<std::uint8_t, 8192> frame{}; // RSP starts at the middle: 4 KiB each way
    };
    std::vector<Instruction> code_;
    std::map<std::string, std::size_t> labels_;
    std::shared_ptr<std::map<std::string, std::vector<std::uint8_t>>> data_;

    void add(const std::string &text, unsigned line)
    {
        if (text.back() == ':')
        {
            labels_[lower(trim(std::string_view(text).substr(0, text.size() - 1)))] = code_.size();
            for (auto &i : code_)
                if (i.target_label == lower(trim(std::string_view(text).substr(0, text.size() - 1))))
                    i.target = code_.size();
            return;
        }
        if (text.front() == '.') // .allocstack / .endprolog: unwind data only
            return;
        auto i = parse(text, line);
        if (i.op.starts_with("j"))
        {
            i.target_label = lower(trim(std::string_view(text).substr(first_word(text).size())));
            if (const auto known = labels_.find(i.target_label); known != labels_.end())
                i.target = known->second;
            else
                i.target = SIZE_MAX;
        }
        code_.push_back(std::move(i));
    }
    static std::string_view trim(std::string_view s)
    {
        while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r'))
            s.remove_prefix(1);
        while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r'))
            s.remove_suffix(1);
        return s;
    }
    // Constant expressions left by macro arguments: n, a+b, a-b, a*b (left to right, * first).
    static std::int64_t constant(std::string_view t, unsigned line)
    {
        t = trim(t);
        if (const auto plus = t.find_last_of("+-"); plus != std::string_view::npos && plus > 0)
            return t[plus] == '+' ? constant(t.substr(0, plus), line) + constant(t.substr(plus + 1), line)
                                  : constant(t.substr(0, plus), line) - constant(t.substr(plus + 1), line);
        if (const auto star = t.find('*'); star != std::string_view::npos)
            return constant(t.substr(0, star), line) * constant(t.substr(star + 1), line);
        return number_value(t, line);
    }
    static std::vector<std::string> split_words(std::string_view s)
    {
        std::vector<std::string> words;
        while (!(s = trim(s)).empty())
        {
            const auto w = first_word(s);
            words.emplace_back(w);
            s = s.substr(w.size());
        }
        return words;
    }
    static std::string_view first_word(std::string_view s)
    {
        return s.substr(0, s.find_first_of(" \t"));
    }
    static std::vector<std::string> split(std::string_view s)
    {
        std::vector<std::string> parts;
        while (!s.empty())
        {
            const auto comma = s.find(',');
            parts.emplace_back(trim(s.substr(0, comma)));
            if (comma == std::string_view::npos)
                break;
            s.remove_prefix(comma + 1);
        }
        return parts;
    }
    // Whole-word, case-insensitive replacement of macro parameters.
    static std::string substitute(const std::string &text, const std::vector<std::string> &params,
                                  const std::vector<std::string> &args)
    {
        std::string out;
        for (std::size_t i = 0; i < text.size();)
        {
            const auto word_char = [](char c) {
                return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
            };
            if (!word_char(text[i]))
            {
                out += text[i++];
                continue;
            }
            auto j = i;
            while (j < text.size() && word_char(text[j]))
                ++j;
            const auto token = text.substr(i, j - i);
            std::string replacement = token;
            for (std::size_t k = 0; k < params.size(); ++k)
                if (lower(token) == params[k])
                    replacement = k < args.size() ? args[k] : std::string{};
            out += replacement;
            i = j;
        }
        return out;
    }
    static std::string lower(std::string_view s)
    {
        std::string r(s);
        for (auto &c : r)
            if (c >= 'A' && c <= 'Z')
                c = static_cast<char>(c - 'A' + 'a');
        return r;
    }
    // MASM numbers: decimal, or hexadecimal with an h suffix (0c00h, 03f800000h).
    static std::int64_t number_value(std::string_view raw, unsigned line)
    {
        const auto t = lower(trim(raw));
        if (t.empty())
            throw std::runtime_error("line " + std::to_string(line) + ": empty number");
        if (t.back() == 'h')
            return static_cast<std::int64_t>(std::stoull(t.substr(0, t.size() - 1), nullptr, 16));
        return std::stoll(t, nullptr, 10);
    }
    struct Register
    {
        unsigned index, width, shift;
    };
    // General registers by name: 64-bit, 32-bit (eax, r8d), 16-bit (ax, r8w), 8-bit (al, ah, r8b).
    static bool reg(std::string_view name, Register &out)
    {
        static constexpr std::array<std::string_view, 16> q{"rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi",
                                                             "r8",  "r9",  "r10", "r11", "r12", "r13", "r14", "r15"};
        static constexpr std::array<std::string_view, 8> d{"eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi"};
        static constexpr std::array<std::string_view, 8> w{"ax", "cx", "dx", "bx", "sp", "bp", "si", "di"};
        static constexpr std::array<std::string_view, 8> b{"al", "cl", "dl", "bl", "spl", "bpl", "sil", "dil"};
        static constexpr std::array<std::string_view, 4> h{"ah", "ch", "dh", "bh"};
        for (unsigned i = 0; i < 16; ++i)
            if (q[i] == name)
                return out = {i, 8, 0}, true;
        for (unsigned i = 0; i < 8; ++i)
        {
            if (d[i] == name)
                return out = {i, 4, 0}, true;
            if (w[i] == name)
                return out = {i, 2, 0}, true;
            if (b[i] == name)
                return out = {i, 1, 0}, true;
        }
        for (unsigned i = 0; i < 4; ++i)
            if (h[i] == name)
                return out = {i, 1, 8}, true;
        if (name.size() >= 2 && name[0] == 'r' && name[1] >= '0' && name[1] <= '9')
        {
            const auto suffix = name.back();
            const bool sized = suffix == 'd' || suffix == 'w' || suffix == 'b';
            const auto digits = std::string(sized ? name.substr(1, name.size() - 2) : name.substr(1));
            if (digits.empty() || digits.find_first_not_of("0123456789") != std::string::npos)
                return false;
            const auto n = static_cast<unsigned>(std::stoul(digits));
            if (n < 8 || n > 15)
                return false;
            out = {n, suffix == 'd' ? 4u : suffix == 'w' ? 2u : suffix == 'b' ? 1u : 8u, 0};
            return true;
        }
        return false;
    }
    static Operand operand(std::string_view raw, unsigned line)
    {
        auto t = lower(trim(raw));
        Operand o;
        if (t.empty())
            return o;
        if (t == "xmm0")
            return o.kind = Kind::xmm0, o;
        if (t == "st")
            return o.kind = Kind::st, o;
        if (t.starts_with("st(") && t.size() == 5 && t[4] == ')')
            return o.kind = Kind::st, o.reg = static_cast<unsigned>(t[3] - '0'), o;
        if (const auto bracket = t.find('['); bracket != std::string::npos)
        {
            o.kind = Kind::mem;
            for (const auto &[prefix, width] : std::initializer_list<std::pair<std::string_view, unsigned>>{
                     {"tbyte ptr", 10}, {"qword ptr", 8}, {"dword ptr", 4}, {"word ptr", 2}, {"byte ptr", 1}})
                if (t.starts_with(prefix))
                    o.width = width;
            // Unsized (e.g. FNSTENV [RSP]): width 0, rejected by any instruction that needs a size.
            auto inside = std::string(trim(std::string_view(t).substr(bracket + 1, t.find(']') - bracket - 1)));
            // [r + -4]: drop spaces and fold consecutive signs.
            std::erase(inside, ' ');
            for (bool folded = true; folded;)
            {
                folded = false;
                for (std::size_t at = 0; at + 1 < inside.size(); ++at)
                    if ((inside[at] == '+' || inside[at] == '-') && (inside[at + 1] == '+' || inside[at + 1] == '-'))
                    {
                        inside.replace(at, 2, 1, inside[at] == inside[at + 1] ? '+' : '-');
                        folded = true;
                        break;
                    }
            }
            // base [+ index*scale] [+/- displacement]
            std::size_t at = inside.find_first_of("+-");
            const auto base = std::string(trim(std::string_view(inside).substr(0, at)));
            Register r{};
            if (reg(base, r))
            {
                if (r.width != 8)
                    throw std::runtime_error("line " + std::to_string(line) + ": address register must be 64-bit");
                o.reg = r.index;
            }
            else
                o.reg = 16, o.label = base; // .const label (RIP-relative in the object file)
            while (at != std::string::npos)
            {
                const char sign = inside[at];
                const auto next = inside.find_first_of("+-", at + 1);
                const auto term = std::string(trim(std::string_view(inside).substr(at + 1, next - at - 1)));
                Register probe{};
                if (const auto star = term.find('*'); star != std::string::npos &&
                                                      !reg(trim(std::string_view(term).substr(0, star)), probe))
                {
                    // constant product from a macro argument, e.g. 16+0*8
                    const auto v = constant(term, line);
                    o.value += sign == '-' ? -v : v;
                }
                else if (Register plain{}; sign == '+' && !o.scale && reg(term, plain) && plain.width == 8)
                    o.index = plain.index, o.scale = 1; // [base+index]
                else if (const auto star = term.find('*'); star != std::string::npos)
                {
                    Register x{};
                    if (sign != '+' || o.scale || !reg(trim(std::string_view(term).substr(0, star)), x) || x.width != 8)
                        throw std::runtime_error("line " + std::to_string(line) + ": unsupported index " + term);
                    o.index = x.index;
                    o.scale = static_cast<unsigned>(number_value(std::string_view(term).substr(star + 1), line));
                }
                else
                {
                    const auto v = number_value(term, line);
                    o.value += sign == '-' ? -v : v; // [r11-0e4h]
                }
                at = next;
            }
            return o;
        }
        Register r{};
        if (reg(t, r))
            return o.kind = Kind::gpr, o.width = r.width, o.reg = r.index, o.shift = r.shift, o;
        return o.kind = Kind::imm, o.value = constant(t, line), o;
    }
    static Instruction parse(std::string_view text, unsigned line)
    {
        Instruction i;
        i.line = line;
        const auto space = text.find_first_of(" \t");
        i.op = lower(text.substr(0, space));
        if (space != std::string_view::npos && !i.op.starts_with("j"))
        {
            const auto parts = split(text.substr(space + 1));
            if (parts.size() > 3)
                throw std::runtime_error("line " + std::to_string(line) + ": too many operands");
            i.a = operand(parts[0], line);
            if (parts.size() > 1)
                i.b = operand(parts[1], line);
            if (parts.size() > 2)
                i.c = operand(parts[2], line);
        }
        // MOV r,[m] / MOV [m],r without PTR: the register gives the size, as MASM does.
        if (i.op == "mov" && i.a.kind == Kind::gpr && i.b.kind == Kind::mem && i.b.width == 0)
            i.b.width = i.a.width;
        else if (i.op == "mov" && i.a.kind == Kind::mem && i.a.width == 0 && i.b.kind == Kind::gpr)
            i.a.width = i.b.width;
        return i;
    }
    [[noreturn]] static void fail(const Instruction &i, const std::string &why)
    {
        throw std::runtime_error("asm line " + std::to_string(i.line) + " (" + i.op + "): " + why);
    }
    static std::uint8_t *address(const State &s, const Instruction &i, const Operand &m)
    {
        if (m.reg == 16)
        {
            const auto found = s.data->find(m.label);
            if (found == s.data->end())
                fail(i, "unknown data label " + m.label);
            if (m.value)
                fail(i, "offset from a data label");
            if (found->second.size() < m.width)
                fail(i, "data label narrower than the operand");
            return const_cast<std::uint8_t *>(found->second.data());
        }
        const std::uint64_t index = m.scale ? s.gpr[m.index] * m.scale : 0;
        return reinterpret_cast<std::uint8_t *>(s.gpr[m.reg] + index + static_cast<std::uint64_t>(m.value));
    }
    static unsigned width_of_operand(const Operand &o)
    {
        return o.width;
    }
    static std::uint64_t mask(unsigned width)
    {
        return width == 8 ? ~std::uint64_t{0} : (std::uint64_t{1} << (8 * width)) - 1;
    }
    static std::uint64_t read_int(const State &s, const Instruction &i, const Operand &o)
    {
        switch (o.kind)
        {
        case Kind::gpr:
            if (o.reg == 0 && o.shift == 0 && s.al_unknown)
                fail(i, "AL read while it holds exception flags that are not modelled");
            return (s.gpr[o.reg] >> o.shift) & mask(o.width);
        case Kind::imm: return static_cast<std::uint64_t>(o.value);
        case Kind::mem: {
            if (o.width == 0)
                fail(i, "unsized memory operand");
            std::uint64_t v = 0;
            std::memcpy(&v, address(s, i, o), o.width); // little-endian host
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
            if (o.reg == 0 && o.shift == 0)
                s.al_unknown = false;
            auto &r = s.gpr[o.reg];
            const auto m = mask(o.width) << o.shift;
            r = o.width >= 4 ? v & mask(o.width) : (r & ~m) | ((v << o.shift) & m);
        }
        else if (o.kind == Kind::mem && o.width != 0)
            std::memcpy(address(s, i, o), &v, o.width);
        else
            fail(i, "unsupported integer destination");
    }
    static unsigned width_of(const Instruction &i)
    {
        const auto w = i.a.kind == Kind::imm ? i.b.width : i.a.width;
        const bool shift_by_cl = (i.op == "shr" || i.op == "shl" || i.op == "sar") && i.b.kind == Kind::gpr &&
                                 i.b.reg == 1 && i.b.width == 1 && i.b.shift == 0; // count in CL
        if (!shift_by_cl && i.a.kind != Kind::imm && i.b.kind != Kind::imm && i.b.kind != Kind::none && i.a.width != i.b.width)
            fail(i, "operand widths differ");
        return w;
    }
    static double load(const State &s, const Instruction &i, const Operand &m)
    {
        if (m.kind != Kind::mem || m.width == 0)
            fail(i, "sized x87 memory operand expected");
        if (m.width == 4)
        {
            float v;
            std::memcpy(&v, address(s, i, m), 4);
            return v;
        }
        if (m.width == 8)
        {
            double v;
            std::memcpy(&v, address(s, i, m), 8);
            return v;
        }
        double v;
        if (m.width != 10 || !retail::portable_x87::load_f80_exact(address(s, i, m), 0, v))
            fail(i, "80-bit value outside the binary64 model");
        return v;
    }
    // FST(P) to memory with the current rounding (nearest); C1 = rounded up; inexact makes the
    // exception flags unknown (they are not modelled).
    static void store(State &s, const Instruction &i, const Operand &m, double v)
    {
        require_arithmetic_control(s, i);
        bool inexact = false, up = false;
        if (m.width == 4)
        {
            const auto r = static_cast<float>(v);
            inexact = !std::isnan(v) && double(r) != v;
            up = inexact && std::fabs(double(r)) > std::fabs(v);
            std::memcpy(address(s, i, m), &r, 4);
        }
        else if (m.width == 8)
            std::memcpy(address(s, i, m), &v, 8);
        else if (m.width == 10)
            retail::portable_x87::store_f80(address(s, i, m), 0, v);
        else
            fail(i, "unsupported FST(P) width");
        s.c1 = up, s.c1_known = true;
        if (inexact)
            s.sticky_known = false;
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
        s.c1 = false, s.c1_known = true;
    }
    static void pop(State &s, const Instruction &i)
    {
        if (s.depth == 0)
            fail(i, "x87 stack underflow");
        --s.depth;
    }
    // Status word. C1 must be known; unknown exception flags are allowed only when AX
    // receives them with every exception masked (then B/ES is 0 and only AL is unknown).
    static std::uint16_t status_word(State &s, const Instruction &i, bool to_ax)
    {
        if (s.lenient_status)
            return static_cast<std::uint16_t>(unsigned{s.c0} << 8 | unsigned{s.c2} << 10 | ((8 - s.depth) & 7) << 11 |
                                              unsigned{s.c3} << 14);
        if (!s.c1_known)
            fail(i, "status word read while C1 is not modelled");
        if (!s.sticky_known && !(to_ax && (s.control & 0x3f) == 0x3f))
            fail(i, "status word read after an operation whose exception flags are not modelled");
        const unsigned flags = s.sticky_known ? s.sticky : 0;
        const unsigned top = (8 - s.depth) & 7;
        return static_cast<std::uint16_t>(flags | unsigned{s.c0} << 8 | unsigned{s.c1} << 9 | unsigned{s.c2} << 10 |
                                          top << 11 | unsigned{s.c3} << 14 | (flags & 0x80u) << 8);
    }
    // 00 (valid) for occupied physical registers, 11 (empty) otherwise.
    static std::uint16_t tag_word(const State &s)
    {
        const unsigned top = (8 - s.depth) & 7;
        std::uint16_t tw = 0xffff;
        for (unsigned k = 0; k < s.depth; ++k)
            tw = static_cast<std::uint16_t>(tw & ~(3u << (2 * ((top + k) & 7))));
        return tw;
    }
    static void require_arithmetic_control(const State &s, const Instruction &i)
    {
        if ((s.control & 0x0f00) != 0x0200)
            fail(i, "x87 arithmetic outside PC53/round-to-nearest is not modelled");
    }
    // FADD/FMUL/FSUB/FDIV family, Intel operand order: destination = destination OP source.
    template <class Op> static void arith(State &s, const Instruction &i, bool pop_after, Op op)
    {
        require_arithmetic_control(s, i);
        s.c1_known = false, s.sticky_known = false; // rounding (C1) and exception flags are not modelled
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
    static void compare(State &s, double a, double b)
    {
        s.c1 = false, s.c1_known = true;
        s.c3 = s.c2 = s.c0 = false;
        if (std::isnan(a) || std::isnan(b))
            s.c3 = s.c2 = s.c0 = true;
        else if (a < b)
            s.c0 = true;
        else if (a == b)
            s.c3 = true;
    }
    // FISTP under the RC field of the control word; out of range and NaN store the integer indefinite.
    static std::int64_t integer(const State &s, double v)
    {
        double r = v;
        switch ((s.control >> 10) & 3)
        {
        case 0: r = std::nearbyint(v); break; // host default rounding is to nearest even
        case 1: r = std::floor(v); break;
        case 2: r = std::ceil(v); break;
        case 3: r = std::trunc(v); break;
        }
        if (!(r >= -9223372036854775808.0 && r < 9223372036854775808.0))
            return std::numeric_limits<std::int64_t>::min();
        return static_cast<std::int64_t>(r);
    }
    std::size_t execute(State &s, const Instruction &i, std::size_t pc) const
    {
        const auto &op = i.op;
        auto set_zf = [&](std::uint64_t r, unsigned width) { s.zf = (r & mask(width)) == 0; };
        if (op.starts_with("j"))
        {
            if (i.target == SIZE_MAX)
                fail(i, "unknown label " + i.target_label);
            const auto carry = [&] {
                if (!s.cf_known)
                    fail(i, "CF read after an instruction whose CF is not modelled");
                return s.cf;
            };
            bool taken;
            if (op == "jmp")
                taken = true;
            else if (op == "je" || op == "jz")
                taken = s.zf;
            else if (op == "jne" || op == "jnz")
                taken = !s.zf;
            else if (op == "jc" || op == "jb" || op == "jnae")
                taken = carry();
            else if (op == "jnc" || op == "jae" || op == "jnb")
                taken = !carry();
            else if (op == "jbe" || op == "jna")
                taken = carry() || s.zf;
            else if (op == "ja" || op == "jnbe")
                taken = !carry() && !s.zf;
            else if (op == "jl" || op == "jle" || op == "jg" || op == "jge")
            {
                if (!s.less_known)
                    fail(i, "signed jump after an instruction other than CMP");
                taken = op == "jl" ? s.less : op == "jle" ? s.less || s.zf : op == "jg" ? !s.less && !s.zf : !s.less;
            }
            else
                fail(i, "conditional jump needs flags that are not modelled");
            return taken ? i.target : pc + 1;
        }
        if (op == "mov")
            write_int(s, i, i.a, read_int(s, i, i.b)), (void)width_of(i);
        else if (op == "movzx")
            write_int(s, i, i.a, read_int(s, i, i.b));
        else if (op == "movsx")
        {
            const unsigned bits = 8 * (i.b.width ? i.b.width : 1);
            const auto v = read_int(s, i, i.b);
            write_int(s, i, i.a, static_cast<std::uint64_t>(static_cast<std::int64_t>(v << (64 - bits)) >> (64 - bits)));
        }
        else if (op == "setl" || op == "setge")
        {
            if (i.a.kind != Kind::gpr || i.a.width != 1 || !s.less_known)
                fail(i, "SETL/SETGE needs an 8-bit register after CMP/TEST");
            write_int(s, i, i.a, (op == "setl") == s.less ? 1 : 0);
        }
        else if (op == "push" || op == "pop")
        {
            if (i.a.kind != Kind::gpr || i.a.width != 8)
                fail(i, "PUSH/POP of a 64-bit register only");
            if (op == "push")
            {
                s.gpr[4] -= 8;
                std::memcpy(reinterpret_cast<void *>(s.gpr[4]), &s.gpr[i.a.reg], 8);
            }
            else
            {
                std::memcpy(&s.gpr[i.a.reg], reinterpret_cast<const void *>(s.gpr[4]), 8);
                s.gpr[4] += 8;
            }
        }
        else if (op == "setz" || op == "sete" || op == "setnz" || op == "setne")
        {
            if (i.a.kind != Kind::gpr || i.a.width != 1)
                fail(i, "SETcc needs an 8-bit register");
            write_int(s, i, i.a, (op == "setz" || op == "sete") == s.zf ? 1 : 0);
        }
        else if (op == "cmove" || op == "cmovne")
        {
            const bool condition = op == "cmove" ? s.zf : !s.zf;
            write_int(s, i, i.a, condition ? read_int(s, i, i.b) : read_int(s, i, i.a)); // r32 always written
        }
        else if (op == "add" || op == "sub" || op == "and" || op == "or" || op == "xor" || op == "shr" ||
                 op == "shl" || op == "test" || op == "cmp")
        {
            const auto width = width_of(i);
            // XOR r,r / SUB r,r: zeroing idiom, the old value is not read.
            const bool zeroing = (op == "xor" || op == "sub") && i.a.kind == Kind::gpr && i.b.kind == Kind::gpr &&
                                 i.a.reg == i.b.reg && i.a.width == i.b.width && i.a.shift == i.b.shift;
            // SHR EAX/RAX by 8 or more shifts the unmodelled exception flags in AL out entirely.
            if (op == "shr" && s.al_unknown && i.a.kind == Kind::gpr && i.a.reg == 0 && i.a.width >= 4 &&
                i.b.kind == Kind::imm && i.b.value >= 8)
                s.al_unknown = false, s.gpr[0] &= ~std::uint64_t{0xff};
            const auto a = zeroing ? 0 : read_int(s, i, i.a), b = zeroing ? 0 : read_int(s, i, i.b);
            std::uint64_t r = 0;
            if (op == "add") r = a + b;
            else if (op == "sub" || op == "cmp") r = a - b;
            else if (op == "and" || op == "test") r = a & b;
            else if (op == "or") r = a | b;
            else if (op == "xor") r = a ^ b;
            else if (op == "shr") r = (a & mask(width)) >> (b & (width == 8 ? 63 : 31));
            else r = a << (b & (width == 8 ? 63 : 31));
            set_zf(r, width);
            const auto am = a & mask(width), bm = b & mask(width);
            s.less_known = op == "cmp" || op == "test" || op == "and" || op == "or" || op == "xor";
            if (op == "cmp")
            {
                const auto sign = [&](std::uint64_t v) {
                    const unsigned bits = 8 * width;
                    return bits == 64 ? static_cast<std::int64_t>(v) : static_cast<std::int64_t>(v << (64 - bits)) >> (64 - bits);
                };
                s.less = sign(am) < sign(bm);
            }
            else if (s.less_known) // logical ops clear OF: "less" is the sign of the result
                s.less = (r >> (8 * width - 1)) & 1u;
            if (op == "sub" || op == "cmp")
                s.cf = am < bm, s.cf_known = true;
            else if (op == "add")
                s.cf = ((am + bm) & mask(width)) < am, s.cf_known = true;
            else if (op == "shr" || op == "shl")
                s.cf_known = false;
            else
                s.cf = false, s.cf_known = true;
            if (op != "test" && op != "cmp")
                write_int(s, i, i.a, r);
        }
        else if (op == "imul" && i.a.kind == Kind::gpr && i.c.kind != Kind::none)
        {
            // IMUL r, r/m, imm: the low bits of a signed product equal those of the unsigned one
            // (the immediate is sign-extended first; flags not modelled).
            const auto width = i.a.width;
            const auto immediate = static_cast<std::uint64_t>(
                static_cast<std::int64_t>(read_int(s, i, i.c) << (64 - 8 * width)) >> (64 - 8 * width));
            write_int(s, i, i.a, read_int(s, i, i.b) * immediate);
            s.cf_known = false;
        }
        else if (op == "imul" && i.a.kind == Kind::gpr && i.c.kind == Kind::none)
        {
            write_int(s, i, i.a, read_int(s, i, i.a) * read_int(s, i, i.b)); // low bits; flags not modelled
            s.cf_known = false;
        }
        else if (op == "sar")
        {
            const auto width = width_of(i);
            const auto count = read_int(s, i, i.b) & (width == 8 ? 63 : 31);
            const auto value = static_cast<std::int64_t>(read_int(s, i, i.a) << (64 - 8 * width)) >> (64 - 8 * width);
            const auto r = static_cast<std::uint64_t>(value >> count);
            set_zf(r, width);
            s.cf_known = false;
            write_int(s, i, i.a, r);
        }
        else if (op == "movss")
        {
            if (i.a.kind != Kind::xmm0 || i.b.kind != Kind::mem || i.b.width != 4)
                fail(i, "only MOVSS XMM0,DWORD PTR [m] is modelled");
            s.xmm0 = static_cast<std::uint32_t>(read_int(s, i, i.b));
        }
        else if (op == "mul" && i.b.kind == Kind::none)
        {
            if (width_of_operand(i.a) != 4)
                fail(i, "only MUL r/m32 is modelled");
            const std::uint64_t product = (s.gpr[0] & 0xffffffffull) * (read_int(s, i, i.a) & 0xffffffffull);
            s.gpr[0] = product & 0xffffffffull; // EAX, EDX: 32-bit writes clear the upper halves
            s.gpr[2] = product >> 32;
            s.cf = (product >> 32) != 0, s.cf_known = true;
        }
        else if (op == "lea")
        {
            if (i.a.kind != Kind::gpr || i.b.kind != Kind::mem || i.b.reg == 16)
                fail(i, "only LEA r,[base+index*scale+disp] is modelled");
            write_int(s, i, i.a, reinterpret_cast<std::uint64_t>(address(s, i, i.b))); // flags unchanged
        }
        else if (op == "neg")
        {
            const auto r = 0 - read_int(s, i, i.a);
            set_zf(r, i.a.width);
            s.cf_known = false;
            write_int(s, i, i.a, r);
        }
        else if (op == "dec" || op == "inc")
        {
            const auto r = read_int(s, i, i.a) + (op == "inc" ? 1 : static_cast<std::uint64_t>(-1));
            set_zf(r, i.a.width);
            write_int(s, i, i.a, r);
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
                st(s, i, i.a.reg) = st(s, i, 0), s.c1 = false, s.c1_known = true;
            else if (i.a.kind == Kind::mem)
                store(s, i, i.a, st(s, i, 0));
            else
                fail(i, "unsupported FST(P) destination");
            if (op == "fstp")
                pop(s, i);
        }
        else if (op == "fistp")
        {
            if (i.a.kind != Kind::mem || i.a.width != 8)
                fail(i, "FISTP must store a QWORD");
            const auto v = integer(s, st(s, i, 0));
            if (double(v) != st(s, i, 0))
                s.sticky_known = false, s.c1_known = false; // inexact or invalid: flags not modelled
            std::memcpy(address(s, i, i.a), &v, 8);
            pop(s, i);
        }
        else if (op == "fxch")
            std::swap(st(s, i, 0), st(s, i, i.a.kind == Kind::st ? i.a.reg : 1)), s.c1 = false, s.c1_known = true;
        else if (op == "fchs")
            st(s, i, 0) = -st(s, i, 0), s.c1 = false, s.c1_known = true;
        else if (op == "fabs")
            st(s, i, 0) = std::fabs(st(s, i, 0)), s.c1 = false, s.c1_known = true;
        else if (op == "fild")
        {
            if (i.a.kind != Kind::mem || (i.a.width != 4 && i.a.width != 8))
                fail(i, "FILD needs a DWORD or QWORD");
            const auto raw = read_int(s, i, i.a);
            const auto value = i.a.width == 4 ? double(static_cast<std::int32_t>(raw)) : double(static_cast<std::int64_t>(raw));
            if (i.a.width == 8 && static_cast<std::int64_t>(value) != static_cast<std::int64_t>(raw))
                fail(i, "FILD QWORD outside the binary64 model");
            push(s, i, value);
        }
        else if (op == "fld1")
            push(s, i, 1.0);
        else if (op == "fninit")
        {
            s.depth = 0;
            s.control = 0x037f;
            s.sticky = 0;
            s.c0 = s.c1 = s.c2 = s.c3 = false;
            s.c1_known = s.sticky_known = true;
        }
        else if (op == "fnstenv" || op == "fstenv")
        {
            if (i.a.kind != Kind::mem)
                fail(i, "FNSTENV needs memory");
            std::array<std::uint8_t, 28> env{};
            const auto sw = status_word(s, i, false);
            const auto tw = tag_word(s);
            std::memcpy(env.data(), &s.control, 2);
            std::memcpy(env.data() + 4, &sw, 2);
            std::memcpy(env.data() + 8, &tw, 2);
            std::memcpy(address(s, i, i.a), env.data(), env.size());
            s.control |= 0x3f; // FNSTENV masks all exceptions afterwards
        }
        else if (op == "fldenv")
        {
            if (i.a.kind != Kind::mem)
                fail(i, "FLDENV needs memory");
            std::uint16_t cw, sw, tw;
            const auto *env = address(s, i, i.a);
            std::memcpy(&cw, env, 2);
            std::memcpy(&sw, env + 4, 2);
            std::memcpy(&tw, env + 8, 2);
            if (tw == 0xffff && ((sw >> 11) & 7) == 0)
                s.depth = 0; // an empty environment: whatever was on the stack is discarded
            else if (((sw >> 11) & 7) != ((8 - s.depth) & 7))
                fail(i, "FLDENV changes TOP: not modelled");
            else if ((tw & 0xffff) != tag_word(s))
                fail(i, "FLDENV tag word differs from the modelled stack");
            s.control = cw;
            s.sticky = static_cast<std::uint8_t>(sw & 0xff);
            s.c0 = sw >> 8 & 1, s.c1 = sw >> 9 & 1, s.c2 = sw >> 10 & 1, s.c3 = sw >> 14 & 1;
            s.c1_known = s.sticky_known = true;
        }
        else if ((op == "fsin" || op == "fcos") && s.transcendentals)
        {
            s.c1_known = false, s.sticky_known = false;
            const double x = st(s, i, 0);
            s.c2 = false;
            if (std::isnan(x))
                ; // propagates
            else if (std::isinf(x))
                st(s, i, 0) = std::numeric_limits<double>::quiet_NaN(); // invalid
            else if (std::fabs(x) >= 0x1p63)
                s.c2 = true; // out of range: operand unchanged
            else
                st(s, i, 0) = op == "fsin" ? s.transcendentals->sine(x) : s.transcendentals->cosine(x);
        }
        else if (op == "fprem")
        {
            // Exact truncated remainder of ST(0) by ST(1), completed in one step (C2 = 0). The low
            // quotient bits Q2/Q1/Q0 go to C0/C3/C1: fmod by 8*|d| is exact, the division by |d| of
            // that remainder (< 8) is truncated.
            const double x = st(s, i, 0), d = st(s, i, 1);
            if (!std::isfinite(x) || !std::isfinite(d) || d == 0.0)
                fail(i, "FPREM outside finite operands is not modelled");
            const auto q = static_cast<unsigned>(std::trunc(std::fabs(std::fmod(x, 8.0 * std::fabs(d))) / std::fabs(d))) & 7u;
            st(s, i, 0) = std::fmod(x, d);
            s.c2 = false, s.c0 = q >> 2 & 1u, s.c3 = q >> 1 & 1u, s.c1 = q & 1u, s.c1_known = true;
        }
        else if (op == "fxsave")
        {
            // FCW, FSW (with TOP), abridged tag byte (1 = valid, physical order); the rest of the
            // 512-byte image is not modelled and left untouched.
            auto *image = address(s, i, i.a);
            const auto sw = status_word(s, i, false);
            const unsigned top = (8 - s.depth) & 7;
            std::uint8_t tags = 0;
            for (unsigned k = 0; k < s.depth; ++k)
                tags = static_cast<std::uint8_t>(tags | 1u << ((top + k) & 7));
            std::memcpy(image, &s.control, 2);
            std::memcpy(image + 2, &sw, 2);
            image[4] = tags;
            image[5] = 0;
        }
        else if (op == "stmxcsr")
        {
            if (i.a.kind != Kind::mem || i.a.width != 4)
                fail(i, "STMXCSR needs a DWORD");
            write_int(s, i, i.a, s.mxcsr);
        }
        else if (op == "fnclex")
            s.sticky = 0, s.sticky_known = true;
        else if (op == "fisub" || op == "fisubr" || op == "fiadd" || op == "fimul" || op == "fidiv" || op == "fidivr")
        {
            require_arithmetic_control(s, i);
            s.c1_known = false, s.sticky_known = false;
            if (i.a.kind != Kind::mem || i.a.width != 4)
                fail(i, "integer arithmetic needs a DWORD");
            const double m = double(static_cast<std::int32_t>(read_int(s, i, i.a)));
            auto &d = st(s, i, 0);
            d = op == "fisub" ? d - m : op == "fisubr" ? m - d : op == "fiadd" ? d + m : op == "fimul" ? d * m
                : op == "fidiv" ? d / m : m / d;
        }
        else if (op == "fyl2x" || op == "f2xm1" || op == "fscale" || op == "frndint" || op == "fsin" || op == "fcos")
            fail(i, "transcendental x87 instruction: not modelled (decision A)");
        else if (op == "fmul" || op == "fmulp")
            arith(s, i, op == "fmulp", [](double x, double y) { return x * y; });
        else if (op == "fadd" || op == "faddp")
            arith(s, i, op == "faddp", [](double x, double y) { return x + y; });
        else if (op == "fsub" || op == "fsubp")
            arith(s, i, op == "fsubp", [](double x, double y) { return x - y; });
        else if (op == "fdiv" || op == "fdivp")
            arith(s, i, op == "fdivp", [](double x, double y) { return x / y; });
        else if (op == "fsubr" || op == "fsubrp")
            arith(s, i, op == "fsubrp", [](double x, double y) { return y - x; });
        else if (op == "fdivr" || op == "fdivrp")
            arith(s, i, op == "fdivrp", [](double x, double y) { return y / x; });
        else if (op == "fsqrt")
        {
            require_arithmetic_control(s, i);
            s.c1_known = false, s.sticky_known = false;
            st(s, i, 0) = std::sqrt(st(s, i, 0)); // correctly rounded, as FSQRT under PC53
        }
        else if (op == "fcompp")
        {
            if (i.a.kind != Kind::none)
                fail(i, "only FCOMPP without operands is modelled");
            compare(s, st(s, i, 0), st(s, i, 1));
            pop(s, i);
            pop(s, i);
        }
        else if (op == "fcom" || op == "fcomp")
        {
            compare(s, st(s, i, 0), i.a.kind == Kind::mem ? load(s, i, i.a) : st(s, i, i.a.kind == Kind::st ? i.a.reg : 1));
            if (op == "fcomp")
                pop(s, i);
        }
        else if (op == "fnstsw" || op == "fstsw")
        {
            if ((i.a.kind != Kind::gpr || i.a.reg != 0) && i.a.kind != Kind::mem)
                fail(i, "status word only to AX or memory");
            if (i.a.width != 2)
                fail(i, "status word is a WORD");
            const bool to_ax = i.a.kind == Kind::gpr;
            const auto sw = status_word(s, i, to_ax);
            write_int(s, i, i.a, sw);
            s.al_unknown = to_ax && !s.sticky_known;
        }
        else if (op == "fnstcw" || op == "fstcw")
            write_int(s, i, i.a, s.control);
        else if (op == "fldcw")
            s.control = static_cast<std::uint16_t>(read_int(s, i, i.a));
        else if (op == "fwait" || op == "wait")
        {
        }
        else
            fail(i, "instruction not implemented by the test interpreter");
        return pc + 1;
    }
};
class AsmProcedure::Session
{
    friend class AsmProcedure;
    State s_;

  public:
    Session()
    {
        s_.lenient_status = true;
    }
    unsigned depth() const noexcept
    {
        return s_.depth;
    }
    double st(unsigned k) const
    {
        if (k >= s_.depth)
            throw std::logic_error("Session::st: empty register");
        return s_.st[s_.depth - 1 - k];
    }
    std::uint16_t control() const noexcept
    {
        return s_.control;
    }
};
inline std::uint64_t AsmProcedure::run(Session &session, std::uint64_t rcx) const
{
    return run_in(session.s_, {rcx}, false);
}
inline std::uint64_t AsmProcedure::run(Session &session, std::initializer_list<std::uint64_t> arguments) const
{
    return run_in(session.s_, arguments, false);
}
} // namespace sgn::test::x87
