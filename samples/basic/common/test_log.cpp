/**
 * \file test_log.cpp
 * \brief Implementation of the shared test logging (see test_log.hpp).
 */

#include <common/test_log.hpp>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <iomanip>
#include <iostream>

namespace basic_test
{
namespace log
{

namespace
{

constexpr const char *RULE = "==============================================";

// 1 / 0, on / off, true / false, yes / no (case-insensitive). Anything else (or unset) : DEFAULT_TIMESTAMPS.
bool initialTimestamps()
{
    const char *value = std::getenv(TIMESTAMPS_ENVIRONMENT_VARIABLE); // NOSONAR - read-only access to the process environment

    if (value == nullptr)
        return DEFAULT_TIMESTAMPS;

    std::string text(value);
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char character) { return static_cast<char>(std::tolower(character)); });

    if (text == "1" || text == "on" || text == "true" || text == "yes")
        return true;

    if (text == "0" || text == "off" || text == "false" || text == "no")
        return false;

    return DEFAULT_TIMESTAMPS;
}

// Function-local static : initialized on first use, independently of the static initialization order
bool &timestampsFlag()
{
    static bool enabled = initialTimestamps();
    return enabled;
}

// Set right after a RUN line so that the next section() is glued to it.
bool g_afterRun = false;

std::string currentDateTime()
{
    const std::time_t time = std::time(nullptr);
    std::tm timeInfo{};

#ifdef _WIN32
    localtime_s(&timeInfo, &time);
#else
    localtime_r(&time, &timeInfo);
#endif

    std::ostringstream stream;
    stream << std::put_time(&timeInfo, "%Y-%m-%d %H:%M:%S");
    return stream.str();
}

std::string currentTimestamp()
{
    const auto now          = std::chrono::system_clock::now();
    const std::time_t time  = std::chrono::system_clock::to_time_t(now);
    const auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()) % 1000;

    std::tm timeInfo{};

#ifdef _WIN32
    localtime_s(&timeInfo, &time);
#else
    localtime_r(&time, &timeInfo);
#endif

    std::ostringstream stream;
    stream << std::put_time(&timeInfo, "%H:%M:%S") << '.' << std::setfill('0') << std::setw(3)
           << milliseconds.count();

    return stream.str();
}

void write(const std::string &tag, const std::string &message, bool flush = false)
{
    g_afterRun = false;

    if (timestampsEnabled())
        std::cout << '[' << currentTimestamp() << "] ";

    std::cout << '[' << tag << "] " << message << '\n';

    if (flush)
        std::cout.flush();
}

} // namespace

void setTimestamps(bool enabled)
{
    timestampsFlag() = enabled;
}

bool timestampsEnabled()
{
    return timestampsFlag();
}

void banner(const std::string &title)
{
    g_afterRun = false;
    std::cout << RULE << '\n' << title << '\n' << RULE << '\n';
    std::cout << "Started : " << currentDateTime() << '\n';
}

void section(const std::string &title)
{
    if (!g_afterRun)
        std::cout << '\n';

    g_afterRun = false;
    std::cout << RULE << '\n' << title << '\n' << RULE << '\n';
}

void rule()
{
    g_afterRun = false;
    std::cout << RULE << '\n';
}

void plain(const std::string &message)
{
    g_afterRun = false;
    std::cout << message << '\n';
}

void blank()
{
    g_afterRun = false;
    std::cout << '\n';
}

void info(const std::string &message)
{
    write("INFO", message);
}

void ok(const std::string &message)
{
    write(" OK ", message);
}

void pass(const std::string &message)
{
    write("PASS", message);
}

void warn(const std::string &message)
{
    write("WARN", message);
}

void skip(const std::string &message)
{
    write("SKIP", message);
}

void fail(const std::string &message)
{
    write("FAIL", message, true);
}

void fail(const std::string &operation, const std::string &message)
{
    write("FAIL", operation + " : " + message, true);
}

void error(const std::string &message)
{
    write("ERROR", message, true);
}

void tagged(const std::string &tag, const std::string &message)
{
    write(tag, message);
}

std::string counter(const std::string &label, std::size_t current, std::size_t total)
{
    const std::string totalText = std::to_string(total);
    std::string currentText     = std::to_string(current);

    if (currentText.size() < totalText.size())
        currentText.insert(0, totalText.size() - currentText.size(), ' ');

    return "[" + label + " " + currentText + "/" + totalText + "]";
}

void run(const std::string &label)
{
    std::cout << "\n\n";
    write("RUN ", label);
    g_afterRun = true;
}

void step(std::size_t current, std::size_t total, const std::string &message)
{
    g_afterRun = false;
    std::cout << '\n';

    if (timestampsEnabled())
        std::cout << '[' << currentTimestamp() << "] ";

    std::cout << counter("STEP", current, total) << ' ' << message << '\n';
}

void prompt(const std::string &question)
{
    std::cout << question << std::flush;
}

namespace
{

std::string formatField(const std::string &name, const std::string &value)
{
    std::ostringstream stream;
    stream << std::left << std::setw(FIELD_WIDTH) << name << " : " << value;
    return stream.str();
}

} // namespace

void field(const std::string &name, const std::string &value)
{
    info(formatField(name, value));
}

void taggedField(const std::string &tag, const std::string &name, const std::string &value)
{
    tagged(tag, formatField(name, value));
}

} // namespace log
} // namespace basic_test
