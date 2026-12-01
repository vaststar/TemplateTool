#pragma once

#include <QAbstractItemModel>
#include <QString>

#include <vector>

class ChatConversationTreeModel final : public QAbstractItemModel
{
    Q_OBJECT

public:
    struct Conversation
    {
        QString id;
        QString displayName;
        QString preview;
        QString time;

        bool operator==(const Conversation&) const = default;
    };

    struct Group
    {
        QString id;
        QString displayName;
        std::vector<Conversation> conversations;
    };

    enum Role { IdRole = Qt::UserRole + 1, DisplayNameRole, IsGroupRole, PreviewRole, TimeRole };

    explicit ChatConversationTreeModel(QObject* parent = nullptr);
    void replaceGroups(std::vector<Group> groups);
    [[nodiscard]] Q_INVOKABLE QModelIndex indexOfId(const QString& id) const;

    QModelIndex index(int row, int column, const QModelIndex& parent = {}) const override;
    QModelIndex parent(const QModelIndex& index) const override;
    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

private:
    std::vector<Group> m_groups;
};
