#include"game_rules.hpp"
#include"random_spawn.hpp"

#include<array>
#include<cstdint>
#include<iostream>
#include<limits>
#include<string>

namespace{

    using namespace tide::core;
    // 测试输入使用玩家熟悉的方块数值，辅助函数再转成引擎指数。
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
            std::uint64_t value=values[index]; //逐次除以2，计数得到 log2(value)

            while(value>1&&value%2==0){
                board[index]++;
                value/=2;
            }
        }

        return board;
    }

    bool test_board_layout_and_copy(){
        GameState original{};
        original.board[0]=1;
        original.board[15]=11;
        GameState copy=original;
        copy.board[15]=12;

        return expect(original.board.size()==16&&original.board[0]==1&&original.board[15]==11,
            "棋盘索引范围","棋盘应有 16 格，并能访问索引 0 和 15")&&
            expect(copy.board[15]==12&&original.board[15]==11,
            "状态按值复制","修改副本不应改变原状态");
    }
    bool test_double_merge(){
        // 四个 2 应分成两对，各自合并一次，不能让新生成的 4 再合并。
        const Board input=make_board({
            2,2,2,2,0,0,0,0,0,0,0,0,0,0,0,0
        });
        const Board expected=make_board({
            4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0
        });
        const MoveResult result=simulate_move(input,Direction::left);

        return expect(result.status==MoveStatus::moved&&result.board==expected,
            "双合并结果","[2,2,2,2] 向左应得到 [4,4,0,0]")&&
            expect(result.score_gained==8&&result.events.merge_count==2,
            "双合并计分","应合并两次并增加 8 分")&&
            expect(result.events.merges[0].source_indices==std::array<std::uint8_t,2>{0,1}&&
                result.events.merges[0].target_index==0,
            "第一组合并事件","来源应为格 0、1，目标为格 0")&&
            expect(result.events.merges[1].source_indices==std::array<std::uint8_t,2>{2,3}&&
                result.events.merges[1].target_index==1,
            "第二组合并事件","来源应为格 2、3，目标为格 1")&&
            expect(input[0]==1&&input[1]==1&&input[2]==1&&input[3]==1,
            "模拟不修改原盘","模拟后输入棋盘应保持不变");
    }

    bool test_direction_mapping(){
        // 用四个角验证行优先索引在横向和纵向移动中的映射。
        const Board horizontal=make_board({
            2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
        });
        const Board right_expected=make_board({
            0,0,0,2,0,0,0,0,0,0,0,0,0,0,0,0
        });
        const MoveResult right_result=simulate_move(horizontal,Direction::right);

        const Board down_expected=make_board({
            0,0,0,0,0,0,0,0,0,0,0,0,2,0,0,0
        });
        const MoveResult down_result=simulate_move(horizontal,Direction::down);
        const Board bottom_source=make_board({
            0,0,0,0,0,0,0,0,0,0,0,0,2,0,0,0
        });
        const MoveResult up_result=simulate_move(bottom_source,Direction::up);
        const Board up_expected=make_board({
            2,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0
        });

        return expect(right_result.board==right_expected,
            "向右回写位置","格 0 的方块应移动到格 3")&&
            expect(down_result.board==down_expected,
            "向下回写位置","格 0 的方块应移动到格 12")&&
            expect(up_result.board==up_expected,
            "向上回写位置","格 12 的方块应移动到格 0");
    }

    bool test_no_chain_merge(){
        // 先合并左侧两个 2 后，原有的 4 仍应留在下一格。
        const Board input=make_board({
            2,2,4,0,0,0,0,0,0,0,0,0,0,0,0,0
        });
        const Board expected=make_board({
            4,4,0,0,0,0,0,0,0,0,0,0,0,0,0,0
        });
        const MoveResult result=simulate_move(input,Direction::left);

        return expect(result.board==expected&&result.score_gained==4&&result.events.merge_count==1,
            "新合并块不重复合并","[2,2,4,0] 向左应得到 [4,4,0,0]，只增加 4 分");
    }

    bool test_legal_moves_and_game_over(){
        const Board full_with_merge=make_board({
            2,2,4,8,4,8,2,4,8,4,8,2,2,8,4,8
        });
        const Board full_without_merge=make_board({
            2,4,2,4,4,2,4,2,2,4,2,4,4,2,4,2
        });
        const LegalMoveList merge_moves=legal_moves(full_with_merge);
        const LegalMoveList dead_moves=legal_moves(full_without_merge);
        GameState dead_state{};
        dead_state.board=full_without_merge;
        dead_state.status=GameStatus::game_over;
        const TurnResult rejected=apply_turn(dead_state,Direction::left);

        return expect(merge_moves.count>0,
            "满盘仍可合并","存在相邻相同方块时仍应有合法方向")&&
            expect(dead_moves.count==0,
            "满盘终局","相邻方块都不相同时应没有合法方向")&&
            expect(rejected.status==TurnStatus::game_over_rejected&&rejected.state.board==dead_state.board,
            "终局拒绝操作","终局操作应被拒绝并保留棋盘");
    }

    bool test_random_branches(){
        // 搜索枚举的落块分支概率总和应为1，且2与4按题目概率分配。
        const Board board=make_board({
            2,2,0,2,2,2,2,2,2,2,2,2,2,2,2,0
        });
        const SpawnBranches branches=enumerate_spawns(board);
        double probability_sum=0.0;

        for(std::uint8_t index=0;index<branches.count;index++){
            probability_sum+=branches.branches[index].probability;
        }

        const bool branch_values=branches.count==4&&
            branches.branches[0].index==2&&branches.branches[0].exponent==1&&
            branches.branches[1].index==2&&branches.branches[1].exponent==2&&
            branches.branches[2].index==15&&branches.branches[2].exponent==1&&
            branches.branches[3].index==15&&branches.branches[3].exponent==2;

        const Board full_board=make_board({
            2,4,8,16,32,64,128,256,512,1024,2048,4096,8192,16384,32768,65536
        });
        const SpawnResult no_spawn=spawn_tile(full_board,12345);

        return expect(branch_values,
            "随机分支顺序","按空格索引排序，每格先列出 2 再列出 4")&&
            expect(branches.branches[0].probability==0.45&&branches.branches[1].probability==0.05&&
                branches.branches[2].probability==0.45&&branches.branches[3].probability==0.05,
            "随机分支概率","两个空格的四个分支应为 0.45、0.05、0.45、0.05")&&
            expect(probability_sum>0.999999&&probability_sum<1.000001,
            "分支概率总和","所有机会分支概率之和应为 1")&&
            expect(!no_spawn.has_spawn&&no_spawn.next_rng_state==12345,
            "满盘不消耗随机状态","无空格时不生成方块且 RNG 状态保持不变");
    }

    bool test_seeded_start(){
        // 同种子应复现完整初始局面，不同生成结果不能共享随机状态。
        const GameState first=start_game(12345);
        const GameState second=start_game(12345);
        std::uint8_t tile_count=0;

        for(const std::uint8_t exponent:first.board){
            if(exponent!=0){
                tile_count++;
            }
        }

        return expect(first.board==second.board&&first.rng_state==second.rng_state,
            "固定种子复现开局","相同种子应产生相同棋盘和 RNG 状态")&&
            expect(first.board[9]==1&&first.board[3]==1&&first.rng_state==1955480042,
            "固定种子参考结果","种子 12345 应在格 9、3 生成 2，最终 RNG 状态为 1955480042")&&
            expect(tile_count==2&&first.score==0&&first.turn==0,
            "开局状态","新局应有两个方块、零分和零回合")&&
            expect(start_game(0).rng_state==start_game(zero_seed_replacement).rng_state,
            "零种子替代","零种子应映射到固定的非零种子");
    }

    bool test_apply_turn(){
        // 真实回合同时检查走子、随机落块、计分、步数和状态更新。
        GameState initial{};
        initial.board=make_board({
            2,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0
        });
        initial.rng_state=initialize_rng(12345);

        const TurnResult moved=apply_turn(initial,Direction::left);
        const TurnResult unchanged=apply_turn(initial,Direction::up);

        return expect(moved.status==TurnStatus::moved&&moved.score_gained==4,
            "完整回合计分","两个 2 合并后本回合增加 4 分")&&
            expect(moved.state.score==4&&moved.state.turn==1&&moved.events.has_spawn,
            "完整回合提交","有效回合应更新分数、步数并生成一个方块")&&
            expect(unchanged.status==TurnStatus::unchanged&&unchanged.state.board==initial.board&&
                unchanged.state.score==initial.score&&unchanged.state.turn==initial.turn&&
                unchanged.state.rng_state==initial.rng_state,
            "无效移动不改变局面","棋盘、分数、回合和 RNG 状态都应保持不变");
    }

    bool test_invalid_inputs_and_overflow(){
        // 非法指数、终局输入和计数溢出都不得部分修改原状态。
        Board invalid_board{};
        invalid_board[0]=64;
        const MoveResult invalid_move=simulate_move(invalid_board,Direction::left);
        const MoveResult invalid_direction=simulate_move(Board{},static_cast<Direction>(255));

        GameState invalid_state{};
        invalid_state.board=invalid_board;
        const TurnResult rejected_board=apply_turn(invalid_state,Direction::left);

        GameState invalid_status{};
        invalid_status.status=static_cast<GameStatus>(255);
        const TurnResult rejected_status=apply_turn(invalid_status,Direction::left);

        GameState overflow_score{};
        overflow_score.board=make_board({
            2,2,0,0,0,0,0,0,0,0,0,0,0,0,0,0
        });
        overflow_score.score=std::numeric_limits<std::uint64_t>::max()-1;
        overflow_score.rng_state=initialize_rng(17);
        const TurnResult rejected_score=apply_turn(overflow_score,Direction::left);

        GameState overflow_turn=overflow_score;
        overflow_turn.score=0;
        overflow_turn.turn=std::numeric_limits<std::uint64_t>::max();
        const TurnResult rejected_turn=apply_turn(overflow_turn,Direction::left);

        Board largest_pair{};
        largest_pair[0]=63;
        largest_pair[1]=63;
        const MoveResult rejected_exponent=simulate_move(largest_pair,Direction::left);

        Board boundary_pair{};
        boundary_pair[0]=62;
        boundary_pair[1]=62;
        const MoveResult boundary_merge=simulate_move(boundary_pair,Direction::left);

        return expect(invalid_move.status==MoveStatus::invalid_state&&
                invalid_direction.status==MoveStatus::invalid_state,
            "非法移动输入","超范围指数和非法方向应返回 invalid_state")&&
            expect(rejected_board.status==TurnStatus::invalid_state&&
                rejected_board.state.board==invalid_board,
            "非法棋盘拒绝提交","非法棋盘应返回原状态且不修改")&&
            expect(rejected_status.status==TurnStatus::invalid_state,
            "非法游戏状态拒绝提交","未知状态枚举值应被拒绝")&&
            expect(rejected_score.status==TurnStatus::invalid_state&&
                rejected_score.state.score==overflow_score.score&&
                rejected_score.state.turn==overflow_score.turn&&
                rejected_score.state.rng_state==overflow_score.rng_state,
            "分数溢出拒绝提交","溢出时分数、回合和 RNG 不得部分更新")&&
            expect(rejected_turn.status==TurnStatus::invalid_state&&
                rejected_turn.state.turn==overflow_turn.turn&&rejected_turn.state.rng_state==overflow_turn.rng_state,
            "回合计数溢出拒绝提交","回合数达到上限时不得提交移动或推进 RNG")&&
            expect(rejected_exponent.status==MoveStatus::invalid_state&&
                rejected_exponent.board==largest_pair,
            "指数上限拒绝合并","两个指数 63 的方块不能合并溢出")&&
            expect(boundary_merge.status==MoveStatus::moved&&boundary_merge.board[0]==63&&
                boundary_merge.score_gained==(std::uint64_t{1}<<63),
            "最大安全指数","两个指数 62 的方块可以合并为指数 63 且得分不溢出");
    }

    bool test_large_merge_score(){
        // 指数11代表2048，之后的指数12代表4096并应增加4096分。
        GameState state{};
        state.board=make_board({
            2048,2048,0,0,0,0,0,0,0,0,0,0,0,0,0,0
        });
        state.rng_state=initialize_rng(7);

        const TurnResult result=apply_turn(state,Direction::left);

        return expect(result.status==TurnStatus::moved&&result.state.board[0]==12,
            "4096 合并结果","两个 2048 应合并为指数 12，也就是 4096")&&
            expect(result.score_gained==4096&&result.state.score==4096,
            "4096 合并计分","合并生成 4096 时总分应增加 4096")&&
            expect(result.state.reached_2048,
            "达成目标后继续游戏","本局达到 2048 后仍可继续合成更大的方块");
    }

}

int main(){
    const std::array tests={
        test_board_layout_and_copy,
        test_double_merge,
        test_direction_mapping,
        test_no_chain_merge,
        test_legal_moves_and_game_over,
        test_random_branches,
        test_seeded_start,
        test_apply_turn,
        test_invalid_inputs_and_overflow,
        test_large_merge_score
    };
    bool all_passed=true;

    for(const auto test:tests){
        all_passed=test()&&all_passed;
    }

    return all_passed?0:1;
}
