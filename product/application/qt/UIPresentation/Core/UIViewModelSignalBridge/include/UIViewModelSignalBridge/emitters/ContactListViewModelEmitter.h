#pragma once

#include <UIViewModelSignalBridge/UIViewModelSignalBridgeExport.h>
#include <UIViewModelSignalBridge/metatypes/ContactListMetaTypes.h>

#include <QObject>
#include <string>
#include <vector>

#include <commonhead/viewmodels/ContactListViewModel/IContactListViewModel.h>

namespace UIViewModelSignalBridge {

// Qt-signal bridge for IContactListViewModelCallback.
class UIViewModelSignalBridge_EXPORT ContactListViewModelEmitter
    : public QObject
    , public commonHead::viewModels::IContactListViewModelCallback
{
    Q_OBJECT
public:
    using NodeData = commonHead::viewModels::model::ContactNodeData;
    using RelationData = commonHead::viewModels::model::ContactRelationData;
    using SaveFailure = commonHead::viewModels::model::ContactSaveFailure;

    explicit ContactListViewModelEmitter(QObject* parent = nullptr)
        : QObject(parent) {}

    void onContactDirectoryReady() override
    { emit signals_onContactDirectoryReady(); }

    void onContactDirectoryInvalidated() override
    { emit signals_onContactDirectoryInvalidated(); }

    void onContactDirectoryLoadFailed(commonHead::viewModels::model::ContactDirectoryLoadError error) override
    { emit signals_onContactDirectoryLoadFailed(error); }

    void onContactSaveFailed(const SaveFailure& failure) override { emit signals_onContactSaveFailed(failure); }

    void onPersonContactsAdded(const std::vector<NodeData>& persons) override
    { emit signals_onPersonContactsAdded(persons); }
    void onPersonContactsUpdated(const std::vector<NodeData>& persons) override
    { emit signals_onPersonContactsUpdated(persons); }
    void onPersonContactsRemoved(const std::vector<std::string>& ids) override
    { emit signals_onPersonContactsRemoved(ids); }

    void onGroupContactsAdded(const std::vector<NodeData>& groups) override
    { emit signals_onGroupContactsAdded(groups); }
    void onGroupContactsUpdated(const std::vector<NodeData>& groups) override
    { emit signals_onGroupContactsUpdated(groups); }
    void onGroupContactsRemoved(const std::vector<std::string>& ids) override
    { emit signals_onGroupContactsRemoved(ids); }

    void onContactRelationsAdded(const std::vector<RelationData>& relations) override
    { emit signals_onContactRelationsAdded(relations); }
    void onContactRelationsUpdated(const std::vector<RelationData>& relations) override
    { emit signals_onContactRelationsUpdated(relations); }
    void onContactRelationsRemoved(const std::vector<RelationData>& removed) override
    { emit signals_onContactRelationsRemoved(removed); }

signals:
    void signals_onContactDirectoryReady();
    void signals_onContactDirectoryInvalidated();
    void signals_onContactDirectoryLoadFailed(commonHead::viewModels::model::ContactDirectoryLoadError error);
    void signals_onContactSaveFailed(const SaveFailure& failure);

    void signals_onPersonContactsAdded(const std::vector<NodeData>& persons);
    void signals_onPersonContactsUpdated(const std::vector<NodeData>& persons);
    void signals_onPersonContactsRemoved(const std::vector<std::string>& ids);

    void signals_onGroupContactsAdded(const std::vector<NodeData>& groups);
    void signals_onGroupContactsUpdated(const std::vector<NodeData>& groups);
    void signals_onGroupContactsRemoved(const std::vector<std::string>& ids);

    void signals_onContactRelationsAdded(const std::vector<RelationData>& relations);
    void signals_onContactRelationsUpdated(const std::vector<RelationData>& relations);
    void signals_onContactRelationsRemoved(const std::vector<RelationData>& removed);
};

} // namespace UIViewModelSignalBridge
