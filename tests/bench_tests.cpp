#include"../tools/bench/adaptive_depth.hpp"

#include<array>
#include<cstdint>
#include<iostream>
#include<string>

namespace{

    using tide::core::Board;

    bool expect(bool condition,const std::string& name){
        std::cout<<(condition?"[PASS] ":"[FAIL] ")<<name<<'\n';
        return condition;
    }

    bool test_adaptive_depth_thresholds(){
        Board board{};
        bool passed=true;
        passed=expect(tide::bench::adaptive_depth(board)==3,"低于2048使用3层")&&passed;
        board[0]=10;
        passed=expect(tide::bench::adaptive_depth(board)==3,"1024仍使用3层")&&passed;
        board[0]=11;
        passed=expect(tide::bench::adaptive_depth(board)==4,"2048切换到4层")&&passed;
        board[0]=12;
        passed=expect(tide::bench::adaptive_depth(board)==5,"4096切换到5层")&&passed;
        board[0]=13;
        passed=expect(tide::bench::adaptive_depth(board)==6,"8192切换到6层")&&passed;
        board[0]=14;
        passed=expect(tide::bench::adaptive_depth(board)==6,"16384保持6层")&&passed;
        board[0]=15;
        passed=expect(tide::bench::adaptive_depth(board)==6,"超过16384保持6层")&&passed;
        return passed;
    }

}

int main(){
    return test_adaptive_depth_thresholds()?0:1;
}
