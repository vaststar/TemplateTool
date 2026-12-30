#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <typeindex>
#include <utility>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <trompeloeil.hpp>

#include <ucf/CoreFramework/CoreFrameworkCreator.h>
#include <ucf/services/AccountService/AccountServiceCreator.h>
#include <ucf/services/ClientInfoService/ClientInfoServiceCreator.h>
#include <ucf/services/ClientInfoService/IClientInfoService.h>
#include <ucf/services/DataWarehouseService/DataWarehouseServiceCreator.h>
#include <ucf/services/DataWarehouseService/DatabaseDataRecord.h>
#include <fakes/ucf/CoreFramework/FakeCoreFramework.h>
#include <fakes/ucf/services/FakeNetworkService.h>
#include <ucf/services/NetworkService/http/INetworkHttpManager.h>
#include <ucf/services/NetworkService/model/HttpDownloadToFileRequest.h>
#include <ucf/services/NetworkService/model/HttpDownloadToMemoryRequest.h>
#include <ucf/services/NetworkService/model/HttpRawRequest.h>
#include <ucf/services/NetworkService/model/HttpRestRequest.h>
#include <ucf/services/NetworkService/model/HttpRestResponse.h>
#include <ucf/services/RemoteEndpointService/IRemoteEndpointService.h>
#include <ucf/utilities/JsonUtils/JsonValue.h>

#include "AccountTestStorage.h"
#include "AccountTestUserData.h"
#include "Adapters/AccountAdapter.h"

namespace {

using namespace ucf::adapter;
using namespace ucf::service::network::http;
using ucf::service::INetworkService;
using ucf::service::IRemoteEndpointService;
using ucf::service::RemoteEndpointError;
using ucf::service::RemoteServiceEndpoint;
using ucf::service::RemoteServiceEndpointResult;
using ucf::service::RemoteServiceKind;
using ucf::utilities::JsonValue;
using trompeloeil::_;
using Error = RemoteAccountErrorKind;

constexpr auto gatewayOrigin = "https://gateway.invalid:9443";
constexpr auto userId = "00000000-0000-4000-8000-0000000000aa";
constexpr auto loginPayload = R"({
    "code": 0,
    "data": {
        "user": {"id": "00000000-0000-4000-8000-0000000000aa", "email": "test@example.invalid", "name": "Test User"},
        "tokens": {"access_token": "test.access.token", "refresh_token": "test-refresh", "expires_in": 900.0}
    }
})";

class MockHttpManager final : public INetworkHttpManager
{
public:
    MAKE_MOCK3(sendHttpRestRequest,
        void(const HttpRestRequest&, const HttpRestResponseCallbackFunc&, std::source_location), override);
    MAKE_MOCK3(sendHttpRawRequest,
        void(const HttpRawRequest&, const HttpRawResponseCallbackFunc&, std::source_location), override);
    MAKE_MOCK3(downloadContentToMemory,
        void(const HttpDownloadToMemoryRequest&, const HttpDownloadToMemoryResponseCallbackFunc&, std::source_location), override);
    MAKE_MOCK3(downloadContentToFile,
        void(const HttpDownloadToFileRequest&, const HttpDownloadToFileResponseCallbackFunc&, std::source_location), override);
    MAKE_MOCK1(cancelRequest, void(const std::string&), override);
};

class MockEndpointService final : public IRemoteEndpointService
{
public:
    std::string getServiceName() const override { return "MockEndpointService"; }
    MAKE_CONST_MOCK1(getEndpoint, RemoteServiceEndpointResult(RemoteServiceKind), override);

protected:
    void initService() override {}
    void deinitService() override {}
};

struct AdapterFixture
{
    const std::shared_ptr<ucf::framework::fakes::FakeCoreFramework> core =
        std::make_shared<ucf::framework::fakes::FakeCoreFramework>();
    const std::shared_ptr<ucf::service::fakes::FakeNetworkService> network =
        std::make_shared<ucf::service::fakes::FakeNetworkService>();
    const std::shared_ptr<MockHttpManager> http = std::make_shared<MockHttpManager>();
    const std::shared_ptr<MockEndpointService> endpoints = std::make_shared<MockEndpointService>();
    std::shared_ptr<INetworkService> registeredNetwork = network;
    RemoteServiceEndpointResult authEndpoint = RemoteServiceEndpoint{
        gatewayOrigin, "https://gateway.invalid:9443/api/auth"};
    RemoteServiceEndpointResult userEndpoint = RemoteServiceEndpoint{
        gatewayOrigin, "https://gateway.invalid:9443/api/users"};

    const std::unique_ptr<trompeloeil::expectation> endpointLookup =
        NAMED_ALLOW_CALL(*core, getServiceInternal(std::type_index(typeid(IRemoteEndpointService)))).LR_RETURN(endpoints);
    const std::unique_ptr<trompeloeil::expectation> authLookup =
        NAMED_ALLOW_CALL(*endpoints, getEndpoint(RemoteServiceKind::Auth)).LR_RETURN(authEndpoint);
    const std::unique_ptr<trompeloeil::expectation> userLookup =
        NAMED_ALLOW_CALL(*endpoints, getEndpoint(RemoteServiceKind::User)).LR_RETURN(userEndpoint);
    const std::unique_ptr<trompeloeil::expectation> networkLookup =
        NAMED_ALLOW_CALL(*core, getServiceInternal(std::type_index(typeid(INetworkService)))).LR_RETURN(registeredNetwork);
    const std::unique_ptr<trompeloeil::expectation> httpLookup =
        NAMED_ALLOW_CALL(*network, getNetworkHttpManager()).LR_RETURN(http);
};

}

TEST_CASE("Account adapter sends login through NetworkService and returns an owned result", "[AccountAdapter]")
{
    AdapterFixture fixture;
    std::string submittedId;
    HttpRestResponseCallbackFunc reply;
    const auto capture = [&](const HttpRestRequest& request, const HttpRestResponseCallbackFunc& callback) {
        CHECK(request.getRequestMethod() == HTTPMethod::POST);
        CHECK(request.getRequestUri() == "https://gateway.invalid:9443/api/auth/login");
        CHECK(request.getTimeout() == 15);
        CHECK_FALSE(request.getFollowRedirects());
        const NetworkHttpHeaders expected{{"Accept", "application/json"}, {"Content-Type", "application/json"}};
        CHECK(request.getRequestHeaders() == expected);
        const auto body = JsonValue::parse(request.getPayloadJsonString());
        CHECK(body.get("email").asString() == "test@example.invalid");
        CHECK(body.get("password").asString() == "test\"password");
        submittedId = request.getRequestId();
        reply = callback;
    };
    REQUIRE_CALL(*fixture.http, sendHttpRestRequest(_, _, _)).LR_SIDE_EFFECT(capture(_1, _2));

    std::optional<RemoteAccountLoginResult> result;
    {
        AccountAdapter adapter(fixture.core);
        CHECK(adapter.login("test@example.invalid", "test\"password", [&](auto value) {
            result = std::move(value);
        }) == submittedId);
    }

    REQUIRE(reply);
    // The reply must carry the origin of the submitted request even if the current endpoint has changed.
    fixture.authEndpoint = RemoteServiceEndpoint{
        "https://other.invalid", "https://other.invalid/api/auth"};
    {
        HttpRestResponse response;
        response.setHttpResponseCode(200);
        response.setResponseBody(loginPayload);
        reply(response);
    }
    REQUIRE(result);
    REQUIRE(std::holds_alternative<RemoteAccountLogin>(*result));
    const auto& login = std::get<RemoteAccountLogin>(*result);
    CHECK(login.user.userId == userId);
    CHECK(login.user.email == "test@example.invalid");
    CHECK(login.user.displayName == "Test User");
    CHECK(login.tokens.accessToken.value == "test.access.token");
    CHECK(login.tokens.accessToken.gatewayOrigin == gatewayOrigin);
    CHECK(login.tokens.refreshToken.value == "test-refresh");
    CHECK(login.tokens.refreshToken.gatewayOrigin == gatewayOrigin);
    CHECK(login.tokens.expiresIn == std::chrono::seconds(900));
}

TEST_CASE("Account adapter maps login failures without starting a second request", "[AccountAdapter]")
{
    const auto [status, code, body, expected] = GENERATE(table<int, std::uint32_t, const char*, Error>({
        {201, 0, loginPayload, Error::InvalidResponse},
        {307, 0, "", Error::InvalidResponse},
        {400, 40001, R"({"code":40001})", Error::InvalidInput},
        {401, 40103, R"({"code":40103})", Error::InvalidCredentials},
        {403, 40302, R"({"code":40302})", Error::AccountDisabled},
        {429, 0, "<html>gateway limit</html>", Error::RateLimited},
        {502, 0, "<html>bad gateway</html>", Error::ServiceUnavailable},
        {200, 0, "not JSON", Error::InvalidResponse},
        {200, 0, R"({"code":0,"data":{"user":{"id":"invalid","email":"a@b.example","name":""},"tokens":{"access_token":"a","refresh_token":"b","expires_in":900}}})", Error::InvalidResponse},
        {200, 0, R"({"code":0,"data":{"user":{"id":"00000000-0000-4000-8000-0000000000aa","email":"a@b.example","name":""},"tokens":{"access_token":"a","refresh_token":"b","expires_in":0}}})", Error::InvalidResponse},
        {200, 0, R"({"code":0,"data":{"user":{"id":"00000000-0000-4000-8000-0000000000aa","email":"a@b.example","name":""},"tokens":{"access_token":"a","refresh_token":"b","expires_in":900.5}}})", Error::InvalidResponse}
    }));
    CAPTURE(status, code, body);

    AdapterFixture fixture;
    HttpRestResponse response;
    response.setHttpResponseCode(status);
    response.setResponseBody(body);
    REQUIRE_CALL(*fixture.http, sendHttpRestRequest(_, _, _)).LR_SIDE_EFFECT(_2(response));

    AccountAdapter adapter(fixture.core);
    std::optional<RemoteAccountLoginResult> result;
    adapter.login("test@example.invalid", "password", [&](auto value) { result = std::move(value); });

    REQUIRE(result);
    REQUIRE(std::holds_alternative<RemoteAccountError>(*result));
    const auto& error = std::get<RemoteAccountError>(*result);
    CHECK(error.kind == expected);
    CHECK(error.httpStatus == status);
    CHECK(error.serviceCode == code);
}

TEST_CASE("Account adapter preserves timeout, TLS and cancellation failures", "[AccountAdapter]")
{
    const auto [transport, expected] = GENERATE(table<ResponseErrorType, Error>({
        {ResponseErrorType::SocketError, Error::NetworkError},
        {ResponseErrorType::TimeoutError, Error::Timeout},
        {ResponseErrorType::TLSError, Error::CertificateError},
        {ResponseErrorType::CanceledError, Error::Canceled}
    }));

    AdapterFixture fixture;
    HttpRestResponse response;
    response.setHttpResponseCode(401);
    response.setResponseBody(R"({"code":40104})");
    response.setErrorData({0, transport, {}});
    REQUIRE_CALL(*fixture.http, sendHttpRestRequest(_, _, _)).LR_SIDE_EFFECT(_2(response));

    AccountAdapter adapter(fixture.core);
    std::optional<RemoteAccountLoginResult> result;
    adapter.login("test@example.invalid", "password", [&](auto value) { result = std::move(value); });
    REQUIRE(result);
    REQUIRE(std::holds_alternative<RemoteAccountError>(*result));
    CHECK(std::get<RemoteAccountError>(*result).kind == expected);
}

TEST_CASE("Account adapter reports an endpoint configuration error without sending credentials", "[AccountAdapter]")
{
    AdapterFixture fixture;
    fixture.authEndpoint = RemoteEndpointError::InvalidOrigin;
    FORBID_CALL(*fixture.http, sendHttpRestRequest(_, _, _));

    AccountAdapter adapter(fixture.core);
    std::optional<RemoteAccountLoginResult> result;
    CHECK(adapter.login("test@example.invalid", "password", [&](auto value) { result = std::move(value); }).empty());
    REQUIRE(result);
    REQUIRE(std::holds_alternative<RemoteAccountError>(*result));
    const auto& error = std::get<RemoteAccountError>(*result);
    CHECK(error.kind == Error::EndpointUnavailable);
    CHECK(error.endpointError == RemoteEndpointError::InvalidOrigin);
}

TEST_CASE("Account adapter reports missing framework or network service inline", "[AccountAdapter]")
{
    AdapterFixture fixture;
    fixture.registeredNetwork.reset();
    FORBID_CALL(*fixture.http, sendHttpRestRequest(_, _, _));

    const bool withFramework = GENERATE(false, true);
    AccountAdapter adapter(withFramework ? fixture.core : nullptr);
    std::optional<RemoteAccountLoginResult> result;
    CHECK(adapter.login("test@example.invalid", "password", [&](auto value) { result = std::move(value); }).empty());
    REQUIRE(result);
    REQUIRE(std::holds_alternative<RemoteAccountError>(*result));
    CHECK(std::get<RemoteAccountError>(*result).kind ==
          (withFramework ? Error::ServiceUnavailable : Error::EndpointUnavailable));
}

TEST_CASE("Account adapter registers, refreshes and logs out through the auth endpoint", "[AccountAdapter]")
{
    AdapterFixture fixture;
    AccountAdapter adapter(fixture.core);
    HttpRestResponse response;
    std::string expectedPath;
    JsonValue expectedBody;
    const auto complete = [&](const HttpRestRequest& request, const HttpRestResponseCallbackFunc& done) {
        CHECK(request.getRequestMethod() == HTTPMethod::POST);
        CHECK(request.getRequestUri() == "https://gateway.invalid:9443/api/auth" + expectedPath);
        CHECK_FALSE(request.getFollowRedirects());
        const NetworkHttpHeaders headers{{"Accept", "application/json"}, {"Content-Type", "application/json"}};
        CHECK(request.getRequestHeaders() == headers);
        CHECK(JsonValue::parse(request.getPayloadJsonString()) == expectedBody);
        done(response);
    };
    REQUIRE_CALL(*fixture.http, sendHttpRestRequest(_, _, _)).TIMES(3).LR_SIDE_EFFECT(complete(_1, _2));

    expectedPath = "/register";
    expectedBody = JsonValue::object({{"email", "test@example.invalid"}, {"password", "test-password"}, {"name", "Test User"}});
    response.setHttpResponseCode(201);
    response.setResponseBody(R"({"code":0,"data":{"id":"00000000-0000-4000-8000-0000000000aa","email":"test@example.invalid","name":"Test User"}})");
    std::optional<RemoteAccountResult<RemoteAccountUser>> registration;
    adapter.registerAccount("test@example.invalid", "test-password", "Test User",
                            [&](auto value) { registration = std::move(value); });
    REQUIRE(registration);
    REQUIRE(std::holds_alternative<RemoteAccountUser>(*registration));
    CHECK(std::get<RemoteAccountUser>(*registration).userId == userId);

    expectedPath = "/refresh";
    expectedBody = JsonValue::object({{"refresh_token", "old-refresh"}});
    response.setHttpResponseCode(200);
    response.setResponseBody(R"({"code":0,"data":{"access_token":"next.access.token","refresh_token":"rotated-refresh","expires_in":900}})");
    std::optional<RemoteAccountResult<RemoteAccountTokens>> refreshed;
    adapter.refresh({"old-refresh", gatewayOrigin}, [&](auto value) { refreshed = std::move(value); });
    REQUIRE(refreshed);
    REQUIRE(std::holds_alternative<RemoteAccountTokens>(*refreshed));
    const auto& tokens = std::get<RemoteAccountTokens>(*refreshed);
    CHECK(tokens.accessToken.value == "next.access.token");
    CHECK(tokens.accessToken.gatewayOrigin == gatewayOrigin);
    CHECK(tokens.refreshToken.value == "rotated-refresh");
    CHECK(tokens.refreshToken.gatewayOrigin == gatewayOrigin);
    CHECK(tokens.expiresIn == std::chrono::seconds(900));

    expectedPath = "/logout";
    expectedBody = JsonValue::object({{"refresh_token", "rotated-refresh"}});
    response.setResponseBody(R"({"code":0,"data":{"ok":true}})");
    std::optional<RemoteAccountResult<bool>> loggedOut;
    adapter.logout(tokens.refreshToken, [&](auto value) { loggedOut = std::move(value); });
    REQUIRE(loggedOut);
    REQUIRE(std::holds_alternative<bool>(*loggedOut));
    CHECK(std::get<bool>(*loggedOut));
}

TEST_CASE("Account adapter uses the User endpoint and Bearer header for profile reads", "[AccountAdapter]")
{
    AdapterFixture fixture;
    AccountAdapter adapter(fixture.core);
    HttpRestResponse response;
    response.setHttpResponseCode(200);
    response.setResponseBody(R"({"code":0,"data":{"user_id":"00000000-0000-4000-8000-0000000000aa","display_name":""}})");
    const auto complete = [&](const HttpRestRequest& request, const HttpRestResponseCallbackFunc& done) {
        CHECK(request.getRequestMethod() == HTTPMethod::GET);
        CHECK(request.getRequestUri() == "https://gateway.invalid:9443/api/users/me");
        CHECK_FALSE(request.getFollowRedirects());
        CHECK(request.getPayloadJsonString().empty());
        const NetworkHttpHeaders headers{{"Accept", "application/json"}, {"Authorization", "Bearer test.access.token"}};
        CHECK(request.getRequestHeaders() == headers);
        done(response);
    };
    REQUIRE_CALL(*fixture.http, sendHttpRestRequest(_, _, _)).LR_SIDE_EFFECT(complete(_1, _2));

    std::optional<RemoteAccountResult<RemoteAccountProfile>> result;
    adapter.getProfile({"test.access.token", gatewayOrigin}, [&](auto value) { result = std::move(value); });
    REQUIRE(result);
    REQUIRE(std::holds_alternative<RemoteAccountProfile>(*result));
    const auto& profile = std::get<RemoteAccountProfile>(*result);
    CHECK(profile.userId == userId);
    CHECK(profile.displayName.empty());
}

TEST_CASE("Account adapter uses the shared error result for account operations", "[AccountAdapter]")
{
    AdapterFixture fixture;
    AccountAdapter adapter(fixture.core);
    HttpRestResponse response;
    REQUIRE_CALL(*fixture.http, sendHttpRestRequest(_, _, _)).LR_SIDE_EFFECT(_2(response));

    std::optional<RemoteAccountError> error;
    const auto record = [&error](auto result) {
        REQUIRE(std::holds_alternative<RemoteAccountError>(result));
        error = std::get<RemoteAccountError>(result);
    };

    SECTION("Registration email conflict")
    {
        response.setHttpResponseCode(409);
        response.setResponseBody(R"({"code":40901})");
        adapter.registerAccount("test@example.invalid", "test-password", {}, record);
        REQUIRE(error);
        CHECK(error->kind == Error::EmailTaken);
        CHECK(error->serviceCode == 40901);
    }
    SECTION("Expired refresh token")
    {
        response.setHttpResponseCode(401);
        response.setResponseBody(R"({"code":40104})");
        adapter.refresh({"old-refresh", gatewayOrigin}, record);
        REQUIRE(error);
        CHECK(error->kind == Error::InvalidRefreshToken);
        CHECK(error->serviceCode == 40104);
    }
    SECTION("Profile authentication failure")
    {
        response.setHttpResponseCode(401);
        response.setResponseBody(R"({"code":40102})");
        adapter.getProfile({"old.access.token", gatewayOrigin}, record);
        REQUIRE(error);
        CHECK(error->kind == Error::Unauthorized);
        CHECK(error->serviceCode == 40102);
    }
    SECTION("Logout requires an affirmative result")
    {
        response.setHttpResponseCode(200);
        response.setResponseBody(R"({"code":0,"data":{"ok":false}})");
        adapter.logout({"test-refresh", gatewayOrigin}, record);
        REQUIRE(error);
        CHECK(error->kind == Error::InvalidResponse);
    }
}

TEST_CASE("Account adapter rejects an invalid Bearer value before submitting a profile request", "[AccountAdapter]")
{
    AdapterFixture fixture;
    AccountAdapter adapter(fixture.core);
    FORBID_CALL(*fixture.http, sendHttpRestRequest(_, _, _));

    const auto* token = GENERATE("", "token with space", "token\r\n");
    std::optional<RemoteAccountResult<RemoteAccountProfile>> result;
    CHECK(adapter.getProfile({token, gatewayOrigin}, [&](auto value) { result = std::move(value); }).empty());
    REQUIRE(result);
    REQUIRE(std::holds_alternative<RemoteAccountError>(*result));
    CHECK(std::get<RemoteAccountError>(*result).kind == Error::InvalidInput);
}

TEST_CASE("Account adapter keeps existing credentials at their original gateway", "[AccountAdapter]")
{
    AdapterFixture fixture;
    AccountAdapter adapter(fixture.core);
    FORBID_CALL(*fixture.http, sendHttpRestRequest(_, _, _));
    constexpr auto previousOrigin = "https://gateway.invalid:8443";
    std::optional<RemoteAccountError> error;
    const auto record = [&](auto result) {
        REQUIRE(std::holds_alternative<RemoteAccountError>(result));
        error = std::get<RemoteAccountError>(result);
    };

    SECTION("Refresh")
    {
        CHECK(adapter.refresh({"old-refresh", previousOrigin}, record).empty());
    }
    SECTION("Logout")
    {
        CHECK(adapter.logout({"old-refresh", previousOrigin}, record).empty());
    }
    SECTION("Profile")
    {
        CHECK(adapter.getProfile({"old.access.token", previousOrigin}, record).empty());
    }
    SECTION("Unbound credential")
    {
        CHECK(adapter.refresh({"old-refresh", {}}, record).empty());
    }
    REQUIRE(error);
    CHECK(error->kind == Error::CredentialOriginMismatch);
    CHECK(error->httpStatus == 0);
    CHECK(error->serviceCode == 0);
}

TEST_CASE("Account adapter rejects missing refresh credentials before sending", "[AccountAdapter]")
{
    AdapterFixture fixture;
    AccountAdapter adapter(fixture.core);
    FORBID_CALL(*fixture.http, sendHttpRestRequest(_, _, _));
    std::optional<RemoteAccountError> error;
    const auto record = [&](auto result) {
        REQUIRE(std::holds_alternative<RemoteAccountError>(result));
        error = std::get<RemoteAccountError>(result);
    };

    SECTION("Refresh")
    {
        CHECK(adapter.refresh({{}, gatewayOrigin}, record).empty());
    }
    SECTION("Logout")
    {
        CHECK(adapter.logout({{}, gatewayOrigin}, record).empty());
    }
    REQUIRE(error);
    CHECK(error->kind == Error::InvalidInput);
}

namespace {

using namespace ucf::service;
using ucf::service::test::openAndWait;

class AuthEndpointService final : public IRemoteEndpointService
{
public:
    std::string getServiceName() const override { return "SignInTestEndpointService"; }

    RemoteServiceEndpointResult getEndpoint(RemoteServiceKind kind) const override
    {
        if (kind == RemoteServiceKind::Auth)
        {
            return RemoteServiceEndpoint{gatewayOrigin, "https://gateway.invalid:9443/api/auth"};
        }
        return RemoteEndpointError::UnknownService;
    }

private:
    void initService() override {}
    void deinitService() override {}
};

struct PendingHttpRequest
{
    std::string url;
    std::string body;
    HttpRestResponseCallbackFunc callback;

    void reply(int status, const std::string& payload) const
    {
        HttpRestResponse response;
        response.setHttpResponseCode(status);
        response.setResponseBody(payload);
        callback(response);
    }
};

class RemoteAccountRuntime
{
public:
    const std::shared_ptr<ucf::framework::ICoreFramework> core = ucf::framework::createCoreFramework();
    const std::shared_ptr<IDataWarehouseService> warehouse = impl::createDataWarehouseService(core);
    const std::shared_ptr<IClientInfoService> clientInfo = impl::createClientInfoService(core);
    const std::shared_ptr<IAccountService> account = impl::createAccountService(core);

    RemoteAccountRuntime()
    {
        core->initCoreFramework();
        core->registerService<IDataWarehouseService>(warehouse);
        core->registerService<IClientInfoService>(clientInfo);
        core->registerService<IRemoteEndpointService>(std::make_shared<AuthEndpointService>());
        core->registerService<INetworkService>(mNetwork);
        core->registerService<IAccountService>(account);
        core->initServices();
        clientInfo->initializeAppClient();
    }

    ~RemoteAccountRuntime() { core->exitCoreFramework(); }

    PendingHttpRequest takeRequest()
    {
        std::unique_lock lock(mMutex);
        REQUIRE(mChanged.wait_for(lock, std::chrono::seconds(5), [this] { return !mRequests.empty(); }));
        auto request = std::move(mRequests.front());
        mRequests.pop_front();
        return request;
    }

    bool requestsEmpty()
    {
        std::scoped_lock lock(mMutex);
        return mRequests.empty();
    }

private:
    void capture(const HttpRestRequest& request, const HttpRestResponseCallbackFunc& callback)
    {
        std::scoped_lock lock(mMutex);
        mRequests.push_back({request.getRequestUri(), request.getPayloadJsonString(), callback});
        mChanged.notify_one();
    }

    std::mutex mMutex;
    std::condition_variable mChanged;
    std::deque<PendingHttpRequest> mRequests;
    const std::shared_ptr<MockHttpManager> mHttp = std::make_shared<MockHttpManager>();
    const std::shared_ptr<fakes::FakeNetworkService> mNetwork = std::make_shared<fakes::FakeNetworkService>();
    const std::unique_ptr<trompeloeil::expectation> mNetworkName =
        NAMED_ALLOW_CALL(*mNetwork, getServiceName()).RETURN("SignInTestNetwork");
    const std::unique_ptr<trompeloeil::expectation> mHttpManager =
        NAMED_ALLOW_CALL(*mNetwork, getNetworkHttpManager()).RETURN(mHttp);
    const std::unique_ptr<trompeloeil::expectation> mCapture =
        NAMED_ALLOW_CALL(*mHttp, sendHttpRestRequest(_, _, _)).LR_SIDE_EFFECT(capture(_1, _2));
};

class SignInResults final : public std::enable_shared_from_this<SignInResults>
{
public:
    RemoteSignInCompletion completion()
    {
        return [self = shared_from_this()](RemoteSignInResult result) {
            std::scoped_lock lock(self->mMutex);
            self->mResults.push_back(result);
            self->mChanged.notify_one();
        };
    }

    RemoteSignInResult takeResult()
    {
        std::unique_lock lock(mMutex);
        REQUIRE(mChanged.wait_for(lock, std::chrono::seconds(5), [this] { return !mResults.empty(); }));
        auto result = std::move(mResults.front());
        mResults.pop_front();
        return result;
    }

private:
    std::mutex mMutex;
    std::condition_variable mChanged;
    std::deque<RemoteSignInResult> mResults;
};

std::string storedRefreshToken(const RemoteAccountRuntime& runtime)
{
    using Startup = db::schema::AccountStartupTable;
    const auto dbId = runtime.clientInfo->getSharedDatabaseId();
    REQUIRE(dbId);
    std::string token;
    runtime.warehouse->fetchFromDatabase(*dbId, Startup::TableName, {Startup::RefreshTokenField}, {},
        [&](const model::DatabaseDataRecords& rows) {
            REQUIRE(rows.size() == 1);
            token = rows.front().getColumnData(Startup::RefreshTokenField).getStringValue();
        });
    return token;
}

constexpr auto email = "test@example.invalid";
constexpr auto password = "test-password";

} // namespace

TEST_CASE("Remote sign-in preserves a guest on failure and opens the same account data after restart", "[AccountRemoteSignIn]")
{
    const test::TemporaryDirectory storage;
    const test::ScopedStorageRoot storageRoot(storage.path);
    std::optional<UserSession> firstRemote;
    {
        RemoteAccountRuntime runtime;
        const auto observer = std::make_shared<SignInResults>();
        REQUIRE(openAndWait(*runtime.account) == UserDataOpenResult::Opened);
        const auto guest = runtime.account->currentSession();
        REQUIRE(guest);

        runtime.account->signIn(email, password, observer->completion());
        const auto denied = runtime.takeRequest();
        CHECK(denied.url == "https://gateway.invalid:9443/api/auth/login");
        CHECK(runtime.account->closeUserSession() == UserSessionCloseResult::Busy);
        denied.reply(401, R"({"code":40103})");
        CHECK(observer->takeResult() == RemoteSignInResult::InvalidCredentials);
        CHECK(runtime.account->currentSession() == guest);
        CHECK(runtime.warehouse->isDatabaseReady(guest->dbId));

        runtime.account->signIn(email, password, observer->completion());
        runtime.takeRequest().reply(200, loginPayload);
        CHECK(observer->takeResult() == RemoteSignInResult::SignedIn);
        firstRemote = runtime.account->currentSession();
        REQUIRE(firstRemote);
        CHECK(firstRemote->remoteAccount == RemoteAccountIdentity{userId, "Test User"});
        CHECK(firstRemote->userDataId != guest->userDataId);
        CHECK_FALSE(runtime.warehouse->isDatabaseReady(guest->dbId));
        CHECK(runtime.warehouse->isDatabaseReady(firstRemote->dbId));
    }
    {
        RemoteAccountRuntime runtime;
        const auto observer = std::make_shared<SignInResults>();
        runtime.account->signIn(email, password, observer->completion());
        runtime.takeRequest().reply(200, loginPayload);
        CHECK(observer->takeResult() == RemoteSignInResult::SignedIn);
        const auto reopened = runtime.account->currentSession();
        REQUIRE(reopened);
        CHECK(reopened->userDataId == firstRemote->userDataId);
        CHECK(reopened->dbId == firstRemote->dbId);
        CHECK(reopened->sessionId != firstRemote->sessionId);

        runtime.account->signIn("other@example.invalid", password, observer->completion());
        CHECK(observer->takeResult() == RemoteSignInResult::AlreadySignedIn);
        runtime.account->registerAndSignIn("other@example.invalid", password, "Another User", observer->completion());
        CHECK(observer->takeResult() == RemoteSignInResult::AlreadySignedIn);
        CHECK(runtime.requestsEmpty());
        CHECK(runtime.account->currentSession() == reopened);

        using db::schema::UserContactTable;
        runtime.warehouse->fetchFromDatabase(reopened->dbId, UserContactTable::TableName,
            {UserContactTable::ContactIdField}, {}, [&](const model::DatabaseDataRecords&) {
                CHECK(runtime.account->closeUserSession() == UserSessionCloseResult::Busy);
            });
        CHECK(runtime.requestsEmpty());
        CHECK(runtime.account->currentSession() == reopened);

        CHECK(runtime.account->closeUserSession() == UserSessionCloseResult::Closed);
        CHECK_FALSE(runtime.warehouse->isDatabaseReady(reopened->dbId));
        CHECK_FALSE(runtime.account->currentSession());
        const auto logout = runtime.takeRequest();
        CHECK(logout.url == "https://gateway.invalid:9443/api/auth/logout");
        CHECK(JsonValue::parse(logout.body).get("refresh_token").asString() == "test-refresh");
        logout.reply(503, R"({"code":50300})");
        CHECK_FALSE(runtime.account->currentSession());

        runtime.account->signIn(email, password, observer->completion());
        runtime.takeRequest().reply(200, loginPayload);
        CHECK(observer->takeResult() == RemoteSignInResult::SignedIn);
        const auto signedIn = runtime.account->currentSession();
        REQUIRE(signedIn);
        CHECK(signedIn->userDataId == reopened->userDataId);
        CHECK(signedIn->sessionId != reopened->sessionId);
    }
}

TEST_CASE("Startup restores the saved remote account online or offline", "[AccountRestore]")
{
    const test::TemporaryDirectory storage;
    const test::ScopedStorageRoot storageRoot(storage.path);
    std::optional<UserSession> signedIn;
    {
        RemoteAccountRuntime runtime;
        const auto observer = std::make_shared<SignInResults>();
        runtime.account->signIn(email, password, observer->completion());
        runtime.takeRequest().reply(200, loginPayload);
        REQUIRE(observer->takeResult() == RemoteSignInResult::SignedIn);
        signedIn = runtime.account->currentSession();
        REQUIRE(signedIn);
        REQUIRE(signedIn->remoteOnline);
        CHECK(storedRefreshToken(runtime) == "test-refresh");
    }

    RemoteAccountRuntime restarted;
    const auto observer = std::make_shared<test::OpenResultWaiter>();
    restarted.account->restoreLastSession([observer](UserDataOpenResult result) { observer->finish(result); });
    const auto refresh = restarted.takeRequest();
    CHECK(refresh.url == "https://gateway.invalid:9443/api/auth/refresh");
    CHECK(JsonValue::parse(refresh.body).get("refresh_token").asString() == "test-refresh");
    CHECK_FALSE(restarted.account->currentSession());

    SECTION("Online restore replaces the saved refresh token")
    {
        refresh.reply(200, R"({"code":0,"data":{"access_token":"next.access","refresh_token":"next-refresh","expires_in":900}})");
        REQUIRE(observer->wait() == UserDataOpenResult::Opened);
        const auto current = restarted.account->currentSession();
        REQUIRE(current);
        CHECK(current->userDataId == signedIn->userDataId);
        CHECK(current->sessionId != signedIn->sessionId);
        CHECK(current->remoteAccount == RemoteAccountIdentity{userId, "Test User"});
        CHECK(current->remoteOnline);
        CHECK(storedRefreshToken(restarted) == "next-refresh");
    }

    SECTION("Network loss restores the same local account without online access")
    {
        HttpRestResponse response;
        response.setErrorData({0, ResponseErrorType::TimeoutError, {}});
        refresh.callback(response);
        REQUIRE(observer->wait() == UserDataOpenResult::Opened);
        const auto current = restarted.account->currentSession();
        REQUIRE(current);
        CHECK(current->userDataId == signedIn->userDataId);
        CHECK(current->remoteAccount == signedIn->remoteAccount);
        CHECK_FALSE(current->remoteOnline);
        CHECK(restarted.warehouse->isDatabaseReady(current->dbId));

        REQUIRE(restarted.account->closeUserSession() == UserSessionCloseResult::Closed);
        restarted.takeRequest().reply(503, R"({"code":50300})");
        CHECK(openAndWait(*restarted.account, true) == UserDataOpenResult::NothingToRestore);
        CHECK(storedRefreshToken(restarted).empty());
    }

    SECTION("A rejected refresh prompts for sign-in and clears the startup record")
    {
        refresh.reply(401, R"({"code":40104})");
        CHECK(observer->wait() == UserDataOpenResult::SignInRequired);
        CHECK_FALSE(restarted.account->currentSession());
        CHECK(storedRefreshToken(restarted).empty());
        CHECK(openAndWait(*restarted.account, true) == UserDataOpenResult::NothingToRestore);
    }

    SECTION("TLS failure leaves startup at the welcome screen")
    {
        HttpRestResponse response;
        response.setErrorData({0, ResponseErrorType::TLSError, {}});
        refresh.callback(response);
        CHECK(observer->wait() == UserDataOpenResult::VerificationFailed);
        CHECK_FALSE(restarted.account->currentSession());
    }
}

TEST_CASE("Startup restores B after A signs out and B signs in", "[AccountRestore]")
{
    const test::TemporaryDirectory storage;
    const test::ScopedStorageRoot storageRoot(storage.path);
    std::optional<UserSession> second;
    {
        RemoteAccountRuntime runtime;
        const auto observer = std::make_shared<SignInResults>();
        runtime.account->signIn(email, password, observer->completion());
        runtime.takeRequest().reply(200, loginPayload);
        REQUIRE(observer->takeResult() == RemoteSignInResult::SignedIn);
        const auto first = runtime.account->currentSession();
        REQUIRE(first);

        REQUIRE(runtime.account->closeUserSession() == UserSessionCloseResult::Closed);
        const auto logout = runtime.takeRequest();
        CHECK(logout.url == "https://gateway.invalid:9443/api/auth/logout");
        logout.reply(503, R"({"code":50300})");
        CHECK(openAndWait(*runtime.account, true) == UserDataOpenResult::NothingToRestore);

        auto payload = std::string(loginPayload);
        payload.replace(payload.find(userId), std::string(userId).size(), "00000000-0000-4000-8000-0000000000bb");
        payload.replace(payload.find("test-refresh"), std::string("test-refresh").size(), "refresh-b");
        runtime.account->signIn("other@example.invalid", password, observer->completion());
        runtime.takeRequest().reply(200, payload);
        REQUIRE(observer->takeResult() == RemoteSignInResult::SignedIn);
        second = runtime.account->currentSession();
        REQUIRE(second);
        CHECK(second->userDataId != first->userDataId);
        CHECK_FALSE(runtime.warehouse->isDatabaseReady(first->dbId));
        CHECK(storedRefreshToken(runtime) == "refresh-b");
    }
    RemoteAccountRuntime restarted;
    const auto observer = std::make_shared<test::OpenResultWaiter>();
    restarted.account->restoreLastSession([observer](UserDataOpenResult result) { observer->finish(result); });
    const auto refresh = restarted.takeRequest();
    CHECK(JsonValue::parse(refresh.body).get("refresh_token").asString() == "refresh-b");
    refresh.reply(200, R"({"code":0,"data":{"access_token":"b.access","refresh_token":"next-b","expires_in":900}})");
    REQUIRE(observer->wait() == UserDataOpenResult::Opened);
    const auto current = restarted.account->currentSession();
    REQUIRE(current);
    CHECK(current->userDataId == second->userDataId);
    CHECK(current->remoteAccount == second->remoteAccount);
}

TEST_CASE("Remote registration logs in only after account creation succeeds", "[AccountRemoteSignIn]")
{
    const test::TemporaryDirectory storage;
    const test::ScopedStorageRoot storageRoot(storage.path);
    RemoteAccountRuntime runtime;
    const auto observer = std::make_shared<SignInResults>();
    runtime.account->registerAndSignIn(email, password, "Test User", observer->completion());
    const auto registration = runtime.takeRequest();
    CHECK(registration.url == "https://gateway.invalid:9443/api/auth/register");
    CHECK(JsonValue::parse(registration.body).get("name").asString() == "Test User");

    SECTION("Registration rejected")
    {
        registration.reply(409, R"({"code":40901})");
        CHECK(observer->takeResult() == RemoteSignInResult::EmailTaken);
        CHECK(runtime.requestsEmpty());
        CHECK_FALSE(runtime.account->currentSession());
    }
    SECTION("Registration succeeded and login failed")
    {
        registration.reply(201, R"({"code":0,"data":{"id":"00000000-0000-4000-8000-0000000000aa","email":"test@example.invalid","name":"Test User"}})");
        const auto login = runtime.takeRequest();
        CHECK(login.url == "https://gateway.invalid:9443/api/auth/login");
        CHECK(JsonValue::parse(login.body).get("email").asString() == email);
        login.reply(401, R"({"code":40103})");
        CHECK(observer->takeResult() == RemoteSignInResult::RegisteredSignInRequired);
        CHECK_FALSE(runtime.account->currentSession());
    }
    SECTION("Registration and login succeeded")
    {
        registration.reply(201, R"({"code":0,"data":{"id":"00000000-0000-4000-8000-0000000000aa","email":"test@example.invalid","name":"Test User"}})");
        runtime.takeRequest().reply(200, loginPayload);
        CHECK(observer->takeResult() == RemoteSignInResult::SignedIn);
        CHECK(runtime.account->currentSession());
    }
}

TEST_CASE("Remote sign-in leaves the guest session active when the account data cannot be opened", "[AccountRemoteSignIn]")
{
    const test::TemporaryDirectory storage;
    const test::ScopedStorageRoot storageRoot(storage.path);
    RemoteAccountRuntime runtime;
    const auto observer = std::make_shared<SignInResults>();
    REQUIRE(openAndWait(*runtime.account) == UserDataOpenResult::Opened);
    const auto guest = runtime.account->currentSession();
    REQUIRE(guest);

    const auto savedId = "11111111-1111-4111-8111-111111111111";
    using Account = db::schema::RemoteAccountTable;
    const auto dbId = runtime.clientInfo->getSharedDatabaseId();
    REQUIRE(dbId);
    REQUIRE(runtime.warehouse->insertIntoDatabase(*dbId, Account::TableName,
        {Account::RemoteUserIdField, Account::UserDataIdField}, {{userId, savedId}}));
    const auto root = std::filesystem::path(runtime.clientInfo->getAppDataStoragePath());
    REQUIRE(std::filesystem::create_directories(root / "users" / savedId / "data.db"));
    runtime.account->signIn(email, password, observer->completion());
    runtime.takeRequest().reply(200, loginPayload);
    CHECK(observer->takeResult() == RemoteSignInResult::LocalDataUnavailable);
    CHECK(runtime.account->currentSession() == guest);
    CHECK(runtime.warehouse->isDatabaseReady(guest->dbId));
}
