#include"ai_worker.hpp"

#include<exception>

namespace tide::app{

    SearchResponse AiWorker::evaluate_request(const SearchRequest& request){
        // 先复制请求标识，成功和失败路径都能原样回传给控制器。
        SearchResponse response{};
        response.request_id=request.request_id;
        response.session_id=request.session_id;
        response.revision=request.revision;
        response.purpose=request.purpose;

        try{
            if(request.purpose==SearchPurpose::analyze_strategies){
                // 三种策略依次读取同一棋盘，分析过程不会推进主局状态。
                constexpr std::array<tide::ai::Strategy,3> strategies={
                    tide::ai::Strategy::random,
                    tide::ai::Strategy::greedy,
                    tide::ai::Strategy::expectimax
                };
                for(std::size_t index=0;index<strategies.size();index++){
                    if(request.cancel_requested&&request.cancel_requested->load(std::memory_order_relaxed)){
                        response.error="analysis cancelled";
                        return response;
                    }
                    tide::ai::SearchConfig config=request.config; //复制配置，避免改写原请求
                    config.strategy=strategies[index];             //当前分析项使用的策略
                    response.results[index]=tide::ai::choose_move(
                        request.board,config,request.cancel_requested);
                    if(response.results[index].status==tide::ai::SearchStatus::cancelled){
                        response.error="analysis cancelled";
                        return response;
                    }
                }
            }else{
                // enum 值作为结果数组下标，先验证范围以防止非法配置越界。
                const std::size_t strategy_index=static_cast<std::size_t>(request.config.strategy);
                if(strategy_index>=response.results.size()){
                    response.error="invalid search strategy";
                    return response;
                }
                response.results[strategy_index]=tide::ai::choose_move(
                    request.board,request.config,request.cancel_requested);
            }
            response.succeeded=true;
        }catch(const std::exception& error){
            response.error=error.what();
        }catch(...){
            response.error="unknown AI worker failure";
        }

        return response;
    }

}
