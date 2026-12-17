#pragma once

#include<array>
#include<cstdint>

#include"game_types.hpp"

namespace tide::core{

    inline constexpr double spawn_two_probability=0.9;                  //生成2的概率
    inline constexpr double spawn_four_probability=0.1;                 //生成4的概率
    inline constexpr std::uint32_t zero_seed_replacement=0x6D2B79F5;    //零种子的替代值

    // 可能的落块位置、指数和概率。
    struct SpawnBranch{
        std::uint8_t index=0;                       //方块落入的格子
        std::uint8_t exponent=0;                    //生成方块的指数
        double probability=0.0;                     //该分支发生的概率
    };

    // 保存一次搜索需要枚举的全部落块分支。
    struct SpawnBranches{
        std::array<SpawnBranch,32> branches{};          //最多16个空格，每格对应2或4
        std::uint8_t count=0;                           //有效分支数量，无空格时为0
    };

    // 返回一次实际落块结果和更新后的随机状态。
    struct SpawnResult{
        bool has_spawn=false;                        //本次是否成功生成方块
        SpawnEvent event{};                          //生成事件，无空格时无效
        std::uint32_t next_rng_state=0;              //生成后的随机状态，无空格时保持输入状态
    };

    [[nodiscard]] std::uint32_t initialize_rng(std::uint32_t seed); // 把不允许的零状态映射为固定非零状态。
    [[nodiscard]] SpawnResult spawn_tile(const Board& board,std::uint32_t rng_state); // 实际随机落块并返回推进后的 RNG。
    [[nodiscard]] SpawnBranches enumerate_spawns(const Board& board); // 供搜索计算全部可能结果，不推进 RNG。

}
