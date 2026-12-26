// Declare the interactive image viewer and its display and tool controls.

#pragma once

#include "CalibrationContracts.hpp"

#include <QImage>
#include <QWidget>
#include <QCursor>
#include <functional>

namespace camcalib::ui {

class ImageViewer final : public QWidget {
public:
    explicit ImageViewer(QWidget* parent = nullptr);

    enum class Tool { None, ZoomIn, ZoomOut, Pan };
    void resetView() { zoom_=1.0; offset_={}; dragging_=false; update(); }
    void setTool(Tool tool, const QCursor& cursor);
    void zoomBy(double factor, QPointF anchor);
    double zoomFactor() const { return zoom_; }
    std::function<void()> onOpenImages;
    void setImage(const cv::Mat& image);
    void clearImage();
    void setPoints(const std::vector<cv::Point2f>& detected,
                   const std::vector<cv::Point2f>& projected);
    void showDetected(bool visible);
    void setBoardColumns(int columns, bool asymmetric=false) { columns_ = columns; asymmetric_ = asymmetric; update(); }
    void showProjected(bool visible);

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent*) override;
    void mouseMoveEvent(QMouseEvent*) override;
    void mouseReleaseEvent(QMouseEvent*) override;
    void wheelEvent(QWheelEvent*) override;

private:
    QRectF imageRect() const;
    int columns_ = 9;
    bool asymmetric_ = false;
    double zoom_ = 1.0;
    QPointF offset_, lastMouse_;
    bool dragging_ = false;
    Tool tool_ = Tool::None;
    QImage image_;
    std::vector<cv::Point2f> detected_;
    std::vector<cv::Point2f> projected_;
    bool showDetected_ = true;
    bool showProjected_ = true;
};

} // namespace camcalib::ui
