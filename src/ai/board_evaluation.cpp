#include"board_evaluation.hpp"

#include<algorithm>
#include<array>
#include<cmath>
#include<cstddef>
#include<cstdint>

namespace tide::ai{

namespace{

    struct LineFeatures{
        std::uint8_t empty_cells=0;
        double monotonicity_violation=0.0;
        double merge_potential=0.0;
    };

    const std::array<double,64>& rank_fourth_powers(){
        static const std::array<double,64> powers=[](){
            std::array<double,64> values{};
            for(std::size_t rank=0;rank<values.size();rank++){
                const double square=static_cast<double>(rank)*rank;
                values[rank]=square*square;
            }
            return values;
        }();
        return powers;
    }

    const std::array<double,64>& rank_sum_powers(){
        static const std::array<double,64> powers=[](){
            std::array<double,64> values{};
            for(std::size_t rank=1;rank<values.size();rank++){
                values[rank]=std::pow(static_cast<double>(rank),3.5);
            }
            return values;
        }();
        return powers;
    }

    std::uint8_t cell_index(std::uint8_t line,std::uint8_t offset,bool vertical){
        return vertical?static_cast<std::uint8_t>(offset*4+line):
            static_cast<std::uint8_t>(line*4+offset);
    }

    LineFeatures calculate_line_features(const tide::core::Board& board,std::uint8_t line,bool vertical){
        LineFeatures features{};
        std::uint8_t previous_rank=0;
        std::uint8_t equal_ranks_after_first=0;
        double increasing_violation=0.0;
        double decreasing_violation=0.0;
        const auto& fourth_powers=rank_fourth_powers();

        for(std::uint8_t offset=0;offset<4;offset++){
            const std::uint8_t rank=board[cell_index(line,offset,vertical)];
            if(rank==0){
                features.empty_cells++;
            }else if(previous_rank==rank){
                equal_ranks_after_first++;
            }else{
                if(equal_ranks_after_first>0){
                    features.merge_potential+=1+equal_ranks_after_first;
                    equal_ranks_after_first=0;
                }
                previous_rank=rank;
            }

            if(offset==0){
                continue;
            }

            const std::uint8_t previous=board[cell_index(line,offset-1,vertical)];
            if(previous>rank){
                increasing_violation+=fourth_powers[previous]-fourth_powers[rank];
            }else{
                decreasing_violation+=fourth_powers[rank]-fourth_powers[previous];
            }
        }

        if(equal_ranks_after_first>0){
            features.merge_potential+=1+equal_ranks_after_first;
        }
        features.monotonicity_violation=std::min(increasing_violation,decreasing_violation);
        return features;
    }

    double calculate_neighbor_difference(const tide::core::Board& board,std::uint8_t max_exponent){
        if(max_exponent==0){
            return 0.0;
        }

        std::uint32_t difference_sum=0;
        std::uint8_t pair_count=0;
        for(std::uint8_t row=0;row<4;row++){
            for(std::uint8_t column=0;column<4;column++){
                const std::uint8_t index=static_cast<std::uint8_t>(row*4+column);
                const std::uint8_t exponent=board[index];
                if(exponent==0){
                    continue;
                }
                if(column<3&&board[index+1]!=0){
                    const std::uint8_t right=board[index+1];
                    difference_sum+=exponent>right?exponent-right:right-exponent;
                    pair_count++;
                }
                if(row<3&&board[index+4]!=0){
                    const std::uint8_t below=board[index+4];
                    difference_sum+=exponent>below?exponent-below:below-exponent;
                    pair_count++;
                }
            }
        }
        if(pair_count==0){
            return 0.0;
        }
        return static_cast<double>(difference_sum)/pair_count/max_exponent;
    }

    double calculate_max_tile_in_corner(const tide::core::Board& board,std::uint8_t max_exponent){
        if(max_exponent==0){
            return 0.0;
        }
        constexpr std::array<std::uint8_t,4> corners={0,3,12,15};
        for(const std::uint8_t index:corners){
            if(board[index]==max_exponent){
                return 1.0;
            }
        }
        return 0.0;
    }

    double calculate_positional_gradient(const tide::core::Board& board,std::uint8_t max_exponent){
        if(max_exponent==0){
            return 0.0;
        }
        constexpr std::array<std::array<std::uint8_t,16>,4> patterns={{
            {{15,14,13,12,8,9,10,11,7,6,5,4,0,1,2,3}},
            {{12,13,14,15,11,10,9,8,4,5,6,7,3,2,1,0}},
            {{3,2,1,0,4,5,6,7,11,10,9,8,12,13,14,15}},
            {{0,1,2,3,7,6,5,4,8,9,10,11,15,14,13,12}}
        }};
        double best_score=0.0;
        for(const auto& pattern:patterns){
            double score=0.0;
            for(std::size_t index=0;index<board.size();index++){
                score+=static_cast<double>(board[index])/max_exponent*pattern[index];
            }
            best_score=std::max(best_score,score/120.0);
        }
        return best_score;
    }

}

EvaluationResult evaluate(const tide::core::Board& board,const EvaluationWeights& weights){
    EvaluationResult result{};
    std::uint8_t max_exponent=0;
    for(const std::uint8_t exponent:board){
        if(exponent==0){
            result.features.empty_cells++;
        }
        max_exponent=std::max(max_exponent,exponent);
        result.features.tile_rank_sum+=rank_sum_powers()[exponent];
    }

    for(std::uint8_t line=0;line<4;line++){
        const LineFeatures row=calculate_line_features(board,line,false);
        const LineFeatures column=calculate_line_features(board,line,true);
        result.features.monotonicity_violation+=row.monotonicity_violation+column.monotonicity_violation;
        result.features.merge_potential+=row.merge_potential+column.merge_potential;
    }

    result.features.neighbor_difference=calculate_neighbor_difference(board,max_exponent);
    result.features.max_tile_in_corner=calculate_max_tile_in_corner(board,max_exponent);
    result.features.max_tile_progress=static_cast<double>(max_exponent)/11.0;
    result.features.positional_gradient=calculate_positional_gradient(board,max_exponent);

    // 生存基值让机会节点明确区分存活局面和终局局面。
    result.total_estimate=1600000.0+
        result.features.empty_cells*weights.empty_cells+
        result.features.monotonicity_violation*weights.monotonicity_violation+
        result.features.neighbor_difference*weights.neighbor_difference+
        result.features.max_tile_in_corner*weights.max_tile_in_corner+
        result.features.max_tile_progress*weights.max_tile_progress+
        result.features.positional_gradient*weights.positional_gradient+
        result.features.merge_potential*weights.merge_potential+
        result.features.tile_rank_sum*weights.tile_rank_sum;
    return result;
}

}
