#pragma once

/**
 * \file test_assert.hpp
 * \brief Shared assertions for the basic_* test suites.
 *
 * Every failed assertion throws TestFailure, reported by the TestSuite runner as [FAIL].
 */

#include <common/test_log.hpp>
#include <common/test_runner.hpp>

#include <cstddef>
#include <exception>
#include <string>
#include <utility>

namespace basic_test
{

/** \brief Throws TestFailure(message) when the condition is false. */
inline void require(bool condition, const std::string &message)
{
    if (!condition)
        throw TestFailure(message);
}

template <typename T>
/** \brief Throws TestFailure(message) when the pointer is null. */
void requireNonNull(const T &pointer, const std::string &message)
{
    if (!pointer)
        throw TestFailure(message);
}

template <typename T, typename U>
/** \brief Throws TestFailure (message, expected and actual values) when actual != expected. */
void requireEqual(const T &actual, const U &expected, const std::string &message)
{
    if (!(actual == expected))
        throw TestFailure(message);
}

/** \brief Silent negative check : the callable must throw an Exception (std::exception by default) */
template <typename Exception = std::exception, typename Callable>
void expectThrows(Callable &&callable, const std::string &description)
{
    try
    {
        std::forward<Callable>(callable)();
    }
    catch (const Exception &)
    {
        return;
    }

    throw TestFailure("Expected exception was not thrown : " + description);
}

/** \brief Logged negative check : [PASS] description : correctly rejected (reason) */
template <typename Callable>
void expectException(Callable &&callable, const std::string &description)
{
    try
    {
        std::forward<Callable>(callable)();
    }
    catch (const std::exception &exception) // NOSONAR - any rejection is the expected outcome
    {
        log::pass(description + " : correctly rejected (" + exception.what() + ")");
        return;
    }
    catch (...) // NOSONAR - any rejection is the expected outcome
    {
        log::pass(description + " : correctly rejected with an unknown exception.");
        return;
    }

    throw TestFailure(description + " : expected an exception, but none was thrown.");
}

/** \brief Checks a response length and logs it : [INFO] description : N bytes. */
template <typename Container>
void expectResponseSize(const Container &response, std::size_t expectedSize, const std::string &description)
{
    require(response.size() == expectedSize, description + " : expected " + std::to_string(expectedSize) +
                                                 " bytes, received " + std::to_string(response.size()) + ".");

    log::info(description + " : " + std::to_string(response.size()) + " bytes.");
}

} // namespace basic_test
