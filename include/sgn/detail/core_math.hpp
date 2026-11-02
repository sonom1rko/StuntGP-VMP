#pragma once

// NEW, porting macOS/Linux (Fase 2): correctly rounded binary64 functions from
// third_party/core-math (MIT), available in builds without MASM
// (SGN_SOURCE_X64_ASM off). They replace the x87 transcendental instructions,
// whose results depend on the CPU microcode (decision A, docs/PORTING-STATUS.md).
extern "C"
{
    double cr_pow(double x, double y);
    double cr_sin(double x);
    double cr_cos(double x);
}
