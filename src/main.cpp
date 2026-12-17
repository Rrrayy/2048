#include"ui/main_window.hpp"

#include<QApplication>
#include<QSettings>

namespace{

    void migrate_saved_settings(QSettings& current){
        // 移植旧品牌下的界面设置，并尽量保留玩家已经取得的最高分。
        const auto import_legacy=[&current](const QString& organization,const QString& application){
            QSettings legacy(organization,application);
            legacy.sync();
            if(legacy.status()!=QSettings::NoError){
                return;
            }

            for(const QString& key:legacy.allKeys()){
                const QVariant old_value=legacy.value(key);
                if(key==QStringLiteral("best_score/classic")){
                    bool old_valid=false;
                    bool current_valid=false;
                    const qulonglong old_score=old_value.toULongLong(&old_valid);
                    const qulonglong current_score=current.value(key).toULongLong(&current_valid);
                    if(old_valid&&(!current_valid||old_score>current_score)){
                        current.setValue(key,old_score);
                    }
                }else if(!current.contains(key)){
                    current.setValue(key,old_value);
                }
            }
        };

        import_legacy(QStringLiteral("TideLab"),QStringLiteral("Grid Intelligence 2048"));
        import_legacy(QStringLiteral("TideLab"),QStringLiteral("2048 Tide Board"));
        current.sync();
    }

}

int main(int argc,char* argv[]){
    // 组织名与应用名决定 QSettings 在系统中的配置路径。
    QApplication::setOrganizationName(QStringLiteral("FanggeLab"));
    QApplication::setOrganizationDomain(QStringLiteral("fangge2048.local"));
    QApplication::setApplicationName(QStringLiteral("Fangge 2048"));
    QSettings::setDefaultFormat(QSettings::IniFormat);

    QApplication application(argc,argv);
    QSettings settings;
    migrate_saved_settings(settings);                                  //应用级配置句柄由入口拥有
    tide::ui::MainWindow window(settings);                //窗口与控制器在主线程创建
    window.show();
    // 事件循环负责窗口输入、绘制、动画和 Future 完成通知。
    return application.exec();
}
