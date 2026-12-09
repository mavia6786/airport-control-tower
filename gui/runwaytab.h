#pragma once
#include <QWidget>
#include <QVBoxLayout>
#include <QLabel>

class RunwayTab : public QWidget {
public:
    RunwayTab(QWidget *parent = nullptr) : QWidget(parent) {
        auto *l = new QVBoxLayout(this);
        l->addWidget(new QLabel("Runway Control (Member 1)"));
    }
};
