// radar_model.h - Module 1 GUI: data model fed by the "EV ..." lines of radar_engine.
//
// The engine prints one line per event on stdout (see module1-242809/radar_engine.c).
// EngineModel parses them, keeps the flight / leg table that every widget draws,
// and emits small signals so the visual effects can react to single events.
#pragma once

#include <QColor>
#include <QDateTime>
#include <QtMath>
#include <QMap>
#include <QObject>
#include <QStringList>
#include <QVector>

struct LegInfo {
    QString state = "QUEUED";   // QUEUED RUNNING DONE FAILED DIVERTED (engine states)
    double  prog  = 0.0;        // target 0..1 from the engine
    double  shown = 0.0;        // animated value the widgets draw
    int     slices = 0;
    int     pid = 0;
    int     attempts = 0;
    qint64  flashUntil = 0;     // ms timestamp: success glow
    qint64  failUntil = 0;      // ms timestamp: red shake
};

struct FlightInfo {
    QString id, callsign;
    int  nlegs = 0, prio = 2, bw = 32;
    bool held = false, diverted = false, tracked = false, aborted = false;
    QString verdict;            // text from the inspector stand-in (merged / bad leg)
    double avgWaitMs = 0, elapsedMs = 0;
    int  colorIndex = 0;
    qint64 clearedAt = 0;
    QVector<LegInfo> legs;

    int doneLegs() const {
        int n = 0;
        for (const LegInfo &l : legs) if (l.state == "DONE") n++;
        return n;
    }
    double progress() const {
        if (legs.isEmpty()) return 0;
        double s = 0;
        for (const LegInfo &l : legs) s += (l.state == "DONE") ? 1.0 : l.prog;
        return s / legs.size();
    }
    QString status() const {
        if (diverted) return "DIVERTED";
        if (aborted)  return "ABORTED";
        if (held)     return "HELD";
        if (tracked)  return "TRACKED";
        return "TRACKING";
    }
};

inline QString legDisplayState(const FlightInfo &f, const LegInfo &l)
{
    if (l.state == "DONE") return "DONE";
    if (f.diverted) return "DIVERTED";
    if (f.held && (l.state == "RUNNING" || l.state == "QUEUED")) return "HELD";
    return l.state;
}

inline QColor stateColor(const QString &s)
{
    if (s == "RUNNING")  return QColor(0, 229, 255);
    if (s == "DONE")     return QColor(57, 255, 136);
    if (s == "FAILED")   return QColor(255, 77, 109);
    if (s == "HELD")     return QColor(124, 200, 255);
    if (s == "DIVERTED") return QColor(179, 136, 255);
    return QColor(255, 200, 74);   // QUEUED
}

inline QColor flightColor(int i)
{
    static const QColor pal[] = {
        QColor(0, 229, 255), QColor(255, 171, 64), QColor(124, 255, 160),
        QColor(255, 105, 180), QColor(200, 160, 255), QColor(255, 235, 59)
    };
    return pal[((i % 6) + 6) % 6];
}

class EngineModel : public QObject {
    Q_OBJECT
public:
    explicit EngineModel(QObject *parent = nullptr) : QObject(parent) {}

    QMap<QString, FlightInfo> flights;
    QStringList order;
    QString policy = "FCFS";
    int quantumKb = 4;
    double speed = 1.0;
    bool online = false;
    int enginePid = 0;
    // counters
    int admitted = 0, legsDone = 0, legFails = 0, requeues = 0, flightsTracked = 0;
    int msgFlights = 0, msgLegdone = 0, msgRetry = 0, slicesStarted = 0;
    double lastAvgWait = 0;

    void reset() {
        flights.clear();
        order.clear();
        admitted = legsDone = legFails = requeues = flightsTracked = 0;
        msgFlights = msgLegdone = msgRetry = slicesStarted = 0;
        lastAvgWait = 0;
        emit changed();
    }

    int running() const {
        int n = 0;
        for (const FlightInfo &f : flights)
            for (const LegInfo &l : f.legs) if (l.state == "RUNNING") n++;
        return n;
    }
    int heldFlights() const {
        int n = 0;
        for (const FlightInfo &f : flights) if (f.held && !f.diverted) n++;
        return n;
    }
    int firstRunningPid() const {
        for (const FlightInfo &f : flights)
            for (const LegInfo &l : f.legs) if (l.state == "RUNNING" && l.pid > 0) return l.pid;
        return 0;
    }

    // advance the animated values; returns true while something is still moving
    bool animate(double dt) {
        bool moving = false;
        for (auto it = flights.begin(); it != flights.end(); ++it)
            for (LegInfo &l : it.value().legs) {
                double target = (l.state == "DONE") ? 1.0 : l.prog;
                double d = target - l.shown;
                if (d > 0.0005 || d < -0.0005) {
                    double k = 1.0 - qPow(0.0001, dt);          // smooth ease, frame-rate independent
                    l.shown += d * k;
                    moving = true;
                } else {
                    l.shown = target;
                }
            }
        return moving;
    }

    void applyLine(const QString &line);
    void applyStub(const QString &line);

signals:
    void changed();
    void legEvent(const QString &flight, int leg, const QString &kind);   // start done fail requeue retry
    void flightEvent(const QString &flight, const QString &kind);         // admit tracked hold resume divert abort
    void packet(const QString &channel);                                  // flights legdone retry
    void logLine(const QString &text, const QString &kind);               // kind: info ok warn err ev

private:
    FlightInfo *fl(const QString &id) {
        auto it = flights.find(id);
        return it == flights.end() ? nullptr : &it.value();
    }
    LegInfo *lg(const QString &id, int leg) {
        FlightInfo *f = fl(id);
        if (!f || leg < 0 || leg >= f->legs.size()) return nullptr;
        return &f->legs[leg];
    }
};

inline void EngineModel::applyLine(const QString &raw)
{
    if (!raw.startsWith("EV ")) {
        if (!raw.trimmed().isEmpty()) emit logLine(raw, "info");
        return;
    }
    const QStringList t = raw.mid(3).split(' ', QString::SkipEmptyParts);
    if (t.isEmpty()) return;
    const QString k = t[0];
    auto num = [&](int i) { return i < t.size() ? t[i].toLongLong() : 0LL; };
    auto str = [&](int i) { return i < t.size() ? t[i] : QString(); };

    if (k == "READY") {
        online = true;
        enginePid = int(num(1));
        policy = str(2);
        quantumKb = int(num(3));
        speed = str(4).toDouble();
        emit logLine(QString("Radar engine online (pid %1, %2, speed x%3)").arg(enginePid).arg(policy).arg(speed), "ok");
    } else if (k == "ADMIT") {
        FlightInfo f;
        f.id = str(1);
        f.callsign = str(2);
        f.nlegs = int(num(3));
        f.prio = int(num(4));
        f.bw = int(num(5));
        f.legs.resize(f.nlegs);
        if (!flights.contains(f.id)) order << f.id;
        f.colorIndex = order.indexOf(f.id);
        flights[f.id] = f;
        admitted++;
        const QString src = str(8);
        if (src == "fifo") { msgFlights++; emit packet("flights"); }
        emit logLine(QString("Flight %1 admitted: %2 legs, %3 KB/s share, priority %4 (%5)")
                         .arg(f.id).arg(f.nlegs).arg(f.bw).arg(f.prio)
                         .arg(src == "fifo" ? "from M2 over atc_flights" : "from the GUI"), "ok");
        emit flightEvent(f.id, "admit");
    } else if (k == "LEG_QUEUE") {
        // already created by ADMIT
    } else if (k == "LEG_START") {
        if (LegInfo *l = lg(str(1), int(num(2)))) {
            l->state = "RUNNING";
            l->pid = int(num(3));
            l->slices++;
            slicesStarted++;
            emit legEvent(str(1), int(num(2)), "start");
        }
        emit logLine(QString("%1 leg %2: legtrack pid %3 started (offset %4, slice %5 B, waited %6 ms)")
                         .arg(str(1)).arg(num(2)).arg(num(3)).arg(num(4)).arg(num(5)).arg(num(6)), "ev");
    } else if (k == "LEG_PROGRESS") {
        if (LegInfo *l = lg(str(1), int(num(2)))) {
            double len = num(4) > 0 ? double(num(4)) : 1.0;
            l->prog = qBound(0.0, double(num(3)) / len, 1.0);
        }
    } else if (k == "LEG_SLICE") {
        if (LegInfo *l = lg(str(1), int(num(2)))) {
            l->state = "QUEUED";
            l->pid = 0;
            double len = num(4) > 0 ? double(num(4)) : 1.0;
            l->prog = qBound(0.0, double(num(3)) / len, 1.0);
        }
    } else if (k == "LEG_DONE") {
        if (LegInfo *l = lg(str(1), int(num(2)))) {
            l->state = "DONE";
            l->pid = 0;
            l->prog = 1.0;
            l->flashUntil = QDateTime::currentMSecsSinceEpoch() + 900;
        }
        legsDone++;
        msgLegdone++;
        emit packet("legdone");
        emit legEvent(str(1), int(num(2)), "done");
        emit logLine(QString("%1 leg %2 finished -> sent on atc_legdone (sha256 %3...)")
                         .arg(str(1)).arg(num(2)).arg(str(3).left(12)), "ok");
    } else if (k == "LEG_FAIL") {
        if (LegInfo *l = lg(str(1), int(num(2)))) {
            l->state = "FAILED";
            l->pid = 0;
            l->failUntil = QDateTime::currentMSecsSinceEpoch() + 900;
        }
        legFails++;
        emit legEvent(str(1), int(num(2)), "fail");
        emit logLine(QString("%1 leg %2 FAILED (%3) - SIGCHLD handler reaped it").arg(str(1)).arg(num(2)).arg(str(3)), "err");
    } else if (k == "LEG_REQUEUE") {
        if (LegInfo *l = lg(str(1), int(num(2)))) {
            l->state = "QUEUED";
            l->attempts = int(num(3));
            l->prog = 0;
        }
        requeues++;
        emit legEvent(str(1), int(num(2)), "requeue");
        emit logLine(QString("%1 leg %2 re-queued (attempt %3, resume at byte %4)").arg(str(1)).arg(num(2)).arg(num(3)).arg(num(4)), "warn");
    } else if (k == "LEG_ABORT") {
        if (LegInfo *l = lg(str(1), int(num(2)))) l->state = "FAILED";
        if (FlightInfo *f = fl(str(1))) f->aborted = true;
        emit flightEvent(str(1), "abort");
        emit logLine(QString("%1 leg %2 gave up after repeated failures").arg(str(1)).arg(num(2)), "err");
    } else if (k == "LEG_RETRY") {
        if (LegInfo *l = lg(str(1), int(num(2)))) {
            l->state = "QUEUED";
            l->prog = 0;
            l->shown = 0;
            l->pid = 0;
        }
        if (FlightInfo *f = fl(str(1))) { f->tracked = false; f->aborted = false; f->verdict.clear(); }
        if (str(3) == "m3") { msgRetry++; emit packet("retry"); }
        emit legEvent(str(1), int(num(2)), "retry");
        emit logLine(QString("%1 leg %2 re-track requested by %3").arg(str(1)).arg(num(2)).arg(str(3) == "m3" ? "M3 (atc_retry)" : "the GUI"), "warn");
    } else if (k == "LEG_DIVERTED") {
        if (LegInfo *l = lg(str(1), int(num(2)))) { l->state = "DIVERTED"; l->pid = 0; }
    } else if (k == "FLIGHT_TRACKED") {
        if (FlightInfo *f = fl(str(1))) {
            f->tracked = true;
            f->avgWaitMs = double(num(3));
            f->elapsedMs = double(num(4));
            f->clearedAt = QDateTime::currentMSecsSinceEpoch();
        }
        flightsTracked++;
        lastAvgWait = double(num(3));
        emit flightEvent(str(1), "tracked");
        emit logLine(QString("Flight %1: all %2 legs tracked in %3 ms (average leg wait %4 ms)")
                         .arg(str(1)).arg(num(2)).arg(num(4)).arg(num(3)), "ok");
    } else if (k == "HOLD") {
        if (FlightInfo *f = fl(str(1))) f->held = true;
        emit flightEvent(str(1), "hold");
        emit logLine(QString("%1 HELD: killpg(SIGSTOP) took %2 ms").arg(str(1)).arg(str(2)), "warn");
    } else if (k == "RESUME") {
        if (FlightInfo *f = fl(str(1))) f->held = false;
        emit flightEvent(str(1), "resume");
        emit logLine(QString("%1 RESUMED: killpg(SIGCONT)").arg(str(1)), "ok");
    } else if (k == "DIVERT") {
        if (FlightInfo *f = fl(str(1))) { f->diverted = true; f->held = false; }
        emit flightEvent(str(1), "divert");
        emit logLine(QString("%1 DIVERTED: killpg(SIGTERM), temp legs deleted").arg(str(1)), "err");
    } else if (k == "POLICY") {
        policy = str(1);
        quantumKb = int(num(2));
        emit logLine(QString("Dispatch policy: %1 (quantum %2 KB)").arg(policy).arg(quantumKb), "info");
    } else if (k == "SPEED") {
        speed = str(1).toDouble();
    } else if (k == "REJECT") {
        emit logLine(QString("Flight %1 rejected: %2").arg(str(1)).arg(str(2)), "err");
    } else if (k == "WARN") {
        emit logLine(raw.mid(3), "warn");
    } else if (k == "SHUTDOWN") {
        emit logLine(QString("Engine shutdown %1 %2").arg(str(1)).arg(str(1) == "done" ? QString("(%1 children forked, %2 reaped)").arg(num(2)).arg(num(3)) : QString()), "info");
    }
    emit changed();
}

// lines of the test double for Member 3 (tests/m3_stub_inspector)
inline void EngineModel::applyStub(const QString &raw)
{
    const QStringList t = raw.split(' ', QString::SkipEmptyParts);
    if (t.size() < 2 || t[0] != "STUB") return;
    if (t[1] == "LEG_OK" && t.size() >= 4) {
        emit logLine(QString("[M3 stand-in] %1 leg %2: SHA-256 OK").arg(t[2]).arg(t[3]), "ok");
    } else if (t[1] == "LEG_BAD" && t.size() >= 4) {
        emit logLine(QString("[M3 stand-in] %1 leg %2: SHA-256 MISMATCH -> sent on atc_retry").arg(t[2]).arg(t[3]), "err");
    } else if (t[1] == "MERGED" && t.size() >= 5) {
        if (FlightInfo *f = fl(t[2])) f->verdict = (t[4] == "MATCH_ORIGINAL") ? "merged OK" : "merge DIFFERS";
        emit logLine(QString("[M3 stand-in] %1 merged, record %2 the original radar feed")
                         .arg(t[2]).arg(t[4] == "MATCH_ORIGINAL" ? "EQUALS" : "DIFFERS FROM"),
                     t[4] == "MATCH_ORIGINAL" ? "ok" : "err");
        emit flightEvent(t[2], "merged");
    }
    emit changed();
}
