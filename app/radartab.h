// radartab.h - Module 1 GUI tab "Radar Legs" (Member 1, Mavia Chaudhary).
//
// Runs module1-242809/radar_engine as a child process, sends it commands on stdin
// (TRACK / HOLD / RESUME / DIVERT / RETRY / POLICY ...) and draws the "EV ..."
// events it prints: radar scope, route map, one progress card per leg, KPI cards,
// data-flow diagram of the FIFOs, the M6 and extra-feature experiment charts.
#pragma once

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QProcess>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QTextEdit>
#include <QTime>
#include <QTimer>
#include <QVBoxLayout>
#include <signal.h>

#include "radar_model.h"
#include "radar_widgets.h"

// ------------------------------------------------------------------ banner
class Banner : public QWidget {
    Q_OBJECT
public:
    explicit Banner(EngineModel *m, QWidget *parent = nullptr) : QWidget(parent), model(m) {
        setFixedHeight(56);
        startTimer(fxInterval());
    }
protected:
    void timerEvent(QTimerEvent *) override { update(); }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        double t = nowMs() / 4000.0;
        double off = (std::sin(t) + 1) * 0.5;
        QLinearGradient g(0, 0, width(), 0);
        g.setColorAt(0, QColor(8, 40, 74));
        g.setColorAt(qBound(0.2, off, 0.8), QColor(14, 70, 110));
        g.setColorAt(1, QColor(7, 19, 31));
        p.fillRect(rect(), g);
        p.setPen(QPen(QColor(0, 229, 255, 150), 2));
        p.drawLine(0, height() - 1, width(), height() - 1);

        // little radar logo
        QPointF c(34, height() / 2.0);
        p.setPen(QPen(QColor(0, 229, 255), 1.6));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(c, 16, 16);
        p.drawEllipse(c, 9, 9);
        double a = nowMs() / 420.0;
        p.setPen(QPen(QColor(120, 255, 210), 2));
        p.drawLine(c, c + QPointF(std::cos(a) * 16, std::sin(a) * 16));

        QFont tf = font(); tf.setPointSizeF(15); tf.setBold(true); tf.setLetterSpacing(QFont::AbsoluteSpacing, 1.4);
        p.setFont(tf);
        p.setPen(QColor(220, 240, 255));
        p.drawText(QPointF(62, 26), "M1 · RADAR TRACKING ENGINE");
        QFont sf = font(); sf.setPointSizeF(8.5);
        p.setFont(sf);
        p.setPen(QColor(140, 190, 225));
        p.drawText(QPointF(64, 44), "route legs tracked in parallel · fork+exec legtrack · FIFOs to M2 / M3 · process-group flight control");

        // status chips (right aligned)
        auto chip = [&](const QString &text, const QColor &col, double &x) {
            QFontMetrics fm(sf);
            double w = fm.horizontalAdvance(text) + 22;
            x -= w + 8;
            QRectF r(x, 15, w, 26);
            p.setPen(QPen(col, 1.4));
            p.setBrush(QColor(col.red(), col.green(), col.blue(), 35));
            p.drawRoundedRect(r, 13, 13);
            p.setPen(col);
            p.drawText(r, Qt::AlignCenter, text);
        };
        double x = width() - 8;
        double pulse = 0.5 + 0.5 * std::sin(nowMs() / 250.0);
        QColor on = model->online ? QColor(57, 255, 136) : QColor(255, 120, 120);
        chip(model->online ? "ENGINE ONLINE" : "ENGINE OFFLINE", on, x);
        chip(QString("POLICY %1").arg(model->policy == "RR" ? QString("RR %1 KB").arg(model->quantumKb) : "FCFS"), QColor(255, 200, 74), x);
        chip(QString("SPEED x%1").arg(model->speed, 0, 'f', 1), QColor(124, 200, 255), x);
        if (model->online && fxLevel() > 0) {
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(57, 255, 136, int(60 + 120 * pulse)));
            p.drawEllipse(QPointF(width() - 18, height() - 12), 3 + 2 * pulse, 3 + 2 * pulse);
        }
    }
private:
    EngineModel *model;
};

// ------------------------------------------------------------------ the tab
class RadarTab : public QWidget {
    Q_OBJECT
public:
    explicit RadarTab(QWidget *parent = nullptr) : QWidget(parent) {
        setObjectName("radarTab");
        QFont base = font();
        base.setPointSizeF(9);
        setFont(base);
        model = new EngineModel(this);
        setStyleSheet(qss());
        buildUi();
        wire();
        m1Dir = findM1Dir();
        loadCharts();

        animClock.start();
        tickTimer = startTimer(fxInterval());
        logInfo(m1Dir.isEmpty()
                    ? "module1-242809 not found - build it first (make -C module1-242809)"
                    : "M1 folder: " + m1Dir);
    }

    ~RadarTab() override { shutdown(); }

    // called when the application closes (SIGINT of the whole window): stop children, wait
    void shutdown() {
        if (stub && stub->state() != QProcess::NotRunning) {
            stub->terminate();
            stub->waitForFinished(1500);
        }
        if (engine && engine->state() != QProcess::NotRunning) {
            ::kill(pid_t(engine->processId()), SIGINT);
            if (!engine->waitForFinished(6000)) {
                engine->kill();
                engine->waitForFinished(1000);
            }
        }
    }

    void startDemo() {                     // used by --demo (screenshots, rehearsal)
        startEngine();
        QTimer::singleShot(900, this, [this] { startStub(false); });
        QTimer::singleShot(1500, this, [this] { send("TRACK FL901 8 64 2 CALL901"); });
        QTimer::singleShot(2400, this, [this] { send("TRACK FL902 6 48 1 CALL902"); });
        QTimer::singleShot(3400, this, [this] { send("TRACK FL903 5 48 3 CALL903"); });
    }
    void demoHold() { send("HOLD FL903"); }
    void demoKill() { kill9(); }

    EngineModel *engineModel() { return model; }
    void setBottomTab(int i) { if (i >= 0 && i < tabs->count()) tabs->setCurrentIndex(i); }
    void selectFlight(const QString &id) { selectFlightId(id); }

protected:
    void timerEvent(QTimerEvent *) override {
        double dt = animClock.restart() / 1000.0;
        if (dt > 0.2) dt = 0.2;
        model->animate(dt);
        gauge->setUsed(model->running(), MAX_PAR_GUI);
        if (++slow % 6 == 0) refreshCards();
        if (tableDirty && ++tableTick % 3 == 0) { refreshTable(); tableDirty = false; }
    }

private slots:
    void startEngine() {
        if (m1Dir.isEmpty()) m1Dir = findM1Dir();
        if (m1Dir.isEmpty()) {
            logLine("Cannot find radar_engine. Run:  make -C module1-242809", "err");
            return;
        }
        if (engine && engine->state() != QProcess::NotRunning) return;
        model->reset();
        engBuf.clear();
        if (!engine) {
            engine = new QProcess(this);
            engine->setProcessChannelMode(QProcess::SeparateChannels);
            connect(engine, &QProcess::readyReadStandardOutput, this, [this] { pump(engine, true); });
            connect(engine, &QProcess::readyReadStandardError, this, [this] { pump(engine, false); });
            connect(engine, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this,
                    [this](int code, QProcess::ExitStatus) {
                        model->online = false;
                        model->enginePid = 0;
                        logLine(QString("Radar engine exited (code %1)").arg(code), code == 0 ? "info" : "err");
                        updateButtons();
                        emit model->changed();
                    });
        }
        engine->setWorkingDirectory(m1Dir);
        engine->start(m1Dir + "/radar_engine", QStringList());
        if (!engine->waitForStarted(3000)) {
            logLine("radar_engine could not start", "err");
            return;
        }
        logLine("Starting radar_engine ...", "info");
        updateButtons();
    }

    void stopEngine() {
        if (!engine || engine->state() == QProcess::NotRunning) return;
        logLine("Ctrl+C: SIGINT sent to the radar engine", "warn");
        ::kill(pid_t(engine->processId()), SIGINT);
        QTimer::singleShot(6000, this, [this] {
            if (engine && engine->state() != QProcess::NotRunning) engine->kill();
        });
    }

    void trackFlight() {
        QString id = idEdit->text().trimmed().toUpper();
        if (id.isEmpty()) id = nextId();
        send(QString("TRACK %1 %2 %3 %4 CALL%5").arg(id).arg(legsSpin->value()).arg(bwSlider->value()).arg(prioBox->currentIndex() + 1).arg(id.mid(2)));
        idEdit->setText(nextId());
    }
    void demo8() {
        QString id = nextId();
        send(QString("TRACK %1 8 %2 2 CALL%3").arg(id).arg(bwSlider->value()).arg(id.mid(2)));
        idEdit->setText(nextId());
    }
    void group3() {
        for (int i = 0; i < 3; i++) {
            QString id = nextId();
            send(QString("TRACK %1 6 %2 2 CALL%3").arg(id).arg(bwSlider->value()).arg(id.mid(2)));
            idEdit->setText(nextId());
        }
    }
    void applyPolicy() {
        send(QString("POLICY %1 %2").arg(rrRadio->isChecked() ? "RR" : "FCFS").arg(quantumSpin->value()));
        send(QString("SPEED %1").arg(speedSlider->value() / 4.0, 0, 'f', 2));
    }
    void hold()      { if (!curFlight().isEmpty()) send("HOLD " + curFlight()); }
    void resume()    { if (!curFlight().isEmpty()) send("RESUME " + curFlight()); }
    void divert()    { if (!curFlight().isEmpty()) send("DIVERT " + curFlight()); }
    void retryLeg() {
        int l = board->selectedLeg();
        if (curFlight().isEmpty() || l < 0) { logLine("Click a leg card first, then Retry", "warn"); return; }
        send(QString("RETRY %1 %2").arg(curFlight()).arg(l));
    }
    void kill9() {
        int pid = model->firstRunningPid();
        if (pid <= 0) { logLine("No running legtrack child to kill", "warn"); return; }
        logLine(QString("kill -9 %1 (a running legtrack child)").arg(pid), "warn");
        ::kill(pid_t(pid), SIGKILL);
    }
    void startStub(bool corrupt) {
        if (m1Dir.isEmpty()) return;
        if (!stub) {
            stub = new QProcess(this);
            connect(stub, &QProcess::readyReadStandardOutput, this, [this] {
                const QString all = QString::fromLocal8Bit(stub->readAllStandardOutput());
                for (const QString &l : all.split('\n', QString::SkipEmptyParts)) model->applyStub(l.trimmed());
            });
            connect(stub, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this, [this](int, QProcess::ExitStatus) {
                flow->setStub(false);
                updateButtons();
            });
        }
        if (stub->state() != QProcess::NotRunning) { logLine("Stand-in inspector is already running", "info"); return; }
        QStringList a;
        a << "--feed" << m1Dir + "/radar_feed" << "--records" << m1Dir + "/records";
        if (corrupt) a << "--corrupt" << "2";
        stub->setWorkingDirectory(m1Dir);
        stub->start(m1Dir + "/tests/m3_stub_inspector", a);
        if (stub->waitForStarted(2000)) {
            flow->setStub(true);
            logLine(corrupt ? "M3 stand-in inspector started (it will corrupt leg 2 once)" : "M3 stand-in inspector started (test double, not the real M3)", "info");
        } else {
            logLine("stand-in inspector could not start (make -C module1-242809)", "err");
        }
        updateButtons();
    }
    void cycleFx() {
        fxLevel() = (fxLevel() + 2) % 3;     // 2 -> 1 -> 0 -> 2
        const char *names[] = {"Effects: LOW (VM)", "Effects: BALANCED", "Effects: MAX"};
        fxBtn->setText(names[fxLevel()]);
        killTimer(tickTimer);
        tickTimer = startTimer(fxInterval());
    }

private:
    static constexpr int MAX_PAR_GUI = 4;

    // ---------------------------------------------------------------- style
    QString qss() const {
        return R"(
QWidget#radarTab { background:#070d17; color:#cde1f0; }
QLabel { color:#cde1f0; }
QGroupBox { border:1px solid #1e3a5a; border-radius:9px; margin-top:16px; padding:16px 8px 8px 8px; font-weight:bold; color:#7cc8ff; background:#0a1524; }
QGroupBox::title { subcontrol-origin: margin; subcontrol-position: top left; left:12px; padding:0 6px; background:#070d17; }
QPushButton { background:qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 #19365a,stop:1 #10243b); border:1px solid #2a5580; border-radius:7px; padding:6px 10px; color:#cde1f0; }
QPushButton:hover { border-color:#00e5ff; color:#ffffff; }
QPushButton:pressed { background:#0c1d30; }
QPushButton:disabled { color:#4d6177; border-color:#1a2c42; background:#0b1624; }
QPushButton#primary { background:qlineargradient(x1:0,y1:0,x2:0,y2:1,stop:0 #00d4f0,stop:1 #0288d1); color:#02111b; font-weight:bold; border:none; }
QPushButton#primary:disabled { background:#16324a; color:#4d6177; }
QPushButton#danger { border-color:#a33a52; color:#ff8fa5; }
QPushButton#danger:hover { background:#3a1624; border-color:#ff4d6d; }
QPushButton#warn { border-color:#9a7a2a; color:#ffd36b; }
QLineEdit, QSpinBox, QComboBox { background:#0a1626; border:1px solid #24486e; border-radius:5px; padding:3px 6px; color:#e6f3ff; selection-background-color:#12456b; }
QComboBox QAbstractItemView { background:#0a1626; color:#e6f3ff; selection-background-color:#12456b; }
QSlider::groove:horizontal { height:6px; background:#12263d; border-radius:3px; }
QSlider::sub-page:horizontal { background:#00b8d4; border-radius:3px; }
QSlider::handle:horizontal { background:#00e5ff; width:14px; margin:-5px 0; border-radius:7px; }
QTableWidget { background:#0a1626; alternate-background-color:#0d1c30; gridline-color:#172c44; border:1px solid #1e3a5a; color:#cde1f0; selection-background-color:#12456b; selection-color:#ffffff; }
QHeaderView::section { background:#10243a; color:#7cc8ff; border:0; padding:5px; font-weight:bold; }
QTextEdit { background:#060c16; border:1px solid #1e3a5a; color:#cde1f0; font-family:monospace; }
QTabWidget::pane { border:1px solid #1e3a5a; top:-1px; }
QTabBar::tab { background:#0e1a2b; color:#8aa8c4; padding:7px 15px; border-top-left-radius:7px; border-top-right-radius:7px; margin-right:2px; }
QTabBar::tab:selected { background:#14304d; color:#00e5ff; }
QScrollArea { border:none; background:transparent; }
QScrollBar:vertical { background:#0a1524; width:10px; } QScrollBar::handle:vertical { background:#24486e; border-radius:5px; min-height:24px; }
QScrollBar:horizontal { background:#0a1524; height:10px; } QScrollBar::handle:horizontal { background:#24486e; border-radius:5px; min-width:24px; }
QScrollBar::add-line, QScrollBar::sub-line { width:0; height:0; }
QRadioButton, QCheckBox { color:#cde1f0; spacing:6px; }
QSplitter::handle { background:#10243a; }
)";
    }

    // ------------------------------------------------------------------ UI
    void buildUi() {
        auto *root = new QVBoxLayout(this);
        root->setContentsMargins(0, 0, 0, 0);
        root->setSpacing(0);
        banner = new Banner(model, this);
        root->addWidget(banner);

        auto *split = new QSplitter(Qt::Horizontal, this);
        split->setChildrenCollapsible(false);
        root->addWidget(split, 1);

        // ---------------- left control panel
        auto *scroll = new QScrollArea;
        scroll->setWidgetResizable(true);
        scroll->setMinimumWidth(335);
        scroll->setMaximumWidth(400);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        auto *left = new QWidget;
        auto *lv = new QVBoxLayout(left);
        lv->setContentsMargins(10, 10, 6, 10);
        lv->setSpacing(6);
        scroll->setWidget(left);
        split->addWidget(scroll);

        // engine
        auto *gEng = new QGroupBox("Radar engine");
        auto *eng = new QHBoxLayout(gEng);
        startBtn = new QPushButton("▶  Start");
        startBtn->setObjectName("primary");
        stopBtn = new QPushButton("■  Stop (Ctrl+C)");
        stopBtn->setObjectName("danger");
        eng->addWidget(startBtn);
        eng->addWidget(stopBtn);
        lv->addWidget(gEng);

        // track
        auto *gTrack = new QGroupBox("Track a flight");
        auto *tf = new QFormLayout(gTrack);
        idEdit = new QLineEdit("FL901");
        legsSpin = new QSpinBox; legsSpin->setRange(1, 64); legsSpin->setValue(8);
        bwSlider = new QSlider(Qt::Horizontal); bwSlider->setRange(8, 128); bwSlider->setValue(64);
        bwLabel = new QLabel("64 KB/s");
        auto *bwRow = new QHBoxLayout;
        bwRow->addWidget(bwSlider, 1);
        bwRow->addWidget(bwLabel);
        prioBox = new QComboBox; prioBox->addItems({"1 - emergency", "2 - normal", "3 - low"}); prioBox->setCurrentIndex(1);
        tf->addRow("Flight id", idEdit);
        tf->addRow("Route legs", legsSpin);
        tf->addRow("Bandwidth", bwRow);
        tf->addRow("Priority", prioBox);
        trackBtn = new QPushButton("Track flight");
        trackBtn->setObjectName("primary");
        tf->addRow(trackBtn);
        auto *quick = new QHBoxLayout;
        demoBtn = new QPushButton("8-leg test");
        groupBtn = new QPushButton("3 × 6 legs");
        quick->addWidget(demoBtn);
        quick->addWidget(groupBtn);
        tf->addRow(quick);
        lv->addWidget(gTrack);

        // policy
        auto *gPol = new QGroupBox("Dispatch policy (M6)");
        auto *pf = new QFormLayout(gPol);
        fcfsRadio = new QRadioButton("FCFS");
        rrRadio = new QRadioButton("Round Robin");
        fcfsRadio->setChecked(true);
        auto *rr = new QHBoxLayout;
        rr->addWidget(fcfsRadio);
        rr->addWidget(rrRadio);
        quantumSpin = new QSpinBox; quantumSpin->setRange(1, 16); quantumSpin->setValue(4); quantumSpin->setSuffix(" KB quantum");
        speedSlider = new QSlider(Qt::Horizontal); speedSlider->setRange(2, 80); speedSlider->setValue(4);
        speedLabel = new QLabel("x1.0");
        auto *sp = new QHBoxLayout;
        sp->addWidget(speedSlider, 1);
        sp->addWidget(speedLabel);
        applyBtn = new QPushButton("Apply");
        pf->addRow(rr);
        pf->addRow(quantumSpin);
        pf->addRow("Sim speed", sp);
        pf->addRow(applyBtn);
        lv->addWidget(gPol);

        // flight control (extra feature)
        auto *gCtl = new QGroupBox("Flight control (process group)");
        auto *cv = new QVBoxLayout(gCtl);
        selLabel = new QLabel("selected: -");
        selLabel->setStyleSheet("color:#00e5ff; font-weight:bold;");
        cv->addWidget(selLabel);
        auto *c1 = new QHBoxLayout;
        holdBtn = new QPushButton("Hold"); holdBtn->setObjectName("warn");
        resumeBtn = new QPushButton("Resume");
        divertBtn = new QPushButton("Divert"); divertBtn->setObjectName("danger");
        c1->addWidget(holdBtn); c1->addWidget(resumeBtn); c1->addWidget(divertBtn);
        cv->addLayout(c1);
        auto *c2 = new QHBoxLayout;
        holdAllBtn = new QPushButton("Hold all");
        resumeAllBtn = new QPushButton("Resume all");
        c2->addWidget(holdAllBtn); c2->addWidget(resumeAllBtn);
        cv->addLayout(c2);
        retryBtn = new QPushButton("Retry selected leg");
        cv->addWidget(retryBtn);
        lv->addWidget(gCtl);

        // test lab
        auto *gLab = new QGroupBox("Test lab");
        auto *lab = new QVBoxLayout(gLab);
        killBtn = new QPushButton("kill -9 a running leg");
        killBtn->setObjectName("danger");
        stubBtn = new QPushButton("Start M3 stand-in inspector");
        corruptChk = new QCheckBox("make it corrupt leg 2 once");
        lab->addWidget(killBtn);
        lab->addWidget(stubBtn);
        lab->addWidget(corruptChk);
        auto *note = new QLabel("The stand-in is a test double so that M1 can be shown before the real M3 inspector is plugged in.");
        note->setWordWrap(true);
        note->setStyleSheet("color:#6e8ca5; font-size:10px;");
        lab->addWidget(note);
        fxBtn = new QPushButton("Effects: MAX");
        lab->addWidget(fxBtn);
        lv->addWidget(gLab);
        lv->addStretch(1);

        // ---------------- right side
        auto *right = new QWidget;
        auto *rv = new QVBoxLayout(right);
        rv->setContentsMargins(6, 8, 10, 8);
        rv->setSpacing(8);
        split->addWidget(right);
        split->setStretchFactor(1, 1);

        auto *topRow = new QHBoxLayout;
        scope = new RadarScope(model);
        routes = new RouteMap(model);
        topRow->addWidget(scope, 4);
        topRow->addWidget(routes, 6);
        auto *topW = new QWidget;
        topW->setLayout(topRow);
        topRow->setContentsMargins(0, 0, 0, 0);
        topW->setMinimumHeight(250);
        topW->setMaximumHeight(330);
        rv->addWidget(topW, 3);

        auto *kpi = new QHBoxLayout;
        gauge = new TrackGauge;
        cDone = new StatCard("Legs finished", QColor(57, 255, 136));
        cFlights = new StatCard("Flights tracked", QColor(0, 229, 255));
        cFail = new StatCard("Leg failures", QColor(255, 77, 109));
        cWait = new StatCard("Avg leg wait", QColor(255, 200, 74));
        cHeld = new StatCard("Flights held", QColor(124, 200, 255));
        for (QWidget *w : QList<QWidget *>{gauge, cDone, cFlights, cFail, cWait, cHeld}) kpi->addWidget(w, 1);
        rv->addLayout(kpi);

        tabs = new QTabWidget;
        rv->addWidget(tabs, 4);

        // tab: legs
        auto *legsPage = new QSplitter(Qt::Horizontal);
        table = new QTableWidget(0, 6);
        table->setHorizontalHeaderLabels({"Flight", "Callsign", "Legs", "Done", "State", "Inspector"});
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
        table->horizontalHeader()->setStretchLastSection(true);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->setAlternatingRowColors(true);
        table->verticalHeader()->hide();
        table->setMinimumWidth(420);
        board = new LegBoard(model);
        auto *bscroll = new QScrollArea;
        bscroll->setWidgetResizable(true);
        bscroll->setWidget(board);
        legsPage->addWidget(table);
        legsPage->addWidget(bscroll);
        legsPage->setStretchFactor(1, 1);
        legsPage->setSizes({520, 760});
        tabs->addTab(legsPage, "Legs");

        log = new QTextEdit;
        log->setReadOnly(true);
        log->document()->setMaximumBlockCount(2500);
        tabs->addTab(log, "Event log");

        auto *m6Page = new QWidget;
        auto *m6 = new QHBoxLayout(m6Page);
        chartWait = new LineChart;
        chartFirst = new LineChart;
        m6->addWidget(chartWait);
        m6->addWidget(chartFirst);
        tabs->addTab(m6Page, "M6: FCFS vs Round Robin");

        auto *exPage = new QWidget;
        auto *ex = new QHBoxLayout(exPage);
        chartHold = new LineChart;
        chartSend = new LineChart;
        ex->addWidget(chartHold);
        ex->addWidget(chartSend);
        tabs->addTab(exPage, "Extra: killpg vs one by one");

        flow = new FlowDiagram(model);
        tabs->addTab(flow, "Module links (FIFOs)");
    }

    void wire() {
        connect(startBtn, &QPushButton::clicked, this, &RadarTab::startEngine);
        connect(stopBtn, &QPushButton::clicked, this, &RadarTab::stopEngine);
        connect(trackBtn, &QPushButton::clicked, this, &RadarTab::trackFlight);
        connect(demoBtn, &QPushButton::clicked, this, &RadarTab::demo8);
        connect(groupBtn, &QPushButton::clicked, this, &RadarTab::group3);
        connect(applyBtn, &QPushButton::clicked, this, &RadarTab::applyPolicy);
        connect(holdBtn, &QPushButton::clicked, this, &RadarTab::hold);
        connect(resumeBtn, &QPushButton::clicked, this, &RadarTab::resume);
        connect(divertBtn, &QPushButton::clicked, this, &RadarTab::divert);
        connect(holdAllBtn, &QPushButton::clicked, this, [this] { send("HOLDALL"); });
        connect(resumeAllBtn, &QPushButton::clicked, this, [this] { send("RESUMEALL"); });
        connect(retryBtn, &QPushButton::clicked, this, &RadarTab::retryLeg);
        connect(killBtn, &QPushButton::clicked, this, &RadarTab::kill9);
        connect(stubBtn, &QPushButton::clicked, this, [this] { startStub(corruptChk->isChecked()); });
        connect(fxBtn, &QPushButton::clicked, this, &RadarTab::cycleFx);
        connect(bwSlider, &QSlider::valueChanged, this, [this](int v) { bwLabel->setText(QString("%1 KB/s").arg(v)); });
        connect(speedSlider, &QSlider::valueChanged, this, [this](int v) { speedLabel->setText(QString("x%1").arg(v / 4.0, 0, 'f', 1)); });
        connect(table, &QTableWidget::itemSelectionChanged, this, [this] {
            int r = table->currentRow();
            if (r >= 0 && table->item(r, 0)) selectFlightId(table->item(r, 0)->text());
        });
        connect(model, &EngineModel::changed, this, [this] { tableDirty = true; updateButtons(); });
        connect(model, &EngineModel::logLine, this, [this](const QString &t, const QString &k) { logLine(t, k); });
        connect(model, &EngineModel::flightEvent, this, [this](const QString &id, const QString &kind) {
            if (kind == "admit" && curFlight().isEmpty()) selectFlightId(id);
            if (kind == "admit") selectFlightId(id);
        });
        connect(tabs, &QTabWidget::currentChanged, this, [this](int) {
            chartWait->replay(); chartFirst->replay(); chartHold->replay(); chartSend->replay();
        });
        updateButtons();
    }

    // ------------------------------------------------------------- helpers
    QString findM1Dir() const {
        QStringList cand;
        const QByteArray env = qgetenv("ATC_M1_DIR");
        if (!env.isEmpty()) cand << QString::fromLocal8Bit(env);
        const QString app = QCoreApplication::applicationDirPath();
        cand << app + "/../module1-242809" << app + "/module1-242809" << app + "/../../module1-242809"
             << QDir::currentPath() + "/module1-242809" << QDir::currentPath() << QDir::currentPath() + "/../module1-242809";
        for (const QString &c : cand)
            if (QFile::exists(c + "/radar_engine")) return QDir::cleanPath(QDir(c).absolutePath());
        return QString();
    }

    QString nextId() {
        static int n = 900;
        QString id;
        do { id = QString("FL%1").arg(++n); } while (model->flights.contains(id));
        return id;
    }
    QString curFlight() const { return board ? board->currentFlight() : QString(); }

    void selectFlightId(const QString &id) {
        board->setFlight(id);
        scope->setSelected(id);
        routes->setSelected(id);
        selLabel->setText("selected: " + id);
        for (int r = 0; r < table->rowCount(); r++)
            if (table->item(r, 0) && table->item(r, 0)->text() == id && table->currentRow() != r) {
                table->blockSignals(true);
                table->selectRow(r);
                table->blockSignals(false);
            }
    }

    void send(const QString &cmd) {
        if (!engine || engine->state() != QProcess::Running) {
            logLine("Engine is not running - press Start engine first", "warn");
            return;
        }
        engine->write((cmd + "\n").toUtf8());
        logLine("> " + cmd, "cmd");
    }

    void pump(QProcess *pr, bool isOut) {
        QByteArray data = isOut ? pr->readAllStandardOutput() : pr->readAllStandardError();
        QByteArray &buf = isOut ? engBuf : errBuf;
        buf.append(data);
        int nl;
        while ((nl = buf.indexOf('\n')) >= 0) {
            QString line = QString::fromLocal8Bit(buf.left(nl)).trimmed();
            buf.remove(0, nl + 1);
            if (isOut) model->applyLine(line);
            else if (!line.isEmpty()) logLine("stderr: " + line, "err");
        }
    }

    void updateButtons() {
        bool run = engine && engine->state() != QProcess::NotRunning;
        startBtn->setEnabled(!run);
        stopBtn->setEnabled(run);
        for (QPushButton *b : {trackBtn, demoBtn, groupBtn, applyBtn, holdBtn, resumeBtn, divertBtn, holdAllBtn, resumeAllBtn, retryBtn, killBtn})
            b->setEnabled(run);
        bool stubRun = stub && stub->state() != QProcess::NotRunning;
        stubBtn->setEnabled(!stubRun);
        stubBtn->setText(stubRun ? "M3 stand-in running" : "Start M3 stand-in inspector");
        if (idEdit && idEdit->text().isEmpty()) idEdit->setText("FL901");
    }

    void refreshCards() {
        int queued = 0;
        for (const FlightInfo &f : model->flights) queued += f.nlegs;
        cDone->setValue(model->legsDone, "", 0, QString("of %1 legs admitted").arg(queued));
        cFlights->setValue(model->flightsTracked, "", 0, QString("%1 admitted").arg(model->admitted));
        cFail->setValue(model->legFails, "", 0, QString("%1 re-queued").arg(model->requeues));
        cWait->setValue(model->lastAvgWait, " ms", 0, QString("%1 children forked").arg(model->slicesStarted));
        cHeld->setValue(model->heldFlights(), "", 0, "killpg SIGSTOP");
    }

    void refreshTable() {
        const QString keep = curFlight();
        table->setRowCount(model->order.size());
        for (int r = 0; r < model->order.size(); r++) {
            const FlightInfo &f = model->flights[model->order[r]];
            QStringList vals{f.id, f.callsign, QString::number(f.nlegs),
                             QString("%1 / %2").arg(f.doneLegs()).arg(f.nlegs), f.status(),
                             f.verdict.isEmpty() ? "-" : f.verdict};
            for (int c = 0; c < vals.size(); c++) {
                QTableWidgetItem *it = table->item(r, c);
                if (!it) { it = new QTableWidgetItem; table->setItem(r, c, it); }
                if (it->text() != vals[c]) it->setText(vals[c]);
                if (c == 4) {
                    QColor col = f.diverted ? stateColor("DIVERTED") : f.held ? stateColor("HELD")
                               : f.tracked ? stateColor("DONE") : f.aborted ? stateColor("FAILED") : stateColor("RUNNING");
                    it->setForeground(col);
                }
                if (c == 0) it->setForeground(flightColor(f.colorIndex));
            }
            if (f.id == keep && table->currentRow() != r) {
                table->blockSignals(true);
                table->selectRow(r);
                table->blockSignals(false);
            }
        }
    }

    void logInfo(const QString &t) { logLine(t, "info"); }
    void logLine(const QString &text, const QString &kind) {
        QString col = "#9fb6cc";
        if (kind == "ok") col = "#39ff88";
        else if (kind == "warn") col = "#ffc84a";
        else if (kind == "err") col = "#ff6b86";
        else if (kind == "ev") col = "#5f8aa8";
        else if (kind == "cmd") col = "#00e5ff";
        log->append(QString("<span style='color:#506a82'>%1</span> <span style='color:%2'>%3</span>")
                        .arg(QTime::currentTime().toString("HH:mm:ss.zzz"), col, text.toHtmlEscaped()));
    }

    // ------------------------------------------------------------- charts
    static QVector<QStringList> readCsv(const QString &path) {
        QVector<QStringList> rows;
        QFile f(path);
        if (!f.open(QIODevice::ReadOnly)) return rows;
        const QString all = QString::fromUtf8(f.readAll());
        for (const QString &l : all.split('\n', QString::SkipEmptyParts)) rows.append(l.trimmed().split(','));
        return rows;
    }

    void loadCharts() {
        QStringList dirs;
        if (!m1Dir.isEmpty()) dirs << m1Dir + "/../graphs";
        dirs << QDir::currentPath() + "/graphs" << QCoreApplication::applicationDirPath() + "/../graphs";
        QString g;
        for (const QString &d : dirs) if (QFile::exists(d + "/m6_m1_results.csv")) { g = QDir::cleanPath(d); break; }
        if (g.isEmpty()) {
            chartWait->setData("M6 - average leg waiting time", "legs per flight", "ms", {});
            chartFirst->setData("M6 - time until a leg first runs", "legs per flight", "ms", {});
            chartHold->setData("Hold a flight", "legs", "ms", {});
            chartSend->setData("Signalling cost", "legs", "ms", {});
            return;
        }
        auto m6 = readCsv(g + "/m6_m1_results.csv");
        Series fw{"FCFS", QColor(0, 229, 255), {}}, rw{"Round Robin (4 KB)", QColor(255, 105, 140), {}};
        Series ff{"FCFS", QColor(0, 229, 255), {}}, rf{"Round Robin (4 KB)", QColor(255, 105, 140), {}};
        for (int i = 1; i < m6.size(); i++) {
            if (m6[i].size() < 5) continue;
            double x = m6[i][0].toDouble();
            fw.pts << QPointF(x, m6[i][1].toDouble()); rw.pts << QPointF(x, m6[i][2].toDouble());
            ff.pts << QPointF(x, m6[i][3].toDouble()); rf.pts << QPointF(x, m6[i][4].toDouble());
        }
        chartWait->setData("M6: average leg waiting time", "legs per flight (2-32)", "waiting time (ms)", {fw, rw});
        chartWait->setNote("simulation of the engine's own dispatch rule, 4 radar tracks, fork+exec cost measured on this machine");
        chartFirst->setData("M6: time until a leg first runs", "legs per flight (2-32)", "response time (ms)", {ff, rf});
        auto pg = readCsv(g + "/extra_pgroup_results.csv");
        Series hg{"killpg(SIGSTOP)", QColor(57, 255, 136), {}}, ho{"kill() per child", QColor(255, 171, 64), {}};
        Series sg{"killpg(SIGSTOP)", QColor(57, 255, 136), {}}, so{"kill() per child", QColor(255, 171, 64), {}};
        for (int i = 1; i < pg.size(); i++) {
            if (pg[i].size() < 5) continue;
            double x = pg[i][0].toDouble();
            hg.pts << QPointF(x, pg[i][1].toDouble()); ho.pts << QPointF(x, pg[i][2].toDouble());
            sg.pts << QPointF(x, pg[i][3].toDouble()); so.pts << QPointF(x, pg[i][4].toDouble());
        }
        chartHold->setData("Hold a whole flight (until every child is stopped)", "legs per flight (4-64)", "time to hold (ms)", {hg, ho});
        chartSend->setData("Cost of the signalling calls alone", "legs per flight (4-64)", "time in kill calls (ms)", {sg, so});
    }

    // ----------------------------------------------------------- members
    EngineModel *model = nullptr;
    Banner *banner = nullptr;
    RadarScope *scope = nullptr;
    RouteMap *routes = nullptr;
    LegBoard *board = nullptr;
    FlowDiagram *flow = nullptr;
    TrackGauge *gauge = nullptr;
    StatCard *cDone = nullptr, *cFlights = nullptr, *cFail = nullptr, *cWait = nullptr, *cHeld = nullptr;
    LineChart *chartWait = nullptr, *chartFirst = nullptr, *chartHold = nullptr, *chartSend = nullptr;
    QTabWidget *tabs = nullptr;
    QTableWidget *table = nullptr;
    QTextEdit *log = nullptr;
    QPushButton *startBtn, *stopBtn, *trackBtn, *demoBtn, *groupBtn, *applyBtn, *holdBtn, *resumeBtn, *divertBtn;
    QPushButton *holdAllBtn, *resumeAllBtn, *retryBtn, *killBtn, *stubBtn, *fxBtn;
    QLineEdit *idEdit = nullptr;
    QSpinBox *legsSpin = nullptr, *quantumSpin = nullptr;
    QSlider *bwSlider = nullptr, *speedSlider = nullptr;
    QLabel *bwLabel = nullptr, *speedLabel = nullptr, *selLabel = nullptr;
    QComboBox *prioBox = nullptr;
    QRadioButton *fcfsRadio = nullptr, *rrRadio = nullptr;
    QCheckBox *corruptChk = nullptr;
    QProcess *engine = nullptr, *stub = nullptr;
    QByteArray engBuf, errBuf;
    QString m1Dir;
    QElapsedTimer animClock;
    int tickTimer = 0, slow = 0, tableTick = 0;
    bool tableDirty = false;
};
