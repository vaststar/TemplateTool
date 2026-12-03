#pragma once

#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

#include <ucf/CoreFramework/ICoreFramework.h>
#include <ucf/services/AccountService/AccountTypes.h>

namespace ucf::service {

class AccountDBAccess;

class AccountModel final
{
public:
    enum class ProfileReleaseResult { Released, Busy, Failed };

    explicit AccountModel(framework::ICoreFrameworkWPtr coreFramework);
    ~AccountModel();

    [[nodiscard]] bool bindSharedDatabase(const std::string& dbId);
    [[nodiscard]] std::vector<std::string> listLocalProfiles() const;
    [[nodiscard]] std::optional<std::string> createLocalProfile() const;
    [[nodiscard]] bool loadAutoLoginUserId(std::optional<std::string>& candidate) const;
    [[nodiscard]] std::optional<bool> loadLocalProfileRestorePermission(const std::string& userId) const;
    [[nodiscard]] bool saveRememberedAccount(const std::string& userId, bool remember) const;
    [[nodiscard]] std::optional<UserSession> prepareSession(const std::string& userId) const;
    [[nodiscard]] ProfileReleaseResult releaseProfileData(const std::string& userId) const;

    [[nodiscard]] bool tryBeginSessionTransition();
    void endSessionTransition();
    void setCurrentSession(std::optional<UserSession> session);
    [[nodiscard]] std::optional<UserSession> currentSession() const;

private:
    const std::unique_ptr<AccountDBAccess> mAccountDBAccess;
    mutable std::mutex mSessionMutex;
    bool mSessionInProgress = false;
    std::optional<UserSession> mCurrentSession;
};

} // namespace ucf::service
