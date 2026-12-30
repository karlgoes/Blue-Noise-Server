#pragma once
#include "measurements.h"
#include "radio.h"
#include <QMainWindow>
#include <memory>
#include <QPointer>
class ImuDialog;

namespace Ui { class MainWindow; }

class MainWindow final : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget *parent = nullptr);
    ~MainWindow() override;
signals:
    void closing();
protected:
    void closeEvent(QCloseEvent *event) override;
private:
    std::unique_ptr<Ui::MainWindow> ui;
    QPointer<ImuDialog> imu;
    Radio radio;
    Measurements model;
};
