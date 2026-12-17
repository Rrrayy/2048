#include"main_window.hpp"

#include"visual_tokens.hpp"

#include<QCheckBox>
#include<QComboBox>
#include<QDialog> // 隔离练习和正在进行的棋局。
#include<QFontDatabase>
#include<QFrame>
#include<QGridLayout>
#include<QHBoxLayout>
#include<QLabel>
#include<QMessageBox>
#include<QIcon>
#include<QPainterPath>
#include<QPixmap>
#include<QPushButton>
#include<QProgressBar>
#include<QRandomGenerator>
#include<QScrollArea>
#include<QSlider>
#include<QSplitter>
#include<QStackedWidget>
#include<QStatusBar>
#include<QToolButton>
#include<QVBoxLayout>

#include<algorithm>
#include<array>
#include<cmath>
#include<utility>

namespace tide::ui{

    namespace{

		constexpr int slow_delay_ms=900; // 滑块左端的回合等待时间。
		constexpr int fast_delay_ms=60; // 滑块右端的回合等待时间。
		constexpr int default_delay_ms=180; // 保留原来的默认节奏。
		constexpr auto onboarding_key="ui/onboarding_dismissed"; // 只记录首次提示是否已处理。
		constexpr auto auto_delay_key="ui/auto_delay_ms"; // 记住观战间隔。
		constexpr auto reduced_motion_key="ui/reduced_motion"; // 记住动效偏好。

        QLabel* make_label(const QString& text,const QString& style={},QWidget* parent=nullptr){
            auto* label=new QLabel(text,parent);
            label->setStyleSheet(style);
            return label;
        }

        QFrame* divider(QWidget* parent=nullptr){
            auto* line=new QFrame(parent);
            line->setFrameShape(QFrame::HLine);
            line->setFrameShadow(QFrame::Plain);
            line->setStyleSheet(QStringLiteral("color:#CAD9CC;background:#CAD9CC;max-height:1px;"));
            return line;
        }

        QString score_string(std::uint64_t score){
            return QLocale(QLocale::English).toString(static_cast<qulonglong>(score));
        }

        QString direction_name(std::optional<tide::core::Direction> direction){
            if(!direction){
                return QStringLiteral("无合法方向");
            }
            switch(*direction){
            case tide::core::Direction::up:return QStringLiteral("向上");
            case tide::core::Direction::left:return QStringLiteral("向左");
            case tide::core::Direction::down:return QStringLiteral("向下");
            case tide::core::Direction::right:return QStringLiteral("向右");
            }
            return QStringLiteral("未知方向");
        }

        std::optional<tide::core::Direction> best_direction(const tide::ai::SearchResult& result){
            return result.direction;
        }

		QIcon powerup_icon(int index){
			QPixmap icon(48,48);
			icon.fill(Qt::transparent);
			QPainter painter(&icon);
			painter.setRenderHint(QPainter::Antialiasing);
			QPen pen(QColor(QStringLiteral("#165D73")),4,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin);
			painter.setPen(pen);
			if(index==0){
				painter.drawLine(QPointF(15,31),QPointF(33,13));
				QPainterPath head;
				head.moveTo(25,9);
				head.lineTo(34,7);
				head.lineTo(41,14);
				head.lineTo(39,23);
				head.lineTo(33,17);
				head.closeSubpath();
				painter.setBrush(QColor(QStringLiteral("#D78B52")));
				painter.drawPath(head);
			}else if(index==1){
				painter.drawArc(QRectF(10,10,28,28),45*16,275*16);
				QPainterPath arrow;
				arrow.moveTo(8,16);
				arrow.lineTo(8,7);
				arrow.lineTo(18,9);
				arrow.closeSubpath();
				painter.setBrush(QColor(QStringLiteral("#165D73")));
				painter.drawPath(arrow);
			}else{
				painter.setFont(QFont(QStringLiteral("Noto Sans"),15,QFont::Bold));
				painter.drawText(icon.rect(),Qt::AlignCenter,QStringLiteral("×2"));
			}
			return QIcon(icon);
		}

    }

    MainWindow::MainWindow(QSettings& settings,QWidget* parent):
        QMainWindow(parent),settings_(settings),store_(settings),controller_(store_,this){
        // 先创建控件再绑定状态回调，确保首次状态发布时目标控件已存在。
        setWindowTitle(QStringLiteral("方格智算 · 2048"));
        setMinimumSize(560,680);
        resize(1180,820);
        create_window_layout();
        bind_controller();
        setStyleSheet(QStringLiteral(
            "QMainWindow,QWidget#root{background:#F1EEE3;color:#243637;}"
            "QLabel{color:#243637;}"
            "QPushButton,QToolButton,QComboBox{background:#FFFCF3;color:#243637;border:1px solid #B9C9BE;"
            "border-radius:7px;padding:8px 12px;min-height:20px;}"
            "QPushButton:hover,QToolButton:hover,QComboBox:hover{border-color:#165D73;background:#F7F4E9;}"
            "QPushButton:focus,QToolButton:focus,QComboBox:focus{border:2px solid #165D73;}"
			"QPushButton#practiceButton,QPushButton#practiceMove{background:#165D73;color:#FFFDF6;border-color:#165D73;}"
			"QPushButton#practiceButton:hover,QPushButton#practiceMove:hover{background:#315954;}"
			"QPushButton#practiceButton:focus,QPushButton#practiceMove:focus{border-color:#FFFDF6;}"
            "QPushButton:pressed,QToolButton:pressed{background:#DCE7DB;}"
            "QPushButton:disabled,QToolButton:disabled{color:#87958B;background:#E5E5D9;border-color:#D4D9CE;}"
            "QComboBox::drop-down{border:0;width:22px;}"
            "QSlider::groove:horizontal{height:4px;background:#CAD9CC;border-radius:2px;}"
            "QSlider::handle:horizontal{width:16px;margin:-6px 0;background:#165D73;border:2px solid #FFFDF6;border-radius:8px;}"
            "QProgressBar{background:#D8E1D6;border:0;border-radius:4px;min-height:8px;max-height:8px;}"
            "QProgressBar::chunk{background:#165D73;border-radius:4px;}"
            "QScrollArea{border:0;background:transparent;}"
        ));
        setFocusPolicy(Qt::StrongFocus);
        statusBar()->setStyleSheet(QStringLiteral("QStatusBar{color:#536A62;background:#E9E6DA;border:0;padding:4px 12px;}"));
        statusBar()->showMessage(QStringLiteral("方向键移动 · 也可使用下方方向按钮"));
        if(!store_.last_error().isEmpty()){
            set_status(store_.last_error());
        }
		board_->setFocus(); // 首次打开即可直接用方向键开始。
    }

    tide::app::GameController& MainWindow::controller(){
        return controller_;
    }

    BoardWidget* MainWindow::board_widget()const{
        return board_;
    }

    void MainWindow::select_mode(bool spectator){
        mode_combo_->setCurrentIndex(spectator?1:0);
    }

    QWidget* MainWindow::create_header(){
        auto* header=new QWidget(this);
        auto* layout=new QVBoxLayout(header);
        layout->setContentsMargins(4,0,4,6);
        layout->setSpacing(7);

        auto* title_row=new QHBoxLayout;
        auto* title_block=new QVBoxLayout;
        title_block->setSpacing(1);
        auto* title=make_label(QStringLiteral("方格智算"),QStringLiteral("font-size:25px;font-weight:650;letter-spacing:0.4px;"),header);
        auto* subtitle=make_label(QStringLiteral("2048"),QStringLiteral("font-size:12px;color:#536A62;"),header);
        title_block->addWidget(title);
        title_block->addWidget(subtitle);
        title_row->addLayout(title_block);
        title_row->addStretch(1);

        auto* new_game=new QPushButton(QStringLiteral("新局"),header);
        new_game->setObjectName(QStringLiteral("newGameButton"));
        new_game->setMinimumWidth(92);
        new_game->setMinimumHeight(38);
        title_row->addWidget(new_game);
        layout->addLayout(title_row);

        auto* action_row=new QHBoxLayout;
        action_row->setSpacing(8);
        auto* mode_label=make_label(QStringLiteral("模式"),QStringLiteral("font-size:12px;color:#536A62;"),header);
        action_row->addWidget(mode_label);
        mode_combo_=new QComboBox(header);
        mode_combo_->setObjectName(QStringLiteral("modeComboBox"));
        mode_combo_->addItem(QStringLiteral("经典游戏"),0);
        mode_combo_->addItem(QStringLiteral("AI 观战"),1);
        mode_combo_->setAccessibleName(QStringLiteral("游戏模式"));
        mode_combo_->setMinimumWidth(130);
        action_row->addWidget(mode_combo_);
        action_row->addStretch(1);

		auto* help=new QPushButton(QStringLiteral("玩法"),header); // 随时重开独立练习。
		help->setObjectName(QStringLiteral("howToPlayButton"));
		action_row->addWidget(help);
		QObject::connect(help,&QPushButton::clicked,this,&MainWindow::show_tutorial);
		undo_button_=new QPushButton(QStringLiteral("撤销"),header);
		undo_button_->setObjectName(QStringLiteral("undoButton"));
		undo_button_->setAccessibleName(QStringLiteral("撤销上一步"));
		undo_button_->setToolTip(QStringLiteral("撤销最近一次经典模式移动"));
		action_row->addWidget(undo_button_);
		QObject::connect(undo_button_,&QPushButton::clicked,this,[this](){
			controller_.undo_manual();
			board_->setFocus();
		});
		layout->addLayout(action_row);
        QObject::connect(new_game,&QPushButton::clicked,this,[this](){
            const bool resume_auto=controller_.mode()==tide::app::ControllerMode::auto_running;
            if(resume_auto){
                controller_.pause_auto(); // 确认对话框期间不让观战棋局继续推进。
            }
            if(controller_.state().turn>0&&controller_.state().status==tide::core::GameStatus::playing){
                const QMessageBox::StandardButton answer=QMessageBox::question(this,
                    QStringLiteral("开始新局"),QStringLiteral("当前棋局还在进行，确定重新开始吗？"),
                    QMessageBox::Yes|QMessageBox::No,QMessageBox::No);
                if(answer!=QMessageBox::Yes){
                    if(resume_auto){
                        const auto strategy=static_cast<tide::ai::Strategy>(strategy_combo_->currentData().toInt());
                        controller_.start_auto(strategy); // 取消确认时恢复之前的自动模式。
                    }
                    return;
                }
            }
            controller_.start_new_game(QRandomGenerator::global()->generate());
            set_status(QStringLiteral("新棋局已开始"));
			board_->setFocus();
        });
        QObject::connect(mode_combo_,&QComboBox::currentIndexChanged,this,[this](int index){
            if(restoring_mode_){
                return;
            }
            if(index==0){
                controller_.leave_auto_mode();
                selected_preview_.reset();
                board_->clear_preview();
            }else{
                controller_.enter_auto_mode();
            }
            update_mode_controls(controller_.mode());
			board_->setFocus();
        });

        return header;
    }

    QWidget* MainWindow::create_score_panel(){
        auto* panel=new QWidget(this);
        auto* layout=new QHBoxLayout(panel);
        layout->setContentsMargins(2,0,2,4);
        layout->setSpacing(12);

        auto make_metric=[panel](const QString& title,QLabel*& value){
            auto* block=new QFrame(panel);
            block->setStyleSheet(QStringLiteral("QFrame{background:#E9E6DA;border:0;border-radius:7px;}"));
            auto* content=new QVBoxLayout(block);
            content->setContentsMargins(12,7,12,7);
            content->setSpacing(0);
            auto* name=make_label(title,QStringLiteral("font-size:11px;color:#536A62;"),block);
            value=make_label(QStringLiteral("0"),QStringLiteral("font-size:20px;font-weight:650;"),block);
            content->addWidget(name);
            content->addWidget(value);
            return block;
        };

        layout->addWidget(make_metric(QStringLiteral("本局得分"),score_value_));
		score_gain_=make_label({},QStringLiteral("color:#165D73;font-size:17px;font-weight:650;"),panel);
		score_gain_->setObjectName(QStringLiteral("scoreGain"));
		score_gain_->setMinimumWidth(60); // 提示出现和消失时，为分数保留同一块位置。
		auto gain_size=score_gain_->sizePolicy();
		gain_size.setRetainSizeWhenHidden(true);
		score_gain_->setSizePolicy(gain_size);
		score_gain_->hide();
		layout->addWidget(score_gain_,0,Qt::AlignVCenter);
        layout->addWidget(make_metric(QStringLiteral("最高纪录"),best_value_));
        layout->addWidget(make_metric(QStringLiteral("有效移动"),turn_value_));
		score_gain_timer_.setSingleShot(true);
		QObject::connect(&score_gain_timer_,&QTimer::timeout,score_gain_,&QWidget::hide);
        layout->addStretch(1);
        return panel;
    }

    QWidget* MainWindow::create_goal_panel(){
        auto* panel=new QWidget(this);
        auto* layout=new QVBoxLayout(panel);
        layout->setContentsMargins(2,0,2,0);
        layout->setSpacing(4);

        auto* labels=new QHBoxLayout;
        goal_status_=make_label(QStringLiteral("相同数字合并，目标是 2048"),
            QStringLiteral("font-size:11px;color:#536A62;"),panel);
        goal_value_=make_label(QStringLiteral("2 / 2048"),
            QStringLiteral("font-size:11px;color:#165D73;font-weight:650;"),panel);
        labels->addWidget(goal_status_);
        labels->addStretch(1);
        labels->addWidget(goal_value_);
        layout->addLayout(labels);

        goal_progress_=new QProgressBar(panel);
        goal_progress_->setRange(0,11); // 2^1 到 2^11 共 11 个合并层级。
        goal_progress_->setValue(1);
        goal_progress_->setTextVisible(false);
        goal_progress_->setAccessibleName(QStringLiteral("2048 合成进度"));
        layout->addWidget(goal_progress_);
        return panel;
    }

    QWidget* MainWindow::create_direction_pad(){
        // 方向按钮与键盘共用同一方向意图入口。
        auto* pad=new QWidget(this);
        auto* grid=new QGridLayout(pad);
        grid->setContentsMargins(0,0,0,0);
        grid->setHorizontalSpacing(6);
        grid->setVerticalSpacing(6);
        const std::array<std::pair<tide::core::Direction,QString>,4> controls={{
            {tide::core::Direction::up,QStringLiteral("↑")},
            {tide::core::Direction::left,QStringLiteral("←")},
            {tide::core::Direction::down,QStringLiteral("↓")},
            {tide::core::Direction::right,QStringLiteral("→")}
        }};
        const std::array<QPoint,4> positions={QPoint(1,0),QPoint(0,1),QPoint(1,1),QPoint(2,1)};
        for(std::size_t index=0;index<controls.size();index++){
            auto* button=new QToolButton(pad);
            button->setText(controls[index].second);
            button->setFixedSize(46,40);
            button->setAccessibleName(direction_name(controls[index].first));
            grid->addWidget(button,positions[index].y(),positions[index].x());
            QObject::connect(button,&QToolButton::clicked,this,[this,direction=controls[index].first](){
				request_direction(direction);
				board_->setFocus(); // 鼠标点击后仍可直接用方向键。
            });
        }
        return pad;
    }

    QWidget* MainWindow::create_controls_panel(){
        // 自动游玩设置集中在此，策略值通过 itemData 保存为枚举整数。
        auto* panel=new QWidget(this);
        auto* layout=new QVBoxLayout(panel);
        layout->setContentsMargins(0,0,0,0);
        layout->setSpacing(9);

        auto* heading=make_label(QStringLiteral("AI 自动观战"),QStringLiteral("font-size:15px;font-weight:650;"),panel);
        layout->addWidget(heading);
        auto* explanation=make_label(QStringLiteral("AI 选择方向，游戏规则与经典模式相同"),
            QStringLiteral("font-size:11px;color:#536A62;"),panel);
        explanation->setWordWrap(true);
        layout->addWidget(explanation);

        auto* strategy_row=new QHBoxLayout;
        strategy_row->setSpacing(8);
        strategy_row->addWidget(make_label(QStringLiteral("策略"),QStringLiteral("font-size:12px;color:#536A62;"),panel));
        strategy_combo_=new QComboBox(panel);
        strategy_combo_->addItem(QStringLiteral("Expectimax · 多步搜索"),static_cast<int>(tide::ai::Strategy::expectimax));
        strategy_combo_->addItem(QStringLiteral("贪心 · 看一步"),static_cast<int>(tide::ai::Strategy::greedy));
        strategy_combo_->addItem(QStringLiteral("随机 · 对照基线"),static_cast<int>(tide::ai::Strategy::random));
        strategy_combo_->setAccessibleName(QStringLiteral("自动游玩策略"));
        strategy_row->addWidget(strategy_combo_,1);
        layout->addLayout(strategy_row);

        auto* button_row=new QHBoxLayout;
        button_row->setSpacing(7);
        auto_button_=new QPushButton(QStringLiteral("开始自动"),panel);
        step_button_=new QPushButton(QStringLiteral("单步"),panel);
        auto_button_->setObjectName(QStringLiteral("autoButton"));
        auto_button_->setMinimumHeight(38);
        step_button_->setMinimumHeight(38);
        button_row->addWidget(auto_button_,1);
        button_row->addWidget(step_button_);
        layout->addLayout(button_row);

        auto* speed_row=new QHBoxLayout;
        speed_row->addWidget(make_label(QStringLiteral("速度"),QStringLiteral("font-size:12px;color:#536A62;"),panel));
        speed_slider_=new QSlider(Qt::Horizontal,panel);
		speed_slider_->setObjectName(QStringLiteral("autoSpeedSlider"));
		speed_slider_->setMinimumWidth(220); // 左侧观战区内保持足够长的可操作滑槽。
		speed_slider_->setLayoutDirection(Qt::LeftToRight); // 左端固定为慢，右端固定为快。
		speed_slider_->setRange(0,slow_delay_ms-fast_delay_ms);
		const int saved_delay=settings_.value(auto_delay_key,default_delay_ms).toInt();
		const int restored_delay=std::clamp(saved_delay,fast_delay_ms,slow_delay_ms);
		speed_slider_->setValue(slow_delay_ms-restored_delay);
		controller_.set_speed(restored_delay);
		speed_slider_->setAccessibleName(QStringLiteral("自动游玩速度，左慢右快"));
		speed_row->addWidget(make_label(QStringLiteral("慢"),{},panel));
        speed_row->addWidget(speed_slider_,1);
		speed_row->addWidget(make_label(QStringLiteral("快"),{},panel));
        layout->addLayout(speed_row);

        auto* options_row=new QHBoxLayout;
        auto* reduced_motion=new QCheckBox(QStringLiteral("减少动效"),panel);
		reduced_motion->setToolTip(QStringLiteral("关闭方块移动过渡和达成 2048 时的棋盘抖动。取消勾选可播放完整动效。"));
		reduced_motion->setAccessibleDescription(reduced_motion->toolTip());
		reduced_motion->setChecked(settings_.value(reduced_motion_key,false).toBool());
		board_->set_reduced_motion(reduced_motion->isChecked());
        options_row->addWidget(reduced_motion);
        options_row->addStretch(1);
        analyze_button_=new QPushButton(QStringLiteral("分析当前棋盘"),panel);
        options_row->addWidget(analyze_button_);
        layout->addLayout(options_row);
		QObject::connect(reduced_motion,&QCheckBox::toggled,this,[this](bool reduced){
			settings_.setValue(reduced_motion_key,reduced);
			board_->set_reduced_motion(reduced);
		});
		QObject::connect(speed_slider_,&QSlider::valueChanged,this,[this](int speed){
			const int delay=slow_delay_ms-speed;
			controller_.set_speed(delay); // 滑块向右值增大，实际等待缩短。
			settings_.setValue(auto_delay_key,delay);
		});
        QObject::connect(auto_button_,&QPushButton::clicked,this,[this](){
            if(controller_.mode()==tide::app::ControllerMode::auto_running){
                controller_.pause_auto();
            }else{
                const auto strategy=static_cast<tide::ai::Strategy>(strategy_combo_->currentData().toInt());
                controller_.start_auto(strategy);
            }
        });
        QObject::connect(step_button_,&QPushButton::clicked,&controller_,&tide::app::GameController::step_auto);
        QObject::connect(analyze_button_,&QPushButton::clicked,&controller_,&tide::app::GameController::analyze_strategies);

        return panel;
    }

    QWidget* MainWindow::create_analysis_panel(){
        // 面板显示同一棋盘下的四方向估值与三种策略推荐。
        auto* panel=new QWidget(this);
        panel->setObjectName(QStringLiteral("analysisPanel"));
        auto* layout=new QVBoxLayout(panel);
        layout->setContentsMargins(18,16,18,18);
        layout->setSpacing(12);

        auto* header_row=new QHBoxLayout;
        auto* heading=make_label(QStringLiteral("四方向分析"),QStringLiteral("font-size:17px;font-weight:650;"),panel);
        header_row->addWidget(heading);
        header_row->addStretch(1);
        status_label_=make_label(QStringLiteral("等待分析"),QStringLiteral("font-size:11px;color:#536A62;"),panel);
        header_row->addWidget(status_label_);
        layout->addLayout(header_row);

        search_depth_=make_label(QStringLiteral("Expectimax · 等待分析"),
            QStringLiteral("font-size:12px;color:#536A62;"),panel);
        layout->addWidget(search_depth_);
        auto* analysis_hint=make_label(QStringLiteral("估值用于比较方向；预览不会落下随机方块"),
            QStringLiteral("font-size:11px;color:#536A62;"),panel);
        analysis_hint->setWordWrap(true);
        layout->addWidget(analysis_hint);
        auto* directions=new QGridLayout;
        for(std::size_t index=0;index<direction_buttons_.size();index++){
            const auto direction=static_cast<tide::core::Direction>(index); // 与 SearchResult 的方向下标一致。
            auto* button=new QToolButton(panel);
            button->setObjectName(QStringLiteral("expectimaxDirection%1").arg(index));
            button->setText(direction_name(direction));
            button->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
            direction_buttons_[index]=button;
            directions->addWidget(button,static_cast<int>(index/2),static_cast<int>(index%2));
            QObject::connect(button,&QToolButton::clicked,this,[this,direction](){show_preview(direction);});
        }
        layout->addLayout(directions);
        layout->addWidget(divider(panel));

        const std::array<QString,3> names={QStringLiteral("随机"),QStringLiteral("贪心"),QStringLiteral("Expectimax")};
        for(std::size_t index=0;index<strategy_buttons_.size();index++){
            auto* row=new QWidget(panel);
            auto* row_layout=new QHBoxLayout(row);
            row_layout->setContentsMargins(0,2,0,2);
            row_layout->setSpacing(10);
            auto* name=make_label(names[index],QStringLiteral("font-size:12px;font-weight:600;min-width:78px;"),row);
            auto* choose=new QToolButton(row);
            choose->setText(QStringLiteral("查看推荐"));
            choose->setToolButtonStyle(Qt::ToolButtonTextOnly);
            strategy_buttons_[index]=choose;
            strategy_details_[index]=make_label(QStringLiteral("—"),QStringLiteral("font-size:12px;color:#536A62;"),row);
            row_layout->addWidget(name);
            row_layout->addWidget(strategy_details_[index],1);
            row_layout->addWidget(choose);
            layout->addWidget(row);
            QObject::connect(choose,&QToolButton::clicked,this,[this,index](){
                if(strategy_directions_[index]){
                    show_preview(*strategy_directions_[index]);
                }
            });
        }

        layout->addWidget(divider(panel));
        preview_label_=make_label(QStringLiteral("选择推荐方向可查看合并路径"),
            QStringLiteral("font-size:11px;color:#536A62;"),panel);
        preview_label_->setWordWrap(true);
        layout->addWidget(preview_label_);

        auto* preview_buttons=new QHBoxLayout;
        clear_preview_button_=new QPushButton(QStringLiteral("清除预览"),panel);
        play_preview_button_=new QPushButton(QStringLiteral("走这一步"),panel);
        play_preview_button_->setObjectName(QStringLiteral("playPreviewButton"));
        preview_buttons->addWidget(clear_preview_button_);
        preview_buttons->addStretch(1);
        preview_buttons->addWidget(play_preview_button_);
        layout->addLayout(preview_buttons);
        QObject::connect(clear_preview_button_,&QPushButton::clicked,this,[this](){
            selected_preview_.reset();
            board_->clear_preview();
            preview_label_->setText(QStringLiteral("选择推荐方向可查看合并路径"));
            update_mode_controls(controller_.mode());
        });
        QObject::connect(play_preview_button_,&QPushButton::clicked,this,[this](){
            if(selected_preview_&&controller_.submit_preview(*selected_preview_)){
                selected_preview_.reset();
                board_->clear_preview();
                preview_label_->setText(QStringLiteral("这一步已提交"));
            }
        });
        layout->addStretch(1);
        panel->setStyleSheet(QStringLiteral("QWidget#analysisPanel{background:#E9E6DA;border-left:1px solid #D3D6CA;}"));
        return panel;
    }

	QWidget* MainWindow::create_powerup_panel(){
		auto* panel=new QWidget;
		panel->setObjectName(QStringLiteral("powerupPanel"));
		auto* layout=new QVBoxLayout(panel);
		layout->setContentsMargins(20,18,16,18);
		layout->setSpacing(12);
		auto* heading=make_label(QStringLiteral("本局道具"),QStringLiteral("font-size:18px;font-weight:650;"),panel);
		layout->addWidget(heading);
		auto* hint=make_label(QStringLiteral("每种道具每局可用一次"),QStringLiteral("font-size:11px;color:#536A62;"),panel);
		layout->addWidget(hint);
		const std::array<QString,3> labels={QStringLiteral("消除锤"),QStringLiteral("时光回溯"),QStringLiteral("数字加倍")};
		const std::array<QString,3> details={QStringLiteral("点击后选择要清除的方块"),QStringLiteral("撤销最近一次移动"),QStringLiteral("点击后选择要翻倍的方块")};
		for(std::size_t index=0;index<powerup_buttons_.size();index++){
			auto* button=new QToolButton(panel);
			button->setObjectName(QStringLiteral("powerup%1Button").arg(index));
			button->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
			button->setIcon(powerup_icon(static_cast<int>(index)));
			button->setIconSize(QSize(34,34));
			button->setText(QStringLiteral("%1\n剩余 1 次").arg(labels[index]));
			button->setToolTip(details[index]);
			button->setAccessibleName(labels[index]+QStringLiteral("，每局一次"));
			button->setMinimumHeight(82);
			button->setCheckable(index!=1);
			button->setStyleSheet(QStringLiteral("QToolButton{font-size:13px;font-weight:600;text-align:center;background:#FFFCF3;border:1px solid #B9C9BE;border-radius:10px;padding:10px;}QToolButton:checked{border:2px solid #165D73;background:#E5EEE5;}"));
			powerup_buttons_[index]=button;
			layout->addWidget(button);
			QObject::connect(button,&QToolButton::clicked,this,[this,index](){
				if(index==1){
					selected_powerup_=-1;
					if(controller_.use_rewind()){
						set_status(QStringLiteral("已回退一步"));
					}else{
						set_status(QStringLiteral("当前无法使用时光回溯"));
					}
					update_powerup_controls();
					board_->setFocus();
					return;
				}
				select_powerup(static_cast<int>(index));
			});
		}
		layout->addStretch(1);
		panel->setStyleSheet(QStringLiteral("QWidget#powerupPanel{background:#E9E6DA;border-left:1px solid #D3D6CA;}"));
		return panel;
	}

    void MainWindow::create_window_layout(){
        // QSplitter 在宽屏左右布局，在窄屏由 resizeEvent 改为上下布局。
        auto* root=new QWidget(this);
        root->setObjectName(QStringLiteral("root"));
        auto* root_layout=new QVBoxLayout(root);
        root_layout->setContentsMargins(24,18,24,14);
        root_layout->setSpacing(14);
        root_layout->addWidget(create_header());
        root_layout->addWidget(create_score_panel());
        root_layout->addWidget(create_goal_panel());

		onboarding_=new QWidget(root); // 首次提示行紧靠棋盘，玩家可以跳过。
		onboarding_->setObjectName(QStringLiteral("onboarding"));
		auto* onboarding_row=new QHBoxLayout(onboarding_);
		onboarding_row->setContentsMargins(4,0,4,0);
		auto* prompt=make_label(QStringLiteral("第一次玩？试试把两个 2 合成 4。"),QStringLiteral("color:#536A62;"),onboarding_);
		prompt->setWordWrap(true);
		onboarding_row->addWidget(prompt,1);
		auto* practice=new QPushButton(QStringLiteral("练习一步"),onboarding_);
		practice->setObjectName(QStringLiteral("practiceButton"));
		onboarding_row->addWidget(practice);
		QObject::connect(practice,&QPushButton::clicked,this,&MainWindow::show_tutorial);
		auto* skip=new QPushButton(QStringLiteral("直接开始"),onboarding_);
		skip->setObjectName(QStringLiteral("skipPracticeButton"));
		onboarding_row->addWidget(skip);
		QObject::connect(skip,&QPushButton::clicked,this,&MainWindow::dismiss_onboarding);
		root_layout->addWidget(onboarding_);

        splitter_=new QSplitter(Qt::Horizontal,root);
        splitter_->setChildrenCollapsible(false);
        splitter_->setHandleWidth(1);
        auto* play_area=new QWidget(splitter_);
        auto* play_layout=new QVBoxLayout(play_area);
        play_layout->setContentsMargins(0,0,14,0);
        play_layout->setSpacing(12);
        board_=new BoardWidget(play_area);
        board_->setObjectName(QStringLiteral("boardWidget"));
        play_layout->addWidget(board_,1);

        auto* bottom_row=new QHBoxLayout;
        bottom_row->addWidget(create_direction_pad());
		auto_controls_=create_controls_panel();
		bottom_row->addWidget(auto_controls_,1);
		bottom_row->setAlignment(Qt::AlignHCenter); // 经典模式的方向键在棋盘下居中。
        play_layout->addLayout(bottom_row);

        powerup_panel_=create_powerup_panel();
		right_panel_stack_=new QStackedWidget(splitter_);
		right_panel_stack_->addWidget(powerup_panel_);
		analysis_panel_=create_analysis_panel();
		right_panel_stack_->addWidget(analysis_panel_);
        splitter_->addWidget(play_area);
        splitter_->addWidget(right_panel_stack_);
        splitter_->setStretchFactor(0,7);
        splitter_->setStretchFactor(1,4);
        root_layout->addWidget(splitter_,1);
        setCentralWidget(root);

        board_->direction_requested=[this](tide::core::Direction direction){
			request_direction(direction);
        };
		board_->cell_clicked=[this](std::uint8_t index){handle_powerup_cell(index);};
		board_->turn_animation_finished=[this](){
			controller_.on_turn_animation_finished();
			update_mode_controls(controller_.mode());
			const auto direction=pending_direction_; // 先取出再清空，避免无效移动被重复执行。
			pending_direction_.reset();
			if(direction&&controller_.mode()==tide::app::ControllerMode::classic&&
				controller_.state().status==tide::core::GameStatus::playing){
				request_direction(*direction);
			}
		};
    }

	void MainWindow::dismiss_onboarding(){
		settings_.setValue(onboarding_key,true);
		onboarding_->hide();
		board_->setFocus();
	}

	void MainWindow::request_direction(tide::core::Direction direction){
		if(board_->is_animating()){
			if(controller_.mode()==tide::app::ControllerMode::classic&&
				controller_.state().status==tide::core::GameStatus::playing){
				pending_direction_=direction; // 后按的方向替换前一个，避免积攒多步。
			}
			return;
		}
		if(controller_.mode()==tide::app::ControllerMode::auto_paused){
			show_preview(direction);
		}else{
			controller_.submit_manual(direction);
		}
	}

	void MainWindow::show_tutorial(){
		pending_direction_.reset(); // 打开独立练习时丢掉主棋盘的待执行输入。
		if(controller_.mode()==tide::app::ControllerMode::auto_running){
			controller_.pause_auto(); // 打开练习时暂停观战，返回后可手动继续。
		}
		QDialog tutorial(this); // 模态窗口独占练习期间的方向输入。
		tutorial.setObjectName(QStringLiteral("practiceDialog"));
		tutorial.setWindowTitle(QStringLiteral("2048 玩法"));
		auto* layout=new QVBoxLayout(&tutorial);
		layout->setContentsMargins(20,16,20,16);
		auto* instructions=make_label(QStringLiteral("按 ←，把第一行的两个 2 合成 4。"),
			QStringLiteral("font-size:16px;font-weight:650;"),&tutorial);
		instructions->setObjectName(QStringLiteral("practiceInstructions"));
		instructions->setWordWrap(true);
		layout->addWidget(instructions);
		auto* practice_board=new BoardWidget(&tutorial);
		practice_board->setObjectName(QStringLiteral("practiceBoard"));
		practice_board->setFixedSize(400,400);
		layout->addWidget(practice_board,0,Qt::AlignHCenter);
		auto* buttons=new QHBoxLayout;
		auto* move_left=new QPushButton(QStringLiteral("← 向左"),&tutorial);
		move_left->setObjectName(QStringLiteral("practiceMove"));
		move_left->setAutoDefault(false);
		buttons->addWidget(move_left);
		buttons->addStretch(1);
		auto* finish=new QPushButton(QStringLiteral("跳过练习"),&tutorial);
		finish->setAutoDefault(false);
		buttons->addWidget(finish);
		layout->addLayout(buttons);

		tide::core::GameState practice_state{};
		practice_state.board={1,0,1,1}; // 规则层用指数 1 表示方块 2。
		practice_state.rng_state=12345; // 固定落块种子，让演示的新增方块避开第一行。
		practice_board->set_state(practice_state);
		practice_board->direction_requested=[&](tide::core::Direction direction){
			if(practice_board->state().turn!=0){
				return; // 教程只演示一次移动。
			}
			if(direction!=tide::core::Direction::left){
				instructions->setText(QStringLiteral("这一步先按 ←，观察第一行的合并。"));
				return;
			}
			const auto turn=tide::core::apply_turn(practice_board->state(),direction); // 复用正式规则计算合并、得分和落块。
			practice_board->play_turn(turn.state,turn);
			instructions->setText(QStringLiteral("得分 +4，右边的 2 保留，棋盘上再出现一个新方块。继续合并，直到得到 2048。"));
			move_left->setEnabled(false);
			finish->setText(QStringLiteral("返回游戏"));
			finish->setFocus();
		};
		QObject::connect(move_left,&QPushButton::clicked,&tutorial,[practice_board](){
			practice_board->direction_requested(tide::core::Direction::left);
		});
		QObject::connect(finish,&QPushButton::clicked,&tutorial,&QDialog::accept);
		practice_board->setFocus();
		if(tutorial.exec()==QDialog::Accepted||practice_board->state().turn>0){
			dismiss_onboarding();
		}else{
			board_->setFocus();
		}
	}

    void MainWindow::bind_controller(){
        // 控制器是状态唯一来源，窗口回调只同步显示内容。
        tide::app::ControllerCallbacks callbacks{};
		callbacks.turn_animation_active=[this](){return board_->is_animating();};
        callbacks.state_changed=[this](const tide::core::GameState& state){
			pending_direction_.reset();
			score_gain_timer_.stop();
			score_gain_->hide();
            board_->set_state(state);
            update_state_labels(state);
            selected_preview_.reset();
            clear_analysis();
        };
        callbacks.turn_committed=[this](const tide::core::GameState& state,const tide::core::TurnResult& result){
            board_->play_turn(state,result);
            update_state_labels(state);
			if(controller_.mode()==tide::app::ControllerMode::classic&&onboarding_->isVisible()){
				dismiss_onboarding(); // 玩家第一次实际操作后收起引导。
			}
			if(result.score_gained>0){
				score_gain_->setText(QStringLiteral("+%1").arg(score_string(result.score_gained)));
				score_gain_->show(); // 减少动效模式仍显示本回合加分。
				score_gain_timer_.start(850);
			}
			if(state.status==tide::core::GameStatus::game_over){
				pending_direction_.reset();
			}
            selected_preview_.reset();
            clear_analysis();
        };
        callbacks.mode_changed=[this](tide::app::ControllerMode mode){update_mode_controls(mode);};
        callbacks.analysis_ready=[this](const tide::app::SearchResponse& response){show_analysis(response);};
        callbacks.message=[this](const QString& message){set_status(message);};
        controller_.set_callbacks(std::move(callbacks));
    }

    void MainWindow::update_state_labels(const tide::core::GameState& state){
        score_value_->setText(score_string(state.score));
        best_value_->setText(score_string(controller_.best_score()));
        turn_value_->setText(score_string(state.turn));
        const std::uint8_t largest_exponent=*std::max_element(state.board.begin(),state.board.end());
        const std::uint64_t largest_tile=std::uint64_t{1}<<std::min<std::uint8_t>(largest_exponent,63);
        goal_value_->setText(QStringLiteral("%1 / 2048").arg(score_string(largest_tile)));
        goal_progress_->setValue(std::min<int>(largest_exponent,11));
        goal_status_->setText(state.reached_2048?
            QStringLiteral("2048 已达成 · 继续挑战更高方块"):
            QStringLiteral("相同数字合并，目标是 2048"));
        if(state.status==tide::core::GameStatus::game_over){
            set_status(QStringLiteral("本局结束 · 可以撤销一步或开始新局"));
        }
        for(QToolButton* button:strategy_buttons_){
            button->setEnabled(!controller_.is_search_active()&&controller_.mode()==tide::app::ControllerMode::auto_paused);
        }
		undo_button_->setEnabled(controller_.can_undo());
			update_powerup_controls();
    }

    void MainWindow::update_mode_controls(tide::app::ControllerMode mode){
        restoring_mode_=true;
        mode_combo_->setCurrentIndex(mode==tide::app::ControllerMode::classic?0:1);
        restoring_mode_=false;
        const bool running=mode==tide::app::ControllerMode::auto_running;
        const bool spectator=mode!=tide::app::ControllerMode::classic;
		if(spectator){
			pending_direction_.reset();
		}
		auto_controls_->setVisible(spectator);
		right_panel_stack_->setCurrentIndex(spectator?1:0);
		onboarding_->setVisible(!spectator&&!settings_.value(onboarding_key,false).toBool());
		undo_button_->setVisible(!spectator);
		undo_button_->setEnabled(controller_.can_undo());
        auto_button_->setText(running?QStringLiteral("暂停自动"):QStringLiteral("开始自动"));
        step_button_->setEnabled(spectator&&!running&&!controller_.is_search_active());
        analyze_button_->setEnabled(spectator&&!running&&!controller_.is_search_active());
        strategy_combo_->setEnabled(!running&&!controller_.is_search_active());
        play_preview_button_->setEnabled(spectator&&!running&&selected_preview_.has_value()&&!controller_.is_search_active());
        clear_preview_button_->setEnabled(selected_preview_.has_value());
        for(std::size_t index=0;index<strategy_buttons_.size();index++){
            strategy_buttons_[index]->setEnabled(spectator&&!running&&!controller_.is_search_active()&&
                strategy_directions_[index].has_value());
        }
        for(std::size_t index=0;index<direction_buttons_.size();index++){
            direction_buttons_[index]->setEnabled(spectator&&!running&&!controller_.is_search_active()&&direction_legal_[index]);
        }
        if(!spectator||running){
            clear_analysis();
        }
		update_powerup_controls();
    }

	void MainWindow::select_powerup(int powerup){
		if(controller_.mode()!=tide::app::ControllerMode::classic){
			return;
		}
		const bool available=powerup==0?controller_.can_use_hammer():controller_.can_use_double();
		if(!available){
			set_status(QStringLiteral("该道具本局已使用或当前不可用"));
			update_powerup_controls();
			return;
		}
		selected_powerup_=selected_powerup_==powerup?-1:powerup;
		if(selected_powerup_==0){
			set_status(QStringLiteral("已选择消除锤，请点击要消除的方块"));
		}else if(selected_powerup_==2){
			set_status(QStringLiteral("已选择数字加倍，请点击要翻倍的方块"));
		}else{
			set_status(QStringLiteral("已取消道具选择"));
		}
		update_powerup_controls();
		board_->setFocus();
	}

	void MainWindow::handle_powerup_cell(std::uint8_t index){
		if(selected_powerup_<0){
			return;
		}
		const int powerup=selected_powerup_;
		const bool succeeded=powerup==0?controller_.use_hammer(index):controller_.use_double(index);
		if(succeeded){
			selected_powerup_=-1;
			set_status(powerup==0?QStringLiteral("方块已消除"):QStringLiteral("方块已翻倍"));
		}else{
			set_status(QStringLiteral("该方块无法使用此道具，请重新选择"));
		}
		update_powerup_controls();
	}

	void MainWindow::update_powerup_controls(){
		if(!powerup_buttons_[0]){
			return;
		}
		const std::array<bool,3> used={controller_.hammer_used(),controller_.rewind_used(),controller_.double_used()};
		const std::array<QString,3> names={QStringLiteral("消除锤"),QStringLiteral("时光回溯"),QStringLiteral("数字加倍")};
		for(std::size_t index=0;index<powerup_buttons_.size();index++){
			const bool available=index==0?controller_.can_use_hammer():index==1?controller_.can_use_rewind():controller_.can_use_double();
			powerup_buttons_[index]->setText(QStringLiteral("%1\n%2")
				.arg(names[index],used[index]?QStringLiteral("已使用"):QStringLiteral("剩余 1 次")));
			powerup_buttons_[index]->setEnabled(controller_.mode()==tide::app::ControllerMode::classic&&available);
			powerup_buttons_[index]->setChecked(static_cast<int>(index)==selected_powerup_);
		}
		if(controller_.mode()!=tide::app::ControllerMode::classic){
			selected_powerup_=-1;
		}
	}

    void MainWindow::show_preview(tide::core::Direction direction){
        if(controller_.mode()!=tide::app::ControllerMode::auto_paused||controller_.is_search_active()||board_->is_animating()){
            return;
        }
        // 预览读取落块前的模拟结果，只有确认按钮才提交回合。
        const tide::core::MoveResult result=controller_.preview(direction);
        if(result.status!=tide::core::MoveStatus::moved){
            set_status(QStringLiteral("这个方向不会改变棋盘"));
            return;
        }
        selected_preview_=direction;
        board_->set_preview(result);
        preview_label_->setText(QStringLiteral("%1 · 落块前预测 · 确认后才会提交")
            .arg(direction_name(direction)));
        play_preview_button_->setEnabled(controller_.mode()==tide::app::ControllerMode::auto_paused);
        clear_preview_button_->setEnabled(true);
    }

    void MainWindow::show_analysis(const tide::app::SearchResponse& response){
        // 约定随机、贪心、Expectimax 的结果索引顺序与 AiWorker 一致。
        if(!response.succeeded){
            set_status(QString::fromStdString(response.error));
            return;
        }
        const std::array<QString,3> labels={QStringLiteral("随机对照"),QStringLiteral("贪心一步"),QStringLiteral("Expectimax 搜索")};
        const auto& search=response.results[static_cast<std::size_t>(tide::ai::Strategy::expectimax)];
        search_depth_->setText(search.completed_depth>0?
            QStringLiteral("Expectimax · 完整深度 %1").arg(search.completed_depth):
            search.direction?QStringLiteral("Expectimax · 贪心回退"):QStringLiteral("Expectimax · 无合法方向"));
        // 只读搜索统一提交的四个方向，避免把未完成层的分数混到同一面板。
        for(std::size_t index=0;index<direction_buttons_.size();index++){
            const auto& candidate=search.directions[index];
            const auto direction=static_cast<tide::core::Direction>(index);
            direction_legal_[index]=candidate.legal;
            const QString estimate=candidate.legal?QString::number(candidate.estimate,'f',3):QStringLiteral("不可移动");
            direction_buttons_[index]->setText(QStringLiteral("%1 · %2").arg(direction_name(direction),estimate));
        }
        for(std::size_t index=0;index<response.results.size();index++){
            const auto& result=response.results[index];
            strategy_directions_[index]=best_direction(result);
            QString estimate=QStringLiteral("未计算");
            if(result.direction){
                const auto& analysis=result.directions[static_cast<std::uint8_t>(*result.direction)];
                estimate=QString::number(analysis.estimate,'f',3);
            }
            QString risk=QStringLiteral("一步终局 —");
            if(result.direction){
                const auto& value=result.directions[static_cast<std::uint8_t>(*result.direction)].terminal_risk;
                if(value){
                    risk=QStringLiteral("一步终局 %1%").arg(qRound(*value*100.0));
                }
            }
            strategy_details_[index]->setToolTip(QStringLiteral("表示按推荐方向移动并随机生成一个方块后，游戏立即结束的概率。该数值只用于解释，不参与选方向。"));
            strategy_details_[index]->setText(QStringLiteral("%1 · 估值 %2 · %3")
                .arg(direction_name(result.direction),estimate,risk));
            strategy_buttons_[index]->setAccessibleName(QStringLiteral("%1 推荐%2，估值%3，%4")
                .arg(labels[index],direction_name(result.direction),estimate,risk));
            strategy_buttons_[index]->setEnabled(controller_.mode()==tide::app::ControllerMode::auto_paused&&
                result.direction.has_value());
        }
        update_mode_controls(controller_.mode());
    }

    void MainWindow::clear_analysis(){
        search_depth_->setText(QStringLiteral("Expectimax · 等待分析"));
        direction_legal_.fill(false);
        for(std::size_t index=0;index<direction_buttons_.size();index++){
            direction_buttons_[index]->setText(direction_name(static_cast<tide::core::Direction>(index)));
            direction_buttons_[index]->setEnabled(false);
        }
        for(std::size_t index=0;index<strategy_buttons_.size();index++){
            strategy_directions_[index].reset();
            strategy_details_[index]->setText(QStringLiteral("—"));
            strategy_buttons_[index]->setEnabled(false);
        }
        if(selected_preview_){
            selected_preview_.reset();
            board_->clear_preview();
        }
        if(preview_label_){
            preview_label_->setText(QStringLiteral("选择推荐方向可查看合并路径"));
        }
        if(play_preview_button_){
            play_preview_button_->setEnabled(false);
        }
        clear_preview_button_->setEnabled(false);
    }

    void MainWindow::set_status(const QString& message){
        statusBar()->showMessage(message,5000);
        if(status_label_){
            status_label_->setText(message);
        }
    }

    void MainWindow::resizeEvent(QResizeEvent* event){
        QMainWindow::resizeEvent(event);
        if(splitter_){
            // 920 逻辑像素是宽屏双栏与窄屏纵向布局的断点。
            const Qt::Orientation orientation=width()<920?Qt::Vertical:Qt::Horizontal;
            if(splitter_->orientation()!=orientation){
                splitter_->setOrientation(orientation);
                if(orientation==Qt::Vertical){
                    splitter_->setSizes({560,330});
                }else{
                    splitter_->setSizes({720,390});
                }
            }
        }
    }

}
