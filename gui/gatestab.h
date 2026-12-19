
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

class GatesTab : public QWidget {
    Q_OBJECT

public:
    explicit GatesTab(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        auto *mainLayout = new QVBoxLayout(this);

        mainLayout->addWidget(
            new QLabel(
                "<h2>Gates & Groundcrew Operations (Member 2)</h2>"
            )
        );

        statusLabel = new QLabel("Gates Status: IDLE");
        mainLayout->addWidget(statusLabel);

        gateBar = new QProgressBar(this);
        gateBar->setRange(0, 3);
        gateBar->setValue(0);
        gateBar->setFormat("Active Gates: %v / %m");
        mainLayout->addWidget(gateBar);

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

        jobTable->setEditTriggers(
            QAbstractItemView::NoEditTriggers
        );

        jobTable->setSelectionBehavior(
            QAbstractItemView::SelectRows
        );

        mainLayout->addWidget(jobTable);

        auto *btnLayout = new QHBoxLayout();

        startBtn = new QPushButton("Build & Start M2", this);
        stopBtn = new QPushButton("Stop M2", this);
        clearBtn = new QPushButton("Clear Log", this);

        stopBtn->setEnabled(false);

        btnLayout->addWidget(startBtn);
        btnLayout->addWidget(stopBtn);
        btnLayout->addWidget(clearBtn);

        mainLayout->addLayout(btnLayout);

        logBox = new QTextEdit(this);
        logBox->setReadOnly(true);
        logBox->setPlaceholderText(
            "Live M2 output will appear here..."
        );

        mainLayout->addWidget(logBox);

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
            item->setBackground(QColor(173, 216, 230));
        }
        else if (state == "COMPLETED") {
            item->setBackground(QColor(180, 240, 180));
        }
        else {
            item->setBackground(QColor(220, 220, 220));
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
