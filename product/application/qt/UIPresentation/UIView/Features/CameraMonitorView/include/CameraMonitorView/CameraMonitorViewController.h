#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariantMap>
#include <QtQml>

#include <UIViewCore/UIViewController.h>
#include "CameraDirectoryItemModel.h"

class MediaCameraViewController;
class QQuickWindow;

namespace commonHead::viewModels {
    class ICameraDirectoryViewModel;
}

namespace UIViewModelSignalBridge {
    class CameraDirectoryViewModelEmitter;
}

// Thin controller: VM callbacks are forwarded to CameraDirectoryItemModel,
// which owns the begin/end model-change signaling.
class CameraMonitorViewController : public UIViewController
{
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel* cameraTreeModel READ getCameraTreeModel NOTIFY cameraTreeModelChanged)
    Q_PROPERTY(QString currentCameraId READ getCurrentCameraId NOTIFY currentCameraChanged)
    Q_PROPERTY(QString currentCameraName READ getCurrentCameraName NOTIFY currentCameraChanged)
    Q_PROPERTY(LoadState loadState READ getLoadState NOTIFY loadStateChanged)
    Q_PROPERTY(QString directoryToken READ getDirectoryToken NOTIFY directoryTokenChanged)
    QML_ELEMENT
public:
    enum LoadState { Loading = 0, Ready = 1, Error = 2, Unavailable = 3 };
    Q_ENUM(LoadState)

    explicit CameraMonitorViewController(QObject* parent = nullptr);
    ~CameraMonitorViewController() override;

    QAbstractItemModel* getCameraTreeModel() const;
    QString getCurrentCameraId() const;
    QString getCurrentCameraName() const;
    LoadState getLoadState() const;
    QString getDirectoryToken() const;

public slots:
    Q_INVOKABLE bool isCurrentDirectoryToken(const QString& token) const;
    Q_INVOKABLE QString cameraNodeForDragData(const QString& data) const;
    Q_INVOKABLE void selectNode(const QString& nodeId);

    // Drag-drop / re-parent.
    Q_INVOKABLE bool canDropOnNode(const QString& srcId, const QString& targetParentId) const;
    Q_INVOKABLE void moveCameraNode(const QString& srcId, const QString& targetParentId);

    // Right-click context menu. The panel asks for the menu model (built from the real
    // add/remove permissions) and then reports back the chosen action; the controller
    // decides which dialog to open. nodeType: -1 = blank/root, 0 = Group, 1 = Camera.
    Q_INVOKABLE QVariantList contextMenuModel(const QString& nodeId, int nodeType) const;
    Q_INVOKABLE void handleContextAction(const QString& action, const QString& nodeId, int nodeType);

    // Dialog commands, invoked by the edit / delete dialog windows. fields carries
    // {displayName} for a group, {displayName, sourceKind, index, url} for a camera, and
    // {displayName} for edit (rename).
    Q_INVOKABLE void addGroup(const QString& parentId, const QVariantMap& fields);
    Q_INVOKABLE void addCamera(const QString& parentId, const QVariantMap& fields);
    Q_INVOKABLE void updateNode(const QString& nodeId, const QVariantMap& fields);
    Q_INVOKABLE void removeNode(const QString& nodeId);

    // Preview-panel helpers (consumed by CameraPreviewPanel.qml).
    // Returns {} for unknown / non-camera nodes; otherwise:
    //   { "kind": "local",   "index": int }
    //   { "kind": "network", "url": str, "transport": str,
    //                        "openTimeoutMs": int, "readTimeoutMs": int }
    Q_INVOKABLE QVariantMap cameraSourceForNode(const QString& nodeId, const QString& token) const;

    // Pops a standalone preview window for nodeId. No-op for unknown ids.
    Q_INVOKABLE void openCameraWindow(const QString& nodeId, const QString& token);

signals:
    void cameraTreeModelChanged();
    void currentCameraChanged();
    void loadStateChanged();
    void directoryTokenChanged();
    void directoryInvalidated();
    void nodeMoved(QString newParentId);
    // Fired once a freshly-added node has materialised in the tree model, so the view
    // can expand its parent and select it.
    void nodeAdded(QString newId, QString parentId);

protected:
    void init() override;

private:
    void onCameraDirectoryReady();
    void onCameraDirectoryInvalidated();
    void onCameraDirectoryLoadFailed(commonHead::viewModels::model::CameraDirectoryLoadError error);
    void onCurrentCameraChanged(const QString& nodeId);
    void onCameraGroupsAdded(const std::vector<commonHead::viewModels::model::CameraDirectoryNodeData>& groups);
    void onCameraGroupsUpdated(const std::vector<commonHead::viewModels::model::CameraDirectoryNodeData>& groups);
    void onCameraGroupsRemoved(const std::vector<std::string>& ids);
    void onCamerasAdded(const std::vector<commonHead::viewModels::model::CameraDirectoryNodeData>& cameras);
    void onCamerasUpdated(const std::vector<commonHead::viewModels::model::CameraDirectoryNodeData>& cameras);
    void onCamerasRemoved(const std::vector<std::string>& ids);
    void onCameraRelationsAdded(const std::vector<commonHead::viewModels::model::CameraDirectoryRelationData>& relations);
    void onCameraRelationsUpdated(const std::vector<commonHead::viewModels::model::CameraDirectoryRelationData>& relations);
    void onCameraRelationsRemoved(const std::vector<std::string>& ids);

    void setLoadState(LoadState s);
    void setDirectoryToken(const QString& token);
    void trackDirectoryWindow(QQuickWindow* window, MediaCameraViewController* preview = nullptr);
    void closeDirectoryWindows();
    bool canAddUnder(const QString& parentId, int nodeType) const;
    bool canRemove(const QString& nodeId) const;
    // Display name of an existing node (empty if unknown).
    QString nodeName(const QString& nodeId) const;
    // Spawn the standalone dialog windows (created via the view factory, centered on the
    // app window) and inject this controller plus the initial field values.
    void openEditDialog(const QString& mode, const QString& parentId, const QString& editId,
                        int nodeType, const QString& initialName);
    void openDeleteDialog(const QString& nodeId);
    // If a just-added node id matches the pending add, fire nodeAdded and clear the pending
    // bookkeeping. parentMatched selects the root (parent empty) vs parented branch.
    void maybeEmitNodeAdded(const std::vector<commonHead::viewModels::model::CameraDirectoryNodeData>& v);

private:
    std::shared_ptr<commonHead::viewModels::ICameraDirectoryViewModel> mCameraDirectoryViewModel;
    std::shared_ptr<UIViewModelSignalBridge::CameraDirectoryViewModelEmitter> mCameraDirectoryEmitter;

    struct DirectoryWindow
    {
        QPointer<QQuickWindow> window;
        QPointer<MediaCameraViewController> preview;
    };
    std::vector<DirectoryWindow> mDirectoryWindows;
    const QString mMonitorToken;
    QString mDirectoryToken;
    std::uint64_t mDirectoryGeneration = 0;

    CameraDirectoryItemModel* mCameraTreeModel = nullptr;
    QString   mCurrentCameraId;
    QString   mCurrentCameraName;
    LoadState mLoadState = Loading;
    bool      mHasPendingMove = false;
    QString   mPendingMoveParent;
    QString   mPendingAddId;
    QString   mPendingAddParent;
};
