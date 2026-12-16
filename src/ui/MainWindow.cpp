#include "MainWindow.hpp"
#include "ImageViewer.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QSignalBlocker>
#include <QStatusBar>
#include <QStyle>
#include <QStringList>
#include <QVBoxLayout>

#include <algorithm>

namespace camcalib::ui {
namespace {

QLabel* label(const QString& text, const char* role = "")
{
    auto* widget = new QLabel(text);
    widget->setObjectName(QString::fromLatin1(role));
    widget->setTextFormat(Qt::PlainText);
    return widget;
}

QVBoxLayout* card(QHBoxLayout& host, int width = 0)
{
    auto* frame = new QFrame;
    frame->setObjectName(QStringLiteral("card"));
    if (width > 0) {
        frame->setFixedWidth(width);
    }
    host.addWidget(frame, width == 0 ? 1 : 0);
    auto* layout = new QVBoxLayout(frame);
    layout->setContentsMargins(16, 16, 16, 16);
    layout->setSpacing(10);
    return layout;
}

QString lengthUnit(LengthUnit unit)
{
    switch (unit) {
    case LengthUnit::Millimeter: return QStringLiteral("mm");
    case LengthUnit::Centimeter: return QStringLiteral("cm");
    case LengthUnit::Meter: return QStringLiteral("m");
    }
    return {};
}

QString displayName(const ImageRecord& image, int index)
{
    if (!image.pathUtf8.empty()) {
        return QFileInfo(QString::fromStdString(image.pathUtf8)).fileName();
    }
    return QStringLiteral("图片 %1").arg(index + 1, 2, 10, QLatin1Char('0'));
}

QString statusText(DetectionState state)
{
    switch (state) {
    case DetectionState::Success: return QStringLiteral("检测成功");
    case DetectionState::Failed: return QStringLiteral("检测失败");
    case DetectionState::NotRun: return QStringLiteral("等待检测");
    }
    return {};
}

QString number(double value, int decimals)
{
    return QString::number(value, 'f', decimals);
}

} // namespace

MainWindow::MainWindow(ControllerContract& controller, bool simulated, QWidget* parent)
    : QMainWindow(parent), controller_(controller)
{
    setWindowTitle(simulated ? tr("相机标定 · MOCK 模拟演示") : tr("相机标定"));
    setMinimumSize(960, 590);
    resize(1190, 740);
    auto* root = new QWidget;
    root->setObjectName(QStringLiteral("workspace"));
    setCentralWidget(root);
    auto* layout = new QVBoxLayout(root);
    layout->setContentsMargins(24, 20, 24, 16);
    layout->setSpacing(16);

    auto* header = new QHBoxLayout;
    header->addWidget(label(tr("相机标定"), "title"));
    if (simulated) {
        header->addWidget(label(tr("MOCK · 模拟数据"), "badge"));
    }
    header->addStretch();
    auto* lensLabel = label(tr("镜头模型"), "muted");
    header->addWidget(lensLabel);
    lens_ = new QComboBox;
    lens_->setObjectName(QStringLiteral("lensModel"));
    lens_->setAccessibleName(tr("镜头模型"));
    lens_->setMinimumWidth(144);
    lens_->addItem(tr("普通镜头"), static_cast<int>(LensModel::Pinhole));
    lens_->addItem(tr("鱼眼镜头"), static_cast<int>(LensModel::Fisheye));
    header->addWidget(lens_);
    layout->addLayout(header);

    auto* columns = new QHBoxLayout;
    columns->setSpacing(14);
    layout->addLayout(columns, 1);

    auto* library = card(*columns, 216);
    library->addWidget(label(tr("标定图片"), "heading"));
    imageCount_ = label({}, "muted");
    library->addWidget(imageCount_);
    images_ = new QListWidget;
    images_->setObjectName(QStringLiteral("calibrationImages"));
    images_->setAccessibleName(tr("标定图片列表"));
    images_->setSpacing(3);
    images_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    library->addWidget(images_, 1);

    auto* center = card(*columns);
    auto* previewHeader = new QHBoxLayout;
    previewName_ = label(tr("图片预览"), "heading");
    previewSize_ = label({}, "muted");
    previewHeader->addWidget(previewName_, 1);
    previewHeader->addWidget(previewSize_);
    center->addLayout(previewHeader);
    viewer_ = new ImageViewer;
    viewer_->setObjectName(QStringLiteral("previewCanvas"));
    center->addWidget(viewer_, 1);
    auto* layers = new QHBoxLayout;
    detected_ = new QCheckBox(tr("○ 检测角点"));
    detected_->setObjectName(QStringLiteral("detectedOverlay"));
    projected_ = new QCheckBox(tr("＋ 重投影点"));
    projected_->setObjectName(QStringLiteral("projectedOverlay"));
    detected_->setChecked(true);
    projected_->setChecked(true);
    layers->addWidget(detected_);
    layers->addWidget(projected_);
    layers->addStretch();
    center->addLayout(layers);
    imageMessage_ = label({}, "imageMessage");
    imageMessage_->setWordWrap(true);
    center->addWidget(imageMessage_);

    auto* info = card(*columns, 228);
    info->addWidget(label(tr("标定结果"), "heading"));
    info->addWidget(label(tr("总体重投影误差"), "muted"));
    overallError_ = label({}, "metric");
    overallError_->setAccessibleName(tr("总体重投影误差"));
    info->addWidget(overallError_);
    auto* separator = new QFrame;
    separator->setObjectName(QStringLiteral("separator"));
    separator->setFixedHeight(1);
    info->addWidget(separator);
    auto addField = [info](const QString& name) {
        info->addWidget(label(name, "muted"));
        auto* value = label(QStringLiteral("—"));
        value->setWordWrap(true);
        value->setTextInteractionFlags(Qt::TextSelectableByMouse);
        info->addWidget(value);
        return value;
    };
    boardSize_ = addField(tr("棋盘格内角点（列 × 行）"));
    squareSize_ = addField(tr("方格边长"));
    focalLength_ = addField(tr("焦距 fx / fy"));
    principalPoint_ = addField(tr("主点 cx / cy"));
    distortion_ = addField(tr("畸变参数"));
    distortion_->setObjectName(QStringLiteral("distortionValues"));
    info->addStretch();

    statusBar()->setSizeGripEnabled(false);
    statusBar()->showMessage(simulated ? tr("当前结果来自模拟数据") : tr("就绪"));
    setStyleSheet(QStringLiteral(R"(
        QMainWindow, #workspace, QStatusBar { background: #edf2f6; color: #172b3e; }
        QMainWindow { font-family: "Microsoft YaHei UI", "Noto Sans CJK SC", sans-serif; font-size: 13px; }
        QLabel { color: #172b3e; background: transparent; }
        QFrame#card { background: #ffffff; border: 1px solid #d9e3eb; border-radius: 12px; }
        QLabel#title { font-size: 29px; font-weight: 700; }
        QLabel#heading { font-size: 16px; font-weight: 700; }
        QLabel#badge { background: #d7eee9; color: #13594f; border-radius: 8px; padding: 5px 9px; font-weight: 600; }
        QLabel#muted, QStatusBar { color: #506579; }
        QLabel#metric { color: #006c62; font-size: 29px; font-weight: 700; }
        QFrame#separator { background: #e3ebf1; }
        QLabel#imageMessage { background: #e9f4f1; color: #15564b; border-radius: 6px; padding: 8px 10px; }
        QLabel#imageMessage[failed="true"] { background: #faece7; color: #852e20; }
        QListWidget { background: white; border: 0; outline: 0; }
        QListWidget::item { background: #f3f6f9; color: #25394c; border: 1px solid transparent;
                            border-radius: 7px; padding: 7px; }
        QListWidget::item:hover { background: #e8f1f5; }
        QListWidget::item:selected { background: #dcefeb; color: #134f48; border-color: #70a99f; }
        QListWidget:focus { border: 1px solid #0a746a; }
        QComboBox QAbstractItemView { background: #ffffff; color: #172b3e;
                                     selection-background-color: #dcefeb; selection-color: #134f48; }
        QCheckBox { color: #25394c; spacing: 6px; }
        QCheckBox#detectedOverlay { color: #006c62; }
        QCheckBox#projectedOverlay { color: #8b3618; }
        QCheckBox#detectedOverlay:disabled, QCheckBox#projectedOverlay:disabled { color: #657688; }
    )"));

    connect(images_, &QListWidget::currentItemChanged, this, &MainWindow::selectImage);
    connect(lens_, &QComboBox::currentIndexChanged, this, [this](int index) {
        if (snapshot_ && index >= 0) {
            auto config = snapshot_->config;
            config.model = static_cast<LensModel>(lens_->itemData(index).toInt());
            controller_.requestSetConfig(config);
        }
    });
    connect(detected_, &QCheckBox::toggled, viewer_, &ImageViewer::showDetected);
    connect(projected_, &QCheckBox::toggled, viewer_, &ImageViewer::showProjected);
    connect(&controller_, &ControllerContract::stateChanged, this, &MainWindow::showSnapshot);
    connect(&controller_, &ControllerContract::resultReady, this,
            [this](const TaskContext& context, const ResultPtr& result) {
        if (snapshot_ && context.inputRevision == snapshot_->inputRevision) {
            showResult(result);
        }
    });
    connect(&controller_, &ControllerContract::previewReady, this,
            [this](const TaskContext& context, const ImageId& imageId, const ImagePtr& image) {
        if (snapshot_ && context.inputRevision == snapshot_->inputRevision &&
            imageId == currentImage_ && image) {
            viewer_->setImage(*image);
            previewSize_->setText(tr("%1 × %2 px").arg(image->cols).arg(image->rows));
        }
    });
    connect(&controller_, &ControllerContract::detectionReady, this,
            [this](const TaskContext& context, const DetectionPtr& detection) {
        if (snapshot_ && context.inputRevision == snapshot_->inputRevision &&
            detection && detection->imageId == currentImage_) {
            detection_ = detection;
            updateOverlays();
        }
    });
    connect(&controller_, &ControllerContract::operationFailed, this,
            [this](const TaskContext& context, const OperationError& error) {
        if (snapshot_ && context.inputRevision == snapshot_->inputRevision) {
            statusBar()->showMessage(QString::fromStdString(error.message), 5000);
        }
    });
    showResult({});
    showSnapshot(controller_.snapshot());
}

void MainWindow::showSnapshot(SnapshotPtr snapshot)
{
    const bool revised = snapshot_ && snapshot && snapshot_->inputRevision != snapshot->inputRevision;
    snapshot_ = std::move(snapshot);
    if (revised || !snapshot_ || snapshot_->state != AppState::ResultValid) {
        detection_.reset();
        showResult({});
    }

    const QSignalBlocker lensSignals(lens_);
    const QSignalBlocker imageSignals(images_);
    images_->clear();
    lens_->setEnabled(snapshot_ && !snapshot_->busy);
    if (snapshot_) {
        const auto& config = snapshot_->config;
        lens_->setCurrentIndex(lens_->findData(static_cast<int>(config.model)));
        boardSize_->setText(tr("%1 × %2").arg(config.innerCols).arg(config.innerRows));
        squareSize_->setText(config.squareSize > 0.0
            ? tr("%1 %2").arg(QString::number(config.squareSize), lengthUnit(config.unit))
            : tr("待设置"));

        int index = 0;
        for (const auto& image : snapshot_->images) {
            const QString name = displayName(image.record, index++);
            QString subtitle = statusText(image.record.detectionState);
            if (image.rmsPx) {
                subtitle += tr(" · %1 px").arg(number(*image.rmsPx, 3));
            }
            auto* item = new QListWidgetItem(name + QLatin1Char('\n') + subtitle, images_);
            item->setData(Qt::UserRole, QString::fromStdString(image.record.imageId));
            item->setData(Qt::UserRole + 1, name);
            item->setToolTip(image.record.pathUtf8.empty() ? name : QString::fromStdString(image.record.pathUtf8));
            if (image.record.imageId == currentImage_) {
                images_->setCurrentItem(item);
            }
        }
    }
    if (!images_->currentItem() && images_->count() > 0) {
        images_->setCurrentRow(0);
    }
    imageCount_->setText(tr("%1 张图片").arg(images_->count()));
    selectImage();
}

void MainWindow::selectImage()
{
    const auto* item = images_->currentItem();
    const ImageId selected = item ? item->data(Qt::UserRole).toString().toStdString() : ImageId{};
    const bool changed = selected != currentImage_;
    if (changed) {
        currentImage_ = selected;
        detection_.reset();
        viewer_->clearImage();
        previewSize_->clear();
    }

    if (!item || !snapshot_) {
        previewName_->setText(tr("图片预览"));
        showMessage(tr("暂无图片"), false);
        updateOverlays();
        return;
    }

    previewName_->setText(item->data(Qt::UserRole + 1).toString());
    const auto match = std::find_if(snapshot_->images.begin(), snapshot_->images.end(),
        [this](const ImageRow& row) { return row.record.imageId == currentImage_; });
    if (match != snapshot_->images.end()) {
        if (match->detectionError) {
            showMessage(QString::fromStdString(match->detectionError->message), true);
        } else {
            showMessage(statusText(match->record.detectionState), false);
        }
    }
    updateOverlays();
    if (changed) {
        controller_.requestPreview(currentImage_);
    }
}

void MainWindow::showResult(ResultPtr result)
{
    result_ = std::move(result);
    if (!result_) {
        overallError_->setText(QStringLiteral("—"));
        focalLength_->setText(QStringLiteral("—"));
        principalPoint_->setText(QStringLiteral("—"));
        distortion_->setText(QStringLiteral("—"));
        updateOverlays();
        return;
    }

    const auto& solution = result_->solution;
    overallError_->setText(tr("%1 px").arg(number(result_->errors.overallRmsPx, 3)));
    focalLength_->setText(tr("%1 / %2 px").arg(number(solution.K(0, 0), 2), number(solution.K(1, 1), 2)));
    principalPoint_->setText(tr("%1 / %2 px").arg(number(solution.K(0, 2), 2), number(solution.K(1, 2), 2)));
    const QStringList names = solution.config.model == LensModel::Pinhole
        ? QStringList{QStringLiteral("k1"), QStringLiteral("k2"), QStringLiteral("p1"), QStringLiteral("p2"), QStringLiteral("k3")}
        : QStringList{QStringLiteral("k1"), QStringLiteral("k2"), QStringLiteral("k3"), QStringLiteral("k4")};
    QStringList values;
    const auto count = std::min(static_cast<std::size_t>(names.size()), solution.D.size());
    for (std::size_t index = 0; index < count; ++index) {
        values.append(tr("%1  %2").arg(names.at(index), QString::number(solution.D[index])));
    }
    distortion_->setText(values.join(QLatin1Char('\n')));
    updateOverlays();
}

void MainWindow::updateOverlays()
{
    const ViewProjection* projection = nullptr;
    if (result_) {
        const auto& views = result_->solution.views;
        const auto match = std::find_if(views.begin(), views.end(),
            [this](const ViewProjection& view) { return view.imageId == currentImage_; });
        if (match != views.end()) {
            projection = &*match;
        }
    }

    const std::vector<cv::Point2f> empty;
    const auto& observed = detection_ ? detection_->corners : projection ? projection->observed : empty;
    const auto& projected = projection ? projection->projected : empty;
    viewer_->setPoints(observed, projected);
    detected_->setEnabled(!observed.empty());
    projected_->setEnabled(!projected.empty());
}

void MainWindow::showMessage(const QString& message, bool failed)
{
    imageMessage_->setText(message);
    if (imageMessage_->property("failed").toBool() != failed) {
        imageMessage_->setProperty("failed", failed);
        imageMessage_->style()->unpolish(imageMessage_);
        imageMessage_->style()->polish(imageMessage_);
    }
}

} // namespace camcalib::ui
