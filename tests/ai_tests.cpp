#include"../src/ai/board_evaluation.hpp"
#include"../src/ai/search.hpp"
#include"../src/core/game_rules.hpp"
#include"../src/core/random_spawn.hpp"

#include<array>
#include<cmath>
#include<cstdint>
#include<iostream>
#include<limits>
#include<memory>
#include<string>

namespace{

    using namespace tide::ai;
    using namespace tide::core;

    // 测试用例用人类数值填写，evaluate/search 收到的仍是指数棋盘。
    using TestBoard=std::array<std::uint64_t,16>;

    bool expect(bool condition,const std::string& test_name,const std::string& detail){
        if(condition){
            std::cout<<"[PASS] "<<test_name<<'\n';
            return true;
        }

        std::cerr<<"[FAIL] "<<test_name<<": "<<detail<<'\n';
        return false;
    }

    Board make_board(const TestBoard& values){
        Board board{};

        for(std::size_t index=0;index<values.size();index++){
            std::uint64_t value=values[index];
            while(value>1&&value%2==0){
                board[index]++;
                value/=2;
            }
        }

        return board;
    }

    bool close_to(double actual,double expected){
        return std::abs(actual-expected)<1e-10;
    }

    bool test_evaluation_features_and_weights(){
        // 有序、违背顺序和全空三个棋盘覆盖主要特征与边界。
        const Board ordered=make_board({
            2,4,8,16,0,0,0,0,0,0,0,0,0,0,0,0
        });
        const Board irregular=make_board({
            2,16,4,8,0,0,0,0,0,0,0,0,0,0,0,0
        });
        const Board merge_ready=make_board({
            2,2,4,4,0,0,0,0,0,0,0,0,0,0,0,0
        });
        const Board empty{};
        const EvaluationResult ordered_result=evaluate(ordered,EvaluationWeights{});
        const EvaluationResult irregular_result=evaluate(irregular,EvaluationWeights{});
        const EvaluationResult merge_result=evaluate(merge_ready,EvaluationWeights{});
        const EvaluationResult empty_result=evaluate(empty,EvaluationWeights{});

        EvaluationWeights changed_weights{};
        changed_weights.max_tile_in_corner=3.0;
        const EvaluationResult changed_result=evaluate(ordered,changed_weights);

        return expect(close_to(ordered_result.features.empty_cells,12.0)&&
                close_to(ordered_result.features.monotonicity_violation,0.0)&&
                close_to(ordered_result.features.neighbor_difference,0.25)&&
                ordered_result.features.max_tile_in_corner==1.0&&
                ordered_result.features.merge_potential==0.0&&
                ordered_result.features.positional_gradient>0.0&&
                close_to(ordered_result.features.max_tile_progress,4.0/11.0)&&
                close_to(ordered_result.total_estimate,1600000.0+12.0*540.0-22.0*(1.0+std::pow(2.0,3.5)+std::pow(3.0,3.5)+std::pow(4.0,3.5))),
            "人工估值计算","棋盘七项特征与总估值应匹配手算结果")&&
            expect(close_to(merge_result.features.merge_potential,4.0)&&
                close_to(merge_result.total_estimate,1600000.0+12.0*540.0+4.0*700.0-22.0*(2.0+2.0*std::pow(2.0,3.5))),
            "相邻合并潜力","两个可合并相邻对按各自权重计入总估值")&&
            expect(close_to(irregular_result.features.monotonicity_violation,240.0)&&
                irregular_result.features.max_tile_in_corner==0.0,
            "单调性违背与贴角","[1,4,2,3] 最大块不在角落时特征应匹配计算结果")&&
            expect(empty_result.features.empty_cells==16.0&&
                empty_result.features.monotonicity_violation==0.0&&
                empty_result.features.neighbor_difference==0.0&&
                empty_result.features.max_tile_in_corner==0.0&&
                empty_result.features.max_tile_progress==0.0&&
                empty_result.features.positional_gradient==0.0&&
                empty_result.features.merge_potential==0.0,
            "空棋盘特征边界","空棋盘空格率为1，其余特征为0")&&
            expect(ordered_result.features.empty_cells==changed_result.features.empty_cells&&
                ordered_result.features.neighbor_difference==changed_result.features.neighbor_difference&&
                close_to(changed_result.total_estimate-ordered_result.total_estimate,3.0),
            "自定义权重","传入新权重应重算总估值，不改变棋盘特征");
    }

    bool test_expectimax_weighted_sum(){
        // 先用固定叶值核对期望公式，再与真实搜索根节点交叉验证。
        const Board two_empty=make_board({
            2,2,0,2,2,2,2,2,2,2,2,2,2,2,2,0
        });
        const SpawnBranches fixed_branches=enumerate_spawns(two_empty);
        constexpr std::array<double,4> fixed_leaf_values={10.0,0.0,4.0,-2.0}; //与两个空格对应的四个落块叶值
        double fixed_expected=0.0; //按0.45、0.05、0.45、0.05手算期望
        for(std::uint8_t index=0;index<fixed_branches.count;index++){
            fixed_expected+=fixed_branches.branches[index].probability*fixed_leaf_values[index];
        }

        const Board board=make_board({
            2,4,8,16,4,8,16,2,8,16,4,8,16,0,8,2
        });
        const MoveResult left_move=simulate_move(board,Direction::left);
        const SpawnBranches branches=enumerate_spawns(left_move.board);
        double expected_value=0.0;
        double equal_weight_value=0.0; //错误等权计算作为负向对照

        for(std::uint8_t index=0;index<branches.count;index++){
            Board child=left_move.board;
            child[branches.branches[index].index]=branches.branches[index].exponent;
            const double leaf_value=evaluate(child,EvaluationWeights{}).total_estimate;
            expected_value+=branches.branches[index].probability*leaf_value;
            equal_weight_value+=leaf_value/static_cast<double>(branches.count);
        }

        SearchConfig config{};
        config.strategy=Strategy::expectimax;
        config.max_depth=1;
        config.node_budget=10000;
        const auto cancel=std::make_shared<std::atomic_bool>(false);
        const SearchResult result=choose_move(board,config,cancel);
        const DirectionAnalysis& left_analysis=result.directions[static_cast<std::uint8_t>(Direction::left)];
        double best_estimate=-std::numeric_limits<double>::infinity();
        Direction expected_direction=Direction::up;
        for(std::uint8_t index=0;index<4;index++){
            if(result.directions[index].legal&&result.directions[index].estimate>best_estimate){
                best_estimate=result.directions[index].estimate;
                expected_direction=static_cast<Direction>(index);
            }
        }

        return expect(fixed_branches.count==4&&close_to(fixed_expected,6.2),
            "固定叶值加权和","10、0、4、-2按0.45、0.05、0.45、0.05加权应为6.2")&&
            expect(result.status==SearchStatus::completed&&result.completed_depth==1,
            "Expectimax 深度一完成","完整预算应完成一层搜索")&&
            expect(left_analysis.legal&&close_to(left_analysis.estimate,expected_value),
            "机会节点加权和","向左估值应等于真实落块分支按概率加权结果")&&
            expect(!close_to(expected_value,equal_weight_value),
            "错误等权应改变结果","把90%与10%改成等权平均应与真实期望不同")&&
            expect(result.direction.has_value()&&*result.direction==expected_direction,
            "四方向估值排序","根节点应选择完整同层估值最高的合法方向");
    }

    bool test_tied_direction_order(){
        Board board{};
        board[5]=1;
        SearchConfig config{};
        config.strategy=Strategy::greedy;
        const auto cancel=std::make_shared<std::atomic_bool>(false);
        const SearchResult result=choose_move(board,config,cancel);

        const double up=result.directions[static_cast<std::uint8_t>(Direction::up)].estimate;
        const double left=result.directions[static_cast<std::uint8_t>(Direction::left)].estimate;
        const double down=result.directions[static_cast<std::uint8_t>(Direction::down)].estimate;
        const double right=result.directions[static_cast<std::uint8_t>(Direction::right)].estimate;

        return expect(close_to(up,left)&&close_to(left,down)&&close_to(down,right),
            "对称棋盘方向同分","中心单块移动到四边得到对称的相同估值")&&
            expect(result.direction.has_value()&&*result.direction==Direction::up,
            "同分顺序","估值相同时按上、左、下、右优先选上");
    }

    bool test_dead_board(){
        const Board board=make_board({
            2,4,2,4,4,2,4,2,2,4,2,4,4,2,4,2
        });
        SearchConfig config{};
        const auto cancel=std::make_shared<std::atomic_bool>(false);
        const SearchResult result=choose_move(board,config,cancel);

        return expect(result.status==SearchStatus::no_legal_moves&&!result.direction.has_value(),
            "终局无推荐","满盘无合并时应返回无合法方向且不提供推荐");
    }

    bool test_random_policy_state(){
        const Board board=make_board({
            2,2,2,2,4,8,16,32,64,128,256,512,1024,2048,4096,8192
        });
        SearchConfig config{};
        config.strategy=Strategy::random;
        config.policy_rng_state=24680;
        const std::uint32_t original_policy_state=config.policy_rng_state;
        const auto cancel=std::make_shared<std::atomic_bool>(false);
        const SearchResult first=choose_move(board,config,cancel);
        SearchConfig next_config=config;
        next_config.policy_rng_state=first.policy_rng_state;
        const SearchResult second=choose_move(board,next_config,cancel);
        const SearchResult replay=choose_move(board,config,cancel);

        return expect(first.direction.has_value()&&second.direction.has_value(),
            "随机策略选择合法方向","随机基线应从合法方向中选出一步")&&
            expect(first.policy_rng_state!=original_policy_state&&
                second.policy_rng_state!=first.policy_rng_state&&
                replay.policy_rng_state==first.policy_rng_state&&replay.direction==first.direction,
            "策略随机状态独立输入输出","相同输入可复现，传回后续状态可继续推进且原配置不变");
    }

    bool test_budget_fallback(){
        // 节点预算设为1，验证不完整深度不会覆盖合法的贪心回退方向。
        const Board board=make_board({
            2,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0
        });
        SearchConfig config{};
        config.strategy=Strategy::expectimax;
        config.max_depth=4;
        config.node_budget=1;
        const auto cancel=std::make_shared<std::atomic_bool>(false);
        const SearchResult result=choose_move(board,config,cancel);
        SearchConfig greedy=config;
        greedy.strategy=Strategy::greedy;
        const SearchResult baseline=choose_move(board,greedy,cancel);

        return expect(result.status==SearchStatus::budget_fallback&&result.completed_depth==0,
            "低预算回退状态","第一层未完成时应报告预算回退和深度0")&&
            expect(result.direction.has_value()&&baseline.direction==result.direction,
            "低预算合法回退","第一层未完成时应返回预先计算的贪心方向");
    }

    bool test_cancellation(){
        // 已置位的取消令牌必须让搜索返回空方向，防止调用方误提交。
        const Board board=make_board({
            2,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0
        });
        SearchConfig config{};
        auto cancel=std::make_shared<std::atomic_bool>(true);
        const SearchResult result=choose_move(board,config,cancel);

        return expect(result.status==SearchStatus::cancelled&&!result.direction.has_value(),
            "取消结果不可提交","已取消的搜索不得返回可执行方向");
    }

    bool test_non_finite_weights_rejected(){
        Board board{};
        board[5]=1;
        SearchConfig config{};
        const auto cancel=std::make_shared<std::atomic_bool>(false);

        config.weights.neighbor_difference=std::numeric_limits<double>::quiet_NaN();
        const SearchResult nan_result=choose_move(board,config,cancel);
        config.weights.neighbor_difference=std::numeric_limits<double>::infinity();
        const SearchResult infinite_result=choose_move(board,config,cancel);

        return expect(nan_result.status==SearchStatus::invalid_input&&!nan_result.direction.has_value(),
            "拒绝 NaN 估值权重","非数权重不能进入启发式比较和方向排序")&&
            expect(infinite_result.status==SearchStatus::invalid_input&&!infinite_result.direction.has_value(),
            "拒绝无穷估值权重","无穷权重应明确报告无效输入");
    }

    bool test_terminal_risk_and_input_immutability(){
        // 风险检查覆盖10%、0%和预算不足三种值语义。
        const Board risk_board=make_board({
            2,4,8,16,4,8,16,2,8,16,4,8,16,0,8,2
        });
        const Board original_board=risk_board;
        GameState main_state{};
        main_state.board=risk_board;
        main_state.score=512;
        main_state.rng_state=initialize_rng(98765);
        const GameState original_state=main_state;

        SearchConfig config{};
        config.max_depth=1;
        config.node_budget=10000;
        config.policy_rng_state=24680;
        const std::uint32_t original_policy_rng=config.policy_rng_state;
        const auto cancel=std::make_shared<std::atomic_bool>(false);
        const SearchResult result=choose_move(risk_board,config,cancel);
        const auto& left_risk=result.directions[static_cast<std::uint8_t>(Direction::left)].terminal_risk;

        Board open_board{};
        open_board[5]=1;
        const SearchResult open_result=choose_move(open_board,config,cancel);
        const auto& open_risk=open_result.directions[static_cast<std::uint8_t>(Direction::up)].terminal_risk;

        SearchConfig stopped_config=config;
        stopped_config.node_budget=1;
        const SearchResult stopped_result=choose_move(risk_board,stopped_config,cancel);
        const auto& stopped_risk=stopped_result.directions[static_cast<std::uint8_t>(Direction::left)].terminal_risk;

        return expect(left_risk.has_value()&&close_to(*left_risk,0.1),
            "真实一步终局风险","文档给定棋盘左移后一步终局风险应为10%")&&
            expect(open_risk.has_value()&&*open_risk==0.0,
            "零风险与缺失值区分","已完整检查的安全分支应报告0，而不是空值")&&
            expect(stopped_result.status==SearchStatus::budget_fallback&&stopped_risk.has_value(),
            "未完成风险保留空值","节点预算耗尽时风险不能错误显示0")&&
            expect(risk_board==original_board&&main_state.board==original_state.board&&
                main_state.score==original_state.score&&main_state.rng_state==original_state.rng_state&&
                config.policy_rng_state==original_policy_rng,
            "搜索不修改原盘和随机状态","搜索与风险分析只读棋盘，不推进主局或配置中的 RNG");
    }

}

int main(){
    const std::array tests={
        test_evaluation_features_and_weights,
        test_expectimax_weighted_sum,
        test_tied_direction_order,
        test_dead_board,
        test_random_policy_state,
        test_budget_fallback,
        test_cancellation,
        test_non_finite_weights_rejected,
        test_terminal_risk_and_input_immutability
    };
    bool all_passed=true;

    for(const auto test:tests){
        all_passed=test()&&all_passed;
    }

    return all_passed?0:1;
}
