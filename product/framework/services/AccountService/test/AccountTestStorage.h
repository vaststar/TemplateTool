#pragma once

#include <catch2/catch_test_macros.hpp>

#include <cstdlib>
#include <filesystem>
#include <optional>
#include <random>
#include <string>

namespace ucf::service::test {

struct TemporaryDirectory
{
    const std::filesystem::path path = std::filesystem::temp_directory_path() /
        ("templatetool-account-session-" + std::to_string(std::random_device{}()));

    TemporaryDirectory() { REQUIRE(std::filesystem::create_directory(path)); }

    ~TemporaryDirectory()
    {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }
};

class ScopedStorageRoot
{
public:
    explicit ScopedStorageRoot(const std::filesystem::path& path, const char* variable = kVariable)
        : mVariable(variable)
    {
        if (const auto* previous = std::getenv(mVariable))
        {
            mPrevious = previous;
        }
        REQUIRE(set(path.string().c_str()) == 0);
    }

    ~ScopedStorageRoot() { set(mPrevious ? mPrevious->c_str() : nullptr); }

private:
#if defined(_WIN32)
    static constexpr auto kVariable = "LOCALAPPDATA";
    int set(const char* value) const { return _putenv_s(mVariable, value ? value : ""); }
#else
#if defined(__APPLE__)
    static constexpr auto kVariable = "HOME";
#else
    static constexpr auto kVariable = "XDG_DATA_HOME";
#endif
    int set(const char* value) const
    {
        return value ? setenv(mVariable, value, 1) : unsetenv(mVariable);
    }
#endif
    const char* mVariable;
    std::optional<std::string> mPrevious;
};

} // namespace ucf::service::test
