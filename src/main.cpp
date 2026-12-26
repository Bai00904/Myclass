#include <windows.h>
#include <shellapi.h>

#include <string>
#include <vector>

#include "app/application.h"

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE /*previous*/, PWSTR /*command_line*/,
                    int /*show_command*/) {
  std::vector<std::wstring> arguments;
  int argument_count = 0;
  LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argument_count);
  if (argv != nullptr) {
    for (int i = 1; i < argument_count; ++i) {
      arguments.emplace_back(argv[i]);
    }
    LocalFree(argv);
  }
  cw::app::Application application(instance, std::move(arguments));
  return application.run();
}
