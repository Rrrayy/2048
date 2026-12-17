#include"../src/app/game_controller.hpp"
#include"../src/ui/main_window.hpp"
#include"../src/core/game_rules.hpp"

#include<QApplication>
#include<QComboBox>
#include<QCoreApplication>
#include<QDialog>
#include<QKeyEvent>
#include<QLabel>
#include<QMessageBox>
#include<QPushButton>
#include<QSettings>
#include<QStatusBar>
#include<QSlider>
#include<QTemporaryDir>
#include<QTest>
#include<QToolButton>
#include<QTimer>

#include<iostream>
#include<memory>
#include<string>
#include<vector>

namespace{

    // 每项集成测试使用独立设置目录，避免污染用户真实最高分。
    bool expect(bool condition,const std::string& name,const std::string& detail){
        if(condition){
            std::cout<<"[PASS] "<<name<<'\n';
            return true;
        }
        std::cerr<<"[FAIL] "<<name<<": "<<detail<<'\n';
        return false;
    }

    bool test_keyboard_move_and_scoring(){
        // 从当前合法方向选择按键，核对按键事件经过界面到达唯一控制器。
        QTemporaryDir directory(QCoreApplication::applicationDirPath()+QStringLiteral("/test-data-XXXXXX"));
        if(!directory.isValid()){
            return expect(false,"临时设置目录","无法创建 QSettings 测试目录");
        }
        QSettings settings(directory.filePath(QStringLiteral("game.ini")),QSettings::IniFormat);
        tide::ui::MainWindow window(settings);
        window.show();
        QApplication::processEvents();

        auto& controller=window.controller();
        const auto legal=tide::core::legal_moves(controller.state().board);
        if(legal.count==0){
            return expect(false,"键盘移动","新局没有合法方向");
        }

        Qt::Key key=Qt::Key_Up;
        switch(legal.directions[0]){
        case tide::core::Direction::up:key=Qt::Key_Up;break;
        case tide::core::Direction::left:key=Qt::Key_Left;break;
        case tide::core::Direction::down:key=Qt::Key_Down;break;
        case tide::core::Direction::right:key=Qt::Key_Right;break;
        }
        const std::uint64_t previous_turn=controller.state().turn; //用于确认恰好推进一回合
        window.board_widget()->setFocus();
        QTest::keyClick(window.board_widget(),key);
        QApplication::processEvents();

        return expect(controller.state().turn==previous_turn+1,
            "方向键提交回合","棋盘获得焦点后方向键应提交一个有效回合")&&
            expect(window.board_widget()->state().board==controller.state().board,
            "棋盘刷新","界面棋盘应跟随控制器提交后的状态");
    }

    bool test_manual_controller_move(){
        QTemporaryDir directory(QCoreApplication::applicationDirPath()+QStringLiteral("/test-data-XXXXXX"));
        QSettings settings(directory.filePath(QStringLiteral("game.ini")),QSettings::IniFormat);
        tide::storage::GameStore store(settings);
        tide::app::GameController controller(store);
        const auto legal=tide::core::legal_moves(controller.state().board);
        if(legal.count==0){
            return expect(false,"控制器手动移动","新局没有合法方向");
        }

        const std::uint64_t previous_turn=controller.state().turn;
        const bool committed=controller.submit_manual(legal.directions[0]);
        return expect(committed&&controller.state().turn==previous_turn+1,
            "控制器手动提交","合法方向只经控制器提交并推进回合");
    }

    bool test_powerup_limits_and_state_invariants(){
		QTemporaryDir directory(QCoreApplication::applicationDirPath()+QStringLiteral("/test-data-XXXXXX"));
		if(!directory.isValid()){
			return expect(false,"道具测试","无法创建隔离设置目录");
		}
		QSettings settings(directory.filePath(QStringLiteral("powerups.ini")),QSettings::IniFormat);
		tide::storage::GameStore store(settings);
		tide::app::GameController controller(store);
		controller.start_new_game(20261216);
		const auto initial=controller.state();
		std::uint8_t occupied=0;
		std::uint8_t empty=0;
		bool found_occupied=false;
		bool found_empty=false;
		for(std::uint8_t index=0;index<initial.board.size();index++){
			if(initial.board[index]!=0&&!found_occupied){
				occupied=index;
				found_occupied=true;
			}
			if(initial.board[index]==0&&!found_empty){
				empty=index;
				found_empty=true;
			}
		}
		if(!expect(found_occupied&&found_empty,"道具测试准备","新局应同时有方块与空格")){
			return false;
		}

		const auto hammer_before=controller.state();
		const bool hammer_invalid=!controller.use_hammer(16)&&!controller.use_hammer(empty)&&
			controller.can_use_hammer();
		const bool hammer_used=controller.use_hammer(occupied);
		const auto hammer_after=controller.state();
		const bool hammer_invariants=hammer_after.turn==hammer_before.turn&&
			hammer_after.score==hammer_before.score&&hammer_after.rng_state==hammer_before.rng_state&&
			hammer_after.board[occupied]==0;
		const bool hammer_once=!controller.can_use_hammer()&&!controller.use_hammer(occupied);
		controller.start_new_game(20261216);
		const bool hammer_reset=controller.can_use_hammer();

		const auto double_before=controller.state();
		const bool double_invalid=!controller.use_double(16)&&!controller.use_double(empty)&&
			controller.can_use_double();
		const bool double_used=controller.use_double(occupied);
		const auto double_after=controller.state();
		const bool double_invariants=double_after.board[occupied]==double_before.board[occupied]+1&&
			double_after.turn==double_before.turn&&double_after.score==double_before.score&&
			double_after.rng_state==double_before.rng_state;
		const bool double_once=!controller.can_use_double()&&!controller.use_double(occupied);

		if(!expect(hammer_invalid&&hammer_used&&hammer_invariants&&hammer_once&&hammer_reset,
			"消除锤边界与额度","拒绝越界和空格，成功后只改棋盘且每局一次")){
			return false;
		}
		return expect(double_invalid&&double_used&&double_invariants&&double_once,
			"加倍道具边界与额度","拒绝越界和空格，成功后指数加一且不推进回合、分数或随机状态");
	}

	bool test_rewind_restores_state_and_consumes_charge(){
		QTemporaryDir directory(QCoreApplication::applicationDirPath()+QStringLiteral("/test-data-XXXXXX"));
		if(!directory.isValid()){
			return expect(false,"时光回溯测试","无法创建隔离设置目录");
		}
		QSettings settings(directory.filePath(QStringLiteral("rewind.ini")),QSettings::IniFormat);
		tide::storage::GameStore store(settings);
		tide::app::GameController controller(store);
		controller.start_new_game(9173);
		const auto before=controller.state();
		const auto legal=tide::core::legal_moves(before.board);
		if(legal.count==0||!controller.submit_manual(legal.directions[0])){
			return expect(false,"时光回溯测试准备","固定种子新局应能执行一个方向");
		}
		const auto after_move=controller.state();
		const bool available=controller.can_use_rewind();
		const bool restored=controller.use_rewind();
		const auto after_rewind=controller.state();
		const bool same_state=after_rewind.board==before.board&&after_rewind.score==before.score&&
			after_rewind.turn==before.turn&&after_rewind.rng_state==before.rng_state&&
			after_rewind.reached_2048==before.reached_2048&&after_rewind.status==before.status;
		return expect(available&&restored&&same_state&&after_move.turn==before.turn+1&&
			!controller.can_use_rewind()&&!controller.use_rewind(),
			"回溯恢复与单局额度","恢复棋盘、分数、回合、随机状态和局面标记，回溯额度仍已消耗");
	}

	bool test_powerups_rejected_outside_classic_mode(){
		QTemporaryDir directory(QCoreApplication::applicationDirPath()+QStringLiteral("/test-data-XXXXXX"));
		QSettings settings(directory.filePath(QStringLiteral("spectator.ini")),QSettings::IniFormat);
		tide::storage::GameStore store(settings);
		tide::app::GameController controller(store);
		controller.start_new_game(3517);
		const auto before=controller.state();
		const auto legal=tide::core::legal_moves(before.board);
		std::uint8_t occupied=0;
		while(occupied<before.board.size()&&before.board[occupied]==0){
			occupied++;
		}
		controller.enter_auto_mode();
		const bool unavailable=!controller.can_use_hammer()&&!controller.can_use_rewind()&&
			!controller.can_use_double();
		const bool rejected=!controller.use_hammer(occupied)&&!controller.use_rewind()&&
			!controller.use_double(occupied);
		const auto after=controller.state();
		return expect(legal.count>0&&unavailable&&rejected&&after.board==before.board&&
			after.turn==before.turn&&after.score==before.score&&after.rng_state==before.rng_state,
			"观战模式禁用道具","非经典模式拒绝三种道具且不改动棋局");
	}

	bool test_powerups_rejected_after_game_over(){
		QTemporaryDir directory(QCoreApplication::applicationDirPath()+QStringLiteral("/test-data-XXXXXX"));
		if(!directory.isValid()){
			return expect(false,"终局道具边界","无法创建隔离设置目录");
		}
		QSettings settings(directory.filePath(QStringLiteral("game-over.ini")),QSettings::IniFormat);
		tide::storage::GameStore store(settings);
		tide::app::GameController controller(store);
		std::vector<tide::core::Direction> moves;
		tide::core::GameState simulated=tide::core::start_game(48291);
		std::uint32_t random_state=97531;
		while(simulated.status==tide::core::GameStatus::playing&&moves.size()<20000){
			const auto legal=tide::core::legal_moves(simulated.board);
			if(legal.count==0){
				break;
			}
			random_state^=random_state<<13;
			random_state^=random_state>>17;
			random_state^=random_state<<5;
			const auto direction=legal.directions[random_state%legal.count];
			const auto result=tide::core::apply_turn(simulated,direction);
			if(result.status!=tide::core::TurnStatus::moved){
				break;
			}
			moves.push_back(direction);
			simulated=result.state;
		}
		if(simulated.status!=tide::core::GameStatus::game_over){
			return expect(false,"终局道具边界准备","固定随机策略应到达可复现的终局");
		}
		controller.start_new_game(48291);
		for(const auto direction:moves){
			if(!controller.submit_manual(direction)){
				return expect(false,"终局道具边界准备","控制器回放未能复现固定终局");
			}
		}
		const auto before=controller.state();
		const bool unavailable=!controller.can_use_hammer()&&!controller.can_use_rewind()&&
			!controller.can_use_double();
		const bool rejected=!controller.use_hammer(0)&&!controller.use_rewind()&&
			!controller.use_double(0);
		const auto after=controller.state();
		return expect(unavailable&&rejected&&after.board==before.board&&after.score==before.score&&
			after.turn==before.turn&&after.rng_state==before.rng_state&&
			after.status==tide::core::GameStatus::game_over,
			"终局禁用道具","游戏结束后拒绝道具并保持终局棋盘和状态");
	}

	bool test_new_game_preserves_selected_mode(){
		QTemporaryDir directory(QCoreApplication::applicationDirPath()+QStringLiteral("/test-data-XXXXXX"));
		if(!directory.isValid()){
			return expect(false,"新局保留模式","无法创建隔离设置目录");
		}
		QSettings settings(directory.filePath(QStringLiteral("mode.ini")),QSettings::IniFormat);
		tide::ui::MainWindow window(settings);
		auto* mode=window.findChild<QComboBox*>(QStringLiteral("modeComboBox"));
		if(!expect(mode,"新局保留模式准备","模式选择框必须可访问")){
			return false;
		}
		window.select_mode(true);
		window.controller().start_new_game(20261217);
		const bool spectator_kept=mode->currentIndex()==1&&
			window.controller().mode()==tide::app::ControllerMode::auto_paused;
		window.select_mode(false);
		window.controller().start_new_game(20261218);
		return expect(spectator_kept&&mode->currentIndex()==0&&
			window.controller().mode()==tide::app::ControllerMode::classic&&
			window.controller().state().turn==0,
			"新局保留当前玩法","经典和观战模式分别新开后仍保持所选模式");
	}

    bool test_best_score_persistence(){
        // 销毁并重建存储对象，模拟程序关闭后重新启动读取最高分。
        QTemporaryDir directory(QCoreApplication::applicationDirPath()+QStringLiteral("/test-data-XXXXXX"));
        const QString settings_path=directory.filePath(QStringLiteral("scores.ini"));
        {
            QSettings settings(settings_path,QSettings::IniFormat);
            tide::storage::GameStore store(settings);
            if(!store.save_best_score(4096)){
                return expect(false,"最高分写入","QSettings 拒绝保存测试分数");
            }
        }
        QSettings reopened(settings_path,QSettings::IniFormat);
        tide::storage::GameStore reopened_store(reopened);
        return expect(reopened_store.load_best_score()==4096,
            "最高分重启保留","重新创建存储对象后最高分应仍为4096");
    }

    bool test_invalid_best_score_is_reported(){
        QTemporaryDir directory(QCoreApplication::applicationDirPath()+QStringLiteral("/test-data-XXXXXX"));
        if(!directory.isValid()){
            return expect(false,"损坏最高分设置","无法创建临时设置目录");
        }

        QSettings settings(directory.filePath(QStringLiteral("broken.ini")),QSettings::IniFormat);
        settings.setValue(QStringLiteral("best_score/classic"),QStringLiteral("invalid score"));
        settings.sync();
        tide::ui::MainWindow window(settings);

        return expect(window.controller().best_score()==0&&
            window.statusBar()->currentMessage().contains(QStringLiteral("最高分设置无效")),
            "损坏最高分设置提示","无效最高分应安全回落为0，并在启动界面显示原因");
    }

    bool test_goal_shake_and_reduced_motion(){
		tide::ui::BoardWidget board;
		board.resize(320,320);
		board.show();
		QApplication::processEvents();

		tide::core::GameState before{};
		board.set_state(before);
		tide::core::TurnResult reached{};
		reached.status=tide::core::TurnStatus::moved;
		reached.state=before;
		reached.state.board[0]=11;
		reached.state.reached_2048=true;
		board.play_turn(reached.state,reached);
		const bool celebration_started=board.is_animating();
		QTest::qWait(240);
		const bool celebration_outlasts_move=board.is_animating();
		board.set_reduced_motion(true);
		const bool reduced_motion_stops= !board.is_animating();

		tide::ui::BoardWidget natural_finish;
		natural_finish.resize(320,320);
		natural_finish.set_state(before);
		natural_finish.play_turn(reached.state,reached);
		QTest::qWait(560);
		return expect(celebration_started&&celebration_outlasts_move&&reduced_motion_stops&&
			!natural_finish.is_animating(),"2048 达成动效","达成目标时抖动棋盘，尊重减少动效并正常结束");
	}

	bool test_terminal_new_game_skips_confirmation(){
		QTemporaryDir directory(QCoreApplication::applicationDirPath()+QStringLiteral("/test-data-XXXXXX"));
		if(!directory.isValid()){
			return expect(false,"终局重开","无法创建临时设置目录");
		}
		QSettings settings(directory.filePath(QStringLiteral("terminal.ini")),QSettings::IniFormat);
		tide::ui::MainWindow window(settings);
		window.board_widget()->set_reduced_motion(true);

		std::vector<tide::core::Direction> moves;
		tide::core::GameState simulated=tide::core::start_game(20261215);
		std::uint32_t policy_state=13579;
		while(simulated.status==tide::core::GameStatus::playing&&moves.size()<20000){
			const tide::core::LegalMoveList legal=tide::core::legal_moves(simulated.board);
			if(legal.count==0){
				break;
			}
			policy_state^=policy_state<<13;
			policy_state^=policy_state>>17;
			policy_state^=policy_state<<5;
			const tide::core::Direction direction=legal.directions[policy_state%legal.count];
			const tide::core::TurnResult turn=tide::core::apply_turn(simulated,direction);
			if(turn.status!=tide::core::TurnStatus::moved){
				break;
			}
			moves.push_back(direction);
			simulated=turn.state;
		}
		if(!expect(simulated.status==tide::core::GameStatus::game_over,"终局重开准备","固定策略应生成可复现的终局棋局")){
			return false;
		}

		window.controller().start_new_game(20261215);
		for(const tide::core::Direction direction:moves){
			if(!window.controller().submit_manual(direction)){
				return expect(false,"终局重开准备","控制器回放未能复现固定终局");
			}
		}
		bool confirmation_seen=false;
		QTimer::singleShot(0,&window,[&](){
			if(auto* dialog=qobject_cast<QMessageBox*>(QApplication::activeModalWidget())){
				confirmation_seen=true;
				dialog->reject();
			}
		});
		window.findChild<QPushButton*>(QStringLiteral("newGameButton"))->click();
		QApplication::processEvents();
		return expect(!confirmation_seen&&window.controller().state().turn==0&&
			window.controller().state().status==tide::core::GameStatus::playing,
			"终局可直接新开","棋局结束后点击新局不应再提示仍在进行");
	}

    bool test_cancelled_search_cannot_commit(){
        // 立即暂停刚发出的请求，等待工作线程退出并核对局面未推进。
        QTemporaryDir directory(QCoreApplication::applicationDirPath()+QStringLiteral("/test-data-XXXXXX"));
        QSettings settings(directory.filePath(QStringLiteral("game.ini")),QSettings::IniFormat);
        tide::storage::GameStore store(settings);
        tide::app::GameController controller(store);
        controller.enter_auto_mode();
        const std::uint64_t previous_turn=controller.state().turn;
        controller.step_auto();
        controller.pause_auto();

        QElapsedTimer timeout;
        timeout.start();
        while(controller.is_search_active()&&timeout.elapsed()<5000){
            QTest::qWait(10);
        }

        return expect(!controller.is_search_active()&&controller.state().turn==previous_turn,
            "取消搜索不提交","单步请求取消后旧搜索结果不得推进棋局");
    }

    bool test_auto_single_step(){
        // 单步测试等待后台 Future 完成，确认只提交一回合。
        QTemporaryDir directory(QCoreApplication::applicationDirPath()+QStringLiteral("/test-data-XXXXXX"));
        QSettings settings(directory.filePath(QStringLiteral("game.ini")),QSettings::IniFormat);
        tide::storage::GameStore store(settings);
        tide::app::GameController controller(store);
        controller.enter_auto_mode();
        const std::uint64_t previous_turn=controller.state().turn;
        controller.step_auto();

        QElapsedTimer timeout;
        timeout.start();
        while((controller.state().turn==previous_turn||controller.is_search_active())&&
            timeout.elapsed()<10000){
            QTest::qWait(10);
        }

        return expect(controller.state().turn==previous_turn+1,
            "自动单步只走一回合","后台搜索完成后单步应提交一次并保持暂停");
    }

	bool test_analysis_preview_and_commit(){
		QTemporaryDir directory(QCoreApplication::applicationDirPath()+QStringLiteral("/test-data-XXXXXX"));
		if(!directory.isValid()){
			return expect(false,"分析预览测试","无法创建隔离设置目录");
		}
		QSettings settings(directory.filePath(QStringLiteral("game.ini")),QSettings::IniFormat);
		tide::ui::MainWindow window(settings);
		auto& controller=window.controller();
		controller.start_new_game(12345);
		window.select_mode(true);
		const auto before=controller.state(); // 保留真实棋盘和随机状态，确认预览没有推进。
		const auto legal=tide::core::legal_moves(before.board);
		controller.analyze_strategies();
		QElapsedTimer deadline;
		deadline.start();
		while(controller.is_search_active()&&deadline.elapsed()<5000){
			QTest::qWait(10); // 让主线程处理后台结果的完成通知。
		}
		bool directions_match=!controller.is_search_active();
		QToolButton* preview=nullptr;
		for(unsigned index=0;index<4;index++){
			auto* button=window.findChild<QToolButton*>(QStringLiteral("expectimaxDirection%1").arg(index));
			const auto direction=static_cast<tide::core::Direction>(index);
			const auto move=tide::core::simulate_move(before.board,direction);
			const bool can_move=move.status==tide::core::MoveStatus::moved;
			directions_match=directions_match&&button&&button->isEnabled()==can_move&&
				button->text().contains(QStringLiteral(" · "));
			if(can_move&&button){
				preview=button;
			}
		}
		auto* commit=window.findChild<QPushButton*>(QStringLiteral("playPreviewButton"));
		if(!expect(directions_match&&legal.count>0&&preview&&commit,"四向估值","分析面板须显示四个方向，只有合法方向可预览")){
			return false;
		}
		preview->click();
		const bool unchanged=controller.state().board==before.board&&controller.state().turn==before.turn&&
			controller.state().rng_state==before.rng_state;
		if(!expect(unchanged&&commit->isEnabled(),"模拟预览","预览后棋盘、步数和随机状态必须保持原值")){
			return false;
		}
		commit->click();
		const bool moved=controller.state().turn==before.turn+1&&!preview->isEnabled()&&!commit->isEnabled();
		controller.analyze_strategies();
		controller.start_new_game(54321); // 在通知交付前换局，旧快照必须失效。
		deadline.restart();
		while(controller.is_search_active()&&deadline.elapsed()<5000){
			QTest::qWait(10);
		}
		return expect(moved&&controller.state().turn==0&&!controller.is_search_active()&&
			!preview->isEnabled(),"提交与重开","确认只走一步，重开后旧搜索不得恢复候选");
	}

}

int main(int argc,char* argv[]){
    QApplication::setOrganizationName(QStringLiteral("TideLabTests"));
    QApplication::setApplicationName(QStringLiteral("2048 Integration Tests"));
    QApplication application(argc,argv);

    const std::array tests={
        test_keyboard_move_and_scoring,
        test_manual_controller_move,
        test_best_score_persistence,
        test_invalid_best_score_is_reported,
        test_goal_shake_and_reduced_motion,
        test_terminal_new_game_skips_confirmation,
        test_cancelled_search_cannot_commit,
        test_auto_single_step,
        test_analysis_preview_and_commit,
		test_powerup_limits_and_state_invariants,
		test_rewind_restores_state_and_consumes_charge,
		test_powerups_rejected_outside_classic_mode,
		test_powerups_rejected_after_game_over,
		test_new_game_preserves_selected_mode,
		+[](){
			using namespace tide::core;
			QTemporaryDir directory(QCoreApplication::applicationDirPath()+QStringLiteral("/test-data-XXXXXX"));
			if(!directory.isValid()){
				return expect(false,"连续方向输入","无法创建测试设置目录");
			}
			QSettings settings(directory.filePath(QStringLiteral("input.ini")),QSettings::IniFormat);
			tide::ui::MainWindow window(settings);
			window.show();
			auto& controller=window.controller();
			auto* board=window.board_widget();
			auto* gain=window.findChild<QLabel*>(QStringLiteral("scoreGain"));
			// 开局选一个可左移合并的种子，第二步的上下方向均产生不同棋盘。
			std::uint32_t seed=1;
			TurnResult first{};
			TurnResult second{};
			for(;seed<1000;seed++){
				first=apply_turn(start_game(seed),Direction::left);
				second=apply_turn(first.state,Direction::up);
				const auto other=apply_turn(first.state,Direction::down);
				if(first.score_gained>0&&second.status==TurnStatus::moved&&
					second.score_gained==0&&other.status==TurnStatus::moved&&other.state.board!=second.state.board){
					break;
				}
			}
			if(!expect(seed<1000&&gain,"连按测试准备","需有可核对的合并和两种后续方向")){
				return false;
			}
			controller.start_new_game(seed);
			QTest::keyClick(board,Qt::Key_Left);
			QTest::keyClick(board,Qt::Key_Down);
			QTest::keyClick(board,Qt::Key_Up);
			const bool buffered=board->is_animating()&&controller.state().turn==1&&
				gain->isVisible()&&gain->text()==QStringLiteral("+%1").arg(first.score_gained);
			const bool finished=QTest::qWaitFor([&](){return controller.state().turn==2&&!board->is_animating();},1000);
			if(!expect(buffered&&finished&&controller.state().board==second.state.board,
				"连续方向输入","动画结束后只走最后输入的方向，同时显示加分")){
				return false;
			}
			controller.start_new_game(seed);
			QTest::keyClick(board,Qt::Key_Left);
			QTest::keyClick(board,Qt::Key_Up);
			controller.start_new_game(seed);
			QTest::qWait(220); // 等过原动画时长，确认重开清除了待执行输入。
			if(!expect(controller.state().turn==0&&gain->isHidden(),"重开清理","旧输入与加分提示不应进入新局")){
				return false;
			}
			board->set_reduced_motion(true);
			QTest::keyClick(board,Qt::Key_Left);
			return expect(controller.state().turn==1&&!board->is_animating()&&gain->isVisible(),
				"减少动效","跳过棋盘动画时仍显示增分");
		},
		+[](){
			QTemporaryDir directory(QCoreApplication::applicationDirPath()+QStringLiteral("/test-data-XXXXXX"));
			if(!directory.isValid()){
				return expect(false,"新手教程","无法创建测试设置目录");
			}
			QSettings settings(directory.filePath(QStringLiteral("practice.ini")),QSettings::IniFormat);
			tide::ui::MainWindow window(settings);
			window.show();
			const auto before=window.controller().state(); // 比较练习前后真实棋局。
			auto* prompt=window.findChild<QWidget*>(QStringLiteral("onboarding"));
			auto* practice=window.findChild<QPushButton*>(QStringLiteral("practiceButton"));
			auto* help=window.findChild<QPushButton*>(QStringLiteral("howToPlayButton"));
			auto* speed=window.findChild<QSlider*>(QStringLiteral("autoSpeedSlider"));
			auto* analysis=window.findChild<QWidget*>(QStringLiteral("analysisPanel"));
			if(!expect(prompt&&practice&&help&&speed&&analysis&&prompt->isVisible()&&
				!speed->isVisible()&&!analysis->isVisible()&&speed->minimumWidth()>=220,
				"首次启动引导","显示练习入口，并为观战速度保留更长滑槽")){
				return false;
			}
			bool tutorial_moved=false; // 在模态窗口的事件循环里操作练习棋盘。
			QTimer::singleShot(0,&window,[&](){
				auto* dialog=qobject_cast<QDialog*>(QApplication::activeModalWidget());
				auto* board=dialog?dynamic_cast<tide::ui::BoardWidget*>(
					dialog->findChild<QWidget*>(QStringLiteral("practiceBoard"))):nullptr;
				if(board){
					QTest::keyClick(board,Qt::Key_Right);
					const bool waited=board->state().turn==0;
					QTest::keyClick(board,Qt::Key_Left);
					const auto& state=board->state();
					tutorial_moved=waited&&state.turn==1&&state.score==4&&state.board[0]==2&&
						state.board[1]==1&&state.board[2]==0&&state.board[3]==0;
				}
				if(dialog){
					dialog->accept();
				}
			});
			practice->click();
			const auto& after=window.controller().state();
			tide::ui::MainWindow reopened(settings);
			if(!expect(tutorial_moved&&!prompt->isVisible()&&
				reopened.findChild<QWidget*>(QStringLiteral("onboarding"))->isHidden()&&
				after.board==before.board&&after.rng_state==before.rng_state&&after.turn==before.turn,
				"新手教程","左移得 4 分，保留主局，并记住首次提示")){
				return false;
			}
			window.select_mode(true);
			auto& controller=window.controller();
			speed->setValue(speed->minimum());
			controller.start_auto(tide::ai::Strategy::random);
			QTest::qWait(150); // 左端等待应超过这个观察窗口。
			const bool slow=controller.state().turn==before.turn;
			speed->setValue(speed->maximum());
			const bool fast=QTest::qWaitFor([&](){
				return controller.state().turn==before.turn+1;
			},500);
			const bool animating=window.board_widget()->is_animating();
			QTest::qWait(75); // 超过最快等待 60 ms，仍处于 180 ms 回合动画内。
			const bool waited=controller.state().turn==before.turn+1;
			const bool resumed=QTest::qWaitFor([&](){
				return controller.state().turn>=before.turn+2;
			},800); // 验证动画结束后自动走棋确实恢复。
			controller.pause_auto();
			return expect(speed->isVisible()&&analysis->isVisible()&&slow&&fast&&animating&&waited&&resumed,
				"速度与动画","左慢右快，最快档也要等动画结束");
		}
    };
    bool all_passed=true;
    for(const auto test:tests){
        all_passed=test()&&all_passed;
    }
    return all_passed?0:1;
}
