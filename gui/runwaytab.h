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

class RunwayTab : public QWidget {
    Q_OBJECT
public:
    explicit RunwayTab(QWidget *parent = nullptr) : QWidget(parent) {
        auto *mainLayout = new QVBoxLayout(this);

        // Header
        auto *title = new QLabel("<h2>Runway Control Tower (Member 1 - Mavia)</h2>");
        mainLayout->addWidget(title);

        statusLabel = new QLabel("Runway Status: <b>IDLE</b>");
        mainLayout->addWidget(statusLabel);

        // Progress Bar
        runwayProgress = new QProgressBar(this);
        runwayProgress->setRange(0, 100);
        runwayProgress->setValue(0);
        runwayProgress->setFormat("Runway Progress: %p%");
        mainLayout->addWidget(runwayProgress);

        // Flight Table
        flightTable = new QTableWidget(3, 4, this);
        flightTable->setHorizontalHeaderLabels({"Flight ID", "Type", "Priority", "State"});
        flightTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        flightTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
        flightTable->setSelectionBehavior(QAbstractItemView::SelectRows);

        addFlightRow(0, "FL101", "ARRIVAL", "2 (High)", "WAITING");
        addFlightRow(1, "FL202", "DEPARTURE", "3 (Normal)", "WAITING");
        addFlightRow(2, "FL303", "ARRIVAL", "1 (Emergency)", "WAITING");
        mainLayout->addWidget(flightTable);

        // Buttons
        auto *btnLayout = new QHBoxLayout();
        startBtn = new QPushButton("Start Runway Controller", this);
        stopBtn = new QPushButton("Stop (SIGINT)", this);
        clearBtn = new QPushButton("Clear Log", this);
        stopBtn->setEnabled(false);

        btnLayout->addWidget(startBtn);
        btnLayout->addWidget(stopBtn);
        btnLayout->addWidget(clearBtn);
        mainLayout->addLayout(btnLayout);

        // Live Log Area
        logBox = new QTextEdit(this);
        logBox->setReadOnly(true);
        logBox->setPlaceholderText("Live output from m1_runway/controller will appear here...");
        mainLayout->addWidget(logBox);

        // Process to run C controller
        proc = new QProcess(this);

        connect(startBtn, &QPushButton::clicked, this, &RunwayTab::startController);
        connect(stopBtn, &QPushButton::clicked, this, &RunwayTab::stopController);
        connect(clearBtn, &QPushButton::clicked, logBox, &QTextEdit::clear);

        connect(proc, &QProcess::readyReadStandardOutput, this, &RunwayTab::readOutput);
        connect(proc, &QProcess::readyReadStandardError, this, &RunwayTab::readOutput);
        connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                this, &RunwayTab::onFinished);
    }

private slots:
    void startController() {
        resetTable();
        logBox->append("--- Starting m1_runway/controller ---");
        runwayProgress->setValue(0);
        statusLabel->setText("Runway Status: <b>RUNNING</b>");

        // Locate m1_runway directory relative to build/atc_gui
        QString workDir = QDir::cleanPath(QCoreApplication::applicationDirPath() + "/../m1_runway");
        if (!QDir(workDir).exists("controller")) {
            workDir = QDir::cleanPath(QDir::currentPath() + "/m1_runway");
        }

        proc->setWorkingDirectory(workDir);
        proc->start("./controller");

        if (!proc->waitForStarted(2000)) {
            logBox->append("ERROR: Could not start ./controller in " + workDir);
            statusLabel->setText("Runway Status: <b>ERROR</b>");
            return;
        }
        startBtn->setEnabled(false);
        stopBtn->setEnabled(true);
    }

    void stopController() {
        if (proc->state() == QProcess::Running) {
            logBox->append("--- Sending SIGINT to controller ---");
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
        logBox->append(QString("--- Controller exited (code %1) ---").arg(exitCode));
        statusLabel->setText("Runway Status: <b>IDLE</b>");
        startBtn->setEnabled(true);
        stopBtn->setEnabled(false);
        runwayProgress->setValue(100);
    }

private:
    QLabel *statusLabel;
    QProgressBar *runwayProgress;
    QTableWidget *flightTable;
    QPushButton *startBtn;
    QPushButton *stopBtn;
    QPushButton *clearBtn;
    QTextEdit *logBox;
    QProcess *proc;

    void addFlightRow(int row, const QString &id, const QString &type,
                      const QString &prio, const QString &state) {
        flightTable->setItem(row, 0, new QTableWidgetItem(id));
        flightTable->setItem(row, 1, new QTableWidgetItem(type));
        flightTable->setItem(row, 2, new QTableWidgetItem(prio));
        auto *stateItem = new QTableWidgetItem(state);
        stateItem->setBackground(QColor(220, 220, 220));
        flightTable->setItem(row, 3, stateItem);
    }

    void resetTable() {
        const QString ids[3] = {"FL101", "FL202", "FL303"};
        for (int i = 0; i < 3; i++) {
            updateFlightState(ids[i], "WAITING");
        }
    }

    void updateFlightState(const QString &id, const QString &state) {
        for (int r = 0; r < flightTable->rowCount(); r++) {
            if (flightTable->item(r, 0)->text() == id) {
                auto *item = flightTable->item(r, 3);
                item->setText(state);
                if (state == "APPROACH") {
                    item->setBackground(QColor(255, 243, 176));   // yellow
                    runwayProgress->setValue(33);
                } else if (state == "ON_RUNWAY") {
                    item->setBackground(QColor(173, 216, 230));   // blue
                    runwayProgress->setValue(66);
                } else if (state == "CLEARED") {
                    item->setBackground(QColor(180, 240, 180));   // green
                    runwayProgress->setValue(100);
                } else {
                    item->setBackground(QColor(220, 220, 220));   // gray
                }
                break;
            }
        }
    }

    void parseLine(const QString &line) {
        // Matches: [reader] got: FL101 ARRIVAL APPROACH
        QRegularExpression re(R"(\[reader\]\s+got:\s+(FL\d+)\s+\w+\s+(\w+))");
        auto match = re.match(line);
        if (match.hasMatch()) {
            QString id = match.captured(1);
            QString state = match.captured(2);
            updateFlightState(id, state);
            statusLabel->setText(QString("Runway Status: <b>%1 → %2</b>").arg(id, state));
        }
    }
};
