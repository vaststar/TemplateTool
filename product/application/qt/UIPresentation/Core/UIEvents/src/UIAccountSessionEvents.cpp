#include "UIEvents/UIAccountSessionEvents.h"

QEvent::Type UIUserSessionCloseRequestedEvent::eventType()
{
    static const auto type = static_cast<QEvent::Type>(QEvent::registerEventType());
    return type;
}

UIUserSessionCloseRequestedEvent::UIUserSessionCloseRequestedEvent()
    : UIManager::UIEvent<UIUserSessionCloseRequestedEvent>(eventType())
{
}

QEvent::Type UIUserSessionCloseFinishedEvent::eventType()
{
    static const auto type = static_cast<QEvent::Type>(QEvent::registerEventType());
    return type;
}

UIUserSessionCloseFinishedEvent::UIUserSessionCloseFinishedEvent(Result outcome)
    : UIManager::UIEvent<UIUserSessionCloseFinishedEvent>(eventType())
    , result(std::move(outcome))
{
}

QEvent::Type UIAccountSignInRequestedEvent::eventType()
{
    static const auto type = static_cast<QEvent::Type>(QEvent::registerEventType());
    return type;
}

UIAccountSignInRequestedEvent::UIAccountSignInRequestedEvent()
    : UIManager::UIEvent<UIAccountSignInRequestedEvent>(eventType())
{
}
