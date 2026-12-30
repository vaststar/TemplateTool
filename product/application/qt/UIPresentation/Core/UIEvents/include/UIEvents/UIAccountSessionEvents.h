#pragma once

#include <UIEventBus/UIEvent.h>
#include <UIEvents/UIEventsExport.h>

namespace commonHead::viewModels {
enum class UserDataOpenResult;
}

class UIEvents_EXPORT UIStartupSessionFinishedEvent final : public UIManager::UIEvent<UIStartupSessionFinishedEvent>
{
public:
    explicit UIStartupSessionFinishedEvent(commonHead::viewModels::UserDataOpenResult outcome);
    static QEvent::Type eventType();

    const commonHead::viewModels::UserDataOpenResult result;
};

class UIEvents_EXPORT UIUserSessionOpenedEvent final : public UIManager::UIEvent<UIUserSessionOpenedEvent>
{
public:
    UIUserSessionOpenedEvent();
    static QEvent::Type eventType();
};

class UIEvents_EXPORT UIUserSessionCloseRequestedEvent final : public UIManager::UIEvent<UIUserSessionCloseRequestedEvent>
{
public:
    UIUserSessionCloseRequestedEvent();
    static QEvent::Type eventType();
};

class UIEvents_EXPORT UIUserSessionCloseFinishedEvent final : public UIManager::UIEvent<UIUserSessionCloseFinishedEvent>
{
public:
    enum class Result
    {
        Closed,
        Busy,
        Failed
    };

    explicit UIUserSessionCloseFinishedEvent(Result outcome);
    static QEvent::Type eventType();

    const Result result;
};

class UIEvents_EXPORT UIRemoteSignInRequestedEvent final : public UIManager::UIEvent<UIRemoteSignInRequestedEvent>
{
public:
    UIRemoteSignInRequestedEvent();
    static QEvent::Type eventType();
};
