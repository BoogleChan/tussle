// Stand-in for runtime/ppc/ppc.h in the hit effects check.
#pragma once
#include <cstdint>
namespace ppc { constexpr uint32_t RAM_SIZE = 0x03000000u, LAUNCHER_RAM_END = 0x0B200000u; }   // (the real one ends at 0x07000000; Native's area at 0x0B200000)
