#pragma once

#include"ai_worker.hpp"
#include"../storage/game_store.hpp"
#include"../core/game_rules.hpp"

#include<QFuture>
#include<QFutureWatcher>
#include<QObject>
#include<QTimer>

#include<cstdint>
#include<functional>
#include<memory>
#include<optional>

namespace tide::app{

    // 描述输入应由玩家还是自动策略控制。
    enum class ControllerMode:std::uint8_t{classic,auto_paused,auto_running};

    // 让窗口订阅状态变化，不让界面直接改写控制器棋盘。
    struct ControllerCallbacks{
        std::function<void(const tide::core::GameState&)> state_changed{};
        std::function<void(const tide::core::GameState&,const tide::core::TurnResult&)> turn_committed{};
        std::function<void(ControllerMode)> mode_changed{};
        std::function<void(const SearchResponse&)> analysis_ready{};
        std::function<void(const QString&)> message{};
		std::function<bool()> turn_animation_active{}; // 窗口提供棋盘动画状态。
    };

    class GameController:public QObject{
    public:
        explicit GameController(tide::storage::GameStore& store,QObject* parent=nullptr);
        ~GameController()override;

        void set_callbacks(ControllerCallbacks callbacks);
        void start_new_game(std::uint32_t seed);
        bool submit_manual(tide::core::Direction direction);
        bool undo_manual();
        [[nodiscard]] bool can_undo()const;
        [[nodiscard]] bool can_use_hammer()const;
        [[nodiscard]] bool hammer_used()const;
        bool use_hammer(std::uint8_t cell_index);
        [[nodiscard]] bool can_use_rewind()const;
        [[nodiscard]] bool rewind_used()const;
        bool use_rewind();
        [[nodiscard]] bool can_use_double()const;
        [[nodiscard]] bool double_used()const;
        bool use_double(std::uint8_t cell_index);
        void enter_auto_mode();
        void leave_auto_mode();
        void start_auto(tide::ai::Strategy strategy);
        void pause_auto();
        void step_auto();
        void analyze_strategies();
        bool submit_preview(tide::core::Direction direction);
        [[nodiscard]] tide::core::MoveResult preview(tide::core::Direction direction)const;
        [[nodiscard]] const tide::core::GameState& state()const;
        [[nodiscard]] ControllerMode mode()const;
        [[nodiscard]] bool is_search_active()const;
        [[nodiscard]] std::uint64_t best_score()const;
        void set_speed(int delay_ms);
		void on_turn_animation_finished(); // 唤醒等待动画的自动或单步请求。

    private:
        void dispatch_auto_move();
        void launch_request(SearchPurpose purpose,const tide::ai::SearchConfig& config);
        void handle_response(const SearchResponse& response);
        bool commit(tide::core::Direction direction);
        void update_best_score();
        void persist_best_score();
        void publish_state();
        void publish_mode();
        void publish_message(const QString& message);
        void cancel_active_request();
        void schedule_next_auto_move();

        tide::storage::GameStore& store_;
        tide::core::GameState state_{};
        std::optional<tide::core::GameState> undo_state_{}; // 仅保留上一手经典模式棋盘与随机状态。
        std::optional<tide::core::GameState> rewind_state_{}; // 一次性回溯道具使用时恢复的上一手完整状态。
        ControllerCallbacks callbacks_{};
        QTimer auto_timer_{};
        QTimer best_score_retry_timer_{};                  //设置暂时不可写时限制重试频率
        QFutureWatcher<SearchResponse>* watcher_=nullptr;
        QFuture<SearchResponse> active_future_{};
        std::shared_ptr<std::atomic_bool> active_cancel_{};
        ControllerMode mode_=ControllerMode::classic;
        tide::ai::Strategy auto_strategy_=tide::ai::Strategy::expectimax;
        std::uint64_t best_score_=0;                    //持久化的经典模式最高分
        bool best_score_dirty_=false;                    //写盘失败后等待下一步再次尝试
        std::uint64_t session_id_=0;                    //每次新局递增，隔离旧棋局任务
        std::uint64_t revision_=0;                      //每次提交有效回合递增
        std::uint64_t next_request_id_=0;                //生成全局递增的后台请求编号
        std::uint64_t active_request_id_=0;              //当前唯一可接受的请求
        bool search_active_=false;                       //任务运行期间禁止重复提交请求
        bool single_step_pending_=false;                 //搜索完成后至多提交一个方向
        bool hammer_used_=false;                         //消除锤每局限用一次。
        bool rewind_used_=false;                         //时光回溯每局限用一次。
        bool double_used_=false;                         //加倍道具每局限用一次。
        bool best_score_error_reported_=false;            //避免持久化故障反复刷提示
        int speed_delay_ms_=180;                         //自动连续走棋之间的界面等待
    };

}
