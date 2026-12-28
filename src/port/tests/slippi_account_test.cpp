// Logging out of Slippi in this game holds, in later runs too, until the player logs in again; the Launcher's user.json is
// never touched. Built and run by netplay_check.sh.
// SPDX-License-Identifier: GPL-2.0-or-later
#include "slippi_account.h"
#include "slippi_net.h"
#include "slippi_online.h"
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <thread>

static int g_failed = 0;
static void check(bool ok, const char* what) {
  if (!ok) { std::printf("FAIL: %s\n", what); ++g_failed; }
}
static std::string whole(const std::filesystem::path& p) {
  std::ifstream f(p, std::ios::binary);
  return std::string((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

int main() {
  namespace fs = std::filesystem;
  namespace on = slippi::online;
  const fs::path dir = fs::temp_directory_path() / ("slippi_account_test_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  fs::create_directories(dir);
  const std::string account = R"({"uid":"u1","playKey":"k1","displayName":"Plum","connectCode":"PLUM#123","latestVersion":"3.0.0"})";
  std::ofstream(dir / "user.json", std::ios::binary) << account;
  {
    slippi::User u(dir.string());
    check(u.IsLoggedIn(), "in from the file");
    u.LogOut();
    check(!u.IsLoggedIn() && !u.AttemptLogin() && !u.IsLoggedIn() && u.GetUserInfo().uid.empty(), "a log-out holds when the menu asks again");
  }
  {
    slippi::User u(dir.string());
    check(!u.IsLoggedIn(), "and in the next run");
    check(u.AttemptLogin(true) && u.IsLoggedIn(), "Log in takes the account again");
  }
  { slippi::User u(dir.string()); check(u.IsLoggedIn(), "which holds too"); }

  on::config().user_dir = dir.string();
  on::init();
  check(on::account_now().in && on::account_now().code == "PLUM#123" && on::account_now().name == "Plum", "the page's account");
  check(on::account_looked() == -1, "not looking");
  on::account_log_out();
  check(!on::account_now().in, "out");
  on::account_look();
  int looked = 0;
  for (int i = 0; i < 500 && (looked = on::account_looked()) == 0; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
  check(looked == 1 && on::account_now().in && on::account_looked() == -1, "looked for and taken, told once");
  check(whole(dir / "user.json") == account, "user.json is as it was");
  on::shutdown();
  std::error_code ec;
  fs::remove_all(dir, ec);
  std::printf(g_failed ? "%d failed\n" : "account: all checks passed\n", g_failed);
  return g_failed ? 1 : 0;
}
