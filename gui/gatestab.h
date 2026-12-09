#pragma once
#include <QWidget>
#include <QVBoxLayout>
#include <QLabel>

class GatesTab : public QWidget {
public:
    GatesTab(QWidget *parent = nullptr) : QWidget(parent) {
        auto *l = new QVBoxLayout(this);
        l->addWidget(new QLabel("Gates and Ground Ops (Member 2)"));
    }
};
