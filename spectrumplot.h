#pragma once
#include "spectrumframe.h"
#include <QCheckBox>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QVBoxLayout>
#include <QTimer>

class SpectrumPlot final : public QWidget {
    QByteArray current, held;
    QCheckBox *hold;
    QLabel *status;
    QTimer stale;
    int cursorBin=-1;
    QRectF graph() const { return {65,88,double(width()-98),double(height()-142)}; }
    static double db(char value) { return -0.5*quint8(value); }
public:
    explicit SpectrumPlot(QWidget *parent=nullptr): QWidget(parent) {
        setMinimumSize(640,330);
        setMouseTracking(true);
        auto bar=new QHBoxLayout;
        status=new QLabel(tr("Waiting for FFT data"));
        status->setStyleSheet("color: #e1edf9");
        hold=new QCheckBox(tr("Max Hold"));
        hold->setStyleSheet("color: #ffc66a");
        hold->setChecked(true);
        auto reset=new QPushButton(tr("Reset Hold"));
        bar->addWidget(status,1);
        bar->addWidget(hold);
        bar->addWidget(reset);
        auto layout=new QVBoxLayout(this);
        layout->addLayout(bar);
        layout->addStretch();
        connect(hold,&QCheckBox::toggled,this,[this]{update();});
        connect(reset,&QPushButton::clicked,this,[this]{held.clear();update();});
        stale.setSingleShot(true);
        connect(&stale,&QTimer::timeout,this,[this]{status->setText(tr("No recent FFT data | last frame frozen"));});
    }
    void incomplete() {
        status->setText(current.isEmpty() ? tr("BLE packet loss | waiting for a complete FFT")
                                         : tr("BLE packet loss | showing last complete FFT"));
    }
    void clear() {
        stale.stop();
        current.clear(); held.clear(); cursorBin=-1;
        status->setText(tr("Waiting for FFT data"));
        update();
    }
    void acceptFrame(const QByteArray &data) {
        if (data.size()!=SpectrumFrame::bins) return;
        current=data;
        if (held.isEmpty()) held=current;
        int peak=1;
        for (int i=0;i<data.size();++i) {
            if (quint8(data[i])<quint8(held[i])) held[i]=data[i];
            if (i && quint8(data[i])<quint8(data[peak])) peak=i;
        }
        status->setText(quint8(data[peak])==240 ? tr("Below display floor") :
            tr("Peak   %1 Hz    %2 dBFS").arg(SpectrumFrame::hz(peak),0,'f',1).arg(db(data[peak]),0,'f',1));
        stale.start(5000);
        update();
    }
protected:
    void mouseMoveEvent(QMouseEvent *e) override {
        auto a=graph();
        cursorBin=a.contains(e->position()) ? qBound(0,qRound((e->position().x()-a.left())*16000/a.width()/SpectrumFrame::step),SpectrumFrame::bins-1) : -1;
        update();
    }
    void leaveEvent(QEvent *) override {cursorBin=-1;update();}
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.fillRect(rect(),QColor("#101f33"));
        const auto a=graph();
        const QColor grid("#29445d"),text("#b9cde1"),cyan("#42d9ff"),gold("#ffc66a");
        auto x=[&](double hz){return a.left()+hz*a.width()/16000;};
        auto y=[&](double level){return a.top()-level*a.height()/120;};
        p.setPen(cyan);
        p.drawText(18,61,tr("Microphone   /   4096 FFT   /   Hann   /   10.17 Hz per bin"));
        p.setPen(text);
        p.drawText(9,81,"dBFS");
        for(int i=0;i<=6;++i) {
            double v=y(-20*i);
            p.setPen(grid); p.drawLine(QPointF(a.left(),v),QPointF(a.right(),v));
            p.setPen(text); p.drawText(QRectF(0,v-10,55,20),Qt::AlignRight|Qt::AlignVCenter,QString::number(-20*i));
        }
        for(int i=0;i<=8;++i) {
            double h=x(i*2000);
            p.setPen(grid); p.drawLine(QPointF(h,a.top()),QPointF(h,a.bottom()));
            p.setPen(text); p.drawText(QRectF(h-30,a.bottom()+4,60,20),Qt::AlignCenter,QString::number(i*2000));
        }
        p.drawText(QRectF(0,a.bottom()+25,width(),24),Qt::AlignCenter,tr("Frequency (Hz)"));
        if(current.isEmpty()) return;
        auto draw=[&](const QByteArray &values,const QColor &color){
            QPolygonF line;
            for(int i=0;i<values.size();++i) line.append(QPointF(x(SpectrumFrame::hz(i)),y(db(values[i]))));
            p.setPen(QPen(color,1)); p.drawPolyline(line);
        };
        p.setRenderHint(QPainter::Antialiasing);
        if(hold->isChecked()) draw(held,gold);
        draw(current,cyan);
        if(cursorBin>=0) {
            double h=x(SpectrumFrame::hz(cursorBin));
            p.setPen(QPen(text,1,Qt::DashLine));
            p.drawLine(QPointF(h,a.top()),QPointF(h,a.bottom()));
            QString label=QString("%1 Hz   %2 dBFS").arg(SpectrumFrame::hz(cursorBin),0,'f',1).arg(db(current[cursorBin]));
            if(hold->isChecked() && !held.isEmpty()) label+=tr("   Hold %1").arg(db(held[cursorBin]));
            p.drawText(QRectF(5,62,width()-25,22),Qt::AlignRight|Qt::AlignVCenter,label);
        }
    }
};
