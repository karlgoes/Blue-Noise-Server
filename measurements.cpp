#include "measurements.h"
#include <cmath>
#include <QDateTime>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>

Measurements::Measurements()
{
    rollover.setSingleShot(true);
    rollover.setTimerType(Qt::PreciseTimer);
    connect(&rollover, &QTimer::timeout, this, &Measurements::checkSegment);
}

QVariant Measurements::data(const QModelIndex &index, int role) const
{
    if (!index.isValid()) return {};
    if (role == Qt::TextAlignmentRole) return int(Qt::AlignRight | Qt::AlignVCenter);
    if (role == Qt::DisplayRole)
        return QString::fromLatin1(log[index.row()].cells[index.column()]);
    return {};
}

QVariant Measurements::headerData(int col, Qt::Orientation direction, int role) const
{
    if (direction == Qt::Horizontal && role == Qt::DisplayRole) return fields.value(col);
    return {};
}

void Measurements::input(const QByteArray &bytes)
{
    // BLE packet boundaries are independent of the CSV line endings.
    for (char ch : bytes) {
        if (ch == '\n') {
            if (buffer.endsWith('\r')) buffer.chop(1);
            if (!skipping && !accept(buffer)) ++invalid;
            buffer.clear();
            skipping = false;
            emit updated();
        } else if (!skipping) {
            if (buffer.size() < 160) buffer.append(ch);
            else {
                ++invalid;
                skipping = true;
            }
        }
    }
}

bool Measurements::accept(const QByteArray &line)
{
    Reading r{};
    r.cells = line.split(',');
    if (r.cells.size() != wireColumns) return false;
    bool ok = false;
    r.time = r.cells.first().toUInt(&ok);
    if (!ok) return false;
    r.values[0] = r.time;
    for (int i = 1; i < wireColumns; ++i) {
        const auto &text = r.cells[i];
        if (text == "NA" || (i >= 9 && text == "-inf")) {
            r.values[i] = qQNaN();
        } else {
            r.values[i] = text.toDouble(&ok);
            if (!ok || !std::isfinite(r.values[i])) return false;
        }
    }
    // Keep board milliseconds for the plots and add the local receipt time only on the PC.
    r.cells.append(QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss.zzz").toLatin1());
    if (!log.empty() && quint32(r.time - log.back().time) > 75) ++gaps;
    // A queued BLE packet may arrive before the corresponding timer event.
    if (output.isOpen() && elapsed.elapsed() / segmentMs != segment) checkSegment();
    if (output.isOpen() && save(r.cells.join(',')))
        emit recording(true, tr("Recording  %1 rows").arg(++written));
    if (log.size() == 6000) {
        beginRemoveRows({}, 0, 0);
        log.pop_front();
        endRemoveRows();
    }
    beginInsertRows({}, rowCount(), rowCount());
    log.push_back(std::move(r));
    ++received;
    endInsertRows();
    return true;
}

void Measurements::clear()
{
    beginResetModel();
    log.clear();
    received = invalid = gaps = 0;
    skipping = skipping || !buffer.isEmpty();
    buffer.clear();
    endResetModel();
    emit updated();
}

void Measurements::endSession()
{
    buffer.clear();
    skipping = false;
    if (output.isOpen()) toggleFile();
}

bool Measurements::save(QByteArray line)
{
    line.append("\r\n");
    if (output.write(line) == line.size() && output.flush()) return true;
    const auto error = output.errorString();
    rollover.stop();
    output.close();
    emit recording(false, error);
    return false;
}

bool Measurements::openSegment()
{
    const QDir dir(QCoreApplication::applicationDirPath());
    const auto now = QDateTime::currentDateTime();
    const auto path = dir.filePath(QStringLiteral("BN_") + now.toString("yyyyMMdd_HHmmss") + ".csv");
    if (QFileInfo::exists(path)) {
        if (output.isOpen()) {
            // Continue writing the current segment until a free timestamp is available.
            rollover.start(1000 - now.time().msec());
        } else {
            emit recording(false, tr("File exists. Retry next second."));
        }
        return false;
    }
    if (output.isOpen()) output.close();
    output.setFileName(path);
    if (!output.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        rollover.stop();
        emit recording(false, tr("Cannot create %1: %2").arg(output.fileName(), output.errorString()));
        return false;
    }
    if (!save(fields.join(',').toUtf8())) return false;
    emit fileStarted(output.fileName());
    emit recording(true, tr("Recording  %1 rows").arg(written));
    return true;
}

void Measurements::checkSegment()
{
    if (!output.isOpen()) return;
    const qint64 current = elapsed.elapsed() / segmentMs;
    if (current != segment) {
        if (!openSegment()) return;
        segment = current;
    }
    // Schedule against the start of Record, independent of sensor time and Reflash.
    const auto remaining = (segment + 1) * segmentMs - elapsed.elapsed();
    rollover.start(int(qMax<qint64>(1, remaining)));
}

void Measurements::toggleFile()
{
    if (output.isOpen()) {
        rollover.stop();
        output.close();
        emit recording(false, tr("Saved  %1 rows").arg(written));
        return;
    }
    written = 0;
    segment = 0;
    elapsed.start();
    if (openSegment()) checkSegment();
}
