// Test runner: runs every registered TEST_CASE (optionally filtered).
//
//   unit_tests                 run everything
//   unit_tests itch            run tests whose "suite.name" contains "itch"
//   unit_tests --list          list tests
//
// One line per test, "  suite.name ... ok (1.23 ms)", "skipped (reason)" or
// "FAILED" after the failure lines, then "N/M tests passed". Exit status: 0
// when nothing failed, 1 on a failure, 2 when the filter matched nothing.
// test/framework/run_python.py reports the Python tests the same way.

#include "test/framework/test.hpp"

#include <chrono>
#include <cstring>
#include <exception>
#include <format>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace testfw {

namespace {

struct TestCase {
    std::string full_name;
    TestFn fn;
};

std::vector<TestCase>& registry() {
    static std::vector<TestCase> tests;
    return tests;
}

int current_failures = 0;

}  // namespace

bool register_test(const char* file, const char* name, TestFn fn) {
    std::string_view suite = file;
    for (const std::string_view root : {"test/exsim/", "test/integration/"}) {
        if (const std::size_t at = suite.find(root); at != std::string_view::npos) {
            suite.remove_prefix(at + root.size());
            break;
        }
    }
    if (suite.ends_with("_tests.cpp")) suite.remove_suffix(std::string_view("_tests.cpp").size());
    registry().push_back({std::string(suite) + "." + name, fn});
    return true;
}

void report_failure(const char* file, int line, const std::string& message) {
    ++current_failures;
    std::cout << "\n    " << file << ":" << line << ": " << message;
}

}  // namespace testfw

int main(int argc, char** argv) {
    std::string filter;
    bool list_only = false;
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--list") == 0) {
            list_only = true;
        } else {
            filter = argv[i];
        }
    }

    int run = 0;
    int skipped = 0;
    std::vector<std::string> failed_names;
    for (const auto& test : testfw::registry()) {
        if (!filter.empty() && test.full_name.find(filter) == std::string::npos) continue;
        if (list_only) {
            std::cout << test.full_name << "\n";
            continue;
        }

        ++run;
        testfw::current_failures = 0;
        std::string skip_reason;
        bool skip = false;
        std::cout << "  " << test.full_name << " ... " << std::flush;
        const auto start = std::chrono::steady_clock::now();
        try {
            test.fn();
        } catch (const testfw::AbortTest&) {
        } catch (const testfw::SkipTest& skipped_test) {
            skip = true;
            skip_reason = skipped_test.reason;
        } catch (const std::exception& error) {
            testfw::report_failure(__FILE__, __LINE__, std::string("uncaught exception: ") + error.what());
        } catch (...) {
            testfw::report_failure(__FILE__, __LINE__, "uncaught non-std exception");
        }
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();

        if (testfw::current_failures != 0) {
            failed_names.push_back(test.full_name);
            std::cout << "\n  FAILED " << test.full_name << "\n";
        } else if (skip) {
            ++skipped;
            std::cout << "skipped (" << skip_reason << ")\n";
        } else {
            std::cout << std::format("ok ({:.2f} ms)\n", ms);
        }
    }

    if (list_only) return 0;
    if (run == 0) {
        std::cerr << "No tests matched filter: " << filter << "\n";
        return 2;
    }
    const int failed = static_cast<int>(failed_names.size());
    std::cout << "\n" << run - failed - skipped << "/" << run << " tests passed";
    if (skipped != 0) std::cout << ", " << skipped << " skipped";
    std::cout << "\n";
    for (const auto& name : failed_names) std::cout << "  FAILED: " << name << "\n";
    return failed == 0 ? 0 : 1;
}
