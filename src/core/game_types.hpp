#pragma once

#include<array>
#include<cstdint>

namespace tide::core{

    using Board=std::array<std::uint8_t,16>; // 行优先保存指数，0为空，指数 n 表示 2 的 n 次方。

    enum class Direction{up,left,down,right}; // 顺序固定，搜索同分时按此顺序决胜。
    enum class GameStatus{playing,game_over}; // 整局是否仍存在合法移动。
    enum class TurnStatus{moved,unchanged,game_over_rejected,invalid_state}; // 单次回合提交的处理结果。

    // 保存一局当前棋盘及规则运行所需的状态。
    struct GameState{
        Board board{};                              //当前棋盘，0表示空格
        std::uint64_t score=0;                      //当前总分
        std::uint64_t turn=0;                       //有效回合数
        std::uint32_t rng_state=0;                  //随机数状态
        bool reached_2048=false;                    //是否达到2048
        GameStatus status=GameStatus::playing;      //整局状态
    };

    // 描述一个方块从源格移动到目标格。
    struct MoveEvent{
        std::uint8_t source_index=0;                //移动前所在格
        std::uint8_t target_index=0;                //移动后所在格
        std::uint8_t exponent=0;                    //移动方块的指数
    };

    // 描述两个方块合并后的目标、指数和得分。
    struct MergeEvent{
        std::array<std::uint8_t,2> source_indices{};    //参与合并的两个源格
        std::uint8_t target_index=0;                    //合并后所在格
        std::uint8_t result_exponent=0;                 //合并后的指数
        std::uint64_t score_gained=0;                   //本次合并增加的分数
    };

    // 描述随机生成的新方块。
    struct SpawnEvent{
        std::uint8_t index=0;                       //新方块所在格
        std::uint8_t exponent=0;                    //新方块的指数
    };

    // 汇总一个回合产生的移动、合并和生成事件。
    struct TurnEvents{
        std::array<MoveEvent,16> moves{};               //本回合的移动事件
        std::uint8_t move_count=0;                      //有效移动事件数量
        std::array<MergeEvent,8> merges{};              //本回合的合并事件
        std::uint8_t merge_count=0;                     //有效合并事件数量
        SpawnEvent spawn{};                             //本回合生成的方块
        bool has_spawn=false;                           //本回合是否生成方块
    };

    // 返回一次回合操作的状态、棋局和事件。
    struct TurnResult{
        TurnStatus status=TurnStatus::invalid_state; //本次操作的处理结果
        GameState state{};                           //操作后的状态或原状态
        std::uint64_t score_gained=0;                //本回合增加的总分
        TurnEvents events{};                         //本回合产生的事件
    };

}
