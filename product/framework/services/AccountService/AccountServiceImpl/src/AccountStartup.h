#pragma once

#include <optional>
#include <string>

#include <ucf/services/AccountService/AccountTypes.h>

namespace ucf::service {

struct SavedRefreshCredential
{
    std::string token;
    std::string gatewayOrigin;
};

struct LastSessionRecord
{
    std::optional<UserDataId> dataId;
    std::optional<SavedRefreshCredential> credential;
};

struct AccountStartup
{
    std::optional<UserDataId> guestDataId;
    LastSessionRecord last;
};

struct RestoreTarget
{
    UserDataId dataId;
    std::optional<RemoteAccountIdentity> remoteAccount;
    std::optional<SavedRefreshCredential> credential;
};

} // namespace ucf::service
