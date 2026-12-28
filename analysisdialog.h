#pragma once
#include <QDialog>
#include <memory>
#include <array>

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
    static constexpr qint64 span = 60000;
    void setSamples(QList<CsvPoint> points);
    qint64 limit() const;
    qint64 start() const { return offset; }
    void seek(qint64 ms);
signals:
    void moved();
protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void leaveEvent(QEvent *) override;
private:
    QList<CsvPoint> samples;
    qint64 offset = 0, anchor = 0;
    double pressX = 0, hover = -1;
    bool dragging = false;
    static constexpr int margin = 60;
};

class AnalysisDialog final : public QDialog {
    Q_OBJECT
public:
    explicit AnalysisDialog(QWidget *parent = nullptr);
    ~AnalysisDialog() override;
    void chooseFile();
    void load(const QString &path);
private:
    std::unique_ptr<Ui::AnalysisDialog> ui;
    void refresh();
};
