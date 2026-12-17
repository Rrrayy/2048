#pragma once

#include"../core/game_types.hpp"

namespace tide::ai{

    // 保存手工 Expectimax 估值使用的奖励和惩罚权重。
    struct EvaluationWeights{
        double empty_cells=540.0;                    //每个空格的生存空间奖励
        double monotonicity_violation=-47.0;          //高阶方块排列违背的惩罚
        double neighbor_difference=0.0;               //邻接指数差的附加惩罚
        double max_tile_in_corner=0.0;                 //最大方块位于角落的附加奖励
        double max_tile_progress=0.0;                  //最大方块指数的附加奖励
        double positional_gradient=0.0;                 //蛇形位置的附加奖励
        double merge_potential=700.0;                   //行列压紧后可合并序列的奖励
        double tile_rank_sum=-22.0;                     //棋盘方块指数幂和的惩罚
    };

    // 保存棋盘特征，total_estimate 与实际游戏分数相互独立。
    struct BoardFeatures{
        double empty_cells=0.0;                         //空格数量，范围0到16
        double monotonicity_violation=0.0;              //行列中较小方向的四次幂违背量之和
        double neighbor_difference=0.0;                 //非空相邻方块的平均指数差并归一化
        double max_tile_in_corner=0.0;                  //最大方块位于角落时为1
        double max_tile_progress=0.0;                   //最大指数除以11，11表示2048
        double positional_gradient=0.0;                  //四种蛇形排列中的最佳归一化得分
        double merge_potential=0.0;                      //行列压紧后可合并的同级方块序列数
        double tile_rank_sum=0.0;                        //所有非空方块指数的3.5次幂之和
    };

    // 同时返回全部特征与合成后的棋盘估值。
    struct EvaluationResult{
        BoardFeatures features{};                       //本次估值的分项值
        double total_estimate=0.0;                       //包含生存基值的启发式估值
    };

    [[nodiscard]] EvaluationResult evaluate(const tide::core::Board& board,const EvaluationWeights& weights);

}
