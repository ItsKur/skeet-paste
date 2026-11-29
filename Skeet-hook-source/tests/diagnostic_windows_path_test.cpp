#include "skeet/rage/resolver_diagnostics.hpp"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

int main() {
    namespace fs = std::filesystem;
    using namespace skeet::rage;
    fs::create_directories("diagnostic.path");
#ifdef _WIN32
    const char* path = "diagnostic.path\\trace";
#else
    const char* path = "diagnostic.path/trace";
#endif
    fs::remove(fs::path("diagnostic.path") / "trace-shots");
    diagnostic_start(path);
    diagnostic("FIRE", true, "id=1 orig_cmd=1 synthetic=1");
    diagnostic_flush();
    const auto health = diagnostic_health();
    diagnostic_stop();
    std::ifstream file(fs::path("diagnostic.path") / "trace-shots");
    const std::string text((std::istreambuf_iterator<char>(file)), {});
    if (text.find("] FIRE ") == std::string::npos || health.shot_failed || health.shot_written != 1) {
        std::cerr << "FAIL shot mirror path in dotted directory (native separators)\n";
        return 1;
    }
    std::cout << "PASS shot mirror path in dotted directory (native separators)\n";
}
