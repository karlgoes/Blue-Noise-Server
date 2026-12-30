#pragma once
#include <QBluetoothDeviceDiscoveryAgent>
#include <QBluetoothAddress>
#include <QDialog>
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

class DeviceScanDialog final : public QDialog {
public:
    explicit DeviceScanDialog(QWidget *parent) : QDialog(parent) {
        setWindowTitle(tr("Device Scan"));
        resize(630,420);
        auto layout = new QVBoxLayout(this);
        layout->setContentsMargins(18,16,18,16);
        layout->setSpacing(12);
        layout->addWidget(new QLabel(tr("Double-click a device to fill in its name and MAC address.")));
        table = new QTableWidget(0,3,this);
        table->setObjectName("devices");
        table->setHorizontalHeaderLabels({tr("BLE Device"),tr("MAC"),tr("RSSI")});
        table->verticalHeader()->hide();
        table->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Stretch);
        table->setColumnWidth(1,192);
        table->setColumnWidth(2,96);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setAlternatingRowColors(true);
        table->setShowGrid(false);
        layout->addWidget(table,1);
        auto footer = new QHBoxLayout;
        status = new QLabel;
        status->setTextFormat(Qt::PlainText);
        status->setWordWrap(true);
        footer->addWidget(status,1);
        auto buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
        retry = buttons->addButton(tr("Scan again"),QDialogButtonBox::ActionRole);
        footer->addWidget(buttons);
        layout->addLayout(footer);
        connect(buttons,&QDialogButtonBox::rejected,this,&QDialog::reject);
        connect(retry,&QPushButton::clicked,this,&DeviceScanDialog::scan);
        connect(table,&QTableWidget::cellDoubleClicked,this,[this](int row,int){
            name = table->item(row,0)->data(Qt::UserRole).toString();
            mac = table->item(row,1)->text();
            accept();
        });
        connect(this,&QDialog::finished,this,[this]{agent.stop();});
        agent.setLowEnergyDiscoveryTimeout(8000);
        connect(&agent,&QBluetoothDeviceDiscoveryAgent::deviceDiscovered,this,&DeviceScanDialog::addDevice);
        connect(&agent,&QBluetoothDeviceDiscoveryAgent::deviceUpdated,this,
                [this](const QBluetoothDeviceInfo &d, QBluetoothDeviceInfo::Fields){addDevice(d);});
        connect(&agent,&QBluetoothDeviceDiscoveryAgent::finished,this,[this]{
            retry->setEnabled(true);
            status->setText(table->rowCount() ? tr("Scan complete • %1 found").arg(table->rowCount())
                                            : tr("No devices found. Check Bluetooth and try again."));
        });
        connect(&agent,&QBluetoothDeviceDiscoveryAgent::errorOccurred,this,[this]{
            retry->setEnabled(true);
            status->setText(agent.errorString());
        });
        scan();
    }
    QString name, mac;
private:
    void scan() {
        table->setRowCount(0);
        retry->setEnabled(false);
        status->setText(tr("Scanning for BLE devices…"));
        agent.start(QBluetoothDeviceDiscoveryAgent::LowEnergyMethod);
    }
    void addDevice(const QBluetoothDeviceInfo &d) {
        if (d.address().isNull()) return;
        const auto address = d.address().toString().toUpper();
        int row = 0;
        while (row<table->rowCount() && table->item(row,1)->text()!=address) ++row;
        if (row==table->rowCount()) {
            table->insertRow(row);
            table->setItem(row,0,new QTableWidgetItem(tr("(Unnamed)")));
            table->setItem(row,1,new QTableWidgetItem(address));
            table->setItem(row,2,new QTableWidgetItem);
            table->item(row,2)->setTextAlignment(Qt::AlignCenter);
            status->setText(tr("Scanning… • %1 found").arg(table->rowCount()));
        }
        if (!d.name().trimmed().isEmpty()) {
            table->item(row,0)->setText(d.name());
            table->item(row,0)->setData(Qt::UserRole,d.name());
        }
        table->item(row,2)->setText(d.rssi() ? tr("%1 dBm").arg(d.rssi()) : QStringLiteral("—"));
    }
    QBluetoothDeviceDiscoveryAgent agent;
    QTableWidget *table;
    QLabel *status;
    QPushButton *retry;
};
