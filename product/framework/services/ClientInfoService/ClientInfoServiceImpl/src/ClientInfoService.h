#pragma once

#include <atomic>
#include <memory>
#include <vector>
#include <typeindex>

#include <ucf/utilities/NotificationHelper/NotificationHelper.h>

#include <ucf/CoreFramework/CoreFrameworkCallbackDefault.h>
#include <ucf/services/ClientInfoService/IClientInfoService.h>
#include <ucf/services/ClientInfoService/ClientInfoServiceImplExport.h>
#include <ucf/services/DataWarehouseService/IDataWarehouseServiceCallback.h>

#include "ClientInfoNotificationSink.h"

namespace ucf::service{
class CLIENT_INFO_SERVICE_IMPL_API ClientInfoService final: public virtual IClientInfoService,
                               public virtual ucf::utilities::NotificationHelper<IClientInfoServiceCallback>,
                               public ucf::framework::CoreFrameworkCallbackDefault,
                               public ucf::service::IDataWarehouseServiceCallback,
                               public IClientInfoNotificationSink,
                               public std::enable_shared_from_this<ClientInfoService>
{
public:
    explicit ClientInfoService(ucf::framework::ICoreFrameworkWPtr coreFramework);
    virtual ~ClientInfoService();
    ClientInfoService(const ClientInfoService&) = delete;
    ClientInfoService(ClientInfoService&&) = delete;
    ClientInfoService& operator=(const ClientInfoService&) = delete;
    ClientInfoService& operator=(ClientInfoService&&) = delete;

public:
    //IService
    virtual std::string getServiceName() const override;
    virtual std::vector<ServiceDependency> dependencies() const override;

    //ICoreFrameworkCallback
    virtual void onServiceInitialized() override;
    virtual void onCoreFrameworkExit() override;

    //IDataWarehouseServiceCallback
    virtual void OnDatabaseInitialized(const std::string& dbId) override;

    //IClientInfoService
    virtual model::Version getApplicationVersion() const override;

    virtual model::ProductInfo getProductInfo() const override;

    virtual model::LanguageType getApplicationLanguage() const override;
    virtual void setApplicationLanguage(model::LanguageType languageType) override;
    virtual std::vector<model::LanguageType> getSupportedLanguages() const override;

    virtual void setCurrentThemeType(model::ThemeType themeType) override;
    virtual model::ThemeType getCurrentThemeType() const override;
    virtual std::vector<model::ThemeType> getSupportedThemeTypes() const override;

    virtual model::SqliteDBConfig getSharedDBConfig() const override;

    virtual std::string getAppDataStoragePath() const override;
    virtual std::string getAppLogStoragePath() const override;
    virtual std::string getAppCrashStoragePath() const override;
    virtual std::string getAppHangStoragePath() const override;
    virtual std::string getAppCacheStoragePath() const override;
    virtual std::string getAppTempStoragePath() const override;

    virtual std::string getMiniAppPackageStoragePath() const override;
    virtual std::string getMiniAppDataStoragePath() const override;
    virtual std::string getMiniAppCacheStoragePath() const override;

    virtual std::string getExecutablePath() const override;
    virtual std::string getInstallDirectory() const override;

    virtual void initializeAppClient() override;
    bool initializeSharedDatabase() override;
    virtual bool isClientInfoReady() const override;

    // IClientInfoNotificationSink — translate model events to outward callbacks.
    void onClientInfoReady() override;
    void onClientInfoLoadFailed(ClientInfoLoadError error) override;
    void onClientLanguageChanged(model::LanguageType languageType) override;
    void onClientThemeChanged(model::ThemeType themeType) override;
protected:
    //IService
    virtual void initService() override;
    virtual void deinitService() override;
private:
    void printClientInfo() const;
    void printBuildInfo() const;
private:
    class DataPrivate;
    std::unique_ptr<DataPrivate> mDataPrivate;
    std::atomic_bool mSharedDatabaseReady{false};
};
}
