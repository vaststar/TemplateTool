#include "FeatureSettingsManager.h"

#include <utility>

#include <ucf/CoreFramework/ICoreFramework.h>
#include <ucf/services/AccountService/IAccountService.h>

#include "FeatureSettingsModel.h"

namespace ucf::service {
namespace {

bool sameSession(const UserSession& left, const UserSession& right)
{
    return left.sessionId == right.sessionId && left.userDataId == right.userDataId && left.dbId == right.dbId;
}

} // namespace

FeatureSettingsManager::FeatureSettingsManager(ucf::framework::ICoreFrameworkWPtr coreFramework)
    : mCoreFrameworkWPtr(coreFramework)
    , mModel(std::make_unique<FeatureSettingsModel>(coreFramework))
{
}

FeatureSettingsManager::~FeatureSettingsManager() = default;

model::ScreenshotFeatureSettings FeatureSettingsManager::getScreenshotSettings() const
{
    std::scoped_lock lock(mMutex);
    const auto session = selectedSettingsLocked();
    return session ? mModel->getScreenshotSettings(session->userDataId) : model::ScreenshotFeatureSettings{};
}

model::RecordingFeatureSettings FeatureSettingsManager::getRecordingSettings() const
{
    std::scoped_lock lock(mMutex);
    const auto session = selectedSettingsLocked();
    return session ? mModel->getRecordingSettings(session->userDataId) : model::RecordingFeatureSettings{};
}

bool FeatureSettingsManager::updateScreenshotSettings(const model::ScreenshotFeatureSettings& settings,
                                                       const std::function<void()>& changed)
{
    return updateSettings(settings, &FeatureSettingsModel::updateScreenshotSettings, changed);
}

bool FeatureSettingsManager::updateRecordingSettings(const model::RecordingFeatureSettings& settings,
                                                      const std::function<void()>& changed)
{
    return updateSettings(settings, &FeatureSettingsModel::updateRecordingSettings, changed);
}

template <typename Settings, typename Update>
bool FeatureSettingsManager::updateSettings(const Settings& settings, Update update,
                                            const std::function<void()>& changed)
{
    std::optional<UserSession> session;
    bool persisted;
    {
        // Keep user selection stable through the synchronous database write.
        std::scoped_lock lock(mMutex);
        session = selectedSettingsLocked();
        if (!session)
        {
            return false;
        }
        persisted = ((*mModel).*update)(session->userDataId, session->dbId, settings);
    }
    if (isSelected(*session))
    {
        changed();
    }
    return persisted;
}

void FeatureSettingsManager::activate()
{
    std::scoped_lock lock(mMutex);
    mActive = true;
}

void FeatureSettingsManager::deactivate()
{
    std::scoped_lock lock(mMutex);
    mActive = false;
    clearSelectionLocked();
}

void FeatureSettingsManager::clearSelectionLocked()
{
    if (mSession)
    {
        mModel->eraseSettings(mSession->userDataId);
        mSession.reset();
    }
}

std::optional<UserSession> FeatureSettingsManager::accountSession() const
{
    const auto core = mCoreFrameworkWPtr.lock();
    const auto account = core ? core->getService<IAccountService>().lock() : nullptr;
    return account ? account->currentSession() : std::nullopt;
}

std::optional<UserSession> FeatureSettingsManager::selectedSettingsLocked() const
{
    if (mSession)
    {
        const auto current = accountSession();
        if (current && sameSession(*current, *mSession))
        {
            return current;
        }
    }
    return std::nullopt;
}

bool FeatureSettingsManager::isSelected(const UserSession& session) const
{
    std::scoped_lock lock(mMutex);
    const auto selected = selectedSettingsLocked();
    return selected && sameSession(*selected, session);
}

void FeatureSettingsManager::onUserSessionOpened(const UserSession& session, std::function<void()> ready)
{
    std::size_t attempt;
    {
        std::scoped_lock lock(mMutex);
        if (!mActive || mSession ||
            session.userDataId.empty() || session.sessionId.empty() || session.dbId.empty())
        {
            return;
        }
        const auto current = accountSession();
        if (!current || !sameSession(*current, session))
        {
            return;
        }
        mSession = current;
        attempt = ++mLoadAttempt;
    }
    loadSettings(session, attempt, std::move(ready));
}

void FeatureSettingsManager::onUserSessionClosed(const UserSession& session)
{
    std::scoped_lock lock(mMutex);
    if (mSession && sameSession(*mSession, session))
    {
        clearSelectionLocked();
    }
}

void FeatureSettingsManager::loadSettings(const UserSession& session, std::size_t attempt,
                                          std::function<void()> ready)
{
    mModel->loadSettings(session.dbId, [weakSelf = weak_from_this(), session, attempt, ready = std::move(ready)]
            (FeatureSettingsModel::Settings settings) {
        const auto self = weakSelf.lock();
        if (!self)
        {
            return;
        }
        {
            std::scoped_lock lock(self->mMutex);
            const auto selected = self->selectedSettingsLocked();
            if (!selected || !sameSession(*selected, session) || attempt != self->mLoadAttempt)
            {
                return;
            }
            self->mModel->applyLoadedSettings(session.userDataId, std::move(settings));
        }
        if (self->isSelected(session))
        {
            ready();
        }
    });
}

} // namespace ucf::service
