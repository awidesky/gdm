/*
 * Path resolution smoke test.
 *
 * Covers glutil::pathResolve() success and failure for each branch of its
 * lookup strategy.
 *
 * Resolve strategy (in order, first hit wins):
 *   1. If the path is absolute, use it as-is and only check existence.
 *   2. Otherwise, try the path as relative to each base:
 *        a. the current working directory
 *        b. the directory containing the running executable
 *        c. the compile-time PROJECT_ROOT
 *   The first base where the path exists is used; the result is the
 *   weakly-canonicalized full path. If none exists, resolution fails.
 */

#include <filesystem>
#include <iostream>
#include <string>

#include <glutil/path.hpp>
#include "config.hpp"

namespace fs = std::filesystem;

static std::string findExistingFile(const fs::path& dir) {
    std::error_code ec;
    if (!fs::exists(dir, ec) || !fs::is_directory(dir, ec))
        return {};

    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        if (ec) return {};
        if (entry.is_regular_file(ec)) return entry.path().lexically_relative(dir).string();
    }
    return {};
}

static int failures = 0;
static int skipped = 0;

static void printResult(const std::string& title, const std::string& testPath, bool expectedSuccess) {
    const glutil::PathResolveResult r = glutil::pathResolve(testPath);

    std::cout << "==============================\n"
              << title << '\n'
              << "success       : " << std::boolalpha << r.success << '\n'
              << "original path : " << testPath << '\n'
              << "resolved path : " << r.resolvedPath << '\n'
              << "message : \n" << r.message << '\n';

    if (r.success != expectedSuccess) {
        ++failures;
        std::cerr << "[FAIL] " << title << ": expected success=" << std::boolalpha << expectedSuccess << " got " << r.success << '\n';
    } else {
        std::cout << "[OK] " << title << '\n';
    }
}

int main() {

    fs::path cwd = fs::current_path();
    std::cout 
        << "Current Directory        : " << cwd << '\n'
        << "PROJECT_ROOT             : " << glutil::PROJECT_ROOT << '\n'
        << "getProjectRootDirectory(): " << glutil::getProjectRootDirectory() << '\n'
        << "TEST_ASSET_DIR           : " << glutil::TEST_ASSET_DIR << '\n'
        << "testAssetDir()           : " << glutil::testAssetDir() << '\n'
        << "EXAMPLE_ASSET_DIR        : " << glutil::EXAMPLE_ASSET_DIR << '\n'
        << "exampleAssetDir()        : " << glutil::exampleAssetDir() << '\n'
        << "getExecutableDirectory() : " << glutil::getExecutableDirectory() << '\n';

    // 1. Absolute path success
    printResult("1. Absolute path success", 
#ifdef _WIN32
        "C:\\Windows\\System32\\curl.exe"
#else
        "/usr/bin/curl"
#endif
    , true);

    // 2. Absolute path fail
    printResult("2. Absolute path fail", 
#ifdef _WIN32
        "C:\\Windows\\System32\\asdfqwer.exe"
#else
        "/usr/bin/asdfqwer"
#endif
    , false);

    // 3. Relative path(working directory) success
    printResult("3. Relative path success", findExistingFile(fs::current_path()), true);
    
    // 4. Relative path(working dir) fail
    printResult("4. Relative path fail", findExistingFile(fs::current_path()) + "asdfasdf.qwer", false);

    // 5. Executable directory
    printResult("5. Executable directory branch success",
#ifdef _WIN32
        "glutil_pathResolveTest.exe"
#else
        "glutil_pathResolveTest"
#endif
    , true);

    // 6. PROJECT_ROOT: testable only where the build machine's source tree exists (not in a relocated
    //    binary), and the file is not in the working/executable dir, which are searched first.
    std::error_code ec;
    const char* skipReason =
        !fs::exists(glutil::getProjectRootDirectory() / "CMakeLists.txt", ec) ? "PROJECT_ROOT does not exist on this machine"
        : fs::exists(cwd / "CMakeLists.txt", ec) || fs::exists(glutil::getExecutableDirectory() / "CMakeLists.txt", ec)
            ? "CMakeLists.txt in the working or executable dir is found first"
            : nullptr;
    if (skipReason) {
        ++skipped;
        std::cout << "==============================\n[SKIP] 6. PROJECT_ROOT branch: " << skipReason << '\n';
    } else {
        printResult("6. PROJECT_ROOT branch success", "CMakeLists.txt", true);
    }

    if (failures > 0) {
        std::cerr << "\n[SUMMARY] " << failures << " test(s) FAILED\n";
    } else {
        std::cout << "\n[SUMMARY] All tests PASSED" << (skipped ? " (" + std::to_string(skipped) + " skipped)" : "") << '\n';
    }
    return failures > 0 ? 1 : 0;
}