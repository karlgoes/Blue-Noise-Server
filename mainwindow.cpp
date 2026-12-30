#include "imudialog.h"
#include "devicescandialog.h"
#include "analysisdialog.h"
#include "spectrumplot.h"
#include "mainwindow.h"
#include "ui_mainwindow.h"
#include <QDateTime>
#include <QCloseEvent>
#include <QTimer>
#include <QDir>
#include <QFileDialog>
#include <QHeaderView>
#include <QStandardItemModel>
#include <QCoreApplication>

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent), ui(std::make_unique<Ui::MainWindow>())
{
    ui->setupUi(this);
    auto spectrum=new SpectrumPlot(this);
    ui->mainLayout->addWidget(spectrum,4);
    spectrum->hide();
    connect(&radio,&Radio::incompleteSpectrum,spectrum,&SpectrumPlot::incomplete);
    connect(&radio,&Radio::spectrum,spectrum,&SpectrumPlot::acceptFrame);
    connect(ui->fftMode,&QRadioButton::clicked,this,[this]{radio.setFrequency(true);});
    connect(ui->timeMode,&QRadioButton::clicked,this,[this]{radio.setFrequency(false);});
    connect(&radio,&Radio::domainState,this,[this,spectrum](bool ready,bool fft){
        ui->fftMode->setEnabled(ready && !ui->filename->isReadOnly());
        ui->timeMode->setEnabled(ready);
        ui->fftMode->setChecked(fft);
        ui->timeMode->setChecked(!fft);
        for (auto *widget : {static_cast<QWidget*>(ui->selector),static_cast<QWidget*>(ui->table),
                            static_cast<QWidget*>(ui->microphonePlot),static_cast<QWidget*>(ui->accelerationPlot),
                            static_cast<QWidget*>(ui->gyroscopePlot)}) widget->setVisible(!fft);
        if (fft && spectrum->isHidden()) model.endSession();
        if (!fft) spectrum->clear();
        spectrum->setVisible(fft);

        ui->filename->setVisible(!fft);
        ui->choose->setVisible(!fft);
        ui->fileLabel->setVisible(!fft);
        ui->save->setVisible(!fft);
        ui->saved->setVisible(!fft);
        ui->clearData->setVisible(!fft);
        ui->stats->setVisible(!fft);
        ui->follow->setVisible(!fft);
        ui->modeHint->setText(fft ? tr("Microphone  |  0–16,000 Hz  |  4096 points") :
            ready ? tr("20 Hz sensor stream") : tr("Connect an FFT-capable board to switch modes"));
    });
    auto clock = new QLabel;
    clock->setObjectName("localClock");
    ui->statusbar->addPermanentWidget(clock);
    auto timer = new QTimer(this);
    const auto showTime = [clock] {
        clock->setText(QDateTime::currentDateTime().toString("'Local  'yyyy-MM-dd HH:mm:ss"));
    };
    connect(timer, &QTimer::timeout, clock, showTime);
    showTime();
    timer->start(250);
    ui->microphonePlot->bind(model, LevelPlot::Channel::Microphone);
    ui->accelerationPlot->bind(model, LevelPlot::Channel::Acceleration);
    ui->gyroscopePlot->bind(model, LevelPlot::Channel::Gyroscope);

    const auto folder = QDir(QCoreApplication::applicationDirPath());

    auto selector = ui->selector;
    auto table = ui->table;
    auto tree = new QStandardItemModel(selector);
    const QStringList categories = {"All channels","Acceleration","Gyroscope","Microphone"};
    const int from[] = {0,1,4,7}, to[] = {11,3,6,11};
    for (int g=0; g<4; ++g) {
        auto parent = new QStandardItem(categories[g]);
        tree->appendRow(parent);
        for (int i=from[g]; i<=to[g]; ++i) {
            auto field = new QStandardItem;
            field->setData(i);
            parent->appendRow(field);
        }
    }
    selector->setModel(tree);
    selector->setColumnWidths({158,229});
    table->setModel(&model);
    auto header = table->horizontalHeader();
    header->setSectionResizeMode(QHeaderView::Stretch);
    const int timestamp = model.columnCount()-1;
    header->moveSection(timestamp, 1);
    header->setSectionResizeMode(timestamp, QHeaderView::Fixed);
    header->resizeSection(timestamp, qMax(195, table->fontMetrics().horizontalAdvance("0000-00-00 00:00:00.000")+24));
    connect(selector->selectionModel(), &QItemSelectionModel::currentChanged, this,
            [table,from,to](const QModelIndex &item) {
        if (!item.isValid()) return;
        int group = item.parent().isValid() ? item.parent().row() : item.row();
        for (int i=1;i<12;++i) table->setColumnHidden(i,i<from[group] || i>to[group]);
    });
    selector->setCurrentIndex(tree->index(0,0));


    connect(ui->deviceScan,&QPushButton::clicked,this,[this] {
        auto picker = new DeviceScanDialog(this);
        picker->setAttribute(Qt::WA_DeleteOnClose);
        connect(picker,&QDialog::accepted,this,[this,picker] {
            ui->device->setText(picker->name);
            ui->mac->setText(picker->mac);
            ui->statusbar->showMessage(tr("Device selected. Press Scan to connect."),5000);
        });
        picker->open();
    });
    connect(ui->scan, &QPushButton::clicked, this, [this] {
        if (radio.active()) radio.stop();
        else radio.search(ui->device->text(), ui->mac->text());
        ui->scan->setChecked(radio.active());
    });
    connect(&radio, &Radio::connecting, this, [this] {
        ui->scan->setText(tr("Disconnect"));
    });
    connect(&radio, &Radio::locked, this, [this](bool busy) {
        ui->scan->setChecked(busy);
        ui->scan->setText(busy ? tr("Cancel") : tr("Scan"));
        ui->deviceScan->setEnabled(!busy);
        ui->device->setReadOnly(busy);
        ui->mac->setReadOnly(busy);
        if (!busy) model.endSession();
    });
    connect(&radio, &Radio::message, this, [this](const QString &text) {
        ui->statusbar->showMessage(text);
    });
    connect(ui->serial, &QCheckBox::clicked, &radio, &Radio::setUsb);
    connect(&radio, &Radio::usbState, this, [this](bool ready, bool enabled) {
        ui->serial->setChecked(enabled);
        ui->serial->setEnabled(ready);
    });
    connect(ui->clearData, &QPushButton::clicked, &model, &Measurements::clear);
    connect(&radio, &Radio::packet, &model, &Measurements::input);
    connect(&model,&Measurements::updated,this,[this,tree,table] {
        ui->stats->setText(tr("Rows  %1     Invalid  %2     Gaps > 75 ms  %3")
                       .arg(model.received).arg(model.invalid).arg(model.gaps));
        for (int i=0;i<tree->rowCount();++i) {
            auto parent = tree->item(i);
            for (int j=0;j<parent->rowCount();++j) {
                auto item = parent->child(j);
                int col = item->data().toInt();
                QString value = model.rowCount() ?
                    model.index(model.rowCount()-1,col).data().toString() : "--";
                item->setText(model.fields[col]+"     "+value);
            }
        }
        if (ui->follow->isChecked()) table->scrollToBottom();
    });
    connect(ui->imuStatus,&QPushButton::clicked,this,[this] {
        if (!imu) {
            imu=new ImuDialog(this);
            imu->setAttribute(Qt::WA_DeleteOnClose);
            imu->setFrequency(radio.frequency());
            connect(&model,&QAbstractItemModel::rowsInserted,imu,[this,view=imu.data()] {
                view->receive(model.history().back());
            });
            connect(&radio,&Radio::domainState,imu,[view=imu.data()](bool,bool fft){
                view->setFrequency(fft);
            });
            connect(this,&MainWindow::closing,imu,&QWidget::close);
        }
        if (imu->isMinimized()) imu->showNormal();
        else imu->show();
        imu->raise();
        imu->activateWindow();
    });
    connect(ui->analysis, &QPushButton::clicked, this, [this, folder] {
        // An owned top-level window stays above its owner on Windows.
        auto dialog = new AnalysisDialog;
        dialog->setAttribute(Qt::WA_QuitOnClose, false);
        connect(this, &MainWindow::closing, dialog, &QWidget::close);
        connect(this, &QObject::destroyed, dialog, &QObject::deleteLater);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        connect(&model, &QAbstractItemModel::rowsInserted, dialog, [this,dialog] {
            dialog->receive(model.history().back());
        });
        connect(&radio,&Radio::domainState,dialog,[dialog](bool,bool fft){dialog->setFrequency(fft);});
        connect(&radio,&Radio::incompleteSpectrum,dialog,&AnalysisDialog::incompleteSpectrum);
        connect(&radio,&Radio::spectrum,dialog,&AnalysisDialog::acceptSpectrum);
        dialog->setFrequency(radio.frequency());
        dialog->show();
        if (radio.frequency()) return;
        QString path = QDir::fromNativeSeparators(ui->filename->text().trimmed());
        if (!path.isEmpty() && !path.endsWith(".csv", Qt::CaseInsensitive)) path += ".csv";
        path = folder.absoluteFilePath(path);
        if (QFileInfo(path).isFile()) dialog->load(path);

    });
    connect(ui->choose, &QPushButton::clicked, this, [this,folder] {
        auto browse = new QFileDialog(this);
        browse->setOption(QFileDialog::DontUseNativeDialog);
        browse->setWindowTitle(tr("Select CSV for analysis"));
        browse->setDirectory(folder);
        browse->setFileMode(QFileDialog::ExistingFile);
        browse->setNameFilter(tr("CSV files (*.csv)"));
        browse->setAttribute(Qt::WA_DeleteOnClose);
        browse->setWindowModality(Qt::NonModal);
        connect(browse, &QFileDialog::fileSelected, this, [this](const QString &file) {
            if (!ui->filename->isReadOnly()) ui->filename->setText(QDir::toNativeSeparators(file));
        });
        browse->show();
    });
    connect(ui->save, &QPushButton::clicked, this, [this] {
        model.toggleFile();
    });
    connect(&model, &Measurements::fileStarted, this, [this](const QString &path) {
        ui->filename->setText(QDir::toNativeSeparators(path));
        ui->filename->setCursorPosition(ui->filename->text().size());
    });
    connect(&model,&Measurements::recording,this,[this](bool active,QString note) {
        ui->fftMode->setEnabled(!active && ui->timeMode->isEnabled() && radio.active());
        ui->filename->setReadOnly(active);
        ui->choose->setEnabled(!active);
        ui->save->setText(active ? "Stop" : "Record");
        ui->saved->setText(note);
        ui->saved->setToolTip(note);
    });
    model.clear();
    ui->statusbar->showMessage("Ready  |  Press Scan to connect");
}


void MainWindow::closeEvent(QCloseEvent *event)
{
    QMainWindow::closeEvent(event);
    if (event->isAccepted()) emit closing();
}

MainWindow::~MainWindow() = default;
