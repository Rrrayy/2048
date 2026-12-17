#pragma once

#include"../app/game_controller.hpp"
#include"board_widget.hpp"

#include<QMainWindow>
#include<QSettings>
#include<QTimer>

#include<array>
#include<optional>

class QComboBox;
class QLabel;
class QProgressBar;
class QPushButton;
class QSlider;
class QSplitter;
class QStackedWidget;
class QToolButton;
class QWidget;

namespace tide::ui{

    // 组合游戏视图与控制面板，把输入意图转交给 GameController。
    class MainWindow:public QMainWindow{
    public:
        explicit MainWindow(QSettings& settings,QWidget* parent=nullptr);

        [[nodiscard]] tide::app::GameController& controller();
        [[nodiscard]] BoardWidget* board_widget()const;
        void select_mode(bool spectator);

    protected:
        void resizeEvent(QResizeEvent* event)override;

    private:
        QWidget* create_header();
        QWidget* create_score_panel();
        QWidget* create_goal_panel();
        QWidget* create_controls_panel();
        QWidget* create_analysis_panel();
		QWidget* create_powerup_panel();
        QWidget* create_direction_pad();
        void create_window_layout();
		void show_tutorial(); // 在独立棋盘上演示一次合并。
		void dismiss_onboarding(); // 记住玩家已跳过或完成首次提示。
		void request_direction(tide::core::Direction direction); // 键盘和方向按钮共用入口。
        void bind_controller();
        void update_state_labels(const tide::core::GameState& state);
        void update_mode_controls(tide::app::ControllerMode mode);
        void show_preview(tide::core::Direction direction);
        void show_analysis(const tide::app::SearchResponse& response);
        void clear_analysis();
        void set_status(const QString& message);
		void select_powerup(int powerup);
		void handle_powerup_cell(std::uint8_t index);
		void update_powerup_controls();

		QSettings& settings_; // 应用实例持有设置，窗口在同一位置记录新手提示。
        tide::storage::GameStore store_;                 //窗口存活期间负责最高分读写
        tide::app::GameController controller_;           //拥有唯一可提交的主局状态
        BoardWidget* board_=nullptr;                     //棋盘绘制和键盘入口
        QSplitter* splitter_=nullptr;                    //宽屏左右排布、窄屏上下排布
        QWidget* analysis_panel_=nullptr;                //四方向与三策略解释面板
		QStackedWidget* right_panel_stack_=nullptr; // 经典模式显示道具，观战模式显示分析。
		QWidget* powerup_panel_=nullptr;
		std::array<QToolButton*,3> powerup_buttons_{};
		int selected_powerup_=-1; // 0 锤、1 回溯、2 加倍。
		QWidget* auto_controls_=nullptr; // 观战才显示策略、速度和自动走棋。
		QWidget* onboarding_=nullptr; // 第一次进入经典模式时显示的练习入口。
        QComboBox* mode_combo_=nullptr;                 // 经典手动与 AI 观战模式切换。
        QComboBox* strategy_combo_=nullptr;             // 观战自动运行时选择随机、贪心或 Expectimax。
        QPushButton* auto_button_=nullptr;
        QPushButton* step_button_=nullptr;
        QPushButton* analyze_button_=nullptr;
        QPushButton* undo_button_=nullptr; // 撤销一次经典模式移动。
        QPushButton* play_preview_button_=nullptr;
        QPushButton* clear_preview_button_=nullptr;
        QLabel* score_value_=nullptr;                   // 当前棋局的真实累计分。
		QLabel* score_gain_=nullptr; // 短暂呈现最近一个合并回合的增分。
		QTimer score_gain_timer_; // 新合并重置计时，旧提示不会提前清掉新分数。
        QLabel* best_value_=nullptr;                    // QSettings 持久化的最高分。
        QLabel* turn_value_=nullptr;                    // 已提交的有效回合数。
        QLabel* goal_value_=nullptr;                    // 当前最高方块与 2048 目标。
        QLabel* goal_status_=nullptr;                   // 说明目标状态和游戏基本操作。
        QProgressBar* goal_progress_=nullptr;            // 以合并层级显示目标进度。
        QLabel* status_label_=nullptr;                  // 显示状态栏同步的简短反馈。
        QLabel* preview_label_=nullptr;                 // 说明当前预览方向与提交提示。
        QSlider* speed_slider_=nullptr;                 // 自动模式每步之间的可调等待时间。
        std::array<QToolButton*,3> strategy_buttons_{};  //每种策略一个可选方向按钮
        std::array<QLabel*,3> strategy_details_{};       //显示该策略估值和搜索诊断
        std::array<std::optional<tide::core::Direction>,3> strategy_directions_{}; //分析完成后缓存的方向
        QLabel* search_depth_=nullptr; // 四个方向共用的最后完整深度。
        std::array<QToolButton*,4> direction_buttons_{}; // 按上、左、下、右展示 Expectimax 候选。
        std::array<bool,4> direction_legal_{}; // 当前分析快照中可预览的方向。
        std::optional<tide::core::Direction> selected_preview_{}; //当前棋盘上展示的预览方向
		std::optional<tide::core::Direction> pending_direction_; // 经典模式动画期间只保留最新方向。
        bool restoring_mode_=false;                      //同步界面模式时避免重复触发切换逻辑
    };

}
