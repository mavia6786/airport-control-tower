#pragma once
#include <QWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QProgressBar>
#include <QTableWidget>
#include <QHeaderView>
#include <QPlainTextEdit>
#include <QProcess>
#include <QDir>
#include <QFile>
#include <QMap>
#include <QSet>
#include <QColor>
#include <QRegularExpression>
#include <csignal>
#include <sys/types.h>
#include <unistd.h>

class InspectTab : public QWidget {
public:
    InspectTab(QWidget *parent = nullptr) : QWidget(parent) {
        auto *root = new QVBoxLayout(this);

        statusLabel = new QLabel("Inspector: starting...");
        root->addWidget(statusLabel);

        auto *row = new QHBoxLayout;
        auto *inspectBtn = new QPushButton("Inspect now");
        auto *corruptBtn = new QPushButton("Corrupt a radar record");
        auto *testBtn = new QPushButton("Send test flight");
        row->addWidget(inspectBtn);
        row->addWidget(corruptBtn);
        row->addWidget(testBtn);
        row->addStretch();
        root->addLayout(row);

        flightLabel = new QLabel("Merge progress: no flight yet");
        root->addWidget(flightLabel);
        bar = new QProgressBar;
        bar->setRange(0, 100);
        bar->setValue(0);
        root->addWidget(bar);

        hashLabel = new QLabel("Final hash: -");
        hashLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
        root->addWidget(hashLabel);

        root->addWidget(new QLabel("Leg checks (OK / Bad):"));
        table = new QTableWidget(0, 4);
        table->setHorizontalHeaderLabels({"Flight", "Leg", "Status", "File"});
        table->horizontalHeader()->setStretchLastSection(true);
    
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        root->addWidget(table, 2);

        root->addWidget(new QLabel("Inspector log:"));
        logBox = new QPlainTextEdit;
        logBox->setReadOnly(true);
        root->addWidget(logBox, 1);

        connect(inspectBtn, &QPushButton::clicked, this, [this] { inspectNow(); });
        connect(corruptBtn, &QPushButton::clicked, this, [this] { corruptOne(); });
        connect(testBtn, &QPushButton::clicked, this, [this] { sendTestFlight(); });

        proc = new QProcess(this);
        proc->setProcessChannelMode(QProcess::MergedChannels);
        proc->setWorkingDirectory(QDir::currentPath() + "/m3_inspector");
        connect(proc, &QProcess::readyReadStandardOutput, this, [this] { readOut(); });
        connect(proc, &QProcess::started, this, [this] {
            statusLabel->setText(QString("Inspector running (pid %1)").arg(proc->processId()));
        });
        connect(proc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
            statusLabel->setText("Could not start inspector. Run the GUI from the repo root and build m3_inspector first.");
        });
        proc->start("stdbuf", {"-oL", "./inspector"});
    }


    ~InspectTab() override {
        if (proc->state() == QProcess::Running) {
            ::kill((pid_t)proc->processId(), SIGINT);
            if (!proc->waitForFinished(3000)) proc->kill();
        }
    }

private:
    QLabel *statusLabel, *flightLabel, *hashLabel;
    QProgressBar *bar;
    QTableWidget *table;
    QPlainTextEdit *logBox;
    QProcess *proc;
    QMap<QString, int> rowOf;
    QMap<QString, QSet<int>> okLegs;
    QMap<QString, QString> pathOf;
    QString lastMerged;
    int testCount = 0;

    void log(const QString &s) { logBox->appendPlainText(s); }

    void readOut() {
        while (proc->canReadLine()) handle(QString::fromUtf8(proc->readLine()).trimmed());
    }

    void handle(const QString &line) {
        static const QRegularExpression legRe("^\\[inspector\\] (\\S+) leg (\\d+)/(\\d+) (OK|BAD) (\\S+)");
        static const QRegularExpression mergeRe("^\\[inspector\\] (\\S+) merged -> (\\S+)");
        static const QRegularExpression hashRe("^\\[inspector\\] final hash (\\w+)");

        auto m = legRe.match(line);
        if (m.hasMatch()) {
            onLeg(m.captured(1), m.captured(2).toInt(), m.captured(3).toInt(),
                  m.captured(4) == "OK", m.captured(5));
            return;
        }
        m = mergeRe.match(line);
        if (m.hasMatch()) {
            lastMerged = m.captured(1);
            okLegs.remove(lastMerged);
            flightLabel->setText("Merged: " + lastMerged + " -> " + m.captured(2));
            bar->setValue(100);
            log(line);
            return;
        }
        m = hashRe.match(line);
        if (m.hasMatch()) {
            hashLabel->setText(QString("Final hash (%1): %2").arg(lastMerged, m.captured(1)));
            log(line);
            return;
        }
        if (!line.isEmpty()) log(line);
    }

    void onLeg(const QString &fl, int leg, int n, bool ok, const QString &path) {
        QString key = fl + ":" + QString::number(leg);
        pathOf[key] = path;
        if (ok) okLegs[fl].insert(leg);
        else okLegs[fl].remove(leg);
        int r;
        if (rowOf.contains(key)) {
            r = rowOf[key];
        } else {
            r = table->rowCount();
            table->insertRow(r);
            rowOf[key] = r;
            table->setItem(r, 0, new QTableWidgetItem(fl));
            table->setItem(r, 1, new QTableWidgetItem(QString::number(leg)));
            table->setItem(r, 2, new QTableWidgetItem);
            table->setItem(r, 3, new QTableWidgetItem);
        }
   table->item(r, 2)->setText(ok ? "OK" : "BAD");
        table->item(r, 2)->setBackground(ok ? QColor("#2e9e4f") : QColor("#c93a3a"));
        table->item(r, 2)->setForeground(QColor("white"));
        table->item(r, 3)->setText(path);
        int done = okLegs[fl].size();
        flightLabel->setText(QString("Merge progress: %1 (%2/%3 legs verified)").arg(fl).arg(done).arg(n));
        bar->setValue(n > 0 ? done * 100 / n : 0);
        log(QString("%1 leg %2/%3 %4").arg(fl).arg(leg).arg(n).arg(ok ? "OK" : "BAD"));
    }

    void inspectNow() {
        if (proc->state() != QProcess::Running) { log("Inspector is not running."); return; }
        ::kill((pid_t)proc->processId(), SIGUSR1);
        log("Sent SIGUSR1 (inspect now).");
    }

    void corruptOne() {
        for (auto it = okLegs.begin(); it != okLegs.end(); ++it) {
            if (it.value().isEmpty()) continue;
            int leg = *it.value().begin();
            QString path = pathOf[it.key() + ":" + QString::number(leg)];
            QFile f(path);
            if (f.open(QIODevice::Append)) {
                f.write("tampered\n");
                f.close();
                log(QString("Corrupted %1 (%2 leg %3). Now click Inspect now.").arg(path, it.key()).arg(leg));
                return;
            }
        }
        log("No unmerged verified leg to corrupt. Click Send test flight first, then corrupt while it runs.");
    }

    void sendTestFlight() {
        QString name = QString("F%1").arg(200 + testCount++);
        QProcess::startDetached("./feeder.sh", {name, "5", "2"}, QDir::currentPath() + "/m3_inspector");
        log("Started test flight " + name + " (5 legs, 2 s apart).");
    }
};
