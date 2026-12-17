#include"search.hpp"

#include"../core/game_rules.hpp"
#include"../core/random_spawn.hpp"

#include<algorithm>
#include<chrono>
#include<cmath>
#include<cstdint>
#include<limits>
#include<optional>
#include<unordered_map>

namespace tide::ai{

namespace{

    using Board=tide::core::Board;
    using Direction=tide::core::Direction;
    using Clock=std::chrono::steady_clock;

    constexpr double terminal_estimate=-1000000.0;

    enum class NodeType:std::uint8_t{player,chance}; // 玩家节点取最大值，随机节点计算概率期望。

    struct CacheKey{
        Board board{};             // 棋盘指数布局是缓存匹配的核心内容。
        std::uint8_t depth=0;       // 相同棋盘在不同剩余深度下估值不同。
        NodeType type=NodeType::player; // 玩家节点和机会节点代表不同递归公式。

        bool operator==(const CacheKey&)const=default;
    };

    struct CacheKeyHash{
        std::size_t operator()(const CacheKey& key)const{
            std::size_t hash=static_cast<std::size_t>(key.depth)*31+
                static_cast<std::size_t>(key.type);
            for(const std::uint8_t exponent:key.board){
                hash=(hash^exponent)*1099511628211ull;
            }

            return hash;
        }
    };

    struct OrderedMove{
        Direction direction=Direction::up; // 需要完整展开的合法方向。
        double shallow_value=0.0;          // 一步估值只用于提前安排搜索顺序。
    };

    struct MoveOptions{
        std::array<tide::core::MoveResult,4> results{}; // 每个方向只模拟一次，供本节点复用。
        tide::core::LegalMoveList legal{};              // 同一批模拟结果中筛出的合法方向。
    };

    struct SearchContext{
        const SearchConfig& config;                              // 本次搜索的策略和预算配置。
        const std::shared_ptr<std::atomic_bool>& cancel_requested; // 跨线程共享的取消标志。
        Clock::time_point start_time=Clock::now();                // 用于计算耗时预算。
        std::uint64_t nodes=0;                                    // 已检查的搜索节点数量。
        bool cancelled=false;                                     // 是否收到主动取消。
        bool budget_exhausted=false;                              // 是否触发节点或时间预算。
        std::unordered_map<CacheKey,double,CacheKeyHash> cache{};  // 只缓存完整计算出的节点结果。
    };

    MoveOptions simulate_directions(const Board& board){
        MoveOptions options{};
        for(std::uint8_t index=0;index<options.results.size();index++){
            const Direction direction=static_cast<Direction>(index); // 枚举顺序固定为上、左、下、右。
            auto& move=options.results[index];
            move=tide::core::simulate_move(board,direction);
            if(move.status==tide::core::MoveStatus::moved){
                options.legal.directions[options.legal.count]=direction;
                options.legal.count++;
            }
        }
        return options;
    }

    bool valid_board(const Board& board){
        for(const std::uint8_t exponent:board){
            if(exponent>63){
                return false;
            }
        }

        return true;
    }

    bool valid_strategy(Strategy strategy){
        return static_cast<std::uint8_t>(strategy)<=static_cast<std::uint8_t>(Strategy::expectimax);
    }

    bool valid_weights(const EvaluationWeights& weights){
        return std::isfinite(weights.empty_cells)&&
            std::isfinite(weights.monotonicity_violation)&&
            std::isfinite(weights.neighbor_difference)&&
            std::isfinite(weights.max_tile_in_corner)&&
            std::isfinite(weights.max_tile_progress)&&
            std::isfinite(weights.positional_gradient)&&
            std::isfinite(weights.merge_potential)&&
            std::isfinite(weights.tile_rank_sum);
    }

    double elapsed_ms(const SearchContext& context){
        return std::chrono::duration<double,std::milli>(Clock::now()-context.start_time).count();
    }

    bool stop_requested(SearchContext& context){
        // 每次进入搜索节点前统一检查取消和预算，保证递归能够及时退出。
        if(context.cancel_requested&&context.cancel_requested->load(std::memory_order_relaxed)){
            context.cancelled=true;
            return true;
        }

        if(context.config.node_budget>0&&context.nodes>=context.config.node_budget){
            context.budget_exhausted=true;
            return true;
        }

        if(context.config.time_budget_ms>0&&elapsed_ms(context)>=context.config.time_budget_ms){
            context.budget_exhausted=true;
            return true;
        }

        context.nodes++;
        return false;
    }

    Board add_spawn(const Board& board,const tide::core::SpawnBranch& branch){
        Board next=board; // 搜索只修改棋盘副本，不触碰真实对局。
        next[branch.index]=branch.exponent;
        return next;
    }

    double static_value(const Board& board,const SearchConfig& config){
        return evaluate(board,config.weights).total_estimate;
    }


    std::array<OrderedMove,4> order_moves(const MoveOptions& options,
        const tide::core::LegalMoveList& legal,std::optional<Direction> preferred,
        const std::array<double,4>& shallow_values){
        std::array<OrderedMove,4> moves{};
        for(std::uint8_t index=0;index<legal.count;index++){
            const Direction direction=legal.directions[index];
            const std::uint8_t direction_index=static_cast<std::uint8_t>(direction);
            moves[index]={direction,shallow_values[direction_index]};
        }

        std::stable_sort(moves.begin(),moves.begin()+legal.count,[preferred](const OrderedMove& first,const OrderedMove& second){
            const bool first_preferred=preferred&&first.direction==*preferred;
            const bool second_preferred=preferred&&second.direction==*preferred;
            if(first_preferred!=second_preferred){
                return first_preferred;
            }
            if(first.shallow_value!=second.shallow_value){
                return first.shallow_value>second.shallow_value;
            }

            return static_cast<std::uint8_t>(first.direction)<static_cast<std::uint8_t>(second.direction);
        });

        return moves;
    }

    double player_value(const Board& board,std::uint8_t depth,SearchContext& context,bool& complete);

    double chance_value(const Board& afterstate,std::uint8_t remaining_depth,SearchContext& context,bool& complete){
        // 机会节点不能挑选随机结果，必须把每个分支按概率加权。
        const CacheKey key{afterstate,remaining_depth,NodeType::chance};
        if(const auto cached=context.cache.find(key);cached!=context.cache.end()){
            return cached->second;
        }
        // 节点预算统计实际展开的唯一状态，缓存命中不消耗展开预算。
        if(stop_requested(context)){
            complete=false;
            return 0.0;
        }

        const tide::core::SpawnBranches branches=tide::core::enumerate_spawns(afterstate);
        if(branches.count==0){
            const double value=static_value(afterstate,context.config);
            context.cache.emplace(key,value);
            return value;
        }

        double expected_value=0.0; // 当前后状态所有随机落块结果的期望值。
        for(std::uint8_t index=0;index<branches.count;index++){
            if(stop_requested(context)){
                complete=false;
                return 0.0;
            }

            const tide::core::SpawnBranch& branch=branches.branches[index]; // 当前落块分支。
            const Board child=add_spawn(afterstate,branch);                 // 当前分支对应的棋盘。
            bool child_complete=true;                                      // 子树是否完整计算。
            const double child_value=remaining_depth==0?                    // 深度耗尽后直接评价棋盘。
                static_value(child,context.config):
                player_value(child,remaining_depth,context,child_complete);

            if(!child_complete){
                complete=false;
                return 0.0;
            }

            expected_value+=branch.probability*child_value;
        }

        context.cache.emplace(key,expected_value);
        return expected_value;
    }

    double player_value(const Board& board,std::uint8_t depth,SearchContext& context,bool& complete){
        // 玩家节点可以选择方向，因此在所有完整子分支中取最大值。
        const CacheKey key{board,depth,NodeType::player};
        if(const auto cached=context.cache.find(key);cached!=context.cache.end()){
            return cached->second;
        }
        // 缓存命中直接复用完整值，不占用节点预算。
        if(stop_requested(context)){
            complete=false;
            return 0.0;
        }

        const MoveOptions options=simulate_directions(board); // 合法性与棋盘结果由一次模拟共同得到。
        const auto& legal=options.legal;
        if(legal.count==0){
            context.cache.emplace(key,terminal_estimate);
            return terminal_estimate;
        }

        if(depth==0){
            const double value=static_value(board,context.config);
            context.cache.emplace(key,value);
            return value;
        }

        double best_value=-std::numeric_limits<double>::infinity(); // 当前玩家节点的最佳期望值。
        for(std::uint8_t index=0;index<legal.count;index++){
            const Direction direction=legal.directions[index]; // 内部层没有剪枝，固定顺序避免无收益的额外排序。
            const auto& move=options.results[static_cast<std::uint8_t>(direction)]; // 复用合法性检查时的移动结果。
            bool branch_complete=true; // 当前方向的机会子树是否完整。
            const double value=chance_value(move.board,static_cast<std::uint8_t>(depth-1),context,branch_complete);

            if(!branch_complete){
                complete=false;
                return 0.0;
            }

            best_value=std::max(best_value,value);
        }

        context.cache.emplace(key,best_value);
        return best_value;
    }

    std::uint32_t next_policy_random(std::uint32_t& state){
        if(state==0){
            state=tide::core::zero_seed_replacement;
        }

        state^=state<<13;
        state^=state>>17;
        state^=state<<5;
        return state;
    }

    std::uint32_t policy_random_below(std::uint32_t& state,std::uint32_t bound){
        const std::uint64_t domain=std::numeric_limits<std::uint32_t>::max(); // xorshift32 去一后可取值的数量。
        const std::uint64_t limit=(domain/bound)*bound; // 整数个 bound 大小区间的终点，避免取模偏差。
        std::uint32_t sample=0; // 超出完整分组范围的尾部样本会被重新抽取。
        do{
            sample=next_policy_random(state)-1;
        }while(sample>=limit);

        return sample%bound;
    }

    std::optional<Direction> greedy_direction(const MoveOptions& options,const SearchConfig& config,
        std::array<DirectionAnalysis,4>& analyses,std::array<double,4>& shallow_values){
        const auto& legal=options.legal; // 只比较能改变棋盘的方向。
        std::optional<Direction> best_direction{};                            // 当前贪心推荐方向，空表示尚无候选。
        double best_value=-std::numeric_limits<double>::infinity();            // 当前最高后状态估值。

        for(std::uint8_t index=0;index<legal.count;index++){
            const Direction direction=legal.directions[index];
            const auto& move=options.results[static_cast<std::uint8_t>(direction)];
            const double value=static_value(move.board,config); // 贪心只评价落块前的后状态。
            const std::uint8_t direction_index=static_cast<std::uint8_t>(direction);
            analyses[direction_index].legal=true;
            analyses[direction_index].estimate=value;
            shallow_values[direction_index]=value;

            if(!best_direction||value>best_value){
                best_direction=direction;
                best_value=value;
            }
        }

        return best_direction;
    }

    std::optional<Direction> random_direction(const MoveOptions& options,const SearchConfig& config,
        std::array<DirectionAnalysis,4>& analyses,std::array<double,4>& shallow_values,
        std::uint32_t& next_policy_state){
        const auto& legal=options.legal;
        if(legal.count==0){
            return std::nullopt;
        }

        std::uint32_t policy_state=config.policy_rng_state; // 策略随机状态与主局 RNG 分离。
        const std::uint32_t choice=policy_random_below(policy_state,legal.count); // 无偏地在合法方向中抽取。
        next_policy_state=policy_state;
        for(std::uint8_t index=0;index<legal.count;index++){
            const Direction direction=legal.directions[index];
            const std::uint8_t direction_index=static_cast<std::uint8_t>(direction);
            analyses[direction_index].legal=true;
            const auto& move=options.results[direction_index];
            const double value=static_value(move.board,config);
            analyses[direction_index].estimate=value;
            shallow_values[direction_index]=value;
        }

        return legal.directions[choice];
    }

    std::optional<double> terminal_risk(const Board& afterstate,
        const std::shared_ptr<std::atomic_bool>& cancel_requested,bool& cancelled){
        // 轻量诊断独立于搜索预算，避免搜索耗尽预算后概率值缺失。
        const tide::core::SpawnBranches branches=tide::core::enumerate_spawns(afterstate);
        if(branches.count==0){
            return 0.0;
        }

        double risk=0.0; // 累加落块后没有合法方向的分支概率。
        for(std::uint8_t index=0;index<branches.count;index++){
            if(cancel_requested&&cancel_requested->load(std::memory_order_relaxed)){
                cancelled=true;
                return std::nullopt;
            }

            const Board child=add_spawn(afterstate,branches.branches[index]); // 某一随机结果对应的棋盘。
            if(tide::core::legal_moves(child).count==0){
                risk+=branches.branches[index].probability;
            }
        }

        return risk;
    }

    void calculate_terminal_risks(const Board& board,const tide::core::LegalMoveList& legal,
        SearchResult& result,const std::shared_ptr<std::atomic_bool>& cancel_requested){
        // 逐个合法方向计算“走一步并生成一个方块后立即终局”的概率。
        for(std::uint8_t index=0;index<legal.count;index++){
            const Direction direction=legal.directions[index];
            const tide::core::MoveResult move=tide::core::simulate_move(board,direction);
            bool cancelled=false;
            result.directions[static_cast<std::uint8_t>(direction)].terminal_risk=
                terminal_risk(move.board,cancel_requested,cancelled);
            if(cancelled){
                result.status=SearchStatus::cancelled;
                result.direction.reset();
                return;
            }
        }
    }

}

SearchResult choose_move(const Board& board,const SearchConfig& config,
    const std::shared_ptr<std::atomic_bool>& cancel_requested){
    SearchResult result{};                 // 统一返回策略、诊断和回退信息。
    const auto start=Clock::now();         // 所有策略共用同一个计时起点。
    result.policy_rng_state=config.policy_rng_state;

    if(!valid_board(board)||!valid_strategy(config.strategy)||!valid_weights(config.weights)){
        result.status=SearchStatus::invalid_input;
        return result;
    }

    const MoveOptions root_options=simulate_directions(board); // 根节点每个方向只模拟一次。
    const auto& legal=root_options.legal;
    if(legal.count==0){
        result.status=SearchStatus::no_legal_moves;
        return result;
    }

    SearchContext context{config,cancel_requested,start};
    std::array<double,4> shallow_values{}; // 保存同一组一步估值，后续迭代排序直接复用。
    // 先得到一个立即可用的基线方向，深度搜索来不及完成时用它回退。
    const std::optional<Direction> fallback=config.strategy==Strategy::random?
        random_direction(root_options,config,result.directions,shallow_values,result.policy_rng_state):
        greedy_direction(root_options,config,result.directions,shallow_values);

    if(!fallback){
        result.status=SearchStatus::no_legal_moves;
        return result;
    }

    if(cancel_requested&&cancel_requested->load(std::memory_order_relaxed)){
        result.status=SearchStatus::cancelled;
        result.direction.reset();
        result.policy_rng_state=config.policy_rng_state;
        result.nodes=context.nodes;
        result.elapsed_ms=elapsed_ms(context);
        return result;
    }

    if(config.strategy!=Strategy::expectimax||config.max_depth==0){
        result.status=SearchStatus::completed;
        result.direction=fallback;
        result.completed_depth=0;
        calculate_terminal_risks(board,legal,result,cancel_requested);
        result.nodes=context.nodes;
        result.elapsed_ms=elapsed_ms(context);
        return result;
    }

    std::optional<Direction> best_direction=fallback; // 最后一个完整深度的推荐方向。
    for(std::uint16_t depth=1;depth<=config.max_depth;depth++){
        std::array<double,4> layer_values{}; // 当前深度四个方向的统一结果。
        bool layer_complete=true;             // 只有所有合法方向完成，才能提交这一层。
        const auto ordered_moves=order_moves(root_options,legal,best_direction,shallow_values);
        for(std::uint8_t index=0;index<legal.count;index++){
            const Direction direction=ordered_moves[index].direction;
            const auto& move=root_options.results[static_cast<std::uint8_t>(direction)];
            bool candidate_complete=true;
            layer_values[static_cast<std::uint8_t>(direction)]=
                chance_value(move.board,static_cast<std::uint8_t>(depth-1),context,candidate_complete);
            if(!candidate_complete){
                layer_complete=false;
                break;
            }
        }

        if(!layer_complete){
            break;
        }

        double best_value=-std::numeric_limits<double>::infinity(); // 当前完整层的最高期望值。
        for(std::uint8_t index=0;index<legal.count;index++){
            const Direction direction=legal.directions[index];
            const std::uint8_t direction_index=static_cast<std::uint8_t>(direction);
            result.directions[direction_index].legal=true;
            result.directions[direction_index].estimate=layer_values[direction_index];
            if(!best_direction||layer_values[direction_index]>best_value){
                best_direction=direction;
                best_value=layer_values[direction_index];
            }
        }

        result.completed_depth=depth;
    }

    // 取消结果不能用于走棋，预算回退结果仍可使用上一完整层或基线方向。
    if(context.cancelled){
        result.status=SearchStatus::cancelled;
        result.direction.reset();
    }else if(result.completed_depth==0){
        result.status=SearchStatus::budget_fallback;
        result.direction=best_direction;
    }else{
        result.status=context.budget_exhausted?SearchStatus::budget_fallback:SearchStatus::completed;
        result.direction=best_direction;
    }

    if(!context.cancelled){
        calculate_terminal_risks(board,legal,result,cancel_requested);
    }

    if(context.cancelled){
        result.status=SearchStatus::cancelled;
        result.direction.reset();
        result.policy_rng_state=config.policy_rng_state;
    }

    result.nodes=context.nodes;
    result.elapsed_ms=elapsed_ms(context);
    return result;
}

}
