#pragma once

#include <functional>
#include <string>

namespace test {
using TestFn = std::function<void()>;

void registerTest(const std::string& name, TestFn fn);
void require(bool condition, const std::string& message);
void requireEqual(const std::string& actual, const std::string& expected, const std::string& message);
void requireContains(const std::string& haystack, const std::string& needle, const std::string& message);
void requireNotContains(const std::string& haystack, const std::string& needle, const std::string& message);
}  // namespace test

#define TEST_CASE(name)                                                                          \
    static void name();                                                                          \
    namespace {                                                                                  \
    const bool name##_registered = [] {                                                          \
        test::registerTest(#name, name);                                                         \
        return true;                                                                             \
    }();                                                                                         \
    }                                                                                             \
    static void name()
