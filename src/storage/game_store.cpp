#include"game_store.hpp"

#include<limits>

namespace tide::storage{

    namespace{

        QString settings_error_message(QSettings::Status status,const QString& path,const QString& action){
            QString reason;
            switch(status){
            case QSettings::AccessError:
                reason=QStringLiteral("设置文件无法读取或写入");
                break;
            case QSettings::FormatError:
                reason=QStringLiteral("设置文件格式损坏");
                break;
            case QSettings::NoError:
                return {};
            }

            return QStringLiteral("%1失败：%2（%3）").arg(action,reason,path);
        }

    }

    GameStore::GameStore(QSettings& settings):settings_(settings){}

    std::uint64_t GameStore::load_best_score(){
        // 缺省键按零分读取，旧值类型错误时也安全回落。
        const QVariant stored=settings_.value("best_score/classic",QVariant::fromValue<qulonglong>(0));
        if(settings_.status()!=QSettings::NoError){
            last_error_=settings_error_message(settings_.status(),settings_.fileName(),QStringLiteral("最高分读取"));
            return 0;
        }

        bool valid=false;
        const qulonglong score=stored.toULongLong(&valid);
        if(!valid){
            last_error_=QStringLiteral("最高分设置无效，已按 0 分读取");
            return 0;
        }

        last_error_.clear();
        return static_cast<std::uint64_t>(score);
    }

    bool GameStore::save_best_score(std::uint64_t score){
        // sync 后检查状态，确保调用方知道最高分是否真的写入。
        settings_.setValue("best_score/classic",QVariant::fromValue<qulonglong>(score));
        settings_.sync();
        if(settings_.status()!=QSettings::NoError){
            last_error_=settings_error_message(settings_.status(),settings_.fileName(),QStringLiteral("最高分保存"));
            return false;
        }

        last_error_.clear();
        return true;
    }

    QString GameStore::last_error()const{
        return last_error_;
    }

}
