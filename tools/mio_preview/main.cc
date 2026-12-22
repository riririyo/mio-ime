#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QImage>
#include <QListWidget>
#include <QPixmap>
#include <QPushButton>
#include <QStyleFactory>
#include <QTimer>
#include <QPalette>
#include <QFont>
#include <fstream>
#include <functional>
#include <cstdlib>
#include "gui/config_dialog/monthly_recap_dialog.h"
#include "gui/config_dialog/typing_history_dialog.h"
#include "gui/config_dialog/welcome_dialog.h"
#include "session/monthly_recap.h"
#include "session/typing_history.h"
#include "absl/time/clock.h"
using namespace mozc;
static QString out;
static void Shot(QWidget* w,const QString&n){ QApplication::processEvents(); w->grab().save(out+"/"+n+".png"); }
static session::RecapData Month(const char* m,double k,bool now){ std::string s="month\t"+std::string(m)+"\nchars\t"+std::to_string((int64_t)(84213*k))+"\nkeys\t"+std::to_string((int64_t)(19640*k))+"\npicks\t"+std::to_string((int64_t)(1284*k))+"\nnotified\t1\n";
 auto A=[&](const char*a,int v){s+="app\t"+std::string(a)+"\t"+std::to_string((int64_t)(v*k))+"\n";};
 A("chrome.exe",38400);A("Discord.exe",21900);A("Code.exe",12700);A("notepad.exe",6100);A("WINWORD.EXE",3400);
 auto W=[&](const char*a,int v){s+="word\t"+std::string(a)+"\t"+std::to_string((int64_t)(v*k)+1)+"\n";};
 W("今日",212);W("確認",187);W("デザイン",164);W("明日",139);W("動画",121);W("変換",98); W(now?"水脈":"課題",84);W("リリース",73);W("授業",66);W("更新",58);W("北海道",41);W("レポート",33);W("プレゼンテーション資料",22);
 auto P=[&](const char*a,int v){s+="phrase\t"+std::string(a)+"\t"+std::to_string((int64_t)(v*k)+3)+"\n";};
 P("とりあえず",46);P("いい感じ",31);P("そういえば",19);P("ありがとうございます",15);P("ちょっと待って",9);
 return session::RecapData::Parse(s); }
static void WriteFiles(const std::string&p){ system(("rm -rf "+p+"; mkdir -p "+p).c_str());
 std::ofstream(p+"/monthly_recap.dat")<<Month("2026-12",0.71,true).Serialize();
 std::ofstream(p+"/monthly_recap_prev.dat")<<Month("2026-11",1.0,false).Serialize();
 std::ofstream(p+"/monthly_recap_archive.dat")<<session::RecapData::SerializeMany({Month("2026-11",1.0,false),Month("2026-10",0.62,false)});
 int64_t n=absl::ToUnixMillis(absl::Now()); std::string s; auto E=[&](int ago,char k,const char*a,const char*t){ s+=std::to_string(n-ago*1000LL)+"\t"+std::to_string(n-ago*1000LL+1500)+"\t"+k+"\t"+a+"\t"+t+"\n";};
 E(9000,'t',"chrome.exe","水脈　意味");E(8800,'t',"chrome.exe","舟の通る道");
 E(4300,'t',"notepad.exe","買うもの\\n牛乳\\n卵\\n単三電池");
 E(1500,'t',"Discord.exe","今日の夜、新しい版を出すよ");E(1480,'d',"Discord.exe","明日の夜");E(1470,'t',"Discord.exe","ありがとう！");
 E(620,'t',"chrome.exe","＊＊＊＊＊＊＊＊");
 E(300,'t',"Code.exe","設定画面の余白をそろえる");
 E(130,'t',"notepad.exe","明日の会議は");E(120,'t',"notepad.exe","2時からです。");E(110,'d',"notepad.exe","2時");E(100,'t',"notepad.exe","3時からです。");E(80,'t',"notepad.exe","場所はいつもの部屋です。資料は前日までに送ります。もし都合が悪ければ、今日中に連絡してください。よろしくお願いします。");
 std::ofstream(p+"/typing_history.dat")<<s; }
int main(int c,char**v){ out=v[1]; std::string mode=v[2]; bool dark=c>3&&std::string(v[3])=="dark";
 QApplication::setStyle(QStyleFactory::create("fusion")); QApplication app(c,v); app.setFont(QFont("Yu Gothic UI",9));
 if(dark){ QPalette p; QColor w(32,32,32),b(45,45,45),t(255,255,255); for(auto r:{QPalette::Window,QPalette::Button})p.setColor(r,w); p.setColor(QPalette::Button,QColor(60,60,60)); p.setColor(QPalette::Base,b);p.setColor(QPalette::AlternateBase,w); for(auto r:{QPalette::WindowText,QPalette::Text,QPalette::ButtonText})p.setColor(r,t); p.setColor(QPalette::PlaceholderText,QColor(255,255,255,128)); p.setColor(QPalette::Highlight,QColor(0,120,212)); app.setPalette(p);}
 std::string prof=getenv("MIO_PROFILE")?getenv("MIO_PROFILE"):"/tmp/mio-profile"; if(mode=="empty") system(("rm -rf "+prof+";mkdir -p "+prof).c_str()); else WriteFiles(prof);
 QString sfx=dark?"-dark":"";
 auto dlg=[&]()->QWidget*{ for(auto*w:QApplication::topLevelWidgets()) if(w->isVisible()&&(qobject_cast<QDialog*>(w)||w->objectName()=="toast")) return w; return nullptr;};
 if(mode=="welcome"){ gui::WelcomeDialog d(nullptr); d.show(); for(int i=0;i<4;++i){ for(auto*s:d.findChildren<QWidget*>("stage")) s->setProperty("t",getenv("MIO_T")?atoi(getenv("MIO_T")):(i==0?3300:i==1?2200:2400)); Shot(&d,QString("welcome%1").arg(i+1)+sfx); for(auto*b:d.findChildren<QPushButton*>()) if(b->isDefault()||b->text().contains("つぎ")||b->text()=="次へ"){ b->click(); break;} } }
 if(mode=="recap"||mode=="empty"){ gui::MonthlyRecapDialog d(nullptr,mode=="recap"); d.show(); Shot(&d,"recap-"+QString::fromStdString(mode)+sfx); if(mode=="recap"){ for(auto*b:d.findChildren<QComboBox*>()) b->setCurrentIndex(0); Shot(&d,"recap-now"+sfx); auto a=Month("2026-11",1.0,false),b=Month("2026-10",0.62,false); gui::MonthlyRecapDialog::RenderImage(a,{},&b).save(out+"/recap-image.png"); gui::MonthlyRecapDialog::RenderImage(Month("2026-10",0.004,false),{},nullptr).save(out+"/recap-image-small.png"); } }
 if(mode=="history"||mode=="empty"){ gui::TypingHistoryDialog d(nullptr); d.show(); Shot(&d,"history-"+QString::fromStdString(mode)+sfx); }
 if(mode=="toast"){ QTimer::singleShot(600,[&]{ if(auto*w=dlg()){ Shot(w,"toast"+sfx);} QApplication::exit(0); ::exit(0);}); gui::RunMonthlyRecapToast(nullptr); }
 return 0; }
