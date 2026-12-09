#pragma once
#include <QWidget>
#include <QVBoxLayout>
#include <QLabel>

class WeatherTab : public QWidget {
public:
    WeatherTab(QWidget *parent = nullptr) : QWidget(parent) {
        auto *l = new QVBoxLayout(this);
        l->addWidget(new QLabel("Weather and Slots (Member 3)"));
    }
};
