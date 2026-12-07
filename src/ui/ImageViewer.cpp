#include "ImageViewer.hpp"

#include <QPainter>
#include <QPainterPath>

namespace camcalib::ui {

ImageViewer::ImageViewer(QWidget* parent) : QWidget(parent)
{
    setMinimumSize(300, 230);
    setAccessibleName(tr("棋盘格图片预览"));
}

void ImageViewer::setImage(const cv::Mat& image)
{
    if (image.empty()) {
        clearImage();
        return;
    }

    const auto* pixels = image.data;
    const auto stride = static_cast<qsizetype>(image.step[0]);
    switch (image.type()) {
    case CV_8UC1:
        image_ = QImage(pixels, image.cols, image.rows, stride, QImage::Format_Grayscale8).copy();
        break;
    case CV_8UC3:
        image_ = QImage(pixels, image.cols, image.rows, stride, QImage::Format_BGR888).copy();
        break;
    case CV_8UC4:
        image_ = QImage(pixels, image.cols, image.rows, stride, QImage::Format_RGBA8888).rgbSwapped();
        break;
    default:
        image_ = {};
        break;
    }
    update();
}

void ImageViewer::clearImage()
{
    image_ = {};
    detected_.clear();
    projected_.clear();
    update();
}

void ImageViewer::setPoints(const std::vector<cv::Point2f>& detected,
                            const std::vector<cv::Point2f>& projected)
{
    detected_ = detected;
    projected_ = projected;
    update();
}

void ImageViewer::showDetected(bool visible)
{
    showDetected_ = visible;
    update();
}

void ImageViewer::showProjected(bool visible)
{
    showProjected_ = visible;
    update();
}

void ImageViewer::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setRenderHint(QPainter::SmoothPixmapTransform);
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor("#142333"));
    painter.drawRoundedRect(rect(), 9, 9);

    if (image_.isNull()) {
        painter.setPen(QColor("#c5d1dd"));
        painter.drawText(rect(), Qt::AlignCenter, tr("请选择一张图片"));
        return;
    }

    const QSizeF available(size() - QSize(32, 32));
    const QSizeF fitted = QSizeF(image_.size()).scaled(available, Qt::KeepAspectRatio);
    const QRectF target((width() - fitted.width()) / 2, (height() - fitted.height()) / 2,
                        fitted.width(), fitted.height());
    painter.drawImage(target, image_);
    painter.setClipRect(target);

    const qreal scale = fitted.width() / image_.width();
    const auto position = [target, scale](const cv::Point2f& point) {
        return target.topLeft() + QPointF((point.x + 0.5) * scale, (point.y + 0.5) * scale);
    };

    if (showProjected_) {
        painter.setPen(QPen(QColor("#a13c16"), 1.5));
        QPainterPath crosses;
        for (const auto& point : projected_) {
            const QPointF center = position(point);
            crosses.moveTo(center - QPointF(6, 0));
            crosses.lineTo(center + QPointF(6, 0));
            crosses.moveTo(center - QPointF(0, 6));
            crosses.lineTo(center + QPointF(0, 6));
        }
        painter.drawPath(crosses);
    }

    if (showDetected_) {
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(QColor("#007970"), 1.7));
        for (const auto& point : detected_) {
            painter.drawEllipse(position(point), 3.1, 3.1);
        }
    }
}

} // namespace camcalib::ui
