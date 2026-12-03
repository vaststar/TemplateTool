#pragma once

#include <UIEventBus/UIEvent.h>
#include <UIEvents/UIEventsExport.h>

class UIEvents_EXPORT UIAccountSignedInEvent final : public UIManager::UIEvent<UIAccountSignedInEvent>
{
public:
    UIAccountSignedInEvent();
    static QEvent::Type eventType();
};

class UIEvents_EXPORT UIAccountSignOutRequestedEvent final : public UIManager::UIEvent<UIAccountSignOutRequestedEvent>
{
public:
    UIAccountSignOutRequestedEvent();
    static QEvent::Type eventType();
};

class UIEvents_EXPORT UIAccountSignOutFinishedEvent final : public UIManager::UIEvent<UIAccountSignOutFinishedEvent>
{
public:
    enum class Result
    {
        SignedOut,
        Busy,
        Failed
    };

    explicit UIAccountSignOutFinishedEvent(Result outcome);
    static QEvent::Type eventType();

    const Result result;
};
