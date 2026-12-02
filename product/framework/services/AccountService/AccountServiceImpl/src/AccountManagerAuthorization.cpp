#include "AccountManager.h"
#include "AccountModel.h"

namespace ucf::service {

bool AccountManager::verifyAutoLogin(const std::string& userId) const
{
    return mAccountModel->loadLocalProfileRestorePermission(userId).value_or(false);
}

} // namespace ucf::service
