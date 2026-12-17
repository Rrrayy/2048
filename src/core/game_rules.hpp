#pragma once

#include<array>
#include<cstdint>

#include"game_types.hpp"

namespace tide::core{   

    enum class MoveStatus{moved,unchanged,invalid_state}; // 纯方向模拟的处理结果，不包含随机落块。

    // 保存单次方向模拟的棋盘、增分和移动事件。
    struct MoveResult{
        MoveStatus status=MoveStatus::invalid_state; //模拟结果
        Board board{};                               //模拟后的棋盘
        std::uint64_t score_gained=0;                //本次合并增加的分数
        TurnEvents events{};                         //移动和合并事件，不包含随机落块
    };

    // 按上、左、下、右顺序保存当前可执行的方向。
    struct LegalMoveList{
        std::array<Direction,4> directions{};        //合法方向列表
        std::uint8_t count=0;                        //合法方向数量
    };

    [[nodiscard]] GameState start_game(std::uint32_t seed); // 用固定种子初始化棋盘和两个初始方块。
    [[nodiscard]] MoveResult simulate_move(const Board& board,Direction direction); // 复制棋盘并只模拟压紧、合并和计分。
    [[nodiscard]] LegalMoveList legal_moves(const Board& board); // 过滤出能改变棋盘的方向。
    [[nodiscard]] TurnResult apply_turn(const GameState& state,Direction direction); // 提交有效移动、随机落块并更新整局状态。

}
