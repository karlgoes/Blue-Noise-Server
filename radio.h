#pragma once
#include <QBluetoothDeviceDiscoveryAgent>
#include "spectrumframe.h"
#include <QTimer>
#include <QLowEnergyController>
#include <QLowEnergyService>

class Radio final : public QObject {
    Q_OBJECT
public:
    void search(QString name, QString address);
    void stop();
    bool active() const { return searching || link; }
    void setFrequency(bool enabled);
    bool frequency() const { return fft; }
    void setUsb(bool on);

signals:
    void domainState(bool writable, bool frequency);
    void spectrum(QByteArray frame);
    void incompleteSpectrum();
    void packet(QByteArray bytes);
    void message(QString text);
    void connecting();
    void locked(bool active);
    void usbState(bool writable, bool on);

private:
    bool fft=false, capable=false;
    QTimer modeTimeout;
    SpectrumFrame decoder;
    void open(const QBluetoothDeviceInfo &device);
    void subscribe();
    void finish(QString reason);
    QBluetoothDeviceDiscoveryAgent scanner;
    QLowEnergyController *link = nullptr;
    QLowEnergyService *uart = nullptr;
    bool searching = false;
    bool usb = true;
public:
    Radio();
};
