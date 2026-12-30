#pragma once
#include "measurements.h"
#include <QDialog>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <QQuaternion>
#include <QPainter>
#include <QtMath>
#include <algorithm>
#include <cmath>

// Body-to-world orientation, with gravity along world +Z at rest.
struct ImuPose {
    QQuaternion rotation;
    QVector3D bias;
    quint32 previous = 0;
    bool valid = false;

    bool sample(const Reading &r) {
        for (int i=1;i<=6;++i) if (!std::isfinite(r.values[i])) return false;
        const QVector3D a(r.values[1],r.values[2],r.values[3]);
        const QVector3D rate=QVector3D(r.values[4],r.values[5],r.values[6])-bias;
        const quint32 delta = r.time-previous; // handles millis() wrap
        const float gravity = a.length();
        if (!valid || delta>300) {
            if (gravity<0.5f || gravity>1.5f) return false;
            const float roll = qRadiansToDegrees(std::atan2(a.y(),a.z()));
            const float pitch = qRadiansToDegrees(std::atan2(-a.x(),std::hypot(a.y(),a.z())));
            rotation = QQuaternion::fromAxisAndAngle(0,1,0,pitch)
                     * QQuaternion::fromAxisAndAngle(1,0,0,roll);
        } else {
            const float dt=delta*0.001f;
            if (rate.length()>0.01f)
                rotation *= QQuaternion::fromAxisAndAngle(rate.normalized(),rate.length()*dt);
            // Correct gyro tilt drift only near 1 g. Gravity cannot correct yaw.
            const float trust=std::clamp(1.f-std::abs(gravity-1.f)/0.2f,0.f,1.f);
            if (trust>0) {
                auto tilt=QQuaternion::rotationTo(rotation.rotatedVector(a.normalized()),{0,0,1});
                rotation=QQuaternion::slerp(QQuaternion(),tilt,trust*(1.f-std::exp(-dt/0.4f)))*rotation;
            }
            rotation.normalize();
        }
        previous=r.time;
        valid=true;
        return true;
    }

    static QVector3D angles(const QQuaternion &q) {
        const auto x=q.rotatedVector({1,0,0});
        const auto y=q.rotatedVector({0,1,0});
        const auto z=q.rotatedVector({0,0,1});
        return {qRadiansToDegrees(std::atan2(y.z(),z.z())),
                qRadiansToDegrees(std::atan2(-x.z(),std::hypot(x.x(),x.y()))),
                qRadiansToDegrees(std::atan2(x.y(),x.x()))};
    }
};

class ImuPlate final : public QWidget {
public:
    QQuaternion pose;
    explicit ImuPlate(QWidget *parent) : QWidget(parent) {
        setMinimumSize(480,310);
    }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(),QColor("#101f33"));
        const QVector3D eye(3.5f,-6.3f,4.6f);
        const auto toward=eye.normalized();
        const auto right=QVector3D::crossProduct({0,0,1},toward).normalized();
        const auto up=QVector3D::crossProduct(toward,right);
        const double scale=std::min(width()/4.4,height()/3.65);
        auto project=[&](QVector3D v) {
            double k=scale*eye.length()/(eye.length()-QVector3D::dotProduct(v,toward));
            return QPointF(width()/2.+k*QVector3D::dotProduct(v,right),
                           height()*0.52-k*QVector3D::dotProduct(v,up));
        };
        for(int i=-8;i<=8;++i) {
            float t=i*0.35f;
            p.setPen(QPen(QColor(i?"#1b334b":"#33516b"),1));
            p.drawLine(project({-2.8f,t,-1.48f}),project({2.8f,t,-1.48f}));
            p.drawLine(project({t,-2.8f,-1.48f}),project({t,2.8f,-1.48f}));
        }
        auto at=[&](float x,float y,float z){return project(pose.rotatedVector({x,y,z}));};
        const auto localEye=pose.conjugated().rotatedVector(eye);
        const float w=1.22f,h=.82f,d=.065f;
        auto face=[&](QPolygonF poly,QColor color){
            p.setBrush(color);
            p.setPen(QPen(QColor("#74c9df"),1.1));
            p.drawPolygon(poly);
        };
        for(float sign : {-1.f,1.f}) {
            float x=sign*w,y=sign*h;
            if (sign*localEye.x()>w)
                face({at(x,-h,d),at(x,h,d),at(x,h,-d),at(x,-h,-d)},QColor("#165368"));
            if (sign*localEye.y()>h)
                face({at(-w,y,d),at(w,y,d),at(w,y,-d),at(-w,y,-d)},QColor("#246c80"));
        }
        if (std::abs(localEye.z())>d) {
            const float z=localEye.z()>0?d:-d;
            face({at(-w,-h,z),at(w,-h,z),at(w,h,z),at(-w,h,z)},
                 QColor(z>0?"#107c93":"#494b78"));
            p.setPen(QPen(QColor(255,255,255,55),1));
            for(int i=-5;i<=5;i++) p.drawLine(at(.2f*i,-h,z),at(.2f*i,h,z));
            for(int i=-3;i<=3;i++) p.drawLine(at(-w,.2f*i,z),at(w,.2f*i,z));
            p.setPen(Qt::NoPen);
            p.setBrush(QColor("#d3f6fb"));
            p.drawPolygon(QPolygonF{at(-.16f,.48f,z),at(0,.72f,z),at(.16f,.48f,z)});
            for(float sx:{-1.f,1.f}) for(float sy:{-1.f,1.f}) {
                p.setBrush(QColor("#09283b"));
                p.drawEllipse(at(sx*1.08f,sy*.68f,z),scale*.037,scale*.037);
            }
        }
        QFont f=font(); f.setBold(true); f.setPixelSize(14); p.setFont(f);
        const auto origin=at(0,0,0);
        auto axis=[&](QPointF end,QString label,QColor color) {
            p.setPen(QPen(color,2.5,Qt::SolidLine,Qt::RoundCap));
            p.drawLine(origin,end);
            p.setBrush(color);p.drawEllipse(end,3,3);
            p.drawText(QRectF(end.x()-12,end.y()-24,24,18),Qt::AlignCenter,label);
        };
        axis(at(1.55f,0,0),"X",QColor("#ff877e"));
        axis(at(0,1.28f,0),"Y",QColor("#7ff3ad"));
        axis(at(0,0,1.28f),"Z",QColor("#79caff"));
        p.setPen(Qt::NoPen);p.setBrush(Qt::white);p.drawEllipse(origin,4,4);
    }
};

class ImuDialog final : public QDialog {
    ImuPose estimate;
    ImuPlate *plate;
    QLabel *status, *angles, *values;
    QPushButton *zero, *calibrate;
    QVector3D sum, firstGravity;
    int remaining=0;
    QTimer timeout;
    bool fft=false;
    void pause(const QString &message) {
        timeout.stop();
        estimate.valid=false;
        status->setText(message);
        remaining=0;
        calibrate->setEnabled(false);
        zero->setEnabled(false);
        values->clear();
        angles->setText(tr("Roll  —          Pitch  —          Yaw  —"));
        plate->pose=QQuaternion();
        plate->update();
    }
    void renderPose() {
        plate->pose=estimate.rotation;
        plate->update();
        auto a=ImuPose::angles(estimate.rotation);
        angles->setText(tr("Roll  %1°          Pitch  %2°          Yaw  %3°")
                        .arg(a.x(),0,'f',1).arg(a.y(),0,'f',1).arg(a.z(),0,'f',1));
    }
public:
    explicit ImuDialog(QWidget *parent) : QDialog(parent,Qt::Window) {
        setObjectName("imuDialog");
        setWindowTitle(tr("BlueNoiseDetector | IMU Status"));
        setWindowModality(Qt::NonModal);
        resize(720,570);
        auto page=new QVBoxLayout(this);
        auto bar=new QHBoxLayout;
        status=new QLabel;
        zero=new QPushButton(tr("Zero Yaw"));
        zero->setObjectName("zeroYaw");zero->setAutoDefault(false);
        calibrate=new QPushButton(tr("Calibrate gyro"));
        calibrate->setObjectName("calibrateGyro");calibrate->setAutoDefault(false);
        calibrate->setToolTip(tr("Keep the sensor still for 40 samples (about 2 seconds)."));
        connect(calibrate,&QPushButton::clicked,this,[this]{
            remaining=40;
            sum={};
            calibrate->setEnabled(false);
            status->setText(tr("Calibrating • Keep the sensor still"));
        });
        bar->addWidget(status,1);bar->addWidget(calibrate);bar->addWidget(zero);
        page->addLayout(bar);
        plate=new ImuPlate(this);
        page->addWidget(plate,1);
        angles=new QLabel;
        angles->setAlignment(Qt::AlignCenter);
        angles->setStyleSheet("font-size: 17px; font-weight: 600; padding: 6px;");
        page->addWidget(angles);
        values=new QLabel;
        values->setAlignment(Qt::AlignCenter);
        values->setMinimumHeight(46);
        page->addWidget(values);
        auto note=new QLabel(tr("Yaw is relative and may drift. Use Zero Yaw to set the current heading."));
        note->setWordWrap(true);
        page->addWidget(note);
        connect(zero,&QPushButton::clicked,this,[this]{
            auto yaw=ImuPose::angles(estimate.rotation).z();
            estimate.rotation=QQuaternion::fromAxisAndAngle(0,0,1,-yaw)*estimate.rotation;
            renderPose();
        });
        timeout.setSingleShot(true);
        connect(&timeout,&QTimer::timeout,this,[this]{pause(tr("No recent IMU data"));});
        setFrequency(false);
    }
    void setFrequency(bool enabled) {
        fft=enabled;
        pause(fft ? tr("IMU paused • Select Time series to resume") : tr("Waiting for IMU data"));
    }
    void receive(const Reading &r) {
        if (fft) return;
        if (!estimate.sample(r)) { pause(tr("IMU data unavailable")); return; }
        timeout.start(1000);
        QString message=tr("Live  •  Accelerometer + gyroscope");
        if (remaining) {
            const QVector3D gravity(r.values[1],r.values[2],r.values[3]);
            const QVector3D gyro(r.values[4],r.values[5],r.values[6]);
            if (remaining==40) firstGravity=gravity;
            if (gyro.length()>5 || std::abs(gravity.length()-1)>0.12 ||
                (gravity-firstGravity).length()>0.06) {
                remaining=0;
                calibrate->setText(tr("Retry calibration"));
            } else {
                sum+=gyro;
                if (--remaining==0) {
                    estimate.bias=sum/40.f;
                    calibrate->setText(tr("Recalibrate"));
                    zero->click();
                } else message=tr("Keep still • %1 / 40").arg(40-remaining);
            }
        }
        calibrate->setEnabled(!remaining);
        status->setText(message);
        zero->setEnabled(true);
        renderPose();
        QString text=tr("Acceleration (g)     X %1     Y %2     Z %3\nGyroscope (°/s)     X %4     Y %5     Z %6");
        for(int i=1;i<=6;++i) text=text.arg(r.values[i],0,'f',i<=3?3:2);
        values->setText(text);
    }
};
