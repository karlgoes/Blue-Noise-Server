#include "analysisdialog.h"
#include "spectrumplot.h"
#include "measurements.h"
#include "ui_analysisdialog.h"
#include <QtConcurrent/QtConcurrentRun>
#include <QFileDialog>
#include <QFutureWatcher>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QPainter>
#include <QPolygonF>
#include <QSignalBlocker>
#include <QCoreApplication>
#include <algorithm>
#include <cmath>

namespace {
QString clockText(qint64 ms, bool precise = false)
{
    const QChar zero('0');
    QString s = QString("%1:%2").arg(ms/60000,2,10,zero).arg(ms/1000%60,2,10,zero);
    if (precise) s += QString(".%1").arg(ms%1000,3,10,zero);
    return s;
}

struct Recording {
    QList<CsvPoint> points;
    int rejected = 0;
    QString error;
};

// Use a separate data set, independent of the 6000-row live display buffer.
Recording readRecording(const QString &path)
{
    Recording data;
    QFile input(path);
    if (!input.open(QIODevice::ReadOnly)) {
        data.error = input.errorString();
        return data;
    }
    const qint64 end = input.size();
    QByteArray header = input.readLine().trimmed();
    if (header.startsWith("\xef\xbb\xbf")) header.remove(0,3);
    auto columns = header.split(',');
    for (auto &column : columns) column = column.trimmed().replace("\"","");
    const QList<QByteArray> names = {"ms","mic_dBFS","mic_dBA","ax_g","ay_g","az_g","gx_dps","gy_dps","gz_dps"};
    QList<int> indices;
    for (const auto &name : names) {
        if (!columns.contains(name)) {
            data.error = "Missing CSV column: " + QString::fromLatin1(name);
            return data;
        }
        indices.append(columns.indexOf(name));
    }
    const auto stamp = columns.indexOf("received_at");
    quint32 previous = 0;
    qint64 elapsed = 0;
    while (input.pos() < end && !input.atEnd()) {
        auto line = input.readLine().trimmed();
        if (line.isEmpty()) continue;
        const auto fields = line.split(',');
        if (fields.size() != columns.size()) { ++data.rejected; continue; }
        bool valid = false;
        const quint32 time = fields[indices[0]].trimmed().toUInt(&valid);
        CsvPoint p{};
        for (int i=0; valid && i<8; ++i) {
            const auto cell = fields[indices[i+1]].trimmed();
            if (cell.isEmpty() || cell=="NA" || cell=="-inf") p.y[i] = qQNaN();
            else {
                p.y[i] = cell.toDouble(&valid);
                valid = valid && std::isfinite(p.y[i]);
            }
        }
        const quint32 dt = time - previous;
        if (!valid || (!data.points.isEmpty() && dt > 0x7fffffffU)) {
            ++data.rejected;
            continue;
        }
        if (!data.points.isEmpty()) elapsed += dt;
        previous = time;
        if (stamp >= 0) p.receivedAt = fields[stamp].trimmed();
        p.ms = elapsed;
        data.points.append(p);
    }
    if (input.error() != QFile::NoError) data.error = input.errorString();
    else if (data.points.isEmpty()) data.error = "No valid sensor rows in this file.";
    return data;
}
constexpr int resolution = 1000000;
}

AnalysisDialog::AnalysisDialog(QWidget *parent)
    : QDialog(parent, Qt::Window), ui(std::make_unique<Ui::AnalysisDialog>())
{
    ui->setupUi(this);
    spectrum=new SpectrumPlot(this);
    ui->page->addWidget(spectrum,1);
    spectrum->hide();
    setWindowModality(Qt::NonModal);
    auto plot = ui->timeline;
    connect(ui->openCsv,&QPushButton::clicked,this,&AnalysisDialog::chooseFile);
    connect(plot,&Timeline::moved,this,&AnalysisDialog::refresh);
    connect(ui->previous,&QPushButton::clicked,this,[plot]{plot->seek(plot->start()-60000);});
    connect(ui->next,&QPushButton::clicked,this,[plot]{plot->seek(plot->start()+60000);});
    ui->position->setRange(0,resolution);
    connect(ui->position,&QSlider::valueChanged,this,[plot](int value){
        plot->seek(qRound64(double(value)*plot->limit()/resolution));
    });
    connect(ui->showHold,&QCheckBox::toggled,plot,&Timeline::setHoldVisible);
    tick.setInterval(Timeline::sweepMs);
    tick.setTimerType(Qt::PreciseTimer);
    connect(&tick,&QTimer::timeout,this,&AnalysisDialog::publishSweep);
    connect(ui->resetHold,&QPushButton::clicked,this,&AnalysisDialog::resetLive);
    connect(ui->live,&QPushButton::toggled,this,[this](bool active){
        ui->live->setText(active ? tr("Stop Live") : tr("Start Live"));

        ui->resetHold->setEnabled(active);
        if (active) resetLive();
        else {
            tick.stop();
            pending.clear();
            ui->summary->setText(tr("Stopped"));
        }
    });
    refresh();
}

AnalysisDialog::~AnalysisDialog() = default;

void AnalysisDialog::setFrequency(bool enabled)
{
    if (enabled==!spectrum->isHidden()) return;
    if (enabled) ui->live->setChecked(false);
    for (auto *widget : findChildren<QWidget *>(QString(),Qt::FindDirectChildrenOnly))
        if (widget!=spectrum && !widget->isWindow()) widget->setVisible(!enabled);
    spectrum->clear();
    spectrum->setVisible(enabled);
    setWindowTitle(enabled ? tr("Analysis | Frequency Spectrum") : tr("BlueNoiseDetector | Analysis"));
}

void AnalysisDialog::incompleteSpectrum()
{
    if (!spectrum->isHidden()) spectrum->incomplete();
}

void AnalysisDialog::acceptSpectrum(const QByteArray &data)
{
    if (!spectrum->isHidden()) spectrum->acceptFrame(data);
}

void AnalysisDialog::resetLive()
{
    pending.clear();
    ui->timeline->setSamples({},true);
    ui->fileName->setText(tr("Live waveform"));
    ui->fileName->setToolTip({});
    ui->summary->setText(tr("Waiting for sensor data"));
    ui->notice->setText(tr("Each sweep replaces the previous waveform. Reset clears all held peaks."));
    tick.start();
}

void AnalysisDialog::receive(const Reading &reading)
{
    if (!tick.isActive()) return;
    // Use board timestamps rather than BLE arrival times, which can be batched.
    if (pending.isEmpty()) {
        sweepStart = reading.time;
        tick.start();
    }
    quint32 dt = reading.time - sweepStart;
    if (dt >= Timeline::sweepMs) {
        publishSweep();
        sweepStart = reading.time;
        dt = 0;
        tick.start();
    }
    CsvPoint point{dt,{},reading.cells.last()};
    constexpr int columns[] = {9,11,1,2,3,4,5,6};
    for (int i=0;i<8;++i) point.y[i] = reading.values[columns[i]];
    pending.append(std::move(point));
}

void AnalysisDialog::publishSweep()
{
    if (pending.isEmpty()) {
        ui->summary->setText(tr("No new data | last sweep frozen"));
        return;
    }
    ui->summary->setText(tr("%1 samples | 2 s").arg(pending.size()));
    ui->timeline->showSweep(std::move(pending));
    pending.clear();
}

void AnalysisDialog::chooseFile()
{
    if (auto existing = findChild<QFileDialog *>()) {
        existing->raise();
        existing->activateWindow();
        return;
    }
    auto picker = new QFileDialog(this);
    picker->setOption(QFileDialog::DontUseNativeDialog);
    picker->setWindowTitle(tr("Open sensor data"));
    picker->setDirectory(QCoreApplication::applicationDirPath());
    picker->setFileMode(QFileDialog::ExistingFile);
    picker->setNameFilter(tr("CSV files (*.csv)"));
    picker->setAttribute(Qt::WA_DeleteOnClose);
    picker->setWindowModality(Qt::NonModal);
    connect(picker, &QFileDialog::fileSelected, this, &AnalysisDialog::load);
    picker->show();
}

void AnalysisDialog::load(const QString &path)
{
    if (!ui->openCsv->isEnabled()) return;
    ui->live->setChecked(false);
    ui->live->setEnabled(false);
    ui->openCsv->setEnabled(false);
    ui->notice->setText(tr("Loading recording..."));
    auto job = new QFutureWatcher<Recording>(this);
    connect(job,&QFutureWatcher<Recording>::finished,this,[this,job,path]{
        auto data = job->result();
        job->deleteLater();
        ui->live->setEnabled(true);
        ui->openCsv->setEnabled(true);
        if (!data.error.isEmpty()) {
            ui->notice->setText(QFileInfo(path).fileName()+"  |  "+data.error);
            return;
        }
        ui->fileName->setText(QFileInfo(path).fileName());
        ui->fileName->setToolTip(QDir::toNativeSeparators(path));
        ui->summary->setText(tr("%1 rows   |   %2 skipped   |   %3 total")
            .arg(data.points.size()).arg(data.rejected).arg(clockText(data.points.last().ms,true)));
        ui->notice->setText(tr("Scroll to zoom at the pointer. Drag to pan all plots. Hover to inspect a sample."));
        ui->timeline->setSamples(std::move(data.points));
    });
    job->setFuture(QtConcurrent::run(readRecording,path));
}

void AnalysisDialog::refresh()
{
    auto plot = ui->timeline;
    const auto start = plot->start(), last = plot->limit();
    ui->range->setText(clockText(start,true)+" – "+clockText(start+plot->visibleSpan(),true));
    ui->previous->setEnabled(start>0);
    ui->next->setEnabled(start<last);
    QSignalBlocker block(ui->position);
    ui->position->setEnabled(last>0);
    ui->position->setValue(last ? qRound(double(start)*resolution/last) : 0);
    ui->position->setPageStep(last ? qBound(1,qRound(double(plot->visibleSpan())*resolution/last),resolution) : 1);
}

Timeline::Timeline(QWidget *parent) : QWidget(parent) { setMouseTracking(true); }

qint64 Timeline::limit() const
{
    return samples.isEmpty() ? 0 : std::max<qint64>(0,samples.last().ms-span);
}

void Timeline::showSweep(QList<CsvPoint> points)
{
    // Retain every sample for the current trace. Only the envelope is binned.
    for (const auto &point : points) {
        auto &slot = held.at(point.ms/slotMs);
        for (int i=0;i<8;++i) {
            const double y = point.y[i];
            if (std::isfinite(y) && (!std::isfinite(slot[i]) || y>slot[i])) slot[i]=y;
        }
    }
    samples = std::move(points);
    update();
}

void Timeline::setSamples(QList<CsvPoint> points, bool live)
{
    livePlot = live;
    samples = std::move(points);
    span = live ? sweepMs : initialSpan;
    if (live) for (auto &slot : held) slot.fill(qQNaN());
    dragging = false;
    offset = 0;
    hover = -1;
    setCursor(limit() ? Qt::OpenHandCursor : Qt::CrossCursor);
    update();
    emit moved();
}

void Timeline::seek(qint64 ms)
{
    offset = qBound<qint64>(0,ms,limit());
    update();
    emit moved();
}

void Timeline::wheelEvent(QWheelEvent *e)
{
    const double wide = width()-2*margin;
    const double px = e->position().x();
    const int delta = e->angleDelta().y() ? e->angleDelta().y() : e->pixelDelta().y();
    if (livePlot || samples.isEmpty() || dragging || wide<=0 || px<margin || px>margin+wide || !delta) {
        e->ignore();
        return;
    }

    e->accept();
    constexpr qint64 maximum = 15 * 60 * 1000;
    const double factor = std::pow(1.25,-delta/120.0);
    const auto nextSpan = qRound64(std::clamp(span*factor,1000.0,double(maximum)));
    if (nextSpan==span) return;

    // Preserve the time at the pointer unless seek hits a recording boundary.
    const auto shift = qRound64((px-margin)/wide*(span-nextSpan));
    span = nextSpan;
    hover = px;
    setCursor(limit() ? Qt::OpenHandCursor : Qt::CrossCursor);
    seek(offset+shift);
}

void Timeline::mousePressEvent(QMouseEvent *e)
{
    if (e->button()!=Qt::LeftButton || !limit()) return;
    dragging = true;
    pressX = e->position().x();
    anchor = offset;
    setCursor(Qt::ClosedHandCursor);
}

void Timeline::mouseMoveEvent(QMouseEvent *e)
{
    hover = e->position().x();
    if (dragging) seek(anchor+qRound64((pressX-hover)*span/(width()-2*margin)));
    else update();
}

void Timeline::mouseReleaseEvent(QMouseEvent *e)
{
    if (!dragging || e->button()!=Qt::LeftButton) return;
    mouseMoveEvent(e);
    dragging = false;
    setCursor(Qt::OpenHandCursor);
}

void Timeline::leaveEvent(QEvent *)
{
    hover = -1;
    update();
}

void Timeline::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.fillRect(rect(),QColor("#101f33"));
    p.setPen(Qt::white);
    if (samples.isEmpty()) {
        p.drawText(rect(),Qt::AlignCenter,livePlot ? tr("Waiting for sensor data") : tr("Open a CSV recording or start live analysis"));
        return;
    }
    const double wide = width()-2*margin;
    auto x = [&](qint64 ms){return margin+wide*(ms-offset)/span;};
    const auto lower = [](const CsvPoint &r,qint64 t){return r.ms<t;};
    const auto begin = std::lower_bound(samples.cbegin(),samples.cend(),offset,lower);
    const auto end = std::lower_bound(begin,samples.cend(),offset+span+1,lower);
    auto cursor = livePlot && begin!=end ? end-1 : end;
    if (begin!=end && hover>=margin && hover<=width()-margin && !dragging) {
        const qint64 t = offset+qRound64((hover-margin)*span/wide);
        if (t<=samples.constLast().ms) {
            cursor = std::lower_bound(begin,end,t,lower);
            if (cursor!=begin && (cursor==end || t-(cursor-1)->ms < cursor->ms-t)) --cursor;
        }
    }
    const QColor grid("#29445d"), text("#b9cde1");
    const QColor colors[]={"#42d9ff","#ffc66a","#ff8885","#60e0b6","#82afff","#ff8885","#60e0b6","#82afff"};
    const QString titles[]={"Microphone","Acceleration (g)","Gyroscope (°/s)"};
    const QString tags[]={"mic_dBFS","mic_dBA","X","Y","Z","X","Y","Z"};
    const int starts[]={0,2,5,8};
    QFont f = font();
    for (int g=0;g<3;++g) {
        const int top = height()*g/3;
        const QRectF area(margin,top+40,wide,height()/3-68);
        const int from=starts[g],to=starts[g+1];
        double peak=g==1?1:4;
        if (g) for(auto it=begin; it!=end; ++it)
            for(int i=from;i<to;++i) peak=std::max(peak,std::abs(it->y[i]));
        if (g && livePlot && showHold)
            for (const auto &slot : held)
                for (int i=from;i<to;++i) peak=std::max(peak,std::abs(slot[i]));
        const double bound=g?std::exp2(std::ceil(std::log2(peak*1.05))):60;
        f.setPixelSize(14); f.setBold(true); p.setFont(f);
        p.setPen(Qt::white);
        p.drawText(14,top+23,titles[g]);
        if (cursor!=end) {
            p.drawText(168,top+23,clockText(cursor->ms,true));
            if (!g && !cursor->receivedAt.isEmpty()) {
                f.setPixelSize(12);
                p.setFont(f);
                p.drawText(QRect(267,top, width()-555,34), Qt::AlignVCenter | Qt::AlignLeft,
                           QString::fromLatin1(cursor->receivedAt));
            }
        }
        for(int i=from;i<to;++i){
            QString label=tags[i];
            if(cursor!=end) label+="  "+(std::isfinite(cursor->y[i])?
                QString::number(cursor->y[i],'f',g?3:2):QString("--"));
            p.setPen(colors[i]);
            p.drawText(QRect(width()-15-(to-i)*135,top,135,34),Qt::AlignRight|Qt::AlignVCenter,label);
        }
        f.setBold(false); f.setPixelSize(11); p.setFont(f);
        for(int j=0;j<=4;++j){
            double y=area.bottom()-j*area.height()/4;
            p.setPen(j==2 && g ? QColor("#52718c"):grid);
            p.drawLine(QPointF(margin,y),QPointF(area.right(),y));
            p.setPen(g?text:colors[0]);
            p.drawText(QRectF(0,y-9,margin-9,18),Qt::AlignRight|Qt::AlignVCenter,
                       QString::number(g?bound*(j-2)/2:30*j-120));
            if(!g){
                p.setPen(colors[1]);
                p.drawText(QRectF(area.right()+9,y-9,45,18),Qt::AlignLeft|Qt::AlignVCenter,QString::number(30*j));
            }
        }
        const int divisions = livePlot ? 8 : 6;
        for(int j=0;j<=divisions;++j){
            qint64 t=offset+j*span/divisions;
            p.setPen(grid);
            p.drawLine(QPointF(x(t),area.top()),QPointF(x(t),area.bottom()));
            p.setPen(text);
            p.drawText(QRectF(x(t)-44,area.bottom()+3,88,18),Qt::AlignCenter,livePlot ? QString::number(t/1000.0,'f',2)+" s" : clockText(t,t%1000!=0));
        }
        p.save();
        p.setClipRect(area.adjusted(-1,-2,1,2));
        p.setRenderHint(QPainter::Antialiasing);
        if(cursor!=end){
            p.setPen(QPen(text,1,Qt::DashLine));
            p.drawLine(QPointF(x(cursor->ms),area.top()),QPointF(x(cursor->ms),area.bottom()));
        }
        for(int i=from;i<to;++i){
            const double low=g?-bound:(i?0:-120);
            auto point=[&](const CsvPoint &r){
                return QPointF(x(r.ms),area.bottom()-area.height()*(r.y[i]-low)/(2*bound));
            };
            if (livePlot) {
                auto trace = [&](bool envelope) {
                    QPolygonF segment;
                    auto flush = [&] {
                        if (segment.size()>1) p.drawPolyline(segment);
                        else if (!segment.isEmpty()) p.drawEllipse(segment.first(),2,2);
                        segment.clear();
                    };
                    p.setPen(QPen(colors[i],envelope ? 1.6 : 1.3,
                                  envelope ? Qt::DashLine : Qt::SolidLine));
                    const int n = envelope ? int(held.size()) : int(samples.size());
                    for (int k=0;k<n;++k) {
                        const auto ms = envelope ? k*slotMs : samples[k].ms;
                        const auto value = envelope ? held[k][i] : samples[k].y[i];
                        if (!envelope && k && ms-samples[k-1].ms>slotMs*1.5) flush();
                        if (!std::isfinite(value)) { flush(); continue; }
                        segment.append(QPointF(x(ms),area.bottom()-area.height()*(value-low)/(2*bound)));
                    }
                    flush();
                };
                trace(false);
                if (showHold) trace(true);
                if (cursor!=end && std::isfinite(cursor->y[i])) p.drawEllipse(point(*cursor),3,3);
                continue;
            }
            // Retain adjacent samples for interpolation at the viewport edges.
            auto it = begin==samples.cbegin() ? begin : begin-1;
            const auto stop = end==samples.cend() ? end : end+1;
            const bool dense = end-begin > 2*wide;
            p.setPen(QPen(colors[i],dense ? 0.0 : 1.0));
            QPolygonF line;
            line.reserve(std::min<qsizetype>(stop-it,2*width()+2));
            while (it!=stop) {
                if (!std::isfinite(it->y[i])) { ++it; continue; }
                auto lo=it, hi=it;
                ++it;
                if (dense) {
                    // Keep both extrema in chronological order within each pixel.
                    const double right = std::floor(x(lo->ms))+1;
                    while (it!=stop && x(it->ms)<right) {
                        if (std::isfinite(it->y[i])) {
                            if (it->y[i]<lo->y[i]) lo=it;
                            if (it->y[i]>hi->y[i]) hi=it;
                        }
                        ++it;
                    }
                }
                if (hi<lo) std::swap(lo,hi);
                line.append(point(*lo));
                if (lo!=hi) line.append(point(*hi));
            }
            p.setRenderHint(QPainter::Antialiasing,!dense);
            if (line.size()>1) p.drawPolyline(line);
            else if (!line.isEmpty()) p.drawEllipse(line.first(),2,2);
            p.setRenderHint(QPainter::Antialiasing);
            if(cursor!=end && std::isfinite(cursor->y[i]))p.drawEllipse(point(*cursor),3,3);
        }
        p.restore();
    }
}
