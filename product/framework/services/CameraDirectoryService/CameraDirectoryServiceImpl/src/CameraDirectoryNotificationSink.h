#pragma once

#include <string>
#include <vector>

#include <ucf/services/CameraDirectoryService/ICameraDirectoryServiceCallback.h>
#include "CameraDirectoryEntities.h"

namespace ucf::service {

// Change origin; lets upstream decide UI / persistence / replication policy per source.
enum class CameraDirectoryNotificationSource {
    Local,      // Triggered by an explicit Service API call from above.
    Remote,     // Remote / server push (reserved).
    DbLoad,     // Startup load / rebuild (reserved).
    Reconcile,  // Background reconciliation (reserved).
};

// Manager reports directory changes through this sink. Service translates them into
// outward ICameraDirectoryServiceCallback notifications.
class ICameraDirectoryNotificationSink
{
public:
    virtual ~ICameraDirectoryNotificationSink() = default;

    virtual void onGroupsAdded   (const model::CameraGroupArray& groups,    CameraDirectoryNotificationSource src) = 0;
    virtual void onGroupsUpdated (const model::CameraGroupArray& groups,    CameraDirectoryNotificationSource src) = 0;
    virtual void onGroupsRemoved (const std::vector<std::string>& nodeIds,  CameraDirectoryNotificationSource src) = 0;

    virtual void onCamerasAdded  (const model::CameraEntryArray& cameras,   CameraDirectoryNotificationSource src) = 0;
    virtual void onCamerasUpdated(const model::CameraEntryArray& cameras,   CameraDirectoryNotificationSource src) = 0;
    virtual void onCamerasRemoved(const std::vector<std::string>& nodeIds,  CameraDirectoryNotificationSource src) = 0;

    virtual void onRelationsAdded  (const model::CameraDirectoryRelationArray& relations, CameraDirectoryNotificationSource src) = 0;
    virtual void onRelationsUpdated(const model::CameraDirectoryRelationArray& relations, CameraDirectoryNotificationSource src) = 0;
    virtual void onRelationsRemoved(const std::vector<std::string>& relationIds,             CameraDirectoryNotificationSource src) = 0;

    virtual void onDirectoryInvalidated() {}

    // Load-finished notification (fires exactly once after loadCameraDirectory has populated
    // all three categories).
    virtual void onDirectoryLoaded() {}

    // Load-failed notification; the error code is supplied by the caller and is suitable
    // for logging / UI error display.
    virtual void onDirectoryLoadFailed(CameraDirectoryLoadError /*error*/) {}
};

} // namespace ucf::service
