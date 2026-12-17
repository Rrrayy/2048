#pragma once

#include"../core/game_rules.hpp"

#include<QVariantAnimation>
#include<QWidget>
#include<QPainter>

#include<array>
#include<functional>
#include<optional>

class QKeyEvent;
class QMouseEvent;
class QPaintEvent;

namespace tide::ui{

    // 只负责棋盘绘制、键盘输入和动画，不直接提交规则回合。
    class BoardWidget:public QWidget{
    public:
        explicit BoardWidget(QWidget* parent=nullptr);

        void set_state(const tide::core::GameState& state);
        void play_turn(const tide::core::GameState& state,const tide::core::TurnResult& result);
        void set_preview(const tide::core::MoveResult& preview);
        void clear_preview();
        void set_reduced_motion(bool reduced);
        [[nodiscard]] bool is_animating()const;
        [[nodiscard]] const tide::core::GameState& state()const;
        std::function<void(tide::core::Direction)> direction_requested{}; //把方向意图交给窗口和控制器
		std::function<void(std::uint8_t)> cell_clicked{}; // 将棋盘格点击转换为行优先索引。
		std::function<void()> turn_animation_finished{}; // 自然结束或关闭动效时通知窗口。

    protected:
        void paintEvent(QPaintEvent* event)override;
        void keyPressEvent(QKeyEvent* event)override;
		void mousePressEvent(QMouseEvent* event)override;
        QSize sizeHint()const override;

    private:
        QRectF board_rect()const;
        QRectF cell_rect(std::uint8_t index)const;
        void paint_tile(QPainter& painter,const QRectF& rect,std::uint8_t exponent,
            qreal opacity=1.0)const;
        void paint_board(QPainter& painter)const;
        void paint_preview(QPainter& painter)const;
        void paint_game_over(QPainter& painter)const;
        void update_shake_offset(qreal progress);

        struct ShakeFrame{
            qreal x=0.0;
            qreal y=0.0;
            qreal angle=0.0;
        };

        tide::core::GameState state_{};                  //当前应显示的完整棋局
        tide::core::Board before_board_{};                //动画起点的旧棋盘快照
        tide::core::TurnResult last_turn_{};              //本次位移与合并事件
        tide::core::MoveResult preview_{};                //仅显示、不提交的方向模拟
        bool has_preview_=false;                          //预览有效时才绘制潮线
        bool reduced_motion_=false;                       //无障碍选项关闭过渡动画
        bool animation_active_=false;                     //控制绘制使用动画前状态
        bool goal_shake_active_=false;                     //首次合成2048时抖动棋盘
        qreal animation_progress_=1.0;                    //动画归一化进度，0到1
        qreal shake_progress_=1.0;                         //达成目标动画进度
        ShakeFrame shake_offset_{};                        //当前棋盘平移和旋转
        std::array<ShakeFrame,9> shake_frames_{};           //一次庆祝动画的随机关键帧
        QVariantAnimation animation_{};                   //驱动重绘进度的 Qt 动画对象
        QVariantAnimation goal_shake_animation_{};         //独立驱动2048达成抖动
    };

}
