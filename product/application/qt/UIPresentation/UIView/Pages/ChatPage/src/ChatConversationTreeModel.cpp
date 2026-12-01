#include "ChatPage/ChatConversationTreeModel.h"

#include <algorithm>
#include <utility>

ChatConversationTreeModel::ChatConversationTreeModel(QObject* parent)
    : QAbstractItemModel(parent)
{
}

void ChatConversationTreeModel::replaceGroups(std::vector<Group> groups)
{
    const auto sameTopology = std::ranges::equal(m_groups, groups, [](const Group& left, const Group& right) {
        return left.id == right.id && std::ranges::equal(left.conversations, right.conversations,
            std::ranges::equal_to{}, &Conversation::id, &Conversation::id);
    });
    if (!sameTopology)
    {
        beginResetModel();
        m_groups = std::move(groups);
        endResetModel();
        return;
    }

    for (int groupRow = 0; groupRow < rowCount(); ++groupRow)
    {
        auto& group = m_groups[groupRow];
        auto& nextGroup = groups[groupRow];
        const auto groupIndex = index(groupRow, 0);
        if (group.displayName != nextGroup.displayName)
        {
            group.displayName = std::move(nextGroup.displayName);
            emit dataChanged(groupIndex, groupIndex, {Qt::DisplayRole, DisplayNameRole});
        }
        for (int row = 0; row < rowCount(groupIndex); ++row)
        {
            auto& conversation = group.conversations[row];
            auto& updated = nextGroup.conversations[row];
            if (conversation != updated)
            {
                conversation = std::move(updated);
                const auto childIndex = index(row, 0, groupIndex);
                emit dataChanged(childIndex, childIndex, {Qt::DisplayRole, DisplayNameRole, PreviewRole, TimeRole});
            }
        }
    }
}

QModelIndex ChatConversationTreeModel::indexOfId(const QString& id) const
{
    if (id.isEmpty())
    {
        return {};
    }
    for (int groupRow = 0; groupRow < rowCount(); ++groupRow)
    {
        const auto& conversations = m_groups[groupRow].conversations;
        const auto match = std::ranges::find(conversations, id, &Conversation::id);
        if (match != conversations.end())
        {
            return index(static_cast<int>(match - conversations.begin()), 0, index(groupRow, 0));
        }
    }
    return {};
}

QModelIndex ChatConversationTreeModel::index(int row, int column, const QModelIndex& parent) const
{
    if (column != 0 || row < 0 || row >= rowCount(parent))
    {
        return {};
    }
    // Group indexes have ID zero. Child indexes encode their group row plus one.
    const auto internalId = parent.isValid() ? static_cast<quintptr>(parent.row()) + 1 : quintptr{0};
    return createIndex(row, column, internalId);
}

QModelIndex ChatConversationTreeModel::parent(const QModelIndex& index) const
{
    if (!index.isValid() || index.model() != this || index.internalId() == 0 || index.internalId() > m_groups.size())
    {
        return {};
    }
    return createIndex(static_cast<int>(index.internalId() - 1), 0, quintptr{0});
}

int ChatConversationTreeModel::rowCount(const QModelIndex& parent) const
{
    if (!parent.isValid())
    {
        return static_cast<int>(m_groups.size());
    }
    if (parent.model() != this || parent.column() != 0 || parent.internalId() != 0 ||
        static_cast<std::size_t>(parent.row()) >= m_groups.size())
    {
        return 0;
    }
    return static_cast<int>(m_groups[parent.row()].conversations.size());
}

int ChatConversationTreeModel::columnCount(const QModelIndex&) const
{
    return 1;
}

QVariant ChatConversationTreeModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.model() != this || index.column() != 0)
    {
        return {};
    }
    const auto row = static_cast<std::size_t>(index.row());
    if (index.internalId() == 0)
    {
        if (row >= m_groups.size())
        {
            return {};
        }
        const auto& group = m_groups[row];
        switch (role)
        {
        case IdRole: return group.id;
        case Qt::DisplayRole:
        case DisplayNameRole: return group.displayName;
        case IsGroupRole: return true;
        case PreviewRole:
        case TimeRole: return QString{};
        default: return {};
        }
    }

    const auto groupRow = index.internalId() - 1;
    if (groupRow >= m_groups.size() || row >= m_groups[groupRow].conversations.size())
    {
        return {};
    }
    const auto& conversation = m_groups[groupRow].conversations[row];
    switch (role)
    {
    case IdRole: return conversation.id;
    case Qt::DisplayRole:
    case DisplayNameRole: return conversation.displayName;
    case IsGroupRole: return false;
    case PreviewRole: return conversation.preview;
    case TimeRole: return conversation.time;
    default: return {};
    }
}

QHash<int, QByteArray> ChatConversationTreeModel::roleNames() const
{
    return {{IdRole, "id"}, {DisplayNameRole, "displayName"}, {IsGroupRole, "isGroup"},
            {PreviewRole, "preview"}, {TimeRole, "time"}};
}
