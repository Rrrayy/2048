#include"board_widget.hpp"

#include"visual_tokens.hpp"

#include<QKeyEvent>
#include<QMouseEvent>
#include<QFontMetricsF>
#include<QPainter>
#include<QPainterPath>
#include<QPen>
#include<QRandomGenerator>

#include<algorithm>
#include<array>
#include<cmath>

namespace tide::ui{

    namespace{

        constexpr qreal board_padding=18.0;
        constexpr qreal tile_gap=9.0;
        constexpr qreal tile_radius=6.0;
		constexpr qreal slide_end=0.56; // 前 56% 用于移动旧方块。
		constexpr qreal spawn_start=0.78; // 合成块开始弹出后再显示随机新块。

    }

    BoardWidget::BoardWidget(QWidget* parent):QWidget(parent),animation_(this),goal_shake_animation_(this){
        setMinimumSize(280,280);
        setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Expanding);
        setFocusPolicy(Qt::StrongFocus);
        setAccessibleName(QStringLiteral("2048 棋盘"));
        animation_.setDuration(180);
        animation_.setStartValue(0.0);
        animation_.setEndValue(1.0);
        animation_.setEasingCurve(QEasingCurve::Linear); // 各阶段独立应用缓动。
        QObject::connect(&animation_,&QVariantAnimation::valueChanged,this,[this](const QVariant& value){
            animation_progress_=value.toReal();
            update();
        });
        QObject::connect(&animation_,&QVariantAnimation::finished,this,[this](){
            animation_active_=false;
            animation_progress_=1.0;
            update();
			if(!goal_shake_active_&&turn_animation_finished){
				turn_animation_finished();
			}
        });
		goal_shake_animation_.setDuration(520);
		goal_shake_animation_.setStartValue(0.0);
		goal_shake_animation_.setEndValue(1.0);
		goal_shake_animation_.setEasingCurve(QEasingCurve::Linear);
		QObject::connect(&goal_shake_animation_,&QVariantAnimation::valueChanged,this,[this](const QVariant& value){
			shake_progress_=value.toReal();
			update_shake_offset(shake_progress_);
			update();
		});
		QObject::connect(&goal_shake_animation_,&QVariantAnimation::finished,this,[this](){
			goal_shake_active_=false;
			shake_progress_=1.0;
			shake_offset_={};
			update();
			if(!animation_active_&&turn_animation_finished){
				turn_animation_finished();
			}
		});
    }

    void BoardWidget::set_state(const tide::core::GameState& state){
        animation_.stop();
		goal_shake_animation_.stop();
        animation_active_=false;
		goal_shake_active_=false;
        state_=state;
        before_board_=state.board;
        shake_offset_={};
        clear_preview();
        update();
    }

    void BoardWidget::play_turn(const tide::core::GameState& state,const tide::core::TurnResult& result){
        before_board_=state_.board;
        const bool reached_goal=!state_.reached_2048&&state.reached_2048;
        last_turn_=result;
        state_=state;
        clear_preview();
        if(reduced_motion_||result.status!=tide::core::TurnStatus::moved){
            animation_.stop();
			goal_shake_animation_.stop();
            animation_active_=false;
			goal_shake_active_=false;
            animation_progress_=1.0;
			shake_progress_=1.0;
			shake_offset_={};
            update();
            return;
        }

        animation_active_=true;
        animation_progress_=0.0;
        animation_.start();
		if(reached_goal){
			for(std::size_t index=0;index<shake_frames_.size();index++){
				const qreal fade=1.0-static_cast<qreal>(index)/(shake_frames_.size()-1);
				shake_frames_[index]={
					QRandomGenerator::global()->bounded(-12,13)*fade,
					QRandomGenerator::global()->bounded(-12,13)*fade,
					QRandomGenerator::global()->bounded(-28,29)*fade/10.0
				};
			}
			shake_frames_.front()={};
			shake_frames_.back()={};
			goal_shake_active_=true;
			shake_progress_=0.0;
			update_shake_offset(0.0);
			goal_shake_animation_.start();
		}
        update();
    }

    void BoardWidget::set_preview(const tide::core::MoveResult& preview){
        preview_=preview;
        has_preview_=preview.status==tide::core::MoveStatus::moved;
        update();
    }

    void BoardWidget::clear_preview(){
        has_preview_=false;
        preview_={};
        update();
    }

    void BoardWidget::set_reduced_motion(bool reduced){
		const bool was_animating=animation_active_||goal_shake_active_;
        reduced_motion_=reduced;
        if(reduced_motion_&&animation_active_){
            animation_.stop();
            animation_active_=false;
            animation_progress_=1.0;
        }
		if(reduced_motion_&&goal_shake_active_){
			goal_shake_animation_.stop();
			goal_shake_active_=false;
			shake_progress_=1.0;
			shake_offset_={};
		}
		if(reduced_motion_&&was_animating&&turn_animation_finished){
			turn_animation_finished(); // 关闭动效时也释放等待中的自动走棋。
		}
        update();
    }

    bool BoardWidget::is_animating()const{
        return animation_active_||goal_shake_active_;
    }

    const tide::core::GameState& BoardWidget::state()const{
        return state_;
    }

    QSize BoardWidget::sizeHint()const{
        return QSize(580,580);
    }

    QRectF BoardWidget::board_rect()const{
        // 棋盘按可用区域短边居中，宽高变化时始终保持正方形。
        const qreal side=std::max<qreal>(0.0,std::min(width(),height())-board_padding*2.0);
        return QRectF((width()-side)/2.0,(height()-side)/2.0,side,side);
    }

    QRectF BoardWidget::cell_rect(std::uint8_t index)const{
        // 先从总宽度扣除五条间隔，再均分为四列或四行。
        const QRectF board=board_rect();
        const qreal cell=(board.width()-tile_gap*5.0)/4.0;
        const int row=index/4;
        const int column=index%4;
        return QRectF(board.left()+tile_gap+column*(cell+tile_gap),
            board.top()+tile_gap+row*(cell+tile_gap),cell,cell);
    }

    void BoardWidget::paint_tile(QPainter& painter,const QRectF& rect,std::uint8_t exponent,qreal opacity)const{
        if(exponent==0){
            return;
        }
        painter.save();
        painter.setOpacity(opacity);
        painter.setPen(Qt::NoPen);
        painter.setBrush(tokens::tile_color(exponent));
        painter.drawRoundedRect(rect,tile_radius,tile_radius);

        // 棋盘存指数而非数值，显示时再还原为 2 的指数次方。
        std::uint64_t value=std::uint64_t{1}<<std::min<std::uint8_t>(exponent,63);
        const QString label=QString::number(value);
        const int digits=label.size();
        int point_size=digits<=3?34:digits<=5?27:digits<=8?21:15;
        QFont font=tokens::tile_font(point_size);
        const qreal max_text_width=rect.width()*0.88;
        const qreal max_text_height=rect.height()*0.68;
        QFontMetricsF metrics(font);
        while(point_size>3&&(metrics.horizontalAdvance(label)>max_text_width||metrics.height()>max_text_height)){
			font=tokens::tile_font(--point_size);
			metrics=QFontMetricsF(font);
		}
		if(metrics.horizontalAdvance(label)>max_text_width){
			const int stretch=std::max(1,static_cast<int>(100.0*max_text_width/metrics.horizontalAdvance(label)));
			font.setStretch(stretch);
		}
		painter.setFont(font);
        painter.setPen(tokens::tile_text_color(exponent));
        painter.drawText(rect,Qt::AlignCenter,label);
        painter.restore();
    }

    void BoardWidget::paint_board(QPainter& painter)const{
        const QRectF board=board_rect();
        painter.setPen(Qt::NoPen);
        painter.setBrush(tokens::deep_water);
        painter.drawRoundedRect(board,12,12);

        for(std::uint8_t index=0;index<16;index++){
            const QRectF cell=cell_rect(index);
            painter.setBrush(tokens::empty_cell);
            painter.drawRoundedRect(cell,tile_radius,tile_radius);
        }

        if(animation_active_&&animation_progress_<slide_end){
            // 动画中先隐藏终态棋盘，再从旧棋盘逐个绘制移动来源。
			const qreal slide=QEasingCurve(QEasingCurve::OutCubic).valueForProgress(animation_progress_/slide_end);
			std::array<std::uint8_t,16> targets{}; // 未移动的旧块以原格为目标。
			for(std::uint8_t source=0;source<targets.size();source++){
				targets[source]=source;
			}
            for(std::uint8_t event_index=0;event_index<last_turn_.events.move_count;event_index++){
                const auto& move=last_turn_.events.moves[event_index];
				targets[move.source_index]=move.target_index;
            }

            for(std::uint8_t source=0;source<16;source++){
                const std::uint8_t exponent=before_board_[source];
                if(exponent==0){
                    continue;
                }
                QRectF rect=cell_rect(source);
                if(targets[source]!=source){
					const QPointF start=rect.center();
					const QPointF finish=cell_rect(targets[source]).center();
					rect.moveCenter(start+(finish-start)*slide);
                }
                paint_tile(painter,rect,exponent);
            }
        }else if(animation_active_){
			// 位移完成后绘制终态，合并目标轻弹，随机新块延迟淡入。
			const auto& events=last_turn_.events;
			const qreal pop_progress=(animation_progress_-slide_end)/(1.0-slide_end);
			const qreal pop_scale=1.0+0.10*std::sin(pop_progress*std::acos(-1.0));
			std::array<bool,16> merged{};
			for(std::uint8_t index=0;index<events.merge_count;index++){
				merged[events.merges[index].target_index]=true;
			}
			for(std::uint8_t index=0;index<16;index++){
				QRectF tile=cell_rect(index);
				if(merged[index]){
					const qreal inset=tile.width()*(1.0-pop_scale)/2.0;
					tile.adjust(inset,inset,-inset,-inset);
				}
				const bool spawned=events.has_spawn&&events.spawn.index==index;
				const qreal opacity=spawned?std::clamp((animation_progress_-spawn_start)/(1.0-spawn_start),0.0,1.0):1.0;
				paint_tile(painter,tile,state_.board[index],opacity);
			}
		}else{
            for(std::uint8_t index=0;index<16;index++){
                paint_tile(painter,cell_rect(index),state_.board[index]);
            }
        }

        if(has_preview_){
            paint_preview(painter);
        }
    }

    void BoardWidget::paint_preview(QPainter& painter)const{
        // 预览只画来源到目标的方向线和合并圈，不改动真实棋盘状态。
        painter.save();
        QPen path_pen(tokens::survey_blue,2.4,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin);
        painter.setPen(path_pen);
        for(std::uint8_t event_index=0;event_index<preview_.events.move_count;event_index++){
            const auto& move=preview_.events.moves[event_index];
            const QPointF start=cell_rect(move.source_index).center();
            const QPointF finish=cell_rect(move.target_index).center();
            if(start==finish){
                continue;
            }
            const QPointF mid=start+(finish-start)*0.35; // 箭头先走短线段，留出清晰的方向尖端。
            painter.drawLine(start,mid);
            const qreal angle=std::atan2(finish.y()-mid.y(),finish.x()-mid.x()); // 根据方向计算箭头两翼角度。
            const qreal arrow=8.0; // 箭头翼长以逻辑像素计，缩放时保持容易辨认。
            const QPointF left=finish-QPointF(std::cos(angle-0.55)*arrow,std::sin(angle-0.55)*arrow);
            const QPointF right=finish-QPointF(std::cos(angle+0.55)*arrow,std::sin(angle+0.55)*arrow);
            painter.drawLine(mid,finish);
            painter.drawLine(finish,left);
            painter.drawLine(finish,right);
        }

        QPen ring_pen(tokens::terracotta,2.5);
        painter.setPen(ring_pen);
        painter.setBrush(Qt::NoBrush);
        for(std::uint8_t index=0;index<preview_.events.merge_count;index++){
            const auto& merge=preview_.events.merges[index];
            const QRectF target=cell_rect(merge.target_index).adjusted(7,7,-7,-7);
            painter.drawEllipse(target);
            painter.drawEllipse(target.adjusted(5,5,-5,-5));
        }
        painter.restore();
    }

    void BoardWidget::paintEvent(QPaintEvent*){
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setRenderHint(QPainter::TextAntialiasing);
        painter.fillRect(rect(),tokens::paper);
		if(goal_shake_active_){
			const QPointF center=board_rect().center();
			painter.save();
			painter.translate(shake_offset_.x,shake_offset_.y);
			painter.translate(center);
			painter.rotate(shake_offset_.angle);
			painter.translate(-center);
		}
        paint_board(painter);
        if(state_.status==tide::core::GameStatus::game_over&&!animation_active_){
            paint_game_over(painter); // 终局时在最终棋盘上给出清晰、可操作的反馈。
        }
		if(goal_shake_active_){
			painter.restore();
		}
    }

	void BoardWidget::update_shake_offset(qreal progress){
		const qreal frame_position=std::clamp(progress,0.0,1.0)*(shake_frames_.size()-1);
		const std::size_t first=static_cast<std::size_t>(frame_position);
		const std::size_t second=std::min(first+1,shake_frames_.size()-1);
		const qreal blend=frame_position-first;
		const ShakeFrame& start=shake_frames_[first];
		const ShakeFrame& finish=shake_frames_[second];
		shake_offset_={
			start.x+(finish.x-start.x)*blend,
			start.y+(finish.y-start.y)*blend,
			start.angle+(finish.angle-start.angle)*blend
		};
	}

    void BoardWidget::paint_game_over(QPainter& painter)const{
        const QRectF board=board_rect();
        painter.save();
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(tokens::ink.red(),tokens::ink.green(),tokens::ink.blue(),110));
        painter.drawRoundedRect(board,12,12);

        const qreal card_width=std::min<qreal>(board.width()-32.0,360.0);
        const QRectF card(board.center().x()-card_width/2.0,board.center().y()-74.0,
            card_width,148.0);
        painter.setBrush(tokens::paper);
        painter.drawRoundedRect(card,12,12);
        painter.setPen(tokens::ink);
        painter.setFont(tokens::body_font(20,QFont::DemiBold));
        painter.drawText(QRectF(card.left()+16,card.top()+18,card.width()-32,34),
            Qt::AlignCenter,QStringLiteral("本局结束"));

        painter.setFont(tokens::body_font(12));
        painter.setPen(tokens::muted_ink);
        painter.drawText(QRectF(card.left()+18,card.top()+59,card.width()-36,35),
            Qt::AlignCenter,QStringLiteral("没有可移动或合并的方向"));
        painter.setPen(tokens::survey_blue);
        painter.drawText(QRectF(card.left()+18,card.top()+101,card.width()-36,24),
            Qt::AlignCenter,QStringLiteral("顶部「新局」可再试一次"));
        painter.restore();
    }

    void BoardWidget::keyPressEvent(QKeyEvent* event){
        // 把方向键和 WASD 归一成规则层的 Direction 枚举。
        std::optional<tide::core::Direction> direction{}; // 非方向键保持空值并交给 QWidget 默认处理。
        switch(event->key()){
        case Qt::Key_Up:case Qt::Key_W:direction=tide::core::Direction::up;break;
        case Qt::Key_Left:case Qt::Key_A:direction=tide::core::Direction::left;break;
        case Qt::Key_Down:case Qt::Key_S:direction=tide::core::Direction::down;break;
        case Qt::Key_Right:case Qt::Key_D:direction=tide::core::Direction::right;break;
        default:QWidget::keyPressEvent(event);return;
        }
        if(direction&&direction_requested){
            direction_requested(*direction);
            event->accept();
        }else{
            event->ignore();
        }
    }

	void BoardWidget::mousePressEvent(QMouseEvent* event){
		if(event->button()!=Qt::LeftButton||!cell_clicked){
			QWidget::mousePressEvent(event);
			return;
		}
		const QPointF position=event->position();
		for(std::uint8_t index=0;index<16;index++){
			if(cell_rect(index).contains(position)){
				cell_clicked(index); // UI 格子与规则层索引保持行优先一致。
				event->accept();
				return;
			}
		}
		QWidget::mousePressEvent(event);
	}

}
