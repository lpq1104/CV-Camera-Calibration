// Declare project archives, image fingerprints and project persistence operations.

#pragma once
#include "ProjectModel.hpp"
#include <QString>
#include <map>
namespace camcalib {
struct FileFingerprint {
    QString sha256;
    qint64 size=-1;
    qint64 modifiedMs=-1;
};
struct ProjectArchive {
    ProjectState project;
    std::map<ImageId,FileFingerprint> fingerprints;
    std::vector<OperationError> issues;
};
class ProjectRepository {
public:
    // Return the committed, verified state so the controller can invalidate changed inputs.
    static Outcome<ProjectArchive> save(const QString&, ProjectArchive);
    static Outcome<ProjectArchive> load(const QString&);
};
}
