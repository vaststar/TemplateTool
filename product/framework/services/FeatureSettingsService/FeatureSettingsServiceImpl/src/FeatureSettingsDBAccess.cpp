#include "FeatureSettingsDBAccess.h"

#include <exception>
#include <utility>

#include <ucf/CoreFramework/ICoreFramework.h>
#include <ucf/services/DataWarehouseSchema/DataWarehouseSchemas.h>
#include <ucf/services/DataWarehouseService/DatabaseDataRecord.h>
#include <ucf/services/DataWarehouseService/IDataWarehouseService.h>

#include "FeatureSettingsServiceLogger.h"

namespace ucf::service {

FeatureSettingsDBAccess::FeatureSettingsDBAccess(framework::ICoreFrameworkWPtr coreFramework)
    : mCoreFrameworkWPtr(std::move(coreFramework))
{
}

void FeatureSettingsDBAccess::loadScreenshotSettings(const std::string& dbId,
    std::function<void(std::optional<model::ScreenshotFeatureSettings>)> completed) const
{
    const auto coreFramework = dbId.empty() ? nullptr : mCoreFrameworkWPtr.lock();
    const auto dataWarehouseService = coreFramework ? coreFramework->getService<IDataWarehouseService>().lock() : nullptr;
    if (!dataWarehouseService)
    {
        completed(std::nullopt);
        return;
    }

    dataWarehouseService->fetchFromDatabase(
        dbId,
        db::schema::ScreenshotSettingsTable::TableName,
        {
            db::schema::ScreenshotSettingsTable::SettingsIdentifierField,
            db::schema::ScreenshotSettingsTable::OutputDirectoryField,
            db::schema::ScreenshotSettingsTable::ImageFormatField,
            db::schema::ScreenshotSettingsTable::JpegQualityField,
            db::schema::ScreenshotSettingsTable::CaptureDelayField,
            db::schema::ScreenshotSettingsTable::AddTimestampField
        },
        {
            {db::schema::ScreenshotSettingsTable::SettingsIdentifierField, "default", ucf::service::model::DBOperatorType::Equal}
        },
        [completed = std::move(completed)](const ucf::service::model::DatabaseDataRecords& results) {
            if (results.empty()) {
                SERVICE_LOG_DEBUG("No screenshot settings found in database, using defaults");
                completed(std::nullopt);
                return;
            }

            const auto& record = results.front();
            model::ScreenshotFeatureSettings settings;
            settings.outputDirectory = record.getColumnData(db::schema::ScreenshotSettingsTable::OutputDirectoryField).getStringValue();
            settings.imageFormat = record.getColumnData(db::schema::ScreenshotSettingsTable::ImageFormatField).getStringValue();
            settings.jpegQuality = record.getColumnData(db::schema::ScreenshotSettingsTable::JpegQualityField).getIntValue();
            settings.captureDelay = record.getColumnData(db::schema::ScreenshotSettingsTable::CaptureDelayField).getIntValue();
            settings.addTimestamp = (record.getColumnData(db::schema::ScreenshotSettingsTable::AddTimestampField).getIntValue() != 0);

            SERVICE_LOG_DEBUG("Loaded screenshot settings from database:"
                << " outputDirectory=" << settings.outputDirectory
                << " imageFormat=" << settings.imageFormat
                << " jpegQuality=" << settings.jpegQuality
                << " captureDelay=" << settings.captureDelay
                << " addTimestamp=" << settings.addTimestamp);
            completed(std::move(settings));
        });
}

bool FeatureSettingsDBAccess::saveScreenshotSettings(const std::string& dbId, const model::ScreenshotFeatureSettings& screenshotSettings) const
{
    try {
        auto coreFramework = mCoreFrameworkWPtr.lock();
        if (!coreFramework) {
            SERVICE_LOG_ERROR("Cannot persist screenshot settings: framework unavailable");
            return false;
        }

        auto dataWarehouseService = coreFramework->getService<ucf::service::IDataWarehouseService>().lock();
        if (!dataWarehouseService) {
            SERVICE_LOG_ERROR("Cannot persist screenshot settings: database service unavailable");
            return false;
        }

        if (dbId.empty()) {
            SERVICE_LOG_ERROR("Cannot persist screenshot settings: database ID unavailable");
            return false;
        }

        ucf::service::model::ListOfDBValues databaseValues;
        databaseValues.emplace_back(ucf::service::model::DBDataValues{
            std::string("default"),
            screenshotSettings.outputDirectory,
            screenshotSettings.imageFormat,
            screenshotSettings.jpegQuality,
            screenshotSettings.captureDelay,
            screenshotSettings.addTimestamp ? 1 : 0
        });

        const bool persisted = dataWarehouseService->insertIntoDatabase(
            dbId,
            db::schema::ScreenshotSettingsTable::TableName,
            {
                db::schema::ScreenshotSettingsTable::SettingsIdentifierField,
                db::schema::ScreenshotSettingsTable::OutputDirectoryField,
                db::schema::ScreenshotSettingsTable::ImageFormatField,
                db::schema::ScreenshotSettingsTable::JpegQualityField,
                db::schema::ScreenshotSettingsTable::CaptureDelayField,
                db::schema::ScreenshotSettingsTable::AddTimestampField
            },
            databaseValues
        );

        if (!persisted) {
            SERVICE_LOG_ERROR("Failed to persist screenshot settings to database: " << dbId);
            return false;
        }

        SERVICE_LOG_DEBUG("Saved screenshot settings to database:"
            << " outputDirectory=" << screenshotSettings.outputDirectory
            << " imageFormat=" << screenshotSettings.imageFormat
            << " jpegQuality=" << screenshotSettings.jpegQuality
            << " captureDelay=" << screenshotSettings.captureDelay
            << " addTimestamp=" << screenshotSettings.addTimestamp);
        return true;
    } catch (const std::exception& error) {
        SERVICE_LOG_ERROR("Failed to persist screenshot settings: " << error.what());
    } catch (...) {
        SERVICE_LOG_ERROR("Failed to persist screenshot settings: unknown exception");
    }
    return false;
}

void FeatureSettingsDBAccess::loadRecordingSettings(const std::string& dbId,
    std::function<void(std::optional<model::RecordingFeatureSettings>)> completed) const
{
    const auto coreFramework = dbId.empty() ? nullptr : mCoreFrameworkWPtr.lock();
    const auto dataWarehouseService = coreFramework ? coreFramework->getService<IDataWarehouseService>().lock() : nullptr;
    if (!dataWarehouseService)
    {
        completed(std::nullopt);
        return;
    }

    dataWarehouseService->fetchFromDatabase(
        dbId,
        db::schema::RecordingSettingsTable::TableName,
        {
            db::schema::RecordingSettingsTable::SettingsIdentifierField,
            db::schema::RecordingSettingsTable::OutputDirectoryField,
            db::schema::RecordingSettingsTable::VideoFormatField,
            db::schema::RecordingSettingsTable::FramesPerSecondField,
            db::schema::RecordingSettingsTable::EnableMicrophoneField,
            db::schema::RecordingSettingsTable::EnableSystemAudioField,
            db::schema::RecordingSettingsTable::MicDeviceIdField,
            db::schema::RecordingSettingsTable::SystemAudioDeviceIdField
        },
        {
            {db::schema::RecordingSettingsTable::SettingsIdentifierField, "default", ucf::service::model::DBOperatorType::Equal}
        },
        [completed = std::move(completed)](const ucf::service::model::DatabaseDataRecords& results) {
            if (results.empty()) {
                SERVICE_LOG_DEBUG("No recording settings found in database, using defaults");
                completed(std::nullopt);
                return;
            }

            const auto& record = results.front();
            model::RecordingFeatureSettings settings;
            settings.outputDirectory = record.getColumnData(db::schema::RecordingSettingsTable::OutputDirectoryField).getStringValue();
            settings.videoFormat = record.getColumnData(db::schema::RecordingSettingsTable::VideoFormatField).getStringValue();
            settings.framesPerSecond = record.getColumnData(db::schema::RecordingSettingsTable::FramesPerSecondField).getIntValue();
            settings.enableMicrophone = (record.getColumnData(db::schema::RecordingSettingsTable::EnableMicrophoneField).getIntValue() != 0);
            settings.enableSystemAudio = (record.getColumnData(db::schema::RecordingSettingsTable::EnableSystemAudioField).getIntValue() != 0);
            settings.micDeviceId = record.getColumnData(db::schema::RecordingSettingsTable::MicDeviceIdField).getStringValue();
            settings.systemAudioDeviceId = record.getColumnData(db::schema::RecordingSettingsTable::SystemAudioDeviceIdField).getStringValue();

            SERVICE_LOG_DEBUG("Loaded recording settings from database:"
                << " outputDirectory=" << settings.outputDirectory
                << " videoFormat=" << settings.videoFormat
                << " framesPerSecond=" << settings.framesPerSecond);
            completed(std::move(settings));
        });
}

bool FeatureSettingsDBAccess::saveRecordingSettings(const std::string& dbId, const model::RecordingFeatureSettings& recordingSettings) const
{
    try {
        auto coreFramework = mCoreFrameworkWPtr.lock();
        if (!coreFramework) {
            SERVICE_LOG_ERROR("Cannot persist recording settings: framework unavailable");
            return false;
        }

        auto dataWarehouseService = coreFramework->getService<ucf::service::IDataWarehouseService>().lock();
        if (!dataWarehouseService) {
            SERVICE_LOG_ERROR("Cannot persist recording settings: database service unavailable");
            return false;
        }

        if (dbId.empty()) {
            SERVICE_LOG_ERROR("Cannot persist recording settings: database ID unavailable");
            return false;
        }

        ucf::service::model::ListOfDBValues databaseValues;
        databaseValues.emplace_back(ucf::service::model::DBDataValues{
            std::string("default"),
            recordingSettings.outputDirectory,
            recordingSettings.videoFormat,
            recordingSettings.framesPerSecond,
            static_cast<int>(recordingSettings.enableMicrophone),
            static_cast<int>(recordingSettings.enableSystemAudio),
            recordingSettings.micDeviceId,
            recordingSettings.systemAudioDeviceId
        });

        const bool persisted = dataWarehouseService->insertIntoDatabase(
            dbId,
            db::schema::RecordingSettingsTable::TableName,
            {
                db::schema::RecordingSettingsTable::SettingsIdentifierField,
                db::schema::RecordingSettingsTable::OutputDirectoryField,
                db::schema::RecordingSettingsTable::VideoFormatField,
                db::schema::RecordingSettingsTable::FramesPerSecondField,
                db::schema::RecordingSettingsTable::EnableMicrophoneField,
                db::schema::RecordingSettingsTable::EnableSystemAudioField,
                db::schema::RecordingSettingsTable::MicDeviceIdField,
                db::schema::RecordingSettingsTable::SystemAudioDeviceIdField
            },
            databaseValues
        );

        if (!persisted) {
            SERVICE_LOG_ERROR("Failed to persist recording settings to database: " << dbId);
            return false;
        }

        SERVICE_LOG_DEBUG("Saved recording settings to database:"
            << " outputDirectory=" << recordingSettings.outputDirectory
            << " videoFormat=" << recordingSettings.videoFormat
            << " framesPerSecond=" << recordingSettings.framesPerSecond
            << " enableMicrophone=" << recordingSettings.enableMicrophone
            << " enableSystemAudio=" << recordingSettings.enableSystemAudio);
        return true;
    } catch (const std::exception& error) {
        SERVICE_LOG_ERROR("Failed to persist recording settings: " << error.what());
    } catch (...) {
        SERVICE_LOG_ERROR("Failed to persist recording settings: unknown exception");
    }
    return false;
}

} // namespace ucf::service
