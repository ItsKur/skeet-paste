#include <cstdio>
#include <fstream>
#include <iostream>
#include <string>
#if __has_include("skeet/rage/resolver_log.hpp")
#include "skeet/rage/resolver_log.hpp"
int main() {
    using namespace skeet::rage;
    ResolverLogEntry entry{};
    entry.stage = "CLASSIFY";
    entry.id = 17; entry.command = 123; entry.original_command = 120;
    entry.target = 4; entry.reason = 2;
    entry.origin = {10, 20, 30}; entry.actual_origin = {11, 22, 32};
    entry.has_origin = true; entry.has_direction = false;
    entry.resolver_index = 2; entry.resolver_attempt = 1;
    entry.record_tick = 98; entry.shot_tick = 103;
    auto line = format_resolver_log(entry);
    auto require = [&](bool value, const char* what) { if (!value) { std::cerr << what << '\n'; std::exit(1); } };
    require(line.find("CLASSIFY id=17") != std::string::npos, "stage/identity missing");
    require(line.find("reason=prediction_error") != std::string::npos, "reason missing");
    require(line.find("delta=1.000,2.000,2.000 dist=3.000") != std::string::npos, "origin mismatch not measured");
    require(line.find("origin_present=1 dir_present=0") != std::string::npos, "availability missing");
    require(line.find("resolver=2/1") != std::string::npos, "resolver snapshot missing");
    entry.has_origin = false;
    line = format_resolver_log(entry);
    require(line.find("dist=NA") != std::string::npos, "missing origin fabricated a delta");
    const char* path = "resolver-log-fixture.log";
    std::remove(path); std::remove("resolver-log-fixture.log.previous");
    require(append_resolver_log(entry, path, 1), "initial append failed");
    require(append_resolver_log(entry, path, 1), "rotation append failed");
    std::ifstream previous("resolver-log-fixture.log.previous");
    std::string saved((std::istreambuf_iterator<char>(previous)), {});
    require(saved == line, "rotation lost complete prior entry");
    std::ifstream current(path);
    std::string active((std::istreambuf_iterator<char>(current)), {});
    require(active == line, "active file differs from complete entry");
    require(!append_resolver_log(entry, "missing-directory/log"), "file error must fail safely");
    std::remove(path); std::remove("resolver-log-fixture.log.previous");
    std::cout << "resolver logger: identity, prediction delta, missing data, rotation and IO failure PASS\n";
}
#else
int main() { std::cerr << "FAIL: resolver diagnostic logger is not implemented\n"; return 1; }
#endif
