// ============================================================================
// ghost_plan_test.cpp
//
// 目的: 「落下ピースがスタックに接地 → SeparateFallingPiece が分離に失敗 →
//       盤面に幽霊4セルが残ったまま AI に渡る」状況で、PlanKeySequence が
//       破綻する(=実機で『no exact path; skip move』→ ピースが中央に
//       積み上がる)ことを定量的に示す。
//
// 比較:
//   CLEAN : 落下ピースが正しく分離された盤面 → plan 成功率
//   GHOST : 落下ピースが分離されず盤面に残った盤面 → plan 成功率
// ============================================================================
#include "TetrisAI.h"
#include <iostream>
#include <random>
#include <deque>
#include <unordered_map>
#include <vector>
#include <algorithm>
#include <climits>
#include <utility>

enum class LK { Left, Right, SD, HD, RL, RR };
struct PS { int x,y,rot,k; };
struct Prev { std::uint64_t parent=0; int act=-1; };
static std::uint64_t Enc(const PS&s){
    std::uint64_t x=(std::uint64_t)(s.x+8)&0x3f,y=(std::uint64_t)(s.y+8)&0x3f,
    r=(std::uint64_t)s.rot&0x3,k=(std::uint64_t)s.k&0x7; return x|(y<<6)|(r<<12)|(k<<14);
}
static bool Rot(const Board&b,MinoType t,const PS&in,bool cw,PS&o){
    o=in;o.rot=(in.rot+(cw?1:3))&3;
    if(!b.Collision(t,o.rot,in.x,in.y)){o.x=in.x;o.y=in.y;o.k=1;return true;}
    if(t==MinoType::O)return false;
    int idx=(int)t;const KickData&tb=cw?SRS_KICK_A[idx][in.rot]:SRS_KICK_B[idx][in.rot];
    for(int i=0;i<4;++i){int nx=in.x+tb.offsets[i].x,ny=in.y+tb.offsets[i].y;
        if(!b.Collision(t,o.rot,nx,ny)){o.x=nx;o.y=ny;o.k=i+2;return true;}}
    return false;
}
static bool MAfter(const Board&b,MinoType p,const PS&s,const Placement&m){
    if(s.x!=m.x||s.rot!=(m.rot&3))return false;
    return s.y-b.CalcDropDistance(p,s.rot,s.x,s.y)==m.y;
}
static bool MExact(const PS&s,const Placement&m){return s.x==m.x&&s.y==m.y&&s.rot==(m.rot&3);}
static bool Find(const Board&b,MinoType p,const PS&st,const Placement&m,bool sd){
    std::deque<PS> q;std::unordered_map<std::uint64_t,Prev> pr;
    pr[Enc(st)]={Enc(st),-1};q.push_back(st);
    while(!q.empty()){PS c=q.front();q.pop_front();
        if(sd?MExact(c,m):MAfter(b,p,c,m))return true;
        int ac=sd?5:4;
        for(int a=0;a<ac;++a){PS n=c;bool ok=false;
            if(a==0){n.x=c.x-1;n.k=0;ok=!b.Collision(p,n.rot,n.x,n.y);}
            else if(a==1){n.x=c.x+1;n.k=0;ok=!b.Collision(p,n.rot,n.x,n.y);}
            else if(a==2)ok=Rot(b,p,c,false,n);
            else if(a==3)ok=Rot(b,p,c,true,n);
            else if(a==4){n.y=c.y-1;n.k=0;ok=!b.Collision(p,n.rot,n.x,n.y);}
            if(!ok)continue;std::uint64_t k=Enc(n);
            if(pr.count(k))continue;pr[k]={Enc(c),a};q.push_back(n);}}
    return false;
}
// 旧 Plan (起点衝突で即あきらめ — 実機の元バグ)
static bool PlanOld(const GameState&s,const Placement&m){
    if(m.type==MinoType::None)return false;
    Board b=s.board;MinoType p=m.type;
    PS st = m.usedHold?PS{TetrisConst::SPAWN_X,TetrisConst::SPAWN_Y,0,0}
                      :PS{s.current.x,s.current.y,s.current.rot&3,0};
    if(b.Collision(p,st.rot,st.x,st.y)){
        if(!b.Collision(p,st.rot,st.x,st.y+1))++st.y; else return false;
    }
    return Find(b,p,st,m,false)||Find(b,p,st,m,true);
}

// 新 Plan (起点衝突時に数段上げ + スポーンへフォールバック — 修正版)
static bool PlanNew(const GameState&s,const Placement&m){
    if(m.type==MinoType::None)return false;
    Board b=s.board;MinoType p=m.type;
    auto resolve=[&](PS& z)->bool{
        if(!b.Collision(p,z.rot,z.x,z.y))return true;
        for(int up=1;up<=3;++up) if(!b.Collision(p,z.rot,z.x,z.y+up)){z.y+=up;return true;}
        return false;
    };
    PS st = m.usedHold?PS{TetrisConst::SPAWN_X,TetrisConst::SPAWN_Y,0,0}
                      :PS{s.current.x,s.current.y,s.current.rot&3,0};
    if(!resolve(st)){ PS sp{TetrisConst::SPAWN_X,TetrisConst::SPAWN_Y,0,0};
        if(!resolve(sp))return false; st=sp; }
    bool f=Find(b,p,st,m,false)||Find(b,p,st,m,true);
    if(!f && !m.usedHold && !(st.x==TetrisConst::SPAWN_X&&st.y==TetrisConst::SPAWN_Y&&st.rot==0)){
        PS sp{TetrisConst::SPAWN_X,TetrisConst::SPAWN_Y,0,0};
        if(resolve(sp)) f=Find(b,p,sp,m,false)||Find(b,p,sp,m,true);
    }
    return f;
}

class Bag{public:explicit Bag(unsigned s=7):rng(s),idx(7){}
    MinoType Next(){if(idx>=7){for(int i=0;i<7;++i)bag[i]=(MinoType)i;
    for(int i=6;i>0;--i){std::uniform_int_distribution<int>d(0,i);std::swap(bag[i],bag[d(rng)]);}idx=0;}return bag[idx++];}
    private:std::mt19937 rng;MinoType bag[7];int idx;};

// 盤面に「現在ピースのスポーンセル」を幽霊ブロックとして焼き込む
static void BurnGhost(GameState& g){
    const FallingPiece& c=g.current;
    for(int i=0;i<4;++i){
        int cx=c.x+PIECE_SHAPES[(int)c.type][c.rot].cells[i].x;
        int cy=c.y+PIECE_SHAPES[(int)c.type][c.rot].cells[i].y;
        if(cy>=0&&cy<Board::HEIGHT&&cx>=0&&cx<Board::WIDTH)
            g.board.line[cy]|=(1<<(Board::WIDTH-1-cx));
    }
    g.board.UpdateStackHeight();
}

int main(){
    BeamSearchAI::SetTuning(BeamSearchAI::SearchTuning{});
    BeamSearchAI::SetHandling(HandlingConfig{});
    EvaluateAI::SetWeights(EvalWeights{});

    // mode: 0=CLEAN(old), 1=GHOST(old plan), 2=GHOST(new plan = fix)
    const char* LBL[3]={"[CLEAN/old plan]      ",
                        "[GHOST/old plan(BUG)] ",
                        "[GHOST/new plan(FIX)] "};
    for(int mode=0;mode<3;++mode){
        Bag bag;GameState st;st.board.Init();
        for(int i=0;i<TetrisConst::NEXT_QUEUE_SIZE;++i)st.next[i]=bag.Next();
        st.nextIndex=0;st.current.type=st.next[0];st.SpawnPiece(st.current.type);
        int total=0,ok=0;
        for(int turn=0;turn<120;++turn){
            auto res=BeamSearchAI::Search(st,200,8,120.0);
            if(res.gameOver||res.bestMove.type==MinoType::None)break;
            ++total;
            GameState view=st;                 // AI に渡る盤面 (vision 由来)
            if(mode!=0) BurnGhost(view);        // GHOST: 落下ピース未分離を再現
            bool planned = (mode==2)?PlanNew(view,res.bestMove):PlanOld(view,res.bestMove);
            if(planned)++ok;
            for(int i=st.nextIndex+1;i<TetrisConst::NEXT_QUEUE_SIZE;++i)
                if(st.next[i]==MinoType::None)st.next[i]=bag.Next();
            st.ApplyPlacement(res.bestMove);
            for(int i=0;i<TetrisConst::NEXT_QUEUE_SIZE;++i)
                if(st.next[i]==MinoType::None)st.next[i]=bag.Next();
        }
        std::cout<<LBL[mode]
                 <<"plan OK "<<ok<<"/"<<total
                 <<"  ("<<(total?100.0*(total-ok)/total:0)<<"% skip-move => center pile)\n";
    }
    return 0;
}
