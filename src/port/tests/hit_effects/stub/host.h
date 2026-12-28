// Stand-in for runtime/host/host.h in the hit effects check: guest memory is a plain buffer.
#pragma once
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <utility>
#include <vector>
namespace host {
extern uint8_t* ram;
inline void log(const char* f, ...) { va_list a; va_start(a, f); std::vfprintf(stderr, f, a); va_end(a); std::fputc('\n', stderr); }
inline std::vector<std::pair<uint32_t, uint32_t>> writes;   // what was written (physical address, bytes): gxmini decodes those textures again
inline void mark_ram_write(uint32_t at, uint32_t bytes) { if (writes.size() < 100000) writes.emplace_back(at & 0x3FFFFFFFu, bytes); }
}
