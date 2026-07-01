#include "TestHarness.hpp"

#include <iostream>
#include <stdexcept>
#include <utility>
#include <vector>

namespace test {
struct Case {
    std::string name;
    TestFn fn;
};

std::vector<Case>& registry();
}  // namespace test

TEST_CASE(harness_runs_registered_tests) {
    test::require(true, "harness should execute registered tests");
}

std::vector<test::Case>& test::registry() {
    static std::vector<Case> cases;
    return cases;
}

void test::registerTest(const std::string& name, TestFn fn) {
    registry().push_back(Case{name, std::move(fn)});
}

void test::require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

void test::requireEqual(const std::string& actual, const std::string& expected, const std::string& message) {
    if (actual != expected) {
        throw std::runtime_error(message + " expected=[" + expected + "] actual=[" + actual + "]");
    }
}

void test::requireContains(const std::string& haystack, const std::string& needle, const std::string& message) {
    if (haystack.find(needle) == std::string::npos) {
        throw std::runtime_error(message + " missing=[" + needle + "]");
    }
}

void test::requireNotContains(const std::string& haystack, const std::string& needle, const std::string& message) {
    if (haystack.find(needle) != std::string::npos) {
        throw std::runtime_error(message + " forbidden=[" + needle + "]");
    }
}

int main() {
    int failures = 0;
    for (const auto& testCase : test::registry()) {
        try {
            testCase.fn();
            std::cout << "[PASS] " << testCase.name << '\n';
        } catch (const std::exception& ex) {
            ++failures;
            std::cerr << "[FAIL] " << testCase.name << ": " << ex.what() << '\n';
        }
    }
    return failures == 0 ? 0 : 1;
}
