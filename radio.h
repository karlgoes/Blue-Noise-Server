#pragma once
#include <QBluetoothDeviceDiscoveryAgent>
#include <QLowEnergyController>
#include <QLowEnergyService>

class Radio final : public QObject {
    Q_OBJECT
public:
    void search(QString name, QString address);
    void stop();
    bool active() const { return searching || link; }
    void setUsb(bool on);

signals:
    void packet(QByteArray bytes);
    void message(QString text);
    void connecting();
    void locked(bool active);
    void usbState(bool writable, bool on);

private:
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
