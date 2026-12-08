#pragma once

#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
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
    [[nodiscard]] std::vector<AccountInfo> listAccounts() const;
    [[nodiscard]] std::optional<AccountInfo> getAccount(const std::string& userId) const;
    [[nodiscard]] std::optional<std::string> createProfile(const std::optional<std::string>& displayName) const;
    [[nodiscard]] bool updateDisplayName(const std::string& userId,
                                         const std::optional<std::string>& displayName) const;
    [[nodiscard]] bool loadAutoLoginUserId(std::optional<std::string>& candidate) const;
    [[nodiscard]] std::optional<bool> loadLocalProfileRestorePermission(const std::string& userId) const;
    [[nodiscard]] bool saveRememberedAccount(const std::string& userId, bool remember) const;
    [[nodiscard]] std::optional<std::string> prepareProfileData(const std::string& userId) const;
    [[nodiscard]] ProfileReleaseResult releaseProfileData(const std::string& userId) const;

    // The Manager serializes access to the session data and selects the active user.
    void storeSession(const UserSession& session);
    [[nodiscard]] std::optional<UserSession> sessionForUser(const std::string& userId) const;
    void removeSession(const std::string& userId);

private:
    const std::unique_ptr<AccountDBAccess> mAccountDBAccess;
    std::unordered_map<std::string, UserSession> mSessionsByUserId;
};

} // namespace ucf::service
