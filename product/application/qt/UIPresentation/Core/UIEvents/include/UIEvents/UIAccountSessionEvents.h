#pragma once

#include <UIEventBus/UIEvent.h>
#include <UIEvents/UIEventsExport.h>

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

class UIEvents_EXPORT UIAccountSignInRequestedEvent final : public UIManager::UIEvent<UIAccountSignInRequestedEvent>
{
public:
    UIAccountSignInRequestedEvent();
    static QEvent::Type eventType();
};
