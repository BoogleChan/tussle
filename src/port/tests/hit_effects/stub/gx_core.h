// Stand-in for runtime/gx/gx_core.h in the hit effects check: the canvas's FIFO is kept here.
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>
namespace gx {
extern std::vector<uint8_t> g_fifo;
inline void write_fifo_bytes(const uint8_t* p, size_t n) { g_fifo.insert(g_fifo.end(), p, p + n); }
}
