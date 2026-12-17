#pragma once

#include"../ai/search.hpp"

#include<array>
#include<cstdint>
#include<memory>
#include<string>

namespace tide::app{

    // 区分要提交一步的搜索与只用于展示的多策略对照。
    enum class SearchPurpose:std::uint8_t{automatic_move,analyze_strategies};

    // 通过值快照把主线程棋盘与后台搜索隔离开。
    struct SearchRequest{
        std::uint64_t request_id=0;                     //单次任务编号，用于拒绝重复响应
        std::uint64_t session_id=0;                     //棋局编号，用于拒绝重开前的旧响应
        std::uint64_t revision=0;                       //棋盘版本，用于拒绝过期快照的结果
        tide::core::Board board{};                      //搜索开始时的棋盘副本
        tide::ai::SearchConfig config{};                 //策略、权重与搜索预算
        SearchPurpose purpose=SearchPurpose::automatic_move; //决定自动走棋或仅分析
        std::shared_ptr<std::atomic_bool> cancel_requested{}; //主线程与搜索循环共享的取消信号
    };

    // 搜索返回值同样携带标识，供主线程验证是否仍能使用。
    struct SearchResponse{
        std::uint64_t request_id=0;
        std::uint64_t session_id=0;
        std::uint64_t revision=0;
        SearchPurpose purpose=SearchPurpose::automatic_move;
        std::array<tide::ai::SearchResult,3> results{}; //依随机、贪心、Expectimax 顺序存放
        bool succeeded=false;                           //标记调用是否完整返回
        std::string error{};                            //失败原因，供界面显示与调试
    };

    class AiWorker{
    public:
        [[nodiscard]] static SearchResponse evaluate_request(const SearchRequest& request);
    };

}
