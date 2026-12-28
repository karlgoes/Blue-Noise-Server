#include "levelplot.h"
#include <QPainter>
#include <QPainterPath>
#include <cmath>
#include <algorithm>

void LevelPlot::bind(Measurements &data, Channel channel)
{
    if (source) disconnect(source, nullptr, this, nullptr);
    source = &data;
    first = channel == Channel::Microphone ? 9 : channel == Channel::Acceleration ? 1 : 4;
    connect(&data, &Measurements::updated, this, [this] { update(); });
    update();
}

void LevelPlot::paintEvent(QPaintEvent *)
{
    if (!source) return;
    const auto &model = *source;
    QPainter p(this);
    p.fillRect(rect(), QColor("#101f33"));
    const bool audio = first == 9;
    const int channels = audio ? 2 : 3;
    const QColor colors[] = {audio ? "#42d9ff" : "#ff8885",
                             audio ? "#ffc66a" : "#60e0b6", "#82afff"};
    const int ids[] = {first, audio ? 11 : first+1, first+2};
    const QString title = audio ? "Microphone" : first == 1 ? "Acceleration (g)" : "Gyroscope (°/s)";
    const auto &rows = model.history();
    const quint32 now = rows.empty() ? 0 : rows.back().time;
    auto begin = rows.end();
    double peak = first == 1 ? 1 : 4;
    while (begin != rows.begin()) {
        auto it = std::prev(begin);
        if (quint32(now - it->time) > 10000) break;
        begin = it;
        if (!audio) for (int id : ids) peak = std::max(peak, std::abs(it->values[id]));
    }
    const double bound = audio ? 60 : std::exp2(std::ceil(std::log2(peak * 1.05)));
    const QRectF box(48, 40, width()-92, height()-66);
    auto font = p.font();
    font.setPixelSize(13);
    font.setBold(true);
    p.setFont(font);
    p.setPen(Qt::white);
    p.drawText(14, 23, title);
    const int step = (width()-135)/channels;
    for (int k=0; k<channels; ++k) {
        p.setPen(colors[k]);
        const QString label = audio ? model.fields[ids[k]] : QString("XYZ").mid(k,1);
        const QString value = rows.empty() ? "--" : QString::fromLatin1(rows.back().cells[ids[k]]);
        p.drawText(QRect(120+k*step,0,step,33), Qt::AlignRight|Qt::AlignVCenter, label+"  "+value);
    }
    font.setBold(false);
    font.setPixelSize(11);
    p.setFont(font);
    const QColor tick("#bbccdf"), grid("#2a405b");
    for (int i=0; i<=4; ++i) {
        double y = box.bottom()-box.height()*i/4;
        p.setPen(!audio && i==2 ? QColor("#567291") : grid);
        p.drawLine(QPointF(box.left(),y),QPointF(box.right(),y));
        p.setPen(audio ? colors[0] : tick);
        p.drawText(QRectF(2,y-9,39,18), Qt::AlignRight|Qt::AlignVCenter,
                   QString::number(audio ? i*30-120 : bound*(i-2)/2));
        if (audio) {
            p.setPen(colors[1]);
            p.drawText(QRectF(box.right()+6,y-9,36,18), Qt::AlignLeft|Qt::AlignVCenter,
                       QString::number(i*30));
        }
    }
    for (int sec=0; sec<=10; sec+=2) {
        const double x = box.right()-box.width()*sec/10;
        p.setPen(grid);
        p.drawLine(QPointF(x,box.top()),QPointF(x,box.bottom()));
        p.setPen(tick);
        p.drawText(QRectF(x-21,box.bottom()+4,42,18), Qt::AlignCenter, QString::number(-sec)+" s");
    }
    if (rows.empty()) {
        p.drawText(box,Qt::AlignCenter,tr("Waiting for sensor data"));
        return;
    }
    p.setRenderHint(QPainter::Antialiasing);
    p.setClipRect(box.adjusted(-3,-3,3,3));
    for (int k=0; k<channels; ++k) {
        QPainterPath path;
        const double low = audio ? (k ? 0 : -120) : -bound;
        bool started = false;
        for (auto it=begin; it!=rows.end(); ++it) {
            const double v = it->values[ids[k]];
            if (!std::isfinite(v)) continue;
            QPointF point(box.right()-box.width()*quint32(now-it->time)/10000,
                          box.bottom()-box.height()*(v-low)/(2*bound));
            // A straight segment on a linear time axis interpolates missing samples.
            if (started) path.lineTo(point);
            else path.moveTo(point);
            started = true;
        }
        p.setPen(QPen(colors[k],1.8,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
        p.drawPath(path);
        if (started && std::isfinite(rows.back().values[ids[k]]))
            p.drawEllipse(path.currentPosition(),2,2);
    }
}
