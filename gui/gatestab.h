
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
#include <QTimer>
#include <QSet>

class GatesTab : public QWidget {
    Q_OBJECT

public:
    explicit GatesTab(QWidget *parent = nullptr)
        : QWidget(parent)
    {
        auto *mainLayout = new QVBoxLayout(this);

        mainLayout->addWidget(
            new QLabel("<h2>Gates & Groundcrew Operations (Member 2)</h2>")
        );

        statusLabel = new QLabel("Gates Status: IDLE (0/3 in use)");
        mainLayout->addWidget(statusLabel);

        gateBar = new QProgressBar(this);
        gateBar->setRange(0, 3);
        gateBar->setValue(0);
        gateBar->setFormat("Active Gates: %v / %m");
        mainLayout->addWidget(gateBar);

        jobTable = new QTableWidget(0, 4, this);
        jobTable->setHorizontalHeaderLabels(
            {"Flight ID", "Task", "Duration", "State"}
        );
        jobTable->horizontalHeader()->setSectionResizeMode(
            QHeaderView::Stretch
        );
        jobTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
        jobTable->setSelectionBehavior(QAbstractItemView::SelectRows);

        mainLayout->addWidget(jobTable);

        auto *btnLayout = new QHBoxLayout();

        startBtn = new QPushButton("Build & Start M2", this);
        stopBtn = new QPushButton("Stop (SIGINT)", this);
        clearBtn = new QPushButton("Clear Log", this);

        stopBtn->setEnabled(false);

        btnLayout->addWidget(startBtn);
        btnLayout->addWidget(stopBtn);
        btnLayout->addWidget(clearBtn);

        mainLayout->addLayout(btnLayout);

        logBox = new QTextEdit(this);
        logBox->setReadOnly(true);
        logBox->setPlaceholderText("M2 output will appear here...");
        mainLayout->addWidget(logBox);

        buildProc = new QProcess(this);
        proc = new QProcess(this);

        connect(startBtn, &QPushButton::clicked,
                this, &GatesTab::buildAndStart);

        connect(stopBtn, &QPushButton::clicked,
                this, &GatesTab::stopOps);

        connect(clearBtn, &QPushButton::clicked,
                logBox, &QTextEdit::clear);

        connect(buildProc, &QProcess::readyReadStandardOutput,
                this, &GatesTab::readBuildOutput);

        connect(buildProc, &QProcess::readyReadStandardError,
                this, &GatesTab::readBuildOutput);

        connect(buildProc,
                QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                this, &GatesTab::buildFinished);

        connect(proc, &QProcess::readyReadStandardOutput,
                this, &GatesTab::readOutput);

        connect(proc, &QProcess::readyReadStandardError,
                this, &GatesTab::readOutput);

        connect(proc,
                QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                this, &GatesTab::onFinished);
    }

private slots:

    void buildAndStart()
    {
        QString root = findProjectRoot();

        if (root.isEmpty()) {
            logBox->append("ERROR: Project root not found.");
            return;
        }

        QString m2Dir = root + "/m2_gates";

        if (!QFileInfo::exists(m2Dir + "/ops_manager.c") ||
            !QFileInfo::exists(m2Dir + "/arrival_queue.c")) {
            logBox->append("ERROR: Required M2 source files missing.");
            return;
        }

        logBox->append("--- Compiling M2 ---");

        startBtn->setEnabled(false);

        buildProc->setWorkingDirectory(m2Dir);

        buildProc->start("gcc", {
            "-Wall",
            "-Wextra",
            "-pthread",
            "ops_manager.c",
            "arrival_queue.c",
            "-o",
            "ops_manager"
        });

    }

    void buildFinished(int exitCode, QProcess::ExitStatus)
    {
        if (exitCode != 0) {
            logBox->append("ERROR: M2 compilation failed.");
            startBtn->setEnabled(true);
            return;
        }

        logBox->append("M2 compiled successfully.");

        QString root = findProjectRoot();
        QString m2Dir = root + "/m2_gates";

        proc->setWorkingDirectory(m2Dir);

        resetTable();

        logBox->append("--- Starting ops_manager ---");

        proc->start("./ops_manager");

        if (!proc->waitForStarted(3000)) {
            logBox->append("ERROR: Could not start ops_manager.");
            startBtn->setEnabled(true);
            return;
        }

        startBtn->setEnabled(false);
        stopBtn->setEnabled(true);
        statusLabel->setText("Gates Status: RUNNING");
    }

    void stopOps()
    {
        if (proc->state() == QProcess::Running) {
            logBox->append("--- Sending stop signal ---");
            proc->terminate();
        }
    }

    void readBuildOutput()
    {
        logBox->append(
            QString::fromLocal8Bit(
                buildProc->readAllStandardOutput()
            )
        );

        logBox->append(
            QString::fromLocal8Bit(
                buildProc->readAllStandardError()
            )
        );
    }

    void readOutput()
    {
        QByteArray data =
            proc->readAllStandardOutput() +
            proc->readAllStandardError();

        QString output = QString::fromLocal8Bit(data);

        for (const QString &line : output.split('\n')) {
            if (line.trimmed().isEmpty())
                continue;

            logBox->append(line);
            parseLine(line);
        }
    }

    void onFinished(int exitCode, QProcess::ExitStatus)
    {
        logBox->append(
            QString("--- ops_manager exited: %1 ---").arg(exitCode)
        );

        statusLabel->setText("Gates Status: IDLE");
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

    QProcess *buildProc;
    QProcess *proc;

    QString findProjectRoot()
    {
        QDir dir(QCoreApplication::applicationDirPath());

        for (int i = 0; i < 6; i++) {
            if (dir.exists("m2_gates/ops_manager.c"))
                return dir.absolutePath();

            if (!dir.cdUp())
                break;
        }

        dir = QDir::current();

        for (int i = 0; i < 6; i++) {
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

    void updateState(const QString &id, const QString &state)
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

            jobTable->setItem(row, 0, new QTableWidgetItem(id));
            jobTable->setItem(row, 1, new QTableWidgetItem("Flight"));
            jobTable->setItem(row, 2, new QTableWidgetItem("-"));
            jobTable->setItem(row, 3, new QTableWidgetItem(state));
        }

        QTableWidgetItem *item = jobTable->item(row, 3);
        item->setText(state);

        if (state == "ACTIVE")
            item->setBackground(QColor(173, 216, 230));
        else if (state == "COMPLETED")
            item->setBackground(QColor(180, 240, 180));
        else
            item->setBackground(QColor(220, 220, 220));
    }

    void parseLine(const QString &line)
    {
        QRegularExpression flightRe(R"((FL\d+))");

        QRegularExpression activeRe(
            R"(active gates in use:\s*(\d+))",
            QRegularExpression::CaseInsensitiveOption
        );

        QRegularExpression completedRe(
            R"((FL\d+).*completed)",
            QRegularExpression::CaseInsensitiveOption
        );

        QRegularExpression startedRe(
            R"((FL\d+).*started)",
            QRegularExpression::CaseInsensitiveOption
        );

        auto completed = completedRe.match(line);
        auto started = startedRe.match(line);
        auto active = activeRe.match(line);

        if (started.hasMatch())
            updateState(started.captured(1), "ACTIVE");

        if (completed.hasMatch())
            updateState(completed.captured(1), "COMPLETED");

        if (active.hasMatch()) {
            int used = active.captured(1).toInt();

            gateBar->setValue(qMin(used, 3));

            statusLabel->setText(
                QString("Gates Status: %1/3 in use").arg(used)
            );
        }
    }
};
