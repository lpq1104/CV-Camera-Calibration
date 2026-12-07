#pragma once

#include "CalibrationContracts.hpp"

#include <QImage>
#include <QWidget>

namespace camcalib::ui {

class ImageViewer final : public QWidget {
public:
    explicit ImageViewer(QWidget* parent = nullptr);

    void setImage(const cv::Mat& image);
    void clearImage();
    void setPoints(const std::vector<cv::Point2f>& detected,
                   const std::vector<cv::Point2f>& projected);
    void showDetected(bool visible);
    void showProjected(bool visible);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QImage image_;
    std::vector<cv::Point2f> detected_;
    std::vector<cv::Point2f> projected_;
    bool showDetected_ = true;
    bool showProjected_ = true;
};

} // namespace camcalib::ui
