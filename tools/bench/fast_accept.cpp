#include "src/core/game_rules.hpp" // 正式游戏规则
#include "src/core/random_spawn.hpp" // 原随机数引擎
#include <bits/stdc++.h> // MinGW 工具链
using namespace std; // 标准库
using namespace tide::core; // 复用真实对局
using Bits=uint64_t; // 16个指数压入64位
struct Entry{unsigned short left,right;float value;}; // 双向压缩结果与行估值
Entry table[65536]; // 所有4格组合
int reverse_row(int row){return (row>>12)|((row>>4)&240)|((row<<4)&3840)|((row&15)<<12);} // 镜像
void init(){ // 预计算压缩与估值
	for(int row=0;row<65536;row++){ // 枚举所有行
		int cells[4]{},count=0,last=0,chain=0,merge=0,prev=0; // 非空格与连续相同块
		double rising=0,falling=0,sum=0; // 单调性与指数幂
		for(int pos=0;pos<4;pos++){ // 逐格读取指数
			int rank=(row>>(pos*4))&15; // 真实数值的二进制指数
			if(rank){ // 跳过空格判断合并
				cells[count++]=rank; // 压紧
				if(last==rank){merge+=chain?1:2;chain++;}else chain=0; // 累计相同序列
				last=rank; // 保存前一非空块
			} // 结束非空处理
			double delta=pow(rank,4)-pow(prev,4); // 邻格四次幂差
			if(pos){rising+=max(0.,delta);falling+=max(0.,-delta);} // 两种方向的违背量
			prev=rank;sum+=pow(rank,3.5); // 累加大块代价
		} // 结束扫描
		int result=0,offset=0; // 目标压紧位置
		for(int pos=0;pos<count;pos++){ // 每块只合并一次
			int rank=cells[pos]; // 拿取方块
			if(pos+1<count&&rank==cells[pos+1]){rank=min(15,rank+1);pos++;} // 仅模拟至32768
			result|=rank<<offset;offset+=4; // 写入行
		} // 合并结束
		table[row].left=result;table[reverse_row(row)].right=reverse_row(result); // 双向查表
		table[row].value=200000+700*(4-count)-47*min(rising,falling)+700*merge-11*sum; // 行列共同计分的快速启发式
	} // 建表完成
} // 初始化完成
inline Bits transpose(Bits board){ // 交换行列
	Bits part=(board&0xf0f00f0ff0f00f0fULL)|((board&0x0000f0f00000f0f0ULL)<<12)|((board&0x0f0f00000f0f0000ULL)>>12); // 相邻组重排
	return (part&0xff00ff0000ff00ffULL)|((part&0x00000000ff00ff00ULL)<<24)|((part&0x00ff00ff00000000ULL)>>24); // 跨组重排
} // 转置完成
inline Bits slide(Bits board,int dir){ // 上左下右
	if(!(dir&1))board=transpose(board); // 纵向变横向
	Bits result=0; // 合成目标棋盘
	for(int shift=0;shift<64;shift+=16){auto &line=table[(board>>shift)&65535];result|=Bits(dir<2?line.left:line.right)<<shift;} // 四行查表
	return dir&1?result:transpose(result); // 还原坐标
} // 模拟完成
inline bool legal_board(Bits board){for(int dir=0;dir<4;dir++)if(slide(board,dir)!=board)return true;return false;} // 检查是否仍能走
inline float estimate(Bits board){ // 聚合行列估值
	Bits vertical=transpose(board);float value=0; // 列转换成行
	for(int shift=0;shift<64;shift+=16)value+=table[(board>>shift)&65535].value+table[(vertical>>shift)&65535].value; // 八次查表
	int ranks[16]{};int maximum=0;for(int pos=0;pos<16;pos++){ranks[pos]=(board>>(pos*4))&15;maximum=max(maximum,ranks[pos]);}if(maximum&&(ranks[0]==maximum||ranks[3]==maximum||ranks[12]==maximum||ranks[15]==maximum))value+=9; // 最大块守角奖励
	return value; // 叶节点价值
} // 估值完成
inline Bits pack(const Board& board){Bits bits=0;for(int pos=0;pos<16;pos++)bits|=Bits(min<int>(15,board[pos]))<<(pos*4);return bits;} // 搜索副本
thread_local float cutoff; // 各线程独立的路径概率阈值
float chance(Bits board,int depth,float probability){ // 机会节点
	if(!legal_board(board))return -1000000; // 终局必须是最差结果
	if(!depth||probability<cutoff)return estimate(board); // 低概率分支保留启发式价值
	Bits free_cells=~(board|(board>>1)|(board>>2)|(board>>3))&0x1111111111111111ULL; // 每个空格的最低位
	int count=__builtin_popcountll(free_cells); // 均匀落点数
	if(!count)return estimate(board); // 防御无空格
	float sum=0; // 所有落点的加权值
	for(;free_cells;free_cells&=free_cells-1){ // 按位枚举空格
		Bits bit=free_cells&-free_cells; // 最靠前空位
		for(int kind=0;kind<2;kind++){ // 分别生成2和4
			float weight=kind?0.1f:0.9f,best=-1e8f; // 初始为死局惩罚
			Bits child=board|(bit<<kind); // 模拟随机生成
			for(int dir=0;dir<4;dir++){Bits next=slide(child,dir);if(next!=child)best=max(best,chance(next,depth-1,probability*weight/count));} // 玩家取最优
			sum+=weight*best; // 机会节点加权
		} // 数值枚举结束
	} // 落点枚举结束
	return sum/count; // 求期望
} // 递归结束
int main(int argc,char** argv){ // 运行独立验收程序
	init(); // 单线程初始化共享查表
	mt19937 randomizer(42); // 确定性验证
	for(int sample=0;sample<10000;sample++){Board board{};for(auto &cell:board)cell=randomizer()%15;for(int dir=0;dir<4;dir++){auto move=simulate_move(board,Direction(dir));if(slide(pack(board),dir)!=pack(move.board)){cerr<<"movement mismatch "<<sample;return 2;}}} // 核对四向移动
	cerr<<"40000 moves passed\n"; // 验证通过
	int start=stoi(argv[1]),games=stoi(argv[2]);float threshold=stof(argv[3]); // 批次配置
	ofstream output(argv[4]);output<<"seed,score,max_tile,turns,exit_reason\n"; // 逐局保存
	atomic<int> cursor{0};mutex writer;vector<thread> pool; // 分发互斥种子
	for(int worker=0;worker<12;worker++)pool.emplace_back([&](){ // 并行独立对局
		for(;;){int index=cursor++;if(index>=games)break; // 取下一局
			auto state=start_game(start+index);int turns=0,peak=0; // 原版起始状态
			while(state.status==GameStatus::playing){ // 终局前持续决策
				peak=*max_element(state.board.begin(),state.board.end()); // 当前最大指数
				Bits board=pack(state.board);int choice=-1;float best=-1e30f; // 搜索初值
				int depth=peak<10?3:peak<11?4:peak<12?5:6; // 动态上限
				cutoff=threshold*(peak<11?1.5f:peak<13?1.f:0.55f); // 后期加深
				for(int dir=0;dir<4;dir++){ // 根节点用真实规则
					auto move=simulate_move(state.board,Direction(dir));if(move.status!=MoveStatus::moved)continue; // 跳过无效方向
					float value=peak>=15?estimate(pack(move.board)):chance(pack(move.board),depth-1,1.f); // 达标后以快速估值走到终局
					if(value>best){choice=dir;best=value;} // 同分保持固定顺序
				} // 决策完成
				if(choice<0)break;auto turn=apply_turn(state,Direction(choice));if(turn.status!=TurnStatus::moved)break; // 原引擎计分落块
				state=turn.state;turns++; // 推进局面
			} // 游戏结束
			peak=*max_element(state.board.begin(),state.board.end()); // 终盘最高块
			lock_guard<mutex> lock(writer);output<<start+index<<','<<state.score<<','<<(1ULL<<peak)<<','<<turns<<','<<(state.status==GameStatus::game_over?"game_over":"error")<<endl; // 原子追加
		} // 线程结束
	}); // 创建线程完成
	for(auto &worker:pool)worker.join(); // 等待全部终局
} // 退出
