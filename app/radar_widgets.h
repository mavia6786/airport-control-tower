// radar_widgets.h - Module 1 GUI: custom painted widgets (radar scope, route map,
// leg cards, gauges, data-flow diagram, line charts) plus a tiny particle system.
// Everything is drawn with QPainter, so no extra Qt module is needed.
#pragma once

#include <QConicalGradient>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QTimerEvent>
#include <QVector3D>
#include <QWidget>
#include <QtMath>
#include <cmath>

#include "radar_model.h"

// 2 = all effects, 1 = fewer particles / no glow, 0 = plain (for slow VMs)
inline int &fxLevel() { static int v = 2; return v; }
inline int fxInterval() { return fxLevel() == 2 ? 33 : (fxLevel() == 1 ? 50 : 100); }
inline qint64 nowMs() { return QDateTime::currentMSecsSinceEpoch(); }

static const QColor kBg(7, 13, 23);
static const QColor kPanel(14, 26, 43);
static const QColor kEdge(30, 58, 90);
static const QColor kText(205, 225, 240);
static const QColor kDim(110, 140, 165);

// ---------------------------------------------------------------- particles
struct Particle { QPointF p, v; double life, maxLife, size; QColor c; };

class ParticleSystem {
public:
    void burst(const QPointF &at, const QColor &c, int n, double speed) {
        if (fxLevel() == 0) return;
        if (fxLevel() == 1) n /= 2;
        for (int i = 0; i < n; i++) {
            double a = (qrand() % 3600) / 10.0 * M_PI / 180.0;
            double s = speed * (0.35 + (qrand() % 100) / 100.0);
            Particle q;
            q.p = at;
            q.v = QPointF(std::cos(a) * s, std::sin(a) * s);
            q.maxLife = q.life = 0.7 + (qrand() % 70) / 100.0;
            q.size = 1.5 + (qrand() % 20) / 10.0;
            q.c = c;
            list.append(q);
        }
    }
    void step(double dt) {
        for (int i = list.size() - 1; i >= 0; i--) {
            Particle &q = list[i];
            q.life -= dt;
            if (q.life <= 0) { list.removeAt(i); continue; }
            q.p += q.v * dt;
            q.v *= 0.985;
            q.v.ry() += 55 * dt;
        }
    }
    void paint(QPainter &p) const {
        p.setPen(Qt::NoPen);
        for (const Particle &q : list) {
            QColor c = q.c;
            c.setAlphaF(qBound(0.0, q.life / q.maxLife, 1.0));
            p.setBrush(c);
            p.drawEllipse(q.p, q.size, q.size);
        }
    }
    bool empty() const { return list.isEmpty(); }
private:
    QList<Particle> list;
};

// -------------------------------------------------------------- radar scope
class RadarScope : public QWidget {
    Q_OBJECT
public:
    explicit RadarScope(EngineModel *m, QWidget *parent = nullptr) : QWidget(parent), model(m) {
        setMinimumSize(260, 260);
        for (int i = 0; i < 70; i++)
            stars.append(QVector3D((qrand() % 1000) / 1000.0, (qrand() % 1000) / 1000.0, (qrand() % 628) / 100.0));
        clock.start();
        startTimer(fxInterval());
        connect(m, &EngineModel::legEvent, this, [this](const QString &f, int l, const QString &kind) {
            QPointF c; double R;
            geometry(c, R);
            double bearing; QPointF pt = blip(f, l, c, R, &bearing);
            if (kind == "done")        { ps.burst(pt, QColor(57, 255, 136), 14, 70); ripples.append({pt, nowMs(), QColor(57, 255, 136)}); }
            else if (kind == "fail")   { ps.burst(pt, QColor(255, 77, 109), 22, 90); ripples.append({pt, nowMs(), QColor(255, 77, 109)}); }
            else if (kind == "start")  { ripples.append({pt, nowMs(), QColor(0, 229, 255)}); }
        });
    }
    void setSelected(const QString &id) { selected = id; }
    void restartTimer() { }

protected:
    void timerEvent(QTimerEvent *) override {
        double dt = clock.restart() / 1000.0;
        if (dt > 0.2) dt = 0.2;
        sweep = std::fmod(sweep + 84.0 * dt, 360.0);
        ps.step(dt);
        update();
    }

    void geometry(QPointF &c, double &R) const {
        c = QPointF(width() / 2.0, height() / 2.0);
        R = qMin(width(), height()) / 2.0 - 16;
    }

    QPointF blip(const QString &fid, int leg, const QPointF &c, double R, double *bearing) const {
        const FlightInfo *f = model->flights.contains(fid) ? &model->flights[fid] : nullptr;
        int fi = model->order.indexOf(fid);
        if (!f || fi < 0 || leg >= f->legs.size()) { *bearing = 0; return c; }
        double b = std::fmod(fi * 97.0 + 22.0 + leg * (360.0 / qMax(1, f->nlegs)) + (leg % 3) * 5.0, 360.0);
        double fr = f->legs[leg].shown;
        double r = 0.90 - 0.74 * fr;
        if (f->legs[leg].state == "DONE") r = 0.20 + 0.025 * (leg % 3) + 0.085 * (fi % 6);
        *bearing = b;
        double a = qDegreesToRadians(b);
        return QPointF(c.x() + std::sin(a) * R * r, c.y() - std::cos(a) * R * r);
    }

    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QPointF c; double R;
        geometry(c, R);

        QRadialGradient bg(c, R * 1.3);
        bg.setColorAt(0, QColor(8, 36, 40));
        bg.setColorAt(1, QColor(4, 10, 16));
        p.fillRect(rect(), bg);

        // twinkling stars
        if (fxLevel() > 0) {
            double t = nowMs() / 700.0;
            for (const QVector3D &s : stars) {
                double a = 0.25 + 0.25 * std::sin(t + s.z());
                p.setPen(QColor(150, 220, 230, int(a * 255)));
                p.drawPoint(QPointF(s.x() * width(), s.y() * height()));
            }
        }

        // rings, spokes, ticks
        p.setPen(QPen(QColor(0, 160, 130, 110), 1));
        p.setBrush(Qt::NoBrush);
        for (int i = 1; i <= 4; i++) p.drawEllipse(c, R * i / 4.0, R * i / 4.0);
        for (int a = 0; a < 360; a += 30) {
            double r = qDegreesToRadians(double(a));
            p.drawLine(c, QPointF(c.x() + std::sin(r) * R, c.y() - std::cos(r) * R));
        }
        QFont f = font();
        f.setPointSizeF(7.5);
        p.setFont(f);
        p.setPen(QColor(90, 210, 180, 190));
        for (int a = 0; a < 360; a += 10) {
            double r = qDegreesToRadians(double(a));
            double l = (a % 30 == 0) ? 7 : 3.5;
            p.drawLine(QPointF(c.x() + std::sin(r) * R, c.y() - std::cos(r) * R),
                       QPointF(c.x() + std::sin(r) * (R - l), c.y() - std::cos(r) * (R - l)));
        }
        const char *dirs[] = {"N", "E", "S", "W"};
        for (int i = 0; i < 4; i++) {
            double r = qDegreesToRadians(i * 90.0);
            p.drawText(QRectF(c.x() + std::sin(r) * (R - 16) - 8, c.y() - std::cos(r) * (R - 16) - 8, 16, 16), Qt::AlignCenter, dirs[i]);
        }
        p.setPen(QColor(70, 170, 150, 160));
        for (int i = 1; i <= 4; i++)
            p.drawText(QPointF(c.x() + 3, c.y() - R * i / 4.0 - 2), QString::number(i * 25) + " NM");

        // sweep: bright head, fading trail behind it
        QConicalGradient cg(c, 90.0 - sweep);
        cg.setColorAt(0.0, QColor(0, 255, 170, 150));
        cg.setColorAt(0.18, QColor(0, 255, 170, 0));
        cg.setColorAt(1.0, QColor(0, 255, 170, 0));
        p.setPen(Qt::NoPen);
        p.setBrush(cg);
        p.drawEllipse(c, R, R);
        double sa = qDegreesToRadians(sweep);
        p.setPen(QPen(QColor(120, 255, 210, 230), 2));
        p.drawLine(c, QPointF(c.x() + std::sin(sa) * R, c.y() - std::cos(sa) * R));

        // ripples
        qint64 now = nowMs();
        for (int i = ripples.size() - 1; i >= 0; i--) {
            double age = (now - ripples[i].t) / 900.0;
            if (age > 1) { ripples.removeAt(i); continue; }
            QColor col = ripples[i].c;
            col.setAlphaF(1.0 - age);
            p.setPen(QPen(col, 2));
            p.setBrush(Qt::NoBrush);
            p.drawEllipse(ripples[i].p, 4 + age * 26, 4 + age * 26);
        }

        // blips
        for (const QString &fid : model->order) {
            const FlightInfo &fl = model->flights[fid];
            bool sel = (fid == selected);
            QColor fcol = flightColor(fl.colorIndex);
            QPointF firstPt, lastPt;
            for (int li = 0; li < fl.legs.size(); li++) {
                const LegInfo &lg = fl.legs[li];
                QString st = legDisplayState(fl, lg);
                double bearing;
                QPointF pt = blip(fid, li, c, R, &bearing);
                double since = std::fmod(sweep - bearing + 720.0, 360.0);       // degrees since the beam passed
                double glow = std::exp(-since / 70.0);
                QColor col = stateColor(st);
                double pulse = 0.5 + 0.5 * std::sin(now / 160.0 + li);
                if (st == "FAILED") col.setAlphaF(0.5 + 0.5 * pulse);

                p.setPen(QPen(QColor(col.red(), col.green(), col.blue(), 40), 1, Qt::DotLine));
                p.drawLine(c, pt);

                double halo = 5 + 11 * glow + (st == "RUNNING" ? 3 * pulse : 0);
                if (fxLevel() > 0) {
                    QRadialGradient g(pt, halo);
                    QColor c1 = col; c1.setAlphaF(0.65 * (0.35 + 0.65 * glow));
                    QColor c2 = col; c2.setAlphaF(0);
                    g.setColorAt(0, c1);
                    g.setColorAt(1, c2);
                    p.setPen(Qt::NoPen);
                    p.setBrush(g);
                    p.drawEllipse(pt, halo, halo);
                }
                p.setBrush(col);
                p.setPen(QPen(Qt::white, 0.8));
                p.drawEllipse(pt, 3.3, 3.3);
                if (st == "RUNNING" || glow > 0.4 || sel) {
                    p.setPen(QColor(220, 245, 240, int(120 + 135 * glow)));
                    p.drawText(pt + QPointF(6, -5), QString("%1-%2").arg(fid.right(3)).arg(li));
                }
                if (li == 0) firstPt = pt;
                lastPt = pt;
            }
            // lock brackets round the selected flight's first blip
            if (sel && !fl.legs.isEmpty()) {
                p.setPen(QPen(fcol, 1.6));
                QRectF r(firstPt.x() - 11, firstPt.y() - 11, 22, 22);
                double k = 6;
                p.drawLine(r.topLeft(), r.topLeft() + QPointF(k, 0));      p.drawLine(r.topLeft(), r.topLeft() + QPointF(0, k));
                p.drawLine(r.topRight(), r.topRight() + QPointF(-k, 0));   p.drawLine(r.topRight(), r.topRight() + QPointF(0, k));
                p.drawLine(r.bottomLeft(), r.bottomLeft() + QPointF(k, 0));  p.drawLine(r.bottomLeft(), r.bottomLeft() + QPointF(0, -k));
                p.drawLine(r.bottomRight(), r.bottomRight() + QPointF(-k, 0)); p.drawLine(r.bottomRight(), r.bottomRight() + QPointF(0, -k));
            }
            (void)lastPt;
        }
        ps.paint(p);

        // corner text
        p.setPen(QColor(0, 230, 170, 220));
        QFont tf = font();
        tf.setPointSizeF(8.5);
        tf.setBold(true);
        p.setFont(tf);
        p.drawText(QPointF(10, 18), "RADAR SCOPE  ·  PPI");
        tf.setBold(false);
        p.setFont(tf);
        p.setPen(QColor(90, 200, 175, 200));
        p.drawText(QPointF(10, height() - 10), QString("BEAM %1°   TRACKS %2").arg(int(sweep), 3, 10, QChar('0')).arg(model->running()));
        if (!model->online) {
            p.setPen(QColor(255, 200, 74));
            p.drawText(rect(), Qt::AlignCenter, "ENGINE OFFLINE\nstart it from the left panel");
        }
        // outer bezel
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(QColor(0, 200, 160, 140), 2));
        p.drawEllipse(c, R + 2, R + 2);
    }

private:
    struct Ripple { QPointF p; qint64 t; QColor c; };
    EngineModel *model;
    QString selected;
    double sweep = 0;
    QElapsedTimer clock;
    QList<QVector3D> stars;
    QList<Ripple> ripples;
    ParticleSystem ps;
};

// ---------------------------------------------------------------- route map
class RouteMap : public QWidget {
    Q_OBJECT
public:
    explicit RouteMap(EngineModel *m, QWidget *parent = nullptr) : QWidget(parent), model(m) {
        setMinimumSize(360, 260);
        clock.start();
        startTimer(fxInterval());
        connect(m, &EngineModel::flightEvent, this, [this](const QString &id, const QString &kind) {
            int lane = laneOf(id);
            if (lane < 0) return;
            if (kind == "tracked") {
                QPointF d = pointOn(id, lane, 1.0);
                ps.burst(d, QColor(57, 255, 136), 46, 130);
                ps.burst(d, QColor(255, 235, 59), 26, 95);
                ps.burst(d, QColor(0, 229, 255), 26, 70);
            } else if (kind == "divert") {
                ps.burst(pointOn(id, lane, model->flights[id].progress()), QColor(179, 136, 255), 30, 100);
            } else if (kind == "hold") {
                ps.burst(pointOn(id, lane, model->flights[id].progress()), QColor(124, 200, 255), 18, 60);
            }
        });
    }
    void setSelected(const QString &id) { selected = id; }

protected:
    void timerEvent(QTimerEvent *) override {
        double dt = clock.restart() / 1000.0;
        if (dt > 0.2) dt = 0.2;
        phase += dt;
        ps.step(dt);
        update();
    }

    QStringList lanes() const {
        QStringList l = model->order;
        while (l.size() > 4) l.removeFirst();
        return l;
    }
    int laneOf(const QString &id) const { return lanes().indexOf(id); }

    QRectF laneRect(int lane, int total) const {
        double top = 34, bottom = 12;
        double h = (height() - top - bottom) / qMax(1, qMax(total, 3));
        return QRectF(26, top + lane * h, width() - 52, h);
    }

    // y of the route curve at fraction u (0..1) inside a lane
    double curveY(const QRectF &r, int seed, double u) const {
        double amp = qMin(r.height() * 0.30, 22.0);
        return r.center().y() + amp * std::sin(u * M_PI * 2.3 + seed * 1.7) * std::sin(u * M_PI) * 1.0
               + amp * 0.25 * std::sin(u * M_PI * 5.0 + seed);
    }
    QPointF pointOn(const QString &id, int lane, double u) const {
        QRectF r = laneRect(lane, lanes().size());
        int seed = model->order.indexOf(id);
        return QPointF(r.left() + 30 + (r.width() - 60) * u, curveY(r, seed, u));
    }

    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QLinearGradient bg(0, 0, 0, height());
        bg.setColorAt(0, QColor(9, 22, 38));
        bg.setColorAt(1, QColor(5, 11, 20));
        p.fillRect(rect(), bg);

        // map grid and drifting "coast line"
        p.setPen(QPen(QColor(25, 60, 90, 90), 1));
        for (int x = 0; x < width(); x += 36) p.drawLine(x, 0, x, height());
        for (int y = 0; y < height(); y += 36) p.drawLine(0, y, width(), y);
        QPainterPath land;
        land.moveTo(0, height() * 0.75);
        for (int x = 0; x <= width(); x += 20)
            land.lineTo(x, height() * 0.78 + 14 * std::sin(x / 41.0) + 8 * std::sin(x / 17.0 + 1));
        land.lineTo(width(), height());
        land.lineTo(0, height());
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(20, 50, 70, 60));
        p.drawPath(land);

        QFont tf = font();
        tf.setPointSizeF(8.5);
        tf.setBold(true);
        p.setFont(tf);
        p.setPen(QColor(120, 200, 255, 230));
        p.drawText(QPointF(10, 18), "ROUTE MAP  ·  legs of each flight");
        tf.setBold(false);
        p.setFont(tf);

        QStringList ls = lanes();
        if (ls.isEmpty()) {
            p.setPen(kDim);
            p.drawText(rect(), Qt::AlignCenter, "no flight yet\nadd one with Track, or send it from M2");
            ps.paint(p);
            return;
        }

        for (int lane = 0; lane < ls.size(); lane++) {
            const QString &id = ls[lane];
            const FlightInfo &f = model->flights[id];
            QRectF r = laneRect(lane, ls.size());
            int seed = model->order.indexOf(id);
            QColor fc = flightColor(f.colorIndex);
            bool sel = (id == selected);

            if (sel) {
                p.setPen(Qt::NoPen);
                p.setBrush(QColor(fc.red(), fc.green(), fc.blue(), 18));
                p.drawRoundedRect(r.adjusted(-8, 0, 8, 0), 6, 6);
            }
            // header text
            p.setPen(fc);
            QFont bf = font(); bf.setBold(true); p.setFont(bf);
            const QString head = QString("%1  %2").arg(f.id, f.callsign);
            p.drawText(QPointF(r.left(), r.top() + 11), head);
            const double headW = QFontMetrics(bf).horizontalAdvance(head) + 14;
            bf.setBold(false); p.setFont(bf);
            p.setPen(kDim);
            p.drawText(QPointF(r.left() + headW, r.top() + 11),
                       QString("%1 legs · %2 KB/s · %3").arg(f.nlegs).arg(f.bw).arg(f.status()));
            p.setPen(kText);
            p.drawText(QRectF(r.right() - 60, r.top(), 60, 14), Qt::AlignRight, QString("%1%").arg(int(f.progress() * 100)));

            int N = qMax(1, f.nlegs);
            double x0 = r.left() + 30, x1 = r.right() - 30;

            // base route (dim) + per-leg filled portion
            for (int li = 0; li < N; li++) {
                double ua = double(li) / N, ub = double(li + 1) / N;
                QString st = legDisplayState(f, f.legs[li]);
                QColor col = stateColor(st);
                QPainterPath base;
                QPainterPath fill;
                int steps = 18;
                double sh = f.legs[li].shown;
                for (int s = 0; s <= steps; s++) {
                    double u = ua + (ub - ua) * s / steps;
                    QPointF pt(x0 + (x1 - x0) * u, curveY(r, seed, u));
                    if (s == 0) base.moveTo(pt); else base.lineTo(pt);
                    if (s == 0) fill.moveTo(pt);
                    else if (double(s) / steps <= sh + 1e-9) fill.lineTo(pt);
                }
                p.setBrush(Qt::NoBrush);
                p.setPen(QPen(QColor(70, 100, 130, 150), 2, Qt::DashLine));
                p.drawPath(base);
                if (sh > 0.002) {
                    if (fxLevel() > 0) {
                        QColor g = col; g.setAlpha(55);
                        p.setPen(QPen(g, 8, Qt::SolidLine, Qt::RoundCap));
                        p.drawPath(fill);
                    }
                    p.setPen(QPen(col, 3, Qt::SolidLine, Qt::RoundCap));
                    p.drawPath(fill);
                }
                // waypoint node
                QPointF wp(x0 + (x1 - x0) * ub, curveY(r, seed, ub));
                p.setBrush(st == "DONE" ? col : QColor(12, 24, 40));
                p.setPen(QPen(col, 1.6));
                p.drawEllipse(wp, 4.2, 4.2);
                if (N <= 12) {
                    p.setPen(kDim);
                    p.drawText(QPointF(wp.x() - 3, wp.y() + 16), QString::number(li + 1));
                }
            }
            // airports
            QPointF org(x0, curveY(r, seed, 0.0)), dst(x1, curveY(r, seed, 1.0));
            p.setPen(QPen(QColor(220, 235, 245), 1.4));
            p.setBrush(QColor(20, 40, 60));
            p.drawEllipse(org, 6, 6);
            p.drawLine(org - QPointF(4, 0), org + QPointF(4, 0));
            p.drawLine(org - QPointF(0, 4), org + QPointF(0, 4));
            p.setBrush(f.tracked ? QColor(57, 255, 136) : QColor(20, 40, 60));
            p.drawEllipse(dst, 6, 6);
            p.drawLine(dst - QPointF(4, 0), dst + QPointF(4, 0));
            p.drawLine(dst - QPointF(0, 4), dst + QPointF(0, 4));

            // plane at the overall progress
            double fp = f.progress();
            double u = f.diverted ? fp : fp;
            QPointF pos(x0 + (x1 - x0) * u, curveY(r, seed, u));
            double du = 0.01;
            QPointF pa(x0 + (x1 - x0) * qMax(0.0, u - du), curveY(r, seed, qMax(0.0, u - du)));
            QPointF pb(x0 + (x1 - x0) * qMin(1.0, u + du), curveY(r, seed, qMin(1.0, u + du)));
            double ang = qRadiansToDegrees(std::atan2(pb.y() - pa.y(), pb.x() - pa.x()));
            if (f.diverted) { pos += QPointF(0, -10 - 8 * std::sin(phase * 3)); ang -= 35; }
            QColor pc = f.held ? QColor(124, 200, 255) : (f.diverted ? QColor(179, 136, 255) : (f.tracked ? QColor(57, 255, 136) : fc));
            if (fxLevel() > 0) {
                QRadialGradient g(pos, 22);
                QColor a = pc; a.setAlpha(110);
                QColor b = pc; b.setAlpha(0);
                g.setColorAt(0, a);
                g.setColorAt(1, b);
                p.setPen(Qt::NoPen);
                p.setBrush(g);
                p.drawEllipse(pos, 22, 22);
            }
            p.save();
            p.translate(pos);
            p.rotate(ang);
            QPolygonF plane;
            plane << QPointF(11, 0) << QPointF(1, -3) << QPointF(-6, -9) << QPointF(-8, -9) << QPointF(-3, -2)
                  << QPointF(-11, -2) << QPointF(-13, 0) << QPointF(-11, 2) << QPointF(-3, 2) << QPointF(-8, 9)
                  << QPointF(-6, 9) << QPointF(1, 3);
            p.setBrush(pc);
            p.setPen(QPen(Qt::white, 0.8));
            p.drawPolygon(plane);
            p.restore();

            if (f.held) {
                p.setPen(QColor(124, 200, 255));
                QFont hf = font(); hf.setBold(true); hf.setPointSizeF(8.5); p.setFont(hf);
                p.drawText(pos + QPointF(12, -10), "HOLD");
                p.setFont(font());
            } else if (f.diverted) {
                p.setPen(QColor(179, 136, 255));
                p.drawText(pos + QPointF(12, -14), "DIVERTED");
            } else if (f.tracked) {
                double age = (nowMs() - f.clearedAt) / 1200.0;
                if (age < 1) {
                    QColor rc(57, 255, 136);
                    rc.setAlphaF(1.0 - age);
                    p.setPen(QPen(rc, 2));
                    p.setBrush(Qt::NoBrush);
                    p.drawEllipse(dst, 8 + age * 30, 8 + age * 30);
                }
                p.setPen(QColor(57, 255, 136));
                p.drawText(QRectF(r.right() - 230, r.top(), 168, 14), Qt::AlignRight,
                           f.verdict.isEmpty() ? QString("all legs tracked") : f.verdict);
            }
        }
        ps.paint(p);
    }

private:
    EngineModel *model;
    QString selected;
    QElapsedTimer clock;
    double phase = 0;
    ParticleSystem ps;
};

// --------------------------------------------------------------- leg board
class LegBoard : public QWidget {
    Q_OBJECT
public:
    explicit LegBoard(EngineModel *m, QWidget *parent = nullptr) : QWidget(parent), model(m) {
        setMinimumHeight(120);
        setMouseTracking(true);
        startTimer(fxInterval());
        connect(m, &EngineModel::changed, this, [this] { relayout(); });
    }
    void setFlight(const QString &id) { flight = id; selLeg = -1; relayout(); update(); }
    QString currentFlight() const { return flight; }
    int selectedLeg() const { return selLeg; }

signals:
    void legClicked(const QString &flight, int leg);

protected:
    static constexpr int CW = 150, CH = 64, GAP = 8;

    void timerEvent(QTimerEvent *) override { update(); }
    void resizeEvent(QResizeEvent *) override { relayout(); }

    int cols() const { return qMax(1, (width() - GAP) / (CW + GAP)); }
    void relayout() {
        int n = model->flights.contains(flight) ? model->flights[flight].legs.size() : 0;
        int rows = (n + cols() - 1) / cols();
        int h = qMax(120, rows * (CH + GAP) + GAP);
        if (h != minimumHeight()) setMinimumHeight(h);
    }
    QRectF cardRect(int i) const {
        int c = cols();
        return QRectF(GAP + (i % c) * (CW + GAP), GAP + (i / c) * (CH + GAP), CW, CH);
    }
    void mousePressEvent(QMouseEvent *e) override {
        if (!model->flights.contains(flight)) return;
        int n = model->flights[flight].legs.size();
        for (int i = 0; i < n; i++)
            if (cardRect(i).contains(e->pos())) { selLeg = i; emit legClicked(flight, i); update(); return; }
    }

    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(), QColor(8, 16, 28));
        if (!model->flights.contains(flight)) {
            p.setPen(kDim);
            p.drawText(rect(), Qt::AlignCenter, "select a flight in the table");
            return;
        }
        const FlightInfo &f = model->flights[flight];
        qint64 now = nowMs();
        QFont small = font(); small.setPointSizeF(8);
        QFont big = font(); big.setPointSizeF(10.5); big.setBold(true);
        for (int i = 0; i < f.legs.size(); i++) {
            const LegInfo &l = f.legs[i];
            QString st = legDisplayState(f, l);
            QColor col = stateColor(st);
            QRectF r = cardRect(i);
            if (now < l.failUntil) r.translate(std::sin(now / 25.0) * 3.0, 0);   // shake on failure

            QLinearGradient bg(r.topLeft(), r.bottomLeft());
            bg.setColorAt(0, QColor(18, 34, 56));
            bg.setColorAt(1, QColor(12, 22, 38));
            p.setPen(QPen(i == selLeg ? QColor(255, 255, 255) : QColor(col.red(), col.green(), col.blue(), 110), i == selLeg ? 2 : 1));
            p.setBrush(bg);
            p.drawRoundedRect(r, 8, 8);

            // success flash
            if (now < l.flashUntil && fxLevel() > 0) {
                double a = double(l.flashUntil - now) / 900.0;
                QColor g(57, 255, 136);
                g.setAlphaF(0.35 * a);
                p.setPen(Qt::NoPen);
                p.setBrush(g);
                p.drawRoundedRect(r.adjusted(-2, -2, 2, 2), 9, 9);
            }
            // state stripe
            p.setPen(Qt::NoPen);
            p.setBrush(col);
            p.drawRoundedRect(QRectF(r.left(), r.top() + 6, 4, r.height() - 12), 2, 2);

            p.setPen(kText);
            p.setFont(big);
            p.drawText(QPointF(r.left() + 12, r.top() + 20), QString("LEG %1").arg(i + 1, 2, 10, QChar('0')));
            p.setFont(small);
            p.setPen(col);
            p.drawText(QRectF(r.left() + 62, r.top() + 8, r.width() - 70, 16), Qt::AlignRight, st);
            p.setPen(kDim);
            QString meta = QString("pid %1  ·  %2 slice%3").arg(l.pid > 0 ? QString::number(l.pid) : "-").arg(l.slices).arg(l.slices == 1 ? "" : "s");
            p.drawText(QPointF(r.left() + 12, r.top() + 36), meta);

            // progress bar
            QRectF track(r.left() + 12, r.bottom() - 17, r.width() - 24, 9);
            p.setPen(Qt::NoPen);
            p.setBrush(QColor(5, 10, 18));
            p.drawRoundedRect(track, 4.5, 4.5);
            double w = track.width() * qBound(0.0, l.shown, 1.0);
            if (w > 1) {
                QLinearGradient bar(track.topLeft(), track.topRight());
                bar.setColorAt(0, col.darker(160));
                bar.setColorAt(1, col);
                p.setBrush(bar);
                p.drawRoundedRect(QRectF(track.left(), track.top(), w, track.height()), 4.5, 4.5);
                if (st == "RUNNING" && fxLevel() > 0) {              // moving shine
                    double sx = track.left() + std::fmod(now / 6.0, qMax(10.0, w));
                    QLinearGradient sh(sx - 14, 0, sx + 14, 0);
                    sh.setColorAt(0, QColor(255, 255, 255, 0));
                    sh.setColorAt(0.5, QColor(255, 255, 255, 110));
                    sh.setColorAt(1, QColor(255, 255, 255, 0));
                    p.setBrush(sh);
                    p.drawRoundedRect(QRectF(track.left(), track.top(), w, track.height()), 4.5, 4.5);
                }
            }
            p.setPen(kText);
            p.setFont(small);
            p.drawText(QRectF(r.left() + 12, r.bottom() - 36, r.width() - 24, 14), Qt::AlignRight,
                       QString("%1%").arg(int(l.shown * 100 + 0.5)));
        }
    }

private:
    EngineModel *model;
    QString flight;
    int selLeg = -1;
};

// -------------------------------------------------------------- stat cards
class StatCard : public QWidget {
    Q_OBJECT
public:
    StatCard(const QString &title, const QColor &accent, QWidget *parent = nullptr)
        : QWidget(parent), title(title), accent(accent) {
        setMinimumSize(120, 74);
        startTimer(fxInterval());
    }
    void setValue(double v, const QString &suffix = QString(), int decimals = 0, const QString &sub = QString()) {
        target = v; this->suffix = suffix; this->decimals = decimals; this->sub = sub;
    }
protected:
    void timerEvent(QTimerEvent *) override {
        if (std::fabs(target - shown) > 0.004) {
            shown += (target - shown) * 0.25;
            update();
        } else if (shown != target) {
            shown = target;
            update();
        }
    }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QRectF r = rect().adjusted(1, 1, -1, -1);
        QLinearGradient bg(r.topLeft(), r.bottomRight());
        bg.setColorAt(0, QColor(18, 34, 56));
        bg.setColorAt(1, QColor(10, 20, 34));
        p.setBrush(bg);
        p.setPen(QPen(QColor(accent.red(), accent.green(), accent.blue(), 120), 1));
        p.drawRoundedRect(r, 9, 9);
        p.setPen(Qt::NoPen);
        p.setBrush(accent);
        p.drawRoundedRect(QRectF(r.left() + 1, r.top() + 10, 3.5, r.height() - 20), 2, 2);

        QFont tf = font(); tf.setPointSizeF(7.5); tf.setBold(true);
        p.setFont(tf);
        p.setPen(kDim);
        p.drawText(QPointF(r.left() + 14, r.top() + 17), title.toUpper());
        QFont vf = font(); vf.setPointSizeF(19); vf.setBold(true);
        p.setFont(vf);
        p.setPen(accent);
        p.drawText(QPointF(r.left() + 14, r.top() + 44), QString::number(shown, 'f', decimals) + suffix);
        QFont sf = font(); sf.setPointSizeF(7.5);
        p.setFont(sf);
        p.setPen(kDim);
        p.drawText(QPointF(r.left() + 14, r.bottom() - 8), sub);
    }
private:
    QString title, suffix, sub;
    QColor accent;
    double target = 0, shown = 0;
    int decimals = 0;
};

class TrackGauge : public QWidget {
    Q_OBJECT
public:
    explicit TrackGauge(QWidget *parent = nullptr) : QWidget(parent) { setMinimumSize(150, 74); startTimer(fxInterval()); }
    void setUsed(int used, int max) { target = used; maxv = max; }
protected:
    void timerEvent(QTimerEvent *) override { shown += (target - shown) * 0.3; update(); }
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        QRectF r = rect().adjusted(1, 1, -1, -1);
        p.setBrush(QColor(14, 28, 46));
        p.setPen(QPen(QColor(0, 229, 255, 110), 1));
        p.drawRoundedRect(r, 9, 9);
        QRectF arc(r.center().x() - 36, r.top() + 12, 72, 72);
        double span = 180.0 / maxv;
        for (int i = 0; i < maxv; i++) {
            bool lit = (i + 0.5) <= shown + 0.001;
            QColor c = lit ? (shown >= maxv - 0.01 ? QColor(255, 171, 64) : QColor(0, 229, 255)) : QColor(30, 50, 72);
            p.setPen(QPen(c, 9, Qt::SolidLine, Qt::FlatCap));
            p.drawArc(arc, int((180 - i * span - span + 3) * 16), int((span - 6) * 16));
        }
        QFont f = font(); f.setPointSizeF(16); f.setBold(true);
        p.setFont(f);
        p.setPen(QColor(0, 229, 255));
        p.drawText(QRectF(r.left(), r.top() + 26, r.width(), 24), Qt::AlignCenter, QString("%1 / %2").arg(int(target)).arg(maxv));
        QFont s = font(); s.setPointSizeF(7.5); s.setBold(true);
        p.setFont(s);
        p.setPen(kDim);
        p.drawText(QRectF(r.left(), r.bottom() - 18, r.width(), 14), Qt::AlignCenter, "RADAR TRACKS (SEMAPHORE)");
    }
private:
    double target = 0, shown = 0;
    int maxv = 4;
};

// -------------------------------------------------------- data-flow diagram
class FlowDiagram : public QWidget {
    Q_OBJECT
public:
    explicit FlowDiagram(EngineModel *m, QWidget *parent = nullptr) : QWidget(parent), model(m) {
        setMinimumHeight(220);
        startTimer(fxInterval());
        connect(m, &EngineModel::packet, this, [this](const QString &ch) { packets.append({ch, nowMs()}); });
    }
    void setStub(bool on) { stubOn = on; }
protected:
    void timerEvent(QTimerEvent *) override { update(); }

    struct Node { QRectF r; QColor c; QString name, sub; };
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(), QColor(8, 16, 28));
        double W = width(), H = height();
        double bw = qMin(190.0, W * 0.24), bh = 70;
        Node m2{QRectF(W * 0.04, H * 0.36, bw, bh), QColor(57, 255, 136), "M2  Queue Manager", "Khubaib · arrival queue"};
        Node m1{QRectF(W * 0.5 - bw / 2, H * 0.36, bw, bh), QColor(64, 160, 255), "M1  Radar Engine", "Mavia · this tab"};
        Node m3{QRectF(W * 0.96 - bw, H * 0.36, bw, bh), QColor(255, 171, 64), "M3  Inspector", stubOn ? "test stand-in running" : "Anzar · inspect & merge"};

        struct Chan { QString key, path; QPointF a, b; double bend; QString label; int count; };
        QPointF m2r(m2.r.right(), m2.r.center().y() - 14), m1l(m1.r.left(), m1.r.center().y() - 14);
        QPointF m1r(m1.r.right(), m1.r.center().y() - 14), m3l(m3.r.left(), m3.r.center().y() - 14);
        QPointF m3l2(m3.r.left(), m3.r.center().y() + 14), m1r2(m1.r.right(), m1.r.center().y() + 14);
        QList<Chan> ch;
        ch << Chan{"flights", "/tmp/atc_flights", m2r, m1l, 0, "atc_flights  (flight id, route size, bandwidth)", model->msgFlights};
        ch << Chan{"legdone", "/tmp/atc_legdone", m1r, m3l, 0, "atc_legdone  (leg, temp file, checksum)", model->msgLegdone};
        ch << Chan{"retry", "/tmp/atc_retry", m3l2, m1r2, 0, "atc_retry  (bad leg)", model->msgRetry};

        // M3 -> M2 cleared, drawn as an arc over the top
        QPainterPath cleared;
        QPointF ca(m3.r.center().x(), m3.r.top()), cb(m2.r.center().x(), m2.r.top());
        cleared.moveTo(ca);
        cleared.cubicTo(QPointF(ca.x(), H * 0.06), QPointF(cb.x(), H * 0.06), cb);

        QFont f = font(); f.setPointSizeF(8);
        p.setFont(f);
        qint64 now = nowMs();

        for (const Chan &c : ch) {
            bool exists = QFileInfo(c.path).exists();
            QColor col = exists ? QColor(0, 229, 255) : QColor(90, 100, 115);
            p.setPen(QPen(col, 2));
            p.drawLine(c.a, c.b);
            QPointF d = c.b - c.a;
            double len = std::hypot(d.x(), d.y());
            QPointF u = d / len, n(-u.y(), u.x());
            QPolygonF head;
            head << c.b << c.b - u * 9 + n * 4.5 << c.b - u * 9 - n * 4.5;
            p.setBrush(col);
            p.drawPolygon(head);
            // label
            p.setPen(exists ? QColor(150, 220, 235) : kDim);
            QPointF mid = (c.a + c.b) / 2;
            double ly = (c.key == "retry") ? mid.y() + 12 : mid.y() - 44;
            p.drawText(QRectF(mid.x() - 96, ly, 192, 28), Qt::AlignHCenter | Qt::TextWordWrap,
                       QString("%1\n%2 msg   %3").arg(c.label.left(c.label.indexOf("  "))).arg(c.count).arg(exists ? "FIFO ok" : "no FIFO"));
            // packets
            for (int i = packets.size() - 1; i >= 0; i--) {
                if (packets[i].ch != c.key) continue;
                double t = (now - packets[i].t) / 900.0;
                if (t > 1) continue;
                QPointF pos = c.a + d * t;
                QRadialGradient g(pos, 11);
                g.setColorAt(0, QColor(255, 255, 255, 230));
                g.setColorAt(0.4, QColor(0, 229, 255, 160));
                g.setColorAt(1, QColor(0, 229, 255, 0));
                p.setPen(Qt::NoPen);
                p.setBrush(g);
                p.drawEllipse(pos, 11, 11);
            }
        }
        // cleared arc (no live counter: M1 does not see this channel)
        bool cexists = QFileInfo("/tmp/atc_cleared").exists();
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(cexists ? QColor(255, 171, 64) : QColor(90, 100, 115), 2, Qt::DashLine));
        p.drawPath(cleared);
        p.setPen(cexists ? QColor(255, 200, 120) : kDim);
        p.drawText(QRectF(W * 0.25, qMax(2.0, H * 0.135 - 40), W * 0.5, 30), Qt::AlignHCenter | Qt::TextWordWrap,
                   QString("atc_cleared  (CLEARED / REJECTED frees a runway slot)\n%1").arg(cexists ? "FIFO ok" : "no FIFO - M2 not running"));

        // nodes
        for (const Node &n : {m2, m1, m3}) {
            bool mine = (n.name.startsWith("M1"));
            if (fxLevel() > 0) {
                double pulse = mine && model->online ? 0.5 + 0.5 * std::sin(now / 300.0) : 0.3;
                QRadialGradient g(n.r.center(), n.r.width() * 0.75);
                QColor a = n.c; a.setAlphaF(0.22 * pulse + 0.05);
                QColor b = n.c; b.setAlpha(0);
                g.setColorAt(0, a);
                g.setColorAt(1, b);
                p.setPen(Qt::NoPen);
                p.setBrush(g);
                p.drawEllipse(n.r.center(), n.r.width() * 0.75, n.r.width() * 0.5);
            }
            p.setBrush(QColor(14, 28, 46));
            p.setPen(QPen(n.c, mine ? 2.5 : 1.5));
            p.drawRoundedRect(n.r, 10, 10);
            QFont bf = font(); bf.setBold(true); bf.setPointSizeF(9.5);
            p.setFont(bf);
            p.setPen(n.c);
            p.drawText(QRectF(n.r.left() + 8, n.r.top() + 10, n.r.width() - 16, 20), Qt::AlignCenter, n.name);
            p.setFont(f);
            p.setPen(kDim);
            p.drawText(QRectF(n.r.left() + 8, n.r.top() + 32, n.r.width() - 16, 16), Qt::AlignCenter, n.sub);
            if (mine) {
                p.setPen(model->online ? QColor(57, 255, 136) : QColor(255, 200, 74));
                p.drawText(QRectF(n.r.left() + 8, n.r.top() + 48, n.r.width() - 16, 16), Qt::AlignCenter,
                           model->online ? QString("ONLINE · pid %1").arg(model->enginePid) : "OFFLINE");
            }
        }
        // GUI box
        QRectF g(W * 0.5 - bw * 0.85, H * 0.78, bw * 1.7, 36);
        p.setBrush(QColor(14, 28, 46));
        p.setPen(QPen(QColor(180, 190, 205), 1.2));
        p.drawRoundedRect(g, 8, 8);
        p.setPen(QColor(200, 215, 230));
        p.drawText(g, Qt::AlignCenter, "Qt GUI  (stdin commands / EV events)");
        p.setPen(QPen(QColor(180, 190, 205, 150), 1.2, Qt::DotLine));
        p.drawLine(QPointF(g.center().x(), g.top()), QPointF(m1.r.center().x(), m1.r.bottom()));

        for (int i = packets.size() - 1; i >= 0; i--)
            if (now - packets[i].t > 1000) packets.removeAt(i);
    }
private:
    struct Pk { QString ch; qint64 t; };
    EngineModel *model;
    QList<Pk> packets;
    bool stubOn = false;
};

// ------------------------------------------------------------ line chart
struct Series { QString name; QColor color; QVector<QPointF> pts; };

class LineChart : public QWidget {
    Q_OBJECT
public:
    explicit LineChart(QWidget *parent = nullptr) : QWidget(parent) {
        setMinimumSize(320, 220);
        setMouseTracking(true);
        startTimer(fxInterval());
    }
    void setData(const QString &t, const QString &xl, const QString &yl, const QList<Series> &s) {
        title = t; xlabel = xl; ylabel = yl; series = s;
        reveal = fxLevel() == 0 ? 1.0 : 0.0;
        update();
    }
    void replay() { reveal = fxLevel() == 0 ? 1.0 : 0.0; }
    void setNote(const QString &n) { note = n; }
protected:
    void timerEvent(QTimerEvent *) override {
        if (reveal < 1.0) { reveal = qMin(1.0, reveal + 0.035); update(); }
    }
    void mouseMoveEvent(QMouseEvent *e) override { mouse = e->pos(); update(); }
    void leaveEvent(QEvent *) override { mouse = QPoint(-1, -1); update(); }

    QRectF plot() const { return QRectF(76, 58, width() - 96, height() - 122); }

    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(), QColor(8, 16, 28));
        p.setPen(QColor(120, 200, 255));
        QFont tf = font(); tf.setBold(true); tf.setPointSizeF(10);
        p.setFont(tf);
        p.drawText(QPointF(12, 20), title);
        p.setFont(font());
        if (series.isEmpty() || series[0].pts.isEmpty()) {
            p.setPen(kDim);
            p.drawText(rect(), Qt::AlignCenter, "no data - run the experiment first\n(make experiments in module1-242809)");
            return;
        }
        double xmin = 1e18, xmax = -1e18, ymax = 0;
        for (const Series &s : series)
            for (const QPointF &q : s.pts) {
                xmin = qMin(xmin, q.x()); xmax = qMax(xmax, q.x()); ymax = qMax(ymax, q.y());
            }
        ymax = niceMax(ymax);
        QRectF r = plot();
        auto X = [&](double x) { return r.left() + (x - xmin) / qMax(1e-9, xmax - xmin) * r.width(); };
        auto Y = [&](double y) { return r.bottom() - y / ymax * r.height(); };

        p.setPen(QPen(QColor(30, 55, 85), 1));
        for (int i = 0; i <= 5; i++) {
            double y = r.bottom() - r.height() * i / 5.0;
            p.drawLine(QPointF(r.left(), y), QPointF(r.right(), y));
            p.setPen(kDim);
            p.drawText(QRectF(0, y - 8, r.left() - 6, 16), Qt::AlignRight | Qt::AlignVCenter, QString::number(ymax * i / 5.0, 'f', ymax < 10 ? 2 : 0));
            p.setPen(QPen(QColor(30, 55, 85), 1));
        }
        p.setPen(kDim);
        const QVector<QPointF> &ref = series[0].pts;
        int stepTick = qMax(1, ref.size() / 8);
        for (int i = 0; i < ref.size(); i += stepTick)
            p.drawText(QRectF(X(ref[i].x()) - 20, r.bottom() + 4, 40, 14), Qt::AlignCenter, QString::number(ref[i].x(), 'f', 0));
        p.drawText(QRectF(r.left(), r.bottom() + 24, r.width(), 14), Qt::AlignCenter, xlabel);
        p.save();
        p.translate(16, r.center().y());
        p.rotate(-90);
        p.drawText(QRectF(-r.height() / 2, -8, r.height(), 16), Qt::AlignCenter, ylabel);
        p.restore();
        p.setPen(QPen(QColor(90, 130, 170), 1.5));
        p.drawLine(r.bottomLeft(), r.bottomRight());
        p.drawLine(r.bottomLeft(), r.topLeft());

        // series, revealed from the left
        double clipX = r.left() + r.width() * reveal;
        p.save();
        p.setClipRect(QRectF(0, 0, clipX + 4, height()));
        for (const Series &s : series) {
            QPainterPath path;
            p.setBrush(Qt::NoBrush);
            for (int i = 0; i < s.pts.size(); i++) {
                QPointF q(X(s.pts[i].x()), Y(s.pts[i].y()));
                if (i == 0) path.moveTo(q); else path.lineTo(q);
            }
            if (fxLevel() > 0) {
                QColor g = s.color; g.setAlpha(50);
                p.setPen(QPen(g, 7, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                p.drawPath(path);
            }
            p.setPen(QPen(s.color, 2.2, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p.drawPath(path);
            p.setBrush(s.color);
            for (const QPointF &q : s.pts) p.drawEllipse(QPointF(X(q.x()), Y(q.y())), 3, 3);
        }
        p.restore();

        // legend
        double lx = r.right() - 10;
        for (int i = series.size() - 1; i >= 0; i--) {
            QFontMetrics fm(font());
            int w = fm.horizontalAdvance(series[i].name) + 28;
            lx -= w;
            p.setPen(QPen(series[i].color, 3));
            p.drawLine(QPointF(lx, 40), QPointF(lx + 16, 40));
            p.setPen(kText);
            p.drawText(QPointF(lx + 21, 44), series[i].name);
        }
        if (!note.isEmpty()) {
            p.setPen(kDim);
            p.drawText(QRectF(10, height() - 18, width() - 20, 16), Qt::AlignLeft, note);
        }

        // hover read-out
        if (mouse.x() >= 0 && r.contains(mouse)) {
            int best = 0;
            double bd = 1e18;
            for (int i = 0; i < ref.size(); i++) {
                double d = std::fabs(X(ref[i].x()) - mouse.x());
                if (d < bd) { bd = d; best = i; }
            }
            double hx = X(ref[best].x());
            p.setPen(QPen(QColor(255, 255, 255, 90), 1, Qt::DashLine));
            p.drawLine(QPointF(hx, r.top()), QPointF(hx, r.bottom()));
            QStringList lines;
            lines << QString("%1 = %2").arg(xlabel.split(' ').first()).arg(ref[best].x(), 0, 'f', 0);
            for (const Series &s : series)
                if (best < s.pts.size()) lines << QString("%1: %2").arg(s.name).arg(s.pts[best].y(), 0, 'f', 2);
            QFontMetrics fm(font());
            int w = 0;
            for (const QString &l : lines) w = qMax(w, fm.horizontalAdvance(l));
            QRectF box(qMin(hx + 10, double(width()) - w - 26), r.top() + 8, w + 16, lines.size() * 15 + 8);
            p.setBrush(QColor(10, 22, 38, 235));
            p.setPen(QPen(QColor(0, 229, 255, 160), 1));
            p.drawRoundedRect(box, 6, 6);
            p.setPen(kText);
            for (int i = 0; i < lines.size(); i++) p.drawText(QPointF(box.left() + 8, box.top() + 17 + i * 15), lines[i]);
        }
    }
private:
    static double niceMax(double v) {
        if (v <= 0) return 1;
        double e = std::pow(10.0, std::floor(std::log10(v)));
        double m = v / e;
        double n = m <= 1 ? 1 : m <= 2 ? 2 : m <= 2.5 ? 2.5 : m <= 5 ? 5 : 10;
        return n * e;
    }
    QString title, xlabel, ylabel, note;
    QList<Series> series;
    double reveal = 0;
    QPoint mouse{-1, -1};
};
