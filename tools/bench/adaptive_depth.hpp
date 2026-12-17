#pragma once

#include"../../src/core/game_types.hpp"

#include<cstdint>

namespace tide::bench{

    // 根据棋盘最高块切换搜索上限，把更多节点预算留给后期大块局面。
    [[nodiscard]] inline std::uint8_t adaptive_depth(const tide::core::Board& board){
        std::uint8_t max_exponent=0;
        for(const std::uint8_t exponent:board){
            if(exponent>max_exponent){
                max_exponent=exponent;
            }
        }

        if(max_exponent>=13){
            return 6;
        }
        if(max_exponent>=12){
            return 5;
        }
        if(max_exponent>=11){
            return 4;
        }
        return 3;
    }

}
