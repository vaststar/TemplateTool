#include "AccountManager.h"

#include <algorithm>
#include <exception>
#include <filesystem>
#include <string_view>
#include <tuple>
#include <utility>

#include <ucf/utilities/StringUtils/StringUtils.h>
#include <ucf/utilities/StringUtils/UnicodeString.h>
#include <ucf/utilities/UUIDUtils/UUIDUtils.h>

namespace ucf::service {
namespace {

constexpr const char* UserDatabaseFilename = "user.sqlite";
constexpr std::u32string_view NameWhitespace = U" \u00a0\u1680\u2000\u2001\u2002\u2003\u2004\u2005\u2006"
    U"\u2007\u2008\u2009\u200a\u202f\u205f\u3000";

bool validDisplayName(const std::string& displayName)
{
    if (displayName.empty() || !utilities::UnicodeString::isValidUtf8(displayName))
    {
        return false;
    }
    const utilities::UnicodeString name(displayName);
    const auto hasContent = std::any_of(name.begin(), name.end(), [](char32_t ch) {
        return NameWhitespace.find(ch) == std::u32string_view::npos;
    });
    return hasContent && std::none_of(name.begin(), name.end(), [](char32_t ch) {
        return ch < U' ' || (ch >= 0x7f && ch <= 0x9f) || ch == 0x2028 || ch == 0x2029;
    });
}

void removeStagedProfile(const std::filesystem::path& directory)
{
    std::error_code error;
    if (!std::filesystem::is_directory(std::filesystem::symlink_status(directory, error)) || error)
    {
        return;
    }
    // Delete only files the staged SQLite connection could create, then remove the directory if empty.
    for (const auto* filename : {UserDatabaseFilename, "user.sqlite-wal", "user.sqlite-shm", "user.sqlite-journal"})
    {
        const auto path = directory / filename;
        if (std::filesystem::is_regular_file(std::filesystem::symlink_status(path, error)) && !error)
        {
            std::filesystem::remove(path, error);
        }
    }
    std::filesystem::remove(directory, error);
}

} // namespace

AccountManager::AccountManager(framework::ICoreFrameworkWPtr coreFramework)
    : mDatabase(std::move(coreFramework))
{
}

std::optional<std::vector<model::Account>> AccountManager::list() const
{
    const std::scoped_lock lock(mMutex);
    auto accounts = mDatabase.list();
    if (accounts)
    {
        std::ranges::sort(*accounts, [](const auto& left, const auto& right) {
            return std::tie(left.displayName, left.accountId) < std::tie(right.displayName, right.accountId);
        });
    }
    return accounts;
}

std::optional<model::Account> AccountManager::create(std::string displayName)
{
    displayName = utilities::StringUtils::trim(displayName);
    if (!validDisplayName(displayName))
    {
        return std::nullopt;
    }

    const std::scoped_lock lock(mMutex);
    model::Account account{utilities::UUIDUtils::generateUUID(), std::move(displayName)};
    if (mDatabase.contains(account.accountId) != false)
    {
        return std::nullopt;
    }

    const auto profiles = mDatabase.profilesDirectory();
    if (profiles.empty())
    {
        return std::nullopt;
    }
    std::error_code error;
    std::filesystem::create_directories(profiles, error);
    if (error || !std::filesystem::is_directory(std::filesystem::symlink_status(profiles, error)) || error)
    {
        return std::nullopt;
    }
    const auto directory = profiles / account.accountId;
    if (!std::filesystem::create_directory(directory, error) || error)
    {
        return std::nullopt;
    }

    try
    {
        if (mDatabase.prepareUserDatabase(account.accountId, directory / UserDatabaseFilename) && mDatabase.insert(account))
        {
            return account;
        }
    }
    catch (const std::exception&)
    {
        // A failed storage call may have completed a write. Recheck before any cleanup.
    }

    if (mDatabase.contains(account.accountId) == false)
    {
        removeStagedProfile(directory);
    }
    return std::nullopt;
}

bool AccountManager::rename(const std::string& accountId, std::string displayName)
{
    displayName = utilities::StringUtils::trim(displayName);
    if (accountId.empty() || !validDisplayName(displayName))
    {
        return false;
    }
    const std::scoped_lock lock(mMutex);
    return mDatabase.rename(accountId, displayName);
}

} // namespace ucf::service
