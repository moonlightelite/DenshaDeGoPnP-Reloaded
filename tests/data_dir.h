#pragma once
// The original game's data directory for the tests that read it.
// Resolution order: the DGF_DATA_DIR environment variable, then the older
// DGF_DATA spelling, then ./Data, ../Data and ../../Data relative to the
// test's working directory (ctest runs each test from the build tree).
// An empty result means no data directory was found; the test then reports
// its data-dependent checks as skipped or failing.
#include <cstdlib>
#include <filesystem>
#include <string>
namespace dgf_test {
inline std::string dataDir() {
    for (const char* name : {"DGF_DATA_DIR", "DGF_DATA"}) {
        if (const char* env = std::getenv(name)) return env;
    }
    for (const char* rel : {"Data", "../Data", "../../Data"}) {
        if (std::filesystem::exists(rel)) return rel;
    }
    return "";
}
}  // namespace dgf_test
