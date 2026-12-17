#include"game_controller.hpp"

#include<QtConcurrent/QtConcurrentRun>

#include<QRandomGenerator>

#include<algorithm>
#include<utility>

namespace tide::app{

    namespace{
        // 道具改变棋盘但不走回合，因此直接按核心规则重算终局状态。
        void refresh_board_status(tide::core::GameState& state){
            state.status=tide::core::legal_moves(state.board).count==0?
                tide::core::GameStatus::game_over:tide::core::GameStatus::playing;
            for(const std::uint8_t exponent:state.board){
                if(exponent>=11){
                    state.reached_2048=true;
                    break;
                }
            }
        }

        // UI 动画期间禁止点道具，避免动画中的显示棋盘与真实状态错位。
        bool board_animation_active(const ControllerCallbacks& callbacks){
            return callbacks.turn_animation_active&&callbacks.turn_animation_active();
        }
    }

    GameController::GameController(tide::storage::GameStore& store,QObject* parent):
        QObject(parent),store_(store),best_score_(store.load_best_score()){
        // 单次定时器用于把 AI 搜索与界面动画错开，避免不受控地连续派发。
        auto_timer_.setSingleShot(true);
        QObject::connect(&auto_timer_,&QTimer::timeout,this,[this](){dispatch_auto_move();});
        best_score_retry_timer_.setSingleShot(true);
        QObject::connect(&best_score_retry_timer_,&QTimer::timeout,this,[this](){persist_best_score();});
        start_new_game(QRandomGenerator::global()->generate());
    }

    GameController::~GameController(){
        // Future 的任务捕获请求快照，析构前先协作取消并等其停止。
        auto_timer_.stop();
        best_score_retry_timer_.stop();
        cancel_active_request();
        if(active_future_.isRunning()){
            active_future_.waitForFinished();
        }
    }

    void GameController::set_callbacks(ControllerCallbacks callbacks){
        callbacks_=std::move(callbacks);
        publish_state();
        publish_mode();
    }

    void GameController::start_new_game(std::uint32_t seed){
        // 提升局号和版本号，让旧局或旧棋盘的异步结果失去提交资格。
        const bool was_auto_mode=mode_!=ControllerMode::classic;
        auto_timer_.stop();
        cancel_active_request();
        single_step_pending_=false;
        undo_state_.reset();
        rewind_state_.reset();
        hammer_used_=false;
        rewind_used_=false;
        double_used_=false;
        // 新局保留当前玩法；AI 观战新局先暂停，避免马上自动落子。
        mode_=was_auto_mode?ControllerMode::auto_paused:ControllerMode::classic;
        session_id_++;
        revision_++;
        state_=tide::core::start_game(seed);
        publish_state();
        publish_mode();
    }

    bool GameController::submit_manual(tide::core::Direction direction){
        if(mode_!=ControllerMode::classic||search_active_){
            publish_message(QStringLiteral("请切换到经典模式后手动移动"));
            return false;
        }
        return commit(direction);
    }

    bool GameController::undo_manual(){
        if(mode_!=ControllerMode::classic||search_active_||!undo_state_){
            return false;
        }
        state_=*undo_state_; // 一并恢复分数、步数与随机数状态，重做后仍可复现。
        undo_state_.reset();
        revision_++; // 使撤销前发出的快照结果失效。
        publish_state();
        publish_message(QStringLiteral("已撤销上一步"));
        return true;
    }

    bool GameController::can_undo()const{
        return mode_==ControllerMode::classic&&!search_active_&&undo_state_.has_value();
    }

    bool GameController::can_use_hammer()const{
        return mode_==ControllerMode::classic&&state_.status==tide::core::GameStatus::playing&&
            !search_active_&&!hammer_used_&&!board_animation_active(callbacks_)&&
            std::any_of(state_.board.begin(),state_.board.end(),[](std::uint8_t exponent){return exponent!=0;});
    }

    bool GameController::hammer_used()const{
        return hammer_used_;
    }

    bool GameController::use_hammer(std::uint8_t cell_index){
        if(!can_use_hammer()||cell_index>=state_.board.size()||state_.board[cell_index]==0){
            return false;
        }
        state_.board[cell_index]=0;
        hammer_used_=true;
        refresh_board_status(state_);
        revision_++;
        publish_state();
        publish_message(QStringLiteral("消除锤已使用"));
        return true;
    }

    bool GameController::can_use_rewind()const{
        return mode_==ControllerMode::classic&&state_.status==tide::core::GameStatus::playing&&
            !search_active_&&!rewind_used_&&rewind_state_.has_value()&&
            !board_animation_active(callbacks_);
    }

    bool GameController::rewind_used()const{
        return rewind_used_;
    }

    bool GameController::use_rewind(){
        if(!can_use_rewind()){
            return false;
        }
        state_=*rewind_state_; // 恢复棋盘、得分、步数与 RNG 的同一份回合前快照。
        rewind_state_.reset();
        undo_state_.reset(); // 避免普通撤销与一次性回溯重复恢复旧快照。
        rewind_used_=true; // 道具额度不随棋局状态回退。
        revision_++;
        publish_state();
        publish_message(QStringLiteral("时光回溯已使用"));
        return true;
    }

    bool GameController::can_use_double()const{
        return mode_==ControllerMode::classic&&state_.status==tide::core::GameStatus::playing&&
            !search_active_&&!double_used_&&!board_animation_active(callbacks_)&&
            std::any_of(state_.board.begin(),state_.board.end(),[](std::uint8_t exponent){return exponent>0&&exponent<63;});
    }

    bool GameController::double_used()const{
        return double_used_;
    }

    bool GameController::use_double(std::uint8_t cell_index){
        if(!can_use_double()||cell_index>=state_.board.size()||state_.board[cell_index]==0||
            state_.board[cell_index]>=63){
            return false;
        }
        state_.board[cell_index]++;
        double_used_=true;
        refresh_board_status(state_);
        revision_++;
        publish_state();
        publish_message(QStringLiteral("加倍道具已使用"));
        return true;
    }

    void GameController::enter_auto_mode(){
        if(mode_==ControllerMode::auto_running){
            pause_auto();
        }
        undo_state_.reset(); // AI 观战操作不混入玩家的经典模式撤销记录。
        mode_=ControllerMode::auto_paused;
        publish_mode();
    }

    void GameController::leave_auto_mode(){
        auto_timer_.stop();
        single_step_pending_=false;
        if(mode_==ControllerMode::auto_running){
            mode_=ControllerMode::auto_paused;
        }
        cancel_active_request();
        undo_state_.reset();
        mode_=ControllerMode::classic;
        publish_mode();
    }

    void GameController::start_auto(tide::ai::Strategy strategy){
        if(state_.status==tide::core::GameStatus::game_over){
            publish_message(QStringLiteral("本局已结束，请开新局后再观战"));
            return;
        }
        auto_strategy_=strategy;
        single_step_pending_=false;
        mode_=ControllerMode::auto_running;
        publish_mode();
        if(!search_active_){
            schedule_next_auto_move();
        }
    }

    void GameController::pause_auto(){
        auto_timer_.stop();
        single_step_pending_=false;
        mode_=ControllerMode::auto_paused;
        cancel_active_request();
        publish_mode();
    }

    void GameController::step_auto(){
        if(mode_==ControllerMode::classic){
            enter_auto_mode();
        }
        if(mode_==ControllerMode::auto_running){
            pause_auto();
        }
        single_step_pending_=true;
        if(!search_active_){
            dispatch_auto_move();
        }
    }

    void GameController::analyze_strategies(){
        if(mode_==ControllerMode::classic){
            enter_auto_mode();
        }
        if(mode_==ControllerMode::auto_running||search_active_){
            publish_message(QStringLiteral("请暂停并等待当前计算结束后再分析"));
            return;
        }
        tide::ai::SearchConfig config{}; // 分析与自动走棋共用同一套冻结策略参数。
        config.strategy=tide::ai::Strategy::expectimax;
        config.max_depth=6; // 在自动走棋中多评估一层完整玩家行动。
        config.node_budget=300000; // 12个配对种子小样本均分提升约9.5%。
        config.time_budget_ms=500; // 交互分析使用与自动模式一致的响应时间上限。
        config.policy_rng_state=state_.rng_state^0x9E3779B9u;
        launch_request(SearchPurpose::analyze_strategies,config);
    }

    bool GameController::submit_preview(tide::core::Direction direction){
        if(mode_!=ControllerMode::auto_paused||search_active_||
			(callbacks_.turn_animation_active&&callbacks_.turn_animation_active())){
            return false;
        }
        return commit(direction);
    }

    tide::core::MoveResult GameController::preview(tide::core::Direction direction)const{
        return tide::core::simulate_move(state_.board,direction);
    }

    const tide::core::GameState& GameController::state()const{
        return state_;
    }

    ControllerMode GameController::mode()const{
        return mode_;
    }

    bool GameController::is_search_active()const{
        return search_active_;
    }

    std::uint64_t GameController::best_score()const{
        return best_score_;
    }

    void GameController::set_speed(int delay_ms){
        speed_delay_ms_=std::clamp(delay_ms,60,1200);
		if(auto_timer_.isActive()){
			auto_timer_.start(speed_delay_ms_); // 将新速度应用到当前等待。
		}
    }

	void GameController::on_turn_animation_finished(){
		if(single_step_pending_){
			dispatch_auto_move();
		}else{
			schedule_next_auto_move();
		}
	}

    void GameController::dispatch_auto_move(){
        if(search_active_||state_.status==tide::core::GameStatus::game_over||
			(callbacks_.turn_animation_active&&callbacks_.turn_animation_active())||
            (mode_!=ControllerMode::auto_running&&!single_step_pending_)){
            return;
        }
        tide::ai::SearchConfig config{}; // 每次请求只使用当前已选策略，不修改主局状态。
        config.strategy=auto_strategy_;
        config.max_depth=6; // 在自动走棋中多评估一层完整玩家行动。
        config.node_budget=300000; // 12个配对种子小样本均分提升约9.5%。
        config.time_budget_ms=500; // 达到交互时限时以最后完整深度的结果回退。
        config.policy_rng_state=state_.rng_state^static_cast<std::uint32_t>(state_.turn+1);
        launch_request(SearchPurpose::automatic_move,config);
    }

    void GameController::launch_request(SearchPurpose purpose,const tide::ai::SearchConfig& config){
        if(search_active_){
            publish_message(QStringLiteral("上一条搜索仍在退出，请稍候"));
            return;
        }
        // 将可变主局状态复制到请求中，后台只读取这份独立快照。
        SearchRequest request{}; // 通过值快照隔离工作线程读取的数据。
        request.request_id=++next_request_id_;
        request.session_id=session_id_;
        request.revision=revision_;
        request.board=state_.board;
        request.config=config;
        request.purpose=purpose;
        request.cancel_requested=std::make_shared<std::atomic_bool>(false);

        active_request_id_=request.request_id;
        active_cancel_=request.cancel_requested;
        search_active_=true;
        // Watcher 属于 GUI 线程，finished 回调在此处安全地校验并提交结果。
        watcher_=new QFutureWatcher<SearchResponse>(this);
        QFutureWatcher<SearchResponse>* watcher=watcher_; // 回调捕获当前 watcher，完成后安全释放。
        QObject::connect(watcher,&QFutureWatcher<SearchResponse>::finished,this,[this,watcher](){
            const SearchResponse response=watcher->result(); // finished 后读取已完成的值结果。
            watcher->deleteLater();
            watcher_=nullptr;
            active_future_={};
            search_active_=false;
            active_cancel_.reset();
            handle_response(response);
            if(mode_==ControllerMode::auto_running&&!search_active_){
                schedule_next_auto_move();
            }else if(single_step_pending_&&!search_active_){
                dispatch_auto_move();
            }
        });

        // Qt 线程池只运行纯搜索函数，不访问 QWidget 或控制器成员。
        active_future_=QtConcurrent::run([request=std::move(request)](){
            return AiWorker::evaluate_request(request);
        });
        watcher_->setFuture(active_future_);
    }

    void GameController::handle_response(const SearchResponse& response){
        // 请求号防重复，局号与版本号防止重开或新走一步后的迟到结果。
        if(response.request_id!=active_request_id_){
            return;
        }
        if(response.session_id!=session_id_||response.revision!=revision_){
            return;
        }
        if(!response.succeeded){
            single_step_pending_=false;
            if(callbacks_.analysis_ready&&response.purpose==SearchPurpose::analyze_strategies){
                callbacks_.analysis_ready(response);
            }
            publish_message(QString::fromStdString(response.error));
            if(mode_==ControllerMode::auto_running){
                pause_auto();
            }
            return;
        }
        if(response.purpose==SearchPurpose::analyze_strategies){
            if(callbacks_.analysis_ready){
                callbacks_.analysis_ready(response);
            }
            publish_message(QStringLiteral("三种策略已完成同盘分析"));
            return;
        }

        const std::size_t strategy_index=static_cast<std::size_t>(auto_strategy_); // 枚举顺序与 Worker 返回数组顺序一致。
        const tide::ai::SearchResult& result=response.results[strategy_index];
        if(result.status==tide::ai::SearchStatus::cancelled){
            single_step_pending_=false;
            return;
        }
        if(!result.direction){
            single_step_pending_=false;
            publish_message(QStringLiteral("搜索未返回可执行方向，自动游玩已暂停"));
            if(mode_==ControllerMode::auto_running){
                pause_auto();
            }
            return;
        }
        if(mode_==ControllerMode::auto_running||single_step_pending_){
            single_step_pending_=false;
            if(!commit(*result.direction)&&mode_==ControllerMode::auto_running){
                pause_auto();
            }
        }
    }

    bool GameController::commit(tide::core::Direction direction){
        // 这是手动与自动走棋共用的唯一规则提交入口。
        const tide::core::TurnResult result=tide::core::apply_turn(state_,direction);
        if(result.status==tide::core::TurnStatus::unchanged){
            publish_message(QStringLiteral("这个方向不会改变棋盘"));
            return false;
        }
        if(result.status!=tide::core::TurnStatus::moved){
            publish_message(QStringLiteral("当前棋局不能执行这一步"));
            return false;
        }
        if(mode_==ControllerMode::classic){
            undo_state_=state_; // 只保存成功移动之前的完整状态。
            rewind_state_=state_; // 为单局一次的时光回溯保存同一回合前状态。
        }
        state_=result.state;
        revision_++;
        update_best_score();
        if(callbacks_.turn_committed){
            callbacks_.turn_committed(state_,result);
        }
        if(state_.status==tide::core::GameStatus::game_over){
            auto_timer_.stop();
            if(mode_==ControllerMode::auto_running){
                mode_=ControllerMode::auto_paused;
                publish_mode();
            }
            publish_message(QStringLiteral("棋盘已无可移动方向"));
        }
        return true;
    }

    void GameController::publish_state(){
        if(callbacks_.state_changed){
            callbacks_.state_changed(state_);
        }
    }

    void GameController::publish_mode(){
        if(callbacks_.mode_changed){
            callbacks_.mode_changed(mode_);
        }
    }

    void GameController::publish_message(const QString& message){
        if(callbacks_.message){
            callbacks_.message(message);
        }
    }

    void GameController::cancel_active_request(){
        if(active_cancel_){
            active_cancel_->store(true,std::memory_order_relaxed);
        }
    }

    void GameController::schedule_next_auto_move(){
        if(mode_==ControllerMode::auto_running&&!auto_timer_.isActive()&&!search_active_&&
			!(callbacks_.turn_animation_active&&callbacks_.turn_animation_active())){
            auto_timer_.start(speed_delay_ms_);
        }
    }

    void GameController::update_best_score(){
        if(state_.score>best_score_){
            best_score_=state_.score;
            best_score_dirty_=true;
        }
        persist_best_score();
    }

    void GameController::persist_best_score(){
        if(!best_score_dirty_){
            return;
        }
        if(best_score_retry_timer_.isActive()){
            return;
        }

        if(store_.save_best_score(best_score_)){
            best_score_dirty_=false;
            if(best_score_error_reported_){
                best_score_error_reported_=false;
                publish_message(QStringLiteral("最高分保存已恢复"));
            }
        }else{
            if(!best_score_error_reported_){
                best_score_error_reported_=true;
                publish_message(store_.last_error());
            }
            best_score_retry_timer_.start(5000);
        }
    }

}
