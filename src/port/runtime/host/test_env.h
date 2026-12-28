// Diagnostic environment overrides (MELEE_TEST_*), read in one place.
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <cstdlib>
namespace host::test_env {
inline const char* getenv(const char* name) { return std::getenv(name); }
}  // namespace host::test_env
