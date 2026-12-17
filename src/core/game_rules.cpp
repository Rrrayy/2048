#include"game_rules.hpp"

#include"random_spawn.hpp"

#include<array>
#include<cstdint>
#include<limits>

namespace tide::core{

namespace{

    // 方块值用 1 左移指数得到，uint64_t 的最高有效位是第 63 位。
    constexpr std::uint8_t max_tile_exponent=63;

    bool is_valid_board(const Board& board){
        for(const std::uint8_t exponent:board){
            if(exponent>max_tile_exponent){
                return false;
            }
        }

        return true;
    }

    bool is_valid_direction(Direction direction){
        return static_cast<std::uint8_t>(direction)<=static_cast<std::uint8_t>(Direction::right);
    }

    bool is_valid_game_status(GameStatus status){
        return status==GameStatus::playing||status==GameStatus::game_over;
    }

    // 左右移动时 line 是行，上下移动时是列。offset 从方块要滑向的边缘开始数。
    std::uint8_t line_cell_index(Direction direction,std::uint8_t line,std::uint8_t offset){
        switch(direction){
        case Direction::up:
            return static_cast<std::uint8_t>(offset*4+line);
        case Direction::left:
            return static_cast<std::uint8_t>(line*4+offset);
        case Direction::down:
            return static_cast<std::uint8_t>((3-offset)*4+line);
        case Direction::right:
            return static_cast<std::uint8_t>(line*4+(3-offset));
        }

        return 0;
    }

    // 只有源格和目标格不同时才记录移动事件，供界面播放位移动画。
    void append_move_event(TurnEvents& events,std::uint8_t source_index,std::uint8_t target_index,std::uint8_t exponent){
        if(source_index==target_index){
            return;
        }

        events.moves[events.move_count]={
            source_index,
            target_index,
            exponent
        };
        events.move_count++;
    }

}

// 模拟阶段只处理移动、合并和增分，输入棋盘由 const 引用保护。
MoveResult simulate_move(const Board& board,Direction direction){
    MoveResult result{};
    result.board=board;

    if(!is_valid_board(board)||!is_valid_direction(direction)){
        return result;
    }

    // 新棋盘初始全空，处理完的方块直接写到目标位置，剩余位置自然补零。
    Board next_board{};
    TurnEvents events{};
    std::uint64_t score_gained=0;

    // 依次处理四条线：左右移动处理四行，上下移动处理四列。
    for(std::uint8_t line=0;line<4;line++){
        // source_indices 保存原格子下标，exponents 保存对应指数，tile_count 统计非空方块。
        std::array<std::uint8_t,4> source_indices{};
        std::array<std::uint8_t,4> exponents{};
        std::uint8_t tile_count=0;

        // 跳过空格，按移动方向收集非空方块，同时保留原下标供动画使用。
        for(std::uint8_t offset=0;offset<4;offset++){
            const std::uint8_t index=line_cell_index(direction,line,offset);
            if(board[index]!=0){
                source_indices[tile_count]=index;
                exponents[tile_count]=board[index];
                tile_count++;
            }
        }

        // read_index 指向下一个待处理的方块，write_index 指向下一个要填的目标格。
        std::uint8_t read_index=0;
        std::uint8_t write_index=0;

        while(read_index<tile_count){
            const std::uint8_t target_index=line_cell_index(direction,line,write_index);
            // 先检查后面还有方块，再判断两个相邻指数是否相同；&& 会短路，避免越界。
            const bool can_merge=read_index+1<tile_count&&exponents[read_index]==exponents[read_index+1];

            if(can_merge){
                // 两个相同方块合并后指数加一，先用较宽的整数检查结果是否超出上限。
                const std::uint16_t result_exponent=static_cast<std::uint16_t>(exponents[read_index])+1;
                if(result_exponent>max_tile_exponent){
                    return result;
                }

                // 合并所得数值等于 2 的新指数次方，也就是这次合并的加分。
                const std::uint64_t merge_score=std::uint64_t{1}<<result_exponent;
                // 用最大值减本次增分来检查累加上限，防止加法先发生溢出。
                if(score_gained>std::numeric_limits<std::uint64_t>::max()-merge_score){
                    return result;
                }

                const std::uint8_t first_source=source_indices[read_index];
                const std::uint8_t second_source=source_indices[read_index+1];
                const std::uint8_t merged_exponent=static_cast<std::uint8_t>(result_exponent);

                append_move_event(events,first_source,target_index,exponents[read_index]);
                append_move_event(events,second_source,target_index,exponents[read_index+1]);

                // 合并事件保留两个来源、一个目标和增分，用于动画与规则测试。
                events.merges[events.merge_count]={
                    {first_source,second_source},
                    target_index,
                    merged_exponent,
                    merge_score
                };
                events.merge_count++;

                next_board[target_index]=merged_exponent;
                score_gained+=merge_score;
                // 跳过两个已合并的源方块。新方块直接写入新棋盘，本回合不会再次参与合并。
                read_index+=2;
                write_index++;
            }else{
                const std::uint8_t source_index=source_indices[read_index];
                const std::uint8_t exponent=exponents[read_index];

                append_move_event(events,source_index,target_index,exponent);
                next_board[target_index]=exponent;
                read_index++;
                write_index++;
            }
        }
    }

    // 比较整个棋盘，完全相同时返回 unchanged，事件和增分保持默认值。
    if(next_board==board){
        result.status=MoveStatus::unchanged;
        return result;
    }

    result.status=MoveStatus::moved;
    result.board=next_board;
    result.score_gained=score_gained;
    result.events=events;

    return result;
}

// 按上、左、下、右逐个模拟，只收集返回 moved 的方向。
LegalMoveList legal_moves(const Board& board){
    LegalMoveList result{};

    if(!is_valid_board(board)){
        return result;
    }

    for(std::uint8_t index=0;index<4;index++){
        const Direction direction=static_cast<Direction>(index);
        const MoveResult move=simulate_move(board,direction);

        if(move.status==MoveStatus::moved){
            result.directions[result.count]=direction;
            result.count++;
        }
    }

    return result;
}

// 初始化种子后连续生成两个初始方块，开局得分与有效回合数均为零。
GameState start_game(std::uint32_t seed){
    GameState state{};
    state.rng_state=initialize_rng(seed);

    // 每次落块后先更新棋盘和随机状态，第二个方块从剩余空格中抽取。
    for(std::uint8_t tile=0;tile<2;tile++){
        const SpawnResult spawn=spawn_tile(state.board,state.rng_state);
        if(!spawn.has_spawn){
            return state;
        }

        state.board[spawn.event.index]=spawn.event.exponent;
        state.rng_state=spawn.next_rng_state;
    }

    return state;
}

// 正式回合依次完成输入检查、移动、落块、计分和终局判断，再返回完整结果。
TurnResult apply_turn(const GameState& state,Direction direction){
    TurnResult result{};
    // 默认返回原局。移动、计分或落块失败时，直接返回这份快照。
    result.state=state;

    if(!is_valid_board(state.board)||!is_valid_game_status(state.status)){
        return result;
    }

    if(state.status==GameStatus::game_over){
        result.status=TurnStatus::game_over_rejected;
        return result;
    }

    // 重新检查棋盘是否还有可执行方向，终局请求保留原局并返回拒绝状态。
    if(legal_moves(state.board).count==0){
        result.status=TurnStatus::game_over_rejected;
        return result;
    }

    const MoveResult move=simulate_move(state.board,direction);
    if(move.status==MoveStatus::invalid_state){
        return result;
    }

    // 无效移动提前返回，原分数、回合数和 RNG 状态都保存在 result.state 中。
    if(move.status==MoveStatus::unchanged){
        result.status=TurnStatus::unchanged;
        return result;
    }

    const std::uint64_t max_score=std::numeric_limits<std::uint64_t>::max();
    // 在生成方块之前检查总分和步数上限，失败时避免消耗随机状态。
    if(state.score>max_score-move.score_gained||state.turn==std::numeric_limits<std::uint64_t>::max()){
        return result;
    }

    // 确认移动有效且计数安全后，在合并后的棋盘上生成新方块。
    const SpawnResult spawn=spawn_tile(move.board,state.rng_state);
    if(!spawn.has_spawn){
        return result;
    }

    // 将落块后的棋盘、得分、步数和随机状态一起写入新局面。
    GameState next_state=state;
    next_state.board=move.board;
    next_state.board[spawn.event.index]=spawn.event.exponent;
    next_state.score+=move.score_gained;
    next_state.turn++;
    next_state.rng_state=spawn.next_rng_state;

    // 指数 11 代表 2048；达到后保留标志，游戏仍可继续合成更大的方块。
    for(const std::uint8_t exponent:next_state.board){
        if(exponent>=11){
            next_state.reached_2048=true;
            break;
        }
    }

    // 落块完成后重新检查合法方向，确定新局面是否终局。
    next_state.status=legal_moves(next_state.board).count==0?GameStatus::game_over:GameStatus::playing;

    result.status=TurnStatus::moved;
    result.state=next_state;
    result.score_gained=move.score_gained;
    // 将移动、合并事件与本次真实落块事件一起交给调用方。
    result.events=move.events;
    result.events.spawn=spawn.event;
    result.events.has_spawn=true;

    return result;
}

}
