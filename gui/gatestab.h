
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
#include <QDir>
#include <QFileInfo>
#include <QCoreApplication>
#include <QRegularExpression>
#include <QFrame>
#include <QAbstractItemView>
#include <QFont>
#include <QtGlobal>

class GatesTab : public QWidget {
    Q_OBJECT

public:
    explicit GatesTab(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        setObjectName("GatesTab");

        setStyleSheet(R"(
            QWidget#GatesTab {
                background-color: #0B1220;
                color: #E5E7EB;
                font-family: "Segoe UI", Arial;
                font-size: 13px;
            }

            QLabel {
                color: #E5E7EB;
            }

            QLabel#mainTitle {
                color: #F8FAFC;
                font-size: 25px;
                font-weight: bold;
            }

            QLabel#subtitle {
                color: #94A3B8;
                font-size: 12px;
            }

            QLabel#statusLabel {
                background-color: #172554;
                color: #60A5FA;
                border: 1px solid #1D4ED8;
                border-radius: 8px;
                padding: 10px;
                font-weight: bold;
            }

            QFrame#panel {
                background-color: #111C30;
                border: 1px solid #263650;
                border-radius: 12px;
            }

            QLabel#sectionTitle {
                color: #F8FAFC;
                font-size: 15px;
                font-weight: bold;
            }

            QProgressBar {
                background-color: #1E293B;
                color: #FFFFFF;
                border: none;
                border-radius: 7px;
                height: 25px;
                text-align: center;
                font-weight: bold;
            }

            QProgressBar::chunk {
                background-color: #2563EB;
                border-radius: 7px;
            }

            QTableWidget {
                background-color: #111C30;
                alternate-background-color: #16243A;
                color: #E2E8F0;
                border: 1px solid #263650;
                border-radius: 8px;
                gridline-color: #263650;
                selection-background-color: #1D4ED8;
                selection-color: white;
            }

            QHeaderView::section {
                background-color: #1E293B;
                color: #93C5FD;
                padding: 12px;
                border: none;
                border-bottom: 2px solid #2563EB;
                font-weight: bold;
            }

            QTableWidget::item {
                padding: 8px;
            }

            QPushButton {
                background-color: #1E293B;
                color: #E2E8F0;
                border: 1px solid #334155;
                border-radius: 8px;
                padding: 11px 18px;
                font-weight: bold;
            }

            QPushButton:hover {
                background-color: #334155;
                border: 1px solid #60A5FA;
            }

            QPushButton:disabled {
                background-color: #172033;
                color: #64748B;
                border: 1px solid #263650;
            }

            QPushButton#startBtn {
                background-color: #2563EB;
                color: white;
                border: none;
            }

            QPushButton#startBtn:hover {
                background-color: #1D4ED8;
            }

            QPushButton#stopBtn {
                background-color: #991B1B;
                color: white;
                border: none;
            }

            QPushButton#stopBtn:hover {
                background-color: #B91C1C;
            }

            QPushButton#clearBtn {
                background-color: #334155;
                color: #E2E8F0;
            }

            QTextEdit {
                background-color: #080F1D;
                color: #86EFAC;
                border: 1px solid #263650;
                border-radius: 8px;
                padding: 10px;
                font-family: Consolas, monospace;
                font-size: 12px;
            }
        )");

        auto *mainLayout = new QVBoxLayout(this);
        mainLayout->setContentsMargins(22, 20, 22, 20);
        mainLayout->setSpacing(16);

        // HEADER

        auto *headerLayout = new QHBoxLayout();

        auto *titleLayout = new QVBoxLayout();

        auto *title = new QLabel("GATES OPERATIONS");
        title->setObjectName("mainTitle");

        auto *subtitle = new QLabel(
            "AIRPORT CONTROL TOWER  /  MEMBER 02"
        );
        subtitle->setObjectName("subtitle");

        titleLayout->addWidget(title);
        titleLayout->addWidget(subtitle);

        headerLayout->addLayout(titleLayout);
        headerLayout->addStretch();

        auto *systemTag = new QLabel("M2  |  GROUND CONTROL");
        systemTag->setStyleSheet(
            "background:#172554;"
            "color:#93C5FD;"
            "border:1px solid #1D4ED8;"
            "border-radius:8px;"
            "padding:9px;"
            "font-weight:bold;"
        );

        headerLayout->addWidget(systemTag);

        mainLayout->addLayout(headerLayout);

        // STATUS PANEL

        auto *statusPanel = new QFrame(this);
        statusPanel->setObjectName("panel");

        auto *statusLayout = new QVBoxLayout(statusPanel);
        statusLayout->setContentsMargins(16, 14, 16, 14);
        statusLayout->setSpacing(10);

        auto *statusHeading = new QLabel("SYSTEM STATUS");
        statusHeading->setObjectName("sectionTitle");

        statusLabel = new QLabel("Gates Status: IDLE");
        statusLabel->setObjectName("statusLabel");

        statusLayout->addWidget(statusHeading);
        statusLayout->addWidget(statusLabel);

        mainLayout->addWidget(statusPanel);

        // GATE CAPACITY PANEL

        auto *gatePanel = new QFrame(this);
        gatePanel->setObjectName("panel");

        auto *gateLayout = new QVBoxLayout(gatePanel);
        gateLayout->setContentsMargins(16, 14, 16, 14);
        gateLayout->setSpacing(10);

        auto *gateHeading = new QLabel("GATE CAPACITY");
        gateHeading->setObjectName("sectionTitle");

        gateBar = new QProgressBar(this);
        gateBar->setRange(0, 3);
        gateBar->setValue(0);
        gateBar->setFormat("Active Gates: %v / %m");

        gateLayout->addWidget(gateHeading);
        gateLayout->addWidget(gateBar);

        mainLayout->addWidget(gatePanel);

        // FLIGHT TABLE PANEL

        auto *tablePanel = new QFrame(this);
        tablePanel->setObjectName("panel");

        auto *tableLayout = new QVBoxLayout(tablePanel);
        tableLayout->setContentsMargins(16, 14, 16, 14);
        tableLayout->setSpacing(12);

        auto *tableHeading = new QLabel("FLIGHT OPERATIONS");
        tableHeading->setObjectName("sectionTitle");

        jobTable = new QTableWidget(0, 4, this);

        jobTable->setHorizontalHeaderLabels({
            "Flight ID",
            "Task",
            "Duration",
            "State"
        });

        jobTable->horizontalHeader()->setSectionResizeMode(
            QHeaderView::Stretch
        );

        jobTable->verticalHeader()->setVisible(false);

        jobTable->setEditTriggers(
            QAbstractItemView::NoEditTriggers
        );

        jobTable->setSelectionBehavior(
            QAbstractItemView::SelectRows
        );

        jobTable->setAlternatingRowColors(true);
        jobTable->setShowGrid(false);
        jobTable->setMinimumHeight(190);

        tableLayout->addWidget(tableHeading);
        tableLayout->addWidget(jobTable);

        mainLayout->addWidget(tablePanel);

        // CONTROL BUTTONS

        auto *buttonPanel = new QFrame(this);
        buttonPanel->setObjectName("panel");

        auto *btnLayout = new QHBoxLayout(buttonPanel);
        btnLayout->setContentsMargins(14, 14, 14, 14);
        btnLayout->setSpacing(10);

        startBtn = new QPushButton("BUILD & START M2", this);
        stopBtn = new QPushButton("STOP M2", this);
        clearBtn = new QPushButton("CLEAR LOG", this);

        startBtn->setObjectName("startBtn");
        stopBtn->setObjectName("stopBtn");
        clearBtn->setObjectName("clearBtn");

        stopBtn->setEnabled(false);

        btnLayout->addWidget(startBtn);
        btnLayout->addWidget(stopBtn);
        btnLayout->addWidget(clearBtn);

        mainLayout->addWidget(buttonPanel);

        // LIVE LOG PANEL

        auto *logPanel = new QFrame(this);
        logPanel->setObjectName("panel");

        auto *logLayout = new QVBoxLayout(logPanel);
        logLayout->setContentsMargins(16, 14, 16, 14);
        logLayout->setSpacing(10);

        auto *logHeading = new QLabel("LIVE ACTIVITY LOG");
        logHeading->setObjectName("sectionTitle");

        logBox = new QTextEdit(this);
        logBox->setReadOnly(true);
        logBox->setMinimumHeight(130);

        logBox->setPlaceholderText(
            "Waiting for M2 operations..."
        );

        logLayout->addWidget(logHeading);
        logLayout->addWidget(logBox);

        mainLayout->addWidget(logPanel);

        // PROCESS SETUP

        buildProc = new QProcess(this);
        runProc = new QProcess(this);

        connect(
            startBtn, &QPushButton::clicked,
            this, &GatesTab::startBuild
        );

        connect(
            stopBtn, &QPushButton::clicked,
            this, &GatesTab::stopOps
        );

        connect(
            clearBtn, &QPushButton::clicked,
            logBox, &QTextEdit::clear
        );

        connect(
            buildProc, &QProcess::readyReadStandardOutput,
            this, &GatesTab::readBuildOutput
        );

        connect(
            buildProc, &QProcess::readyReadStandardError,
            this, &GatesTab::readBuildOutput
        );

        connect(
            buildProc,
            QOverload<int, QProcess::ExitStatus>::of(
                &QProcess::finished
            ),
            this, &GatesTab::buildFinished
        );

        connect(
            runProc, &QProcess::readyReadStandardOutput,
            this, &GatesTab::readRunOutput
        );

        connect(
            runProc, &QProcess::readyReadStandardError,
            this, &GatesTab::readRunOutput
        );

        connect(
            runProc,
            QOverload<int, QProcess::ExitStatus>::of(
                &QProcess::finished
            ),
            this, &GatesTab::runFinished
        );
    }

private slots:

    void startBuild()
    {
        if (buildProc->state() != QProcess::NotRunning ||
            runProc->state() != QProcess::NotRunning) {
            logBox->append("M2 is already running or building.");
            return;
        }

        QString root = findProjectRoot();

        if (root.isEmpty()) {
            logBox->append("ERROR: Project root not found.");
            return;
        }

        QString m2Dir = root + "/m2_gates";

        if (!QFileInfo::exists(m2Dir + "/ops_manager.c") ||
            !QFileInfo::exists(m2Dir + "/arrival_queue.c") ||
            !QFileInfo::exists(m2Dir + "/arrival_queue.h")) {

            logBox->append(
                "ERROR: Required M2 files are missing."
            );

            return;
        }

        resetTable();

        outputBuffer.clear();

        logBox->append("--- Building M2 module ---");

        buildProc->setWorkingDirectory(m2Dir);

        QStringList args;

        args << "-Wall"
             << "-Wextra"
             << "-pthread"
             << "ops_manager.c"
             << "arrival_queue.c"
             << "-o"
             << "ops_manager";

        startBtn->setEnabled(false);
        statusLabel->setText("Gates Status: BUILDING");

        buildProc->start("gcc", args);

        if (!buildProc->waitForStarted(3000)) {
            logBox->append("ERROR: GCC could not start.");
            startBtn->setEnabled(true);
            statusLabel->setText("Gates Status: ERROR");
        }
    }

    void buildFinished(int exitCode, QProcess::ExitStatus)
    {
        readBuildOutput();

        if (exitCode != 0) {
            logBox->append("ERROR: M2 compilation failed.");
            startBtn->setEnabled(true);
            statusLabel->setText("Gates Status: BUILD ERROR");
            return;
        }

        logBox->append("M2 compilation successful.");

        QString root = findProjectRoot();

        if (root.isEmpty()) {
            logBox->append("ERROR: Project directory unavailable.");
            startBtn->setEnabled(true);
            return;
        }

        QString m2Dir = root + "/m2_gates";

        runProc->setWorkingDirectory(m2Dir);

        outputBuffer.clear();

        logBox->append("--- Starting M2 GUI mode ---");

        statusLabel->setText("Gates Status: STARTING");

        runProc->start("./ops_manager", {"--gui"});

        if (!runProc->waitForStarted(3000)) {
            logBox->append("ERROR: Could not start ops_manager.");
            startBtn->setEnabled(true);
            statusLabel->setText("Gates Status: ERROR");
            return;
        }

        startBtn->setEnabled(false);
        stopBtn->setEnabled(true);
        statusLabel->setText("Gates Status: RUNNING");
    }

    void stopOps()
    {
        if (runProc->state() == QProcess::Running) {
            logBox->append("--- Sending SIGTERM to M2 ---");

            runProc->terminate();

            stopBtn->setEnabled(false);
        }
    }

    void readBuildOutput()
    {
        QByteArray data =
            buildProc->readAllStandardOutput() +
            buildProc->readAllStandardError();

        QString output = QString::fromLocal8Bit(data);

        if (!output.trimmed().isEmpty())
            logBox->append(output);
    }

    void readRunOutput()
    {
        QByteArray data =
            runProc->readAllStandardOutput() +
            runProc->readAllStandardError();

        outputBuffer += QString::fromLocal8Bit(data);

        int newlineIndex;

        while ((newlineIndex = outputBuffer.indexOf('\n')) != -1) {

            QString line = outputBuffer.left(newlineIndex);

            outputBuffer.remove(0, newlineIndex + 1);

            if (line.trimmed().isEmpty())
                continue;

            logBox->append(line);

            parseLine(line);
        }
    }

    void runFinished(int exitCode, QProcess::ExitStatus)
    {
        readRunOutput();

        if (!outputBuffer.trimmed().isEmpty()) {
            logBox->append(outputBuffer);
            parseLine(outputBuffer);
            outputBuffer.clear();
        }

        logBox->append(
            QString("--- M2 stopped (exit code %1) ---")
                .arg(exitCode)
        );

        statusLabel->setText("Gates Status: IDLE");
        gateBar->setValue(0);

        startBtn->setEnabled(true);
        stopBtn->setEnabled(false);
    }

private:

    QLabel *statusLabel = nullptr;

    QProgressBar *gateBar = nullptr;
    QTableWidget *jobTable = nullptr;

    QPushButton *startBtn = nullptr;
    QPushButton *stopBtn = nullptr;
    QPushButton *clearBtn = nullptr;

    QTextEdit *logBox = nullptr;

    QProcess *buildProc = nullptr;
    QProcess *runProc = nullptr;

    QString outputBuffer;

    QString findProjectRoot()
    {
        QDir dir(QCoreApplication::applicationDirPath());

        for (int i = 0; i < 8; i++) {

            if (dir.exists("m2_gates/ops_manager.c"))
                return dir.absolutePath();

            if (!dir.cdUp())
                break;
        }

        dir = QDir::current();

        for (int i = 0; i < 8; i++) {

            if (dir.exists("m2_gates/ops_manager.c"))
                return dir.absolutePath();

            if (!dir.cdUp())
                break;
        }

        return QString();
    }

    void resetTable()
    {
        jobTable->setRowCount(0);
        gateBar->setValue(0);
    }

    void updateState(
        const QString &id,
        const QString &state
    )
    {
        int row = -1;

        for (int i = 0; i < jobTable->rowCount(); i++) {

            if (jobTable->item(i, 0) &&
                jobTable->item(i, 0)->text() == id) {

                row = i;
                break;
            }
        }

        if (row == -1) {

            row = jobTable->rowCount();

            jobTable->insertRow(row);

            jobTable->setItem(
                row, 0, new QTableWidgetItem(id)
            );

            jobTable->setItem(
                row, 1, new QTableWidgetItem("Flight")
            );

            jobTable->setItem(
                row, 2, new QTableWidgetItem("-")
            );

            jobTable->setItem(
                row, 3, new QTableWidgetItem()
            );
        }

        QTableWidgetItem *item = jobTable->item(row, 3);

        item->setText(state);

        if (state == "ACTIVE") {
            item->setForeground(QColor("#60A5FA"));
            item->setBackground(QColor("#172554"));
        }
        else if (state == "COMPLETED") {
            item->setForeground(QColor("#86EFAC"));
            item->setBackground(QColor("#14352B"));
        }
        else {
            item->setForeground(QColor("#CBD5E1"));
            item->setBackground(QColor("#263449"));
        }
    }

    void parseLine(const QString &line)
    {
        QRegularExpression startRe(
            R"(GUI:STARTED\s+(\S+))"
        );

        QRegularExpression doneRe(
            R"(GUI:COMPLETED\s+(\S+))"
        );

        QRegularExpression activeRe(
            R"(GUI:ACTIVE\s+(\d+))"
        );

        auto started = startRe.match(line);
        auto completed = doneRe.match(line);
        auto active = activeRe.match(line);

        if (started.hasMatch()) {
            updateState(
                started.captured(1),
                "ACTIVE"
            );
        }

        if (completed.hasMatch()) {
            updateState(
                completed.captured(1),
                "COMPLETED"
            );
        }

        if (active.hasMatch()) {

            int count = active.captured(1).toInt();

            gateBar->setValue(qMin(count, 3));

            statusLabel->setText(
                QString("Gates Status: %1/3 in use")
                    .arg(count)
            );
        }
    }
};
