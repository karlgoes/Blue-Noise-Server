#include "radio.h"
#include <QRegularExpression>

namespace {
const QBluetoothUuid serviceId(QStringLiteral("6e400001-b5a3-f393-e0a9-e50e24dcca9e"));
const QBluetoothUuid streamId(QStringLiteral("6e400003-b5a3-f393-e0a9-e50e24dcca9e"));
const QBluetoothUuid domainId(QStringLiteral("f6c6e402-9285-42e4-b747-26a717d30e11"));
const QBluetoothUuid usbId(QStringLiteral("f6c6e401-9285-42e4-b747-26a717d30e11"));
}

Radio::Radio()
{
    modeTimeout.setSingleShot(true);
    connect(&modeTimeout,&QTimer::timeout,this,[this]{
        finish(tr("Mode confirmation timed out. Reconnect to retry."));
    });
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
        capable=uart->characteristic(domainId).isValid();
        emit domainState(capable,false);
        if (!capable) emit message(tr("Time series only | update board firmware for FFT"));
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
        if (id.uuid()!=streamId || bytes.isEmpty()) return;
        // The one-shot mode acknowledgement can be lost on Windows BLE.
        // During a pending switch, accept only evidence of the requested format.
        const bool binary=quint8(bytes.front())==0xfe;
        const bool ack=bytes=="#TIME" || bytes=="#FFT";
        const bool firstFFT=!fft && binary && bytes.size()>4 && !bytes[2] && !bytes[3];
        const bool firstTime=fft && !binary && bytes.endsWith('\n') && bytes.contains(',');
        if (ack || (modeTimeout.isActive() && (firstFFT || firstTime))) {
            modeTimeout.stop();
            decoder.partial.clear();
            fft=bytes=="#FFT" || firstFFT;
            emit domainState(capable,fft);
            emit message(fft ? tr("Microphone FFT | 0–16,000 Hz") : tr("Time series | 20 Hz"));
            if (ack) return;
        }
        if (binary) {
            if (!fft) return;
            const bool assembling=!decoder.partial.isEmpty();
            const bool restart=bytes.size()>=4 && !bytes[2] && !bytes[3];
            auto frame=decoder.add(bytes);
            if (assembling && frame.isEmpty() && (restart || decoder.partial.isEmpty()))
                emit incompleteSpectrum();
            if (!frame.isEmpty()) emit spectrum(frame);
        } else if (!fft) emit packet(bytes);
    });
    connect(uart, &QLowEnergyService::errorOccurred, this, [this](auto error) {
        if (modeTimeout.isActive()) return finish(tr("Mode switch failed. Reconnect to retry."));
        if (error == QLowEnergyService::CharacteristicReadError ||
            error == QLowEnergyService::CharacteristicWriteError) {
            emit usbState(error == QLowEnergyService::CharacteristicWriteError, usb);
            emit message("USB serial control failed");
        } else finish("BLE service error");
    });
    uart->discoverDetails();
}

void Radio::setFrequency(bool enabled)
{
    if (!uart || !capable || modeTimeout.isActive() || enabled==fft) return;
    modeTimeout.start(5000);
    emit domainState(false,fft);
    emit message(tr("Switching microphone mode..."));
    uart->writeCharacteristic(uart->characteristic(domainId),QByteArray(1,char(enabled)),
                              QLowEnergyService::WriteWithResponse);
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
    modeTimeout.stop();
    capable=fft=false;
    decoder.partial.clear();
    emit domainState(false,false);
    emit usbState(false, usb);
    emit locked(false);
    emit message(reason);
}
