#include "analysisdialog.h"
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
    connect(ui->analysis, &QPushButton::clicked, this, [this, folder] {
        // An owned top-level window stays above its owner on Windows.
        auto dialog = new AnalysisDialog;
        dialog->setAttribute(Qt::WA_QuitOnClose, false);
        connect(this, &MainWindow::closing, dialog, &QWidget::close);
        connect(this, &QObject::destroyed, dialog, &QObject::deleteLater);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->show();
        QString path = QDir::fromNativeSeparators(ui->filename->text().trimmed());
        if (!path.isEmpty() && !path.endsWith(".csv", Qt::CaseInsensitive)) path += ".csv";
        path = folder.absoluteFilePath(path);
        if (QFileInfo(path).isFile()) dialog->load(path);
        else dialog->chooseFile();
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
