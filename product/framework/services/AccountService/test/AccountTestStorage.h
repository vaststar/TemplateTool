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
    explicit ScopedStorageRoot(const std::filesystem::path& path)
    {
        if (const auto* previous = std::getenv(kVariable))
        {
            mPrevious = previous;
        }
        REQUIRE(set(path.string().c_str()) == 0);
    }

    ~ScopedStorageRoot() { set(mPrevious ? mPrevious->c_str() : nullptr); }

private:
#if defined(_WIN32)
    static constexpr auto kVariable = "LOCALAPPDATA";
    static int set(const char* value) { return _putenv_s(kVariable, value ? value : ""); }
#else
#if defined(__APPLE__)
    static constexpr auto kVariable = "HOME";
#else
    static constexpr auto kVariable = "XDG_DATA_HOME";
#endif
    static int set(const char* value)
    {
        return value ? setenv(kVariable, value, 1) : unsetenv(kVariable);
    }
#endif
    std::optional<std::string> mPrevious;
};

} // namespace ucf::service::test
