// A stand-in for melee_port.exe with the real updater in it: run.py updates it from a server on this computer.
//   melee_port.exe          a start: puts a ready release in and starts again; else prints its build and looks for one
//   CRASH in the environment: a build that ends before the launcher. FAKE_BUILD: the build number (as MELEE_BUILD).
#include <windows.h>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <string>
#include "../../runtime/online/update_files.h"
#include "../../runtime/online/updater.h"
namespace host {
void log(const char* f, ...) { va_list a; va_start(a, f); FILE* o = std::fopen("run.log", "a"); std::fprintf(o, "[%d] ", FAKE_BUILD); std::vfprintf(o, f, a); std::fputc('\n', o); std::fclose(o); va_end(a); }
void log_flush() {}
}
int main() {
  if (online::update::at_start(FAKE_BUILD)) return 0;
  host::log("started");
  if (std::getenv("CRASH") && std::atoi(std::getenv("CRASH")) == FAKE_BUILD) return 3;
  wchar_t name[1024]; GetModuleFileNameW(nullptr, name, 1024);
  int pieces = 0; const char* most = std::getenv("PIECES");
  online::update::look(std::filesystem::path(name).parent_path(), FAKE_BUILD, std::getenv("UPDATES"), [&] { return most && ++pieces > std::atoi(most); }, [](const std::string& s) { host::log("%s", s.c_str()); });
  online::update::launcher_closed();
  return 0;
}
