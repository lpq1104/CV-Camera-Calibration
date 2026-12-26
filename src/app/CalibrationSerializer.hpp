// Declare calibration documents and serialization, validation and export operations.

#pragma once
#include "CalibrationContracts.hpp"
#include <QString>
#include <QByteArray>
#include <map>
namespace camcalib {
struct CalibrationDocument {
    CalibrationResult result;
    std::map<ImageId, std::string> imagePathsUtf8;
};
// One format for exported parameters and future project result persistence.
class CalibrationSerializer {
public:
    static Outcome<Success> validate(const CalibrationDocument&);
    static Outcome<QByteArray> encode(const CalibrationDocument&);
    static Outcome<CalibrationDocument> decode(const QByteArray&);
    static Outcome<Success> save(const QString&, const CalibrationDocument&);
    static Outcome<CalibrationDocument> load(const QString&);
    static Outcome<Success> exportCsv(const QString&, const CalibrationDocument&);
};
}
