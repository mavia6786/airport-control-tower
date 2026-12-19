#include <QApplication>
#include <QTabWidget>
#include "runwaytab.h"
#include "gatestab.h"
#include "weathertab.h"
#include "inspecttab.h"

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);
    QTabWidget tabs;
    tabs.setWindowTitle("Airport Control Tower");
    tabs.addTab(new RunwayTab,  "Runway");
    tabs.addTab(new GatesTab,   "Gates");
    tabs.addTab(new WeatherTab, "Weather");
    tabs.addTab(new InspectTab, "Inspect && Clear");
    tabs.resize(900, 600);
    tabs.show();
    return app.exec();
}
