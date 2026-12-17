#include"random_spawn.hpp"

#include<array>
#include<cstdint>
#include<limits>

namespace tide::core{

namespace{

    // xorshift32 不产生 0，因此减 1 后可映射到 0 到 UINT32_MAX-1。
    constexpr std::uint64_t random_domain_size=std::numeric_limits<std::uint32_t>::max();

    // 按固定的移位和异或步骤推进 RNG，相同状态总会得到相同结果。
    std::uint32_t next_random_value(std::uint32_t& rng_state){
        rng_state^=rng_state<<13;
        rng_state^=rng_state>>17;
        rng_state^=rng_state<<5;
        return rng_state;
    }

    // 丢弃无法均匀分组的尾部随机值，避免直接取模造成轻微概率偏差。
    std::uint32_t random_below(std::uint32_t& rng_state,std::uint32_t bound){
        const std::uint64_t limit=(random_domain_size/bound)*bound;
        std::uint32_t sample=0;

        do{
            sample=next_random_value(rng_state)-1;
        }while(sample>=limit);

        return sample%bound;
    }

    // 按棋盘索引从小到大收集空格，让抽样和搜索分支顺序稳定。
    std::uint8_t collect_empty_cells(const Board& board,std::array<std::uint8_t,16>& empty_cells){
        std::uint8_t empty_count=0;

        for(std::uint8_t index=0;index<board.size();index++){
            if(board[index]==0){
                empty_cells[empty_count]=index;
                empty_count++;
            }
        }

        return empty_count;
    }

}

std::uint32_t initialize_rng(std::uint32_t seed){
    return seed==0?zero_seed_replacement:seed;
}

// 实际对局抽取一个落点和方块值，并把推进后的 RNG 状态交回调用方。
SpawnResult spawn_tile(const Board& board,std::uint32_t rng_state){
    SpawnResult result{};
    result.next_rng_state=rng_state;

    std::array<std::uint8_t,16> empty_cells{};
    const std::uint8_t empty_count=collect_empty_cells(board,empty_cells);

    if(empty_count==0){
        return result;
    }

    std::uint32_t next_state=initialize_rng(rng_state);
    // 先均匀抽空格，再从 10 个等概率结果中用 9 个表示 2、1 个表示 4。
    const std::uint32_t cell_choice=random_below(next_state,empty_count);
    const std::uint32_t value_choice=random_below(next_state,10);

    result.has_spawn=true;
    result.event.index=empty_cells[cell_choice];
    result.event.exponent=value_choice<9?1:2;
    result.next_rng_state=next_state;

    return result;
}

// 搜索不抽取随机结果，而是枚举每一种可能落块及其概率。
SpawnBranches enumerate_spawns(const Board& board){
    SpawnBranches result{};

    std::array<std::uint8_t,16> empty_cells{};
    const std::uint8_t empty_count=collect_empty_cells(board,empty_cells);

    if(empty_count==0){
        return result;
    }

    // 空格位置均分总概率，再乘以生成 2 或 4 的条件概率。
    const double cell_probability=1.0/static_cast<double>(empty_count);

    for(std::uint8_t index=0;index<empty_count;index++){
        const std::uint8_t cell_index=empty_cells[index];

        result.branches[result.count]={
            cell_index,
            1,
            spawn_two_probability*cell_probability
        };
        result.count++;

        result.branches[result.count]={
            cell_index,
            2,
            spawn_four_probability*cell_probability
        };
        result.count++;
    }

    return result;
}

}