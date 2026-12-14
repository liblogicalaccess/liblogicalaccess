#pragma once

/**
 * \file test_log.hpp
 * \brief Shared logging for the basic_* test suites.
 *
 * Every tagged line has the form:
 *     [HH:MM:SS.mmm] [TAG ] message
 * The timestamp is enabled by default. It can be disabled for every suite with DEFAULT_TIMESTAMPS,
 * without recompiling with LLA_TEST_LOG_TIMESTAMPS=0, or at runtime with basic_test::log::setTimestamps(false).
 *
 * Everything is written to stdout so that redirected output keeps its order.
 */

#include <cstddef>
#include <exception>
#include <sstream>
#include <string>
#include <utility>

namespace basic_test
{
namespace log
{

// ----------------------------------------
// Configuration
// ----------------------------------------

/**
 * \brief Default state of the [HH:MM:SS.mmm] prefix, for every suite.
 *
 * Change it here to switch timestamps on / off globally, or override it without recompiling with the
 * LLA_TEST_LOG_TIMESTAMPS environment variable (0 / off / false / no, or 1 / on / true / yes).
 */
constexpr bool DEFAULT_TIMESTAMPS = true;

constexpr char TIMESTAMPS_ENVIRONMENT_VARIABLE[] = "LLA_TEST_LOG_TIMESTAMPS";

/**
 * \brief Enables or disables the [HH:MM:SS.mmm] prefix of tagged lines at runtime.
 *
 * Initial state : LLA_TEST_LOG_TIMESTAMPS if set to a recognized value, DEFAULT_TIMESTAMPS otherwise.
 */
void setTimestamps(bool enabled);
/** \brief Returns true when tagged lines are timestamped. */
bool timestampsEnabled();

// ----------------------------------------
// Structure
// ----------------------------------------

/**
 * \brief Prints the suite banner followed by the launch date/time (once, at program start) :
 * \code
 * ==============================================
 * TITLE
 * ==============================================
 * Started : 2026-12-10 16:31:54
 * \endcode
 */
void banner(const std::string &title);

/**
 * \brief Prints a framed section title (preceded by an empty line, except right after a RUN line) :
 * \code
 * ==============================================
 * TITLE
 * ==============================================
 * \endcode
 */
void section(const std::string &title);

/** \brief Prints a single horizontal rule (same width as section()). */
void rule();

/** \brief Prints a raw line without tag nor timestamp (banners, dumps, menus). */
void plain(const std::string &message);

/** \brief Prints an empty line. */
void blank();

// ----------------------------------------
// Tagged messages
// ----------------------------------------

/** \brief [INFO] : neutral information. */
void info(const std::string &message);

/** \brief [ OK ] : setup / precondition completed (reader connected, SAM configured, card prepared...). */
void ok(const std::string &message);

/** \brief [PASS] : a check or a test passed. */
void pass(const std::string &message);
/** \brief [WARN] : unexpected but non-fatal situation. */
void warn(const std::string &message);
/** \brief [SKIP] : check or test not executed. */
void skip(const std::string &message);

/** \brief Failure of a test or of a traced operation. */
void fail(const std::string &message);
void fail(const std::string &operation, const std::string &message);

/** \brief Problem outside a test (reader, card detection, setup...). */
void error(const std::string &message);

/** \brief Suite-specific context tag, e.g. tagged("CERTIFICATE", "..."). */
void tagged(const std::string &tag, const std::string &message);

// ----------------------------------------
// Progress
// ----------------------------------------

/** \brief Returns "[LABEL  3/12]" : the index is left-padded to the width of the total so that counters stay aligned. */
std::string counter(const std::string &label, std::size_t current, std::size_t total);

/**
 * \brief Test start line, separated from the previous test by two empty lines :
 * [RUN ] [TEST  3/12] name
 */
void run(const std::string &label);

/**
 * \brief Sequential scenario step (steps depend on each other, unlike runner tests) :
 * [STEP 1/7] message
 */
void step(std::size_t current, std::size_t total, const std::string &message);

// ----------------------------------------
// Interaction
// ----------------------------------------

/** \brief Prints a question without newline and flushes, so that the answer is typed on the same line. */
void prompt(const std::string &question);

// ----------------------------------------
// Key / value fields
// ----------------------------------------

constexpr int FIELD_WIDTH = 20;

/** \brief [INFO] name                 : value   (name padded to FIELD_WIDTH, longer names are not truncated) */
void field(const std::string &name, const std::string &value);

inline void field(const std::string &name, const char *value)
{
    field(name, std::string(value));
}

inline void field(const std::string &name, bool value)
{
    field(name, std::string(value ? "true" : "false"));
}

template <typename T>
void field(const std::string &name, const T &value)
{
    std::ostringstream stream;
    stream << value;
    field(name, stream.str());
}

/** \brief [TAG] name                  : value */
void taggedField(const std::string &tag, const std::string &name, const std::string &value);

inline void taggedField(const std::string &tag, const std::string &name, const char *value)
{
    taggedField(tag, name, std::string(value));
}

inline void taggedField(const std::string &tag, const std::string &name, bool value)
{
    taggedField(tag, name, std::string(value ? "true" : "false"));
}

template <typename T>
void taggedField(const std::string &tag, const std::string &name, const T &value)
{
    std::ostringstream stream;
    stream << value;
    taggedField(tag, name, stream.str());
}

// ----------------------------------------
// Operation tracing
// ----------------------------------------

/**
 * \brief [INFO] START : name
 * [ OK ] DONE  : name        or        [FAIL] name : reason   (exception rethrown)
 */
template <typename Function>
void traceOperation(const std::string &name, Function &&function)
{
    info("START : " + name);

    try
    {
        std::forward<Function>(function)();
        ok("DONE  : " + name);
    }
    catch (const std::exception &exception) // NOSONAR - log the failure, then rethrow
    {
        fail(name, exception.what());
        throw;
    }
    catch (...) // NOSONAR - log the failure, then rethrow
    {
        fail(name, "Unknown exception.");
        throw;
    }
}

} // namespace log
} // namespace basic_test
