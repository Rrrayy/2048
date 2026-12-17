#include"../../src/ai/search.hpp"
#include"../../src/core/game_rules.hpp"
#include"../../src/core/random_spawn.hpp"
#include"adaptive_depth.hpp"

#include<algorithm>
#include<array>
#include<atomic>
#include<chrono>
#include<condition_variable>
#include<cmath>
#include<cstdint>
#include<deque>
#include<filesystem>
#include<fstream>
#include<iomanip>
#include<iostream>
#include<iterator>
#include<map>
#include<mutex>
#include<optional>
#include<sstream>
#include<string>
#include<stdexcept>
#include<thread>
#include<vector>

namespace{

    using namespace tide::ai;
    using namespace tide::core;
    namespace fs=std::filesystem;

    constexpr char csv_header[]="config_fingerprint,mode,seed,attempt,strategy,score,max_tile,turns,reached_2048,exit_reason,elapsed_ms,nodes,completed_depth,secondary_elapsed_ms,secondary_nodes,secondary_depth,requested_depth4_turns,requested_depth5_turns,requested_depth6_turns,completed_depth4_turns,completed_depth5_turns,completed_depth6_turns";

    struct Options{
        std::string mode="games";                     //完整对局或固定棋盘性能抽样
        std::string strategy="expectimax";             //整局实验使用的策略
        fs::path output="bench.csv";                   //逐局追加写入的 CSV 路径
        std::uint64_t seed_start=1;                    //种子区间首项
        std::uint64_t seed_count=200;                   //要运行的种子数量
        std::uint64_t node_budget=100000;               //每次 AI 决策的节点上限
        std::uint64_t max_turns=20000;                  //异常或坏策略的单局保护上限
        std::uint32_t depth=5;                          //冻结 Expectimax 配置的最大玩家行动层数
        std::uint32_t time_ms=0;                        //单次决策时间限制，0表示关闭
        std::uint32_t jobs=1;                           //并行运行的种子工作线程数
        bool resume=false;                              //是否读取记录并跳过成功种子
        bool adaptive_depth=false;                      //是否按最高方块在3到6层之间切换搜索上限
        EvaluationWeights weights{};                    //此次实验使用并写入清单的估值权重
    };

    struct RunRow{
        std::uint64_t seed=0;                          //可重跑的对局随机种子
        std::uint64_t attempt=1;                       //失败后重试的次数
        std::string strategy;                          //该行对应策略
        std::uint64_t score=0;                          //真实合并计分
        std::uint64_t max_tile=0;                       //最大合成方块的实际数值
        std::uint64_t turns=0;                          //完成的有效回合数
        bool reached_2048=false;                        //是否曾合成出2048或更大方块
        std::string exit_reason;                        //终局、步数上限或异常
        double elapsed_ms=0.0;                          //整局或首种预算的耗时
        std::uint64_t nodes=0;                          //搜索节点统计
        std::uint32_t completed_depth=0;                //平均或该次决策完成层数
        double secondary_elapsed_ms=0.0;                //性能模式第二预算耗时
        std::uint64_t secondary_nodes=0;                //性能模式第二预算节点数
        std::uint32_t secondary_depth=0;                //性能模式第二预算完成层数
        std::uint64_t requested_depth4_turns=0;          //请求4层搜索的有效回合数
        std::uint64_t requested_depth5_turns=0;          //请求5层搜索的有效回合数
        std::uint64_t requested_depth6_turns=0;          //请求6层搜索的有效回合数
        std::uint64_t completed_depth4_turns=0;           //实际完整完成至少4层的有效回合数
        std::uint64_t completed_depth5_turns=0;           //实际完整完成至少5层的有效回合数
        std::uint64_t completed_depth6_turns=0;           //实际完整完成至少6层的有效回合数
    };

    struct WorkQueue{
        std::mutex mutex;
        std::condition_variable ready;
        std::deque<RunRow> rows;
        std::uint32_t workers_finished=0;
        std::atomic_bool stop_workers=false;
    };

    struct JournalState{
        std::map<std::uint64_t,std::uint64_t> attempts;
        std::map<std::uint64_t,std::uint64_t> completed_scores;
    };

    bool parse_unsigned(const std::string& text,std::uint64_t& value){
        if(text.empty()||text.front()=='-'){
            return false;
        }

        try{
            std::size_t consumed=0;
            const unsigned long long parsed=std::stoull(text,&consumed);
            if(consumed!=text.size()){
                return false;
            }
            value=static_cast<std::uint64_t>(parsed);
            return true;
        }catch(...){
            return false;
        }
    }

    bool parse_double(const std::string& text,double& value){
        try{
            std::size_t consumed=0;
            const double parsed=std::stod(text,&consumed);
            if(consumed!=text.size()||!std::isfinite(parsed)){
                return false;
            }
            value=parsed;
            return true;
        }catch(...){
            return false;
        }
    }

    void print_usage(){
        std::cout<<"2048 bench options\n"
            <<"  --mode games|performance\n"
            <<"  --strategy random|greedy|expectimax\n"
            <<"  --seeds COUNT --seed-start VALUE --jobs COUNT\n"
            <<"  --depth COUNT --nodes COUNT --time-ms COUNT\n"
            <<"  --adaptive-depth (3 layers, then 4/5/6 at 2048/4096/8192)\n"
            <<"  --max-turns COUNT --output PATH (use - for stdout) --resume\n"
            <<"  --empty-weight VALUE --monotonicity-weight VALUE\n"
            <<"  --neighbor-weight VALUE --corner-weight VALUE\n"
            <<"  --progress-weight VALUE --position-weight VALUE --merge-weight VALUE\n"
            <<"  --rank-sum-weight VALUE\n";
    }

    bool parse_options(int argc,char** argv,Options& options){
        for(int index=1;index<argc;index++){
            const std::string argument=argv[index];
            if(argument=="--help"||argument=="-h"){
                print_usage();
                return false;
            }
            if(argument=="--resume"){
                options.resume=true;
                continue;
            }
            if(argument=="--adaptive-depth"){
                options.adaptive_depth=true;
                continue;
            }
            if(index+1>=argc){
                std::cerr<<"Missing value for "<<argument<<'\n';
                return false;
            }

            const std::string value=argv[++index];
            std::uint64_t integer=0;
            double real=0.0;
            if(argument=="--mode"){
                options.mode=value;
            }else if(argument=="--strategy"){
                options.strategy=value;
            }else if(argument=="--output"){
                options.output=value;
            }else if(argument=="--seeds"&&parse_unsigned(value,integer)){
                options.seed_count=integer;
            }else if(argument=="--seed-start"&&parse_unsigned(value,integer)){
                options.seed_start=integer;
            }else if(argument=="--nodes"&&parse_unsigned(value,integer)){
                options.node_budget=integer;
            }else if(argument=="--max-turns"&&parse_unsigned(value,integer)){
                options.max_turns=integer;
            }else if(argument=="--depth"&&parse_unsigned(value,integer)&&integer<=255){
                options.depth=static_cast<std::uint32_t>(integer);
            }else if(argument=="--time-ms"&&parse_unsigned(value,integer)&&integer<=UINT32_MAX){
                options.time_ms=static_cast<std::uint32_t>(integer);
            }else if(argument=="--jobs"&&parse_unsigned(value,integer)&&integer<=UINT32_MAX){
                options.jobs=static_cast<std::uint32_t>(integer);
            }else if(argument=="--empty-weight"&&parse_double(value,real)){
                options.weights.empty_cells=real;
            }else if(argument=="--monotonicity-weight"&&parse_double(value,real)){
                options.weights.monotonicity_violation=real;
            }else if(argument=="--neighbor-weight"&&parse_double(value,real)){
                options.weights.neighbor_difference=real;
            }else if(argument=="--corner-weight"&&parse_double(value,real)){
                options.weights.max_tile_in_corner=real;
            }else if(argument=="--progress-weight"&&parse_double(value,real)){
                options.weights.max_tile_progress=real;
            }else if(argument=="--position-weight"&&parse_double(value,real)){
                options.weights.positional_gradient=real;
            }else if(argument=="--merge-weight"&&parse_double(value,real)){
                options.weights.merge_potential=real;
            }else if(argument=="--rank-sum-weight"&&parse_double(value,real)){
                options.weights.tile_rank_sum=real;
            }else{
                std::cerr<<"Invalid option or value: "<<argument<<' '<<value<<'\n';
                return false;
            }
        }

        if(options.mode!="games"&&options.mode!="performance"){
            std::cerr<<"--mode must be games or performance\n";
            return false;
        }
        if(options.adaptive_depth&&options.mode!="games"){
            std::cerr<<"--adaptive-depth is only available in games mode\n";
            return false;
        }
        if(options.strategy!="random"&&options.strategy!="greedy"&&options.strategy!="expectimax"){
            std::cerr<<"--strategy must be random, greedy, or expectimax\n";
            return false;
        }
        if(options.seed_count==0||options.jobs==0||options.max_turns==0||options.depth>255){
            std::cerr<<"seeds, jobs, and max-turns must be positive, and depth must be at most 255\n";
            return false;
        }
        if(options.seed_start>UINT64_MAX-options.seed_count+1){
            std::cerr<<"seed range overflows uint64_t\n";
            return false;
        }

        return true;
    }

    Strategy parse_strategy(const std::string& name){
        if(name=="random"){
            return Strategy::random;
        }
        if(name=="greedy"){
            return Strategy::greedy;
        }
        return Strategy::expectimax;
    }

    std::uint64_t hash_text(const std::string& text){
        std::uint64_t hash=14695981039346656037ull;
        for(const unsigned char character:text){
            hash^=character;
            hash*=1099511628211ull;
        }
        return hash;
    }

    std::string fingerprint(const Options& options){
        std::ostringstream values;
        const std::string adaptive_schedule=options.adaptive_depth?
            "3,<2048;4,2048-4095;5,4096-8191;6,>=8192":"fixed";
        values<<options.mode<<'|'<<(options.mode=="performance"?"expectimax":options.strategy)<<'|'<<options.seed_start<<'|'
            <<options.seed_count<<'|'<<options.depth<<'|'<<options.adaptive_depth<<'|'<<options.node_budget<<'|'
            <<adaptive_schedule<<'|'<<options.time_ms<<'|'<<options.max_turns<<'|'<<std::setprecision(17)
            <<options.weights.empty_cells<<'|'<<options.weights.monotonicity_violation<<'|'
            <<options.weights.neighbor_difference<<'|'<<options.weights.max_tile_in_corner<<'|'
            <<options.weights.max_tile_progress<<'|'<<options.weights.positional_gradient<<'|'
            <<options.weights.merge_potential<<'|'<<options.weights.tile_rank_sum;
        std::ostringstream result;
        result<<std::hex<<std::setw(16)<<std::setfill('0')<<hash_text(values.str());
        return result.str();
    }

    void write_manifest(const Options& options,const std::string& fingerprint_value){
        if(options.output=="-"){
            return;
        }
        fs::path manifest_path=options.output;
        manifest_path+=".manifest.txt";
        if(options.resume&&fs::exists(manifest_path)){
            std::ifstream existing(manifest_path);
            std::string line;
            bool fingerprint_matches=false;
            while(std::getline(existing,line)){
                if(line=="config_fingerprint="+fingerprint_value){
                    fingerprint_matches=true;
                    break;
                }
            }
            if(!fingerprint_matches){
                throw std::runtime_error("resume manifest fingerprint mismatch");
            }
            return;
        }

        std::ofstream manifest(manifest_path,std::ios::binary|std::ios::trunc);
        if(!manifest){
            throw std::runtime_error("cannot create run manifest");
        }
        manifest<<"manifest_version=2\n"
            <<"config_fingerprint="<<fingerprint_value<<'\n'
            <<"mode="<<options.mode<<'\n'
            <<"strategy="<<(options.mode=="performance"?"expectimax":options.strategy)<<'\n'
            <<"seed_start="<<options.seed_start<<'\n'
            <<"seed_count="<<options.seed_count<<'\n'
            <<"depth="<<options.depth<<'\n'
            <<"adaptive_depth="<<(options.adaptive_depth?"true":"false")<<'\n'
            <<"adaptive_schedule="<<(options.adaptive_depth?"3,<2048;4,2048-4095;5,4096-8191;6,>=8192":"fixed")<<'\n'
            <<"node_budget="<<options.node_budget<<'\n'
            <<"time_budget_ms="<<options.time_ms<<'\n'
            <<"max_turns="<<options.max_turns<<'\n'
            <<std::setprecision(17)
            <<"empty_rate_weight="<<options.weights.empty_cells<<'\n'
            <<"monotonicity_weight="<<options.weights.monotonicity_violation<<'\n'
            <<"neighbor_difference_weight="<<options.weights.neighbor_difference<<'\n'
            <<"max_tile_in_corner_weight="<<options.weights.max_tile_in_corner<<'\n'
            <<"max_tile_progress_weight="<<options.weights.max_tile_progress<<'\n'
            <<"positional_gradient_weight="<<options.weights.positional_gradient<<'\n'
            <<"merge_potential_weight="<<options.weights.merge_potential<<'\n'
            <<"tile_rank_sum_weight="<<options.weights.tile_rank_sum<<'\n';
        manifest.flush();
        if(!manifest){
            throw std::runtime_error("failed to write run manifest");
        }
    }

    std::vector<std::string> split_csv(const std::string& line){
        std::vector<std::string> fields;
        std::stringstream parser(line);
        std::string field;
        while(std::getline(parser,field,',')){
            fields.push_back(field);
        }
        if(!line.empty()&&line.back()==','){
            fields.emplace_back();
        }
        return fields;
    }

    std::string row_to_csv(const RunRow& row,const std::string& fingerprint_value,const Options& options){
        std::ostringstream output;
        output<<fingerprint_value<<','<<options.mode<<','<<row.seed<<','<<row.attempt<<','
            <<row.strategy<<','<<row.score<<','<<row.max_tile<<','<<row.turns<<','
            <<(row.reached_2048?1:0)<<','<<row.exit_reason<<','<<std::fixed<<std::setprecision(3)
            <<row.elapsed_ms<<','<<row.nodes<<','<<row.completed_depth<<','
            <<row.secondary_elapsed_ms<<','<<row.secondary_nodes<<','<<row.secondary_depth<<','
            <<row.requested_depth4_turns<<','<<row.requested_depth5_turns<<','
            <<row.requested_depth6_turns<<','<<row.completed_depth4_turns<<','
            <<row.completed_depth5_turns<<','<<row.completed_depth6_turns;
        return output.str();
    }

    JournalState load_journal(const fs::path& path,const Options& options,const std::string& fingerprint_value){
        JournalState state{};
        if(path=="-"){
            return state;
        }
        if(!fs::exists(path)){
            return state;
        }
        if(!options.resume){
            fs::remove(path);
            return state;
        }

        std::ifstream input(path,std::ios::binary);
        if(!input){
            throw std::runtime_error("cannot open resume CSV");
        }
        std::string content((std::istreambuf_iterator<char>(input)),std::istreambuf_iterator<char>());
        if(content.empty()){
            return state;
        }

        if(content.back()!='\n'){
            // 只修复最后一条未完整落盘的记录，中间坏行仍作为数据错误报告。
            const std::size_t last_line=content.find_last_of('\n');
            if(last_line==std::string::npos){
                throw std::runtime_error("resume CSV has no complete header");
            }
            content.resize(last_line+1);
            fs::resize_file(path,content.size());
        }

        std::istringstream lines(content);
        std::string line;
        if(!std::getline(lines,line)||line!=csv_header){
            throw std::runtime_error("resume CSV header does not match this bench version");
        }

        while(std::getline(lines,line)){
            if(!line.empty()&&line.back()=='\r'){
                line.pop_back();
            }
            const std::vector<std::string> fields=split_csv(line);
            if(fields.size()!=22){
                throw std::runtime_error("malformed CSV row before the final line");
            }
            if(fields[0]!=fingerprint_value){
                throw std::runtime_error("resume configuration fingerprint mismatch");
            }

            std::uint64_t seed=0;
            std::uint64_t attempt=0;
            if(!parse_unsigned(fields[2],seed)||!parse_unsigned(fields[3],attempt)){
                throw std::runtime_error("invalid seed or attempt in resume CSV");
            }
            state.attempts[seed]=std::max(state.attempts[seed],attempt);
            if(options.mode=="performance"||fields[9]=="game_over"){
                std::uint64_t score=0;
                if(!parse_unsigned(fields[5],score)){
                    throw std::runtime_error("invalid score in completed CSV row");
                }
                const auto [existing,inserted]=state.completed_scores.emplace(seed,score);
                if(!inserted&&existing->second!=score){
                    throw std::runtime_error("conflicting completed results for the same seed");
                }
            }
        }

        return state;
    }

    void write_header(std::ostream& output){
        output<<csv_header<<'\n';
        output.flush();
        if(!output){
            throw std::runtime_error("failed to write CSV header");
        }
    }

    void append_row(std::ostream& output,const RunRow& row,const std::string& fingerprint_value,
        const Options& options){
        output<<row_to_csv(row,fingerprint_value,options)<<'\n';
        output.flush();
        if(!output){
            throw std::runtime_error("failed to append CSV result");
        }
    }

    std::uint64_t maximum_tile(const Board& board){
        std::uint8_t max_exponent=0;
        for(const std::uint8_t exponent:board){
            max_exponent=std::max(max_exponent,exponent);
        }
        return max_exponent==0?0:(std::uint64_t{1}<<max_exponent);
    }

    RunRow run_game(std::uint64_t seed,std::uint64_t attempt,const Options& options){
        // 每局根据输入种子初始化主局 RNG，避免线程调度影响可复现性。
        RunRow row{};
        row.seed=seed;
        row.attempt=attempt;
        row.strategy=options.strategy;
        GameState state=start_game(static_cast<std::uint32_t>(seed^(seed>>32)));
        SearchConfig config{};
        config.strategy=parse_strategy(options.strategy);
        config.max_depth=static_cast<std::uint8_t>(options.depth);
        config.node_budget=options.node_budget;
        config.time_budget_ms=options.time_ms;
        config.weights=options.weights;
        config.policy_rng_state=static_cast<std::uint32_t>(seed^0xA511E9B3u);
        const auto cancel=std::make_shared<std::atomic_bool>(false);
        const auto start=std::chrono::steady_clock::now();
        bool failed=false;
        std::uint64_t depth_sum=0;

        while(state.status==GameStatus::playing&&row.turns<options.max_turns){
            // 每一步都用同一搜索入口，并把策略专用 RNG 状态传给下一步。
            config.max_depth=options.adaptive_depth?
                tide::bench::adaptive_depth(state.board):static_cast<std::uint8_t>(options.depth);
            if(config.max_depth>=4){
                row.requested_depth4_turns++;
            }
            if(config.max_depth>=5){
                row.requested_depth5_turns++;
            }
            if(config.max_depth>=6){
                row.requested_depth6_turns++;
            }
            const SearchResult decision=choose_move(state.board,config,cancel);
            row.nodes+=decision.nodes;
            depth_sum+=decision.completed_depth;
            if(decision.completed_depth>=4){
                row.completed_depth4_turns++;
            }
            if(decision.completed_depth>=5){
                row.completed_depth5_turns++;
            }
            if(decision.completed_depth>=6){
                row.completed_depth6_turns++;
            }
            config.policy_rng_state=decision.policy_rng_state;
            if(!decision.direction||decision.status==SearchStatus::cancelled||
                decision.status==SearchStatus::invalid_input||decision.status==SearchStatus::no_legal_moves){
                failed=true;
                break;
            }

            const TurnResult turn=apply_turn(state,*decision.direction);
            if(turn.status!=TurnStatus::moved){
                failed=true;
                break;
            }

            state=turn.state;
            row.turns++;
        }

        row.score=state.score;
        row.max_tile=maximum_tile(state.board);
        row.reached_2048=state.reached_2048;
        row.completed_depth=row.turns==0?0:static_cast<std::uint32_t>(depth_sum/row.turns);
        if(failed){
            row.exit_reason="error";
        }else if(state.status==GameStatus::game_over){
            row.exit_reason="game_over";
        }else{
            row.exit_reason="max_turns";
        }
        const double wall_elapsed=std::chrono::duration<double,std::milli>(
            std::chrono::steady_clock::now()-start).count();
        row.elapsed_ms=wall_elapsed;
        return row;
    }

    void write_run_row(std::ostream& output,const RunRow& row,const std::string& fingerprint_value,
        const Options& options){
        append_row(output,row,fingerprint_value,options);
        std::ostream& progress=options.output=="-"?std::cerr:std::cout;
        progress<<"seed="<<row.seed<<" attempt="<<row.attempt<<" result="<<row.exit_reason
            <<" score="<<row.score<<" turns="<<row.turns<<'\n';
    }

    int run_games(const Options& options,const std::string& fingerprint_value){
        // 成功结果先核对配置指纹，再只派发未完成种子。
        const JournalState journal=load_journal(options.output,options,fingerprint_value);
        std::ofstream file_output;
        std::ostream* output=&std::cout;
        if(options.output!="-"){
            file_output.open(options.output,std::ios::binary|std::ios::app);
            if(!file_output){
                throw std::runtime_error("cannot open output CSV");
            }
            output=&file_output;
        }
        if(options.output=="-"||fs::file_size(options.output)==0){
            write_header(*output);
        }

        std::vector<std::uint64_t> pending_seeds;
        for(std::uint64_t offset=0;offset<options.seed_count;offset++){
            const std::uint64_t seed=options.seed_start+offset;
            if(!journal.completed_scores.contains(seed)){
                pending_seeds.push_back(seed);
            }
        }
        if(pending_seeds.empty()){
            std::cout<<"All requested seeds are already complete.\n";
            return 0;
        }

        WorkQueue queue{};
        std::atomic_size_t next_seed=0;
        const std::uint32_t worker_count=static_cast<std::uint32_t>(
            std::min<std::size_t>(options.jobs,pending_seeds.size()));
        std::vector<std::thread> workers;
        workers.reserve(worker_count);

        for(std::uint32_t worker=0;worker<worker_count;worker++){
            workers.emplace_back([&](){
                // 工作线程只算一局并投递结果，CSV 由主线程单点写入。
                while(!queue.stop_workers.load(std::memory_order_relaxed)){
                    const std::size_t index=next_seed.fetch_add(1,std::memory_order_relaxed);
                    if(index>=pending_seeds.size()){
                        break;
                    }
                    const std::uint64_t seed=pending_seeds[index];
                    const std::uint64_t attempt=journal.attempts.contains(seed)?
                        journal.attempts.at(seed)+1:1;
                    RunRow row{};
                    try{
                        row=run_game(seed,attempt,options);
                    }catch(...){
                        row.seed=seed;
                        row.attempt=attempt;
                        row.strategy=options.strategy;
                        row.exit_reason="error";
                    }
                    {
                        std::lock_guard lock(queue.mutex);
                        queue.rows.push_back(std::move(row));
                    }
                    queue.ready.notify_one();
                }
                {
                    std::lock_guard lock(queue.mutex);
                    queue.workers_finished++;
                }
                queue.ready.notify_one();
            });
        }

        std::uint32_t finished=0;
        try{
            while(finished<worker_count){
                RunRow row{};
                bool has_row=false;
                {
                    std::unique_lock lock(queue.mutex);
                    queue.ready.wait(lock,[&](){
                        return !queue.rows.empty()||queue.workers_finished>finished;
                    });
                    if(!queue.rows.empty()){
                        row=std::move(queue.rows.front());
                        queue.rows.pop_front();
                        has_row=true;
                    }else{
                        finished=queue.workers_finished;
                    }
                }
                if(has_row){
                    write_run_row(*output,row,fingerprint_value,options);
                }
            }
        }catch(...){
            queue.stop_workers.store(true,std::memory_order_relaxed);
            for(std::thread& worker:workers){
                worker.join();
            }
            throw;
        }

        for(std::thread& worker:workers){
            worker.join();
        }
        return 0;
    }

    std::vector<std::pair<std::uint64_t,Board>> make_positions(const Options& options){
        std::vector<std::pair<std::uint64_t,Board>> positions;
        positions.reserve(static_cast<std::size_t>(options.seed_count));
        std::uint64_t source_seed=options.seed_start;
        while(positions.size()<options.seed_count){
            GameState state=start_game(static_cast<std::uint32_t>(source_seed^(source_seed>>32)));
            std::uint32_t policy_state=initialize_rng(static_cast<std::uint32_t>(source_seed^0x51ED270Bu));
            for(std::uint64_t turn=0;turn<options.max_turns&&state.status==GameStatus::playing;
                turn++){
                if(turn%20==0&&positions.size()<options.seed_count){
                    const std::uint64_t id=options.seed_start+positions.size();
                    positions.emplace_back(id,state.board);
                }

                const LegalMoveList legal=legal_moves(state.board);
                if(legal.count==0){
                    break;
                }
                policy_state^=policy_state<<13;
                policy_state^=policy_state>>17;
                policy_state^=policy_state<<5;
                const Direction direction=legal.directions[policy_state%legal.count];
                const TurnResult result=apply_turn(state,direction);
                if(result.status!=TurnStatus::moved){
                    break;
                }
                state=result.state;
            }
            if(source_seed==UINT64_MAX){
                throw std::runtime_error("unable to generate requested performance positions");
            }
            source_seed++;
        }
        return positions;
    }

    RunRow run_performance_position(std::uint64_t id,const Board& board,const Options& options){
        RunRow row{};
        row.seed=id;
        row.strategy="expectimax";
        const auto cancel=std::make_shared<std::atomic_bool>(false);
        SearchConfig config{};
        config.strategy=Strategy::expectimax;
        config.max_depth=static_cast<std::uint8_t>(options.depth);
        config.node_budget=options.node_budget;
        config.weights=options.weights;

        config.time_budget_ms=40;
        const SearchResult forty=choose_move(board,config,cancel);
        config.time_budget_ms=60;
        const SearchResult sixty=choose_move(board,config,cancel);
        row.exit_reason="performance";
        row.elapsed_ms=forty.elapsed_ms;
        row.nodes=forty.nodes;
        row.completed_depth=forty.completed_depth;
        row.secondary_elapsed_ms=sixty.elapsed_ms;
        row.secondary_nodes=sixty.nodes;
        row.secondary_depth=sixty.completed_depth;
        return row;
    }

    int run_performance(const Options& options,const std::string& fingerprint_value){
        // 每个固定中途棋盘分别测40ms和60ms预算，不推进一局对战。
        const JournalState journal=load_journal(options.output,options,fingerprint_value);
        std::ofstream file_output;
        std::ostream* output=&std::cout;
        if(options.output!="-"){
            file_output.open(options.output,std::ios::binary|std::ios::app);
            if(!file_output){
                throw std::runtime_error("cannot open output CSV");
            }
            output=&file_output;
        }
        if(options.output=="-"||fs::file_size(options.output)==0){
            write_header(*output);
        }

        const auto positions=make_positions(options);
        for(const auto& [id,board]:positions){
            if(journal.completed_scores.contains(id)){
                continue;
            }
            RunRow row=run_performance_position(id,board,options);
            write_run_row(*output,row,fingerprint_value,options);
        }
        return 0;
    }

}

int main(int argc,char** argv){
    Options options{};
    if(!parse_options(argc,argv,options)){
        return argc>1&&(std::string(argv[1])=="--help"||std::string(argv[1])=="-h")?0:2;
    }

    try{
        if(options.output!="-"&&!options.output.parent_path().empty()){
            fs::create_directories(options.output.parent_path());
        }
        const std::string run_fingerprint=fingerprint(options);
        write_manifest(options,run_fingerprint);
        std::ostream& progress=options.output=="-"?std::cerr:std::cout;
        progress<<"mode="<<options.mode<<" fingerprint="<<run_fingerprint
            <<" output="<<options.output.string()<<'\n';
        return options.mode=="games"?
            run_games(options,run_fingerprint):run_performance(options,run_fingerprint);
    }catch(const std::exception& error){
        std::cerr<<"bench error: "<<error.what()<<'\n';
        return 1;
    }
}
