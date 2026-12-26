// Define project state and the GUI-thread model that owns it.

#pragma once
#include "ControllerContract.hpp"
#include <unordered_map>

namespace camcalib {
struct ProjectState {
    CalibrationConfig config;
    Revision inputRevision=0;
    std::vector<ImageRecord> images;
    std::unordered_map<ImageId,DetectionResult> detections;
    std::unordered_map<ImageId,OperationError> detectionErrors;
    std::optional<CalibrationResult> result;
    std::optional<ImageId> previewImageId;
    bool dirty=false;
};
// GUI-thread owned authoritative model. Published snapshots/results are detached copies.
class ProjectModel {
public:
    SnapshotPtr snapshot() const;
    ResultPtr result() const { return result_; }
    const ImageRecord* image(const ImageId&) const;
    DetectionPtr detection(const ImageId&) const;
    Outcome<Success> addImages(const std::vector<ImageRecord>&);
    Outcome<Success> removeImage(const ImageId&);
    Outcome<Success> setSelected(const ImageId&, bool);
    Outcome<Success> setConfig(const CalibrationConfig&);
    Outcome<Success> setPreview(const ImageId&);
    Outcome<TaskContext> beginTask(Stage);
    Outcome<Success> applyDetection(TaskContext, const ImageId&, Outcome<DetectionResult>);
    Outcome<Success> finishTask(TaskContext, std::optional<OperationError> error = {});
    Outcome<Success> acceptResult(TaskContext, const CalibrationResult&);
    bool isCurrent(TaskContext) const;
    ProjectState persistentState() const;
    Outcome<Success> restore(const ProjectState&);
    void markSaved() { state_.dirty=false; }
private:
    ProjectSnapshot state_;
    std::unordered_map<ImageId, DetectionResult> detections_;
    ResultPtr result_;
    std::optional<TaskContext> task_;
    Stage stage_ = Stage::Detect;
    TaskId nextTask_ = 0;
    void changed(bool clearDetections);
    void refresh();
};
} // namespace camcalib
