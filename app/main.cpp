// main.cpp - one shared Qt window: M1 Radar Legs | M2 (Gates) | M3 (Weather).
// SIGINT / SIGTERM close the window cleanly: the Radar tab then sends SIGINT to its
// engine, which stops its children, removes its FIFOs and deletes partial files.
//
// Extra options (for rehearsal and screenshots, not needed for normal use):
//   --demo              start the engine and track three flights by itself
//   --shot FILE.png     save a picture of the window after --delay ms, then quit
//   --delay MS          wait time before the picture (default 9000)
//   --size WxH          window size (default 1500x940)
//   --hold              (demo) hold one flight shortly before the picture
//   --kill              (demo) kill -9 a running legtrack child shortly before the picture
//   --tab N             tab shown in the picture (0 legs, 1 log, 2 M6, 3 extra, 4 links)
#include <QApplication>
#include <QPixmap>
#include <QSocketNotifier>
#include <QTabWidget>
#include <QTimer>
#include <signal.h>
#include <sys/socket.h>
#include <unistd.h>

#include "gatestab.h"
#include "radartab.h"
#include "inspecttab.h"

static int sigPipe[2];

static void onSignal(int)
{
    char c = 1;
    if (write(sigPipe[1], &c, 1) < 0) { /* nothing to do */ }
}

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);

    QString shot;
    int delayMs = 9000, w = 1500, h = 940, tabIdx = 0;
    bool demo = false, hold = false, killLeg = false;
    const QStringList args = app.arguments();
    for (int i = 1; i < args.size(); i++) {
        if (args[i] == "--demo") demo = true;
        else if (args[i] == "--hold") hold = true;
        else if (args[i] == "--kill") killLeg = true;
        else if (args[i] == "--shot" && i + 1 < args.size()) shot = args[++i];
        else if (args[i] == "--delay" && i + 1 < args.size()) delayMs = args[++i].toInt();
        else if (args[i] == "--tab" && i + 1 < args.size()) tabIdx = args[++i].toInt();
        else if (args[i] == "--size" && i + 1 < args.size()) {
            const QStringList wh = args[++i].split('x');
            if (wh.size() == 2) { w = wh[0].toInt(); h = wh[1].toInt(); }
        }
    }

    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sigPipe) == 0) {
        auto *sn = new QSocketNotifier(sigPipe[0], QSocketNotifier::Read, &app);
        QObject::connect(sn, &QSocketNotifier::activated, &app, [&app] { app.quit(); });
        struct sigaction sa;
        sa.sa_handler = onSignal;
        sigemptyset(&sa.sa_mask);
        sa.sa_flags = SA_RESTART;
        sigaction(SIGINT, &sa, nullptr);
        sigaction(SIGTERM, &sa, nullptr);
    }
    signal(SIGPIPE, SIG_IGN);

    QTabWidget tabs;
    tabs.setWindowTitle("Airport Control Tower - Group 18");
    auto *radar = new RadarTab;
    tabs.addTab(radar, "Radar Legs (M1)");
    tabs.addTab(new GatesTab, "Gates (M2)");
    tabs.addTab(new InspectTab, "Inspect && Clear (M3)");
    tabs.resize(w, h);
    QObject::connect(&app, &QApplication::aboutToQuit, radar, [radar] { radar->shutdown(); });
    tabs.show();

    if (demo) radar->startDemo();
    if (!shot.isEmpty()) {
        if (hold) QTimer::singleShot(delayMs - 1800, radar, [radar] { radar->demoHold(); });
        if (killLeg) QTimer::singleShot(delayMs - 2600, radar, [radar] { radar->demoKill(); });
        QTimer::singleShot(delayMs, &app, [&] {
            radar->selectFlight("FL901");
            if (tabIdx >= 0) radar->setBottomTab(tabIdx);
            QTimer::singleShot(3200, &app, [&] {
                tabs.grab().save(shot);
                app.quit();
            });
        });
    }
    return app.exec();
}
