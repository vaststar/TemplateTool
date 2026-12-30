#include "RemoteAuthSession.h"

#include <utility>

#include <ucf/utilities/LoggerUtils/LoggerExport.h>

namespace ucf::service {
namespace {

RemoteSignInResult signInError(adapter::RemoteAccountErrorKind error)
{
    using Error = adapter::RemoteAccountErrorKind;
    switch (error)
    {
    case Error::InvalidInput: return RemoteSignInResult::InvalidInput;
    case Error::InvalidCredentials: return RemoteSignInResult::InvalidCredentials;
    case Error::EmailTaken: return RemoteSignInResult::EmailTaken;
    case Error::AccountDisabled: return RemoteSignInResult::AccountDisabled;
    case Error::RateLimited: return RemoteSignInResult::RateLimited;
    case Error::EndpointUnavailable:
    case Error::ServiceUnavailable:
    case Error::NetworkError:
    case Error::Timeout:
    case Error::CertificateError:
        return RemoteSignInResult::ServerUnavailable;
    default: return RemoteSignInResult::Failed;
    }
}

void logIn(const adapter::AccountAdapter& accountAdapter, const std::string& email, const std::string& password,
           bool registered, const RemoteAuthSession::Completion& complete)
{
    accountAdapter.login(email, password, [registered, complete](adapter::RemoteAccountLoginResult result) {
        if (auto* login = std::get_if<adapter::RemoteAccountLogin>(&result))
        {
            complete({std::move(*login), registered});
        }
        else
        {
            const auto& error = std::get<adapter::RemoteAccountError>(result);
            complete({registered ? RemoteSignInResult::RegisteredSignInRequired : signInError(error.kind)});
        }
    });
}

} // namespace

RemoteAuthSession::RemoteAuthSession(framework::ICoreFrameworkWPtr coreFramework)
    : mAdapter(std::move(coreFramework))
{
}

void RemoteAuthSession::authenticate(std::string email, std::string password,
                                     std::optional<std::string> registrationName, IsActive isActive,
                                     Completion complete) const
{
    if (email.empty() || password.empty())
    {
        complete({RemoteSignInResult::InvalidInput});
        return;
    }
    if (!registrationName)
    {
        logIn(mAdapter, email, password, false, complete);
        return;
    }

    auto afterRegistration = [accountAdapter = mAdapter, email, password, isActive = std::move(isActive),
                              complete = std::move(complete)](adapter::RemoteAccountResult<adapter::RemoteAccountUser> result) {
        if (!isActive())
        {
            return;
        }
        if (const auto* error = std::get_if<adapter::RemoteAccountError>(&result))
        {
            complete({signInError(error->kind)});
            return;
        }
        try
        {
            logIn(accountAdapter, email, password, true, complete);
        }
        catch (...)
        {
            complete({RemoteSignInResult::RegisteredSignInRequired});
        }
    };
    mAdapter.registerAccount(email, password, *registrationName, std::move(afterRegistration));
}

void RemoteAuthSession::refresh(adapter::RemoteRefreshToken token,
                                std::function<void(RemoteRestoreOutcome)> complete) const
{
    auto onRefresh = [cached = token, complete = std::move(complete)](
                         adapter::RemoteAccountResult<adapter::RemoteAccountTokens> result) mutable {
        if (auto* tokens = std::get_if<adapter::RemoteAccountTokens>(&result))
        {
            complete(std::move(*tokens));
            return;
        }

        using Error = adapter::RemoteAccountErrorKind;
        switch (std::get<adapter::RemoteAccountError>(result).kind)
        {
        case Error::NetworkError:
        case Error::Timeout:
        case Error::ServiceUnavailable:
            complete(std::move(cached));
            break;
        case Error::InvalidRefreshToken:
        case Error::Unauthorized:
        case Error::AccountDisabled:
        case Error::CredentialOriginMismatch:
            complete(UserDataOpenResult::SignInRequired);
            break;
        default:
            complete(UserDataOpenResult::VerificationFailed);
            break;
        }
    };
    mAdapter.refresh(token, std::move(onRefresh));
}

void RemoteAuthSession::activate(adapter::RemoteAccountTokens tokens)
{
    mTokens = std::move(tokens);
    mOfflineToken.reset();
}

void RemoteAuthSession::activateOffline(adapter::RemoteRefreshToken token)
{
    mOfflineToken = std::move(token);
    mTokens.reset();
}

void RemoteAuthSession::signOut() noexcept
{
    auto tokens = std::exchange(mTokens, std::nullopt);
    auto refresh = std::exchange(mOfflineToken, std::nullopt);
    if (tokens)
    {
        refresh = std::move(tokens->refreshToken);
    }
    if (!refresh)
    {
        return;
    }

    try
    {
        mAdapter.logout(*refresh, [](adapter::RemoteAccountResult<bool> result) {
            if (const auto* error = std::get_if<adapter::RemoteAccountError>(&result))
            {
                UCF_LOG_WARN("AccountService", "Remote logout failed, kind: " << static_cast<int>(error->kind),
                             utilities::kAppLoggerName);
            }
        });
    }
    catch (...)
    {
        UCF_LOG_WARN("AccountService", "Could not submit remote logout", utilities::kAppLoggerName);
    }
}

} // namespace ucf::service
