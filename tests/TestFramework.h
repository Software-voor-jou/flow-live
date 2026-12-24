#pragma once

#include <functional>
#include <iostream>
#include <string>
#include <vector>

/** Minimal test runner, so that phase 1 needs no extra dependency. */
namespace test
{

struct Case { std::string name; std::function<void()> run; };

inline std::vector<Case>& cases() { static std::vector<Case> c; return c; }
inline int& failures() { static int f = 0; return f; }

struct Register { Register (std::string n, std::function<void()> f) { cases().push_back ({ std::move (n), std::move (f) }); } };

template <typename Message>
void check (bool ok, const char* expression, const char* file, int line, const Message& message)
{
    if (ok) return;
    ++failures();
    std::cout << "    FAIL " << file << ':' << line << "  " << expression << "  " << message << '\n';
}

inline int runAll (const std::string& filter)
{
    int failedCases = 0, run = 0;

    for (const auto& c : cases())
    {
        if (c.name.find (filter) == std::string::npos) continue;
        const auto before = failures();
        std::cout << "  " << c.name << std::endl;
        c.run();
        ++run;
        failedCases += failures() > before ? 1 : 0;
    }

    std::cout << run - failedCases << " of " << run << " tests passed\n";
    return failedCases == 0 && run > 0 ? 0 : 1;
}

} // namespace test

#define TEST_CONCAT2(a, b) a##b
#define TEST_CONCAT(a, b) TEST_CONCAT2 (a, b)
#define TEST(name) \
    static void TEST_CONCAT (testBody, __LINE__) (); \
    static const test::Register TEST_CONCAT (testCase, __LINE__) (name, TEST_CONCAT (testBody, __LINE__)); \
    static void TEST_CONCAT (testBody, __LINE__) ()
#define CHECK(x) test::check (static_cast<bool> (x), #x, __FILE__, __LINE__, "")
#define CHECK_MSG(x, message) test::check (static_cast<bool> (x), #x, __FILE__, __LINE__, message)
