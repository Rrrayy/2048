#pragma once

#include<QSettings>

#include<cstdint>

namespace tide::storage{

    class GameStore{
    public:
        explicit GameStore(QSettings& settings);

        [[nodiscard]] std::uint64_t load_best_score();
        [[nodiscard]] bool save_best_score(std::uint64_t score);
        [[nodiscard]] QString last_error()const;

    private:
        QSettings& settings_;                            //由应用或测试创建并拥有
        QString last_error_{};                           //最近一次读取或写入失败原因
    };

}
