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
#include <QPainter>
#include <QTimer>
#include <QPolygonF>
#include <QCoreApplication>
#include <QDir>
#include <QStringList>
#include <QRegularExpression>
#include <QtMath>
#include <signal.h>

// Custom Animated Runway & Radar Widget
class RunwayCanvas : public QWidget {
    Q_OBJECT
public:
    struct Plane {
        QString id;
        QString state; // WAITING, APPROACH, ON_RUNWAY, CLEARED
        float x;       // 0.0 -> 1.0
        float y;       // lane offset
        QColor color;
    };

    explicit RunwayCanvas(QWidget *parent = nullptr) : QWidget(parent), sweepAngle(0) {
        setMinimumHeight(180);
        planes = {
            {"FL303", "WAITING", 0.05f, 0.25f, QColor(255, 105, 180)},
            {"FL101", "WAITING", 0.05f, 0.50f, QColor(255, 215, 0)},
            {"FL202", "WAITING", 0.05f, 0.75f, QColor(0, 229, 255)}
        };

        auto *animTimer = new QTimer(this);
        connect(animTimer, &QTimer::timeout, this, [this]() {
            sweepAngle = (sweepAngle + 3) % 360;
            for (auto &p : planes) {
                float targetX = 0.08f;
                if (p.state == "APPROACH")       targetX = 0.30f;
                else if (p.state == "ON_RUNWAY") targetX = 0.60f;
                else if (p.state == "CLEARED")   targetX = 0.92f;
                float speed = 0.04f; // FL202 Normal
                if (p.id == "FL303")      speed = 0.18f; // Emergency (fastest)
                else if (p.id == "FL101") speed = 0.09f; // High (medium)
                p.x += (targetX - p.x) * speed;
            }
            update();
        });
        animTimer->start(40); // ~25 FPS smooth animation
    }

    void setPlaneState(const QString &id, const QString &state) {
        for (auto &p : planes) {
            if (p.id == id) {
                p.state = state;
                break;
            }
        }
        update();
    }

    void resetPlanes() {
        for (auto &p : planes) {
            p.state = "WAITING";
            p.x = 0.05f;
        }
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter g(this);
        g.setRenderHint(QPainter::Antialiasing);

        int w = width();
        int h = height();

        // Dark ATC Radar Background
        g.fillRect(rect(), QColor(12, 22, 34));

        // Subtle Radar Grid
        g.setPen(QPen(QColor(25, 65, 90), 1, Qt::DotLine));
        for (int gx = 0; gx < w; gx += 40) g.drawLine(gx, 0, gx, h);
        for (int gy = 0; gy < h; gy += 40) g.drawLine(0, gy, w, gy);

        // Radar Sweep Circle (right corner)
        int cx = w / 2, cy = h / 2;
        int rad = qMin(w, h) / 2 - 8;
        g.setPen(QPen(QColor(0, 180, 120, 90), 1));
        g.drawEllipse(QPoint(cx, cy), rad, rad);
        g.drawEllipse(QPoint(cx, cy), rad / 2, rad / 2);

        double r = qDegreesToRadians(double(sweepAngle));
        g.setPen(QPen(QColor(0, 255, 140, 140), 2));
        g.drawLine(cx, cy, cx + int(rad * qCos(r)), cy + int(rad * qSin(r)));

        // Runway Strip
        int ry = h / 2 - 28;
        int rh = 56;
        g.fillRect(int(w * 0.22), ry, int(w * 0.56), rh, QColor(45, 52, 60));
        g.setPen(QPen(Qt::white, 2));
        g.drawRect(int(w * 0.22), ry, int(w * 0.56), rh);

        // Dashed Centerline
        g.setPen(QPen(QColor(240, 240, 240), 2, Qt::DashLine));
        g.drawLine(int(w * 0.24), h / 2, int(w * 0.76), h / 2);

        // Runway Label
        g.setPen(QColor(200, 220, 240));
        g.setFont(QFont("Monospace", 10, QFont::Bold));
        g.drawText(int(w * 0.23), ry + 16, "RWY 27L");
        g.drawText(int(w * 0.70), ry + 16, "09R");

        // Edge Lights
        for (int lx = int(w * 0.23); lx <= int(w * 0.77); lx += 28) {
            bool on = ((lx / 28) + (sweepAngle / 30)) % 2 == 0;
            g.setBrush(on ? QColor(0, 255, 120) : QColor(0, 90, 50));
            g.setPen(Qt::NoPen);
            g.drawEllipse(QPoint(lx, ry - 5), 3, 3);
            g.drawEllipse(QPoint(lx, ry + rh + 5), 3, 3);
        }

        // Draw Airplanes
        for (const auto &p : planes) {
            float px = p.x * w;
            float py = (p.state == "ON_RUNWAY") ? (h / 2.0f) : (p.y * h);

            g.save();
            g.translate(px, py);

            // Airplane Silhouette
            g.setBrush(p.color);
            g.setPen(QPen(Qt::black, 1));
            QPolygonF shape;
            shape << QPointF(16, 0)    // nose
                  << QPointF(2, -4)
                  << QPointF(-6, -16)  // left wing
                  << QPointF(-10, -16)
                  << QPointF(-4, -4)
                  << QPointF(-14, -4)
                  << QPointF(-18, -9)  // tail
                  << QPointF(-20, -9)
                  << QPointF(-17, 0)
                  << QPointF(-20, 9)
                  << QPointF(-18, 9)
                  << QPointF(-14, 4)
                  << QPointF(-4, 4)
                  << QPointF(-10, 16)  // right wing
                  << QPointF(-6, 16)
                  << QPointF(2, 4);
            g.drawPolygon(shape);
            g.restore();

            // Flight Callsign Tag
            g.setPen(Qt::white);
            g.setFont(QFont("Monospace", 8, QFont::Bold));
            g.drawText(int(px) - 18, int(py) - 20, p.id + " [" + p.state + "]");
        }
    }

private:
    int sweepAngle;
    QVector<Plane> planes;
};

class RunwayTab : public QWidget {
    Q_OBJECT
public:
    explicit RunwayTab(QWidget *parent = nullptr) : QWidget(parent) {
        auto *mainLayout = new QVBoxLayout(this);

        mainLayout->addWidget(new QLabel("<h2>Runway Control Tower — Live Radar (Member 1 - Mavia)</h2>"));

        statusLabel = new QLabel("Runway Status: <b>IDLE</b>");
        mainLayout->addWidget(statusLabel);

        // Live Animated Radar & Planes
        canvas = new RunwayCanvas(this);
        mainLayout->addWidget(canvas);

        runwayProgress = new QProgressBar(this);
        runwayProgress->setRange(0, 100);
        runwayProgress->setValue(0);
        runwayProgress->setFormat("Runway Progress: %p%");
        mainLayout->addWidget(runwayProgress);

        flightTable = new QTableWidget(3, 4, this);
        flightTable->setHorizontalHeaderLabels({"Flight ID", "Type", "Priority", "State"});
        flightTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        flightTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
        flightTable->setSelectionBehavior(QAbstractItemView::SelectRows);
        flightTable->setMaximumHeight(130);

        addFlightRow(0, "FL303", "ARRIVAL", "1 (Emergency)", "WAITING");
        addFlightRow(1, "FL101", "ARRIVAL", "2 (High)", "WAITING");
        addFlightRow(2, "FL202", "DEPARTURE", "3 (Normal)", "WAITING");
        mainLayout->addWidget(flightTable);

        auto *btnLayout = new QHBoxLayout();
        startBtn = new QPushButton("Start Runway Controller", this);
        stopBtn  = new QPushButton("Stop (SIGINT)", this);
        clearBtn = new QPushButton("Clear Log", this);
        stopBtn->setEnabled(false);

        btnLayout->addWidget(startBtn);
        btnLayout->addWidget(stopBtn);
        btnLayout->addWidget(clearBtn);
        mainLayout->addLayout(btnLayout);

        logBox = new QTextEdit(this);
        logBox->setReadOnly(true);
        logBox->setMaximumHeight(120);
        logBox->setPlaceholderText("Live output from m1_runway/controller will appear here...");
        mainLayout->addWidget(logBox);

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
        canvas->resetPlanes();
        logBox->append("--- Starting m1_runway/controller ---");
        runwayProgress->setValue(0);
        statusLabel->setText("Runway Status: <b>RUNNING</b>");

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
    RunwayCanvas *canvas;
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
        const QString ids[3] = {"FL303", "FL101", "FL202"};
        for (int i = 0; i < 3; i++) updateFlightState(ids[i], "WAITING");
    }

    void updateFlightState(const QString &id, const QString &state) {
        canvas->setPlaneState(id, state);
        for (int r = 0; r < flightTable->rowCount(); r++) {
            if (flightTable->item(r, 0)->text() == id) {
                auto *item = flightTable->item(r, 3);
                item->setText(state);
                if (state == "APPROACH") {
                    item->setBackground(QColor(255, 243, 176));
                    runwayProgress->setValue(33);
                } else if (state == "ON_RUNWAY") {
                    item->setBackground(QColor(173, 216, 230));
                    runwayProgress->setValue(66);
                } else if (state == "CLEARED") {
                    item->setBackground(QColor(180, 240, 180));
                    runwayProgress->setValue(100);
                } else {
                    item->setBackground(QColor(220, 220, 220));
                }
                break;
            }
        }
    }

    void parseLine(const QString &line) {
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
