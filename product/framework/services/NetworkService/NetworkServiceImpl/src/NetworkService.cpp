#include "NetworkService.h"

#include "NetworkServiceLogger.h"
#include "NetworkHttpManager.h"
#include "NetworkCaBundle.h"

#include <ucf/CoreFramework/ICoreFramework.h>
#include <ucf/services/ClientInfoService/IClientInfoService.h>
#include <ucf/services/NetworkService/NetworkServiceCreator.h>
#include <ucf/utilities/FilePathUtils/FilePathUtils.h>

namespace ucf::service{
/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
////////////////////Start DataPrivate Logic//////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
class NetworkService::DataPrivate{
public:
    explicit DataPrivate(ucf::framework::ICoreFrameworkWPtr coreFramework);
    ucf::framework::ICoreFrameworkWPtr getCoreFramework() const;
    std::shared_ptr<network::http::INetworkHttpManager> getNetworkHttpManager() const;
    void loadAdditionalCaBundle();
private:
    ucf::framework::ICoreFrameworkWPtr mCoreFrameworkWPtr;
    const std::shared_ptr<network::http::NetworkHttpManager> mNetworkHttpManagerPtr;
};

NetworkService::DataPrivate::DataPrivate(ucf::framework::ICoreFrameworkWPtr coreFramework)
    : mCoreFrameworkWPtr(coreFramework)
    , mNetworkHttpManagerPtr(std::make_shared<network::http::NetworkHttpManager>())
{

}

ucf::framework::ICoreFrameworkWPtr NetworkService::DataPrivate::getCoreFramework() const
{
    return mCoreFrameworkWPtr;
}

std::shared_ptr<network::http::INetworkHttpManager> NetworkService::DataPrivate::getNetworkHttpManager() const
{
    return mNetworkHttpManagerPtr;
}

void NetworkService::DataPrivate::loadAdditionalCaBundle()
{
    const auto core = getCoreFramework().lock();
    const auto clientInfo = core ? core->getService<IClientInfoService>().lock() : nullptr;
    if (!clientInfo)
    {
        return;
    }

    const auto appDataRoot = utilities::FilePathUtils::pathFromUtf8(clientInfo->getAppDataStoragePath());
    if (!appDataRoot.empty())
    {
        mNetworkHttpManagerPtr->setAdditionalCaBundle(
            network::readAdditionalCaBundle(appDataRoot / "shared" / "network" / "ca"));
    }
}

/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
////////////////////Finish DataPrivate Logic//////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////

/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
////////////////////Start NetworkService Logic///////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
namespace impl{
std::shared_ptr<INetworkService> createNetworkService(ucf::framework::ICoreFrameworkWPtr coreFramework)
{
    return std::make_shared<NetworkService>(coreFramework);
}
}

NetworkService::NetworkService(ucf::framework::ICoreFrameworkWPtr coreFramework)
    : mDataPrivate(std::make_unique<DataPrivate>(coreFramework))
{
    SERVICE_LOG_DEBUG("NetworkService constructed, address: " << this);
}

NetworkService::~NetworkService()
{
    SERVICE_LOG_DEBUG("NetworkService destroying, address: " << this);
}

network::http::INetworkHttpManagerWPtr NetworkService::getNetworkHttpManager()
{
    return std::weak_ptr(mDataPrivate->getNetworkHttpManager());
}

void NetworkService::initService()
{
    mDataPrivate->loadAdditionalCaBundle();
}

void NetworkService::deinitService()
{
}

std::string NetworkService::getServiceName() const
{
    return "NetworkService";
}

void NetworkService::onCoreFrameworkExit()
{
    SERVICE_LOG_DEBUG(
        "CoreFramework exit notification received, address: "
        << this);
}
/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
////////////////////Finish NetworkService Logic///////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
/////////////////////////////////////////////////////////////////////////////////////
}
