// Render calibration images and corner overlays with zoom and pan interaction.

#include "ImageViewer.hpp"

#include <QPainter>
#include <QPainterPath>
#include <QMouseEvent>
#include <QWheelEvent>
#include <algorithm>
#include <cmath>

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
    zoom_ = 1.0; offset_ = {}; dragging_ = false;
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

QRectF ImageViewer::imageRect() const
{
    if (image_.isNull()) return {};
    const QSizeF fitted = QSizeF(image_.size()).scaled(QSizeF(size()-QSize(32,32)), Qt::KeepAspectRatio) * zoom_;
    return QRectF(QPointF((width()-fitted.width())/2, (height()-fitted.height())/2) + offset_, fitted);
}

void ImageViewer::setTool(Tool tool, const QCursor& cursor)
{
    tool_ = tool; dragging_ = false; setCursor(cursor);
}

void ImageViewer::zoomBy(double factor, QPointF anchor)
{
    if (image_.isNull()) return;
    const double next = std::clamp(zoom_ * factor, 0.1, 20.0);
    const double ratio = next / zoom_;
    const QPointF center(width()/2.0, height()/2.0);
    offset_ = anchor - center - (anchor-center-offset_) * ratio;
    zoom_ = next; update();
}

void ImageViewer::mousePressEvent(QMouseEvent* event)
{
    if (event->button() != Qt::LeftButton) return;
    if (image_.isNull()) { if (onOpenImages) onOpenImages(); return; }
    if (tool_ == Tool::None) return;
    if (tool_ == Tool::Pan) { dragging_ = true; lastMouse_ = event->position(); }
    else zoomBy(tool_ == Tool::ZoomIn ? 1.25 : 0.8, event->position());
    event->accept();
}

void ImageViewer::mouseMoveEvent(QMouseEvent* event)
{
    if (dragging_) { offset_ += event->position()-lastMouse_; lastMouse_ = event->position(); update(); }
}

void ImageViewer::mouseReleaseEvent(QMouseEvent*) { dragging_ = false; }

void ImageViewer::wheelEvent(QWheelEvent* event)
{
    if (!image_.isNull() && event->angleDelta().y()) {
        zoomBy(event->angleDelta().y() > 0 ? 1.25 : 0.8, event->position()); event->accept();
    }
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

    const QRectF target = imageRect();
    painter.drawImage(target, image_);
    painter.setClipRect(target);

    const qreal scale = target.width() / image_.width();
    const auto position = [target, scale](const cv::Point2f& point) {
        return target.topLeft() + QPointF((point.x + 0.5) * scale, (point.y + 0.5) * scale);
    };

    if (showProjected_) {
        painter.setPen(QPen(QColor("#ff2222"), 1.5));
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
        painter.setPen(QPen(QColor("#00dc00"), 1.7));
        for (const auto& point : detected_) {
            painter.drawEllipse(position(point), 3.1, 3.1);
        }
        if (!detected_.empty()) {
            const QPointF origin = position(detected_.front());
            painter.setPen(QPen(QColor("#8b4513"),1.5)); painter.setBrush(QColor("#a56735"));
            painter.drawRect(QRectF(origin-QPointF(4,4), QSizeF(8,8)));
            auto annotation = [&](QPointF at, const QString& text) {
                QRectF box(at-QPointF(3,19), QSizeF(painter.fontMetrics().horizontalAdvance(text)+12,25));
                painter.setPen(Qt::black); painter.setBrush(Qt::white); painter.drawRect(box);
                painter.drawText(box,Qt::AlignCenter,text);
            };
            annotation(origin+QPointF(-20,-22),"(0,0)");
            auto axis = [&](int index,const QString& text) {
                if(index>=int(detected_.size())) return;
                QPointF direction=position(detected_[index])-origin;
                double length=std::hypot(direction.x(),direction.y()); if(length<1) return;
                direction/=length; QPointF end=origin+direction*70;
                painter.setPen(QPen(Qt::black,2)); painter.drawLine(origin,end);
                QPointF side(-direction.y(),direction.x());
                painter.drawLine(end,end-direction*10+side*5); painter.drawLine(end,end-direction*10-side*5);
                annotation(end+direction*14,text);
            };
            axis(1,"X"); axis(columns_*(asymmetric_?2:1),"Y");
        }
    }
    if (showDetected_ && !detected_.empty()) {
        painter.setClipping(false);
        QRectF legend(width()-220,12,208,showProjected_ && !projected_.empty()?88:62);
        painter.setPen(Qt::black); painter.setBrush(Qt::white); painter.drawRect(legend);
        painter.setBrush(Qt::NoBrush); painter.setPen(QPen(QColor("#00dc00"),1.6));
        painter.drawEllipse(QPointF(legend.left()+17,legend.top()+16),6,6);
        painter.setPen(Qt::black); painter.drawText(legend.topLeft()+QPointF(32,21),"Detected points");
        painter.setPen(QPen(QColor("#8b4513"),1.5)); painter.drawRect(QRectF(legend.left()+12,legend.top()+36,10,10));
        painter.setPen(Qt::black); painter.drawText(legend.topLeft()+QPointF(32,46),"Pattern origin");
        if(showProjected_ && !projected_.empty()) {
            painter.setPen(QPen(Qt::red,1.5)); QPointF c=legend.topLeft()+QPointF(17,69);
            painter.drawLine(c-QPointF(6,0),c+QPointF(6,0)); painter.drawLine(c-QPointF(0,6),c+QPointF(0,6));
            painter.setPen(Qt::black); painter.drawText(legend.topLeft()+QPointF(32,74),"Reprojected points");
        }
    }

}

} // namespace camcalib::ui
