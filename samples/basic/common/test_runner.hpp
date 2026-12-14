#pragma once

/**
 * \file test_runner.hpp
 * \brief Minimal test runner shared by the basic_* test suites.
 *
 * Usage :
 *   basic_test::TestSuite suite("DUOX CRYPTO API");
 *   suite.add("ECC Sign OneShot", [&context] { ... });
 *   suite.addExpectingFailure("Invalid key number", [&context] { ... });
 *   return suite.run();
 *
 * Output:
 *   [RUN ] [TEST  3/12] ECC Sign OneShot
 *   [PASS] [TEST  3/12] ECC Sign OneShot (41 ms)
 *   [FAIL] [TEST  3/12] ECC Sign OneShot : <reason> (41 ms)
 *   [SKIP] [TEST  3/12] ECC Sign OneShot : <reason>
 *
 * followed by a generated summary; run() returns EXIT_SUCCESS / EXIT_FAILURE.
 */

#include <cstddef>
#include <functional>
#include <stdexcept>
#include <string>
#include <vector>

namespace basic_test
{

/** \brief Thrown by assertions when a check does not hold. */
class TestFailure : public std::runtime_error
{
  public:
    explicit TestFailure(const std::string &message) : std::runtime_error(message)
    {
    }
};

/** \brief Thrown by a test to report that it cannot run in the current environment. */
class TestSkipped : public std::runtime_error
{
  public:
    explicit TestSkipped(const std::string &message) : std::runtime_error(message)
    {
    }
};

/** \brief Optional callbacks around the tests of a TestSuite. */
struct TestHooks
{
    std::function<void()> beforeEach;
    std::function<void()> afterEach;

    /**
     * \brief Runs once after the last test and before the summary (e.g. card cleanup), even if a test failed.
     *
     * Its failure is reported in the summary and fails the run.
     */
    std::function<void()> afterAll;
};

/** \brief Outcome of a test. */
enum class TestStatus
{
    Passed,
    Failed,
    Skipped
};

/** \brief Result of an executed (or skipped) test, as reported in the summary. */
struct TestResult
{
    std::string name;
    TestStatus status;
    std::string message;
};

/** \brief Ordered list of named tests, executed and summarized by run(). */
class TestSuite
{
  public:
    explicit TestSuite(std::string name);

    /** \brief A test passes when the function returns normally. */
    void add(const std::string &name, std::function<void()> function);

    /**
     * \brief Negative test : passes only when the code under test throws.
     *
     * A TestFailure (failed check of the test itself) is reported as a failure, not as an expected rejection.
     */
    void addExpectingFailure(const std::string &name, std::function<void()> function);

    /** \brief Registered but never executed (e.g. disabled by configuration) : reported as [SKIP], hooks are not run. */
    void addSkipped(const std::string &name, const std::string &reason);

    /** \brief Installs the hooks run around each test and after the last one. */
    void setHooks(TestHooks hooks);

    /**
     * \brief When enabled, the first failure stops the run : remaining tests are reported as [SKIP].
     * Use it when tests share a hardware state that a failure may leave inconsistent.
     */
    void setStopOnFirstFailure(bool enabled);

    /** \brief Runs every registered test, prints the summary and returns the process exit code. */
    int run();

  private:
    struct TestCase
    {
        std::string name;
        std::function<void()> function;
        bool expectSuccess;
        std::string skipReason;
    };

    TestResult runOne(const TestCase &test, std::size_t index);
    void printSummary() const;

    std::string name_;
    std::vector<TestCase> tests_;
    std::vector<TestResult> results_;
    TestHooks hooks_;
    bool stopOnFirstFailure_ = false;
};

} // namespace basic_test
