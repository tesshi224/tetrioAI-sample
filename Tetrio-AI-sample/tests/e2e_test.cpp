// ============================================================================
// e2e_test.cpp — Vision認識を介した擬似エンドツーエンドテスト
//
// 目的: 実機パイプラインの「現在ピース認識 → Bridge変換 → Plan起点」を
//       OpenCV 抜きで再現し、対称ミノ誤認識バグの修正効果を定量化する。
//
// シナリオ:
//   1. AI が bestMove を選ぶ (正常な思考)
//   2. その手を「スポーン直後の盤面 (スタック + 落下中ピース)」として描画
//   3. SeparateFallingPiece 相当で落下中ピースを再認識 (MatchPieceShape)
//   4. 認識した current から PlanKeySequence が経路を見つけられるか確認
//
//   USE_BUGGY=1 でコンパイルすると修正前の MatchPieceShape (最初に一致した
//   rot を即 return) を使い、バグの影響を比較できる。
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

// ---------- Plan ロジック (修正版) ----------
enum class LocalKey { Left, Right, SoftDrop, HardDrop, RotLeft, RotRight, Rot180, Hold };
struct PlanState { int x, y, rot, lastKick; };
struct PrevStep { std::uint64_t parent = 0; int action = -1; };
static std::uint64_t EncodePlanState(const PlanState& s){
    std::uint64_t x=(std::uint64_t)(s.x+8)&0x3f,y=(std::uint64_t)(s.y+8)&0x3f,
    r=(std::uint64_t)s.rot&0x3,k=(std::uint64_t)s.lastKick&0x7;
    return x|(y<<6)|(r<<12)|(k<<14);
}
static bool TryRotateWithSRS(const Board& b,MinoType t,const PlanState& in,bool cw,PlanState& o){
    o=in; o.rot=(in.rot+(cw?1:3))&3;
    if(!b.Collision(t,o.rot,in.x,in.y)){o.x=in.x;o.y=in.y;o.lastKick=1;return true;}
    if(t==MinoType::O)return false;
    int idx=(int)t; const KickData& tb=cw?SRS_KICK_A[idx][in.rot]:SRS_KICK_B[idx][in.rot];
    for(int i=0;i<4;++i){int nx=in.x+tb.offsets[i].x,ny=in.y+tb.offsets[i].y;
        if(!b.Collision(t,o.rot,nx,ny)){o.x=nx;o.y=ny;o.lastKick=i+2;return true;}}
    return false;
}
static bool MatchAfterHD(const Board& b,MinoType p,const PlanState& s,const Placement& m){
    if(s.x!=m.x||s.rot!=(m.rot&3))return false;
    return s.y-b.CalcDropDistance(p,s.rot,s.x,s.y)==m.y;
}
static bool MatchExact(const PlanState& s,const Placement& m){
    return s.x==m.x&&s.y==m.y&&s.rot==(m.rot&3);
}
static bool FindPath(const Board& b,MinoType p,const PlanState& st,const Placement& m,bool sd,std::vector<LocalKey>& out){
    out.clear(); std::deque<PlanState> q; std::unordered_map<std::uint64_t,PrevStep> prev;
    std::uint64_t root=EncodePlanState(st); prev[root]={root,-1}; q.push_back(st);
    std::uint64_t fk=0; bool found=false;
    while(!q.empty()){PlanState c=q.front();q.pop_front();
        bool r=sd?MatchExact(c,m):MatchAfterHD(b,p,c,m);
        if(r){found=true;fk=EncodePlanState(c);break;}
        int ac=sd?5:4;
        for(int a=0;a<ac;++a){PlanState n=c;bool ok=false;
            if(a==0){n.x=c.x-1;n.lastKick=0;ok=!b.Collision(p,n.rot,n.x,n.y);}
            else if(a==1){n.x=c.x+1;n.lastKick=0;ok=!b.Collision(p,n.rot,n.x,n.y);}
            else if(a==2)ok=TryRotateWithSRS(b,p,c,false,n);
            else if(a==3)ok=TryRotateWithSRS(b,p,c,true,n);
            else if(a==4){n.y=c.y-1;n.lastKick=0;ok=!b.Collision(p,n.rot,n.x,n.y);}
            if(!ok)continue; std::uint64_t k=EncodePlanState(n);
            if(prev.count(k))continue; prev[k]={EncodePlanState(c),a}; q.push_back(n);}}
    if(!found)return false; std::uint64_t c=fk;
    while(c!=root){auto it=prev.find(c);if(it==prev.end())return false;c=it->second.parent;}
    out.push_back(LocalKey::HardDrop); return true;
}
static bool PlanKeySequence(const GameState& s,const Placement& m,std::vector<LocalKey>& out){
    out.clear(); if(m.type==MinoType::None)return false;
    Board b=s.board; MinoType p=m.type; PlanState st{0,0,0,0};
    if(m.usedHold)st={TetrisConst::SPAWN_X,TetrisConst::SPAWN_Y,0,0};
    else st={s.current.x,s.current.y,s.current.rot&3,0};
    if(b.Collision(p,st.rot,st.x,st.y)){if(!b.Collision(p,st.rot,st.x,st.y+1))++st.y;else return false;}
    std::vector<LocalKey> mv;
    if(!(FindPath(b,p,st,m,false,mv)||FindPath(b,p,st,m,true,mv)))return false;
    out=mv; return true;
}

// ---------- MatchPieceShape (修正版 / バグ版 切替) ----------
static std::pair<int,int> Norm(std::vector<std::pair<int,int>>& c){
    int mnX=INT_MAX,mnY=INT_MAX; for(auto&p:c){mnX=std::min(mnX,p.first);mnY=std::min(mnY,p.second);}
    for(auto&p:c){p.first-=mnX;p.second-=mnY;} std::sort(c.begin(),c.end()); return {mnX,mnY};
}
static bool MatchPieceShape(const std::vector<std::pair<int,int>>& comp,int t,int& ax,int& ay,int& rot){
    if(comp.size()!=4)return false;
    std::vector<std::pair<int,int>> cXY; for(auto&p:comp)cXY.emplace_back(p.second,p.first);
    auto cOff=Norm(cXY);
#ifdef USE_BUGGY
    for(int r=0;r<4;++r){std::vector<std::pair<int,int>> sXY;
        for(int i=0;i<4;++i)sXY.emplace_back(PIECE_SHAPES[t][r].cells[i].x,PIECE_SHAPES[t][r].cells[i].y);
        auto sOff=Norm(sXY);
        if(sXY==cXY){ax=cOff.first-sOff.first;ay=cOff.second-sOff.second;rot=r;return true;}}
    return false;
#else
    bool found=false;int bR=0,bX=0,bY=0;
    for(int r=0;r<4;++r){std::vector<std::pair<int,int>> sXY;
        for(int i=0;i<4;++i)sXY.emplace_back(PIECE_SHAPES[t][r].cells[i].x,PIECE_SHAPES[t][r].cells[i].y);
        auto sOff=Norm(sXY); if(sXY!=cXY)continue;
        int x=cOff.first-sOff.first,y=cOff.second-sOff.second;
        if(!found||r<bR||(r==bR&&y>bY)){found=true;bR=r;bX=x;bY=y;}}
    if(!found)return false; rot=bR;ax=bX;ay=bY;return true;
#endif
}

class Bag{public:explicit Bag(unsigned s=42):rng(s),idx(7){}
    MinoType Next(){if(idx>=7){for(int i=0;i<7;++i)bag[i]=(MinoType)i;
    for(int i=6;i>0;--i){std::uniform_int_distribution<int>d(0,i);std::swap(bag[i],bag[d(rng)]);}idx=0;}return bag[idx++];}
    private:std::mt19937 rng;MinoType bag[7];int idx;};

int main(){
    BeamSearchAI::SetTuning(BeamSearchAI::SearchTuning{});
    BeamSearchAI::SetHandling(HandlingConfig{});
    EvaluateAI::SetWeights(EvalWeights{});
    Bag bag; GameState st; st.board.Init();
    for(int i=0;i<TetrisConst::NEXT_QUEUE_SIZE;++i)st.next[i]=bag.Next();
    st.nextIndex=0; st.current.type=st.next[0]; st.SpawnPiece(st.current.type);

    int total=0,planOK=0,recogFail=0,planFail=0,rotMismatch=0;
    for(int turn=0;turn<80;++turn){
        auto res=BeamSearchAI::Search(st,200,8,120.0);
        if(res.gameOver||res.bestMove.type==MinoType::None)break;
        ++total;

        // --- 重要: 実機では落下中ピースは「スポーン状態 (rot=0, SPAWN_X/Y)」で
        //     画面に出てくる。Vision はその4セルの連結成分しか見えないので、
        //     MatchPieceShape で (rot, anchor) を復元する。
        //     対称ミノ(I/O/S/Z)は複数の rot が同一セル集合を生むため、
        //     バグ版は「最初に一致した rot」を返してしまい、真のスポーン rot=0
        //     とずれる → Plan の BFS 起点が壊れる。
        const FallingPiece& cur=st.current;          // type のみ使用 (位置はスポーンへ強制)
        FallingPiece spawn=cur;
        spawn.rot=0; spawn.x=TetrisConst::SPAWN_X; spawn.y=TetrisConst::SPAWN_Y;
        std::vector<std::pair<int,int>> comp;
        for(int i=0;i<4;++i){
            int cx=spawn.x+PIECE_SHAPES[(int)spawn.type][spawn.rot].cells[i].x;
            int cy=spawn.y+PIECE_SHAPES[(int)spawn.type][spawn.rot].cells[i].y;
            comp.emplace_back(cy,cx);
        }
        int ax,ay,rot;
        bool ok=MatchPieceShape(comp,(int)spawn.type,ax,ay,rot);
        GameState recog=st;  // 認識結果を反映した状態
        if(!ok){ ++recogFail; }
        else{
            recog.current.type=spawn.type;
            recog.current.x=ax; recog.current.y=ay; recog.current.rot=rot;
            // 真のスポーン rot=0 と食い違ったらミスマッチ
            if(rot!=spawn.rot) ++rotMismatch;
        }

        // 認識した起点から AI の bestMove へ Plan できるか
        std::vector<LocalKey> keys;
        bool planned = ok && PlanKeySequence(recog,res.bestMove,keys);
        if(planned)++planOK; else ++planFail;

        for(int i=st.nextIndex+1;i<TetrisConst::NEXT_QUEUE_SIZE;++i)
            if(st.next[i]==MinoType::None)st.next[i]=bag.Next();
        st.ApplyPlacement(res.bestMove);
        for(int i=0;i<TetrisConst::NEXT_QUEUE_SIZE;++i)
            if(st.next[i]==MinoType::None)st.next[i]=bag.Next();
    }
    std::cout<<"===== E2E (vision-recognized current -> plan) =====\n";
#ifdef USE_BUGGY
    std::cout<<"[MODE] BUGGY MatchPieceShape\n";
#else
    std::cout<<"[MODE] FIXED MatchPieceShape\n";
#endif
    std::cout<<"total moves   : "<<total<<"\n";
    std::cout<<"recog fail    : "<<recogFail<<"\n";
    std::cout<<"rot mismatch  : "<<rotMismatch<<" (認識rotが実rotと食い違った数)\n";
    std::cout<<"plan OK       : "<<planOK<<"\n";
    std::cout<<"plan FAIL     : "<<planFail<<"  ("<<(total?100.0*planFail/total:0)<<"%)\n";
    return 0;
}
