#pragma once
#include <QWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QLineEdit>
#include <QSpinBox>
#include <QTableWidget>
#include <QHeaderView>
#include <QPlainTextEdit>
#include <QProcess>
#include <QDir>
#include <QRegularExpression>
#include <csignal>
#include <fcntl.h>
#include <unistd.h>
#include <sys/types.h>

class WeatherTab : public QWidget {
public:
    WeatherTab(QWidget *parent = nullptr) : QWidget(parent) {
        auto *root = new QVBoxLayout(this);

        wxLabel = new QLabel;
        wxLabel->setAlignment(Qt::AlignCenter);
        wxLabel->setMinimumHeight(70);
        setWx("...", "", "", "");
        root->addWidget(wxLabel);

        infoLabel = new QLabel("Slots used: 0    Queued: 0");
        root->addWidget(infoLabel);

        auto *row = new QHBoxLayout;
        flightEdit = new QLineEdit("F101");
        minuteBox = new QSpinBox;
        minuteBox->setRange(0, 999);
        minuteBox->setValue(30);
        classEdit = new QLineEdit("A");
        classEdit->setMaxLength(1);
        classEdit->setFixedWidth(40);
        auto *reqBtn = new QPushButton("Request slot");
        auto *chgBtn = new QPushButton("Change weather");
        row->addWidget(new QLabel("Flight:"));
        row->addWidget(flightEdit);
        row->addWidget(new QLabel("Minute:"));
        row->addWidget(minuteBox);
        row->addWidget(new QLabel("Class:"));
        row->addWidget(classEdit);
        row->addWidget(reqBtn);
        row->addStretch();
        row->addWidget(chgBtn);
        root->addLayout(row);

        root->addWidget(new QLabel("Granted slots (timeline, sorted by minute):"));
        table = new QTableWidget(0, 3);
        table->setHorizontalHeaderLabels({"Minute", "Flight", "Class"});
        table->horizontalHeader()->setStretchLastSection(true);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        root->addWidget(table, 2);

        root->addWidget(new QLabel("Event log:"));
        logBox = new QPlainTextEdit;
        logBox->setReadOnly(true);
        root->addWidget(logBox, 1);

        connect(reqBtn, &QPushButton::clicked, this, [this] { requestSlot(); });
        connect(chgBtn, &QPushButton::clicked, this, [this] { changeWeather(); });

        proc = new QProcess(this);
        proc->setProcessChannelMode(QProcess::MergedChannels);
        proc->setWorkingDirectory(QDir::currentPath() + "/m3_weather");
        connect(proc, &QProcess::readyReadStandardOutput, this, [this] { readOut(); });
        connect(proc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
            log("Could not start weather_mgr. Run the GUI from the repo root and build m3_weather first.");
        });
        proc->start("stdbuf", {"-oL", "./weather_mgr"});
    }
 ~WeatherTab() override {
        if (proc->state() == QProcess::Running) {
            ::kill((pid_t)proc->processId(), SIGINT);
            if (!proc->waitForFinished(3000)) proc->kill();
        }
    }

private:
    QLabel *wxLabel, *infoLabel;
    QLineEdit *flightEdit, *classEdit;
    QSpinBox *minuteBox;
    QTableWidget *table;
    QPlainTextEdit *logBox;
    QProcess *proc;

    void log(const QString &s) { logBox->appendPlainText(s); }

    void setWx(const QString &st, const QString &vis, const QString &wind, const QString &rwy) {
        QString col = "#555";
        if (st == "CLEAR") col = "#2e9e4f";
        else if (st == "RAIN") col = "#2f6fd0";
        else if (st == "FOG") col = "#7a7a7a";
        else if (st == "STORM") col = "#c93a3a";
        wxLabel->setStyleSheet(QString("background:%1;color:white;font-size:20px;font-weight:bold;border-radius:8px;").arg(col));
        if (vis.isEmpty()) wxLabel->setText("Weather: " + st);
        else wxLabel->setText(QString("%1   |   visibility %2   wind %3   |   runway %4").arg(st, vis, wind, rwy));
    }

    void readOut() {
        while (proc->canReadLine()) handle(QString::fromUtf8(proc->readLine()).trimmed());
    }
void handle(const QString &line) {
        static const QRegularExpression wxRe("^\\[weather\\] (\\w+) (\\d+) (\\d+) (\\w+)");
        static const QRegularExpression logRe("^\\[log\\] weather=(\\w+) slots_used=(\\d+) queued=(\\d+)");
        static const QRegularExpression okRe("^\\[alloc \\d+\\] (\\S+) (\\w) -> slot at minute (\\d+)");

        auto m = wxRe.match(line);
        if (m.hasMatch()) { setWx(m.captured(1), m.captured(2), m.captured(3), m.captured(4)); return; }

        m = logRe.match(line);
        if (m.hasMatch()) {
            infoLabel->setText(QString("Slots used: %1    Queued: %2").arg(m.captured(2), m.captured(3)));
            return;
        }

        m = okRe.match(line);
        if (m.hasMatch()) {
            table->setSortingEnabled(false);
            int r = table->rowCount();
            table->insertRow(r);
            auto *minItem = new QTableWidgetItem;
            minItem->setData(Qt::DisplayRole, m.captured(3).toInt());
            table->setItem(r, 0, minItem);
            table->setItem(r, 1, new QTableWidgetItem(m.captured(1)));
            table->setItem(r, 2, new QTableWidgetItem(m.captured(2)));
            table->setSortingEnabled(true);
        }
        if (!line.isEmpty()) log(line);
    }

    void changeWeather() {
        if (proc->state() != QProcess::Running) { log("weather_mgr is not running."); return; }
        ::kill((pid_t)proc->processId(), SIGUSR1);
        log("Sent SIGUSR1 (change weather).");
    }

    void requestSlot() {
        QString flight = flightEdit->text().simplified().remove(' ');
        QString cls = classEdit->text().simplified();
        if (flight.isEmpty() || cls.isEmpty()) { log("Enter a flight and a class."); return; }
        QByteArray msg = QString("%1 %2 %3\n").arg(flight).arg(minuteBox->value()).arg(cls).toUtf8();
        int fd = ::open("/tmp/atc_slotreq", O_WRONLY | O_NONBLOCK);
        if (fd < 0) { log("Request failed: weather_mgr is not running."); return; }
        if (::write(fd, msg.constData(), msg.size()) < 0) log("Write failed.");
        ::close(fd);
    }
};
