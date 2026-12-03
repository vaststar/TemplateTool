#include "UIEvents/UIAccountSessionEvents.h"

QEvent::Type UIAccountSignedInEvent::eventType()
{
    static const auto type = static_cast<QEvent::Type>(QEvent::registerEventType());
    return type;
}

UIAccountSignedInEvent::UIAccountSignedInEvent()
    : UIManager::UIEvent<UIAccountSignedInEvent>(eventType())
{
}

QEvent::Type UIAccountSignOutRequestedEvent::eventType()
{
    static const auto type = static_cast<QEvent::Type>(QEvent::registerEventType());
    return type;
}

UIAccountSignOutRequestedEvent::UIAccountSignOutRequestedEvent()
    : UIManager::UIEvent<UIAccountSignOutRequestedEvent>(eventType())
{
}

QEvent::Type UIAccountSignOutFinishedEvent::eventType()
{
    static const auto type = static_cast<QEvent::Type>(QEvent::registerEventType());
    return type;
}

UIAccountSignOutFinishedEvent::UIAccountSignOutFinishedEvent(Result outcome)
    : UIManager::UIEvent<UIAccountSignOutFinishedEvent>(eventType())
    , result(outcome)
{
}
