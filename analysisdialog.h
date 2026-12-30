#pragma once
#include <QDialog>
#include <memory>
#include <array>
#include <QTimer>

struct Reading;
class SpectrumPlot;

namespace Ui { class AnalysisDialog; }

struct CsvPoint {
    qint64 ms;
    std::array<double, 8> y;
    QByteArray receivedAt;
};

class Timeline final : public QWidget {
    Q_OBJECT
public:
    explicit Timeline(QWidget *parent = nullptr);
    qint64 visibleSpan() const { return span; }
    void setSamples(QList<CsvPoint> points, bool live = false);
    static constexpr int sweepMs = 2000, slotMs = 50;
    void showSweep(QList<CsvPoint> points);
    void setHoldVisible(bool visible) { showHold = visible; update(); }
    qint64 limit() const;
    qint64 start() const { return offset; }
    void seek(qint64 ms);
signals:
    void moved();
protected:
    void wheelEvent(QWheelEvent *) override;
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void leaveEvent(QEvent *) override;
private:
    QList<CsvPoint> samples;
    std::array<std::array<double,8>,sweepMs/slotMs> held;
    bool showHold = true;
    static constexpr qint64 initialSpan = 60000;
    qint64 span = initialSpan;
    qint64 offset = 0, anchor = 0;
    double pressX = 0, hover = -1;
    bool dragging = false, livePlot = false;
    static constexpr int margin = 60;
};

class AnalysisDialog final : public QDialog {
    Q_OBJECT
public:
    explicit AnalysisDialog(QWidget *parent = nullptr);
    ~AnalysisDialog() override;
    void setFrequency(bool enabled);
    void incompleteSpectrum();
    void acceptSpectrum(const QByteArray &data);
    void receive(const Reading &reading);
    void chooseFile();
    void load(const QString &path);
private:
    std::unique_ptr<Ui::AnalysisDialog> ui;
    SpectrumPlot *spectrum;
    void refresh();
    void resetLive();
    void publishSweep();
    QTimer tick;
    QList<CsvPoint> pending;
    quint32 sweepStart = 0;
};
