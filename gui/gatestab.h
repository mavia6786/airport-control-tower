#pragma once

#include <QWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QHeaderView>
#include <QProgressBar>
#include <QTextEdit>
#include <QProcess>
#include <QColor>
#include <QCoreApplication>
#include <QDir>
#include <QStringList>
#include <QRegularExpression>
#include <signal.h>

class GatesTab : public QWidget {
    Q_OBJECT
public:
    explicit GatesTab(QWidget *parent = nullptr) : QWidget(parent) {
        auto *mainLayout = new QVBoxLayout(this);

        mainLayout->addWidget(new QLabel("<h2>Gates & Groundcrew Operations (Member 2)</h2>"));

        statusLabel = new QLabel("Gates Status: <b>IDLE (0/2 in use)</b>");
        mainLayout->addWidget(statusLabel);

        gateBar = new QProgressBar(this);
        gateBar->setRange(0, 2);
        gateBar->setValue(0);
        gateBar->setFormat("Active Gates: %v / %m");
        mainLayout->addWidget(gateBar);

        jobTable = new QTableWidget(3, 4, this);
        jobTable->setHorizontalHeaderLabels({"Flight ID", "Task", "Duration", "State"});
        jobTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        jobTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
        jobTable->setSelectionBehavior(QAbstractItemView::SelectRows);

        addRow(0, "FL101", "FUEL", "3 sec", "WAITING");
        addRow(1, "FL202", "BAGGAGE", "4 sec", "WAITING");
        addRow(2, "FL303", "BOARDING", "2 sec", "WAITING");
        mainLayout->addWidget(jobTable);

        auto *btnLayout = new QHBoxLayout();
        startBtn = new QPushButton("Start Ops Manager", this);
        stopBtn  = new QPushButton("Stop (SIGINT)", this);
        clearBtn = new QPushButton("Clear Log", this);
        stopBtn->setEnabled(false);

        btnLayout->addWidget(startBtn);
        btnLayout->addWidget(stopBtn);
        btnLayout->addWidget(clearBtn);
        mainLayout->addLayout(btnLayout);

        logBox = new QTextEdit(this);
        logBox->setReadOnly(true);
        logBox->setPlaceholderText("Live output from m2_gates/ops_manager will appear here...");
        mainLayout->addWidget(logBox);

        proc = new QProcess(this);

        connect(startBtn, &QPushButton::clicked, this, &GatesTab::startOps);
        connect(stopBtn, &QPushButton::clicked, this, &GatesTab::stopOps);
        connect(clearBtn, &QPushButton::clicked, logBox, &QTextEdit::clear);
        connect(proc, &QProcess::readyReadStandardOutput, this, &GatesTab::readOutput);
        connect(proc, &QProcess::readyReadStandardError, this, &GatesTab::readOutput);
        connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                this, &GatesTab::onFinished);
    }

private slots:
    void startOps() {
        resetTable();
        logBox->append("--- Starting m2_gates/ops_manager ---");
        gateBar->setValue(0);
        statusLabel->setText("Gates Status: <b>RUNNING</b>");

        QString workDir = QDir::cleanPath(QCoreApplication::applicationDirPath() + "/../m2_gates");
        if (!QDir(workDir).exists("ops_manager")) {
            workDir = QDir::cleanPath(QDir::currentPath() + "/m2_gates");
        }
        proc->setWorkingDirectory(workDir);
        proc->start("./ops_manager");

        if (!proc->waitForStarted(2000)) {
            logBox->append("ERROR: Could not start ./ops_manager in " + workDir);
            statusLabel->setText("Gates Status: <b>ERROR</b>");
            return;
        }
        startBtn->setEnabled(false);
        stopBtn->setEnabled(true);
    }

    void stopOps() {
        if (proc->state() == QProcess::Running) {
            logBox->append("--- Sending SIGINT to ops_manager ---");
            kill(static_cast<pid_t>(proc->processId()), SIGINT);
        }
    }

    void readOutput() {
        QByteArray data = proc->readAllStandardOutput() + proc->readAllStandardError();
        QString text = QString::fromLocal8Bit(data);
        for (const QString &line : text.split('\n', QString::SkipEmptyParts)) {
            logBox->append(line);
            parseLine(line);
        }
    }

    void onFinished(int exitCode, QProcess::ExitStatus) {
        logBox->append(QString("--- ops_manager exited (code %1) ---").arg(exitCode));
        statusLabel->setText("Gates Status: <b>IDLE (0/2 in use)</b>");
        gateBar->setValue(0);
        startBtn->setEnabled(true);
        stopBtn->setEnabled(false);
    }

private:
    QLabel *statusLabel;
    QProgressBar *gateBar;
    QTableWidget *jobTable;
    QPushButton *startBtn;
    QPushButton *stopBtn;
    QPushButton *clearBtn;
    QTextEdit *logBox;
    QProcess *proc;

    void addRow(int r, const QString &id, const QString &task,
                const QString &dur, const QString &state) {
        jobTable->setItem(r, 0, new QTableWidgetItem(id));
        jobTable->setItem(r, 1, new QTableWidgetItem(task));
        jobTable->setItem(r, 2, new QTableWidgetItem(dur));
        auto *st = new QTableWidgetItem(state);
        st->setBackground(QColor(220, 220, 220));
        jobTable->setItem(r, 3, st);
    }

    void resetTable() {
        const QString ids[3] = {"FL101", "FL202", "FL303"};
        for (int i = 0; i < 3; i++) updateState(ids[i], "WAITING");
    }

    void updateState(const QString &id, const QString &state) {
        for (int r = 0; r < jobTable->rowCount(); r++) {
            if (jobTable->item(r, 0)->text() == id) {
                auto *item = jobTable->item(r, 3);
                item->setText(state);
                if (state == "ACTIVE")         item->setBackground(QColor(173, 216, 230));
                else if (state == "COMPLETED") item->setBackground(QColor(180, 240, 180));
                else                           item->setBackground(QColor(220, 220, 220));
                break;
            }
        }
    }

    void parseLine(const QString &line) {
        QRegularExpression startRe(R"(started\s+(FL\d+)\s+\(\w+\)\s+on\s+gate)");
        QRegularExpression doneRe(R"((FL\d+):\w+\s+completed)");
        QRegularExpression timerRe(R"(active gates in use:\s+(\d+)/(\d+))");

        auto m1 = startRe.match(line);
        if (m1.hasMatch()) updateState(m1.captured(1), "ACTIVE");

        auto m2 = doneRe.match(line);
        if (m2.hasMatch()) updateState(m2.captured(1), "COMPLETED");

        auto m3 = timerRe.match(line);
        if (m3.hasMatch()) {
            int used = m3.captured(1).toInt();
            gateBar->setValue(used);
            statusLabel->setText(QString("Gates Status: <b>%1/2 in use</b>").arg(used));
        }
    }
};
