// Build the calibration workspace and connect user actions, previews and result displays.

#include "MainWindow.hpp"
#include "ImageViewer.hpp"
#include "CameraDialog.hpp"
#include "ResultPlots.hpp"
#include <QTabWidget>
#include <QSplitter>
#include <QWidgetAction>
#include <QLineEdit>
#include <QSaveFile>
#include <QTextStream>
#include <QTableWidget>
#include <QHeaderView>
#include "CalibrationSerializer.hpp"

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
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QPushButton>
#include <QFileDialog>
#include <QMenuBar>
#include <QMessageBox>
#include <QAction>
#include <QCloseEvent>
#include <QDir>
#include <QToolButton>
#include <QDialog>
#include <QDialogButtonBox>
#include <QGroupBox>
#include <QRadioButton>
#include <QGridLayout>
#include <QPainter>
#include <QStyleOptionButton>
#include <QStyleOptionToolButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QResizeEvent>
#include <QTimer>
#include <QButtonGroup>
#include <QCursor>

static void initializeToolIcons() { Q_INIT_RESOURCE(icons); }

#include <algorithm>

namespace camcalib::ui {
namespace {

class RibbonScrollArea final : public QScrollArea {
public:
    void updateHeight() {
        if (!widget()) return;
        const QSize content = widget()->minimumSizeHint();
        const int bar = content.width() > viewport()->width() ? horizontalScrollBar()->sizeHint().height() : 0;
        const int height = content.height() + bar + 2 * frameWidth();
        if (height != this->height()) setFixedHeight(height);
    }
protected:
    void resizeEvent(QResizeEvent* event) override {
        QScrollArea::resizeEvent(event);
        QTimer::singleShot(0, this, [this] { updateHeight(); });
    }
};

class RibbonToolButton final : public QToolButton {
public:
    RibbonToolButton() { setMouseTracking(true); }
protected:
    bool event(QEvent* event) override {
        const bool handled = QToolButton::event(event);
        if (event->type()==QEvent::MouseMove || event->type()==QEvent::Enter || event->type()==QEvent::Leave) update();
        return handled;
    }
    void paintEvent(QPaintEvent*) override {
        QStyleOptionToolButton option; initStyleOption(&option);
        option.state &= ~QStyle::State_MouseOver;
        option.text.clear(); option.icon = QIcon();
        QPainter painter(this); style()->drawComplexControl(QStyle::CC_ToolButton, &option, &painter, this);
        const int split = iconSize().width()+10;
        if (isEnabled() && underMouse()) {
            const QRect area(1,1,width()-2,height()-2);
            painter.setPen(QColor("#70a9d1")); painter.setBrush(QColor("#dcecf8")); painter.drawRoundedRect(area,3,3);
        }
        icon().paint(&painter,QRect(4,(height()-iconSize().height())/2,iconSize().width(),iconSize().height()),Qt::AlignCenter,
            isEnabled() ? QIcon::Normal : QIcon::Disabled);
        painter.setPen(palette().color(isEnabled() ? QPalette::Active : QPalette::Disabled,QPalette::ButtonText));
        painter.drawText(QRect(split,0,width()-split-4,height()),Qt::AlignVCenter | Qt::AlignLeft,text());
    }
};

class RibbonButton final : public QPushButton {
public:
    explicit RibbonButton(const QString& text) : QPushButton(text) {
        setSizePolicy(QSizePolicy::Minimum,QSizePolicy::Fixed); setMouseTracking(true);
    }
    QSize sizeHint() const override {
        int width=86;const auto lines=text().split('\n');
        for(const auto& line:lines)width=std::max(width,fontMetrics().horizontalAdvance(line)+24);
        return QSize(width,std::max(96,52+fontMetrics().lineSpacing()*static_cast<int>(lines.size())+4));
    }
    QSize minimumSizeHint() const override { return sizeHint(); }
protected:
    bool event(QEvent* event) override {
        const bool handled = QPushButton::event(event);
        if (event->type()==QEvent::MouseMove || event->type()==QEvent::Enter || event->type()==QEvent::Leave) update();
        return handled;
    }
    void paintEvent(QPaintEvent*) override {
        QStyleOptionButton option; initStyleOption(&option);
        option.features &= ~QStyleOptionButton::HasMenu;
        option.state &= ~QStyle::State_MouseOver;
        option.text.clear(); option.icon = QIcon();
        QPainter painter(this); style()->drawControl(QStyle::CE_PushButton, &option, &painter, this);
        if (isEnabled() && underMouse()) {
            const bool overIcon = mapFromGlobal(QCursor::pos()).y() < 52;
            const QRect area = property("splitHighlight").toBool()
                ? (overIcon ? QRect(1,1,width()-2,50) : QRect(1,52,width()-2,height()-53))
                : QRect(1,1,width()-2,height()-2);
            painter.setPen(QColor("#70a9d1")); painter.setBrush(QColor("#dcecf8"));
            painter.drawRoundedRect(area, 3, 3);
        }
        icon().paint(&painter, QRect((width()-30)/2,11,30,30), Qt::AlignCenter,
            isEnabled() ? QIcon::Normal : QIcon::Disabled);
        painter.setPen(palette().color(isEnabled() ? QPalette::Active : QPalette::Disabled, QPalette::ButtonText));
        painter.drawText(QRect(3,52,width()-6,height()-54), Qt::AlignCenter, text());
    }
};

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
    layout->setContentsMargins(4, 0, 4, 4);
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
    : QMainWindow(parent), controller_(controller), simulated_(simulated)
{
    setWindowTitle(simulated ? tr("相机标定 · MOCK 模拟演示") : tr("相机标定"));
    setMinimumSize(960, 590);
    resize(1440, 860);
    auto* root = new QWidget;
    root->setObjectName(QStringLiteral("workspace"));
    setCentralWidget(root);
    auto* layout = new QVBoxLayout(root);
    layout->setContentsMargins(24, 20, 24, 16);
    layout->setSpacing(16);

    initializeToolIcons();
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto* tab = label("  CALIBRATION", "ribbonTab");
    tab->setFixedHeight(32);
    layout->addWidget(tab);
    auto* ribbon = new QFrame;
    ribbon->setObjectName("ribbon");
    auto* tools = new QHBoxLayout(ribbon);
    tools->setContentsMargins(8, 3, 8, 1);
    tools->setSpacing(4);
    QList<QWidget*> ribbonGroups;
    auto group = [tools, &ribbonGroups](const QString& title) {
        auto* frame = new QFrame; frame->setObjectName("ribbonGroup");
        ribbonGroups.append(frame);
        frame->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
        auto* col = new QVBoxLayout(frame); col->setContentsMargins(4, 0, 4, 0);
        col->setSpacing(0);
        auto* row = new QHBoxLayout; row->setSpacing(4); col->addLayout(row, 1);
        auto* caption = label(title, "groupCaption"); caption->setAlignment(Qt::AlignHCenter | Qt::AlignBottom);
        col->addWidget(caption); tools->addWidget(frame);
        auto* divider=new QFrame; divider->setFrameShape(QFrame::VLine); divider->setFrameShadow(QFrame::Plain); divider->setStyleSheet("color: #b8b8b8;"); tools->addWidget(divider); ribbonGroups.append(divider); return row;
    };
    auto largeButton = [](QHBoxLayout* row, const QString& text, QStyle::StandardPixmap icon) {
        auto* b = new RibbonButton(text); b->setIcon(b->style()->standardIcon(icon));
        b->setIconSize(QSize(30,30)); b->setMinimumHeight(b->sizeHint().height()); row->addWidget(b); return b;
    };
    auto* file = group("FILE");
    auto* newSession = largeButton(file, "New\nSession", QStyle::SP_FileIcon);
    newSession->setObjectName("newSession");
    newSession->setProperty("splitHighlight", true);
    connect(newSession, &QPushButton::clicked, this, [this] {
        if (snapshot_ && !snapshot_->busy && confirmDiscard()) controller_.requestNewProject();
    });
    auto* openSession = largeButton(file, "Open\nSession", QStyle::SP_DirOpenIcon);
    openSession->setProperty("splitHighlight", true);
    auto* saveBox = new QWidget; auto* saveLayout = new QVBoxLayout(saveBox);
    saveBox->setFixedSize(90,96);
    saveLayout->setContentsMargins(0,0,0,0); saveLayout->setSpacing(0);
    auto* saveSession = new QPushButton; saveSession->setObjectName("saveSession");
    saveSession->setIcon(style()->standardIcon(QStyle::SP_DialogSaveButton)); saveSession->setIconSize(QSize(30,30));
    saveSession->setFixedSize(90,52); saveLayout->addWidget(saveSession);
    auto* saveMenu=new QMenu(saveSession);
    connect(saveMenu->addAction(tr("Save…")),&QAction::triggered,this,[this]{saveProject();});
    connect(saveMenu->addAction(tr("Save As…")),&QAction::triggered,this,[this]{saveProject(true);});
    auto* saveDropdown = new QToolButton; saveDropdown->setText("Save\nSession ▼");
    saveDropdown->setObjectName("saveSessionMenu"); saveDropdown->setFixedSize(90,44);
    saveDropdown->setPopupMode(QToolButton::InstantPopup); saveDropdown->setMenu(saveMenu);
    saveLayout->addWidget(saveDropdown); file->addWidget(saveBox);
    auto* addBox = new QWidget; auto* addLayout = new QVBoxLayout(addBox);
    addLayout->setContentsMargins(0,0,0,0); addLayout->setSpacing(0);
    importButton_ = new QPushButton;
    importButton_->setObjectName("importImages");
    importButton_->setAccessibleName("Add Images from file");
    // Draw the green import arrow rather than depending on a platform icon theme.
    QPixmap importPixmap(48,48); importPixmap.fill(Qt::transparent);
    { QPainter painter(&importPixmap); painter.setRenderHint(QPainter::Antialiasing);
      painter.setPen(QPen(QColor("#666666"), 2)); painter.setBrush(QColor("#f5f5f5"));
      painter.drawRect(6,29,36,15);
      painter.setPen(QPen(QColor("#008718"), 2)); painter.setBrush(QColor("#e5ffe5"));
      QPolygon arrow; arrow << QPoint(12,3) << QPoint(26,3) << QPoint(32,13) << QPoint(32,22)
          << QPoint(40,22) << QPoint(27,35) << QPoint(15,22) << QPoint(23,22) << QPoint(23,13);
      painter.drawPolygon(arrow); }
    importButton_->setIcon(QIcon(importPixmap)); importButton_->setIconSize(QSize(44,44));
    importButton_->setFixedSize(90,52); addLayout->addWidget(importButton_);
    auto* dropdown = new QToolButton; dropdown->setText("Add\nImages ▼");
    dropdown->setObjectName("addImagesMenu"); dropdown->setFixedSize(90,44);
    dropdown->setPopupMode(QToolButton::InstantPopup);
    auto* addMenu = new QMenu(dropdown);
    auto* fromFile = addMenu->addAction(QIcon(importPixmap), "From File...");
    fromFile->setObjectName("fromFile");
    auto* fromCamera = addMenu->addAction(style()->standardIcon(QStyle::SP_ComputerIcon), "From Camera...");
    fromCamera->setObjectName("fromCamera");
    fromCamera->setText(tr("From Camera…"));
    fromCamera->setEnabled(!simulated_);
    dropdown->setMenu(addMenu); addLayout->addWidget(dropdown); file->addWidget(addBox);
    connect(importButton_, &QPushButton::clicked, this, &MainWindow::importImages);
    connect(fromFile, &QAction::triggered, this, &MainWindow::importImages);
    connect(fromCamera, &QAction::triggered, this, &MainWindow::importFromCamera);
    connect(openSession, &QPushButton::clicked, this, [this] {
        auto path = QFileDialog::getOpenFileName(this, tr("Open Session"), {}, "Project (*.camcalib.json *.json)");
        if (!path.isEmpty() && confirmDiscard()) controller_.requestLoadProject(path);
    });
    connect(saveSession, &QPushButton::clicked, this, [this] { saveProject(); });
    auto updateSessionButtons = [this,openSession,saveSession,saveDropdown](SnapshotPtr state) {
        openSession->setEnabled(state && !state->busy && !simulated_);
        saveSession->setEnabled(state && state->canSave && !simulated_);
        saveDropdown->setEnabled(state && state->canSave && !simulated_);
    };
    connect(&controller_, &ControllerContract::stateChanged, this, updateSessionButtons);
    updateSessionButtons(controller_.snapshot());
    auto* zoom = group("ZOOM");
    auto* zoomColumn = new QVBoxLayout; zoom->addLayout(zoomColumn);
    auto* toolGroup = new QButtonGroup(this); toolGroup->setExclusive(false);
    const char* toolNames[] = {"Zoom In", "Zoom Out", "Pan"};
    const char* resourceNames[] = {":/tools/zoom-in", ":/tools/zoom-out", ":/tools/pan"};
    for (int index = 0; index < 3; ++index) {
        QImage source(resourceNames[index]);
        // Trim surrounding white margins while retaining the full lens/handle outline.
        QRect bounds;
        for (int y=0; y<source.height(); ++y) for (int x=0; x<source.width(); ++x) {
            const QColor pixel = source.pixelColor(x,y);
            if (pixel.alpha()>0 && qGray(pixel.rgb())<180) bounds |= QRect(x,y,1,1);
        }
        if (!bounds.isEmpty()) source = source.copy(bounds.adjusted(-2,-2,2,2).intersected(source.rect()));
        source = source.convertToFormat(QImage::Format_ARGB32);
        // Remove the white matte for both toolbar icons and bitmap cursors.
        for (int y=0; y<source.height(); ++y) for (int x=0; x<source.width(); ++x) {
            const QColor color = source.pixelColor(x,y);
            const int white = std::min({color.red(),color.green(),color.blue()});
            const int alpha = white>235 ? 0 : 255-white;
            source.setPixelColor(x,y,alpha ? QColor((color.red()-white)*255/alpha,
                (color.green()-white)*255/alpha,(color.blue()-white)*255/alpha,
                alpha*color.alpha()/255) : QColor(0,0,0,0));
        }
        QPixmap icon = QPixmap::fromImage(source).scaled(30,30,Qt::KeepAspectRatio,Qt::SmoothTransformation);
        auto* tool = new RibbonToolButton; tool->setText(toolNames[index]); tool->setIcon(QIcon(icon));
        tool->setIconSize(QSize(24,24)); tool->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        tool->setCheckable(true); tool->setObjectName(index==0 ? "zoomIn" : index==1 ? "zoomOut" : "pan");
        toolGroup->addButton(tool); zoomColumn->addWidget(tool);
        tool->setToolTip(index==2 ? "Drag the image to pan" : "Select this tool, then click the image to zoom");
        connect(tool, &QToolButton::clicked, this, [this,index,icon,tool,toolGroup](bool checked) {
            for (auto* other : toolGroup->buttons()) if (other!=tool) other->setChecked(false);
            const auto mode = index==0 ? ImageViewer::Tool::ZoomIn : index==1 ? ImageViewer::Tool::ZoomOut : ImageViewer::Tool::Pan;
            for (auto* canvas : {viewer_, corrected_}) {
                canvas->setTool(checked ? mode : ImageViewer::Tool::None, checked ? QCursor(icon,icon.width()/2,icon.height()/2) : QCursor(Qt::ArrowCursor));

            }
        });
    }
    auto* layoutGroup = group("LAYOUT");
    auto* defaultLayout = largeButton(layoutGroup, "Default\nLayout", QStyle::SP_TitleBarNormalButton);
    defaultLayout->setObjectName("defaultLayout");
    connect(defaultLayout, &QPushButton::clicked, this, [this,toolGroup] {
        for (auto* button : toolGroup->buttons()) button->setChecked(false);
        for (auto* canvas : {viewer_,corrected_}) { canvas->resetView(); canvas->setTool(ImageViewer::Tool::None,QCursor(Qt::ArrowCursor)); }
        findChild<QSplitter*>("workspaceSplitter")->setSizes({280, 700, 228, 360});
        findChild<QSplitter*>("resultSplitter")->setSizes({250,360});
    });
    auto* model = group("CAMERA MODEL");
    auto* modelColumn = new QVBoxLayout; model->addLayout(modelColumn);
    modelColumn->addWidget(label("Camera Model:"));
    lens_ = new QComboBox(this); lens_->setObjectName("lensModel");
    lens_->addItem("Standard", static_cast<int>(LensModel::Pinhole));
    lens_->addItem("Fisheye", static_cast<int>(LensModel::Fisheye)); lens_->hide();
    standardModel_=new QRadioButton("Standard"); fisheyeModel_=new QRadioButton("Fisheye");
    standardModel_->setObjectName("standardModel"); fisheyeModel_->setObjectName("fisheyeModel");
    auto* models=new QButtonGroup(this); models->addButton(standardModel_); models->addButton(fisheyeModel_);
    modelColumn->addWidget(standardModel_); modelColumn->addWidget(fisheyeModel_);
    connect(standardModel_, &QRadioButton::clicked, this, [this]{lens_->setCurrentIndex(0);});
    connect(fisheyeModel_, &QRadioButton::clicked, this, [this]{lens_->setCurrentIndex(1);});
    optionsButton_ = largeButton(model, "Options\n▼", QStyle::SP_FileDialogDetailedView);
    optionsButton_->setObjectName("calibrationOptions");
    connect(optionsButton_, &QPushButton::clicked, this, &MainWindow::showOptions);
    calibrateButton_ = largeButton(group("CALIBRATE"), "Calibrate", QStyle::SP_MediaPlay);
    calibrateButton_->setObjectName("calibrate");
    auto* view = group("VIEW");
    undistortButton_ = largeButton(view, "Show\nUndistorted", QStyle::SP_FileDialogContentsView);
    undistortButton_->setObjectName("undistort");
    undistortButton_->setCheckable(true);
    auto* scaleColumn = new QVBoxLayout;
    scaleColumn->setContentsMargins(0,0,0,0); scaleColumn->setSpacing(1);
    scaleColumn->addWidget(label("Fisheye Scale", "fisheyeScaleLabel"));
    fisheyeScale_ = new QDoubleSpinBox; fisheyeScale_->setObjectName("fisheyeScale");
    fisheyeScale_->setRange(0.25,4.0); fisheyeScale_->setDecimals(2); fisheyeScale_->setSingleStep(0.1);
    fisheyeScale_->setValue(1.0); fisheyeScale_->setKeyboardTracking(false);
    fisheyeScale_->setToolTip(tr("鱼眼输出倍率：大于 1 放大，小于 1 保留更广视野；不改变标定参数。"));
    scaleColumn->addWidget(fisheyeScale_); scaleColumn->setAlignment(Qt::AlignVCenter); view->addLayout(scaleColumn);
    exportButton_ = largeButton(group("EXPORT"), "Export Camera\nParameters ▼", QStyle::SP_DialogApplyButton);
    exportButton_->setObjectName("exportCameraParameters");
    auto* parameterMenu = new QMenu(exportButton_);
    auto* workspace = parameterMenu->addAction("Export Parameters to Workspace"); workspace->setObjectName("exportWorkspace");
    auto* matlab = parameterMenu->addAction("Generate MATLAB script"); matlab->setObjectName("generateMatlabScript");
    connect(workspace,&QAction::triggered,this,&MainWindow::exportWorkspace);
    connect(matlab,&QAction::triggered,this,&MainWindow::exportMatlabScript);
    exportButton_->setMenu(parameterMenu);
    tools->addStretch();
    auto* ribbonScroll = new RibbonScrollArea; ribbonScroll->setWidget(ribbon);
    ribbonScroll->setWidgetResizable(true); ribbonScroll->setFrameShape(QFrame::NoFrame);
    ribbonScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    ribbonScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    auto* ribbonRow = new QHBoxLayout; ribbonRow->setContentsMargins(0,0,0,0); ribbonRow->setSpacing(0);
    ribbonRow->addWidget(ribbonScroll, 1);
    auto* collapseRibbon = new QToolButton; collapseRibbon->setText("⌃");
    collapseRibbon->setToolTip(tr("收起菜单栏")); ribbonRow->addWidget(collapseRibbon, 0, Qt::AlignBottom);
    layout->addLayout(ribbonRow);
    auto setRibbonCollapsed = [ribbonGroups, collapseRibbon, ribbonScroll](bool collapsed) {
        for (auto* frame : ribbonGroups) frame->setVisible(!collapsed);
        collapseRibbon->setText(collapsed ? "⌄" : "⌃");
        collapseRibbon->setToolTip(collapsed ? QObject::tr("展开菜单栏") : QObject::tr("收起菜单栏"));
        ribbonScroll->widget()->layout()->invalidate();
        QTimer::singleShot(0, ribbonScroll, [ribbonScroll] { ribbonScroll->updateHeight(); });
    };
    collapseRibbon->setCheckable(true);
    connect(collapseRibbon, &QToolButton::toggled, this, setRibbonCollapsed);
    connect(defaultLayout, &QPushButton::clicked, collapseRibbon, [collapseRibbon] { collapseRibbon->setChecked(false); });
    // Keep the existing configuration and detection commands available beneath the ribbon.
    auto* settings = new QHBoxLayout; settings->setContentsMargins(8,4,8,4);
    cols_ = new QSpinBox; rows_ = new QSpinBox;
    cols_->setObjectName("innerCols"); rows_->setObjectName("innerRows");
    for (auto* spin : {cols_, rows_}) { spin->setRange(3,1000); spin->setKeyboardTracking(false); }
    edge_ = new QDoubleSpinBox; edge_->setDecimals(4); edge_->setRange(0,1000000); edge_->setObjectName("squareSize");
    unit_ = new QComboBox;
    unit_->addItem("mm", int(LengthUnit::Millimeter)); unit_->addItem("cm", int(LengthUnit::Centimeter)); unit_->addItem("m", int(LengthUnit::Meter));
    settings->addWidget(label("Inner corners:")); settings->addWidget(cols_); settings->addWidget(label("x")); settings->addWidget(rows_);
    settings->addWidget(label("Square size:")); settings->addWidget(edge_); settings->addWidget(unit_);
    detectButton_ = new QPushButton("Detect Corners"); detectButton_->setObjectName("detectCorners"); settings->addWidget(detectButton_);
    cancelButton_ = new QPushButton("Cancel"); cancelButton_->setObjectName("cancelDetection"); settings->addWidget(cancelButton_);
    settings->addStretch();
    auto* advancedSettings = new QWidget(root); advancedSettings->setLayout(settings); layout->addWidget(advancedSettings);
    connect(detectButton_, &QPushButton::clicked, &controller_, &ControllerContract::requestDetect);
    connect(calibrateButton_, &QPushButton::clicked, this, [this] {
        const auto state = controller_.snapshot();
        if (state->busy) return;
        if (state->canCalibrate) { controller_.requestCalibrate(); return; }
        calibrateAfterDetection_ = true;
        controller_.requestDetect();
    });
    connect(&controller_, &ControllerContract::operationFinished, this, [this](TaskContext) {
        if (!calibrateAfterDetection_ || controller_.snapshot()->busy) return;
        calibrateAfterDetection_ = false;
        if (controller_.snapshot()->canCalibrate) controller_.requestCalibrate();
        else showMessage(tr("至少需要两张同尺寸、成功检测的图片和正数方格边长，请检查检测结果。"), true);
    });
    connect(cancelButton_, &QPushButton::clicked, this, [this] {
        calibrateAfterDetection_ = false;
        controller_.requestCancel();
    });
    connect(undistortButton_, &QPushButton::clicked, this, [this] {
        corrected_->clearImage(); corrected_->hide();
        if (!undistortButton_->isChecked()) { fisheyeScale_->setEnabled(false); return; }
        if (!currentImage_.empty()) controller_.requestUndistort(currentImage_, {0.0, fisheyeScale_->value()});
    });
    connect(fisheyeScale_, &QDoubleSpinBox::valueChanged, this, [this] {
        if (snapshot_ && !snapshot_->busy && snapshot_->config.model==LensModel::Fisheye &&
            undistortButton_->isChecked() && !currentImage_.empty())
            controller_.requestUndistort(currentImage_, {0.0,fisheyeScale_->value()});
    });
    connect(cols_, &QSpinBox::valueChanged, this, [this] { applyConfig(); });
    connect(rows_, &QSpinBox::valueChanged, this, [this] { applyConfig(); });
    connect(edge_, &QDoubleSpinBox::valueChanged, this, [this] { applyConfig(); });
    connect(unit_, &QComboBox::currentIndexChanged, this, [this] { applyConfig(); });

    auto* splitter = new QSplitter(Qt::Horizontal);
    splitter->setObjectName("workspaceSplitter"); splitter->setChildrenCollapsible(false);
    splitter->setHandleWidth(6); layout->addWidget(splitter, 1);
    auto* columnHost = new QWidget;
    auto* columns = new QHBoxLayout(columnHost); columns->setContentsMargins(0,0,0,0);
    columns->setSpacing(0);

    auto* library = card(*columns);
    auto* libraryWidget = library->parentWidget();
    libraryWidget->setMinimumWidth(180);
    auto* selectionBar = new QHBoxLayout;
    auto* multi = new QPushButton(tr("多选")); multi->setCheckable(true); multi->setObjectName("multiSelectImages");
    auto* all = new QPushButton(tr("全选"));
    auto* removeSelected = new QPushButton(tr("删除所选")); removeSelected->setObjectName("removeSelectedImages");
    selectionBar->addWidget(multi); selectionBar->addWidget(all); selectionBar->addWidget(removeSelected);
    library->addLayout(selectionBar);
    all->hide(); removeSelected->hide();
    connect(multi, &QPushButton::toggled, this, [this,all,removeSelected](bool enabled) {
        images_->clearSelection(); all->setVisible(enabled); removeSelected->setVisible(enabled);
    });
    connect(all, &QPushButton::clicked, this, [this] {
        if (!snapshot_ || snapshot_->busy) return;
        const auto state = snapshot_;
        const bool checked = !std::all_of(state->images.begin(),state->images.end(),
            [](const ImageRow& row) { return row.record.selected; });
        for (const auto& row : state->images) controller_.requestSetSelected(row.record.imageId,checked);
    });
    connect(removeSelected, &QPushButton::clicked, this, [this] {
        if (!snapshot_ || snapshot_->busy) return;
        QStringList ids;
        for (int i=0;i<images_->count();++i) {
            auto* item=images_->item(i);
            if (item->checkState()==Qt::Checked) ids << item->data(Qt::UserRole).toString();
        }
        if (ids.empty()) return;
        if (QMessageBox::question(this,tr("删除照片"),tr("移除选中的 %1 张照片？原始文件会保留。").arg(ids.size())) != QMessageBox::Yes) return;
        for (const auto& id : ids) controller_.requestRemove(id.toStdString());
    });
    library->addWidget(label("Data Browser", "browserHeading"));
    imageCount_ = label({}, "muted");
    library->addWidget(imageCount_);
    images_ = new QListWidget;
    images_->setObjectName(QStringLiteral("calibrationImages"));
    images_->setSelectionMode(QAbstractItemView::NoSelection);
    images_->setAccessibleName(tr("标定图片列表"));
    images_->setSpacing(3);
    images_->setIconSize(QSize(88,88));
    images_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    library->addWidget(images_, 1);
    images_->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(images_,&QListWidget::customContextMenuRequested,this,[this](const QPoint& point){
        auto* item=images_->itemAt(point);if(!item)return;
        const auto id=item->data(Qt::UserRole).toString().toStdString();
        QMenu menu(this);menu.setObjectName("imageContextMenu");
        auto* remove=menu.addAction("Remove");remove->setObjectName("removeImage");
        remove->setEnabled(snapshot_ && !snapshot_->busy);
        connect(remove,&QAction::triggered,this,[this,id]{controller_.requestRemove(id);});
        menu.exec(images_->viewport()->mapToGlobal(point));
    });

    auto* center = card(*columns);
    auto* previewHeader = new QHBoxLayout;
    previewName_ = label(tr("Image"), "heading");
    previewSize_ = label({}, "muted");
    previewHeader->addWidget(previewName_, 1);
    previewHeader->addWidget(previewSize_);
    center->addLayout(previewHeader);
    viewer_ = new ImageViewer;
    viewer_->onOpenImages = [this] { importImages(); };
    viewer_->setObjectName(QStringLiteral("previewCanvas"));
    auto* previews = new QHBoxLayout;
    previews->addWidget(viewer_, 1);
    corrected_ = new ImageViewer; corrected_->setObjectName("undistortedCanvas");
    corrected_->hide(); previews->addWidget(corrected_, 1); center->addLayout(previews, 1);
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
    info->parentWidget()->hide();
    resultPanel_ = new QWidget; resultPanel_->setObjectName("calibrationResultPanel"); resultPanel_->setMinimumWidth(320);
    resultPanel_->setMaximumWidth(480); columns->addWidget(resultPanel_);
    auto* resultsLayout = new QVBoxLayout(resultPanel_); resultsLayout->setContentsMargins(2,0,2,0);
    auto* resultSplitter = new QSplitter(Qt::Vertical); resultsLayout->addWidget(resultSplitter);
    auto* errorsBox = new QWidget; auto* errorLayout = new QVBoxLayout(errorsBox);errorLayout->setContentsMargins(0,0,0,0);
    auto* errorHeading=label("Reprojection Errors","heading");errorHeading->setFixedHeight(32);errorLayout->addWidget(errorHeading);
    errorPlot_ = new ResultPlot(ResultPlot::Errors); errorPlot_->setObjectName("reprojectionErrors"); errorLayout->addWidget(errorPlot_,1);
    resultSplitter->addWidget(errorsBox);
    auto* poses = new QTabWidget; poses->setObjectName("extrinsicsTabs");
    patternPlot_ = new ResultPlot(ResultPlot::PatternCentric);cameraPlot_ = new ResultPlot(ResultPlot::CameraCentric);
    poses->addTab(patternPlot_,"Pattern-centric");poses->addTab(cameraPlot_,"Camera-centric");resultSplitter->addWidget(poses);
    resultSplitter->setObjectName("resultSplitter");
    resultSplitter->setStretchFactor(0,2);resultSplitter->setStretchFactor(1,3);
    resultSplitter->setSizes({250,360});
    for(auto* plot : {errorPlot_,patternPlot_,cameraPlot_}) plot->onSelect=[this](const ImageId& id){
        for(int i=0;i<images_->count();++i) if(images_->item(i)->data(Qt::UserRole).toString().toStdString()==id) {images_->setCurrentRow(i);break;}
    };
    resultPanel_->hide();
    while (columns->count()) { auto* item = columns->takeAt(0); if (item->widget()) splitter->addWidget(item->widget()); delete item; }
    delete columnHost;
    splitter->setStretchFactor(0,0); splitter->setStretchFactor(1,1);
    splitter->setSizes({280,700,228,360});

    statusBar()->setSizeGripEnabled(false);
    statusBar()->showMessage(simulated ? tr("当前结果来自模拟数据") : tr("就绪"));
    setStyleSheet(QStringLiteral(R"(
        QMainWindow, #workspace, QStatusBar { background: #f5f5f5; color: #222; }
        QMainWindow { font-family: "Segoe UI", "Microsoft YaHei UI"; font-size: 14px; }
        QLabel { color: #222; }
        #ribbonTab { background: #064574; color: white; font-size: 17px; }
        #ribbon { background: #f5f5f5; border-bottom: 1px solid #888; }
        #ribbonGroup { border-right: 1px solid #bdbdbd; }
        #groupCaption { color: #666; }
        #ribbon QPushButton, #ribbon QToolButton { background: transparent; border: 1px solid transparent; padding: 3px; }
        #saveSession:hover, #importImages:hover, #saveSessionMenu:hover, #addImagesMenu:hover {
            background: #dcecf8; border: 1px solid #70a9d1;
        }
        #ribbon QToolButton:checked { background: #c4e0f5; border: 1px solid #70a9d1; }
        #saveSessionMenu::menu-indicator, #addImagesMenu::menu-indicator { image: none; width: 0px; }
        #ribbon QPushButton:disabled { color: #aaa; }
        QMenu { background: #fafafa; color: #222; border: 1px solid #888; padding: 2px; }
        QMenu::item { padding: 10px 25px 10px 10px; }
        QMenu::item:selected { background: #dceeff; }
        QFrame#card { background: #f5f5f5; border: 1px solid #999; border-radius: 0; }
        #browserHeading { background: #064574; color: white; padding: 6px; font-size: 17px; }
        #heading { font-size: 16px; }
        QListWidget { background: #f5f5f5; border: 0; }
        QListWidget::item { padding: 12px; border: 1px solid transparent; }
        QListWidget::item:selected { background: #b8ddf8; color: #111; border: 1px solid #3978a4; }
        #imageMessage { padding: 4px; color: #555; }
        #imageMessage[failed="true"] { color: #a32a20; }
        QDialog { background: #f5f5f5; }
        QGroupBox { border: 1px solid #888; margin-top: 24px; padding: 22px 14px 16px; }
        QGroupBox::title { subcontrol-origin: margin; left: 5px; top: 4px; }
    )"));

    ribbon->ensurePolished();
    for(auto* button:ribbon->findChildren<QPushButton*>()) {
        if(auto* ribbonButton=dynamic_cast<RibbonButton*>(button)) {
            ribbonButton->ensurePolished();
            ribbonButton->setMinimumSize(ribbonButton->minimumSize().expandedTo(ribbonButton->sizeHint()));
        }
    }
    ribbonScroll->updateHeight();
    connect(images_, &QListWidget::currentItemChanged, this, &MainWindow::selectImage);
    connect(images_, &QListWidget::itemChanged, this, [this](QListWidgetItem* item) {
        controller_.requestSetSelected(item->data(Qt::UserRole).toString().toStdString(), item->checkState() == Qt::Checked);
    });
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
    connect(&controller_, &ControllerContract::progressChanged, this, [this](const ProgressInfo& info) {
        if (!snapshot_ || info.context.inputRevision != snapshot_->inputRevision || !snapshot_->busy) return;
        QString name;
        if (info.imageId) for (const auto& row : snapshot_->images)
            if (row.record.imageId == *info.imageId) name = QFileInfo(QString::fromUtf8(row.record.pathUtf8.c_str())).fileName();
        statusBar()->showMessage(info.stage == Stage::Detect
            ? tr("检测 %1 / %2 · %3（可在图片之间取消）").arg(info.completed).arg(info.total).arg(name)
            : info.stage == Stage::Undistort ? tr("正在生成去畸变预览…") : tr("正在标定求解，请等待完成（此阶段不可立即取消）"));
    });
    connect(&controller_, &ControllerContract::undistortReady, this,
        [this](TaskContext context, const ImageId& id, ImagePtr image, cv::Matx33d) {
            if (!snapshot_ || context.inputRevision != snapshot_->inputRevision || id != currentImage_ || !image) return;
            if (!undistortButton_->isChecked()) return;
            corrected_->setImage(*image); corrected_->show();
            showMessage(tr("左：原图；右：去畸变 · %1 · 同分辨率，可能出现黑边或裁切")
                .arg(snapshot_->config.model == LensModel::Fisheye ? tr("鱼眼模型") : tr("普通模型")), false);
            statusBar()->showMessage(tr("去畸变预览完成"));
        });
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
            QString detail=QString::fromStdString(error.message);
            imageMessage_->setToolTip(QString::fromStdString(error.detail));
            if(error.code==ErrorCode::CalibrationFailed && snapshot_->config.model==LensModel::Fisheye)
                detail+=tr("\n鱼眼求解失败：请检查不同倾角和画面覆盖；角点检测成功不保证标定条件良好。可移除异常视图后重试，或补拍更多不同姿态图片。悬停此处可查看 OpenCV 详情。");
            showMessage(detail, true);
        }
    });
    showResult({});
    auto* projectMenu=menuBar()->addMenu(tr("项目"));
    auto* openProject=projectMenu->addAction(tr("打开项目…"));openProject->setObjectName("openProject");openProject->setShortcut(QKeySequence("Ctrl+Shift+O"));
    auto* save=projectMenu->addAction(tr("保存项目"));save->setObjectName("saveProject");save->setShortcut(QKeySequence::Save);
    auto* saveAs=projectMenu->addAction(tr("项目另存为…"));saveAs->setObjectName("saveProjectAs");saveAs->setShortcut(QKeySequence::SaveAs);
    connect(save,&QAction::triggered,this,[this]{saveProject();});
    connect(saveAs,&QAction::triggered,this,[this]{saveProject(true);});
    connect(openProject,&QAction::triggered,this,[this] {
        auto path=QFileDialog::getOpenFileName(this,tr("打开相机标定项目"),{},tr("相机标定项目 (*.camcalib.json *.json);;所有文件 (*)"));
        if(!path.isEmpty() && confirmDiscard())controller_.requestLoadProject(path);
    });
    auto projectActions=[this,openProject,save,saveAs](SnapshotPtr) {
        const auto state=controller_.snapshot();openProject->setEnabled(!state->busy);save->setEnabled(state->canSave);saveAs->setEnabled(state->canSave);
    };
    connect(&controller_,&ControllerContract::stateChanged,this,projectActions);projectActions({});
    connect(&controller_,&ControllerContract::projectSaved,this,[this](TaskContext,const QString& path){statusBar()->showMessage(tr("项目已保存：%1").arg(path),10000);});
    connect(&controller_,&ControllerContract::projectLoaded,this,[this](TaskContext,const QString& path,const QStringList& issues){
        statusBar()->showMessage(issues.empty()?tr("项目已打开：%1").arg(path):tr("项目已打开，%1 项诊断需处理").arg(issues.size()),10000);
        if(!issues.empty())QMessageBox::warning(this,tr("项目恢复诊断"),issues.join('\n'));
    });
    auto* exportMenu=menuBar()->addMenu(tr("参数与误差"));
    connect(&controller_,&ControllerContract::fileExported,this,[this](TaskContext, const QString& path) {
        statusBar()->showMessage(tr("已导出：%1").arg(path),10000);
    });
    auto* yaml=exportMenu->addAction(tr("导出 YAML 参数…"));yaml->setObjectName("exportYaml");
    auto* csv=exportMenu->addAction(tr("导出 CSV 误差…"));csv->setObjectName("exportCsv");
    auto* read=exportMenu->addAction(tr("打开 YAML 参数…"));read->setObjectName("readYaml");
    auto exportFile=[this](ExportKind kind) {
        auto path=QFileDialog::getSaveFileName(this,kind==ExportKind::ParametersYaml?tr("保存标定参数"):tr("保存逐图误差"),
            kind==ExportKind::ParametersYaml?"calibration.yml":"errors.csv",kind==ExportKind::ParametersYaml?"YAML (*.yml *.yaml)":"CSV (*.csv)");
        if(!path.isEmpty())controller_.requestExport(path,kind);
    };
    connect(yaml,&QAction::triggered,this,[exportFile]{exportFile(ExportKind::ParametersYaml);});
    connect(csv,&QAction::triggered,this,[exportFile]{exportFile(ExportKind::ErrorsCsv);});
    auto updateExports=[this,yaml,csv,read](SnapshotPtr) {
        const auto state=controller_.snapshot();yaml->setEnabled(state->canExport);csv->setEnabled(state->canExport);read->setEnabled(!state->busy);
    };
    connect(&controller_,&ControllerContract::stateChanged,this,updateExports);updateExports({});
    connect(read,&QAction::triggered,this,[this] {
        auto path=QFileDialog::getOpenFileName(this,tr("打开标定参数"),{},"YAML (*.yml *.yaml)");if(path.isEmpty())return;
        auto loaded=CalibrationSerializer::load(path);
        if(auto* error=std::get_if<OperationError>(&loaded)) { QMessageBox::warning(this,tr("参数读取失败"),QString::fromStdString(error->message+"\n"+error->detail));return; }
        const auto& result=std::get<CalibrationDocument>(loaded).result;const auto& s=result.solution;
        QString details=tr("模型：%1\n原图：%2 × %3 px\n棋盘格：%4 × %5\n边长：%6 %7\n有效图片：%8\n总体 RMS：%9 px\nfx / fy：%10 / %11 px\ncx / cy：%12 / %13 px")
            .arg(s.config.model==LensModel::Pinhole?tr("普通"):tr("鱼眼")).arg(s.imageSize.width).arg(s.imageSize.height)
            .arg(s.config.innerCols).arg(s.config.innerRows).arg(s.config.squareSize).arg(lengthUnit(s.config.unit)).arg(s.views.size())
            .arg(result.errors.overallRmsPx,0,'g',10).arg(s.K(0,0)).arg(s.K(1,1)).arg(s.K(0,2)).arg(s.K(1,2));
        details+=tr("\n畸变参数：");for(double x:s.D)details+=QString::number(x,'g',10)+" ";
        QMessageBox::information(this,tr("参数文件（已校验）"),details);
    });
    connect(&controller_, &ControllerContract::operationFinished, this, [this](TaskContext) {
        if (!importDetectionPending_ || controller_.snapshot()->busy) return;
        importDetectionPending_ = false;
        int success=0, failed=0, waiting=0;
        const auto finishedState = controller_.snapshot();
        for (const auto& row : finishedState->images) {
            if (std::find(importedIds_.begin(),importedIds_.end(),row.record.imageId)==importedIds_.end()) continue;
            if (row.record.detectionState==DetectionState::Success) ++success;
            else if (row.record.detectionState==DetectionState::Failed) ++failed;
            else ++waiting;
        }
        QString summary = tr("处理图片总数：%1\n新增图片：%2\n完整检测成功：%3\n未检测到完整标定板：%4\n未完成检测：%5\n重复图片（已跳过）：%6\n导入错误：%7")
            .arg(importTotal_).arg(importedIds_.size()).arg(success).arg(failed).arg(waiting).arg(importDuplicates_).arg(importIssues_.size());
        if (!importIssues_.empty()) summary += "\n\n" + importIssues_.join('\n');
        QMessageBox::information(this,tr("检测结果"),summary);
        importedIds_.clear();
    });
    showSnapshot(controller_.snapshot());
}

void MainWindow::showSnapshot(SnapshotPtr snapshot)
{
    const bool revised = snapshot_ && snapshot && snapshot_->inputRevision != snapshot->inputRevision;
    const bool startingDetection = snapshot && snapshot->state == AppState::Detecting && (!snapshot_ || snapshot_->state != AppState::Detecting);
    snapshot_ = std::move(snapshot);
    if (revised || startingDetection) detection_.reset();
    if(revised){currentImage_.clear();viewer_->clearImage();previewSize_->clear();}
    setWindowTitle((simulated_?tr("相机标定 · MOCK 模拟演示"):tr("相机标定"))+QStringLiteral(" [*]"));setWindowModified(snapshot_ && snapshot_->dirty);
    if (revised || !snapshot_ || snapshot_->state != AppState::ResultValid) { corrected_->clearImage(); corrected_->hide(); undistortButton_->setChecked(false); }
    if (revised || !snapshot_ || snapshot_->state != AppState::ResultValid) {
        showResult({});
    }

    const QSignalBlocker lensSignals(lens_);
    const QSignalBlocker imageSignals(images_);
    images_->clear();
    lens_->setEnabled(snapshot_ && !snapshot_->busy);
    standardModel_->setEnabled(lens_->isEnabled()); fisheyeModel_->setEnabled(lens_->isEnabled());
    const bool idle = snapshot_ && !snapshot_->busy;
    for (QWidget* widget : QList<QWidget*>{cols_, rows_, edge_, unit_, fisheyeScale_, importButton_, images_}) widget->setEnabled(idle);
    findChild<QToolButton*>("addImagesMenu")->setEnabled(idle);
    findChild<QAction*>("fromCamera")->setEnabled(idle && !simulated_);
    findChild<QPushButton*>("newSession")->setEnabled(idle && !simulated_);
    optionsButton_->setEnabled(idle);
    exportButton_->setEnabled(snapshot_ && snapshot_->canExport);
    detectButton_->setEnabled(snapshot_ && snapshot_->canDetect);
    const auto selectedCount = snapshot_ ? std::count_if(snapshot_->images.begin(), snapshot_->images.end(),
        [](const ImageRow& row) { return row.record.selected; }) : 0;
    calibrateButton_->setEnabled(idle && (snapshot_->canCalibrate ||
        (selectedCount>=3 && snapshot_->config.squareSize>0)));
    calibrateButton_->setToolTip(tr("至少添加两张不同姿态、同尺寸的有效图片并设置正数边长；单张图片可使用 Detect Corners 查看角点与坐标轴。"));
    cancelButton_->setEnabled(snapshot_ && snapshot_->canCancel);
    undistortButton_->setEnabled(idle && snapshot_->state == AppState::ResultValid && !snapshot_->images.empty());
    fisheyeScale_->setEnabled(idle && snapshot_->config.model==LensModel::Fisheye && undistortButton_->isChecked());
    if (snapshot_) {
        const auto& config = snapshot_->config;
        const QSignalBlocker c(cols_), r(rows_), e(edge_), u(unit_);
        cols_->setValue(config.innerCols); rows_->setValue(config.innerRows); edge_->setValue(config.squareSize);
        unit_->setCurrentIndex(unit_->findData(static_cast<int>(config.unit)));
        lens_->setCurrentIndex(lens_->findData(static_cast<int>(config.model)));
        standardModel_->setChecked(config.model==LensModel::Pinhole); fisheyeModel_->setChecked(config.model==LensModel::Fisheye);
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
            QPixmap thumbnail(QString::fromStdString(image.record.pathUtf8));
            if (!thumbnail.isNull()) item->setIcon(QIcon(thumbnail.scaled(88,88,Qt::KeepAspectRatio,Qt::SmoothTransformation)));
            item->setData(Qt::UserRole, QString::fromStdString(image.record.imageId));
            item->setData(Qt::UserRole + 1, name);
            item->setCheckState(image.record.selected ? Qt::Checked : Qt::Unchecked);
            item->setToolTip(image.record.pathUtf8.empty() ? name : QString::fromStdString(image.record.pathUtf8));
            if (image.record.imageId == snapshot_->previewImageId.value_or(currentImage_)) {
                images_->setCurrentItem(item, QItemSelectionModel::NoUpdate);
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
        undistortButton_->setChecked(false); fisheyeScale_->setEnabled(false);
        corrected_->clearImage(); corrected_->hide();
        currentImage_ = selected;
        detection_.reset();
        viewer_->clearImage();
        previewSize_->clear();
    }

    if (!item || !snapshot_) {
        previewName_->setText(tr("Image"));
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

void MainWindow::importImages()
{
    if (!snapshot_ || snapshot_->busy) return;
    const auto paths = QFileDialog::getOpenFileNames(this, "Add Images", {},
        "Images (*.jpg *.jpeg *.png *.bmp *.tif *.tiff)");
    if (paths.isEmpty()) return;
    importImagePaths(paths);
}

void MainWindow::importFromCamera()
{
    if (!snapshot_ || snapshot_->busy || simulated_) return;
    CameraDialog dialog(this);
    if(dialog.exec()==QDialog::Accepted)importImagePaths(dialog.capturedPaths());
}

void MainWindow::importImagePaths(const QStringList& paths)
{
    if(paths.empty() || !snapshot_ || snapshot_->busy)return;
    QDialog dialog(this);
    dialog.setObjectName("imagePatternProperties");
    dialog.setWindowTitle("Image and Pattern Properties");
    dialog.resize(690, 470);
    auto* layout = new QVBoxLayout(&dialog); layout->setContentsMargins(14,14,14,22); layout->setSpacing(18);
    auto* selection = new QGroupBox("Pattern Selection");
    auto* patternLayout = new QHBoxLayout(selection);
    patternLayout->addWidget(label("Choose Pattern:"));
    auto* pattern = new QComboBox; pattern->setObjectName("choosePattern"); pattern->addItems({"Checkerboard","Asymmetric Circle Grid","Symmetric Circle Grid"}); pattern->setCurrentIndex(int(snapshot_->config.pattern)); pattern->setMinimumWidth(210);
    patternLayout->addWidget(pattern); patternLayout->addStretch(); layout->addWidget(selection);
    auto* custom = new QToolButton; custom->setText("Custom Pattern"); custom->setCheckable(true);
    custom->setToolButtonStyle(Qt::ToolButtonTextBesideIcon); custom->setArrowType(Qt::RightArrow);
    layout->addWidget(custom);
    auto* dimensions = new QWidget; auto* dims = new QHBoxLayout(dimensions);
    auto* columns = new QSpinBox; auto* rows = new QSpinBox;
    for (auto* spin : {columns, rows}) spin->setRange(3,1000);
    columns->setValue(cols_->value()); rows->setValue(rows_->value());
    dims->addWidget(label("Pattern dimensions (columns / rows):")); dims->addWidget(columns); dims->addWidget(rows);
    layout->addWidget(dimensions); dimensions->hide();
    dimensions->show();
    auto* customHelp = new QWidget; auto* help = new QVBoxLayout(customHelp);
    auto* explanation = label(tr("导入自定义标定板检测器后，可在 Choose Pattern 中选择对应类型。当前版本支持棋盘格、非对称圆点阵列和对称圆点阵列，尚未提供外部检测器加载接口。"));
    explanation->setWordWrap(true); help->addWidget(explanation);
    auto* importDetector = new QPushButton(tr("导入标定板检测器（暂未支持）")); importDetector->setEnabled(false); help->addWidget(importDetector);
    auto* info = new QPushButton(tr("ⓘ 如何创建自定义检测器")); help->addWidget(info);
    connect(info, &QPushButton::clicked, &dialog, [&dialog] {
        QMessageBox::information(&dialog, tr("自定义检测器"), tr("检测器需要输出有序的二维角点，并与标定板三维点一一对应。当前版本尚未开放插件接口，请先选择内置标定板类型。"));
    });
    layout->insertWidget(2,customHelp); customHelp->hide();
    connect(custom, &QToolButton::toggled, &dialog, [custom,customHelp](bool expanded) {
        custom->setArrowType(expanded ? Qt::DownArrow : Qt::RightArrow); customHelp->setVisible(expanded);
    });
    auto* properties = new QGroupBox("Properties"); auto* grid = new QGridLayout(properties);
    auto* size = new QDoubleSpinBox; size->setObjectName("patternSquareSize");
    size->setRange(0.0001,1000000); size->setDecimals(4); size->setValue(snapshot_->config.squareSize);
    size->setButtonSymbols(QAbstractSpinBox::NoButtons);
    auto* units = new QComboBox; units->addItems({"millimeters", "centimeters", "meters"});
    units->setCurrentIndex(static_cast<int>(snapshot_->config.unit));
    auto* spacingLabel=label("Size of checkerboard square:"); grid->addWidget(spacingLabel,0,0); grid->addWidget(size,0,1); grid->addWidget(units,0,2);
    grid->addWidget(label("Image distortion:"),1,0);
    auto* radios = new QWidget; auto* radioLayout = new QHBoxLayout(radios);
    auto* low = new QRadioButton("Low"); auto* high = new QRadioButton("High"); low->setChecked(!snapshot_->config.highDistortion); high->setChecked(snapshot_->config.highDistortion);
    radioLayout->addWidget(low); radioLayout->addWidget(high); grid->addWidget(radios,1,1,1,2);
    low->setToolTip(tr("常规角点检测，失败后使用 SB 检测"));
    high->setToolTip(tr("优先使用高精度 SB 检测，必要时增强局部对比度后重试；圆点阵列使用聚类搜索。"));
    radios->setToolTip(tr("High 使用更充分的搜索，速度较慢；镜头投影模型仍由 Camera Model 决定。"));
    auto* diagram = new QLabel;
    auto drawPattern=[pattern,diagram,spacingLabel] {
        const int selected=pattern->currentIndex();
        spacingLabel->setText(selected==0 ? "Size of checkerboard square:" : "Circle grid spacing:");
        QPixmap board(152,160);board.fill(QColor("#f5f5f5"));QPainter painter(&board);
        if(selected==0) {
            for(int y=0;y<6;++y) for(int x=0;x<5;++x) painter.fillRect(42+x*20,16+y*20,20,20,(x+y)%2?Qt::white:Qt::black);
        } else {
            painter.setPen(Qt::NoPen);painter.setBrush(Qt::black);
            for(int y=0;y<6;++y)for(int x=0;x<5;++x) painter.drawEllipse(QPointF(30+x*22+(selected==1?(y%2)*11:0),20+y*22),5,5);
        }
        diagram->setPixmap(board);
    };
    connect(pattern,&QComboBox::currentIndexChanged,&dialog,[drawPattern](int){drawPattern();});drawPattern();
    grid->addWidget(diagram,0,3,3,1);
    grid->setRowStretch(2,1); layout->addWidget(properties,1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(QString::fromUtf8("\xE7\xA1\xAE\xE5\xAE\x9A"));
    buttons->button(QDialogButtonBox::Cancel)->setText(QString::fromUtf8("\xE5\x8F\x96\xE6\xB6\x88"));
    connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject); layout->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted) return;
    auto config = snapshot_->config;
    config.highDistortion = high->isChecked();
    config.pattern = static_cast<PatternType>(pattern->currentIndex());
    config.innerCols = columns->value(); config.innerRows = rows->value();
    config.squareSize = size->value(); config.unit = static_cast<LengthUnit>(units->currentIndex());
    controller_.requestSetConfig(config);
    std::vector<ImageId> before;
    const auto beforeState = controller_.snapshot();
    QStringList knownPaths;
    for (const auto& row : beforeState->images) {
        before.push_back(row.record.imageId);
        knownPaths << QFileInfo(QString::fromStdString(row.record.pathUtf8)).canonicalFilePath();
    }
    importDuplicates_ = 0; importIssues_.clear();
    for (const auto& path : paths) {
        const auto canonical = QFileInfo(path).canonicalFilePath();
        if (!canonical.isEmpty() && knownPaths.contains(canonical,Qt::CaseSensitive)) ++importDuplicates_;
        else knownPaths << canonical;
    }
    const auto errorsConnection = connect(&controller_, &ControllerContract::operationFailed, this,
        [this](TaskContext, const OperationError& error) {
            importIssues_ << QString::fromStdString(error.message + "\n" + error.detail);
        });
    controller_.requestImport(paths);
    disconnect(errorsConnection);
    importedIds_.clear(); importTotal_ = paths.size();
    const auto importedState = controller_.snapshot();
    for (const auto& row : importedState->images)
        if (std::find(before.begin(),before.end(),row.record.imageId)==before.end()) importedIds_.push_back(row.record.imageId);
    if (importedIds_.empty()) {
        QString summary = tr("处理图片总数：%1\n新增图片：0\n重复图片（已跳过）：%2\n导入错误：%3")
            .arg(importTotal_).arg(importDuplicates_).arg(importIssues_.size());
        if (!importIssues_.empty()) summary += "\n\n" + importIssues_.join('\n');
        QMessageBox::information(this,tr("导入结果"),summary);
    } else { importDetectionPending_ = true; controller_.requestDetect(); }
}

void MainWindow::showOptions()
{
    if (!snapshot_ || snapshot_->busy) return;
    auto config=snapshot_->config;
    QMenu menu(this);menu.setObjectName("calibrationOptionsMenu");
    auto* content=new QWidget;auto* column=new QVBoxLayout(content);content->setMinimumWidth(480);
    column->addWidget(label("Radial Distortion:","heading"));
    auto* two=new QRadioButton("2 Coefficients");auto* three=new QRadioButton("3 Coefficients");
    two->setObjectName("radialTwo");three->setObjectName("radialThree");
    two->setChecked(config.solver.radialCoefficients==2);three->setChecked(config.solver.radialCoefficients==3);
    column->addWidget(two);column->addWidget(label("Use a fourth-degree radial distortion polynomial."));
    column->addWidget(three);column->addWidget(label("Use a sixth-degree polynomial for wider fields of view."));
    column->addWidget(label("Compute:","heading"));
    auto* skew=new QCheckBox("Skew");skew->setEnabled(false);skew->setToolTip("OpenCV's standard camera solver fixes skew to zero.");column->addWidget(skew);
    column->addWidget(label("Image axes are assumed perpendicular (fixed skew)."));
    auto* tangential=new QCheckBox("Tangential Distortion");tangential->setObjectName("tangentialDistortion");
    tangential->setChecked(config.solver.tangentialDistortion);column->addWidget(tangential);
    column->addWidget(label("Estimate lens/sensor misalignment distortion."));
    if(config.model==LensModel::Fisheye) {
        two->setEnabled(false);three->setEnabled(false);tangential->setEnabled(false);
        column->addWidget(label("Fisheye uses four radial coefficients and fixed skew."));
    }
    auto* optimize=new QPushButton("Optimization Options...");optimize->setObjectName("optimizationOptions");column->addWidget(optimize);
    connect(optimize,&QPushButton::clicked,&menu,[&] {
        QDialog dialog(&menu);dialog.setWindowTitle("Optimization Options");auto* form=new QVBoxLayout(&dialog);
        form->addWidget(label("Maximum iterations:"));auto* iterations=new QSpinBox;iterations->setRange(1,10000);iterations->setValue(config.solver.maxIterations);form->addWidget(iterations);
        form->addWidget(label("Convergence tolerance:"));auto* epsilon=new QDoubleSpinBox;epsilon->setDecimals(10);epsilon->setRange(0.0000000001,1);epsilon->setValue(config.solver.epsilon);form->addWidget(epsilon);
        form->addWidget(label("Initial camera parameters are estimated automatically."));
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);form->addWidget(buttons);
        connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        if(dialog.exec()==QDialog::Accepted) {config.solver.maxIterations=iterations->value();config.solver.epsilon=epsilon->value();}
    });
    auto* close=new QPushButton("Apply");column->addWidget(close);connect(close,&QPushButton::clicked,&menu,&QMenu::close);
    auto* action=new QWidgetAction(&menu);action->setDefaultWidget(content);menu.addAction(action);
    menu.exec(optionsButton_->mapToGlobal(QPoint(0,optionsButton_->height())));
    config.solver.radialCoefficients=two->isChecked()?2:3;config.solver.tangentialDistortion=tangential->isChecked();
    controller_.requestSetConfig(config);
}

void MainWindow::exportWorkspace()
{
    if(!result_ || !snapshot_ || !snapshot_->canExport) return;
    QDialog dialog(this);dialog.setWindowTitle("Export Parameters to Workspace");dialog.resize(570,440);
    auto* layout=new QVBoxLayout(&dialog);
    auto* explanation=label("Application workspace: current calibration parameters.\nUse Generate MATLAB script to load these parameters into MATLAB.");
    explanation->setWordWrap(true);layout->addWidget(explanation);
    auto* table=new QTableWidget(5,2);table->setHorizontalHeaderLabels({"Parameter","Value"});table->horizontalHeader()->setStretchLastSection(true);
    const auto& sol=result_->solution;QString matrix;
    for(int r=0;r<3;++r){for(int c=0;c<3;++c)matrix+=QString::number(sol.K(r,c),'g',10)+" ";matrix+="\n";}
    QString coefficients;for(double d:sol.D)coefficients+=QString::number(d,'g',10)+" ";
    QStringList names={"Model","Intrinsic matrix K","Distortion D (OpenCV order)","Overall RMS (px)","Number of views"};
    QStringList values={sol.config.model==LensModel::Pinhole?"Standard":"Fisheye",matrix,coefficients,QString::number(result_->errors.overallRmsPx,'g',10),QString::number(sol.views.size())};
    for(int r=0;r<5;++r){table->setItem(r,0,new QTableWidgetItem(names[r]));table->setItem(r,1,new QTableWidgetItem(values[r]));}
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);table->resizeRowsToContents();layout->addWidget(table);
    auto* save=new QPushButton("Save parameters as YAML...");layout->addWidget(save);
    connect(save,&QPushButton::clicked,&dialog,[this]{auto path=QFileDialog::getSaveFileName(this,"Save Parameters","calibration.yml","YAML (*.yml *.yaml)");if(!path.isEmpty())controller_.requestExport(path,ExportKind::ParametersYaml);});
    auto* script=new QPushButton("Generate MATLAB script...");layout->addWidget(script);connect(script,&QPushButton::clicked,this,&MainWindow::exportMatlabScript);
    dialog.exec();
}

void MainWindow::exportMatlabScript()
{
    if(!result_ || !snapshot_ || !snapshot_->canExport)return;
    auto path=QFileDialog::getSaveFileName(this,"Generate MATLAB script","camera_parameters.m","MATLAB (*.m)");if(path.isEmpty())return;
    if(!path.endsWith(".m",Qt::CaseInsensitive))path+=".m";
    QSaveFile file(path);if(!file.open(QIODevice::WriteOnly|QIODevice::Text)){showMessage(file.errorString(),true);return;}
    QTextStream out(&file);out.setRealNumberPrecision(17);const auto& s=result_->solution;
    out<<"% Calibration result exported as a MATLAB struct.\n% OpenCV convention: X_camera = R * X_board + t; t in mm.\n% This script restores parameters, it does not recalibrate images.\n";
    out<<"cameraParams = struct();\ncameraParams.Model = '"<<(s.config.model==LensModel::Pinhole?"pinhole":"fisheye")<<"';\n";
    out<<"cameraParams.K = [";for(int r=0;r<3;++r){for(int c=0;c<3;++c)out<<s.K(r,c)<<" ";if(r<2)out<<"; ";}out<<"];\n";
    out<<"% D: pinhole [k1 k2 p1 p2 k3], fisheye [k1 k2 k3 k4].\ncameraParams.D = [";for(double d:s.D)out<<d<<" ";out<<"];\n";
    out<<"cameraParams.ImageSize = ["<<s.imageSize.height<<" "<<s.imageSize.width<<"];\n";
    out<<"cameraParams.PatternType = "<<int(s.config.pattern)<<"; % 0 checkerboard, 1 asymmetric circles, 2 symmetric circles\n";
    out<<"cameraParams.OverallRmsPx = "<<result_->errors.overallRmsPx<<";\n";
    for(size_t i=0;i<s.views.size();++i){const auto& view=s.views[i];cv::Matx33d rotation;cv::Rodrigues(view.rvec,rotation);
        out<<"cameraParams.R(:,:,"<<i+1<<") = [";for(int r=0;r<3;++r){for(int c=0;c<3;++c)out<<rotation(r,c)<<" ";if(r<2)out<<"; ";}out<<"];\n";
        out<<"cameraParams.tMm(:,"<<i+1<<") = ["<<view.tvecMm[0]<<"; "<<view.tvecMm[1]<<"; "<<view.tvecMm[2]<<"];\n";
    }
    out.flush();if(!file.commit())showMessage(file.errorString(),true);else statusBar()->showMessage("MATLAB parameter script saved: "+path,10000);
}

void MainWindow::applyConfig() {
    if (!snapshot_) return;
    auto config = snapshot_->config;
    config.innerCols = cols_->value(); config.innerRows = rows_->value();
    config.squareSize = edge_->value(); config.unit = static_cast<LengthUnit>(unit_->currentData().toInt());
    controller_.requestSetConfig(config);
}

bool MainWindow::saveProject(bool saveAs) {
    auto state=controller_.snapshot();if(!state->canSave)return false;
    auto path=QString::fromUtf8(state->projectPathUtf8.c_str());
    if(saveAs || path.isEmpty())path=QFileDialog::getSaveFileName(this,tr("保存相机标定项目"),path.isEmpty()?QDir::current().filePath("project.camcalib.json"):path,tr("相机标定项目 (*.camcalib.json *.json)"));
    if(path.isEmpty())return false;
    controller_.requestSaveProject(path);return !controller_.snapshot()->dirty;
}
bool MainWindow::confirmDiscard() {
    if(!controller_.snapshot()->dirty)return true;
    auto answer=QMessageBox::question(this,tr("项目尚未保存"),tr("是否保存当前项目的修改？"),QMessageBox::Save|QMessageBox::Discard|QMessageBox::Cancel,QMessageBox::Save);
    return answer==QMessageBox::Discard || (answer==QMessageBox::Save && saveProject());
}
void MainWindow::closeEvent(QCloseEvent* event) {
    if(controller_.snapshot()->busy){statusBar()->showMessage(tr("请等待任务结束，或取消检测后再关闭窗口"));event->ignore();return;}
    if(confirmDiscard())event->accept();else event->ignore();
}

void MainWindow::showResult(ResultPtr result)
{
    result_ = std::move(result);
    if(resultPanel_) resultPanel_->setVisible(bool(result_));
    for(auto* plot : {errorPlot_,patternPlot_,cameraPlot_}) if(plot) {plot->result=result_;plot->selected=currentImage_;plot->update();}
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
    viewer_->setBoardColumns(snapshot_ ? snapshot_->config.innerCols : 9, snapshot_ && snapshot_->config.pattern==PatternType::AsymmetricCircles);
    viewer_->setPoints(observed, projected);
    for(auto* plot : {errorPlot_,patternPlot_,cameraPlot_}) if(plot) {plot->selected=currentImage_;plot->update();}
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
