#pragma once
#include <QAbstractTableModel>
#include <QFile>
#include <QTimer>
#include <QElapsedTimer>
#include <deque>

struct Reading {
    quint32 time;
    QList<QByteArray> cells;
    double values[12];
};

class Measurements final : public QAbstractTableModel {
    Q_OBJECT
public:
    Measurements();
    static constexpr int wireColumns = 12;
    const QStringList fields = QStringLiteral("ms ax_g ay_g az_g gx_dps gy_dps gz_dps mic_rms mic_peak mic_dBFS mic_A_dBFS mic_dBA received_at").split(' ');
    int rowCount(const QModelIndex & = {}) const override { return int(log.size()); }
    int columnCount(const QModelIndex & = {}) const override { return fields.size(); }
    QVariant data(const QModelIndex &, int role) const override;
    QVariant headerData(int, Qt::Orientation, int) const override;
    void input(const QByteArray &bytes);
    void clear();
    void endSession();
    void toggleFile();
    const std::deque<Reading> &history() const { return log; }
    quint64 received = 0, invalid = 0, gaps = 0;

signals:
    void updated();
    void fileStarted(QString path);
    void recording(bool active, QString text);

private:
    bool accept(const QByteArray &line);
    bool save(QByteArray line);
    QByteArray buffer;
    bool skipping = false;
    std::deque<Reading> log;
    static constexpr int segmentMs = 15 * 60 * 1000;
    QTimer rollover;
    QElapsedTimer elapsed;
    qint64 segment = 0;
    bool openSegment();
    void checkSegment();
    QFile output;
    quint64 written = 0;
};
