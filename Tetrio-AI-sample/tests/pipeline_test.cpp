// ============================================================================
// pipeline_test.cpp — 修正後パイプライン全体の統合検証
//
// 流れ (OpenCV 抜きで再現):
//   1. AI が st から bestMove を決定
//   2. st を「vision が見る盤面」へ変換:
//        - スタック (st.board)
//        - 落下中ピース (st.current) を盤面セルに焼き込む  ← 実機の描画混在
//   3. SeparateFallingPiece(修正版) 相当で落下ピースを再分離し盤面から除去
//   4. 分離結果から current(x,y,rot) を復元し PlanKeySequence(修正版) を実行
//   5. plan 成功率を集計
//
//   落下ピースは「スタックに接地」させて、旧コードが必ず取りこぼす条件で試す。
// ============================================================================
#include "TetrisAI.h"
#include <iostream>
#include <random>
#include <deque>
#include <set>
#include <unordered_map>
#include <vector>
#include <algorithm>
#include <climits>
#include <utility>

// ---------- vision 側ロジック再現 ----------
static std::pair<int,int> Norm(std::vector<std::pair<int,int>>& c){
    int mnX=INT_MAX,mnY=INT_MAX;for(auto&p:c){mnX=std::min(mnX,p.first);mnY=std::min(mnY,p.second);}
    for(auto&p:c){p.first-=mnX;p.second-=mnY;}std::sort(c.begin(),c.end());return{mnX,mnY};
}
static bool MatchShape(const std::vector<std::pair<int,int>>& comp,int t,int&ax,int&ay,int&rot){
    if(comp.size()!=4)return false;
    std::vector<std::pair<int,int>> cXY;for(auto&p:comp)cXY.emplace_back(p.second,p.first);
    auto cOff=Norm(cXY);bool f=false;int bR=0,bX=0,bY=0;
    for(int r=0;r<4;++r){std::vector<std::pair<int,int>> sXY;
        for(int i=0;i<4;++i)sXY.emplace_back(PIECE_SHAPES[t][r].cells[i].x,PIECE_SHAPES[t][r].cells[i].y);
        auto sOff=Norm(sXY);if(sXY!=cXY)continue;
        int x=cOff.first-sOff.first,y=cOff.second-sOff.second;
        if(!f||r<bR||(r==bR&&y>bY)){f=true;bR=r;bX=x;bY=y;}}
    if(!f)return false;rot=bR;ax=bX;ay=bY;return true;
}
static bool Floating(const std::vector<std::pair<int,int>>&comp,const std::vector<std::vector<int>>&g){
    std::set<std::pair<int,int>> s(comp.begin(),comp.end());
    for(auto&p:comp){int nr=p.first-1,nc=p.second;if(nr<0)return false;
        if(s.count({nr,nc}))continue;if(g[nr][nc]!=0)return false;}return true;
}
static bool OnTop(const std::vector<std::pair<int,int>>&comp,const std::vector<std::vector<int>>&g){
    if(g.empty())return false;int rows=(int)g.size(),cols=(int)g[0].size();
    std::set<std::pair<int,int>> s(comp.begin(),comp.end());
    for(auto&p:comp){int r=p.first,c=p.second;if(c<0||c>=cols)return false;
        for(int rr=r+1;rr<rows;++rr){if(s.count({rr,c}))continue;if(g[rr][c]!=0)return false;}}
    return true;
}
// 連結成分列挙
static void Comps(const std::vector<std::vector<int>>&g,std::vector<std::vector<std::pair<int,int>>>&out){
    out.clear();int rows=(int)g.size();if(!rows)return;int cols=(int)g[0].size();
    std::vector<std::vector<char>> seen(rows,std::vector<char>(cols,0));
    int dr[4]={-1,1,0,0},dc[4]={0,0,-1,1};
    for(int r=0;r<rows;++r)for(int c=0;c<cols;++c){
        if(!g[r][c]||seen[r][c])continue;std::vector<std::pair<int,int>> comp;
        std::deque<std::pair<int,int>> q;q.push_back({r,c});seen[r][c]=1;
        while(!q.empty()){auto cu=q.front();q.pop_front();comp.push_back(cu);
            for(int d=0;d<4;++d){int nr=cu.first+dr[d],nc=cu.second+dc[d];
                if(nr<0||nr>=rows||nc<0||nc>=cols)continue;if(!g[nr][nc]||seen[nr][nc])continue;
                seen[nr][nc]=1;q.push_back({nr,nc});}}out.push_back(comp);}
}

// ---------- Plan (修正版) ----------
struct PS{int x,y,rot,k;};
static std::uint64_t Enc(const PS&s){std::uint64_t x=(std::uint64_t)(s.x+8)&0x3f,y=(std::uint64_t)(s.y+8)&0x3f,
    r=(std::uint64_t)s.rot&0x3,k=(std::uint64_t)s.k&0x7;return x|(y<<6)|(r<<12)|(k<<14);}
static bool Rot(const Board&b,MinoType t,const PS&in,bool cw,PS&o){o=in;o.rot=(in.rot+(cw?1:3))&3;
    if(!b.Collision(t,o.rot,in.x,in.y)){o.x=in.x;o.y=in.y;o.k=1;return true;}if(t==MinoType::O)return false;
    int idx=(int)t;const KickData&tb=cw?SRS_KICK_A[idx][in.rot]:SRS_KICK_B[idx][in.rot];
    for(int i=0;i<4;++i){int nx=in.x+tb.offsets[i].x,ny=in.y+tb.offsets[i].y;
        if(!b.Collision(t,o.rot,nx,ny)){o.x=nx;o.y=ny;o.k=i+2;return true;}}return false;}
static bool MAfter(const Board&b,MinoType p,const PS&s,const Placement&m){
    if(s.x!=m.x||s.rot!=(m.rot&3))return false;return s.y-b.CalcDropDistance(p,s.rot,s.x,s.y)==m.y;}
static bool MExact(const PS&s,const Placement&m){return s.x==m.x&&s.y==m.y&&s.rot==(m.rot&3);}
static bool Find(const Board&b,MinoType p,const PS&st,const Placement&m,bool sd){
    std::deque<PS> q;std::unordered_map<std::uint64_t,int> pr;pr[Enc(st)]=1;q.push_back(st);
    while(!q.empty()){PS c=q.front();q.pop_front();if(sd?MExact(c,m):MAfter(b,p,c,m))return true;
        int ac=sd?5:4;for(int a=0;a<ac;++a){PS n=c;bool ok=false;
            if(a==0){n.x=c.x-1;n.k=0;ok=!b.Collision(p,n.rot,n.x,n.y);}
            else if(a==1){n.x=c.x+1;n.k=0;ok=!b.Collision(p,n.rot,n.x,n.y);}
            else if(a==2)ok=Rot(b,p,c,false,n);else if(a==3)ok=Rot(b,p,c,true,n);
            else if(a==4){n.y=c.y-1;n.k=0;ok=!b.Collision(p,n.rot,n.x,n.y);}
            if(!ok)continue;std::uint64_t k=Enc(n);if(pr.count(k))continue;pr[k]=1;q.push_back(n);}}return false;}
static bool PlanNew(const Board&b0,MinoType p,int cx,int cy,int cr,const Placement&m){
    Board b=b0;auto resolve=[&](PS&z)->bool{if(!b.Collision(p,z.rot,z.x,z.y))return true;
        for(int up=1;up<=3;++up)if(!b.Collision(p,z.rot,z.x,z.y+up)){z.y+=up;return true;}return false;};
    PS st{cx,cy,cr&3,0};if(!resolve(st)){PS sp{TetrisConst::SPAWN_X,TetrisConst::SPAWN_Y,0,0};
        if(!resolve(sp))return false;st=sp;}
    bool f=Find(b,p,st,m,false)||Find(b,p,st,m,true);
    if(!f&&!(st.x==TetrisConst::SPAWN_X&&st.y==TetrisConst::SPAWN_Y&&st.rot==0)){
        PS sp{TetrisConst::SPAWN_X,TetrisConst::SPAWN_Y,0,0};if(resolve(sp))f=Find(b,p,sp,m,false)||Find(b,p,sp,m,true);}
    return f;}

class Bag{public:explicit Bag(unsigned s=7):rng(s),idx(7){}
    MinoType Next(){if(idx>=7){for(int i=0;i<7;++i)bag[i]=(MinoType)i;
    for(int i=6;i>0;--i){std::uniform_int_distribution<int>d(0,i);std::swap(bag[i],bag[d(rng)]);}idx=0;}return bag[idx++];}
    private:std::mt19937 rng;MinoType bag[7];int idx;};

int main(){
    BeamSearchAI::SetTuning(BeamSearchAI::SearchTuning{});
    BeamSearchAI::SetHandling(HandlingConfig{});
    EvaluateAI::SetWeights(EvalWeights{});
    Bag bag;GameState st;st.board.Init();
    for(int i=0;i<TetrisConst::NEXT_QUEUE_SIZE;++i)st.next[i]=bag.Next();
    st.nextIndex=0;st.current.type=st.next[0];st.SpawnPiece(st.current.type);

    int total=0,ok=0,sepFail=0;
    for(int turn=0;turn<120;++turn){
        auto res=BeamSearchAI::Search(st,200,8,120.0);
        if(res.gameOver||res.bestMove.type==MinoType::None)break;
        ++total;

        // --- vision が見る grid を作る: スタック + 落下ピースを「接地状態」で焼き込み ---
        const int H=Board::HEIGHT,W=Board::WIDTH;
        std::vector<std::vector<int>> grid(H,std::vector<int>(W,0));
        std::vector<std::vector<int>> color(H,std::vector<int>(W,-1)); // -1=空
        for(int r=0;r<H;++r)for(int c=0;c<W;++c)
            if(st.board.line[r]&(1<<(W-1-c))){grid[r][c]=1;color[r][c]=9;} // 9=garbage色扱い
        // 落下ピースを「スタック表面のすぐ上(操作可能な落下中の状態)」に焼き込む。
        // 実機ではこの状態のフレームを多くキャプチャする (接地直前/直後で
        // まだ独立した 4 連結成分として描画されている)。
        // ハードドロップ着地位置から 1 段上に置くことで、スタックと水平に
        // 融合せず独立成分のまま & 直下に支えがある=onTop ケースを再現する。
        MinoType ct=st.current.type;int cr=st.current.rot&3;int cxp=st.current.x;
        int drop=st.board.CalcDropDistance(ct,cr,cxp,st.current.y);
        int restY=st.current.y-drop+1;  // 接地位置の 1 段上 (落下中)
        std::vector<std::pair<int,int>> trueCells;
        for(int i=0;i<4;++i){int cx=cxp+PIECE_SHAPES[(int)ct][cr].cells[i].x;
            int cy=restY+PIECE_SHAPES[(int)ct][cr].cells[i].y;
            if(cy>=0&&cy<H&&cx>=0&&cx<W){grid[cy][cx]=1;color[cy][cx]=(int)ct;trueCells.emplace_back(cy,cx);}}

        // --- SeparateFallingPiece(修正版): floating or onTop の 4 連結成分を分離 ---
        std::vector<std::vector<std::pair<int,int>>> comps;Comps(grid,comps);
        int rax=-1,ray=-1,rrot=-1;int bestTop=-1;bool bestFloat=false;bool sepOk=false;
        std::vector<std::pair<int,int>> bestCells;
        for(auto&comp:comps){if(comp.size()!=4)continue;
            bool fl=Floating(comp,grid),top=OnTop(comp,grid);if(!fl&&!top)continue;
            int ax,ay,rot;if(!MatchShape(comp,(int)ct,ax,ay,rot))continue;  // 色=ct と仮定
            int tr=-1;for(auto&p:comp)tr=std::max(tr,p.first);
            bool better=!sepOk||(fl!=bestFloat?(!bestFloat&&fl):(tr>bestTop));
            if(better){sepOk=true;bestFloat=fl;bestTop=tr;rax=ax;ray=ay;rrot=rot;bestCells=comp;}}

        // --- color ベースのフォールバック (横融合ケース) ---
        if(!sepOk){
            std::vector<std::vector<char>> seen(H,std::vector<char>(W,0));
            int dr2[4]={-1,1,0,0},dc2[4]={0,0,-1,1};
            for(int r=H-1;r>=0&&!sepOk;--r)for(int c=0;c<W&&!sepOk;++c){
                if(!grid[r][c]||seen[r][c])continue;int col=color[r][c];
                std::vector<std::pair<int,int>> grp;std::deque<std::pair<int,int>> q;
                q.push_back({r,c});seen[r][c]=1;
                while(!q.empty()){auto cu=q.front();q.pop_front();grp.push_back(cu);
                    for(int d=0;d<4;++d){int nr=cu.first+dr2[d],nc=cu.second+dc2[d];
                        if(nr<0||nr>=H||nc<0||nc>=W)continue;if(!grid[nr][nc]||seen[nr][nc])continue;
                        if(color[nr][nc]!=col)continue;seen[nr][nc]=1;q.push_back({nr,nc});}}
                if(grp.size()!=4||col<0||col>6)continue;
                int ax,ay,rot;if(!MatchShape(grp,col,ax,ay,rot))continue;
                if(!OnTop(grp,grid))continue;
                sepOk=true;rax=ax;ray=ay;rrot=rot;bestCells=grp;
            }
        }

        if(!sepOk){++sepFail;}
        else{
            // 分離したセルを盤面から除去 → クリーンな Board を作る
            Board clean;clean.Init();
            std::set<std::pair<int,int>> rm(bestCells.begin(),bestCells.end());
            for(int r=0;r<H;++r){int bits=0;for(int c=0;c<W;++c)
                if(grid[r][c]&&!rm.count({r,c}))bits|=(1<<(W-1-c));clean.line[r]=bits;}
            clean.UpdateStackHeight();
            if(PlanNew(clean,res.bestMove.type,rax,ray,rrot,res.bestMove))++ok;
        }

        for(int i=st.nextIndex+1;i<TetrisConst::NEXT_QUEUE_SIZE;++i)
            if(st.next[i]==MinoType::None)st.next[i]=bag.Next();
        st.ApplyPlacement(res.bestMove);
        for(int i=0;i<TetrisConst::NEXT_QUEUE_SIZE;++i)
            if(st.next[i]==MinoType::None)st.next[i]=bag.Next();
    }
    std::cout<<"===== FULL FIXED PIPELINE (touching piece) =====\n";
    std::cout<<"total moves        : "<<total<<"\n";
    std::cout<<"separate FAIL      : "<<sepFail<<"\n";
    std::cout<<"plan OK            : "<<ok<<"/"<<total
             <<"  ("<<(total?100.0*ok/total:0)<<"%)\n";
    std::cout<<"skip-move (center) : "<<(total-ok)<<"  ("<<(total?100.0*(total-ok)/total:0)<<"%)\n";
    return 0;
}
