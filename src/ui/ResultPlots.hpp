// Implement interactive reprojection-error and board-pose plots for calibration results.

#pragma once
#include "CalibrationContracts.hpp"
#include <QWidget>
#include <QPainter>
#include <QMouseEvent>
#include <opencv2/calib3d.hpp>
#include <functional>
#include <algorithm>
#include <cmath>

namespace camcalib::ui {
// All plots use measured points and estimated poses; no example values.
class ResultPlot : public QWidget {
public:
    enum Kind { Errors, PatternCentric, CameraCentric };
    explicit ResultPlot(Kind kind, QWidget* parent=nullptr) : QWidget(parent), kind_(kind) { setMinimumSize(260,210); }
    ResultPtr result;
    ImageId selected;
    std::function<void(const ImageId&)> onSelect;
    double meanError(const ViewProjection& view) const {
        double sum=0; for(size_t i=0;i<view.observed.size();++i) sum+=cv::norm(view.observed[i]-view.projected[i]);
        return view.observed.empty()?0:sum/view.observed.size();
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this); p.setRenderHint(QPainter::Antialiasing); p.fillRect(rect(),QColor("#fafafa"));
        if(!result || result->solution.views.empty()) return;
        const auto& solution=result->solution;
        if(kind_==Errors) {
            const QRectF plot(48,28,width()-65,height()-83); p.setPen(Qt::black); p.drawRect(plot);
            double maximum=.01,average=0; size_t points=0;
            for(const auto& view:solution.views) {maximum=std::max(maximum,meanError(view)*1.25); average+=meanError(view)*view.observed.size(); points+=view.observed.size();}
            average/=std::max(size_t(1),points);
            for(int tick=0;tick<=4;++tick) {double value=maximum*tick/4; double y=plot.bottom()-plot.height()*tick/4;
                p.setPen(QColor("#dddddd")); p.drawLine(QPointF(plot.left(),y),QPointF(plot.right(),y));
                p.setPen(Qt::black); p.drawText(QRectF(0,y-9,44,18),Qt::AlignRight,QString::number(value,'f',2));}
            double cell=plot.width()/solution.views.size();
            for(size_t i=0;i<solution.views.size();++i) {
                const auto& v=solution.views[i]; double bar=plot.height()*meanError(v)/maximum;
                p.setBrush(v.imageId==selected?QColor("#00b8ef"):QColor("#1616ee")); p.setPen(QColor("#333333"));
                p.drawRect(QRectF(plot.left()+(i+.15)*cell,plot.bottom()-bar,cell*.7,bar));
                p.drawText(QRectF(plot.left()+i*cell,plot.bottom()+3,cell,18),Qt::AlignCenter,QString::number(i+1));
            }
            p.setPen(QPen(QColor("#dfa72b"),1.4,Qt::DashLine)); double y=plot.bottom()-plot.height()*average/maximum;
            p.drawLine(QPointF(plot.left(),y),QPointF(plot.right(),y));
            if(threshold_>=0) { p.setPen(QPen(Qt::red,2)); double y=plot.bottom()-threshold_*plot.height(); p.drawLine(QPointF(plot.left(),y),QPointF(plot.right(),y)); }
            p.setPen(Qt::black); p.drawText(QRectF(0,height()-42,width(),20),Qt::AlignCenter,"Images");
            p.drawText(QRectF(0,height()-23,width(),20),Qt::AlignCenter,QString("Overall Mean Error: %1 pixels").arg(average,0,'f',3));
            p.save(); p.translate(13,height()/2); p.rotate(-90); p.drawText(QRectF(-90,-10,180,20),Qt::AlignCenter,"Mean Error in Pixels"); p.restore();
            p.drawText(QRectF(48,3,width()-65,20),Qt::AlignCenter,"Click bar / drag to select outliers");
            return;
        }
        struct Shape { std::vector<cv::Vec3d> points; QColor color; QString text; ImageId id; };
        std::vector<Shape> shapes;
        double unit=solution.config.unit==LengthUnit::Meter?1000:solution.config.unit==LengthUnit::Centimeter?10:1;
        double edge=solution.config.squareSize*unit;
        double w=(solution.config.innerCols-1)*edge*(solution.config.pattern==PatternType::AsymmetricCircles?2:1), h=(solution.config.innerRows-1)*edge;
        auto camera=[&](cv::Matx33d rotation,cv::Vec3d translation,QColor color,QString text,ImageId id) {
            double k=std::max(w,h)*.12;
            std::vector<cv::Vec3d> local={{0,0,0},{-k,-k,k*1.7},{k,-k,k*1.7},{k,k,k*1.7},{-k,k,k*1.7},{-k,-k,k*1.7},{0,0,0},{k,-k,k*1.7},{0,0,0},{k,k,k*1.7},{0,0,0},{-k,k,k*1.7}};
            for(auto& point:local) point=rotation*point+translation;
            shapes.push_back({local,color,text,id});
        };
        auto board=[&](cv::Matx33d rotation,cv::Vec3d translation,QColor color,QString text,ImageId id) {
            std::vector<cv::Vec3d> pts={{0,0,0},{w,0,0},{w,h,0},{0,h,0},{0,0,0}};
            for(auto& pt:pts) pt=rotation*pt+translation; shapes.push_back({pts,color,text,id});
        };
        if(kind_==PatternCentric) board(cv::Matx33d::eye(),{},Qt::darkGray,"Pattern",{});
        else camera(cv::Matx33d::eye(),{},Qt::darkBlue,"Camera",{});
        for(size_t i=0;i<solution.views.size();++i) {
            const auto& view=solution.views[i]; cv::Matx33d rotation; cv::Rodrigues(view.rvec,rotation);
            QColor color=view.imageId==selected?QColor("#e66a16"):QColor("#078ed0");
            if(kind_==PatternCentric) camera(rotation.t(),-(rotation.t()*view.tvecMm),color,QString::number(i+1),view.imageId);
            else board(rotation,view.tvecMm,color,QString::number(i+1),view.imageId);
        }
        // Use a true orthographic camera with an equal millimetre scale on all axes.
        // Camera-centric: Y points down, so the vertical display axis is -Y.
        auto display=[&](cv::Vec3d v){return kind_==CameraCentric ? cv::Vec3d(v[0],v[2],-v[1]) : v;};
        auto project=[&](cv::Vec3d v) {
            double x=std::cos(yaw_)*v[0]-std::sin(yaw_)*v[1];
            double depth=std::sin(yaw_)*v[0]+std::cos(yaw_)*v[1];
            return QPointF(x,std::sin(pitch_)*depth-std::cos(pitch_)*v[2]);
        };
        cv::Vec3d low(0,0,0),high(0,0,0),step;
        for(const auto& shape:shapes)for(auto point:shape.points){auto v=display(point);for(int a=0;a<3;++a){low[a]=std::min(low[a],v[a]);high[a]=std::max(high[a],v[a]);}}
        for(int a=0;a<3;++a){
            double span=std::max(edge*2,high[a]-low[a]);double raw=span/4;
            double power=std::pow(10.,std::floor(std::log10(raw)));double fraction=raw/power;
            step[a]=(fraction<=1?1:fraction<=2?2:fraction<=5?5:10)*power;
            low[a]=std::floor((low[a]-.05*span)/step[a])*step[a];high[a]=std::ceil((high[a]+.05*span)/step[a])*step[a];
        }
        std::vector<cv::Vec3d> corners;for(int mask=0;mask<8;++mask)corners.push_back({mask&1?high[0]:low[0],mask&2?high[1]:low[1],mask&4?high[2]:low[2]});
        QRectF bounds;bool first=true;for(auto v:corners){auto q=project(v);if(first){bounds=QRectF(q,QSizeF(.001,.001));first=false;}else bounds=bounds.united(QRectF(q,QSizeF(.001,.001)));}
        double scale=std::min((width()-90.)/std::max(1.,bounds.width()),(height()-80.)/std::max(1.,bounds.height()));scale=std::max(.00001,scale);
        auto screenDisplay=[&](cv::Vec3d v){return (project(v)-bounds.center())*scale+QPointF(width()/2.,height()/2.-4);};
        auto screen=[&](cv::Vec3d v){return screenDisplay(display(v));};
        // Light rear walls and floor supply depth cues without hiding the estimated poses.
        auto face=[&](std::initializer_list<int> ids){QPolygonF poly;for(int i:ids)poly<<screenDisplay(corners[i]);p.setBrush(QColor(244,247,250));p.setPen(QColor("#c4ccd4"));p.drawPolygon(poly);};
        face({0,1,3,2});face({0,2,6,4});face({2,3,7,6});
        p.setPen(QPen(QColor("#d7dde3"),.8));
        for(int a=0;a<3;++a)for(double t=low[a];t<=high[a]+step[a]*.1;t+=step[a]){
            cv::Vec3d v=low;v[a]=t;
            for(int b=0;b<3;++b)if(b!=a){auto end=v;end[b]=high[b];p.drawLine(screenDisplay(v),screenDisplay(end));}
        }
        p.setBrush(Qt::NoBrush);p.setPen(QPen(QColor("#aeb9c3"),.8));
        for(int i=0;i<8;++i)for(int axis=0;axis<3;++axis)if(!(i&(1<<axis)))p.drawLine(screenDisplay(corners[i]),screenDisplay(corners[i|(1<<axis)]));
        const char* labels=kind_==CameraCentric?"XZY":"XYZ";
        const QColor colors[]={QColor("#a33d29"),QColor("#287844"),QColor("#3059a0")};
        for(int axis=0;axis<3;++axis){
            auto end=low;end[axis]=high[axis];QPointF start2=screenDisplay(low),end2=screenDisplay(end);
            p.setPen(QPen(colors[axis],1.6));p.drawLine(start2,end2);
            QPointF normal=axis==2?QPointF(-1,0):axis==0?QPointF(.9,1):QPointF(-.9,1);
            const int tickCount=int(std::round((high[axis]-low[axis])/step[axis]));
            const int maxLabels=std::max(1,int(QLineF(start2,end2).length()/42));
            const int labelStride=std::max(1,int(std::ceil(double(tickCount)/maxLabels)));
            int tickIndex=0;
            for(double t=low[axis];t<=high[axis]+step[axis]*.1;t+=step[axis]){
                auto v=low;v[axis]=t;auto at=screenDisplay(v);p.drawLine(at,at+normal*4);
                if(tickIndex++%labelStride!=0)continue;
                double value=kind_==CameraCentric&&axis==2?-t:t;
                QString text=QString::number(std::abs(value)<1e-8?0:value,'g',4);
                QRectF box(at+normal*(axis==2?27:13)-QPointF(24,8),QSizeF(48,16));p.setPen(QColor("#37414b"));p.drawText(box,Qt::AlignCenter,text);p.setPen(colors[axis]);
            }
            auto mid=(start2+end2)*.5+normal*(axis==2?51:36);
            p.setPen(colors[axis]);p.drawText(QRectF(mid-QPointF(38,10),QSizeF(76,20)),Qt::AlignCenter,QString("%1 (mm)").arg(labels[axis]));
        }
        // Depth sorting gives translucent boards consistent front/back overlap.
        auto depth=[&](const Shape& shape){double sum=0;for(auto point:shape.points){auto v=display(point);sum+=std::cos(pitch_)*(std::sin(yaw_)*v[0]+std::cos(yaw_)*v[1])+std::sin(pitch_)*v[2];}return sum/shape.points.size();};
        std::stable_sort(shapes.begin(),shapes.end(),[&](const Shape& a,const Shape& b){return depth(a)>depth(b);});
        hitPoints_.clear();
        for(const auto& shape:shapes){
            QPolygonF polygon;for(auto pt:shape.points)polygon<<screen(pt);
            p.setPen(QPen(shape.color,shape.id==selected?2.7:1.3));QColor fill=shape.color;fill.setAlpha(shape.id==selected?90:45);
            if(shape.points.size()==5){p.setBrush(fill);p.drawPolygon(polygon);}else{p.setBrush(Qt::NoBrush);p.drawPolyline(polygon);}
            QPointF at=polygon.first()+QPointF(4,-10);QRectF tag(at,QSizeF(p.fontMetrics().horizontalAdvance(shape.text)+6,18));
            p.fillRect(tag,QColor(255,255,255,215));p.setPen(shape.color);p.drawText(tag,Qt::AlignCenter,shape.text);
            hitPoints_.push_back({polygon.boundingRect().center(),shape.id});
        }
        p.setPen(QColor("#44515e"));p.drawText(QRectF(0,4,width(),20),Qt::AlignCenter,kind_==PatternCentric?"Fixed pattern - camera poses":"Fixed camera - pattern poses");
        p.setPen(Qt::darkGray);p.drawText(QRectF(0,height()-22,width(),20),Qt::AlignCenter,"Drag to rotate / double-click to reset");
    }
    void mouseDoubleClickEvent(QMouseEvent*) override { if(kind_!=Errors){dragging_=false;yaw_=.65;pitch_=.45;update();} }
    void mousePressEvent(QMouseEvent* e) override {last_=start_=e->position();dragging_=true;}
    void mouseMoveEvent(QMouseEvent* e) override {
        if(!dragging_)return;
        if(kind_==Errors) threshold_=std::clamp((height()-55-e->position().y())/std::max(1.,height()-83.),0.,1.);
        else {yaw_+=(e->position().x()-last_.x())*.01;pitch_=std::clamp(pitch_+(e->position().y()-last_.y())*.01,-1.35,1.35);}
        last_=e->position();update();
    }
    void mouseReleaseEvent(QMouseEvent* e) override {
        dragging_=false;if(!result||!onSelect)return;
        if(kind_==Errors) {
            double cell=(width()-65.)/result->solution.views.size();int i=int((e->position().x()-48)/cell);
            if(i>=0&&i<int(result->solution.views.size())) onSelect(result->solution.views[i].imageId);
            // A dragged threshold highlights outliers without removing calibration inputs.
            if(std::abs(e->position().y()-start_.y())>5) {
                double maximum=.01;for(const auto& v:result->solution.views)maximum=std::max(maximum,meanError(v)*1.25);
                for(const auto& v:result->solution.views)if(meanError(v)>threshold_*maximum){onSelect(v.imageId);break;}
            }
        } else if(QLineF(start_,e->position()).length()<5) {
            for(auto entry:hitPoints_)if(!entry.second.empty()&&QLineF(entry.first,e->position()).length()<35){onSelect(entry.second);break;}
        }
    }
private:
    Kind kind_; bool dragging_=false; QPointF last_,start_; double yaw_=.65,pitch_=.45,threshold_=-1;
    std::vector<std::pair<QPointF,ImageId>> hitPoints_;
};
}
