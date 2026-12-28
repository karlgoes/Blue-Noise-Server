#include "radio.h"
#include <QRegularExpression>

namespace {
const QBluetoothUuid serviceId(QStringLiteral("6e400001-b5a3-f393-e0a9-e50e24dcca9e"));
const QBluetoothUuid streamId(QStringLiteral("6e400003-b5a3-f393-e0a9-e50e24dcca9e"));
const QBluetoothUuid usbId(QStringLiteral("f6c6e401-9285-42e4-b747-26a717d30e11"));
}

Radio::Radio()
{
    scanner.setLowEnergyDiscoveryTimeout(8000);
    connect(&scanner, &QBluetoothDeviceDiscoveryAgent::finished, this, [this] {
        if (searching) finish("No matching device. Check the name and MAC.");
    });
    connect(&scanner, &QBluetoothDeviceDiscoveryAgent::errorOccurred, this,
            [this] { if (searching) finish(scanner.errorString()); });
}

void Radio::search(QString name, QString address)
{
    if (link || scanner.isActive()) return;
    name = name.trimmed();
    address = address.trimmed().toUpper().replace('-', ':');
    static const QRegularExpression mac("^[A-F0-9]{2}(:[A-F0-9]{2}){5}$");
    if (name.isEmpty() && address.isEmpty()) return emit message("Enter a name or MAC.");
    if (!address.isEmpty() && !mac.match(address).hasMatch())
        return emit message("Expected MAC format AA:BB:CC:DD:EE:FF");
    disconnect(&scanner, &QBluetoothDeviceDiscoveryAgent::deviceDiscovered, this, nullptr);
    connect(&scanner, &QBluetoothDeviceDiscoveryAgent::deviceDiscovered, this,
            [this, name, address](const QBluetoothDeviceInfo &device) {
        if (!searching || link || (!name.isEmpty() && name != device.name())) return;
        if (!address.isEmpty() && device.address().toString().toUpper() != address) return;
        open(device);
    });
    searching = true;
    emit locked(true);
    emit message("Scanning for Bluetooth LE devices...");
    scanner.start(QBluetoothDeviceDiscoveryAgent::LowEnergyMethod);
}

void Radio::open(const QBluetoothDeviceInfo &device)
{
    searching = false;
    link = QLowEnergyController::createCentral(device, this);
    scanner.stop();
    emit connecting();
    emit message("Connecting to " + device.name());
    connect(link, &QLowEnergyController::connected, link, &QLowEnergyController::discoverServices);
    connect(link, &QLowEnergyController::discoveryFinished, this, &Radio::subscribe);
    connect(link, &QLowEnergyController::errorOccurred, this, [this] { finish(link->errorString()); });
    connect(link, &QLowEnergyController::disconnected, this, [this] { finish("Disconnected"); });
    link->connectToDevice();
}

void Radio::subscribe()
{
    uart = link->createServiceObject(serviceId, link);
    if (!uart) return finish("Nordic UART service unavailable");
    connect(uart, &QLowEnergyService::stateChanged, this, [this](auto state) {
        if (state != QLowEnergyService::RemoteServiceDiscovered) return;
        auto output = uart->characteristic(streamId);
        auto config = output.clientCharacteristicConfiguration();
        if (!config.isValid() || !output.properties().testFlag(QLowEnergyCharacteristic::Notify))
            return finish("Missing TX notification descriptor");
        uart->writeDescriptor(config, QLowEnergyCharacteristic::CCCDEnableNotification);
    });
    connect(uart, &QLowEnergyService::descriptorWritten, this, [this] {
        emit message("Connected  |  " + link->remoteAddress().toString());
        const auto control = uart->characteristic(usbId);
        if (control.isValid()) uart->readCharacteristic(control);
    });
    auto confirm = [this](const QLowEnergyCharacteristic &id, const QByteArray &bytes) {
        if (id.uuid() == usbId && bytes.size() == 1) {
            usb = bytes.front() != 0;
            emit usbState(true, usb);
        }
    };
    connect(uart, &QLowEnergyService::characteristicRead, this, confirm);
    connect(uart, &QLowEnergyService::characteristicWritten, this, confirm);
    connect(uart, &QLowEnergyService::characteristicChanged, this,
            [this](const auto &id, const QByteArray &bytes) {
        if (id.uuid() == streamId) emit packet(bytes);
    });
    connect(uart, &QLowEnergyService::errorOccurred, this, [this](auto error) {
        if (error == QLowEnergyService::CharacteristicReadError ||
            error == QLowEnergyService::CharacteristicWriteError) {
            emit usbState(error == QLowEnergyService::CharacteristicWriteError, usb);
            emit message("USB serial control failed");
        } else finish("BLE service error");
    });
    uart->discoverDetails();
}

void Radio::setUsb(bool on)
{
    if (!uart) return;
    emit usbState(false, on);
    uart->writeCharacteristic(uart->characteristic(usbId), QByteArray(1, char(on)),
                              QLowEnergyService::WriteWithResponse);
}

void Radio::stop()
{
    if (active()) finish(searching ? tr("Scan cancelled") : tr("Disconnected"));
}

void Radio::finish(QString reason)
{
    searching = false;
    if (scanner.isActive()) scanner.stop();
    if (uart) uart->disconnect(this);
    uart = nullptr;
    if (link) {
        link->disconnect(this);
        if (link->state() != QLowEnergyController::UnconnectedState)
            link->disconnectFromDevice();
        link->deleteLater();
        link = nullptr;
    }
    emit usbState(false, usb);
    emit locked(false);
    emit message(reason);
}
