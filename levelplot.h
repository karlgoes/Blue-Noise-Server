#pragma once
#include <QWidget>
#include <QPointer>
#include "measurements.h"

class LevelPlot final : public QWidget {
    Q_OBJECT
public:
    enum class Channel { Microphone, Acceleration, Gyroscope };
    explicit LevelPlot(QWidget *parent = nullptr) : QWidget(parent) {}
    void bind(Measurements &source, Channel channel);
protected:
    void paintEvent(QPaintEvent *) override;
private:
    QPointer<Measurements> source;
    int first = 9;
};
