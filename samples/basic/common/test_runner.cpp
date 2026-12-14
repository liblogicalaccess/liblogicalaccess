/**
 * \file test_runner.cpp
 * \brief Implementation of the shared test runner (see test_runner.hpp).
 */

#include <common/test_runner.hpp>

#include <common/test_log.hpp>

#include <chrono>
#include <cstdlib>
#include <utility>

namespace basic_test
{

namespace
{

// [TEST  1/50]
std::string progress(std::size_t index, std::size_t total)
{
    return log::counter("TEST", index + 1, total) + " ";
}

std::string duration(std::chrono::steady_clock::time_point start)
{
    const auto elapsed =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start);

    return " (" + std::to_string(elapsed.count()) + " ms)";
}

// Runs a hook and returns its failure reason (empty when the hook succeeded or is not set)
std::string runHook(const std::function<void()> &hook, const char *hookName)
{
    if (!hook)
        return {};

    std::string failure;

    try
    {
        hook();
    }
    catch (const std::exception &exception) // NOSONAR - a hook failure is reported, never propagated
    {
        failure = exception.what();
    }
    catch (...) // NOSONAR - a hook failure is reported, never propagated
    {
        failure = "unknown exception";
    }

    if (!failure.empty())
        log::error(std::string(hookName) + " hook failed : " + failure);

    return failure;
}

} // namespace

TestSuite::TestSuite(std::string name) : name_(std::move(name))
{
}

void TestSuite::add(const std::string &name, std::function<void()> function)
{
    tests_.push_back({name, std::move(function), true, {}});
}

void TestSuite::addExpectingFailure(const std::string &name, std::function<void()> function)
{
    tests_.push_back({name, std::move(function), false, {}});
}

void TestSuite::addSkipped(const std::string &name, const std::string &reason)
{
    tests_.push_back({name, nullptr, true, reason});
}

void TestSuite::setHooks(TestHooks hooks)
{
    hooks_ = std::move(hooks);
}

void TestSuite::setStopOnFirstFailure(bool enabled)
{
    stopOnFirstFailure_ = enabled;
}

TestResult TestSuite::runOne(const TestCase &test, std::size_t index)
{
    const std::string label = progress(index, tests_.size()) + test.name;

    if (!test.function)
    {
        log::blank();
        log::blank();
        log::skip(label + " : " + test.skipReason);
        return {test.name, TestStatus::Skipped, test.skipReason};
    }

    log::run(label);

    runHook(hooks_.beforeEach, "beforeEach");

    const auto start = std::chrono::steady_clock::now();
    TestResult result{test.name, TestStatus::Passed, {}};

    try
    {
        test.function();

        if (!test.expectSuccess)
        {
            result = {test.name, TestStatus::Failed, "expected an exception, but none was thrown"};
            log::fail(label, result.message + duration(start));
        }
        else
        {
            log::pass(label + duration(start));
        }
    }
    catch (const TestSkipped &exception)
    {
        result = {test.name, TestStatus::Skipped, exception.what()};
        log::skip(label + " : " + result.message);
    }
    catch (const TestFailure &exception)
    {
        // A failed check of the test itself is never an expected rejection (only the code under test can reject)
        result = {test.name, TestStatus::Failed, exception.what()};
        log::fail(label, result.message + duration(start));
    }
    catch (const std::exception &exception) // NOSONAR - the runner records any failure as a failed test
    {
        if (test.expectSuccess)
        {
            result = {test.name, TestStatus::Failed, std::string("unexpected exception : ") + exception.what()};
            log::fail(label, result.message + duration(start));
        }
        else
        {
            log::pass(label + " (rejected as expected : " + exception.what() + ")" + duration(start));
        }
    }
    catch (...) // NOSONAR - the runner records any failure as a failed test
    {
        if (test.expectSuccess)
        {
            result = {test.name, TestStatus::Failed, "unknown exception"};
            log::fail(label, result.message + duration(start));
        }
        else
        {
            log::pass(label + " (rejected as expected : unknown exception)" + duration(start));
        }
    }

    runHook(hooks_.afterEach, "afterEach");

    return result;
}

int TestSuite::run()
{
    results_.clear();

    bool stopped = false;

    for (std::size_t index = 0; index < tests_.size(); ++index)
    {
        if (stopped)
        {
            const std::string reason = "not executed, a previous test failed";
            log::skip(progress(index, tests_.size()) + tests_[index].name + " : " + reason);
            results_.push_back({tests_[index].name, TestStatus::Skipped, reason});
            continue;
        }

        results_.push_back(runOne(tests_[index], index));

        if (stopOnFirstFailure_ && results_.back().status == TestStatus::Failed)
        {
            stopped = true;
            log::blank();
            log::blank();
        }
    }

    if (hooks_.afterAll)
    {
        log::blank();
        log::blank();
        // The afterAll hook typically restores the card (test application cleanup) :
        // its failure fails the run, even if every test passed
        const std::string failure = runHook(hooks_.afterAll, "afterAll");

        if (!failure.empty())
            results_.push_back({"afterAll hook (cleanup)", TestStatus::Failed, failure});
    }

    printSummary();

    for (const TestResult &result : results_)
    {
        if (result.status == TestStatus::Failed)
            return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}

void TestSuite::printSummary() const
{
    std::size_t passed  = 0U;
    std::size_t failed  = 0U;
    std::size_t skipped = 0U;

    for (const TestResult &result : results_)
    {
        switch (result.status)
        {
        case TestStatus::Passed: ++passed; break;
        case TestStatus::Failed: ++failed; break;
        case TestStatus::Skipped: ++skipped; break;
        }
    }

    log::section("SUMMARY : " + name_);
    log::plain("Passed  : " + std::to_string(passed));
    log::plain("Skipped : " + std::to_string(skipped));
    log::plain("Failed  : " + std::to_string(failed));

    for (const TestResult &result : results_)
    {
        if (result.status == TestStatus::Failed)
            log::plain("  - " + result.name + " : " + result.message);
    }

    log::rule();
    log::plain(failed == 0 ? "RESULT : PASSED" : "RESULT : FAILED");
}

} // namespace basic_test
