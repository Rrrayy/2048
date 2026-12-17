#pragma once

#include"../core/game_types.hpp"
#include"board_evaluation.hpp"

#include<array>
#include<atomic>
#include<cstdint>
#include<memory>
#include<optional>

namespace tide::ai{

    enum class Strategy{random,greedy,expectimax};

    enum class SearchStatus{completed,budget_fallback,cancelled,no_legal_moves,invalid_input};

    // 配置一次自动决策使用的策略、搜索边界、估值权重和独立策略随机状态。
    struct SearchConfig{
        Strategy strategy=Strategy::expectimax;       //搜索策略
        std::uint8_t max_depth=5;                     //冻结 Expectimax 配置的最大玩家行动层数
        std::uint64_t node_budget=100000;             //冻结配置每次决策的展开节点上限
        std::uint32_t time_budget_ms=500;              //默认桌面搜索时间预算，离线跑分可设为0
        EvaluationWeights weights{};                  //棋盘估值权重
        std::uint32_t policy_rng_state=1;             //策略自身的随机状态。             //策略自身的随机状态
    };

    // 描述一个方向的合法性、估值和完整计算后的一步终局风险。
    struct DirectionAnalysis{
        bool legal=false;                             //方向是否能改变棋盘
        double estimate=0.0;                          //该方向的搜索估值
        std::optional<double> terminal_risk{};        //未完成时为空，完成后为0到1
    };

    // 返回统一自动决策结果和搜索诊断信息。
    struct SearchResult{
        SearchStatus status=SearchStatus::invalid_input; //本次搜索状态
        std::optional<tide::core::Direction> direction{}; //可执行的推荐方向
        std::array<DirectionAnalysis,4> directions{};   //按上、左、下、右保存候选分析
        std::uint8_t completed_depth=0;                //最后完成的完整玩家层数
        std::uint64_t nodes=0;                         //处理过的搜索节点数
        double elapsed_ms=0.0;                         //实际搜索耗时
        std::uint32_t policy_rng_state=0;               //策略专用 RNG 的后续状态
    };

    // 从棋盘快照计算一次随机、贪心或 Expectimax 决策。
    [[nodiscard]] SearchResult choose_move(
        const tide::core::Board& board,
        const SearchConfig& config,
        const std::shared_ptr<std::atomic_bool>& cancel_requested
    );

}
