#pragma once

#include <memory>

#include <QAbstractItemModel>
#include <QHash>
#include <QPointer>
#include <QString>
#include <QtQml>
#include <QVariantList>
#include <QVariantMap>
#include <QWindow>

#include <UIViewCore/UIViewController.h>

namespace commonHead::viewModels {
class IChatViewModel;
}

namespace UIViewModelSignalBridge {
class ChatViewModelEmitter;
}

class ChatConversationTreeModel;

class ChatPageController : public UIViewController
{
    Q_OBJECT
    QML_ELEMENT

    Q_PROPERTY(bool ready READ ready NOTIFY statusChanged)
    Q_PROPERTY(QString error READ error NOTIFY statusChanged)
    Q_PROPERTY(QAbstractItemModel* conversationTreeModel READ conversationTreeModel CONSTANT)
    Q_PROPERTY(bool hasConversations READ hasConversations NOTIFY hasConversationsChanged)
    Q_PROPERTY(QVariantList groupOptions READ groupOptions NOTIFY groupOptionsChanged)
    Q_PROPERTY(QVariantMap conversation READ conversation NOTIFY conversationChanged)
    Q_PROPERTY(QVariantList messages READ messages NOTIFY messagesChanged)
    Q_PROPERTY(ConnectionState connectionState READ connectionState NOTIFY connectionChanged)
    Q_PROPERTY(QString connectionError READ connectionError NOTIFY connectionChanged)
    Q_PROPERTY(bool inviteAvailable READ inviteAvailable NOTIFY connectionChanged)
    Q_PROPERTY(bool answerAvailable READ answerAvailable NOTIFY connectionChanged)
    Q_PROPERTY(QString localFingerprint READ localFingerprint NOTIFY connectionChanged)
    Q_PROPERTY(QString remoteFingerprint READ remoteFingerprint NOTIFY connectionChanged)
    Q_PROPERTY(bool dialogOpen READ dialogOpen NOTIFY dialogOpenChanged)

public:
    enum ConnectionState { Disconnected, PreparingInvite, AwaitingAnswer, Connecting,
                           VerifyPeer, Connected, Failed };
    Q_ENUM(ConnectionState)

    explicit ChatPageController(QObject* parent = nullptr);
    ~ChatPageController() override;

    bool ready() const { return m_ready; }
    QString error() const { return m_error; }
    QAbstractItemModel* conversationTreeModel() const;
    bool hasConversations() const { return m_hasConversations; }
    QVariantList groupOptions() const { return m_groupOptions; }
    QVariantMap conversation() const { return m_conversation; }
    QVariantList messages() const { return m_messages; }
    ConnectionState connectionState() const { return m_connectionState; }
    QString connectionError() const { return m_connectionError; }
    bool inviteAvailable() const { return !m_invite.isEmpty(); }
    bool answerAvailable() const { return !m_answer.isEmpty(); }
    QString localFingerprint() const { return m_localFingerprint; }
    QString remoteFingerprint() const { return m_remoteFingerprint; }
    bool dialogOpen() const { return m_dialog && m_dialog->isVisible(); }

    void openContact(const QString& contactId, const QString& displayName);
    Q_INVOKABLE void selectConversation(const QString& conversationId);
    Q_INVOKABLE QModelIndex conversationTreeIndex(const QString& conversationId) const;
    Q_INVOKABLE bool createGroup(const QString& name);
    Q_INVOKABLE bool renameGroup(const QString& groupId, const QString& name);
    Q_INVOKABLE void moveConversation(const QString& groupId);
    Q_INVOKABLE void deleteGroup(const QString& groupId);
    Q_INVOKABLE void openGroupEditor(const QString& groupId, const QString& name, QWindow* parentWindow);
    Q_INVOKABLE void openGroupDeleteDialog(const QString& groupId, const QString& name, QWindow* parentWindow);

    Q_INVOKABLE void openInviteDialog(bool acceptingAnswer, QWindow* parentWindow);
    Q_INVOKABLE void createInvite();
    Q_INVOKABLE bool acceptInvite(const QString& text, bool linkSelectedContact);
    Q_INVOKABLE bool applyAnswer(const QString& text);
    Q_INVOKABLE bool copyInvite() const;
    Q_INVOKABLE bool copyAnswer() const;
    Q_INVOKABLE void verifyPeer();
    Q_INVOKABLE void disconnectPeer();
    Q_INVOKABLE bool sendText(const QString& text, const QString& replyToMessageId);
    Q_INVOKABLE int messageIndex(const QString& messageId) const;

signals:
    void statusChanged();
    void conversationRevealRequested(const QString& conversationId);
    void hasConversationsChanged();
    void groupOptionsChanged();
    void conversationChanged();
    void messagesChanged();
    void connectionChanged();
    void dialogOpenChanged();

protected:
    void init() override;
    void onLanguageChanged() override;

private:
    void refresh();
    void showDialog(const QString& resource, QVariantMap properties, QWindow* parentWindow);

    ChatConversationTreeModel* const m_conversationTreeModel;
    std::shared_ptr<commonHead::viewModels::IChatViewModel> m_viewModel;
    std::shared_ptr<UIViewModelSignalBridge::ChatViewModelEmitter> m_emitter;
    QString m_selectedId;
    QString m_pendingContactId;
    QString m_pendingContactName;
    bool m_revealSelected = false;

    bool m_ready = false;
    bool m_hasConversations = false;
    QString m_error;
    QVariantList m_groupOptions;
    QVariantMap m_conversation;
    QVariantList m_messages;
    QHash<QString, int> m_messageIndexes;
    ConnectionState m_connectionState = Disconnected;
    QString m_connectionError;
    QString m_invite;
    QString m_answer;
    QString m_localFingerprint;
    QString m_remoteFingerprint;
    QPointer<QWindow> m_dialog;
};
