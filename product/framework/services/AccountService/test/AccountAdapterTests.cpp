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
#include <ucf/services/AccountService/IAccountServiceCallback.h>
#include <ucf/services/ClientInfoService/ClientInfoServiceCreator.h>
#include <ucf/services/ClientInfoService/IClientInfoService.h>
#include <ucf/services/DataWarehouseService/DataWarehouseServiceCreator.h>
#include <ucf/services/DataWarehouseService/IDataWarehouseService.h>
#include <ucf/services/DataWarehouseSchema/DataWarehouseSchemas.h>
#include <ucf/services/DataWarehouseService/DatabaseDataRecord.h>
#include <ucf/services/DataWarehouseService/DatabaseConfig.h>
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
using Error = ucf::adapter::AccountErrorKind;
using AdapterAccountError = ucf::adapter::AccountError;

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

    std::optional<AccountLoginResult> result;
    {
        AccountAdapter adapter(fixture.core);
        CHECK(adapter.login("test@example.invalid", "test\"password", [&](auto value) {
            result = std::move(value);
        }) == submittedId);
    }

    REQUIRE(reply);
    fixture.authEndpoint = RemoteServiceEndpoint{
        "https://other.invalid", "https://other.invalid/api/auth"};
    {
        HttpRestResponse response;
        response.setHttpResponseCode(200);
        response.setResponseBody(loginPayload);
        reply(response);
    }
    REQUIRE(result);
    REQUIRE(std::holds_alternative<AccountLogin>(*result));
    const auto& login = std::get<AccountLogin>(*result);
    CHECK(login.user.userId == userId);
    CHECK(login.user.email == "test@example.invalid");
    CHECK(login.user.displayName == "Test User");
    CHECK(login.tokens.accessToken.value == "test.access.token");
    CHECK(login.tokens.refreshToken.value == "test-refresh");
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
    std::optional<AccountLoginResult> result;
    adapter.login("test@example.invalid", "password", [&](auto value) { result = std::move(value); });

    REQUIRE(result);
    REQUIRE(std::holds_alternative<AdapterAccountError>(*result));
    const auto& error = std::get<AdapterAccountError>(*result);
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
    std::optional<AccountLoginResult> result;
    adapter.login("test@example.invalid", "password", [&](auto value) { result = std::move(value); });
    REQUIRE(result);
    REQUIRE(std::holds_alternative<AdapterAccountError>(*result));
    CHECK(std::get<AdapterAccountError>(*result).kind == expected);
}

TEST_CASE("Account adapter reports an endpoint configuration error without sending credentials", "[AccountAdapter]")
{
    AdapterFixture fixture;
    fixture.authEndpoint = RemoteEndpointError::InvalidOrigin;
    FORBID_CALL(*fixture.http, sendHttpRestRequest(_, _, _));

    AccountAdapter adapter(fixture.core);
    std::optional<AccountLoginResult> result;
    CHECK(adapter.login("test@example.invalid", "password", [&](auto value) { result = std::move(value); }).empty());
    REQUIRE(result);
    REQUIRE(std::holds_alternative<AdapterAccountError>(*result));
    const auto& error = std::get<AdapterAccountError>(*result);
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
    std::optional<AccountLoginResult> result;
    CHECK(adapter.login("test@example.invalid", "password", [&](auto value) { result = std::move(value); }).empty());
    REQUIRE(result);
    REQUIRE(std::holds_alternative<AdapterAccountError>(*result));
    CHECK(std::get<AdapterAccountError>(*result).kind ==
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
    std::optional<AccountResult<AccountUser>> registration;
    adapter.registerAccount("test@example.invalid", "test-password", "Test User",
                            [&](auto value) { registration = std::move(value); });
    REQUIRE(registration);
    REQUIRE(std::holds_alternative<AccountUser>(*registration));
    CHECK(std::get<AccountUser>(*registration).userId == userId);

    expectedPath = "/refresh";
    expectedBody = JsonValue::object({{"refresh_token", "old-refresh"}});
    response.setHttpResponseCode(200);
    response.setResponseBody(R"({"code":0,"data":{"access_token":"next.access.token","refresh_token":"rotated-refresh","expires_in":900}})");
    std::optional<AccountResult<AccountTokens>> refreshed;
    adapter.refresh({"old-refresh"}, [&](auto value) { refreshed = std::move(value); });
    REQUIRE(refreshed);
    REQUIRE(std::holds_alternative<AccountTokens>(*refreshed));
    const auto& tokens = std::get<AccountTokens>(*refreshed);
    CHECK(tokens.accessToken.value == "next.access.token");
    CHECK(tokens.refreshToken.value == "rotated-refresh");
    CHECK(tokens.expiresIn == std::chrono::seconds(900));

    expectedPath = "/logout";
    expectedBody = JsonValue::object({{"refresh_token", "rotated-refresh"}});
    response.setResponseBody(R"({"code":0,"data":{"ok":true}})");
    std::optional<AccountResult<bool>> loggedOut;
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

    std::optional<AccountResult<AccountProfile>> result;
    adapter.getProfile({"test.access.token"}, [&](auto value) { result = std::move(value); });
    REQUIRE(result);
    REQUIRE(std::holds_alternative<AccountProfile>(*result));
    const auto& profile = std::get<AccountProfile>(*result);
    CHECK(profile.userId == userId);
    CHECK(profile.displayName.empty());
}

TEST_CASE("Account adapter uses the shared error result for account operations", "[AccountAdapter]")
{
    AdapterFixture fixture;
    AccountAdapter adapter(fixture.core);
    HttpRestResponse response;
    REQUIRE_CALL(*fixture.http, sendHttpRestRequest(_, _, _)).LR_SIDE_EFFECT(_2(response));

    std::optional<AdapterAccountError> error;
    const auto record = [&error](auto result) {
        REQUIRE(std::holds_alternative<AdapterAccountError>(result));
        error = std::get<AdapterAccountError>(result);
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
        adapter.refresh({"old-refresh"}, record);
        REQUIRE(error);
        CHECK(error->kind == Error::InvalidRefreshToken);
        CHECK(error->serviceCode == 40104);
    }
    SECTION("Profile authentication failure")
    {
        response.setHttpResponseCode(401);
        response.setResponseBody(R"({"code":40102})");
        adapter.getProfile({"old.access.token"}, record);
        REQUIRE(error);
        CHECK(error->kind == Error::Unauthorized);
        CHECK(error->serviceCode == 40102);
    }
    SECTION("Logout requires an affirmative result")
    {
        response.setHttpResponseCode(200);
        response.setResponseBody(R"({"code":0,"data":{"ok":false}})");
        adapter.logout({"test-refresh"}, record);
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
    std::optional<AccountResult<AccountProfile>> result;
    CHECK(adapter.getProfile({token}, [&](auto value) { result = std::move(value); }).empty());
    REQUIRE(result);
    REQUIRE(std::holds_alternative<AdapterAccountError>(*result));
    CHECK(std::get<AdapterAccountError>(*result).kind == Error::InvalidInput);
}

TEST_CASE("Account adapter sends saved credentials to the currently configured gateway", "[AccountAdapter]")
{
    AdapterFixture fixture;
    AccountAdapter adapter(fixture.core);
    fixture.authEndpoint = RemoteServiceEndpoint{"https://new.invalid", "https://new.invalid/api/auth"};
    const auto reply = [](const HttpRestRequest& request, const HttpRestResponseCallbackFunc& complete) {
        CHECK(request.getRequestUri() == "https://new.invalid/api/auth/refresh");
        CHECK(JsonValue::parse(request.getPayloadJsonString()).get("refresh_token").asString() == "old-refresh");
        HttpRestResponse response;
        response.setHttpResponseCode(401);
        response.setResponseBody(R"({"code":40104})");
        complete(response);
    };
    REQUIRE_CALL(*fixture.http, sendHttpRestRequest(_, _, _)).LR_SIDE_EFFECT(reply(_1, _2));
    adapter.refresh({"old-refresh"}, [](auto result) {
        CHECK(std::get<AdapterAccountError>(result).kind == Error::InvalidRefreshToken);
    });
}

TEST_CASE("Account adapter rejects missing refresh credentials before sending", "[AccountAdapter]")
{
    AdapterFixture fixture;
    AccountAdapter adapter(fixture.core);
    FORBID_CALL(*fixture.http, sendHttpRestRequest(_, _, _));
    std::optional<AdapterAccountError> error;
    const auto record = [&](auto result) {
        REQUIRE(std::holds_alternative<AdapterAccountError>(result));
        error = std::get<AdapterAccountError>(result);
    };

    SECTION("Refresh")
    {
        CHECK(adapter.refresh({{}}, record).empty());
    }
    SECTION("Logout")
    {
        CHECK(adapter.logout({{}}, record).empty());
    }
    REQUIRE(error);
    CHECK(error->kind == Error::InvalidInput);
}

namespace {

using namespace ucf::service;
using DomainError = ucf::service::AccountError;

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

class AccountRuntime
{
public:
    const std::shared_ptr<ucf::framework::ICoreFramework> core = ucf::framework::createCoreFramework();
    const std::shared_ptr<IDataWarehouseService> warehouse = impl::createDataWarehouseService(core);
    const std::shared_ptr<IClientInfoService> clientInfo = impl::createClientInfoService(core);
    const std::shared_ptr<IAccountService> account = impl::createAccountService(core);

    AccountRuntime()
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

    ~AccountRuntime() { core->exitCoreFramework(); }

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
    SignInCompletion completion()
    {
        return [self = shared_from_this()](ucf::service::AccountResult<AccountSession> result) {
            std::scoped_lock lock(self->mMutex);
            self->mResults.push_back(result);
            self->mChanged.notify_one();
        };
    }

    ucf::service::AccountResult<AccountSession> takeResult()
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
    std::deque<ucf::service::AccountResult<AccountSession>> mResults;
};

struct SessionSwitchObserver final : ucf::service::IAccountServiceCallback
{
    explicit SessionSwitchObserver(const ucf::service::IAccountService& account) : account(account) {}

    void onAccountSessionStarted(const ucf::service::AccountSession&) override { ++started; }
    void onAccountSessionEnded(const ucf::service::AccountSession&, ucf::service::AccountSessionEndReason) override { ++ended; }
    void onAccountSessionSwitched(const ucf::service::AccountSession& previous, const ucf::service::AccountSession& current) override
    {
        ++switched;
        from = previous;
        to = current;
        activeAtSwitch = account.currentSession();
    }

    const ucf::service::IAccountService& account;
    int started = 0;
    int ended = 0;
    int switched = 0;
    std::optional<ucf::service::AccountSession> from;
    std::optional<ucf::service::AccountSession> to;
    std::optional<ucf::service::AccountSession> activeAtSwitch;
};

std::string storedRefreshToken(const AccountRuntime& runtime, const AccountId& id)
{
    using Profile = db::schema::AccountTable;
    const auto dbId = "data:" + id;
    const auto path = std::filesystem::path(runtime.clientInfo->getAppDataStoragePath()) / "users" / id / "data.db";
    REQUIRE(std::filesystem::is_regular_file(path));
    model::SqliteDBConfig config(dbId, path.string());
    const auto opened = runtime.warehouse->initializeDB(config, db::schema::userDatabaseTables());
    REQUIRE(opened != InitializeDBResult::Failed);
    std::string token;
    runtime.warehouse->fetchFromDatabase(dbId, Profile::TableName, {Profile::RefreshTokenField}, {},
        [&](const model::DatabaseDataRecords& rows) {
            REQUIRE(rows.size() == 1);
            token = rows.front().getColumnData(Profile::RefreshTokenField).getStringValue();
        });
    if (opened == InitializeDBResult::Created)
    {
        REQUIRE(runtime.warehouse->closeDB(dbId) == DbCloseResult::Closed);
    }
    return token;
}

constexpr auto email = "test@example.invalid";
constexpr auto password = "test-password";

} // namespace

TEST_CASE("Password sign-in preserves a guest on failure and opens the same account data after restart", "[AccountSignIn]")
{
    const test::TemporaryDirectory storage;
    const test::ScopedStorageRoot storageRoot(storage.path);
    std::optional<AccountSession> firstAccount;
    {
        AccountRuntime runtime;
        const auto observer = std::make_shared<SignInResults>();
        REQUIRE(std::holds_alternative<AccountSession>(ucf::service::test::openGuest(*runtime.account)));
        const auto guest = runtime.account->currentSession();
        REQUIRE(guest);
        const auto sessionObserver = std::make_shared<SessionSwitchObserver>(*runtime.account);
        runtime.account->registerCallback(sessionObserver);

        runtime.account->signIn(PasswordSignIn{email, password}, observer->completion());
        const auto denied = runtime.takeRequest();
        CHECK(denied.url == "https://gateway.invalid:9443/api/auth/login");
        CHECK(std::get<DomainError>(ucf::service::test::signOutAndWait(*runtime.account)) == DomainError::Busy);
        denied.reply(401, R"({"code":40103})");
        CHECK(std::get<DomainError>(observer->takeResult()) == DomainError::InvalidCredentials);
        CHECK(runtime.account->currentSession() == guest);
        CHECK(runtime.warehouse->isDatabaseReady(guest->dbId));

        runtime.warehouse->fetchFromDatabase(guest->dbId, db::schema::UserContactTable::TableName,
            {db::schema::UserContactTable::ContactIdField}, {}, [&](const model::DatabaseDataRecords&) {
                runtime.account->signIn(PasswordSignIn{email, password}, observer->completion());
                runtime.takeRequest().reply(200, loginPayload);
                CHECK(std::get<DomainError>(observer->takeResult()) == DomainError::Busy);
                CHECK(runtime.account->currentSession() == guest);
            });

        runtime.account->signIn(PasswordSignIn{email, password}, observer->completion());
        runtime.takeRequest().reply(200, loginPayload);
        CHECK(std::holds_alternative<AccountSession>(observer->takeResult()));
        firstAccount = runtime.account->currentSession();
        REQUIRE(firstAccount);
        CHECK(firstAccount->account == Account{userId, AccountKind::Registered, "Test User"});
        CHECK(firstAccount->account.id != guest->account.id);
        CHECK_FALSE(runtime.warehouse->isDatabaseReady(guest->dbId));
        CHECK(runtime.warehouse->isDatabaseReady(firstAccount->dbId));
        CHECK(sessionObserver->started == 0);
        CHECK(sessionObserver->ended == 0);
        CHECK(sessionObserver->switched == 1);
        CHECK(sessionObserver->from == guest);
        CHECK(sessionObserver->to == firstAccount);
        CHECK(sessionObserver->activeAtSwitch == firstAccount);
    }
    {
        AccountRuntime runtime;
        const auto observer = std::make_shared<SignInResults>();
        runtime.account->signIn(PasswordSignIn{email, password}, observer->completion());
        runtime.takeRequest().reply(200, loginPayload);
        CHECK(std::holds_alternative<AccountSession>(observer->takeResult()));
        const auto reopened = runtime.account->currentSession();
        REQUIRE(reopened);
        CHECK(reopened->account.id == firstAccount->account.id);
        CHECK(reopened->dbId == firstAccount->dbId);
        CHECK(reopened->id != firstAccount->id);

        runtime.account->signIn(PasswordSignIn{"other@example.invalid", password}, observer->completion());
        CHECK(std::get<DomainError>(observer->takeResult()) == DomainError::AlreadySignedIn);
        const auto registration = ucf::service::test::waitForAccountResult<Account>([&](auto done) {
            runtime.account->registerAccount({{"other@example.invalid", password}, "Another User"}, std::move(done));
        });
        CHECK(std::get<DomainError>(registration) == DomainError::AlreadySignedIn);
        CHECK(runtime.requestsEmpty());
        CHECK(runtime.account->currentSession() == reopened);

        CHECK(std::holds_alternative<std::monostate>(ucf::service::test::signOutAndWait(*runtime.account)));
        CHECK_FALSE(runtime.warehouse->isDatabaseReady(reopened->dbId));
        CHECK_FALSE(runtime.account->currentSession());
        CHECK_FALSE(runtime.account->accessToken(reopened->account.id, reopened->id));
        const auto logout = runtime.takeRequest();
        CHECK(logout.url == "https://gateway.invalid:9443/api/auth/logout");
        CHECK(JsonValue::parse(logout.body).get("refresh_token").asString() == "test-refresh");
        logout.reply(503, R"({"code":50300})");
        CHECK_FALSE(runtime.account->currentSession());

        runtime.account->signIn(PasswordSignIn{email, password}, observer->completion());
        runtime.takeRequest().reply(200, loginPayload);
        CHECK(std::holds_alternative<AccountSession>(observer->takeResult()));
        const auto signedIn = runtime.account->currentSession();
        REQUIRE(signedIn);
        CHECK(signedIn->account.id == reopened->account.id);
        CHECK(signedIn->id != reopened->id);
    }
}

TEST_CASE("Startup opens the saved account before background renewal", "[AccountRestore]")
{
    const test::TemporaryDirectory storage;
    const test::ScopedStorageRoot storageRoot(storage.path);
    SessionId firstSessionId;
    {
        AccountRuntime runtime;
        const auto observer = std::make_shared<SignInResults>();
        runtime.account->signIn(PasswordSignIn{email, password}, observer->completion());
        runtime.takeRequest().reply(200, loginPayload);
        const auto session = std::get<AccountSession>(observer->takeResult());
        firstSessionId = session.id;
        CHECK(storedRefreshToken(runtime, userId) == "test-refresh");
    }

    AccountRuntime restarted;
    const auto observer = std::make_shared<SignInResults>();
    const auto lastId = std::get<std::optional<AccountId>>(ucf::service::test::readLastAccountId(*restarted.account));
    REQUIRE(lastId);
    restarted.account->signIn(SavedSignIn{*lastId}, observer->completion());
    const auto current = std::get<AccountSession>(observer->takeResult());
    const auto refresh = restarted.takeRequest();
    CHECK(refresh.url == "https://gateway.invalid:9443/api/auth/refresh");
    CHECK(JsonValue::parse(refresh.body).get("refresh_token").asString() == "test-refresh");
    CHECK(current.account == Account{userId, AccountKind::Registered, "Test User"});
    CHECK(current.id != firstSessionId);
    CHECK(restarted.account->currentSession() == current);
    CHECK(restarted.warehouse->isDatabaseReady(current.dbId));
    CHECK_FALSE(restarted.account->accessToken(current.account.id, current.id));

    SECTION("Renewal replaces the credential without reopening the session")
    {
        refresh.reply(200, R"({"code":0,"data":{"access_token":"next.access","refresh_token":"next-refresh","expires_in":900}})");
        CHECK(std::get<std::optional<AccountId>>(ucf::service::test::readLastAccountId(*restarted.account)) == lastId);
        CHECK(restarted.account->currentSession() == current);
        const auto token = restarted.account->accessToken(current.account.id, current.id);
        REQUIRE(token);
        CHECK(token->value == "next.access");
        CHECK_FALSE(restarted.account->accessToken(current.account.id, firstSessionId));
        CHECK_FALSE(restarted.account->accessToken(AccountId{GuestAccountId}, current.id));
        CHECK(storedRefreshToken(restarted, userId) == "next-refresh");
    }

    SECTION("A transient request failure keeps the session and credential")
    {
        const auto error = GENERATE(ResponseErrorType::TimeoutError, ResponseErrorType::TLSError);
        HttpRestResponse response;
        response.setErrorData({0, error, {}});
        refresh.callback(response);
        CHECK(std::get<std::optional<AccountId>>(ucf::service::test::readLastAccountId(*restarted.account)) == lastId);
        CHECK(restarted.account->currentSession() == current);
        CHECK(storedRefreshToken(restarted, userId) == "test-refresh");
    }

    SECTION("A generic unauthorized response does not revoke the credential")
    {
        refresh.reply(401, R"({"code":40101})");
        CHECK(std::get<std::optional<AccountId>>(ucf::service::test::readLastAccountId(*restarted.account)) == lastId);
        CHECK(restarted.account->currentSession() == current);
        CHECK(storedRefreshToken(restarted, userId) == "test-refresh");
    }

    SECTION("An explicitly rejected token clears only that account's login")
    {
        refresh.reply(401, R"({"code":40104})");
        CHECK(std::get<std::optional<AccountId>>(ucf::service::test::readLastAccountId(*restarted.account)) == std::nullopt);
        CHECK_FALSE(restarted.account->currentSession());
        CHECK(storedRefreshToken(restarted, userId).empty());
    }

    SECTION("A late renewal after sign-out is revoked without restoring the old account")
    {
        REQUIRE(std::holds_alternative<std::monostate>(ucf::service::test::signOutAndWait(*restarted.account)));
        auto logout = restarted.takeRequest();
        CHECK(JsonValue::parse(logout.body).get("refresh_token").asString() == "test-refresh");
        logout.reply(200, R"({"code":0,"data":{"ok":true}})");
        refresh.reply(200, R"({"code":0,"data":{"access_token":"next.access","refresh_token":"next-refresh","expires_in":900}})");
        logout = restarted.takeRequest();
        CHECK(JsonValue::parse(logout.body).get("refresh_token").asString() == "next-refresh");
        logout.reply(200, R"({"code":0,"data":{"ok":true}})");
        CHECK_FALSE(restarted.account->currentSession());
        CHECK(storedRefreshToken(restarted, userId).empty());
    }
}

TEST_CASE("Startup selects B without changing A's separate account database", "[AccountRestore]")
{
    const test::TemporaryDirectory storage;
    const test::ScopedStorageRoot storageRoot(storage.path);
    const auto explicitSignOut = GENERATE(true, false);
    const auto observer = std::make_shared<SignInResults>();
    constexpr auto secondId = "00000000-0000-4000-8000-0000000000bb";
    {
        AccountRuntime runtime;
        runtime.account->signIn(PasswordSignIn{email, password}, observer->completion());
        runtime.takeRequest().reply(200, loginPayload);
        REQUIRE(std::holds_alternative<AccountSession>(observer->takeResult()));
        if (explicitSignOut)
        {
            REQUIRE(std::holds_alternative<std::monostate>(ucf::service::test::signOutAndWait(*runtime.account)));
            const auto logout = runtime.takeRequest();
            CHECK(logout.url == "https://gateway.invalid:9443/api/auth/logout");
            logout.reply(503, R"({"code":50300})");
            CHECK(std::get<std::optional<AccountId>>(ucf::service::test::readLastAccountId(*runtime.account)) == std::nullopt);
        }
    }
    {
        AccountRuntime runtime;
        auto payload = std::string(loginPayload);
        payload.replace(payload.find(userId), std::string(userId).size(), secondId);
        payload.replace(payload.find("test-refresh"), std::string("test-refresh").size(), "refresh-b");
        runtime.account->signIn(PasswordSignIn{"other@example.invalid", password}, observer->completion());
        runtime.takeRequest().reply(200, payload);
        const auto second = std::get<AccountSession>(observer->takeResult());
        CHECK(second.account.id == secondId);
        CHECK(storedRefreshToken(runtime, userId) == (explicitSignOut ? "" : "test-refresh"));
        CHECK(storedRefreshToken(runtime, secondId) == "refresh-b");
    }
    AccountRuntime restarted;
    const auto lastId = std::get<std::optional<AccountId>>(ucf::service::test::readLastAccountId(*restarted.account));
    REQUIRE(lastId == secondId);
    restarted.account->signIn(SavedSignIn{*lastId}, observer->completion());
    const auto refresh = restarted.takeRequest();
    CHECK(JsonValue::parse(refresh.body).get("refresh_token").asString() == "refresh-b");
    refresh.reply(200, R"({"code":0,"data":{"access_token":"b.access","refresh_token":"next-b","expires_in":900}})");
    CHECK(std::get<AccountSession>(observer->takeResult()).account.id == secondId);
    CHECK(std::get<std::optional<AccountId>>(ucf::service::test::readLastAccountId(*restarted.account)) == lastId);
    CHECK(storedRefreshToken(restarted, userId) == (explicitSignOut ? "" : "test-refresh"));
    CHECK(storedRefreshToken(restarted, secondId) == "next-b");
}

TEST_CASE("Registration creates the account independently of starting a session", "[AccountSignIn]")
{
    const test::TemporaryDirectory storage;
    const test::ScopedStorageRoot storageRoot(storage.path);
    AccountRuntime runtime;
    auto result = std::async(std::launch::async, [&] {
        return ucf::service::test::waitForAccountResult<Account>([&](auto done) {
            runtime.account->registerAccount({{email, password}, "Test User"}, std::move(done));
        });
    });
    const auto registration = runtime.takeRequest();
    CHECK(registration.url == "https://gateway.invalid:9443/api/auth/register");
    CHECK(JsonValue::parse(registration.body).get("name").asString() == "Test User");

    SECTION("Registration rejected")
    {
        registration.reply(409, R"({"code":40901})");
        CHECK(std::get<DomainError>(result.get()) == DomainError::EmailTaken);
    }
    SECTION("Registration succeeded")
    {
        registration.reply(201, R"({"code":0,"data":{"id":"00000000-0000-4000-8000-0000000000aa","email":"test@example.invalid","name":"Test User"}})");
        CHECK(std::get<Account>(result.get()).id == userId);
    }
    CHECK(runtime.requestsEmpty());
    CHECK_FALSE(runtime.account->currentSession());

    CHECK(std::get<DomainError>(ucf::service::test::signOutAndWait(*runtime.account)) == DomainError::NoSession);
    const auto invalidRegistration = ucf::service::test::waitForAccountResult<Account>([&](auto done) {
        runtime.account->registerAccount({{"", password}, "Test User"}, std::move(done));
    });
    CHECK(std::get<DomainError>(invalidRegistration) == DomainError::InvalidInput);

    const auto signIn = std::make_shared<SignInResults>();
    runtime.account->signIn(PasswordSignIn{email, ""}, signIn->completion());
    CHECK(std::get<DomainError>(signIn->takeResult()) == DomainError::InvalidInput);
    CHECK(std::holds_alternative<AccountSession>(ucf::service::test::openGuest(*runtime.account)));
    CHECK(runtime.requestsEmpty());
}

TEST_CASE("Password sign-in leaves the guest session active when the account data cannot be opened", "[AccountSignIn]")
{
    const test::TemporaryDirectory storage;
    const test::ScopedStorageRoot storageRoot(storage.path);
    AccountRuntime runtime;
    const auto observer = std::make_shared<SignInResults>();
    REQUIRE(std::holds_alternative<AccountSession>(ucf::service::test::openGuest(*runtime.account)));
    const auto guest = runtime.account->currentSession();
    REQUIRE(guest);

    const auto root = std::filesystem::path(runtime.clientInfo->getAppDataStoragePath());
    REQUIRE(std::filesystem::create_directories(root / "users" / userId / "data.db"));
    runtime.account->signIn(PasswordSignIn{email, password}, observer->completion());
    runtime.takeRequest().reply(200, loginPayload);
    CHECK(std::get<DomainError>(observer->takeResult()) == DomainError::LocalDataUnavailable);
    CHECK(runtime.account->currentSession() == guest);
    CHECK(runtime.warehouse->isDatabaseReady(guest->dbId));
}
