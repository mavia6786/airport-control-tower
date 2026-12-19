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
#include <QFile>
#include <QCoreApplication>
#include <QDir>
#include <QPainter>
#include <QTimer>
#include <QMap>
#include <QRegularExpression>
#include <QtMath>
#include <signal.h>

class RunwayCanvas : public QWidget {
    Q_OBJECT
public:
    explicit RunwayCanvas(QWidget *p=nullptr):QWidget(p),phase(0){setMinimumHeight(190);timer=new QTimer(this);connect(timer,&QTimer::timeout,this,[this]{phase=(phase+3)%360;update();});timer->start(55);}
    void setState(const QString&id,const QString&s){states[id]=s;update();}
    void reset(){states.clear();update();}
protected:
    void paintEvent(QPaintEvent*)override{
        QPainter p(this);p.setRenderHint(QPainter::Antialiasing);p.fillRect(rect(),QColor(10,24,36));
        p.setPen(QPen(QColor(28,70,88),1,Qt::DotLine));for(int x=0;x<width();x+=40)p.drawLine(x,0,x,height());for(int y=0;y<height();y+=40)p.drawLine(0,y,width(),y);
        int cy=height()/2, left=width()/10, right=width()*9/10, ry=cy-25;
        p.setBrush(QColor(48,55,64));p.setPen(QPen(QColor(180,200,210),2));p.drawRoundedRect(left,ry,right-left,50,6,6);
        p.setPen(QPen(QColor(240,240,240),2,Qt::DashLine));p.drawLine(left+15,cy,right-15,cy);
        p.setPen(QColor(170,220,235));p.drawText(left+10,ry+18,"RWY 27L");p.drawText(right-55,ry+18,"09R");
        p.setPen(QPen(QColor(0,235,145,130),2));int cx=width()-75,rad=55;p.drawEllipse(QPoint(cx,cy),rad,rad);double a=qDegreesToRadians(double(phase));p.drawLine(cx,cy,cx+int(rad*qCos(a)),cy+int(rad*qSin(a)));
        QStringList ids=states.keys();if(ids.isEmpty())ids<<"DEMO";
        for(int i=0;i<ids.size()&&i<6;i++){QString id=ids[i],s=states.value(id,"WAITING");double target=(s=="DONE"||s=="CLEARED")?0.86:(s=="RUNNING"?0.55:(s=="FAILED"?0.30:0.14));double x=left+(right-left)*target;double y=ry-18-(i%3)*34;if(s=="RUNNING")y=cy-38;QColor c=s=="DONE"||s=="CLEARED"?QColor(90,230,140):(s=="FAILED"?QColor(245,90,90):QColor(255,205,70));p.save();p.translate(x,y);p.setBrush(c);p.setPen(Qt::NoPen);QPolygonF plane;plane<<QPointF(18,0)<<QPointF(2,-5)<<QPointF(-10,-15)<<QPointF(-13,-15)<<QPointF(-5,-4)<<QPointF(-20,-4)<<QPointF(-23,0)<<QPointF(-5,4)<<QPointF(-13,15)<<QPointF(-10,15)<<QPointF(2,5);p.drawPolygon(plane);p.restore();p.setPen(Qt::white);p.drawText(int(x)-24,int(y)-20,id+" ["+s+"]");}
    }
private: QTimer*timer; int phase; QMap<QString,QString> states;
};

class RunwayTab:public QWidget{
    Q_OBJECT
public:
    explicit RunwayTab(QWidget*p=nullptr):QWidget(p){
        auto *main=new QVBoxLayout(this);main->addWidget(new QLabel("<h2>M1 Radar Tracking Engine — Live Control</h2>"));
        status=new QLabel("Status: <b>IDLE</b>");main->addWidget(status);canvas=new RunwayCanvas(this);main->addWidget(canvas);
        overall=new QProgressBar(this);overall->setRange(0,100);overall->setFormat("Flight progress: %p%");main->addWidget(overall);
        legTable=new QTableWidget(0,4,this);legTable->setHorizontalHeaderLabels({"Flight","Leg","State","Progress"});legTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);legTable->setEditTriggers(QAbstractItemView::NoEditTriggers);main->addWidget(legTable);
        auto *buttons=new QHBoxLayout();start=new QPushButton("Start M1 + Track 8 Legs",this);retry=new QPushButton("Retry Selected Leg",this);hold=new QPushButton("Hold Flight",this);resume=new QPushButton("Resume Flight",this);stop=new QPushButton("Stop",this);clear=new QPushButton("Clear Log",this);retry->setEnabled(false);hold->setEnabled(false);resume->setEnabled(false);stop->setEnabled(false);for(auto*b:{start,retry,hold,resume,stop,clear})buttons->addWidget(b);main->addLayout(buttons);
        log=new QTextEdit(this);log->setReadOnly(true);log->setMaximumHeight(130);main->addWidget(log);proc=new QProcess(this);
        connect(start,&QPushButton::clicked,this,&RunwayTab::startController);connect(stop,&QPushButton::clicked,this,&RunwayTab::stopController);connect(retry,&QPushButton::clicked,this,&RunwayTab::retrySelected);connect(clear,&QPushButton::clicked,log,&QTextEdit::clear);connect(proc,&QProcess::readyReadStandardOutput,this,&RunwayTab::readOutput);connect(proc,&QProcess::readyReadStandardError,this,&RunwayTab::readOutput);connect(proc,QOverload<int,QProcess::ExitStatus>::of(&QProcess::finished),this,&RunwayTab::finished);
    }
private slots:
    void startController(){reset();QString dir=QDir::cleanPath(QCoreApplication::applicationDirPath()+"/../m1_runway");if(!QDir(dir).exists("controller"))dir=QDir::cleanPath(QDir::currentPath()+"/m1_runway");proc->setWorkingDirectory(dir);log->append("--- Starting M1 controller ---");proc->start("./controller");if(!proc->waitForStarted(2000)){log->append("ERROR: controller could not start");return;}running=true;status->setText("Status: <b>RUNNING</b>");start->setEnabled(false);stop->setEnabled(true);hold->setEnabled(true);resume->setEnabled(true);QTimer::singleShot(250,this,[this]{sendFlight("FL901 CALL901 8 2 64\n");});}
    void stopController(){if(proc->state()==QProcess::Running){log->append("--- SIGINT sent ---");::kill((pid_t)proc->processId(),SIGINT);}}
    void retrySelected(){int r=legTable->currentRow();if(r<0)return;QString id=legTable->item(r,0)->text(),leg=legTable->item(r,1)->text();sendFlight("" );QFile f("/tmp/atc_retry");if(f.open(QIODevice::WriteOnly)){f.write((id+" "+leg+"\n").toUtf8());f.close();log->append("Retry requested: "+id+" leg "+leg);}}
    void readOutput(){for(const QString&line:QString::fromLocal8Bit(proc->readAllStandardOutput()+proc->readAllStandardError()).split('\n',QString::SkipEmptyParts)){log->append(line);parse(line);}}
    void finished(int code,QProcess::ExitStatus){log->append(QString("--- M1 exited (%1) ---").arg(code));status->setText("Status: <b>IDLE</b>");start->setEnabled(true);stop->setEnabled(false);hold->setEnabled(false);resume->setEnabled(false);running=false;}
private:
    QLabel*status;RunwayCanvas*canvas;QProgressBar*overall;QTableWidget*legTable;QTextEdit*log;QPushButton*start,*retry,*hold,*resume,*stop,*clear;QProcess*proc;bool running=false;QMap<QString,int> progress;
    void reset(){canvas->reset();legTable->setRowCount(0);overall->setValue(0);progress.clear();log->clear();}
    void sendFlight(const QString&s){if(s.isEmpty())return;QFile f("/tmp/atc_flights");if(f.open(QIODevice::WriteOnly)){f.write(s.toUtf8());f.close();}}
    void row(const QString&id,const QString&leg,const QString&state,int pct){int found=-1;for(int r=0;r<legTable->rowCount();r++)if(legTable->item(r,0)->text()==id&&legTable->item(r,1)->text()==leg)found=r;if(found<0){found=legTable->rowCount();legTable->insertRow(found);legTable->setItem(found,0,new QTableWidgetItem(id));legTable->setItem(found,1,new QTableWidgetItem(leg));legTable->setItem(found,2,new QTableWidgetItem(state));legTable->setItem(found,3,new QTableWidgetItem(QString::number(pct)+"%"));}else{legTable->item(found,2)->setText(state);legTable->item(found,3)->setText(QString::number(pct)+"%");}if(state=="FAILED")legTable->item(found,2)->setBackground(QColor(255,150,150));else if(state=="DONE")legTable->item(found,2)->setBackground(QColor(170,240,180));else legTable->item(found,2)->setBackground(QColor(255,235,170));}
    void parse(const QString&line){QRegularExpression p("LEG_PROGRESS\\s+(\\S+)\\s+(\\d+)\\s+(\\d+)");auto m=p.match(line);if(m.hasMatch()){QString id=m.captured(1),leg=m.captured(2);int pct=m.captured(3).toInt();canvas->setState(id,"RUNNING");row(id,leg,"RUNNING",pct);int sum=0;for(auto v:progress)sum+=v;progress[id+":"+leg]=pct;sum=0;for(auto v:progress)sum+=v;overall->setValue(progress.isEmpty()?0:sum/progress.size());status->setText("Status: <b>Tracking "+id+" leg "+leg+"</b>");return;}QRegularExpression done("(LEG_FINISHED|LEG_FAILED|LEG_RETRY)\\s+(\\S+)\\s+(\\d+)");m=done.match(line);if(m.hasMatch()){QString kind=m.captured(1),id=m.captured(2),leg=m.captured(3);bool ok=kind=="LEG_FINISHED";row(id,leg,ok?"DONE":(kind=="LEG_FAILED"?"FAILED":"RETRYING"),ok?100:0);canvas->setState(id,ok?"DONE":"FAILED");retry->setEnabled(!ok);return;}QRegularExpression fc("FLIGHT_COMPLETE\\s+(\\S+)\\s+(\\d+)/(\\d+)");m=fc.match(line);if(m.hasMatch()){canvas->setState(m.captured(1),"DONE");overall->setValue(100);status->setText("Status: <b>Flight complete</b>");}}
};
