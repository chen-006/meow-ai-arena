// standalone_entry.cpp —— V4 Siamese NNUE + PUCT 单文件投稿入口。
//
// 来源与许可（MIT License）：
//   - 仅依赖官方仓库 tank.hpp（MIT License）、C++20 标准库与编译器 <immintrin.h>；
//   - 分车 PUCT 搜索骨架中有若干短片段沿用官方 tank/tournament/sparring.cpp（MIT）；
//   - 稀疏 NNUE 特征、网络、训练器与权重为本稿独立实现；权重由本稿离线训练导出；
//   - 未内嵌完整官方/社区 bot 源码或权重，没有在线对手预测；完整来源见 NOTES.md。
#include "tank.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#if defined(__x86_64__) && (defined(__GNUC__) || defined(__clang__))
#include <immintrin.h>
#define V3_HAS_AVX2_DISPATCH 1
#else
#define V3_HAS_AVX2_DISPATCH 0
#endif
namespace v3{
inline constexpr int H_P=96;
inline constexpr int H2=96;
inline constexpr int N_POL_SEAT=75;
inline constexpr int OFF_P_GLOBAL=0;
inline constexpr int OFF_P_MYTANK=128;
inline constexpr int OFF_P_OPPTANK=1040;
inline constexpr int OFF_P_DUEL=1232;
inline constexpr int OFF_P_BULLET=1344;
inline constexpr int N_PERSP=1408;
inline constexpr int MAX_PERSP_FEAT=340;
inline constexpr int rot180_dir(int d){return d^1;}
inline constexpr int flip_x_dir(int d){return d>=2?(d^1):d;}
inline constexpr int flip_y_dir(int d){return d<2?(d^1):d;}
inline constexpr tank::Cmd rot180_cmd(tank::Cmd c){
if (c==tank::STAY) return tank::STAY;
if (c<=4) return tank::cmd_move(rot180_dir(c - 1));
if (c<=8) return tank::cmd_fire(rot180_dir(c - 5));
if (c<=24){
const int d1=(c - 9)>>2;
const int d2=(c - 9)&3;
return tank::cmd_move2(rot180_dir(d1),rot180_dir(d2));
}
return tank::STAY;
}
inline constexpr tank::Cmd flip_x_cmd(tank::Cmd c){
if (c==tank::STAY) return tank::STAY;
if (c<=4) return tank::cmd_move(flip_x_dir(c - 1));
if (c<=8) return tank::cmd_fire(flip_x_dir(c - 5));
if (c<=24){
const int d1=(c - 9)>>2;
const int d2=(c - 9)&3;
return tank::cmd_move2(flip_x_dir(d1),flip_x_dir(d2));
}
return tank::STAY;
}
inline int rot180_cell(int c,int sz){
if (c==tank::NO_CELL) return tank::NO_CELL;
return tank::cell_of(sz - 1 - tank::cell_x(c),sz - 1 - tank::cell_y(c));
}
inline int flip_x_cell(int c,int sz){
if (c==tank::NO_CELL) return tank::NO_CELL;
return tank::cell_of(sz - 1 - tank::cell_x(c),tank::cell_y(c));
}
inline tank::State rot180_state(const tank::State& s){
tank::State m=s;
const int sz=s.P.size;
m.base_pos[0]=int16_t(rot180_cell(s.base_pos[1],sz));
m.base_pos[1]=int16_t(rot180_cell(s.base_pos[0],sz));
for (int i=0;i<6;++i){
const int src=(i + 3) % 6;
m.spawn[i]=int16_t(rot180_cell(s.spawn[src],sz));
m.tank[i]=s.tank[src];
m.tank[i].pos=int16_t(rot180_cell(s.tank[src].pos,sz));
}
for (int k=0;k<s.n_supply;++k) m.supply[k]=int16_t(rot180_cell(s.supply[k],sz));
m.base_hp[0]=s.base_hp[1];
m.base_hp[1]=s.base_hp[0];
m.base_quiet[0]=s.base_quiet[1];
m.base_quiet[1]=s.base_quiet[0];
m.kills[0]=s.kills[1];
m.kills[1]=s.kills[0];
m.stars_eaten[0]=s.stars_eaten[1];
m.stars_eaten[1]=s.stars_eaten[0];
m.base_dmg[0]=s.base_dmg[1];
m.base_dmg[1]=s.base_dmg[0];
if (m.winner>=0) m.winner=int8_t(1 - m.winner);
for (int b=0;b<s.n_bullets;++b){
m.bullet[b]=s.bullet[b];
m.bullet[b].pos=int16_t(rot180_cell(s.bullet[b].pos,sz));
m.bullet[b].dir=int8_t(rot180_dir(s.bullet[b].dir));
m.bullet[b].owner=int8_t((s.bullet[b].owner + 3) % 6);
}
uint64_t wh=0;
for (int y=0;y<sz;++y){
for (int x=0;x<sz;++x){
uint8_t g=s.grid[tank::cell_of(sz - 1 - x,sz - 1 - y)];
if (g==tank::BASE0) g=tank::BASE1;
else if (g==tank::BASE1) g=tank::BASE0;
const int dst=tank::cell_of(x,y);
m.grid[dst]=g;
if (g==tank::BRICK||g==tank::STEEL) wh ^= tank::wall_key(dst);
}
}
m.wall_hash=wh;
return m;
}
inline tank::State flip_x_state(const tank::State& s){
tank::State m=s;
const int sz=s.P.size;
m.base_pos[0]=int16_t(flip_x_cell(s.base_pos[0],sz));
m.base_pos[1]=int16_t(flip_x_cell(s.base_pos[1],sz));
for (int i=0;i<6;++i){
m.spawn[i]=int16_t(flip_x_cell(s.spawn[i],sz));
m.tank[i].pos=int16_t(flip_x_cell(s.tank[i].pos,sz));
}
for (int k=0;k<s.n_supply;++k) m.supply[k]=int16_t(flip_x_cell(s.supply[k],sz));
for (int b=0;b<s.n_bullets;++b){
m.bullet[b].pos=int16_t(flip_x_cell(s.bullet[b].pos,sz));
m.bullet[b].dir=int8_t(flip_x_dir(s.bullet[b].dir));
}
uint64_t wh=0;
for (int y=0;y<sz;++y){
for (int x=0;x<sz;++x){
const uint8_t g=s.grid[tank::cell_of(sz - 1 - x,y)];
const int dst=tank::cell_of(x,y);
m.grid[dst]=g;
if (g==tank::BRICK||g==tank::STEEL) wh ^= tank::wall_key(dst);
}
}
m.wall_hash=wh;
return m;
}
struct DistMaps{
uint64_t hash=0;
bool valid=false;
uint16_t atk[2][2][tank::CELLS];
uint16_t sup[3][tank::CELLS];
uint8_t base_line_bkt[2][4];
};
struct DistCache{
static constexpr int N_SLOTS=128;
DistMaps slots[N_SLOTS];
void reset(){
for (auto& sl:slots) sl.valid=false;
}
static void run_spfa(const tank::State& s,uint16_t* dist,bool break_steel){
int q[1024],head=0,tail=0;
bool inq[tank::CELLS]={};
for (int c=0;c<tank::CELLS;++c){
if (dist[c]<500){
q[tail++&1023]=c;
inq[c]=true;
}
}
const uint8_t max_pass=break_steel?tank::STEEL:tank::BRICK;
while (head<tail){
const int c=q[head++&1023];
inq[c]=false;
const int base_v=dist[c] + 2 + (s.grid[c]==tank::EMPTY?0:4);
for (int d=0;d<4;++d){
const int nb=c + tank::DIR_DELTA[d];
if (s.grid[nb]>max_pass) continue;
if (base_v<dist[nb]){
dist[nb]=uint16_t(base_v);
if (!inq[nb]){
inq[nb]=true;
q[tail++&1023]=nb;
}
}
}
}
}
static void run_spfa_seeds(const tank::State& s,uint16_t* dist,bool break_steel,
const int* seeds,int n_seeds){
int q[1024],head=0,tail=0;
bool inq[tank::CELLS]={};
const uint8_t max_pass=break_steel?tank::STEEL:tank::BRICK;
for (int i=0;i<n_seeds;++i){
const int sc=seeds[i];
if (dist[sc]<500&&!inq[sc]){inq[sc]=true;q[tail++&1023]=sc;}
for (int d=0;d<4;++d){
const int nb=sc + tank::DIR_DELTA[d];
if (s.grid[nb]<=max_pass&&dist[nb]<500&&!inq[nb]){
inq[nb]=true;
q[tail++&1023]=nb;
}
}
}
while (head<tail){
const int c=q[head++&1023];
inq[c]=false;
const int base_v=dist[c] + 2 + (s.grid[c]==tank::EMPTY?0:4);
for (int d=0;d<4;++d){
const int nb=c + tank::DIR_DELTA[d];
if (s.grid[nb]>max_pass) continue;
if (base_v<dist[nb]){
dist[nb]=uint16_t(base_v);
if (!inq[nb]){
inq[nb]=true;
q[tail++&1023]=nb;
}
}
}
}
}
const DistMaps& get_delta(const tank::State& s,const tank::State& root_s,const DistMaps& root_dm){
if (s.wall_hash==root_dm.hash) return root_dm;
DistMaps& dm=slots[((s.wall_hash>>32)^(s.wall_hash&0xFFFFFFFFULL))&(N_SLOTS - 1)];
if (dm.valid&&dm.hash==s.wall_hash) return dm;
dm=root_dm;
dm.hash=s.wall_hash;
dm.valid=true;
int broken[32];
int nb=0;
const int sz=s.P.size;
for (int y=0;y<sz&&nb<32;++y){
const int row=tank::cell_of(0,y);
for (int x=0;x<sz&&nb<32;++x){
const int c=row + x;
if (s.grid[c]!=root_s.grid[c]) broken[nb++]=c;
}
}
if (nb==0) return dm;
bool any_lv2=false;
if (s.P.level2_steel){
for (int i=0;i<6;++i) if (s.tank[i].alive&&s.tank[i].level>=2) any_lv2=true;
}
const int st_lim=any_lv2?2:1;
for (int tb=0;tb<2;++tb){
const int bp=s.base_pos[tb];
const int bpx=tank::cell_x(bp),bpy=tank::cell_y(bp);
bool axis_changed=false;
for (int i=0;i<nb;++i){
if (tank::cell_x(broken[i])==bpx||tank::cell_y(broken[i])==bpy){
axis_changed=true;
break;
}
}
if (axis_changed){
for (int d=0;d<4;++d){
int bricks=0;
bool steel_near=false;
int c=bp;
for (int k=1;k<=6;++k){
c+=tank::DIR_DELTA[d];
const uint8_t g=s.grid[c];
if (g==tank::BRICK) ++bricks;
else if (g==tank::STEEL||g==tank::OUTSIDE||g>=tank::BASE0){
if (k<=3) steel_near=true;
break;
}
}
dm.base_line_bkt[tb][d]=uint8_t(steel_near?3:std::min(2,bricks));
}
}
for (int st=0;st<st_lim;++st){
uint16_t* dist=dm.atk[tb][st];
int seeds[64];
int ns=0;
for (int i=0;i<nb&&ns<32;++i) seeds[ns++]=broken[i];
if (axis_changed){
const uint8_t max_pass=st?tank::STEEL:tank::BRICK;
for (int d=0;d<4;++d){
int walls=0;
for (int c=bp + tank::DIR_DELTA[d],k=1;;c+=tank::DIR_DELTA[d],++k){
const uint8_t g=s.grid[c];
if (g>=tank::BASE0||(g==tank::STEEL&&!st)) break;
if (g==tank::WATER) continue;
if (g<=max_pass){
const int val=walls + (k>2?(k - 2):0);
if (val<dist[c]){
dist[c]=uint16_t(val);
if (ns<64) seeds[ns++]=c;
}
}
if (g!=tank::EMPTY) walls+=4;
}
}
}
run_spfa_seeds(s,dist,st!=0,seeds,ns);
}
}
int next_star=s.P.supply_first;
if (s.turn>=next_star)
next_star+=((s.turn - s.P.supply_first) / s.P.supply_period + 1) * s.P.supply_period;
if (s.star_mask||(next_star - s.turn<=6)){
for (int k=0;k<s.n_supply&&k<3;++k){
run_spfa_seeds(s,dm.sup[k],false,broken,nb);
}
}
return dm;
}
const DistMaps& get(const tank::State& s){
DistMaps& dm=slots[((s.wall_hash>>32)^(s.wall_hash&0xFFFFFFFFULL))&(N_SLOTS - 1)];
if (dm.valid&&dm.hash==s.wall_hash) return dm;
dm.hash=s.wall_hash;
dm.valid=true;
for (int tb=0;tb<2;++tb){
const int bp=s.base_pos[tb];
for (int d=0;d<4;++d){
int bricks=0;
bool steel_near=false;
int c=bp;
for (int k=1;k<=6;++k){
c+=tank::DIR_DELTA[d];
const uint8_t g=s.grid[c];
if (g==tank::BRICK) ++bricks;
else if (g==tank::STEEL||g==tank::OUTSIDE||g>=tank::BASE0){
if (k<=3) steel_near=true;
break;
}
}
dm.base_line_bkt[tb][d]=uint8_t(steel_near?3:std::min(2,bricks));
}
for (int st=0;st<2;++st){
uint16_t* dist=dm.atk[tb][st];
std::fill_n(dist,tank::CELLS,uint16_t(500));
const uint8_t max_pass=st?tank::STEEL:tank::BRICK;
for (int d=0;d<4;++d){
int walls=0;
for (int c=bp + tank::DIR_DELTA[d],k=1;;c+=tank::DIR_DELTA[d],++k){
const uint8_t g=s.grid[c];
if (g>=tank::BASE0||(g==tank::STEEL&&!st)) break;
if (g==tank::WATER) continue;
if (g<=max_pass){
const int val=walls + (k>2?(k - 2):0);
if (val<dist[c]) dist[c]=uint16_t(val);
}
if (g!=tank::EMPTY) walls+=4;
}
}
run_spfa(s,dist,st!=0);
}
}
for (int k=0;k<3;++k){
uint16_t* dist=dm.sup[k];
std::fill_n(dist,tank::CELLS,uint16_t(500));
if (k<s.n_supply&&s.supply[k]>0){
dist[s.supply[k]]=0;
run_spfa(s,dist,false);
}
}
return dm;
}
};
inline int encode_persp_with_dm(const tank::State& s,const DistMaps& dm,int seat,uint16_t* out){
int n=0;
auto push=[&](int idx){
if (n<MAX_PERSP_FEAT) out[n++]=uint16_t(idx);
};
const int opp=1 - seat;
const int sz=s.P.size;
auto px=[&](int x){return seat==0?x:(sz - 1 - x);};
auto py=[&](int y){return seat==0?y:(sz - 1 - y);};
auto pdir=[&](int d){return seat==0?d:rot180_dir(d);};
int8_t occ[tank::CELLS];
std::memset(occ,-1,sizeof(occ));
int alive_cnt[2]={0,0},hp_sum[2]={0,0};
for (int i=0;i<6;++i){
if (s.tank[i].alive){
occ[s.tank[i].pos]=int8_t(i);
++alive_cnt[i / 3];
hp_sum[i / 3]+=s.tank[i].hp;
}
}
int next_star=s.P.supply_first;
if (s.turn>=next_star)
next_star+=((s.turn - s.P.supply_first) / s.P.supply_period + 1) * s.P.supply_period;
const bool star_soon=(next_star - s.turn<=4);
const uint8_t eff_stars=star_soon?uint8_t((1u<<s.n_supply) - 1u):s.star_mask;
push(OFF_P_GLOBAL + std::min(11,int(s.turn) / 25));
push(OFF_P_GLOBAL + 12 + std::clamp(int(s.base_hp[seat]),0,24));
push(OFF_P_GLOBAL + 37 + std::clamp(int(s.base_hp[seat]) - int(s.base_hp[opp]),-16,16) + 16);
push(OFF_P_GLOBAL + 70 + std::clamp(int(s.kills[seat]) - int(s.kills[opp]),-6,6) + 6);
push(OFF_P_GLOBAL + 83 + std::clamp(int(s.stars_eaten[seat]) - int(s.stars_eaten[opp]),-4,4) + 4);
push(OFF_P_GLOBAL + 92 + std::clamp(alive_cnt[seat] - alive_cnt[opp],-3,3) + 3);
push(OFF_P_GLOBAL + 99 + std::clamp(hp_sum[seat] - hp_sum[opp],-5,5) + 5);
if (s.star_mask) push(OFF_P_GLOBAL + 122);
if (star_soon) push(OFF_P_GLOBAL + 123);
const int rem=std::max(0,s.P.max_turns - s.turn);
if (int(s.base_hp[seat]) - int(s.base_hp[opp])>rem) push(OFF_P_GLOBAL + 124);
else if (int(s.base_hp[opp]) - int(s.base_hp[seat])>rem) push(OFF_P_GLOBAL + 125);
uint8_t bmask[tank::CELLS]={};
int bcnt[2]={0,0};
bool base_hit_arr[2][6]={};
for (int b=0;b<s.n_bullets;++b){
const tank::Bullet& bl=s.bullet[b];
bmask[bl.pos] |= uint8_t(1u<<bl.dir);
++bcnt[bl.owner / 3];
const int bx=px(tank::cell_x(bl.pos));
const int by=py(tank::cell_y(bl.pos));
if (bx>=0&&bx<15&&by>=0&&by<15){
push(OFF_P_BULLET + 24 + pdir(bl.dir) * 8 + (by / 4) * 2 + (bx / 8));
}
int c=bl.pos;
for (int k=1;k<=12;++k){
c+=tank::DIR_DELTA[bl.dir];
const uint8_t g=s.grid[c];
if (g==tank::WATER) continue;
if (g==tank::BASE0||g==tank::BASE1){
const int arr=std::min(5,(k + 1) / 2 - 1);
base_hit_arr[g - tank::BASE0][arr]=true;
break;
}
if (g!=tank::EMPTY) break;
}
}
for (int a=0;a<6;++a){
if (base_hit_arr[seat][a]) push(OFF_P_BULLET + a);
if (base_hit_arr[opp][a]) push(OFF_P_BULLET + 6 + a);
}
push(OFF_P_BULLET + 12 + std::min(5,bcnt[seat]));
push(OFF_P_BULLET + 18 + std::min(5,bcnt[opp]));
for (int pd=0;pd<4;++pd){
const int wd=pdir(pd);
const int bkt=dm.base_line_bkt[seat][wd];
if (bkt==0) push(OFF_P_BULLET + 56 + pd * 2);
else if (bkt==1) push(OFF_P_BULLET + 56 + pd * 2 + 1);
}
int min_atk_my=7;
int n_siege_my=0;
const uint8_t opp_base=uint8_t(tank::BASE0 + opp);
for (int type=0;type<3;++type){
const int k=seat * 3 + type;
const tank::Tank& t=s.tank[k];
const int tb=OFF_P_MYTANK + type * 304;
const int pos=t.alive?t.pos:s.spawn[k];
const int st_idx=(t.alive&&t.level>=2&&s.P.level2_steel)?1:0;
const uint16_t* atk_m=dm.atk[opp][st_idx];
const uint16_t* def_m=dm.atk[seat][0];
const int raw_atk=atk_m[pos];
const int eta_atk=std::min(15,(type==tank::FAST?(raw_atk * 5 / 16):(raw_atk / 2)) +
(t.alive?0:tank::respawn_in(s,k)));
const int raw_def=def_m[pos];
const int eta_def=std::min(11,(type==tank::FAST?(raw_def * 5 / 16):(raw_def / 2)) +
(t.alive?0:tank::respawn_in(s,k)));
int best_sup=-1,best_sup_raw=500;
if (t.level<s.P.max_level&&eff_stars){
for (int sp=0;sp<s.n_supply&&sp<3;++sp){
if (!((eff_stars>>sp)&1)) continue;
if (dm.sup[sp][pos]<best_sup_raw){
best_sup_raw=dm.sup[sp][pos];
best_sup=sp;
}
}
}
const int eta_star=(best_sup>=0)
? std::min(11,(type==tank::FAST?(best_sup_raw * 5 / 16):(best_sup_raw / 2)))
: 11;
if (eta_atk<min_atk_my) min_atk_my=eta_atk;
const int spfa_b=tb + 94;
push(spfa_b + eta_atk);
push(spfa_b + 16 + eta_def);
push(spfa_b + 28 + eta_star);
const int sb=tb + 246;
if (!t.alive){
push(sb + 0);
push(sb + 10 + std::clamp(tank::respawn_in(s,k),0,3));
continue;
}
for (int pd=0;pd<4;++pd){
const int nb=pos + tank::DIR_DELTA[pdir(pd)];
if (atk_m[nb]<raw_atk) push(spfa_b + 40 + pd * 3 + 0);
if (def_m[nb]<raw_def) push(spfa_b + 40 + pd * 3 + 1);
if (best_sup>=0&&dm.sup[best_sup][nb]<best_sup_raw) push(spfa_b + 40 + pd * 3 + 2);
}
const int wtx=tank::cell_x(pos);
const int wty=tank::cell_y(pos);
const int ptx=px(wtx);
const int pty=py(wty);
if (ptx>=0&&ptx<15&&pty>=0&&pty<15){
push(tb + (pty / 2) * 8 + (ptx / 2));
push(tb + 64 + ptx);
push(tb + 79 + pty);
}
const int ego_b=tb + 146;
const int sgn_xy=(seat==0)?1:-1;
for (int pdy=-2;pdy<=2;++pdy){
for (int pdx=-2;pdx<=2;++pdx){
if (pdx==0&&pdy==0) continue;
const int wx=wtx + pdx * sgn_xy;
const int wy=wty + pdy * sgn_xy;
const int cell_idx=(pdy + 2) * 5 + (pdx + 2);
if (wx<0||wx>=15||wy<0||wy>=15){
push(ego_b + cell_idx * 4 + 1);
continue;
}
const int cc=tank::cell_of(wx,wy);
const uint8_t g=s.grid[cc];
if (g==tank::BRICK) push(ego_b + cell_idx * 4 + 0);
else if (g!=tank::EMPTY) push(ego_b + cell_idx * 4 + 1);
if (occ[cc]>=0&&occ[cc] / 3!=seat) push(ego_b + cell_idx * 4 + 2);
if (bmask[cc]!=0) push(ego_b + cell_idx * 4 + 3);
}
}
push(sb + std::clamp(int(t.hp),1,6));
push(sb + 7 + std::clamp(int(t.level),0,2));
push(sb + 14 + std::clamp(tank::reload_left(s,k),0,3));
push(sb + 18 + std::clamp(tank::bullets_out(s,k),0,2));
if (tank::can_fire(s,k)) push(sb + 21);
if (best_sup>=0&&best_sup_raw<=2) push(sb + 23);
bool clear_enemy_base=false;
for (int pd=0;pd<4;++pd){
const int wd=pdir(pd);
const int rb=tb + 270 + pd * 8;
const int step_c=pos + tank::DIR_DELTA[wd];
const uint8_t g1=s.grid[step_c];
if (g1==tank::EMPTY&&occ[step_c]<0) push(rb + 0);
else if (g1==tank::BRICK) push(rb + 1);
int bricks=0;
bool got_ebase0=false,got_ebase1=false,got_enear=false,got_emid=false;
bool got_ally=false,got_inc=false;
int c=pos;
const uint8_t opp_bbit=uint8_t(1u<<(wd^1));
for (int dist=1;dist<=8;++dist){
c+=tank::DIR_DELTA[wd];
const uint8_t g=s.grid[c];
if (g==tank::WATER){
if (bricks==0&&dist<=4&&(bmask[c]&opp_bbit)) got_inc=true;
continue;
}
if (g==tank::BRICK){++bricks;continue;}
if (g==opp_base){
if (bricks==0){got_ebase0=true;clear_enemy_base=true;}
else if (bricks==1&&dist<=6) got_ebase1=true;
break;
}
if (g!=tank::EMPTY) break;
if (bricks==0){
if (dist<=4&&(bmask[c]&opp_bbit)) got_inc=true;
const int8_t o=occ[c];
if (o>=0){
if (o / 3!=seat){
if (dist<=2) got_enear=true;
else if (dist<=6) got_emid=true;
}else if (dist<=4){
got_ally=true;
}
break;
}
}
}
if (got_ebase0) push(rb + 2);
if (got_ebase1) push(rb + 3);
if (got_enear) push(rb + 4);
if (got_emid) push(rb + 5);
if (got_ally) push(rb + 6);
if (got_inc) push(rb + 7);
}
if (clear_enemy_base){
push(sb + 22);
++n_siege_my;
}
}
push(OFF_P_GLOBAL + 110 + std::min(7,min_atk_my));
push(OFF_P_GLOBAL + 118 + std::min(3,n_siege_my));
bool opp_clear_my_base[3]={false,false,false};
const int my_bp=s.base_pos[seat];
for (int etype=0;etype<3;++etype){
const int ek=opp * 3 + etype;
const tank::Tank& et=s.tank[ek];
const int eb=OFF_P_OPPTANK + etype * 64;
if (!et.alive) continue;
push(eb + 54);
const int epos=et.pos;
const int wex=tank::cell_x(epos),wey=tank::cell_y(epos);
const int pex=px(wex),pey=py(wey);
if (pex>=0&&pex<15&&pey>=0&&pey<15){
push(eb + (pey / 4) * 4 + (pex / 4));
push(eb + 16 + pex);
push(eb + 31 + pey);
}
const int st_idx=(et.level>=2&&s.P.level2_steel)?1:0;
const int raw_e_atk=dm.atk[seat][st_idx][epos];
const int eta_e_atk=std::min(7,(etype==tank::FAST?(raw_e_atk * 5 / 16):(raw_e_atk / 2)));
push(eb + 46 + eta_e_atk);
push(eb + 55 + std::clamp(int(et.hp) - 1,0,2));
push(eb + 58 + std::clamp(int(et.level),0,2));
if (tank::can_fire(s,ek)) push(eb + 61);
bool clear_my_base=false;
int bdir=-1;
if (wex==tank::cell_x(my_bp)) bdir=(epos<my_bp)?tank::DOWN:tank::UP;
else if (wey==tank::cell_y(my_bp)) bdir=(epos<my_bp)?tank::RIGHT:tank::LEFT;
if (bdir>=0){
clear_my_base=true;
for (int u=epos + tank::DIR_DELTA[bdir];u!=my_bp;u+=tank::DIR_DELTA[bdir]){
if (s.grid[u]!=tank::EMPTY&&s.grid[u]!=tank::WATER){clear_my_base=false;break;}
}
}
opp_clear_my_base[etype]=clear_my_base;
if (clear_my_base){
push(eb + 62);
if (s.base_hp[seat]<=s.base_hp[opp]) push(eb + 63);
}
}
for (int mt=0;mt<3;++mt){
const int mk=seat * 3 + mt;
const tank::Tank& myt=s.tank[mk];
if (!myt.alive) continue;
const int mp=myt.pos;
const int wmx=tank::cell_x(mp),wmy=tank::cell_y(mp);
const bool m_fire=tank::can_fire(s,mk);
for (int et=0;et<3;++et){
const int ek=opp * 3 + et;
const tank::Tank& etnk=s.tank[ek];
if (!etnk.alive) continue;
const int ep=etnk.pos;
const int wex=tank::cell_x(ep),wey=tank::cell_y(ep);
const int md=std::abs(wmx - wex) + std::abs(wmy - wey);
if (md>8&&!opp_clear_my_base[et]) continue;
const int pb=OFF_P_DUEL + (mt * 3 + et) * 12;
if (md<=2) push(pb + 0);
else if (md<=4) push(pb + 1);
else if (md<=6) push(pb + 2);
bool clear_los=false,brick1_los=false;
if ((wmx==wex||wmy==wey)&&md<=8){
const int d=(wmx==wex)?((mp<ep)?tank::DOWN:tank::UP):((mp<ep)?tank::RIGHT:tank::LEFT);
const int dd=tank::DIR_DELTA[d];
int br=0;
bool blk=false;
for (int u=mp + dd;u!=ep;u+=dd){
const uint8_t g=s.grid[u];
if (g==tank::BRICK){if (++br>1){blk=true;break;}}
else if (g!=tank::EMPTY&&g!=tank::WATER){blk=true;break;}
else if (occ[u]>=0){blk=true;break;}
}
if (!blk){
if (br==0) clear_los=true;
else if (br==1&&md<=6) brick1_los=true;
}
}
if (clear_los){
push(pb + 3);
if (m_fire) push(pb + 5);
if (tank::can_fire(s,ek)) push(pb + 6);
}else if (brick1_los){
push(pb + 4);
}
if (clear_los||md<=3){
if (myt.hp>etnk.hp) push(pb + 7);
else if (etnk.hp>myt.hp) push(pb + 8);
}
if (et==tank::FAST&&md<=4) push(pb + 9);
if (opp_clear_my_base[et]){
if (md<=4) push(pb + 10);
else if (md<=7) push(pb + 11);
}
}
}
return n;
}
struct RootSiegeBfs{
int16_t target_pos[6]={tank::NO_CELL,tank::NO_CELL,tank::NO_CELL,
tank::NO_CELL,tank::NO_CELL,tank::NO_CELL};
uint8_t dist[6][tank::CELLS];
void build(const tank::State& s,const DistMaps& dm){
for (int e=0;e<6;++e){
target_pos[e]=tank::NO_CELL;
if (!s.tank[e].alive) continue;
const int eside=e / 3;
const int etype=e % 3;
const int st_idx=(s.tank[e].level>=2&&s.P.level2_steel)?1:0;
const float ae=(etype==tank::FAST)?(dm.atk[1 - eside][st_idx][s.tank[e].pos] * 0.3125f)
: (dm.atk[1 - eside][st_idx][s.tank[e].pos] * 0.5f);
if (ae>3.5f) continue;
const int ep=s.tank[e].pos;
target_pos[e]=int16_t(ep);
uint8_t* d=dist[e];
std::memset(d,255,tank::CELLS);
int q[512];
int head=0,tail=0;
d[ep]=0;
q[tail++&511]=ep;
for (int dir=0;dir<4;++dir){
const int dd=tank::DIR_DELTA[dir];
int bricks=0;
for (int u=ep + dd,step=1;step<=8;u+=dd,++step){
const uint8_t g=s.grid[u];
if (g==tank::OUTSIDE||g==tank::STEEL||g==tank::BASE0||g==tank::BASE1) break;
if (g==tank::BRICK){
if (++bricks>1) break;
continue;
}
if (g==tank::EMPTY){
const uint8_t nd=uint8_t(bricks==0?0:2);
if (nd<d[u]){
d[u]=nd;
q[tail++&511]=u;
}
}
}
}
while (head!=tail){
const int u=q[head++&511];
const int du=d[u];
if (du>=24) continue;
for (int dir=0;dir<4;++dir){
const int v=u + tank::DIR_DELTA[dir];
const uint8_t g=s.grid[v];
if (g!=tank::EMPTY&&g!=tank::BRICK) continue;
const int w=(g==tank::EMPTY)?1:3;
if (du + w<int(d[v])){
d[v]=uint8_t(du + w);
q[tail++&511]=v;
}
}
}
}
}
};
inline float fast_tac_eval(const tank::State& s,const DistMaps& dm,const RootSiegeBfs* siege=nullptr){
if (s.done) return s.winner<0?0.0f:(s.winner==0?100.0f:-100.0f);
const int rem=std::max(0,s.P.max_turns - s.turn);
const bool tied_hp=(s.base_hp[0]==s.base_hp[1]);
const float kill_w=(rem<=20&&tied_hp)?0.25f:0.04f;
float score=float(s.base_hp[0] - s.base_hp[1]) + kill_w * float(s.kills[0] - s.kills[1]);
if (rem<=20&&tied_hp&&s.kills[0]==s.kills[1])
score+=0.02f * float(s.stars_eaten[0] - s.stars_eaten[1]);
if (s.P.base_regen==0&&s.P.base_hit_cap>0){
const int max_swing=rem * s.P.base_hit_cap;
const int diff=int(s.base_hp[0]) - int(s.base_hp[1]);
if (diff>max_swing) score+=25.0f;
else if (-diff>max_swing) score-=25.0f;
}
int8_t occ[tank::CELLS];
std::memset(occ,-1,sizeof(occ));
bool ready[6]={},close[6]={},ally_blk[6]={};
float atk_a[6]={20.f,20.f,20.f,20.f,20.f,20.f};
float t_rate[6]={};
for (int i=0;i<6;++i)
if (s.tank[i].alive) occ[s.tank[i].pos]=int8_t(i);
int next_star=s.P.supply_first;
if (s.turn>=next_star)
next_star+=((s.turn - s.P.supply_first) / s.P.supply_period + 1) * s.P.supply_period;
const bool star_soon=(next_star - s.turn<=6);
const uint8_t eff_stars=star_soon?uint8_t((1u<<s.n_supply) - 1u):s.star_mask;
bool side_has_close[2]={false,false};
for (int i=0;i<6;++i){
const tank::Tank& t=s.tank[i];
const int side=i / 3;
const int type=i % 3;
if (!t.alive){
score-=((side==0)?1.0f:-1.0f) * float(tank::respawn_in(s,i)) * 0.20f;
continue;
}
const int p=t.pos;
ready[i]=tank::can_fire(s,i);
const int st_idx=(t.level>=2&&s.P.level2_steel)?1:0;
const uint16_t raw_a=dm.atk[1 - side][st_idx][p];
float a=std::min(20.0f,(type==tank::FAST?(raw_a * 0.3125f):(raw_a * 0.5f)));
bool ally_blocked=false;
const int tgt=s.base_pos[1 - side];
int bdir=-1;
if (tank::cell_x(p)==tank::cell_x(tgt)) bdir=(p<tgt)?tank::DOWN:tank::UP;
else if (tank::cell_y(p)==tank::cell_y(tgt)) bdir=(p<tgt)?tank::RIGHT:tank::LEFT;
if (bdir>=0){
const int bd=tank::DIR_DELTA[bdir];
int wall_cnt=0;
bool steel_hit=false;
bool ally_hit=false;
for (int u=p + bd;u!=tgt;u+=bd){
const uint8_t g=s.grid[u];
if (g==tank::STEEL||(g!=tank::EMPTY&&g!=tank::WATER&&g!=tank::BRICK)){
steel_hit=true;
break;
}
if (g==tank::BRICK) ++wall_cnt;
if (occ[u]>=0&&occ[u] / 3==side) ally_hit=true;
}
if (!steel_hit&&wall_cnt==0){
a=0.0f;
ally_blocked=ally_hit;
}else if (a<0.6f){
ally_blocked=true;
}
}
atk_a[i]=a;
ally_blk[i]=ally_blocked;
close[i]=(a<0.6f)&&!ally_blocked;
if (close[i]) side_has_close[side]=true;
t_rate[i]=(type==tank::FIRE||t.level>0)?1.0f:0.58f;
}
int primary_atk[2]={-1,-1};
for (int side=0;side<2;++side){
const float sgn=(side==0)?1.0f:-1.0f;
int ord[3]={side * 3,side * 3 + 1,side * 3 + 2};
auto key_of=[&](int id) -> float{return s.tank[id].alive?(atk_a[id] + (ally_blk[id]?0.5f:0.0f)):99.0f;};
if (key_of(ord[1])<key_of(ord[0])) std::swap(ord[0],ord[1]);
if (key_of(ord[2])<key_of(ord[1])) std::swap(ord[1],ord[2]);
if (key_of(ord[1])<key_of(ord[0])) std::swap(ord[0],ord[1]);
if (s.tank[ord[0]].alive) primary_atk[side]=ord[0];
const bool need_def_release=side_has_close[side]&&side_has_close[1 - side]&&(s.base_hp[side]<=s.base_hp[1 - side]);
for (int rk=0;rk<3;++rk){
const int i=ord[rk];
const tank::Tank& t=s.tank[i];
if (!t.alive) continue;
const int p=t.pos;
const int type=i % 3;
const float a=atk_a[i];
const float rate=t_rate[i];
float atk_w=1.0f;
if (need_def_release){
if (rk==1) atk_w=0.65f;
else if (rk==2) atk_w=0.30f;
}
float v=1.15f + 0.55f * float(t.hp - 1) + 0.65f * float(t.level);
if (ally_blk[i]) v-=0.22f;
v+=atk_w * (2.2f - 0.18f * a + rate * std::max(0.0f,3.0f - a) * 0.24f);
if (close[i]) v+=atk_w * ((ready[i]?0.52f:0.08f) + 0.35f * rate);
if (ready[i]) v+=0.06f;
if (t.level<s.P.max_level&&eff_stars&&a>=1.5f){
int best_s=500;
for (int sp=0;sp<s.n_supply&&sp<3;++sp)
if (((eff_stars>>sp)&1)&&dm.sup[sp][p]<best_s) best_s=dm.sup[sp][p];
const float sd=(type==tank::FAST?best_s * 0.3125f:best_s * 0.5f);
if (sd<6.0f) v+=(6.0f - sd) * (t.level==0?0.19f:0.08f);
}
for (int j=0;j<6;++j){
if (!s.tank[j].alive&&s.spawn[j]==p){
const float ri=float(tank::respawn_in(s,j));
v-=(j / 3!=side?0.45f:0.22f) / ri;
}
}
score+=v * sgn;
}
}
for (int side=0;side<2;++side){
const float sgn=(side==0)?1.0f:-1.0f;
const int hp_diff=int(s.base_hp[side]) - int(s.base_hp[1 - side]);
for (int e=(1 - side) * 3;e<(1 - side) * 3 + 3;++e){
if (!s.tank[e].alive||!close[e]) continue;
float urg=0.70f;
if (hp_diff<0||!side_has_close[side]) urg=1.65f;
else if (hp_diff==0) urg=1.15f;
const int ep=s.tank[e].pos;
const int ex=tank::cell_x(ep),ey=tank::cell_y(ep);
const bool have_bfs=(siege!=nullptr&&siege->target_pos[e]!=tank::NO_CELL &&
(std::abs(tank::cell_x(siege->target_pos[e]) - ex) +
std::abs(tank::cell_y(siege->target_pos[e]) - ey))<=1);
float best_d=18.0f;
for (int i=side * 3;i<side * 3 + 3;++i){
if (!s.tank[i].alive) continue;
const float role_pen=(i==primary_atk[side]&&close[i])?2.5f:0.0f;
const int ip=s.tank[i].pos;
float d_raw=(have_bfs&&siege->dist[e][ip]<200)
? float(siege->dist[e][ip])
: float(std::abs(tank::cell_x(ip) - ex) + std::abs(tank::cell_y(ip) - ey));
const float eff_d=((i % 3==tank::FAST)?d_raw * 0.65f:d_raw) + role_pen;
if (eff_d<best_d) best_d=eff_d;
}
score-=sgn * urg * 0.32f;
if (best_d<14.0f) score+=sgn * urg * (14.0f - best_d) * 0.048f;
}
}
for (int i=0;i<3;++i){
if (!s.tank[i].alive) continue;
for (int j=3;j<6;++j){
if (!s.tank[j].alive) continue;
const int p=s.tank[i].pos,q=s.tank[j].pos;
int dir=-1;
if (tank::cell_x(p)==tank::cell_x(q)) dir=(p<q)?tank::DOWN:tank::UP;
else if (tank::cell_y(p)==tank::cell_y(q)) dir=(p<q)?tank::RIGHT:tank::LEFT;
if (dir<0) continue;
const int d=std::abs(tank::cell_x(p) - tank::cell_x(q)) + std::abs(tank::cell_y(p) - tank::cell_y(q));
if (d>4) continue;
bool clear=true;
for (int u=p + tank::DIR_DELTA[dir];u!=q;u+=tank::DIR_DELTA[dir]){
if ((s.grid[u]!=tank::EMPTY&&s.grid[u]!=tank::WATER)||occ[u]>=0){clear=false;break;}
}
if (!clear) continue;
const float f=(d<=2)?1.0f:0.35f;
if (ready[i]) score+=f * ((ready[j]?0.08f:0.32f) + (close[j]?0.45f:0.0f));
if (ready[j]) score-=f * ((ready[i]?0.08f:0.32f) + (close[i]?0.45f:0.0f));
}
}
float base_best[2][12]={},base_extra[2][12]={};
for (int k=0;k<s.n_bullets;++k){
const auto& b=s.bullet[k];
const int owner_seat=b.owner / 3;
const int delta=tank::DIR_DELTA[b.dir];
for (int p=b.pos + delta,d=1;d<=16;p+=delta,++d){
const uint8_t g=s.grid[p];
if (g==tank::WATER) continue;
if (g!=tank::EMPTY){
if (g==tank::BASE0||g==tank::BASE1){
const int ts=g - tank::BASE0;
const float bv=(d<=2)?0.78f:0.45f;
if (ts==owner_seat){
score+=(ts==0?-bv:bv);
}else{
const int arr=std::min(11,(d + 1) / 2);
if (bv>base_best[ts][arr]){
base_extra[ts][arr]+=base_best[ts][arr] * 0.20f;
base_best[ts][arr]=bv;
}else{
base_extra[ts][arr]+=bv * 0.20f;
}
}
}
break;
}
const int8_t j=occ[p];
if (j>=0){
const float danger=(ready[j]?0.19f:0.43f) + (close[j]?0.34f:0.0f);
score-=(j<3?1.0f:-1.0f) * danger * (d<=2?1.0f:0.23f);
break;
}
}
}
for (int arr=0;arr<12;++arr){
score+=(base_best[1][arr] + base_extra[1][arr]);
score-=(base_best[0][arr] + base_extra[0][arr]);
}
return score;
}
struct NnueNet{
static constexpr int N_POL_PAD=80;
alignas(32) int8_t W1[N_PERSP * H_P]={};
int8_t W2_self[H_P * H2]={};
int8_t W2_opp[H_P * H2]={};
int8_t Wpol[H2 * N_POL_SEAT]={};
alignas(32) float W2f_self[H_P * H2]={};
alignas(32) float W2f_opp[H_P * H2]={};
alignas(32) float Wpolf[H2 * N_POL_PAD]={};
alignas(32) float b1[H_P]={};
alignas(32) float b2[H2]={};
alignas(32) float wval[H2]={};
alignas(32) float bpol[N_POL_PAD]={};
float s1=1.0f;
float s2=1.0f;
float spol=1.0f;
bool loaded=false;
bool use_avx2=false;
static void decode_b85(const char* src,uint8_t* dst,size_t nbytes){
static int8_t lut[128];
static bool init=false;
if (!init){
std::memset(lut,-1,sizeof(lut));
static constexpr char ALPH[86] =
"0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz!#$%&()*+-;<=>.@^_`{|}~";
for (int i=0;i<85;++i) lut[uint8_t(ALPH[i])]=int8_t(i);
init=true;
}
size_t out=0;
uint32_t acc=0;
int cnt=0;
for (const char* p=src;*p&&out<nbytes;++p){
const uint8_t ch=uint8_t(*p);
if (ch>=128||lut[ch]<0) continue;
acc=acc * 85u + uint32_t(lut[ch]);
if (++cnt==5){
for (int k=3;k>=0&&out<nbytes;--k)
dst[out++]=uint8_t((acc>>(k * 8))&0xFFu);
acc=0;
cnt=0;
}
}
if (cnt>1&&out<nbytes){
for (int k=cnt;k<5;++k) acc=acc * 85u + 84u;
for (int k=3;k>=4 - (cnt - 1)&&out<nbytes;--k)
dst[out++]=uint8_t((acc>>(k * 8))&0xFFu);
}
}
void load_from_blob(const uint8_t* blob){
size_t off=0;
auto rd=[&](void* dst,size_t bytes){
std::memcpy(dst,blob + off,bytes);
off+=bytes;
};
rd(&s1,sizeof(float));
rd(&s2,sizeof(float));
rd(&spol,sizeof(float));
rd(b1,sizeof(b1));
rd(b2,sizeof(b2));
rd(wval,sizeof(wval));
std::memset(bpol,0,sizeof(bpol));
rd(bpol,N_POL_SEAT * sizeof(float));
rd(W1,sizeof(W1));
rd(W2_self,sizeof(W2_self));
rd(W2_opp,sizeof(W2_opp));
rd(Wpol,sizeof(Wpol));
for (int i=0;i<H_P * H2;++i){
W2f_self[i]=float(W2_self[i]) * s2;
W2f_opp[i]=float(W2_opp[i]) * s2;
}
std::memset(Wpolf,0,sizeof(Wpolf));
for (int i=0;i<H2;++i){
for (int o=0;o<N_POL_SEAT;++o)
Wpolf[i * N_POL_PAD + o]=float(Wpol[i * N_POL_SEAT + o]) * spol;
}
#if V3_HAS_AVX2_DISPATCH
use_avx2 = (__builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma"));
#else
use_avx2=false;
#endif
loaded=true;
}
#if V3_HAS_AVX2_DISPATCH
__attribute__((target("avx2,fma")))
float forward_avx2(const uint16_t* f0,int n0,const uint16_t* f1,int n1,
float out_pol[6][25],bool need_pol) const{
__m256i a0_0=_mm256_setzero_si256(),a0_1=_mm256_setzero_si256(),a0_2=_mm256_setzero_si256();
__m256i a0_3=_mm256_setzero_si256(),a0_4=_mm256_setzero_si256(),a0_5=_mm256_setzero_si256();
for (int i=0;i<n0;++i){
const int8_t* w=W1 + size_t(f0[i]) * H_P;
a0_0=_mm256_add_epi16(a0_0,_mm256_cvtepi8_epi16(_mm_loadu_si128(reinterpret_cast<const __m128i*>(w + 0))));
a0_1=_mm256_add_epi16(a0_1,_mm256_cvtepi8_epi16(_mm_loadu_si128(reinterpret_cast<const __m128i*>(w + 16))));
a0_2=_mm256_add_epi16(a0_2,_mm256_cvtepi8_epi16(_mm_loadu_si128(reinterpret_cast<const __m128i*>(w + 32))));
a0_3=_mm256_add_epi16(a0_3,_mm256_cvtepi8_epi16(_mm_loadu_si128(reinterpret_cast<const __m128i*>(w + 48))));
a0_4=_mm256_add_epi16(a0_4,_mm256_cvtepi8_epi16(_mm_loadu_si128(reinterpret_cast<const __m128i*>(w + 64))));
a0_5=_mm256_add_epi16(a0_5,_mm256_cvtepi8_epi16(_mm_loadu_si128(reinterpret_cast<const __m128i*>(w + 80))));
}
__m256i a1_0v=_mm256_setzero_si256(),a1_1v=_mm256_setzero_si256(),a1_2v=_mm256_setzero_si256();
__m256i a1_3v=_mm256_setzero_si256(),a1_4v=_mm256_setzero_si256(),a1_5v=_mm256_setzero_si256();
for (int i=0;i<n1;++i){
const int8_t* w=W1 + size_t(f1[i]) * H_P;
a1_0v=_mm256_add_epi16(a1_0v,_mm256_cvtepi8_epi16(_mm_loadu_si128(reinterpret_cast<const __m128i*>(w + 0))));
a1_1v=_mm256_add_epi16(a1_1v,_mm256_cvtepi8_epi16(_mm_loadu_si128(reinterpret_cast<const __m128i*>(w + 16))));
a1_2v=_mm256_add_epi16(a1_2v,_mm256_cvtepi8_epi16(_mm_loadu_si128(reinterpret_cast<const __m128i*>(w + 32))));
a1_3v=_mm256_add_epi16(a1_3v,_mm256_cvtepi8_epi16(_mm_loadu_si128(reinterpret_cast<const __m128i*>(w + 48))));
a1_4v=_mm256_add_epi16(a1_4v,_mm256_cvtepi8_epi16(_mm_loadu_si128(reinterpret_cast<const __m128i*>(w + 64))));
a1_5v=_mm256_add_epi16(a1_5v,_mm256_cvtepi8_epi16(_mm_loadu_si128(reinterpret_cast<const __m128i*>(w + 80))));
}
alignas(32) float a1_0[H_P],a1_1[H_P];
const __m256 vs1=_mm256_set1_ps(s1);
const __m256 vzero=_mm256_setzero_ps();
const __m256 vfour=_mm256_set1_ps(4.0f);
#define V3_UNPACK_ACT(vreg, off, dst) do { \
__m128i lo_ = _mm256_castsi256_si128(vreg); \
__m128i hi_ = _mm256_extracti128_si256(vreg, 1); \
__m256 flo_ = _mm256_fmadd_ps(_mm256_cvtepi32_ps(_mm256_cvtepi16_epi32(lo_)), vs1, _mm256_load_ps(b1 + (off))); \
__m256 fhi_ = _mm256_fmadd_ps(_mm256_cvtepi32_ps(_mm256_cvtepi16_epi32(hi_)), vs1, _mm256_load_ps(b1 + (off) + 8)); \
_mm256_store_ps((dst) + (off), _mm256_min_ps(vfour, _mm256_max_ps(vzero, flo_))); \
_mm256_store_ps((dst) + (off) + 8, _mm256_min_ps(vfour, _mm256_max_ps(vzero, fhi_))); \
}while (0)
V3_UNPACK_ACT(a0_0,0,a1_0);V3_UNPACK_ACT(a0_1,16,a1_0);V3_UNPACK_ACT(a0_2,32,a1_0);
V3_UNPACK_ACT(a0_3,48,a1_0);V3_UNPACK_ACT(a0_4,64,a1_0);V3_UNPACK_ACT(a0_5,80,a1_0);
V3_UNPACK_ACT(a1_0v,0,a1_1);V3_UNPACK_ACT(a1_1v,16,a1_1);V3_UNPACK_ACT(a1_2v,32,a1_1);
V3_UNPACK_ACT(a1_3v,48,a1_1);V3_UNPACK_ACT(a1_4v,64,a1_1);V3_UNPACK_ACT(a1_5v,80,a1_1);
#undef V3_UNPACK_ACT
static constexpr int H2_V=H2 / 8;
__m256 z0[H2_V],z1[H2_V];
for (int k=0;k<H2_V;++k){
z0[k]=_mm256_load_ps(b2 + k * 8);
z1[k]=z0[k];
}
for (int i=0;i<H_P;++i){
const float x0=a1_0[i],x1=a1_1[i];
if (x0==0.0f&&x1==0.0f) continue;
const float* ws=W2f_self + size_t(i) * H2;
const float* wo=W2f_opp + size_t(i) * H2;
if (x0!=0.0f&&x1!=0.0f){
const __m256 vx0=_mm256_set1_ps(x0),vx1=_mm256_set1_ps(x1);
for (int k=0;k<H2_V;++k){
const __m256 sw=_mm256_load_ps(ws + k * 8);
const __m256 ow=_mm256_load_ps(wo + k * 8);
z0[k]=_mm256_fmadd_ps(vx0,sw,_mm256_fmadd_ps(vx1,ow,z0[k]));
z1[k]=_mm256_fmadd_ps(vx1,sw,_mm256_fmadd_ps(vx0,ow,z1[k]));
}
}else if (x0!=0.0f){
const __m256 vx0=_mm256_set1_ps(x0);
for (int k=0;k<H2_V;++k){
z0[k]=_mm256_fmadd_ps(vx0,_mm256_load_ps(ws + k * 8),z0[k]);
z1[k]=_mm256_fmadd_ps(vx0,_mm256_load_ps(wo + k * 8),z1[k]);
}
}else{
const __m256 vx1=_mm256_set1_ps(x1);
for (int k=0;k<H2_V;++k){
z0[k]=_mm256_fmadd_ps(vx1,_mm256_load_ps(wo + k * 8),z0[k]);
z1[k]=_mm256_fmadd_ps(vx1,_mm256_load_ps(ws + k * 8),z1[k]);
}
}
}
alignas(32) float a2_0[H2],a2_1[H2];
__m256 vsum=_mm256_setzero_ps();
for (int k=0;k<H2_V;++k){
const __m256 u0=_mm256_min_ps(vfour,_mm256_max_ps(vzero,z0[k]));
const __m256 u1=_mm256_min_ps(vfour,_mm256_max_ps(vzero,z1[k]));
_mm256_store_ps(a2_0 + k * 8,u0);
_mm256_store_ps(a2_1 + k * 8,u1);
vsum=_mm256_fmadd_ps(_mm256_sub_ps(u0,u1),_mm256_load_ps(wval + k * 8),vsum);
}
alignas(32) float vbuf[8];
_mm256_store_ps(vbuf,vsum);
const float v=(vbuf[0] + vbuf[1]) + (vbuf[2] + vbuf[3]) + (vbuf[4] + vbuf[5]) + (vbuf[6] + vbuf[7]);
if (need_pol&&out_pol!=nullptr){
__m256 p0[10],p1[10];
for (int k=0;k<10;++k){
p0[k]=_mm256_load_ps(bpol + k * 8);
p1[k]=p0[k];
}
for (int i=0;i<H2;++i){
const float x0=a2_0[i],x1=a2_1[i];
if (x0==0.0f&&x1==0.0f) continue;
const float* w=Wpolf + size_t(i) * N_POL_PAD;
if (x0!=0.0f&&x1!=0.0f){
const __m256 vx0=_mm256_set1_ps(x0),vx1=_mm256_set1_ps(x1);
for (int k=0;k<10;++k){
const __m256 wv=_mm256_load_ps(w + k * 8);
p0[k]=_mm256_fmadd_ps(vx0,wv,p0[k]);
p1[k]=_mm256_fmadd_ps(vx1,wv,p1[k]);
}
}else if (x0!=0.0f){
const __m256 vx0=_mm256_set1_ps(x0);
for (int k=0;k<10;++k) p0[k]=_mm256_fmadd_ps(vx0,_mm256_load_ps(w + k * 8),p0[k]);
}else{
const __m256 vx1=_mm256_set1_ps(x1);
for (int k=0;k<10;++k) p1[k]=_mm256_fmadd_ps(vx1,_mm256_load_ps(w + k * 8),p1[k]);
}
}
alignas(32) float o0[N_POL_PAD],o1[N_POL_PAD];
for (int k=0;k<10;++k){
_mm256_store_ps(o0 + k * 8,p0[k]);
_mm256_store_ps(o1 + k * 8,p1[k]);
}
for (int t=0;t<3;++t){
for (int c=0;c<25;++c){
out_pol[t][c]=o0[t * 25 + c];
out_pol[3 + t][rot180_cmd(tank::Cmd(c))]=o1[t * 25 + c];
}
}
}
return std::tanh(v);
}
#endif
float forward_dm(const tank::State& s,const DistMaps& dm,float out_pol[6][25],bool need_pol) const{
uint16_t f0[MAX_PERSP_FEAT],f1[MAX_PERSP_FEAT];
const int n0=encode_persp_with_dm(s,dm,0,f0);
const int n1=encode_persp_with_dm(s,dm,1,f1);
#if V3_HAS_AVX2_DISPATCH
if (use_avx2&&n0<=250&&n1<=250){
return forward_avx2(f0,n0,f1,n1,out_pol,need_pol);
}
#endif
int32_t acc0[H_P]={},acc1[H_P]={};
for (int i=0;i<n0;++i){
const int8_t* w=W1 + size_t(f0[i]) * H_P;
for (int h=0;h<H_P;++h) acc0[h]+=w[h];
}
for (int i=0;i<n1;++i){
const int8_t* w=W1 + size_t(f1[i]) * H_P;
for (int h=0;h<H_P;++h) acc1[h]+=w[h];
}
float a1_0[H_P],a1_1[H_P];
for (int h=0;h<H_P;++h){
const float z0=float(acc0[h]) * s1 + b1[h];
const float z1=float(acc1[h]) * s1 + b1[h];
a1_0[h]=z0>0.0f?(z0<4.0f?z0:4.0f):0.0f;
a1_1[h]=z1>0.0f?(z1<4.0f?z1:4.0f):0.0f;
}
float z2_0[H2],z2_1[H2];
for (int j=0;j<H2;++j){z2_0[j]=b2[j];z2_1[j]=b2[j];}
for (int i=0;i<H_P;++i){
const float x0=a1_0[i];
const float x1=a1_1[i];
const float* ws=W2f_self + size_t(i) * H2;
const float* wo=W2f_opp + size_t(i) * H2;
if (x0!=0.0f&&x1!=0.0f){
for (int j=0;j<H2;++j){
z2_0[j]+=x0 * ws[j] + x1 * wo[j];
z2_1[j]+=x1 * ws[j] + x0 * wo[j];
}
}else if (x0!=0.0f){
for (int j=0;j<H2;++j){
z2_0[j]+=x0 * ws[j];
z2_1[j]+=x0 * wo[j];
}
}else if (x1!=0.0f){
for (int j=0;j<H2;++j){
z2_0[j]+=x1 * wo[j];
z2_1[j]+=x1 * ws[j];
}
}
}
float a2_0[H2],a2_1[H2];
float v=0.0f;
for (int j=0;j<H2;++j){
const float u0=z2_0[j]>0.0f?(z2_0[j]<4.0f?z2_0[j]:4.0f):0.0f;
const float u1=z2_1[j]>0.0f?(z2_1[j]<4.0f?z2_1[j]:4.0f):0.0f;
a2_0[j]=u0;
a2_1[j]=u1;
v+=(u0 - u1) * wval[j];
}
if (need_pol&&out_pol!=nullptr){
float p0[N_POL_SEAT],p1[N_POL_SEAT];
std::memcpy(p0,bpol,sizeof(p0));
std::memcpy(p1,bpol,sizeof(p1));
for (int i=0;i<H2;++i){
const float x0=a2_0[i];
const float x1=a2_1[i];
if (x0==0.0f&&x1==0.0f) continue;
const float* w=Wpolf + size_t(i) * N_POL_PAD;
for (int o=0;o<N_POL_SEAT;++o){
p0[o]+=x0 * w[o];
p1[o]+=x1 * w[o];
}
}
for (int t=0;t<3;++t){
for (int c=0;c<25;++c){
out_pol[t][c]=p0[t * 25 + c];
out_pol[3 + t][rot180_cmd(tank::Cmd(c))]=p1[t * 25 + c];
}
}
}
return std::tanh(v);
}
float forward(const tank::State& s,DistCache& dc,float out_pol[6][25],bool need_pol) const{
return forward_dm(s,dc.get(s),out_pol,need_pol);
}
};
}
#include <cstddef>
namespace v3{
inline constexpr size_t WEIGHT_BLOB_BYTES=162264;
inline constexpr const char* WEIGHT_B85 = R"B85(
*{&Nr4$Hke3mUvT^c5gI7RFyZG@B$m9l5SNs0MC4s#ps>Ro)3boT39fbA5-ra{O.-4Vk.>mlXdzGQOp}d<zjh_>v7hO>G{%c=%L2H#~ejU5X+-hfni7YEzp$Vn`!BC<MDawF3#gBswBJ&D%9SpZL_gy1SOUr+61VNny%7>0cAQoM~J=A0yp7cOJGp>5C%0SB(TcNb9pa=rCM8Hl}twilL)CbIByVQbwsep}llFpg2Ff4}wTM#3IE!oYFZxF)!0R@.i8lfXi(.W9E@OEEj-0t$iOoJJJ9>q>*<#c}+S!{6q&mvkweC)*O^PZX3}&>4IfEzhW{y7+Vg#MYsdJy|E@e!9t)sCY;hdSyjS3>@vSRCs-vslpCEq.Cc@CdiEi_CUX-zL.=r;@+uZRV5TBHjoTPKcL2aVJ^@fYxXFq<(f}kq-sJH*CYcUB2h-#{INqu}`.;Px;1dVE21u|x_{EjH@wu5ig.O$!Gh&)Nq*oO^!|Knx4_+O;c>rZRFA8tG^.MS$cvv(%EU1b*2+c;k_(`WcBm<YcEI.zrGdIe-hx@3!3l{=CsHsA`HT!qGMcdyzA!iXh{rc-XmFS*4{UPYQV}V+`_Pu>P0<ev|sY1FtlpGg5GnI`yhf;;S|D3_R5<MEbovjEw^9Cq8PEYT=pQe#KQ$oQ!Sv{S+>!Bt+0_u6Z&+6#AYA~Wa.DFe7aojOHrI6S>b2XE^3Nw(rzZ|u^i}R#B&i)X*2Z`*wdd<PS4ivP!eejJuR<tlYRNkGu#&glUA3_hkX)L5YKG4CuOy^WO7p*J2H+hdd*^cwO#}!..P5gJf2Zl&Ju>G>U8s~yMzd=sCrJfDEM#hJ{3riWis3X_BxOnzF>;+>ygo8mlK8q&0l^(mig3~fQ;s4FN7ME$fyh2.(+RgzyUE~Qpb>RCug7k|#!bJ5ufJ>^p>|O3Wa^(p;hOB5kXOM.HXG-n7nW7Oqbe}ps`>M9Q%%AVPbCuz`4jhlXm0=e=uBxWIyn2GYKA!QrJLbzf
gR9Ryj3&H2GKMF<oG(#33Hq(QBn;KQj(|SAIkA|#qDSI8Yyf+`uZ@;FF!wmSVb>=-K;&e->wr4Dy#44pxbybB9xBqkiy^GNZ^=bFfUK1};|.9Yd$^-KDUw+`uZR=8JmB5EVa$KK^f~ptmNuWg|GV3|+~QijUyX9TZXSy}H8~x;r+8hvVG@Nq;vPi3Wa#xhq!GM5TTs8f-373^cG+gW+G*K6f*r)Y$oI6lksD<@h#8c<mHo}V_46S<lM@rW!Fw;hZ#%8L4YFFjjgyGHvU({!an=;QBdPwqDD}m>8f9X=p+~(uL2o8LMlY*8<v_bUd{<w-ZG|yCV{cf!;qK48`2EE@r1-8q_GQjJ3.0`y`Ssbo+b1)<JOP9}%V}{s-5uPza8N2fMwmdm^~<ZhD}NQeGCO8FwT4E!+y2(OUE>ZrJcKB|^xPUf5MY.Pq5f.><)r&PkRYMEF#=Y;P00{F$s&inPE<0z8d=~xno*y;qEQ7s`Y{4Nxugs`Z%mfF4rYkFd|aA4qOwCfP@|ALdf|4ws%SAh{j}OV$+kJXA_y`)!+RaP8UL6)eMY3aL0w_JMx^Py8m8jB{6aB3Uz4djT24$n.NG40=Q$=kg!W%MGuu2o9pPBLY#6+}!G9Gy00000000000000000000000000000000000000000000000000000000000000000000000000000000RTi.kl(DqDN++Sb4cIz6z>pd}6bZ_@J;$=V<U4Y^2Qq~`000000000000000000000000000000000000000000000000000000000000000000000000000000000TB4~0S^rZ2lfI82.hiE_XGq2{{jRC4gL7%01NgA2m$*6|M>U<>iPrk_5%a_0|fvA2LS#52l)O13I-4l2LuQA0Rr*~`StY#2L1;F0{;U43jp=<0Q&.0{tWd3_X+&_0tyZY3lIVU{RH{*`~dtD{|fo*2Lk;40tWa30|5l`|Ns5|
1o{9I5B~W9{to~H0t5g23IX~84G0DO{`&;`{ssO3@%H-!2MGrP1N;L30|o#C{t5*F0Sxx>0rwCA{RaOC@Z<~#1PTWJ{R9340}lTO1p@&S1N{K}2.`7X`2qk03I_QJ6!r!L0ul-Z2@L}X2.PN30toQo1Ox{C2nGT2{P_O.1Ox^G0RI91|NjU6{rv|8{0RsH{^tP=`uqF``0W4+5E2Rp`~(O70tg5S4-5Yi1N!d!{}2KH{|f*J4+sMc1@sI52.qxM00sRD0Q&&~5ES|Q4FUxT1`7l73Htg41PJyC_67L<0{j2$4)h2I016BT`t|_-.FQ`j5dr-M+y4AJ{Qd#k{{{*w3kDbX0{H_90RsO7`Va>P4E*>O()JAX2krg*0}BBU{{0325*O1Z1_t*F1ql1<`U.FG0|fa7@CE<`>;MG=0{_PM2m2%c0OSDw|L@-a=JyNx.c.Sw{Phdk0s;XT4G9.t7WEbG_WBqK0tXHIBozV{+~@iI2;24f_7ejN.*j1^{SN63{{{Rf{2l+`0U`z+`1=9)_7DC7{{j;X{{XJ<2mB!Y5$6K<^XK;b^7{h`^YRi52Jsi&{{#*X1Q8ks4+RGI{s9FT2._-J022=y)b9os3)bWA_6`FI.egXW1P%)E4E_2a2M+$w1}Om;{Qda^^A7z5@dpGF_WAwy2K5~l59$a05ZdDQ-R1fS.ce<O`RW_w01O5s1`ZPP8R!Y*{_px0`yC1e0ww@9_1pae57+hX;s*%=^Y{D|4+j9^`1trW1|#<H|26.B{p$kl.GX42@&*n0_W1(o`|uAW59j~`5YqJb@b35l@7oLe^YSL@2L=Bt4h;eT7xEG8`T+wP{v!hV1sMZB.(Pc%{ND2B.*#k<.(+8-APW1`0tNIj3KRP42QmsQ1n30u=^pS9{QwRU_5bwT1o8<h5ZMR<1lQ>G<KF-W1.T<#^6eYx1q}ct1rq!N3i1o.0QUh9_!kZL2p|JC.C<{z0_O1V>I(P)^!WA}9tQc(1_l2*2oD41
_Bje8|L*$x.-ub8`UMLP@B;GN|MV3w5ZeU&0N.cX@A>uw0q6_`@bDSx1O@&m2M`Db7VHG{2>SmU`WgrK0vi7u^ymf*0pIH2.F9D#.DzT>9}WZB761D>3Kje6`!NP11@Qy$.<nyO{QnL9.h5hO2<#j$5bg;14C&nS+7k2q^W*~q1o08y3kCE8{1OiQ6z2u<2KEyG^b7;@0T=r.9ODNK0q*Va;sf;e_xbV{8x;BE2lDtl2O#+j2r&;92k-^*{UGra_W%_1_4d--0r.Fr4EPQK0tg5P`w991{Qv;_`uq3!{Q><10R8&~{Q&a<0R;X0`uqX^^85t)_VV}g2>tr|{S5vH{{H>|{{#j2{`>p|1_1p3`2+<7`}_|82Lb)}{|f{K`~Lp_1pfj66VXWBB;.82.(`DQ8olfPD&pp=Gy&Z9C)n&QX8-mS0L<(i*aRZe07&P5{xQMQ2*K90$m;y=+c)X_HwKH-y4uJ*IMe^d^+wPD*Vs198SO<X_AEB+8wB.A<lNEuBh4({9Ob.6_~i=Q4A%)01@ZH{2^;P75#R|HOaJ)$8O-.-3I-kE_B!)UIRx6}1IF_F-17tU^Ck)c4FcBB!sF>HEbsu~1v&8c<J~FnAmS+*3Kl01CIa94;Og}O9n2Z$5arqT>Fx^V2;KV.1NQgh3=#AK5aI(fH~swh5Z3n#0t6cJ_9OH{Bm(K`0oMEZ=k*Ty{2CGj{sHRm*!BA(8u<Um_8tEF.Bo{rBJvay2p1g^7X{z=;_~g~5V0Te4(r.X_wfhj`|kGr`t$kc4HxzF5byU4CHVsP65;&+1Nag9{TJ^m_yO$q^WO#q.Dhlu01OEJ^#9k.-1z+@BM1xB{}%lE^!6136YvTV3<eqh5)$71>;V7u58n*(3hv_o@9G8b{`L0^0{Z&$3K91N1@;dZ81eb~2<h_!5dRVa@eTMR{`v0s|LzF.^ZW+.1q=rS`~vp>^!@${9{&u_0}}!J{q_z64DAIA5d;tV6bak(_xuLw3hNH>{P^kt
.)M1x`1JS%{{8m={tWyH3jh5G6!Z7}2KV#(2>A~I@c;WA5BB!@2lEL7^7#k`1_lTP{RjQ+_5c3}5&s10_xSq%1@s8}3h@326afYV3-|8*`27s$65$N`2K@H|{QCX%`S<uJ{rUg`2L$`<1N;d63hxN>4Dk;F{r.F400Q<M`t<z#0QUw5_W=e26ABRp_6hgw{{{;T6$b_91_%QE0`>+53j6&H5dH`7{}1c>`TYp.2<Z(12KoUF^7s7#|M%qy1P1;J3<CZB0R<ca2I~p^0rms`2L1*F{`~q8`Tqm|{RIvN_yPq72@U)K{0;N@0ssUG8vXb5`TG9.4g&)V2LJQ.2>Si)0uJ-~`UVH>2kHd_{`>_9`w9E{{QmX<0|EOC2>=8C0SEsI2J-g#0`vp=0sR624*LNS3H}QH1qTNS2>%TR2K)dC{R;*81p@>B6aoL~{`~&|1po;J1p@N{4*LG`1s3uB{ss~D`uqV30ssOF_!#>3`~ULx0|5LA1OWyP{0aL41NY<l{`ddz0s{L5{O|w.2lxd5{s;vF0|N{L|Ns33{s#&N3<L-M4Fw1L1^@>F2n7ZT_XGX{3itaI`t||`2nP)B|MvV01qTTW0R{R6|NZyn{R0IM1qKBC`2+~{{P^|#0R92@1p@vD@$vxt0sjC70t*5L1_J~H1_}NC00;K|1p@>02m=8F`1=C_2m$^H`wIF42KfF0`St$(0tN>E_7C<D0t*iX.g;z{0|Wg50s#OC{Q(FZ^92I|_V)<^_5cd>0R{O32<G_t2Kxm9{So^K2Ll8G0|NL3`vVI44Fv%70r>#^{`Uj}2L%5I`wRT~2KW5`2K52{2MP`e{|xvD`2h<B^$`9C_yzj@{{jUM0{{>W`UC^~@&W}100jE``v&.14)Xl;^z{D#`vwUL3Jd=P2>1I5`U4pO3<m-C1OWXK0{aF42MPHO_Xhm@1@`ym`}!6L5DW(Z0So#H1_%-f1`+%Q^$G.I00;;T3jGrI_Xhj+>-Yf%0R{s1`~>$2
81w=20r~+6{SyNM1`YlQ3HJW}0tXQ84-NwO`vUw9_xA<^1rPZT@(ca^3iA2s`R5J*2@n4h{~7xY{t^`d3=;tk@eKp`00aUF{rU{.^aBO;.*9l20uT`X{RsF30r3Fp`uPh7{}l@b5()nZ2le<1_W=zE5(WPC_xt@14ebg22MPEK`w;pA1@`#>{2T!W3<&-e{2}WK`VIyO_zd_8^$ZOS{sjjP_V*A3^91Yk@Bs)10uKiL`Uvy_1nm9p_W2720u}}b5(okV2KD^|_5Tk44h;zS_6z$M4Dtc|1rYZM`VRR21^D|8_W=h84-N$q{0iz1`3(;T6#)Mb^$r9D1qlcW_xTY3_XiF9.)w!81`!qZ`w96D6Zi@H1^WvM0vHGa2._!Q1@{66>;f4E2K@l_@d5!E{PPC^2NCZJ`w05`2mbrz^alzC3=0JX_zLX{^av0J5)k|h01OTH1Ox{Q{QnU4@dFI`>H`c0^a=<2|NQL^2JQsg1^fsG1Qq}T4hjGT|NZp^`~nOD5Df.S@eKhR0Qdg_2M+KG`2zL;2>$jG_zwI62@mxa`4;UF_X`LE3>Ewh@)HUD{R#^W`uGt4^#=3q>jMS__7DI30Rrs{==B5L^#cG72@eAW3<>`O1M~0%1o`;{4F(4I.*acB0`mz52MzQB{tNW_|Mvd(_5}q25Dx|f_95^J`w9jF{}K5K_Y4m40|O5a`uY$O`3>;#.Eno2@(lw10Rr.44C.>i_y7nC{|x^O4GRAO0r&R>0rUn45D*9P@&g7A`|bq<0}b>I_6Pj_{`LC*{`Uj`1_}iW{SERC{R<lb00R0C016HD01FTe^!^L>^#BL->jd-&`V0F5{|WdE3hf8r5BmrO0u%lL4G91N1pN301o{jO4*~)5.Ed%.{__k40}%5F`3Lp-_VxV!_Y4OA2MG57{RHv{_YoBe1{C=X{tpuG016EY_52R^_xuC$.hE+|0RsF62><pB.ehiW9|RQ*01W^J4+{(g0rmU=0006I6bJ.M>;.KB
{QC$00TJ^N`Um*=_xSzu^a}+72n_WB`U>y{{vHer7y11V0SycW{|*)e`}hY8{Qltb@d^G51`G293IOyG3i%4*`UVma2MGTQ7YqRh0`dL`_WAf73<U-5.Ee1_1.&p@0}<^E{RaU2_V@nj^y.D=3<w4A2M6*60Tmwv2Kf0A1qtu%0RIOM{{sQ^^#K3t_yzX`{uK8H2MPBP^8E|h>;(`C{Q&s{3lIVX`TGb50R{;R3<3i7@BRV=0RjO0{s{g42M+iB0QmO^{{asM0|xQ>8rLq_3E$cG^Y#PU5#<2^2ld{|5e4=Z5a#^^E&b;P9mgLb`~N1>126eG8VTU;=iB}a)cX$W^b7a@MF8K=)9~&.8ukRt066#T_Rtpa017hq01pQDFZl@z&in5F3h*T14C2@B@%IYY666~Y1^)5L2@U`Q7{~n@F#i|%6V.hM{0Jz~11k712M6%k_}lOd#pe|L_ZSQI8w&IX+34Fh2k7.D_$u%4>*E>d1M4aS`4bfcAOkY`+4lba9ONS5A>+>T{Qwu*9qTXc_x|.N^b`U89M}C5FAfg^4!i*u1_B=70WRk{9th*x@zVGX(DDlR03#3gKn.c$+3oBz3+V;l04n6&*~ldB7U~@W3@H%zDESQU();rU7vwYT0@%dp>-rGZ59uuI.)U!73={YT7|r|{G7$.E3&sB;0SPG6_b2f;{}$ub.b`PJ)!7vJ5h)n>F&O3T)8^ta1=Ru50VM0.+0P;B0qGwF1sEU!7WE$r((&*W81X0J6Y9<L-tP*~0__+f.g#762^I(YAlUK|G7|Rp5WNl)`T`%.^d{{n77^j!@!9nO#PAI8{38AC8vobh-0kQn{_g*__$2h*=hhPP4(T5O{~i(hBLYJS(D&~E59TxO9^%C4009=&7vn4c`upn5{2Kih9M1.1Gzby<6Tt^32.HtLCL`!DBp%+_{MPvq+3pth3.m2lF9F;E*4*wO0PF.I|0nX<%*7z*0q`0I1rsU&HvB96%kl3T9PTgU8`Z=1
-~AWV66`4Z`SR(|3K#zKB;yAJD--()576o!2l^=G|0MDpG7jC^@zwnf)a(iK1|S{#HUi-E*5u<S{_g(V1ux&++{PH`0`(dF1Qi$oBk~jp$ok{|5dj|J5aY-3#QGWE0`o5H^Y`e~2_F9i6x9C-Cl>+y4%_$>1OFuC7#r>!7#r;8>)!ql+3pGV3lazXG6(+!*y-C84C.>k{vPk(.#mMY5%n7X{16B5D*7M.(fQs158oH-3hmhT>i`ww1oblQ_x1AE_zMLD8Q%o}8W#Zu65i..1OgrL03G@$I1=#X{NV-#-0}zX4igRjH~;Gv<n-th0_*ka_#O7~<J=4e2KX8Q{tF58A__7L)AH*63)vd)67byh)(Rlo@$@zd^#1SI{R|Ha6ygd07bpAx1>x-u0r.yD1QqrP5E$It|LOh-;`<Bt5*H5j77PR(;ppHJ{^a`X1rY4#-rooh2Kp8U_YVj474Q!a>hI|F76uvT2I=qf-u)ok.hGve.)UH7`3nI14dV{l8y@im0`v741N|ZM{}lTb9T({B_5A}5.DGio5)lyd4hQ=n;OFZM0pS4e{{rym.&1mr{q`CG_zwaG6#^0)>GSRG`~e;60^aQU<p~Mg@C6eA{O{`M^9BO.5AX2#5E%6c|M%(;`tT0z0S)&N8W-v2>-72h==c2u1Oo>24h7!.;PL7M```fX`~LLl>f8qd{`e9D2nqi182%3t=Jn.H1_2P}{_pky4G0b9`~VgV`t<bl`3DC45bXm7{}AsO0|NvS_4gL|1Pbve6%g|8_VfP$>hcKq5e5kT1O4ak@bcvT0_pwr{R-^v@aY8!`TY_G_zn018~P9h@$>8g{_hz00Q3C&0R9c={00>N`~B<j{R#H@4)_TK2N.Vj`27A3`}GL_`3CM2`55){@9_Kn@%RGw3IGZC0|Nv4^6KgV0Nw`q`uFYh>Fxjy{{0LE_73^`3<Uxb^78i;`u!CC0{#g56#oSA3Iz%W`u+0s2.hZN1pxvN`wagU`w8|9`1=k6
^8f=D2^9MD_4@q)`St_&0S5&A`~Ly}^ZW4j0pbMt0{Hd%^zrx({{R5}1Pb%v2mtvJ|M>0-1NjI62K5a8`uYL)2.huf3;O>50tNf.{{!<4^b7qC^A!aI0{H#`;sOH-2@C!A@(}w2{_+9#00s#8^Z^R={`mOz0PG0;00r#${PqA5`2Gy~{15Hq1^fCC0s!^=_W1q<{0sT`@%j7x0|N&9_XGX@0R02|0{#8-{SNa2_xSPl1o{00^Y;Gd^$Y+70|5O72Lb~51_A>91OD|5`2zUz0`&|I{sH;*|N8<70|EO02m|^K00RjM01N>6^c(OB^#}d^`~Lk4_x=U)_5}<F^zjh$1^x&R@CD}m^YaJp`UUU+_v`xZ@b(G;1{4baAqV;a2<!Oy9s3>-4Hx_F{{H^~2I&w12Mz5I{QU3&1nKn|>;4M^1p@O4@*nOC@(ls}9QXMS{ssT``vVUM_xcI=`2qC-@dOY2{s#W|00Za-1ndRe`1%S80vrei5&QN90`>6z0{#dQ4gm-2_YMCK@aqo*3>)qR_X79<1orz9>;eh`5C{GQ^Bmt0_ZbTUDEj^w_6GFg0Syxo{Pqz8@&oY.^8@($`wk29{RrV05A6rP{re6N2^$Io6aM%L{O$Js@&W`E6%Y^S^b7|Y|LGA84jAwR`V9a9{`dj$>kkVB7z+#q^aI-#@)8&Q9RK.c`v&RZ3KSz71N#dQ`x5{4>iGcp`4JHB`U~q48tMz$^z{r64;TXm90vLi`RVi!_4@Al91INY_96l%_UsT87$y7z{SWf}|MmU^@DvCE5)Bj&_Yvt6_ZcDw2lx3F2n*u<5&je!`v3_5^%VF5@cRb+`5E}{1QX;D9_AbH>+BQ}3l{_Z8wvvk@b>Q#.EUiN9taoi^d1Qm1N0mb79jWn1`hH31NH+F.)muw8Uqjq@+RaP{1PV*APevt2nWXV5DgY74F(DJ{2}`h=lTZ*{3HDF2NLQI3;P=A@7@<55f}yd76|$o{qyz>>HhWLAs8X_`yL4(
1NI^x8Yuzv{2KcI1pfc-_6Owo9}5!d{Rit6{17h)8x!yr1qRCM91#>K6!{1M^&kcM=;R9h_$UGN1rz2Q`t=&@-RBt~2p$6W86E`z.(_2r>jnnp8WS1({uTlZ0tgu)A0GJo1r-1L4gCW2_5s}c9|aNh{sre1`w%A-2.y&O2nNIY85<EO4*mS-.j-m1^WYc)2PGQ!3<~HC;_@I3_}LC54I={uBNYD<^#=VQ;|cuJA`%<+{3ZDs1P~e=8!7|z2M_f8`1lR%@BFv=76v8j3;fm)`yd|~@(AuE2LQhE6%-*X68!G_<ro13|LP>|1RnV97Zc_M@b.l7{@4;K7!3&X6d.Q+_5lPP*a6(m84)B111$O)0TLr479<b${tEd90O}F;-w3<#C<P+p2J+Yq`z9$G=mY2`5(};h92FTZ7y1SS<{$t6_0A0a{ulu67ZK$a@AeY+@ZTXN7ab7$Bpm}6{{HwI)(Y~%ARs3c4>I%;0~{|TBQ+1^4GQTC2<{*6.)$;y69+8!7Shrb5HK_w^Y`T}83(KOBN-kh1o8L#;UxC}0Ld5b03`|Y6Bp|X==cKo=ff;H5g`!!BNhW82KD.Sy9VjB6&f-94ldvm1`#$A8ZQ&)8VKSH1.(FH^ZTUn7!p705A@9r2Ok|6@Dbo9BLuVw3k.@G6axGJ>m&>8``P#K4IByZ924aV^Zpz1%Gn_)4jUNsC=&=C0s{dgxC8>a9~dqT5-009@*^S|9xfZ{3<&QO1nCg`@b!!08UHfb2m9C&3MnEX6&3Lw8Tz^U6A2L_8~FGI@HPwR`nvG%2n`_e2@K~92=NO5(8eJz3LXyj94Gc8^alPV$N=)r1rsL;5j5@@|0N+JCMXTv1QYKS4&Mpx-v+VSEE+Zb3K7&12pJ<G2l(hB7WlLH6#x<|4FmG.-y!hq0l^UL3LYo{4H@MH3H%QB&&44f2qg*h9VhlI@ecka%n$Iw84M`{4le5n2@)F.ARz|h1Q_N74(1I1-}|HD8UZo(9{S=0`Wz=G
;``_&8uYgR8w4aD76bU|>>dsS3e*7Q02U1I77*qD`T-pU$JQ-65g7mP94PrP0Q&+Tz6;vn4jUp23p&^h`5hY}7AG0;2nFyD3+NKv=mE>>B>q0q9`D%*4i^d}0r2oC3HiR.3icio4gmA_<p>N97}5LW3IpEn1qSE&>IVZP%E2Wc2oVtL8xi^+02B!k$R8ZUCmk~+88y`X_a+x77B.U82LkC92;~mz@C3NjG59Uk3J.tW3;OyC73%&9{QVB={0S2f69)PI2ng@(1`7BC{`2_}7#kJ>_yO)7+xGem^7jA*1_%WZ5El{w8UWPn1`i1Y4F(M#{R8~^5BU=Q015{O{sIN%1O@R20SEgZ{0kBO1NH<39OnS{6!`+~1qccC2=w>^76tv~{sr^|0ss&e83Yph.F0P;1OWN`{`~#>{}B8R^%4a83;W^e`wIpZ2m%W60s;E>0|fp51OpHP2n7lC2_5nW`veLB104VR{Qn6B{_z0*4+H@34+I1S1^)K&5D5tn.*#Y%{rwRM5eNPQ{Q>|K_y7e2`V0952o41T`UwX61`+=l0RI3C0R#*A`3n5{2m}5E2LAp62@3!L{|D^{{SEm5{0{mA`TqU}{QnRD9s&de7W)4K1OW*22MG5d`veLI_zL.34hIGT6#)tz1quED`waU7{1OHR_67d^0{aLE`uPU{3H%NQ3<U!F0R9IK{R<HK4+r=E5clx|1PuK44E7BH3H<;5.*0Ms7Y6#$2>AI01p)RK1Ox#E3k2>80s;I61qA^F7yJqm{{;I4`2_e1_YDaC01yBJ`~&#>^!5n_3<VMV{uTcJ{r&|3|NjsG2@eMV5&7*2{0IK^3i$;63jYlU3H|~81OfR22>tpA3kCZD0sigr0tgTi`~wmN{{064_W%JD1p)r~`T_a<_6Gw001N>D{sI&R{Qms}4gdS}{|5U0`Tq$20R;pB0TTWU5bN>=_6Z353IGHH0`&m.2mty10R{XH00#jJ0|EU80|EEw00Hp&|Nj33{{H^}
;{W~v.E.k^{|^HJ{{I302K)p0_W$($2mAB.2lN2x_y79^|NQ|5_XGn3`2zj-`vm#{@CEPy`Um#|0t)>H`}_M0`uzj<0Sf~C`~Ch41N`&_1OEp41M~9!{R9ID1pENy3<U@M4F.qg2KWO61^oO15&7)n688oA_YC;^2>1#K0|fv5|NjC60qzFr@CFq40Q>e8`u_F*3JCcG.D6*j{rv+K{s{;B{Qv&}`2Pk52LAZ&0r=eU`~3k1=K2Ep`TYd_4gL)H3iAX23HJj9`}zIs1pEg5.g;Y-{q6(>_y70#1N;dF1oZ~%^7|Y5|MmF#|MmF>_yp|-#|H@x_5uU%`1%p>`2PUj_yZyg`vvj%`vl.p_4@z(|NH&~8vqCU4*>f63g`s;1@Qs.>-O3I1_t%~@CW%N{^|w@0R{E~`2Pa}0rm#n^!o+<|NjN_{_gt)_!9*L=mqo_@(cI=_4@w!{{#O8_yYeC`2q.22MX@|2KoaC4g3S^3IYEB1_lH11M~z53GoQ~4*uo<1NZv|_zdn71^EO8{Ri~<_yhm{_xAqq{P!350QvUT1pfF4_yP0.0POPw.FR7={{9F30Rr#q^Z*R|2J`Cq4frAa{`C9}9P$ME6#@kc0|fu=1ojOJ0rLv~1O4&q5&s7Z{R#IM2Lc5Y_YD66^#b|!0QwK.^!DrY1pW;P1nB)2.*#_;-}UDQ_7LGE^Y{4l4+Q1_>-r%9{Q3F_{QWNZ2KW6N67~QS9`FnB6cPL82H*.(2Kx;K_Wv>f761Si4F3B-0SgKh@(%(4_x<ki{P_v`^Z)(.2KE8=3;py53;Fj3|K9%y3>Ey_`u_#|6bl6z.-1%10SOHY.DQG!6A=0h+x#IV1nLG24+;PC{P6$&4+jGP`|<kr4Fwhg1Ox&1^#Aq~1O*Q71q$%|{}BiE7X<7E9Pbea0t@{F0r=zr^Z@h)^a>8=4F>%K5Ci=72nYQ61`GHK{QS%O2oL=R%>xVP0{aRA2>%KC2n7QW|NIC70Sfg93jP802m<^0
_y7VJ2n7HE`UnLE1Oxm70}}TG4*m!J0t5gD{s9R0`UM664F.Pf4gLWH6$JnP{Sfx>0tfv5`27U@1Ox;C0Qn0J%=G^L1qA{9`S}3>{|Wj6`vdG51_K2K3HuHG0|^2R2mA!|4+sJN2m${10sj#J2mun}0|Wj34FClF4*~-J2MqS@1^@d64gLN20Rk1=2LTNU1OE#E00ajH_xuI;0R#950RsK^`UCq40|5pD1_ccj{saE~2LBHJ{RR64|Ni~|{s#sH`vC<A0tf{E0ss{S`40O21^WF6`U3X-00jI51px*D`uGFu0RsF40tfj30sHR&{{8~}1n>L;.hN<=0tE*G0Q~s;1^xL32KxW-_5}j~`tt<+1poR3|N8a<0tW;F0tEsF0rLU_0|Na5{P6Yy3JD7U8Sn)C`UCp)`u+.K00#m2{R8q1{sHy^3jF^5`~&{|7XSJS2LlBG`vd#{0RH^|2.GQH2>%1z{sjg2{RIpE{sjO21^xQ~2ml5J3jGG~{09U4`~d3y{rUv|`u+R{AM67C4+#zw`UMCD0RI9L1_cEX3;^u~2@UuJ{{Q^{-vRgkAp`~W0t5vC0Qd<31^fsK2Lt2@008>_`|kh`3H1s51^@yA1O5g40RasN{PqF_00Z^*4Co96^9K9~+3gkp1OfUB0|o^F{|)~B0s#LN3JC=n3<wAj3G)i|3kwDX2loN.{QwLK0t5&R2MrGg@B%0h0|5*L7X$<W00j#B3IhoV3Hl2J1qcuO3Gf*T{{;*m0p<k|{toE-4Ds^&;tdT6_6Y#;`up<W5BL`O2JiM95d82D4fp{0.-~9AApZvO`vw6C5fly#0t*xg82{Vy`TP72C;ACD`vUsz2.8Mw5B.eQ4)z@U6ZqHi.+FSf0rC*|4fyu!><tp=_WU6C2@.+W`ULz52<Z0y3-$sC2J99G^!@.x8V3mw`2zv={`DLF.D_%t1O)`}3jF;Z>ig>V0qX|_3-a>^_VpSL6YLfb7ykSF83Yst`33U<000aG@BQ}&
{1XuS{`L;@|N8*)0sjIA1qTEB{|5sb4hjSi0uKcC_y79%9SZ>j3IPH54)6aA0`V0I2LkI05eWef|M>a*`vD345dR1n2l)sI1@-vt3JD4k2.GTC2@U=K1O5jJ3IYrU1p5*32>$>J0|Wu~{0RFC1Ox;R3jz`c{{;g6@&Nkv1qKiV3<>%A3jY2J3IGxR{R9CJ1PuQE{0$80`vnIA3<CxS4Ezub{sjL6`2Pw30|f*21qlE2{s{L31OEH.0s8s-2nzxJ2>|{6`34310{j601OEm9^8ot*0SfpN2L=B51o{R5|NZ^^0RssA0t5p20R#sG`~&|6^929`2m=uM1^EIA{{#F2{`.92_5J_+1q}KD^#%|G02BcJ^alGB1Q7!a1_%Y__y_p_{tN&D{RZv@00;vI>iqZh`3.>M{0<5R4FClI0s;mA{|@p53IP7~@(2YE0Qdz83kU%S`w9X9{|ETd0RjUD1PJi(2.+ZO_7DvF6%G0L>I.z<0}Tog3I+n{{uKN3`3wFO2N3!Q0}lig0{;B(=>HH91`Y%c1`Y%Q0{j0B{s{um1O);8^#BR~|M&t2{{{C4^AP>{`Va^J5AGNT3<d)A_XX+&2^$Lh{QKV$^%(Q@^c@rp4GRwc4gnhj1Ns6B4FV4N5)$ka{^;oE`0x)8`UMjJ3l{hS1Pl2E>lhUF5cL=o0r&t3{P+#z2L<>3^&IF384C;p0tE5%^$`LA1^WO30s!g%*An{q1Ns~2`~L{;0Q(360{a8^0s{o~`|R8h00RmC{`U3q^#B3)0sjmC0s#d13i=864FClk1quKM_5};~{s9R42m}BD`~&(80rw5>^aCdW`~wFI{^$M${{ra+.E.M!0{jvT`vd>>`uPS50|5C8{r>v.2l3+i2KNH}1PK58>I4G#4EqQG00RL32L1&D3j+BU1pog9`wRT@{tFBK01Ey71^4;`1NI69{}&Sc{`.31|LX._00`>.<M;jm`v49I_yY*_000960rvL_0S*893;zWE1N{L4
{R;Z(^8o$#1^Nd51^)m61O5mB1podC|Ni^}`~Ls@4+91J0to{H0Q&|72KEQ@_zw{P1^NXE0tEU8{tEB`=Jx;p{sa&L1N{E@`1S|>1oiv>0Sf*E1^xpF1O5Q~0|Eo|`U3;{1OW*E0|EX61^NU5|M~^_0tWvC0t5>H|M>$00|fpD{Qn681q2BG`~Lp{2K@gA0}K2F0tyQJ.)&}$0tE&60r~{|`u+g_0s03C`Uv|10{r{@1p5B~2L=563IhcB1O)*B1OfK}2mAs9{rd^}|M~$500#dB{r>v@0SN#E0{;g8009OP{RH>{4f_T11qlNP2LJ~B`Uv.00R#XB0{{L5{r.2._5lO<_X7F-{{Q{}1poX01PKEQ2mJ;41P1^G0sH#}0{;2~`UCy^1N;310{;I81^NL00RR01{s#U50|EsT{sZv_3I6*C0Rj352K@&95BdcF1^(&%1^fsM{{R5~`Ud;@_xk_+_xcR|1Ofa64+RAQ2.+ZD{00IF1pN8{{Q>&}{{RQ{2mJv91O5R5^!)z^0RH_2{s;m90tNr}3i1B`3<d!N{|5I4`2`XK4gUHC{`~X%3IPNR`ve5~{00Q}2m$x{`Ud{_0R;sH`TqzA2L%BQ00#gF0tf^M{saC0{Qm#%1px{K0|*B7{s999`~v;_2M7iJ2L=T601fy11OWu<|NH|6{Qwd71rz!K2>tQy5CZ=W3JC!E{R{IO1pxg2`U4053<>@R`vDCU1OoyM{R{vD1qBEP`Uv;|{siy.2K@y62._}S1q1y8{sIC90SN^E3JC=G0{r;_1_S~D1_lTH{{j&H5BK>80R!a(1_}cP3IzH3_X_Xx2KNU000aX62.qia0R;>T2LAsB{{{sG0}KfV@(Kh3{tNmR4hRJb4Fd)L{tE^P2Kx;K1OfL02L=B72Kwm<{s0073GEF4`|$|@0u22G1pwt30saFI4+;GT_YeUH1O5XO`V8I@4F.7W+W`y}{`v#|{}coK`Tq.6{}1>A@euq23l0Pn90T<T
0t)&K`~eIH`wspA{R#K+1MTn*{s;y7009090SWg9{Py_)1_=B51qJ^A2LAX15CZiH`3Cv@0|XNW3IYWS^#26t{Q.FG0|@y63=0DF`T__D2>J&E2LJ{R0sspL00s;B4+HuI015j4`vCv)_5b|{3IhA~1NHz2@(Tz92=n{=1rPrK2m|*D2m$*C3j+!F^$7+9{0a^L2nYlX`U3n09sL6Z0S^E90saU40|x>6{|xK;3Ht{63IhxT`U.m53J&uB{RH&{`T_(3{sRsH|NQn61p)gB{s0jN.DGW$00II80SE{G0|EaS{Qd$H0s{X4{sjL10Sx;C3IO#20{#I200jjF0RsjH1_1~I1O*K03<LiE3H<}}2nPoQ{sIL34*K=~{{Q|200aL4`u+$B4gB{067mWH`1tn*0tWy5{s0gC2MPrJ_Wt<)2.qfN1_B2E{{#2@3la1G^#lC{00#pG`~(FP3<V4U`2GO|`TYF.{r&;@1Oo#F1^Ns40{8<300sj70s8X-0t5yQ3IF%}2.GZF0|NvA{tO8S1P}=J{s0OB|NH^<0|M>>{sH#{^9t_w<pKN-`U3;_^8W_~`U3t63<C%J0R`Rs008;.`1bq<0RR6D3;PNM1n~Y1{{jLT|N8m<1^)`{2Lbd33<~-D1`q%Q`~(sL1`7oF0Rjo{`27Ip2>R^=2L1O001Nc;^Zo|{^$7.10Q(66^Z5S>3kv=L`2P+9_Xha{0R#B}_5}nD4g3rV4DtpE2KNE>{`ms=@BkI!4i^0Y4EhN6`UU|9_z3_C2oM7J2Mqx2^#T485c~T52l.;_`w0c@0|59G{0tKP^$imY`}hV22L${7@B0!8^!@J%|N8y;0Sf*R0{IUB2=fjT0s|5O2nqZ5`vL~+3=RAL1@s04`w;j677F>_3IqlK1Plx1>HPof4D$E{2L0Fo_z.2(9P|Yt{S5{N^#lI><M|Q`{R;Z~`S<$=@cHl#`v.dA`vU$B5bY8G1.&e500ag85d{49^8N|W0RaI61`-GX
2l)v50uTfI0Sy2K{r>n0`UU^|1PJ#94FB}`2mK5L`279^^%.g1{|E&G_W%b7`UnU890LCT2L1#4{`d.5_5lI~{|opH1P1~F{Pz<D4*>WG_Y(Q{2Lu8L1pfj42>Sd2{t6EQ0|x*F|NRH|1qBQd0Rra!0SpKO1O^KU2L1>12l)#H2mt~G1qJ&41NQ+0{Q&y$0R;vJ0s#O1{s093^#1q>0tf*H{sR8_`U4LI3;_EC`Stt>1N{gB_xbk#`TPR`00R36`1Swq{RIH_0RIa6`~dj~{|oW|{r3P3=LHD|{R0660Q~&w1ON2+`~CtC0sZ{@{QmO)0t^KP{rK.+00jmE1_k>9_3;J%1O*4;`2+kN4fpN}6Z`-F3i##s`uPO*2=WpF2n+%j0Qmg{<Lw3l_x$nk.)2j77Y+XX{`UU*5DM+{6#xMN<q;ae=l%Hn90~UH`4R*T3Jd`D^%4F55ftqE.*#f14jl^@2.Y!Y`vLm>`1k_`^9=$93Hb&D3IzuP0TJpJ{{8R.0SM~_0SN&N|NaE{_5uJ00rmg|0tx~U{s#gN<p=8N0s;m9{Rsr{_W}z8{{H#_{RjR9{|W~Q2mS&B2n7cE|K|Ys0Ri>.00jK{0s#yD`}+a^_x}3w{RR5_2.O@{1o;C20tEa1{PzF@2.GBD`v3j`1Niy<{P_j{1N{dF{RId50rdm(|N8v@`TY6;{qz9<{r&U#@$3Tp`11Yx.ezfr0SN;Z_WAh.9|8OX1qbp84hr}F@ChCT{RI8<2L}cO=lcxk^aArK4iFOk{v{3V@dgPD2Nebt3km@H0|W#b|NHI@^bhs@`vMdU^z--@4e1H+0tXQ73iS>43<.YX1N!Ow=KlNlAOQpf1@-;+{`&U_{|5F15(EYR1O)B@^$-5;8xi~q@BR+@1q255{QdL|{0Q#;4E`7I@bvcw5%%lz_5KI|_yY6!_6Y#>{Pqk0_zLa`{Rs3F`}+F}`2_|D0{Z*^4Ey#00rUp.0SW>E`~MC31^)i_`2Y(3`1}I<
_6Gt00sI001^EF301)*C`uzR^{rdn0{{8>~_XPU)1^xU9`Un9A2Mh%T`uzR<00R690s8*_{{8z7{sII72@nGP{rvO;{{{a93jYKL2>l242m1X53Iz-Y0|5U02Ko;B59tQ^3h)601^@L0{s{XA`3.L7_WK3}_y+z23jzrL{08~;3i$~I0R#H_|NH{``v3;}8}<VH{{{OQ@c;c0^#le1{P6zz4Ey{6{s9C3{_Xe!3;z8D{__<C5CP!!@&Wn=0Rr>$2KC|l@&ow%`w92<0RRgE;{F5-3mOst0{<Ni1oi>^3JLuL{|pe`3Hl5B4DkgS01)~L4*LlY{q_wA1.B+<68!r6^6T~c`T6J${rd3;0|68Z.fd8Z`|JD!3<&n~3=#DI2IuVc1OW>A.fDD@)dCL-0VV+o1OE;h4fyux^bz6(4e<;30rmbE{s0C12m%HD`vCp@{`dt3{rLI(0P*bt1q<@@0`~m``2z<D1pER4=>qxm0qhJ11_uTE0uS>51MTen1`Y!U.d=Q=&i@Pl2M7fV0|WyX`~m~{00Q{-01x{E3JVJb3I^=@3<nGL^ZW.`1pM^&0RaX32L}272OS9t6ZifB|Nap72.PcG4Ez20_Vxz.2>%fI1P%xP1NZp.;sf*#1N#sA^8*9o|Ni_C1rGuP_y7C@|M>(2`tS7s3I7WM0|E>F1NRIA`u_L){rvC#3Jv`P^a%t3`Va#10{aI2{{;l}0QLL<|Nj5={r>s.>;en.{RaH|1Re<p`~3j{3jhK6CII#H2JZp.2MPo83=I7Z5&jbY`V{>M0tEF31O5I30s{m22>AU568QuD5d;48@CO6||MB_^0SyK5`uO+!00RL5@C*p=1_SpN@(S(=`w#y90u2oZ1@RW_5Crx67YOGM{`nC7`~LX%3;_EH0}KlJ009j74FUT6@A&}z|NR5_3+.L<2nY)W_YDLD@%aP)_V5A*@DTd;3iI{z6y*X5{|5a8{15vB^7H%.`|}3w4EPof6zLJ-0}SpA7zy$V
0Q(ct022H26bJ|#1^*WO1QiSa_yY+L`|<bo{QCv_^aT403jqKM7YhCY_wWV@`}GP00tNN{3GfH|1M~Ux4F3xS-~jIe@CEet`SI=X2<Zn4^8E|x2ov=67y9!F{{R)}2@DJH0SfsZ1p@~B0R#{J5%U4>4fg~R^7r=@{Qw370R9sC0{#pH4)+1{{Pzg)`Su4E0`vL>5)T#s`UUR)2Lkf;@AwM-@cQlu`v(5_{QmU=3H1#X<^c-<`~K|e76A|a_X7t6{Q~&.2.6*9.fnM#4fX>W_5=b15CsDP^ZWo3|M>wA1@`X*5#{;>{rwgs4)X>H9sm^&008sp2=WB<`34L6_yF__3I*!#^dt8a`Tq<S$oMqs{siUy9QgwH0|)o^1P9>r0Q>6_.Cbga67mEL`U(LI>iGHo_5Jz~0sjL6{Qme05b*W|1_JpV1oj6J6$u0j2Lkl)>Hq-!_y`RP{RaC00{`d).-2A0_W%zE+X4~m0tE2@4f_A.^#}Iz{PXn(_x<@0`}G9=3Hbm71qK8I2J;2^2=w><5dr)T1nCL-`3m#&1o`;x1pf#F`1<tr1_bo^=.@D5|M3V60|f~P0rUO@1O@r~{{{x@`vv&z4h#AZ_Xq#|1pNH^0QLm%1`PuR1_b^3_4Wqw|M~v~@B;q@2m=BE2MGW9{R$NI0R#;G^Y`}s`Vas9=n4P-`vU&+@bU@*1N{994G8-K_yq.D>-GNg3jhH67XIz~_x%6-^!xe.4fz4~2=x#20{sO701y8S{`v>w2K)U8{`md~0SNy4>k0Y)`w;{43KH}B`U(R4`U(O6{rd#>1Oo@}^z{M+5cc@`3k3@U^c5ck{Ppz)5(D@I90Bd|0rUL-008Xs3;YZT2M7xS`11_<`5X7``{)Yx`04rg`~3O+2@3lC`Um{|@d5wz0R;s6{sRmC2=xH^2._%C`UnH|0s;mF2Kn;(1.(UO0U0F%{pR-i5dYy4F!=8E1Nal_`S<GP1p*iW3IY`R{S5N)>>Bp<^85<`1@-^>
2lEB=1PTE7`Wg2K`vU;~4f_4}3>5nU4EYuK0RHv|3H}2F4iNVE^7#S}5%miF`UwsB5BKv3{rde44EO{J1pfv50q*|-1PBBO`t$_$`SJ$<@ecX(1{L-K0QLC}>-qQy{q+C>2lfOC{{sL23I_8N2m$y6_5Jt;00{#6.g|V9^Zow+01E&7@(J<%0R8s=3;_511PJ^A_5u(O0{;IB0Sf&5{ssF01qcHG_x=0;0Q~.G2N4Am`U&|A1pEaD{r~g;0sR391PcKZ{`~g%|MUY34fp~A4Fe1R`270x.f.D!0|^88_y7442L|!_4j=vV2mk;E+5Q&v_yg+w1o;O7_wn`m`wHs#1N!(2_VWe}1_KHG{|f;C.&I.Y^#J_*1p5L4{Ra>C3ibsD3;g~D0R;dL`3(F9_y+j+2KWT~_Wu9.01F5h`2_Y21r7ZG00<EH^#%.6{sigx4F3KF{{Qvx`T+Y22=4d*1pfl`{sI642Mr4H2K^8G2JQ9;`u_L.0tNp8{s9mF{u2HO1`p{101pT1@%sby7YO|Q`~U(H_5uX`75V!75c&ZE{QCO(`1|.*{0{i{@B$701Mdd+1PcHW4g.SW{{!^t1o{613Jm`K{R{mD{rmR&`2Y<0`wImF{{9#N0Ram801Nf}><aq%.EnSz`t}0;{r2|<0Sf{S0sjXS{rd~<0S*EC4gL513kLuG{PqzE2L1o}3i%ES2KEB^1`G-R0s#H>0r>&>|K$4q1Ofm5{sRK|2M7TJ`vC#_2LuHH1po34.*9t+4F3W2^8gM52Lu563JD7g^$7<92<`6f7Yp+88vFGA0{ZX*0t5i<{r&&{7ytwh{q6+#`W65H@)7^}{rw04_3i)%1_$`^^$Yy=@(ua@`3n2.{qqX|2l@Q_2MGuM3<.bc{}22O2M_-H1@#9E0sRO67Vro12>tN`7xnb`0QUv__W}Ct.)v-x{SXKC0r&a(2@Ut|{1N{Q{Q~+4>GuBu{saN}1n~s>3-JgK2nYoI3-JN=>h%H%_WJw#
{|@s66#V@J2mtx%`TXqo`1SV$1p)8__4NP+_5S$_`waC7{Rai~_74330tWK&.gk9{3<D4O3i0*)2>b%}@!<9H{0#m9@CpC~@dEz<1NaC5`ttn@5f=6a2=)mO9{&vc`2+Fs1o0651Pki$_w(}h1o`>#3h4V3BK{}#{P6+>015sL_X+;|0sHg|3km)w;q>|o{wfCh_4oY+_~-`%1^o^700#XD@%{Mo`40W}@b>=r_y_^(_Urxv{s8+J0rL(E{OSh)_2m8V0}KHC5D5Yd{sR090s0C81@Z9$^c4II1^E3E1n~y+3;zWL1_}8A@&^I-2MH7b2jB<+01Wc{{Q~y@`Tq<K0tXKf_Y4yC{q^<p`w#v2>jC%|0txX51NiCp1_A>L_7W2d{r~&~1@-m)^Z54z@eB#.3-s#-2mAmE2mAc.0rV30@%r`({Qm+20|EZ|`}7JA_yhD9`u7R;`u_m.{PYa$3<&lH2ms^<{|piF<p=x%1Pb!~{tEH~{R0FF0RI>9`}PF)009C1=KA;(`vwg4{rmdz{`ms>1`+%A{|gKE@cR4s1OopK0{R8{`{Vcg|N8j*0P_h2`vd;~2lx*Z3H}8K2>J{9|NZ*>^AY$2@dE<;@c97*0{-(41@rI${sIdF=KBl{1@#IE00jc_|M>v_1Ood64+a7N0RHR&-u&S41Pt;K1nd*`_~hsM3IYrD0Ris+1NQp_1@#640{Qg^5&QHA75EDR`33S85ex|W3<MVd{s{2=1oq$q1q1f|.Dhx<7WN<Y^7a!14-E_n@e=_F4DR^~3;^mM.DPKi03!GF3jg~I^z0u80t*BD4*~%20|g5G0}%EH{ssv1`vmp%{QL.0_Wt}B1N`w1`T+g^`0fev>Jt<D5&8ub1pEU13H9|40rmM4`w8^=_3rrl{{sE{009gB6#4oG3k&`E1^EK{`u7Y0_6PX{`vLa@0sRU8`2P(6{`vC;2K)O02L}2A91H;y=Lq}$.D6*W`|bkx*!}$g4fOf|2K4j;6#@Ye
1^@c)3;Ffx_w@|*`2z(23kCcI@&fz(>*fpu5)$_Z2muK9@#Ogl{}Su}{rm3t2k`d=1ONjC3k~c9_WJt%3kmNC.f(Jj=lc)`5dQcG74Zb+7ZB_j^zj4x=kpiv4+-xB_Wb.`3;_P=_5}6&5d8rK{QL&~0P6ti@&NkL{u=Z4{qFq;{QUa+@%I7%`v30!_6Gv{2@vl7_xkDq9R3sV0`(FI`wR34_YNfc75EJe3<LrN8y)TN{|Md$_wD=p>-hov3mgvY3;hxT@%IJiAPM~d@$U=j2nP%b3jF*80t)ft`Tq$10{93F{Qe0F1Of;A{{sH|_W%I;.)D5W`vmj*{R{H=1ON>B`2-UU`{x4o3;yy2@B#M#@cjk$_x1Di`~w69^!^DE{tyWK`U40J{`vp_3<LoE814oD{{9E=_W=C+{tE^H{`CV31O5m4`3ma*{0IpD@c;J*`V{Z~00jL0{}2EE_X7p~0sRH;`S<ty_WJt)`3m;>_3{G!1poW}^aT9}5CZx81NHm^4+sbd_4oe;`uh0.2LlHH`}+w42=V_10QLa*{PhM6`~dR}00;a0`v3tF{S65J0|EyG`1$qt2Knp=0RjH~{rU$7`2`L9^#=q7{Q3q3^a29@@C5t(4)g%~^!x+>{{9dU_X`CY4io_X1Nijh2LJd14FCG|5%>)80Qdk11_9^``w0OK`vLF`3hw^&0R;~J{|x;O`~3Cu1QP2C^!E!0`TZ8}3>f(c4e<{M6a4e&01)R52LkE.@b.oH0PF4#2Nm=H{sr^t`RDlz_5cO``~><5^b7v-0tEK>{}TfT=>h))4)qe-{`U<E^8EPx1|0|X1_c2K6c_jf1_J=;2nO;7_51Jw{`mqK02T!81@i+5`2qk9BMSHv1M&X}2Nm`S2n+-1^b!sG><j}1.*;<{7Vi1|{162L4*KZz_5lp`1o`#x0|)*53;q8A_5cn300bZJ2MO~U{{i^+.&9$Z{_o-Q2J{345cUoP`3.XC`u+g`{R;5(4*dl23lR9~
2Lu8W0`3R=`v4C0`2Gd~`u^qk3<CuH.+N|={SWC6.Ew4;`TY|B.+E@10u&t#_XYt7{r>.E4ek2@0tn^@1rFx~@%!@x_5%S54-*Ra<p2;52mACB.(_-a3i$fY0uuWK{Ra&X_6H36^ZNu34-N$Z01E-=2nPlD^#%C+5eN_r`}Pt51_b^H^$HyX2m=)Y1pxT_BoOuQ0|4L#0{Zdu@c8}({0$BS6Y&}L.g9V#8X4;x`T7Cj3jqW7_zVC5_Z#;80S5{84EqxS.g0P=0Sop90|F5F`vn931N0Of6A1S93<~W22n!7b{Sy}o2lN5!5DxYI.gjo6`vCy+1q1^8`1=U{@(l{``33.6015m3|L*_$`2zC%{tyBM`wkuZ{`&v=0s#8~0TTZr.hXC@`3>j(`TO|&0s#yC1_|~52K@yM2NM1G3;_@W3;Oc|00sQ@.fn271p@l}`}_X-{r3X{_XYp}0}1{M{R9X64Ep!~0QUg{5e4@P_Y4pK{P+e469W6}0{Zd%|NapS0|pWX{RaLB4DSF44*UT71^oR40{`>#3GVs=0Q(CD@dOC.1`Q7o2MY2G@d^|H>IVA!@d^3<1o{2=@cjhz1M&+c`w#>e3=#PD{{Z~_00#pE0TTuR3jh8S2m1070|*2M1pWOM4fpyH`|SVu00|WR3kLQ0_Xq9p_!IsT`1cY05&awS1Q6#07zYpo0{8;=_z&O*1oq_;{Ppt=2>1&M`zZY({t)l.@$m)-{rw*O>lqCK{`}_<6aD@U{|pBf<N*N+8wdXX2<{B{`1An{2pH%01@`j-1SJ;={R#c}_zUg$1PSmB2=.>@4D$l_6cg_P0Rr<15%dKb`vCR`6%PCq02T%K1Oom1`UVOD01E{D3kmc81PS^P2.-Af0RH_2`VsB-^Zp72=n.q^1tItW^%(N~1r7oS4fg~F^7`=k|LOes1@8D05cmlE4i63h`2PP0@dxDo1^V~w_5}j$92EZk0T=QX`4$BH>jMN6@cHxz1Q_!0@eBs-_yY&}
2<QC{_x}w58w36T^8ytA@em6Y^X~}#4-EbG1ON6H`|<he`}_C*-U<c+0s|}j`3DC12mcHC3gi~r2lMUc2MGB42^$XW@eKp~.gjY%0PFz<01N*F6Z-t_`w9T)`~eyp_YM5>2.PNJ0PY~^039Fq2-*+!776tB>+$#o0PN`V^X>Z-_yh.6Ao&Us@B#Sv`vn0N`Vs-`1o`*+6&MKq2N.hc01W{63H$#0{`LzB`3DI90|OZN{0sjA_5cqR0}bi*4FmiA2m1*20rCV4{qyw#4h9MN(*qF(2LJZ_0Rjd8@%#G#0}TfE`S=9{{QL#^1O@y7`uqR`1PTrh_X!CR3JVVa2=.~^1Ni.4_5%U<0tEr`0}TZb5eWGJCjSTq0s9pI0_ph_2M+}Q_Wc78.EMG.2mA;I{`dg&`2+&_3<ePT0Q39@^a1wx`v.9e1OxmD{|NvS0TulN_WlO;3IPEA2M-Sf{rB_#68-`C{|FWb`}77I`vLI>90U0L0Qds(5ds1A1nU0+0}=NO_zejE8VCys1s(zj0SyiE2J-y*;{@~w1p)8!{POnu^YR7^^%emV4ifnU.gRq;`v&|B_5T9~2.hcO3;z8E0Sxv2_UZx${`mV60srs(_4E(#4gLY<0P+R}@Dvjc`vD9A7yk+i{0aRD5DM}N^Yi@%;{5Xm4e{#;0R8#%1@iq0`VaaR76|+C@$m)#03rDV0SNW|0QLg<7yb1I2.zW4`w9md{sZd@1N;O5.fn7<4H5b6>-P5p.hpk4.*I.}|NI93{0iv=8~*$h0Tl8B@Bjo54g>P`0Q>^;`3&.2`49gA77z^t2>SvA^z;M#0}}oJ1ONd55%>k~{uTlF{15;74EY8U{}2ZP0s9&J4gmxP5&Z7__5Jh&{|O2C0sHR=1O)L9@ACBy>GbaT=Lhxz=>hZe0|)~A2lD^~2>|Q=_zd{}2M-MK`|bAl3i<~M3<U!J@dga@@9Ojo`}F+x{SE~N6%YON2m1dD`1%y{2nh-W5!wk2^9}L&7UcE!
3Jdb=`2hU^@$Loz3jHDV1o{jN3;X{667~290Qv<B0SxsB^9~0M0vPcB`~K|z0^s@d@CNlC82b$d6Yc^1{r36&^b!N^`3Mpg{S5m0^b8RF`uGO.{|E8>|M.gA_~-Kc68!=H^#u6*ANlwI{sjXR^!xho00RLM{`&t22L1*S1_AmG4*m%O{0sB(3ikI2_y-RP2JQ~`695JP{RZy~><IPx022NP|LXPq1OW{K{Ob`G0~G)N`}qX&|L^.)4E6Q(0s{8=5(xhM0r>q44gLihBL@s5.)u&B{stlP`u7J5A`bHc@Btth9Onr8_Za&0^!D@V{0RFE6$1eK8U73d{0|5(_0#zZ`uhz275gI$>lWDv8vXzS`V|%W2L1Zs`x5~Y`1Jbr5C0tZ2<iL__XPs~@%8ln_yz$60QeO4`tbt=2K@*C3Kt9e|NQ;+@COhC_YfBG6#)YT66+8G3;qE20L}LP^yT{c4h#np_xKhF@Banz`wAZg1^NaE2K)a0{0H&`3k((W4G#$Z.E(Dj>irJ;2KosR4i^aD`1lY80_^kV0~_=i_yz|1{tpHN1^)u`0rmd;{{02~3j6^J82SS4^Z*e7_67$J3GoI9@%jDm`wS8S2L1#L6zmB42=fU4>ihfq0TmDi.Fs+y{s{>I{|@^51o#m7>I4A+0RR040QmI#`Sk+t`2_X>0s;&5@CNkr8V3XJ.(zTm4)^Q%{Qvd{<__os.h6hE^XCu!2Kfp13H%HC0|W~F=nE1D6#fGa{SXQG0sIH_67l@-`Uv_E4)*~2{{i_06$uOX009310`mU$74Z7|`2qI+2MhxY{|5Q=0`d>~.fen.6#e}A1PuBQ_5Jq@1O5dB^#K9``U.U00{rv`1ON#B3IPT6@(ly}0RsL5`vDFG-w^o%`3DE|{|NF10{R0K4*~-4|MmG16ZQl93;+Y{69(x9*9!mk1^xZ@`0@Dm@CgI_1Ox8{`R)D%{`C.P2nX-{0`~_9@&*O^{r>L)`Ste-2MGlA1>^h&3jzrR
@%sDt{`&w9`T_6v0rl.$|Kjie1Mw6B5(w)F`vwRB5BdH70}B81`vDIC3lH@G{`B$l4+r-J{p}D6@BbDE^$Yp_{Qn6V@&f_z@&)<.3;_fa.FIf42^#np0S)pQ_~Z})0Q&.5_5T9^{QUs`0t^4}2Jr.A`S$k!{|OBL{Q&m@3H|iz4*dK80|f^L1N;a05f=pl1OOQD)%Xbh`w`v~0tyNZ.*I7f^cUs(`vDC95cdi5`way3_U#Ao5Bm8B2L%Z5=@JVA0`~p%2mJ8.`1||%2@3KC`|kt>1qK5C4DuBQ`Ste=`2zj_`UCL)3<3N2`2`CJ(EJSo0sj00^ZfxD{tW;O5&8xJ0PX|`^$GzF00;j70|4^.{{smL3Je4M0tWj40rv(F0rmg}0{;vL3JCTD0tEd0@Bs7r{`v.50tfy700amM`uh9+1^)*I1o;XG!TkjZ{tEvG1pWR71P1)}3JL!l2mA#B{{92+2mkm2|NHs_`33j`1_Sx~{SE~L3i|%|00jX70Q&&}0t^%c1_J~C^YR7w2m=iK1NsB`0S5m7^8Eb;_5k(#`u6|^&I9`O@&Ww-0{#gE`wjvE1^5H.0}lNG0tEsA_X_^.5c>f8{QLC<`S$t(`vUm}3jp^L009H}5(WAL0R#O60t);8{sjH{{r.B^3<L)Q1q}KF`1bJr^7{Ss0{#3C)dC6n{R9gF{rCR}`vC{^4)qBJ{{s09_X+<54f*g51`P=X2k#OD0{j3B3iuEG1p)@>1`_oY1P1W{^#Jeo0~Gc61qTKR@A(1-1qA&61pNgJ1popG`v(U8_XYgp_5l6(3jq5G1p5T{{Qmj;_x=L#`2Pd@2LJ~50s{l`|NR8@{RR2{`SJnz`veaD{RaK{{R0L02@DGX2n74}`1t.`82AVJ1o;I6^Z*6~`UL.92L=H9=lTBm{R;K~0|NT;`~m{~.hXb06!i-c4fqcL`SSq({Qv^|2lfOH2@3)W{si~=1^omK2N4Pe{sI8>00aB@2>Jg60RI#V{r&$2
>Hq@(3jYWL@(Ta}0sH*{^8)..^8fq(2L1sLCjR&P2Lu233its00tEUA1P25B1_As12.Y8C0SgKZ2KN35_xk(=2m|=+0Rj#J_W%m@_W=n9{0RC70r~+3`vC#~>;wM+3I7NL{Qdg>`~>*{2Lb&A1OosN{ssI8A^iaW4*Uf91NsF30tW;J2m%Ha`uOzu0Rjm6@%IA-2m%BG5f1hJ1o;H*3kL!P`veN{_51q)3jzo1`~UR<@d*hB{sRF42Lu59`3C>{1_uG~@Bt9|5c2)|3Ip&PB>Vgd0SFBH2mb8=0Rr~+{|E;61^oC5.*;W1{uloF{{8$N{pke+1p^BP3I+xE_XP+6`VIKz{Rsm20Q~y(_6Q061_lWP`v&_31_u540tXWF0t6ZT7yk|V5()PF8uI%3{QvU@2><T&^7R7t`xOA||M3X(0s{8>`r`oj1nm9n`S<Vj_yGa|{16BV_6835{r&m|0SW=_0|wpv2l)B}.f.<~5C;hi;_LVR0Q(3002uuZ4fg2v0u1#K9R>OX_xb$o<OuTw68ZxG{_i9M`TYzD><0A({R062{rm$E_5A+<_zep9^9B3=_WcX_2>uHL0SW>D5A+KF{Pzj.2>|;R>;Uig{r>s){PqF%>ktbA3Gngw{{HzF7XAMr`U~{*1pfH-`v(aH|NaU600R#G`~v>!0sj5~0tO8H{Qdg~0SNyG`V0dC4gLQL5Bdc40|5N``TYJ10{;E>01W=+|N09H{tx;31rGE61^f8|_5l3(3-bjC0tWm0`}YS83jX#2{{QwA3jp)|00sd23<ClO4&m.w`~3R>|NRR04*2!^1@ry{|Na5~1_}5B`uzUw`t%6=0tx&32Jra@^8o|-`2YS74f^>J4Fv)Q1P$^S1P2HH7XA494*2l_`vC|14F3i8_Vxej_yG9$2LlJ&6#fAH_y+<82.G813;zT62.+WJ0{jH~0222A0QK|;1o{g9{0aa72Lb!~@cIS_0{;v93j75U`3wFA`w;o@{{{^H1q=rA
@CEt+_zL#^^9K9={`Ljz`UU&~{R;d2{_*|#`~.33>-hry4)5^q1pV~|5dr=M0r~Ul{s#8{0`~y|2@3`M2nG56;`Igt1^WO81O@*H00Rv83I_=N{u=)M`vC#`2MGT6`v(OA{r&j%3JVDO1qcZI{R#U55%LHF0|^EG0r3C@{{jF01qKlS1_A#J3I+oP{rC(O{|NB~`UL<7{0Rd8_Vxz;_y7<G2nYZa{0adH1P1r%2l@j13Izc01pf8;{rUs.00sg90Q&.41@j04_z(T_`Vt8M0ssU2>fs0k1^xU1_U{Az{}ck@`~Ly.2LkvD4EFdB0}BoK@dg.F0SW>60sr;^{|gQa00;E@7yJ+X3=H)9`T`6C0|NO3009O6{_^<p0T=uW1^)s70}Bb}{v!AL|MvUu@~`g=_6+vw_7e#G_yGb1`uz|G3kUP}2@C)R@bCE&{0RmH76$DK`Sc0^{|Nv1=m+)m{`U*u3G)Z_4EP@t`0ENC{|^B8_Wbt>2>tm28u%aq_x|.x{2c`c1Mv.H^z07-0`T|^1ODyv{Q.I01Ofs0>jUo&0`Bkp0u2ZH<_Pl@2oDMZ1pfdA`SADw1PlZF6#WPS_W<rA{__D2_V^0.`t%F`_yqj.`ThL!{0;pF^9Atz{r3+40|)*21Mc|d0r&mr`TX+!{R0UA{PY0u|N0601Qh4^0R-~=`vM9E`u+C%`UV9S1`-kl7WW7P4h!)B0{Ha&00;l-{`m3j|NZ;`4+j|d`w09P|NIH{5eEAM2I~9=2.+=L5)1nX_W%(S`w9&H`U(UE{{#8}0{R6H2mS8^_6zs{5C#kx@&pF|1_k#N1`-JW`wIR4`}6k#5dZ)I>=g0!2>0#w{Qms=@B{kz{09m1|M~d`_6G|P2J-z3{R;{8{}=%K`v(s6_yh|11^x#6{rTn)`uq6@1`PoR0u1^C1@a9T^929*_Xz|50ul%P4gCTE1@!|D3kv%A_XGwG1qAc`2mAjE1qu!J{1*oL1O@c|0|);D{{sO73J.AH
4lDT$^$8sf_XrsI_X-8.2>|;43<CuJ2nizo0Qvq74*CrR7XJSF3G)8{0s{j11OWXD`0xS)4*vu5`w|Kp2mtj32@3@L000UK^$QE_4*dZ6{rn8`{s;N{1_tW.`!50m{|E&2{{#m22mTWU`wRUB0s03B0RRjF0{Qv~1pE>Q6$1SN2lfU34f+BB|Nr_34Ep~K3JVJQ2LBBL|NZg){|y5J1^)yC`3(XD_Wthr@BjW62mk}|^Z@w.6Z-!M^auPQ1^of.`u73*00saC|NRyI{{syB{QUnD2KojI4h8iB2m%cA3+@5&1M&a<^8)Y={R##95(EMQ_X7L.{0j;B0R8_80tE>52LJ!^^Yj4+_yYkJ@%Zow{{{#F`3w&I4F>`X`~Uw92NL}E^9&OE`1up>3i=B668HT65d94M5ex7U{m$z5^z8!r00j^l.il_Q`t%g=`Uo8U69M-I2.hEF4f_Z12LBud2.z)n4GZ%J2m1#90rCt51pxT^2mu5I0{jCB`2zv-0RjdD_yYn2_5}e1`3D071O@#H{{RU3{RI953IqQI1`+-U{R0C71P1}}{s8_G0sjR4_XYe32.PEO0ssB_4*vG{0`mk00`Um@_451y2KM*.1^)pD1_uB5_6Yj;2.F&9@c{z_00j8}>H_}x_W=C|0{RH{01E^I3I_%U0s;^61NjaA{{;8.4E6jC1N{aB{|X8Q2Lbo.`TqO;1qA*40{aII`2qd-0Sf>40sj5~0r&*`0RaI61p5RM00#*Q3<(Jd0R#RB>G=u)2J;04{{sg11`q-W2.78D{{H{{0{H$04-N<a2mt{20s{X90009C1qJ*L`3Lg>`Tqj*0ssmG{Qmv`1p5610SN&P1qJv5`~m>@00aLC00$Be1ONdE0uKTQ`33#`3kdoJ2Kxm5|NH$2|NjO0{RRK_5B&!O0|N>F2mJ#31NZ#`01W^M0tWl&`S|ky`2PS6{{j9A0|x{I`~Lg~`2zs-{0Rg60|o-~{{RO8^aKVN2LuNI3it*I
4E+ZN0|W&F1pNc@00I360{;L94F3WE0sjpL2>t^9`UU^@0s{g32n78C0tN&Q0{a91`26$w{s;>S0{jF5`vw02{tO5N0|^571^)m5`Tz+5`2+L@00{vG|NRC70|EXF{Qm&}0SW;A3jzZG0s#XA00Hd#0{sO41^WyE0Q>|40R0C6{sH~|{RjR01Mm#~2m1Qv0tx{C1^N*B1O)y60tf`~3jzcE1p@`@1pe#}0{RUI00!*>0t5jG0R;vN^#A_){Q3g^`2_#=0|E&J2.PfH0Qdw11nde0{09aF0R{;J1_1^7`2+#^2m|~A1qAo;1pWd4{`~~^0~7Z9{sRs70}u860sR31`T^wv0|5#J1qKrg0R{#6^a20s2KWB=1_%HM1OEN>1O^8J4+{+j{|5sE2J;0I`2_&}{sjdF1ONE`^8N<$1OWI31O@;M^85A$^9K0&^$!C52.P2N`~&&{_X+.I{rU;%0tEp5{{8>_1pWR4@&Wt|_WS+}{s0CA{`&d(0|N#B82=m%2=)W`{qF${`0xV%{{#aD{|N~91orX}1_=iI4iO6Z`2GI|0S@j21rGrW.hgs~`~wB}0qhSN1pxv6`~Un94FVJm{QUO=D*+1fB.$@m{0jyE4($x}_V5J$3Gx;T{0IIC`S}kJ4*dZ5{Pqa^@$w7_`UD044DJc}4+91i@&@e)_zU|1`vDLE_!R`>_!RvF{`U{<|Nj5*`up.q7yA_d5d{nj5%mc1=>!4&3H}B73i9#@0sjE`^!fZ3_5%U{2>SyG0`U#``vd>>2L=)K1P%4~`UD09{{#H>{0a8|`w0C3`|bS${uT=M^bZ952mJ`^2mAB-2M7583H~1Z4g2{73h(z13<v!K1o`>+0rK.u@d*$F_x~6R{RImN>-hZ*2Ji*<4)^pA015yI2KW8_2mcNL`2GF<6#fhT^zr@`@#YHu_YV!<{Oa-c0QwmZ0RaXK2muW50`c1b5%dQ73iJc({u%=Q2Jis!{oL*b.gs!3^!XGK>;MV..&ucr
2OSgl`vCg&0saRE_vZNn4;dHy0rm_I2lD{+.fU@``r-%x`3nC9_4Wes`S<bu{s9XL0|fQ#^8E|;4*LK8{s-^#4+|Lc>hcKJ{O;-x{0j972l@XJ`W*iT2N3=93Mc*p2lNU2_W=|A_WKw14Ep^A2I>6*.%X>2;o!p;0oDxm0VX>F^zZc72ly2KBh.21A`$=D`soJy4a6kd`Ud+hCm;dN4%rU-^xewc3;zTI90>9i%^Ld$ANcdt_&@&)4+aI*=h_e(%o7ayG6yd33f~X{0Ol#~^ZUOD@%|p_>k~%$<@@=&;OQ0u8qEU)D+c%K@YMqb@YoZ{0TbmC6%+Q#56}7M>&W5YCl3@AK>!L^&>7$Z.CRv_3m(}T{sSiR^Vc2++5H#;82wHD2J!j%1QP}R@dftx78(5z`3n&M{SEo^0R;{J2KxmS_74{B.hXh64D=2Z7yAqcAoTk64h;ST2Iv9j{0t5M2LTin{RjvB01EjB_4Ni2{s{jG1pogJ_yPa=1nBn&2k-k81.~R|{0jR5`UnL50u~Gg^#}|4`2G_52lET~_Y4C83<eVj3i1vD0Q(664gL1.3kwJU4fg;93jhBH0QV0O4F~@17X}0t{|ET}2Mq@b`0fY;.+x<#6Y}^200avS00{j1{Rsp94hIGU0tF5U^auq6{{R8|2Ke&&{s;;T5dZ@P{{#;T`3D36@%#q^`2GwI5c&E9{sIU9`}7S1{t@>20{smS{0aT`0R9300sjU7{R#v6`4#y91PlA~{`vO<1O);E0|x^A{{{T;{sjdI0ssK<2LA>R`vm(32mSa40|@vC;{pW$_y+s|_yPn31pfUC`u+g>.fC}@0tx&3^Zfz-{{j2@0`va|1^Wg10{#T~`3C^`{0#ct0QCL{2mk>E^9A_+0RZ#Z015;F0sj5o0s#mH2>td10sHF)`UC(3@%jJ$^alj>|N8$0`}F`0{Sp8B.gRV<1_A#A2L}oU_W%I_3ibp61^fm70{sOK1Nry.@(KR#{saO20RH*~
-2VRn0{{O50s{U91^)a6{s05-2mu8H0s8R*{Q.345&i)50|o^E{{jI40SW#7_y+(000H;)`~Uz0{{;j30{aC81poO0{R0gK2>%5I{Q36)0tN>W`vn6B{{8s_0rda@1^odC{sjI72mky7`~~>^{{#O72K@m91qAyB^8*C.2>k~D{{#R2{{aF4_yYj{5e5nU|NI061qJ{7^8Ez_1qA#9`vM053<Lk|`wRg93I_!a0ucHL{sH;^`S1Y&0sQ&=0|f#91N-_M{R#Hx{{Qy*1_1^C{0jd42LS&D6a5AX1qA&61PJ^A1qA;E2LuKA1o{92{|5o_`Thb00|)^G01ycS3H|=~0`dU>0|WOA0Q~#^{{R917yJ7G0Qc<n2L}E8|NZ|C0rv3m0Qvv.1^Vdw`3wRF)dl_e{qze01N{K^00#pN{sRX84hsb;3;p~F00aZ>2.GoQ2.hNF{RjUC2LA)}1qbi@2m<>81q%QD{{I9A2LJy8{P+O-00ad6{09611NjFU{`&a(2Lk*3{{996;s5ym{rUY04gmT10}K8O1ONj8^#}><3jPHI0R{W^`vD361^WB{0S*BJ1NsC0`tk<+{QUO_{sH*@|NQm.EfNX%|M&p${|5#50t5o<1q1N={QT<q2lyWh1_TEN0|x8@_V@Gp1ONZ$`UD384EzB0^9Ak94EOp84*~xB0tX5F4F(1X{RjXD2.Pcl00ILD1pWr`3jY543HJ#L5eNbZ5A^~64if_Z3jqc3_zxNd008n1{R9jT1O){GDg6Ez$NTO5`~UXy_6!3B{_z9)@C4NB0Qd+H2ND7D2mA;J1pWF9_6-6B1qTcV2>%cR0s;m80SW*E`v(&M@c0S.3;OgD8ub1e4etZ)^B.~2^!okm;t=!l0`Tbz2Mr4s2L=EQ5cmB60|f2n|Lyb}8wm&Y-1iIx1{v}I1r`}8{TBZG`33z6{NWe^3KjDj6zLKE^DOlY0s0vY@dyMG{ukTt{0IOC2K@RA_z4FS@%#u3`v(5)5eEAX
@b4KX6AJGR6#@M63iSd5@d5(.{^tVX5C{qg-1r+4{__wB6A}CN1N{K`<^KpC0|VFk1o8Oy{v-DV`}z<A1{Dtl1QPWH`3eI8015p9{sIQ}01E&Q1oi*)2@eVW1oIIO0Ra972.qT32JHw5@Bsw{2Js5(5CQ@T-}nv%0`Ug|3<3ZA0{i;.^$z^|0RrOg{`&$B{P_I@2KfO5_6Z680Q&Xr`UV2@^9=*|2.YZB2Kn^}3I+N9{0IL72nPoE_zMI70`~<8{ssgB^8*0@^#ch71o-|0`}Pw51pE5*0Qmd^`~C>}3j+u12.YlE{{{i&1Lpqx1qSv02.hlK_x%L.{sIR8`UeI00sZd@3<LuO5CQQ2^!)(<2.q4~4*muM0{aLF1^);O`~n98{QU0#0|W&E`T+>`{{jE{0Qvy{3H}BE3k3)L{`d>}`v.Q{2Id0)008v>2mS>A_4@<-{S5*D`T_.91O.^+2mlKU3IPBH_yYy|_x$+z{{9F31^)^J|NH_5{|f^9{{#FI{{{U81^NO52Lbs0|NZ^{|NRI51_cB8`T`UJ_zC~=2=xH@1qSg26Yc^3{{0aX`UVO1{0apJ1Ox{34g}~14FLuP`~L*~3j^`|@%{$<1_lNT000690Rs*K{Ra9B{RIE}1pEB}`uhC;_5T3{{rCX_2nPTJ`u-38_yGO@3itm23<mlD0s0C8_WTwD{s9*F.*I+!2>ts41^o925DfeX.*IY+_YUyz`~.a20s#C4`33t52>lWN_yyn(0|Es10r>U;4Eq830{Q&~{sR8.5efbA{`Cp;{s#RO`TG9){`3C*^8y3<1^Na9{{#o_{s933`}_v|1_S^O0RbBe@&x<*4+HP}5(y6d`w9OC1^)m6{{a2_{09CC2mkf={`&X@@A>-r|NHX>`~>{-5&r@T`2G+5^bQIS4*vx0{P_R*+!O@({{Rl+0S*24`v3$1{QURs760`F0|V$0`u_p<@A&-w>HQD&0tX5L`vU.2{ssU45CrA^0Rr{~`u^|)
1p@f|`2qO`1M39-4*LcI00s^N@eL6G0`~X&0Rad6.G63=`}Yd|{sIOE_yzj(0Rj385&`i7_zxfl^#}L%_yGDB0{#sG^#un8`uF_x0RjB;3IhWT1o{L11NQv-0sr{<`1$qw{{aL41_A~P`12PA@eBC|1pEjF5&Z}K3IhH21Of*60S5jC_Xz#@2Mq!K1pWH`1_1{6`~m*_0sRI75%>f4{{#jN01W{B1PTiC1`PxU1p)>F5dH=D`UCp{0tW{M|MvX-1_b}>1^f2}^#S<@`vM6C1poyE{RIR90r~>`{{aI00RI2!{sR920Q>v+`Tzk41O)y8*aQ9l0RR2{0tyKO1q%ZG3kCxD3IYWF3;zHI{|5U62n7NK`T+k21Ni*{1p@x{`S$+*|NQp={{Z{}|NQ|1{r&~~0{a5w1pNd12J-_3@%st@_yhk20|y2J00H~>3k&}E0tW#G4Ga7Q1PA>D5BdTB4gLiE{{r>.`vL;@{`>;~`4IdD1N->.{{s6E1NZp;1q1{50MQK$3Lf.L0|x{J0p|.>1.&O|^a1e(|NQg@0S62O`xFWY`uF(*^#k_s0Qv.A01NaL_$&ti7XJ|Y5DgRt4g>!F5(NAA{QLb1.e6>y9S08g5eWSV_woGz4F.hb2MY`f0t@#8.)nJ*{q+O={__L+_WSw|0R#;91ONW>_yHFO0|E8;Bmnyg2>%HE`}Fzz{r(6I1_2ED2MG}H_XPs^`~3<D`}p<x.Dquw1OEZ}3-}2d0Q>#=0SNjZ`uG3*1p@&A0Ra32{`3b32.6>71qK8F{s;N<1O@s6{s8m+00IRE{{#U82.YQ63Ht&I0R#X90}A~H{RIE>00jU5{sR8__5=d}{s9931pNR40SN*80tfsI0s#L0{|x;B4gcx=_WJt^{0aT}`~L^~`v(L51NQ>%2.zf8{tN^Y`Rx7w3H=lH===Bh`TYe2{2UAN1nUF-0sH.04gdb^{{IC200iz30SW*G{P6+%^$r5~3;G)T4F2`=`2zv`1p5R7
0RR97{s#N%`u_O;0Qdz40s;&50SNT.3<dZA3I75D{`~.9`3V990RaLB|MUX@2m}rK3I6u{3kCrOBLWTf_yZ67`~m;~1p5g8{ssK`{`La)1_$u`0|p8Y`vd(4{QLw4{QU&{0{a99{{Z{^{`U0y1px&D0{H0w_yYnA3IhNA{s930{Qd(1{|)>70{{H{0{;W~{sRF93H$>H`T_d+0|W#500{Z~{rUU#0RjFF{Qmw6_UHxh0Q(F12J`>^{s{d700{a6{rCs.{{8v_{|NZ_00-#u{R9O4{|5v21qJ~G0rLL@0r30@`w$EP`}G0$1_$^D{RIU23I7cF{s8&.3j_-P1p5pM1pEK{`VIvG1O5mN{s{vK`}+3({`UUm`U3d;1N!*`{_^_x`~dw0`Tg<&0r&q0`}O(*`v.C7`~d+8`u_6@3HAH+0tNj1009dM!2%2V{|f>11^@j21^xsD_YU*(3-|v01^)f}{tN~2{rCO=0{;mA{{#R5{Q3a{0t5&L2>t~300j5{1O)8>`~&|10Sf{F`uqR{|N92~0{{a7_y+.52loZ{2mS&F;Qadt1p@>C^8@<@1O@*20sam10rmg;00{jJ0^$A&0|5vE4Da~={rLg)0R#L8{`&Ur1n>R<{{8(71NH0t0RjRD2mJc^1Of&1{QV0A0r~I&1o-&;`1=6;`UeFH{RI^H00js64FdxK2.z-Q0Q~(81@-#``u_I.0saC90R;N}0s#B{0Q3d@009R92Lt)|00a5&2LAj50SO5I|M~(40|EI3_yGm}1^oUE00RI12mk*A{0RN^0R{j4`~.91{`&p|{R9332.7581N;L51nmX}1Ofy43H<~G{RsK~{rvj>{`>;>2Lb~L3H$s5|M~#z2Kw{>`}hL{`v.RD_yq#>`~(8|2LJ{C1Pc8A3jY8A0tEs7|NjR8015>9`UV65{RsR92LJyA3I7EI`u+n03H<^41nvd_`~3_6^Y;7y2L1j31NsRG0qza`_xb+@1OE910QLy={0Z>|
>G=Hq4g~uA0ssgB{_Oz%2loI05D5SV@BR1q0Ra040{-{-0RsC44gLuK{qF.-_XGz5{rwIB`T_p{{{8#~3k>`K^#c0{2LTHJ{{030`~Cy{_W$zu0sIRH2mJa7{|Eg5>HPo%{{{jG{08^~5dr-J{r.FH2LlEP{0IU52n+-X2M+%N3GxX7`~Uv.1pNc~4)^-u3H$>90ucra|MCg|`v.U54f*^23IF~30RRK`2KosA{q+F;00ROD7zF$S`UU#^1pEZ|3<drW`UD6E`uYF__x=O}{s8^|1_b^D0RRI61OM~^_x$_|1P22I@c9Mw1o;O82LuQP`tAV(0{#F52KoC23<dfD|Nj2>3Ip>6_V@(`3IPHH_5l0-@BH}q0s;m51pxH``T_g@^#T6*^aKC-`~(311`hcI0{;R21@!y{{rvz02LA&G@A&`r2l@^B0Q~(6_6rI01pNc<2mbd3`1TD1^Zfz^^Y;Pv_xSJu@ecI_`u_C#.hgG01@0II2I>0)5diw`2Lb~6.g#bc{rv{}@%H@v_yh&{0PqL.1NH(64EYEG_yhwH{{jI9{samX>=6V81^xc@00{^I`1}6$`TP9+|NZt1`~C(85%>N03jzcJ3IX*80|W*I0tE*G4*U2C4D|8^0s;gO_YC;@0s8>^2nF@*`u+p*^$Z3C0`mX;0|Wv4_yZyc{^%C{_5>Oh2=.p!8t.4x6U_t&@%Q`#;29443i1N.8~FD5^Zfu0^8oMz4f+!t1=a5oILH0+80iBA<QnVj2nP`X1s*Q}=p!5VGTayD>-+uYA^;Tp`wa^G-|!Lv`|uA80^<t#{Rrgw1p.y#2-64y>h}u&=n4G#68`-180Gf+^YH!({R#01{s#&N{mldh64V3f2=)X3`2+D00tOE3^amsO1QQPcCI1WY>j3uv5(EhU0}TEA6#)C~1q}M;^XTa6_Xr3D3IO%__W<wr7#8{k2MhWT4fXu@>mmU6@DLUA^ZEbv0{ssa3jOgH>+}Ev@&gF{{TS!%{PPY5
0q5}T^Y9Gh83PIA{O<b~`}*.=`Va#12=V&=0sRR7.*8=v0|5aR{R0FA2@n1I1_JW|4fyr{2mAmC_6r9A000aA2J{X8.+^C_{0am7.*j=2>;e4s0r(07{{!~@1oZ;;3hMU.1_}lJ2KoW.1or>@4f*-(3kUl4{`&&@0QUU+{sIE^`1=V1{rdX*2LuT1{Q&.90{jC23IG235d;hf^a2bA3-<#30{j900s;LK3;+KE1PTQE0sR8_0Qd#}`~e30`S=0.2lxgF00ag1`~wU45e5MH1^fZ~@b2^g{{i|81^f{F1OEK@1_$~A`2X|){RRU02mb*4^#%<C{tE;O2Lk^J0R9012MGcN1^D;-1PliR1p);B3<C-Q`~3#.{`&z10{sL9`wI&C|NR690R#v33iAf{.f.|{1O@#83jh1~`{w}t0sIdG_WJqn1peaw_Z0R92K)5~{txy40{j~c2j&3<5d8J`0RROA_Xhmv<NXT%{`~(0@%#$.@$v=$0`mg+1`7rV{{a#b^8f<z3i|{H^bZXR2MP4=0Rja1`0)Ym{Q3j-{P_(5_wx!23;qQ5{{H*`4GHxE{{aI31Ofv60sQ^{0_^_=1N{dP.*jDz`vU|B0sa5`{rLIw`3MdK.g9Gu_6hw81^xm21_k>02Kxa40Qm.50sa331Ooc$0tE2`1^)Z}0Rag4^!)$;`2Yb0@d5z-0|o^N1_lHB1pEm21N!^-{{aL71O@s70sjO4{r&X>1ONm61_A~S0s9351OWf.1^NL42mbs0@cjP#1po!_00#;B{rCL;01N;5`vLy>`wIX9`2YO+0R{~9`uYS10t5a71p)*80s;X700RB{00IOC1^@v9{{aXG1o`*>`~Cp{2>%BK1O)~G1q%iG{_Y6>2LKZX2KxN`1^fT~0RQd)2Kou{`v30_{r~p`2mkE){|NE)<@@vm1px>Q3-<{D{_6(;0{s635dI7c1pEE`_WTJF3kLlU^8*C@00aT.|Nr;`2K)&42MYQC_V)t.0s;F4
3<.Yf^9KO$0|E&A0Qm(70RIH``vU*(0Qdp~`2qj}.*#k=`2h$93JL%T1_T8N3;g~7`Sl121@`s<0|Na7{|F5U2nPNK2>=2J_6Gd._YVd92loB<1OWs6`33s``~Ug||NjFB1P1^A{{sL51^fjD|NQ~}009LE{00LB>iq)w{`dd@{Qv.8{0aO3{QL+21p)5>{Qv$2{RIL43jF*5{QUj{2mks7`~Ljx0Q~|02l)B.{{jRA1_$~A`2_.00{Q|60{Hd+0R;mG1N!&!1^e>^{P_a|`u7O`0sQ;<000d71Ofj4{R#mB00IC0`2_;}`Tzg`{{a31`u_g~0ssOG0to&F`vU*}{r~_01N8y.1^oUH{ssU43Eu$p1O)&D{}K881qBNa|NjgF1_1m1{_gzy2lxH|1_%WJ0|oT~_yzqC@dEYw01o~6=lTQo@&@$z7V`uC{_Xt(5&Z)B3j_5D1@iX_1OfQ|{OkSh0tyKM@&x}60R#L50SE*B`~v_B_XYq9_Vx7S2nFm4{{aU7_5uP1<oNpS4FC!J_yY_E0sRI1`S}6.{`m&{1pod6{ss8)_Vf1q3jFr.0TKiV`TzRx{_q6@1NZR=2lV<4{T~Ps`uq_J{RjgA7XAzb{SgrJ6bKRm3iSm4<@XH!1qBEX4+{4N{QU9!`uhju4FC8R>JI$__5Jt->F*H-1N#394-WDN68!i4_yOt*^#A|(2=oaF`0M=m4FdZB_YwaN0{{gC0R#m11py2D1`qxQ2L}J|3Hkm3=>qoz{{#aE1poH>0|oj8`~&>_1O5E}@dEq;^#S.{@bL`>^8f`8@e%I`4f_B51PA&E^Zok=2.qZH_xk+.6Z-n(^9lq33Cs};0~rwP9sv;d`|l0._V@_w85jfo1KaBB=>qoe{|F23@*L{>@d@h*@#hcl-w6m8>Gu)+)CuU}84LOe|L*n!6#n+.2^0h%;M@%U2I>L~1L_dw`||q%{rm~_{sjO00QUS12L%8D`1Jtx0sZv<1Pb^60Qmh02L1m8
0|5W}{{im(^#1}2@(Bn40r.5^`UDRB{SWQ|5C97E`uYO.0QC6m0R0UN4+j4S`}X.z0Q&L)9}Elk^!y6=1^){I`V9o_4*~P=1oQ|11PKZ0_W1<}{`~#$`wad4_V^qF^8*9^4Cnh3|J&~h2j2Gs|M.dF>J|a$1_lEc0T2cL2mTTC2KNf@.(PQ(B@X!k`uGFu{{Z&(1^5aI`r-xh`VRZ.1QY8A3H1j81N;H|0RH;.5B~P`_WuF^`u+$23km}G{Qd9}_TKaQ_u&Kr_X7Ix0~P=P{{Iv71_u`PA_N8i3k(SU<M;yq5cm7{4*2y72KWj41O@~J1Nsd64D9s)_XGRy@*4>Z0SpNQ{Rjm20Q3U|.hgV6_7DjB1qT!i.eG>71n~U|@e=9%^%DE.<^KNf_Wl$6_7wRT{|Dg_=jiSe3i1a4{RaId4Ds~`>E-zi0}KcB{N4=n3E}nU@C5Su_zwse|NHRz{tf=;2m=K8_Xzg@7y|tQ0}cuL.)(D>1pEp85cB!%4ipLi{QC3m|MK=00R{F7_yg<~2n+u82oC-L{0RmG3HA5*76$JB0Q>&={`>p^00;&V.*bhJ`TzX%5(^9m_x=F)_V@__5dr`93<eGe00R~d5aamo_VWk){}S~X0|EB|1OE#B0Qmj~_wfJ+`2Y+2;rav@2l)r|{Qd>;00R8|5f=UW{`mRx0{{U401^!c0Qd^|2L}iJ1O)r{0|fZ~`TqY01^)>72M7cE`3.*S2m<@}1oj5^{So~L{`mm^1qA#31O4|7{rd+50Q>_1^92b90`(FC|M~g*2LJm8Aq)ZM{0j#Z1JmmD{1g=U1NQ9v4GRMI1OEy8@d*zi1NQU;<^TKS0toZ%{rwaL6!z%x{pR57*YoEM.EM)3(d-7`*#sj90^|!J2mBfW0RIOC=LrV*4EOf&{rD2<_4xex5cv511qlZI`TzO(0Qvy|5&!r20tEX2{{ig%@b(4x^9Td_{`&9$_WJ(-00Q&>{Q~_70sI8-`Th|62>Ad9_x=g+
3IPEH{PPV74gUrH_Y(RS0uB55`2+3m{{IC20sR5~^8o+.{Qd_600ja10s;Q|2L=lI{{{a30s{mE`T_<0@c{_-{q+U^{saOA1_=QH`1=L}008y;0|ER60005~1p5F2|NH#|1N-*|{saL01N{R51p)W~{R8{_2le*>{s#j62K@f{{{jX41_S&72LJW.0u2HF|NZ{}`2+s@_5T3&{r>.200I8|{Q.5=00aL6`T+$03IX>5|NZ;|1o;610Q&(200#dH0rm;`{s#a81OWW{^aA|&3i<>7|Lpnz1r`GQ^#}a;1O4|51Ox>F3I7NA_5kww_6Gy{4fz883Hbs21p)N~`SR%k^$7L+><tO{`Rxe&_V*hE1oZ(B2K5LM4fg;52KoQ@{Sy22`~Cz3{R9H|0Qm_82MGTD015*B@dE(>{r3Io1OD^@1p@X31O)#6`v3<3_wxbs3<V1X1qlfL{`v&.`2GR``34XG1N{C63H<!*3HSmD1@QR*`UeC3_5b.w`TPO={{Qm>{{RFB1N8v<2n6>20`&*|1pov4{r>#$2M7B20}J{G{sI9D2K4>^0sjE.3IqZB{R;aG@(u^=4)p&84hr@51r7lC`33p_`uq$D{s##C{{;dG3;zBI0tEsC{`&j{2l@*G`T6_z_XGI*1n~$1{s961_yPU*|M~Rt`v&(41Of;R0r2<#=K}`$0rw66{saFJ^$Y>`4)*x`4g>!F{toyE`2zd~1N;RA_6Gh0|NH$81^osC0Qvq33j6~L|N09V@c#GZ{R89$00Q;q3GWU7{{Q#-@AL!mEdmb`0{H|32<Zax0s<250|xBt0U!GT0u2=P^a}g__5uY79v1it01x^D1^M#u1^xr.0R#~Q1m^$z1oI0A1_k;B0{{E({Qm<7`}P3<_5%U}1qA#8{`33`1qJ~H^ZoYw|MLU&0t@>81@rO*`33X<2>b^74*>@c@&*bB{QM354EO{G0RIE~{s9I00tNg40092=_x=F@0Q>y`0}TWN{Rs05^#cC.
2>9>.{`~#<1qK5D_6+.3{`meB{s9CC0R#LF_67I@00jg4`v3U+0sa6A^$Yv+0O|P=1_Js32L}5A`Th3_1p^8H`3M612n7TR3Iq5K{{IC51or;<{r(0A0sRL6@BaD%0tEg7{rv(80s`>`0Q>{`_V^180|N8|0|oyH1_AvD`27L.0|5mK2.z@O|M~X{{sQ{_2nGBF4Fv)B`UL$0`VI;K{r>+100H{{`Ro7(`Uw5|@9_QuA^-vl3ib{04*LEC2>|#I1o{LD1^fj6`TYCq^Y#Y~GVb;X3IF^62KNF4^Z5S>@fi#X9tsf+1pWH@^ZW+z^8D`$0rdC$7WMh{BM##T0s8U;_y+R<5A*>91o{B>_W23){`~R)1o!.31Q7rL_z3.5^!).=@df(<1PJx|2L${9{{#N.`1cL_{P+q35AX#52mkW`{Qm&;`2+n1{Qvs|`}+j=0S5Z{69@SA4gwVu00;pA_5leA1Ox;J_5=6;`Tzj}{R0LE{r~^|_xb$>`VkcZ|NH#_{P_3.{Q2_w`Tz<30|fsB0RIUB1_A#10s#OF@dN<{{P+X.0|fj8`}_b13JD4W3I+BD{P+h02mt~42.zoM5djPU{sjj7{qhR__67m>2l)K@_4NS+`~3v@_WBC<{|Nm6`2hC*0R#N|_XPw02>}cN{sRF23kCHC0R;OC2m=2A1_1yA@CW.+{QLa^1OE*J3;F%}|N8p>0R;Q@`}G6=2n7uU{RaaF0{{95_y+P5`VRT={Rsd5{`~;.00#gG{R9U9`2G9.1N;8~01XTM@&W+`{{aC44EzED1`GuO_y7U;1OWmE`vUt31^xZ{1OWH{3jp^5`u+;|0Qva^`}Y3<00{W{{s096|NQ|10rUe4{RsI21Ni*`2lxN}2nqA_2m1i`2K@C11@8s|2mJ#C1pxv3`v3j`1^xvH{P+9(`wR>F{s9600tNB_@BIDv3jYrI`T7L|@(ua#0|o~J2KM&@{r.B^{`d#_{R9O83I_uO{SF5H_!0#9^Zy0*
3k&}G{rdm=00R5{2@L}R{_+6_1^fR61poa1`vmp}`vMRJ^z`}+{QCq6{0IXY2>Sg2`vwB__5J.&0{jLA<pll+0{;5={`my.1NH#__6834_Xz.F{|oo~0{a2~5&!=C`vdt5{{aR92nr1c{0j;H0}K8B`v>.8^alq0`1}O|`v.912L1j1`2-0B|NHy{{R{yA^!fboDD3_d2=xv53IG2Y_YVFE4D1L301NgF=l=HR`Ue9P6ZG;45B~4{0{0FN4e|Z(02=NO9ttJ=5B&i7_3a4i6Y~WQ0p<G)8S)1YG5O{a1r`Db`v2_u4EG5E1.~a+1O5c}2><^G1_J#M1`7B70R8p<0Rs60_yX|v2.h21{R{gF_6Ym;_XGp<{Qe9K2KNN~2K@E<`2_g(`}hP61^)pF_yi383;O;22nG7|1^Ws70}T5Q.f(f6@B9t%|M~p`2m}NN0Q.2;1o!v<1qucO01Nuf1PS!{.+5.^_WuF&`TY0w2>by501fy92n_`L`0WV&5CH7;0{H&_^a%I@0RRUG{Qm(A3IqQM0|x{R1pEa90Rj03^z{z$0RRL3`2q$9`~Ly~2><W&0|5!~_z3Xv1QGW3`ws^L^ZWz&`ULv`{rmX=0|)~J1`h`X0R9R72m<^61NZ(1^ab_;{R;>S`u_9=2l@K~`~(O51_%HR0t5mL@&FL|_y_d$`~l$m`w#W-`t|(y2@3fP0RQ^>6bbYf`x^lZ@Z$mF{Qm{^1L*np85aHT2L=BF;q.Ie^7R1;8}SPh4-N<h2lxdK_4NV-{rMUF4gvuK1OE^A{T~ks76kMJ{RRFG1o!{}{0IN~1q1{G{P6tw`}qeL@CEn`0`&.85e5MP{`&m`{Qds.0r&#^1NZ+12MYNF{|pN9{uBQK^92U@2>AH%2L%N8`U3m.2le^>{`&d{0R{pH0sjU0{q+Y1{rm#`{sRmT0Q>^~1^@c_00I9C{{H<50|x^B1pNL4`2PR.0Sf#D{Rsa50R#N}{{a04`vv&^{rvv^1OEN}
{{#O40|xv8_5}p{0saO50Qv+30RRL4{RRL9_yPg.`~Lm|{`>z60SN~9{`&v+3Iq87|NQ;`1Oo*A0Rsa92mS;05d8iD0sa63`u+a{009L9`U3;``2h6>000I72>tp2`~dd=0Q>*}0SE*E0P+O{1p)g23HA#3@&^402m1B@0Sx}-_5}g}4Gahd{|EjM1Oo;H`tk4l{Pzh61N#K@{|5y8`u6tt0SN~F^a2+8{reI800jX01N`<5`T*.u3=8}B1pf950RR8.1Oxd4{`U3;{{IE}0}J~D`2z+A_x$(s^a1z){{95(`2`UP0R{c.00Q#{_W=F-1^@E@`40dM3;+lI1OWI33kv!A0Q>R>{00X9_5l6@{{99F0sI9B2Lb;82m%TH|M>w2_X`Z^1N;C20|E&L3kL%R|NR2{1pfd4{ssaH`UMIM0Rsj32LToO1ql552>k*C{{;gC{sZ^^1p5O500IdJ`~(34{s#a40{{B^`T_|50sjgA1PA*E1P28L{r(C9{Q3F(1^)s4{RRaG1pxyG0Qd+E2n7B6`3MOA{sRm2{RRH{1_B8G1P2EB2L=KF1^oU1{{#N~{rCV40Rj#G1^fs6{sH.00sHw8_y!I30Q~;_`2hX~`3eRM{`Uj{0{!{~_68Li0SWgD5AXXH|Mv+7`2h#^{{H#|.&%5l`}_jx>-PH(837Fl5DN<K3lHu15%}-`2NU.~8SVt`5bGEK4hH!O-u3bw1O5Nu`xpS~>i7Qt@gD8r4Ep>7`2zS1`UV0E1N`.3^8*C`2l4q1`||.%{s#v2`2GI`_5BP1.D_!y0|o~M0tNE@>IVM)0rvg(`v(H|4hr`31^Ny9`}hO^=kW*x1PKQD`v>;}^ZEt!_Y4F9`S}t4@&*k91p)#G`2Y_63<mEE0}KrG|Mdt41`r1r0t5yb0uBZU3KI_b4F.VX1^V{-3kU7|1PSi^4E_TF{O=0^0|fyD{|*8L_Xhk00s#H`^$+*|_6!UC022oc0`(I8`2q|40Q>~|{rm0&
3=Q!F1OxsE2KWB>1_K2B{Rb2A1o{H_`TGO-`vLa+5(EGg|MvF)2^8=O3HJ;00qqL@@(};~^#u3~{R9Q;`uqI|`2q*~2LJr~0ssy6^z{h&75)SS0QLFx{SXZS{`CtI0`&>#@gV^O_Zcek@CFMG`Thg>5cdf4^C$Zi0R!sy01pc2@AUo-4CeO*0^|+(04W9l@e~mK{q_O+1T6*m4;1YM=K~A_3K{qI^APd).Dqoz_7DXH{Py+$6$JnZ1_%l5`1bw+1M>#{_yPnD`}7I%^$X+q_Ve@=3JD4I_5}C(@az-<3JVM50{;y24*>T2{rCv>_4W}A{Rs9B{|w>+_xJ7r1_S*30PP160`>d~2L1d32Lc5H3<~`M`~d>{0RI021_1gU_yz(I00aX61OONU2M7WA2Lbp4`2-35{rmg=|N9602.7HN{tE#C`27s|^#=s_0tpHJ0tpKN{RRmJ2@C!R{{9F4{{Q{}3jY2C{sI344ha1O0sICI0|EpC_XGU_0{;X7`~~{^2l@;K1p)*C5(@tM0|W>8|M>m_`St+=2KoO41qTEH0Q.36`~C(B1_lNG{QwFD_5l6{`V9L6{QLj._5c3@;sFTx{s;H{59$*U1`7!Y@$MD&016iO8}$qI@d^a*`w{m49peTI5%UW12K4a|{|4^*`SbSt0oVcm4elZa5&#Jt&<6Y*{R0aA)Aj`Y>f`tJ@)ZOB_UQWe`VR9L_5}R@{Pz9)0s0R93HJH=3-S;8_WcR^3;hla_y7X=_4oY#1poU50R;O4.hW<>@&*a~`~VL92=Mjy3-JjA2Lb>J4EP2D^$P^`^a1qz=K%l$1q2ZQ^#ck6{Q>#.`2hd>`TYk0|Nr{`0R;#P0{;I01^xpT_x=F%{{jLA0R;gC0{{mC_XGd{1O@^B1^fH@0S5&C{`mn3`~&v>`vUm;`~v^`|NRC31P1>D_5=R_2LSx|009OC`vU;|{sjOB00jX6_Wu3@{QwC70|5g00|EW_0RsW|_W}h10RaI50s;a7
3<LlB3;YKC`u_d}{Qdj<00II10Rjj4`}zL^1_A{G2Lt&800#jA0RIE~0SEg7|NQ>}`~&_41^oo@0`~t30rd3){uKTP`1=9(2MPn~4+#1Q0{{UH2._555b+H90`ds=|N0630RsE~0tfr{`uzk01q~1N`wSKS^ZFJM`vCR|0sjI0@do<#4*LfN{rmR*1^5CK`u_L>1N;5_1P25I{qp|;0t*HG`TqL<`vVaK0R;Z_|N8j-1pxR53H|a1`3d#{{RRmQ1_A#13Iq26{Ppk*_7D5`2Kf5=0`>k01Ofv2{sspH2>1l_{QCX~3IGZH0{{H``T+y`^aKO~{sjB_2mAs8|NR5.{s0F8`~d+3|M~p.{{R2}`Thk4`2z$2{s8^{0R;d30|ovD1o{X5|NR600s{X70RaF5{|NyC0{aF10tNs5|NQ;^0Rjv20R!{{0sjL3^Z)|^1ONdM{{j910RRE^{08^@0R8^~00#d40|);8`2GU}{rLa^0s#a30{aF2{rLm}00063{{aL3{Qw323k3rK1Oo#7`~L&}0|oj50r&_00s{gG{RIUH`~&(3{{I302mKBS0{;2_2n7o1{R#^C_x<<)`2Fqs_x|.@1q27~5CQ`U|NjQ}2muB5{|Es1{Pgnt3IhcN00Hj>{0aB;2nGD|`vC+A^$qn0{}2HG4F3K8`UU~^3<38K`1$_*{rUn20RHs$`TYY52@wMn@b.b-4h8M~`uzC!2nOlz^Z^D3`t}9_0|E>D0SE#I0s{E|_xl6;`}qF<`1}P2`vUv|{|@!`_yGn20Q&~`0RQ(00s8;}{Pzp{1^fO7{{R2)0|o#41_J)|1p^TZ`~w63{Q>j_0s{d95(NPK{s035{sRO82L1j0{Q>#.2m$Z@0Qmg@0{Z*_^#cO`2ml8C1qb~7`~m(11nl$%{{8gq0Qv&``1}0*1^)g5{RIFA1_A>M1o{c|0SN#D`~e010|pHN{ssX4{Q>|23IP290Ra670Qvp@|M>+40sRC6{{Z;.1p)&7
5dQ}P{Q&p{`2+t4{{;sN0R#U61OEm1{|ONM{sHj~3j6X80t^QR=@0(=`Val{_xK6*.*kM6`S<$$4fPHL{reR92>$Zw2kQp@4F(AC1NH;-0Q(C85CZ%D@BI841oryu4io(M^ZNJ;@eBz6{r>R@^#u440sI5^_X7O|`|bb-1O4>v_wNA$@B#q=_52F``2Y$D`2F<^{RjpA@B0J=00sQ`1^oH*4*&uO_zeC10{;j30{sgF`~3a-0tEW.{{Q&~@%ab&_z.i}{{RC1.*;!B1oZ^{1pWj1<Ocl#`1}F<`vVIE015*20s;W$1^@sB{{{yD0s{dB)%*bR|Nr~^{s8_30Q~<20Q&|D|NZd^`u+e00{sdL2>%BG`2hg|`}qe9{s#)(1q1T_0R9d40Q>_30RH>}0TcuR{{{mD1p)#B3HJd8{RjI4_5lR}`27L*{{{U92K@W{6Z`)N{{IO32=)F60|Ep5|Na9B_5=L|0t5*5|M~_B1P1*61ONR82KfN._xAk+1OEUG@&No9`R)t%2>I>>`Su11`u7A9{r&*_`}GYH@9+Ns1|t6sAr1T{4fP2I`V;vF1ojB`6#Dq~{Pp<;4d(#@3IzHt1PccP`~.^4><9z%+!P4>^A7>>2>kf~;2I12`v3m`_yGM00RI3700;^a=>7=v^#>IP1NaL91OWaB3k&-U4A}(%_xThI0~z=K|M&O={QCv.1mp<z1@s*Q5B>xG>;U==1Pu4~^AG&{+3@@Q=M._`1MvF*^a}k30RaC3`uzv}1p52}{r&>+0|x^E1^)Z;0|gZM{RIm90R8p<0|5d54+8`J{Q(03{QUd.0s8*_1qS{60RZp-|Nj32|N8#@1pWX6{{j301qS~9{09911pD^{00jB`0rmp}{sII52L1d6`~3zI1OfpE0si~~0tg2M{r.CD0|W&F1N#62{rdv_3jYH8{{#L5|NHy+1N!_01qA{E`u_v^1^)y5`~w3A0tNp7`~w32{0RRD1PlHD0Ra8._5lIx1pfE^
4g3EB10Dtn@Ad}({16QO8~F<K`3(675d`x67v~8H1M&+42K)8!_X-F72mK57|Ka@m{QL<53jYKP@cs!N1N;g6`vCw0<^A#V.EnM(>j>!%^8ox82>bs9@BaG&`s4@s{Q~#%3-|~D`~mtA2KfUC{0#yJ{08.14FdWI-vj#%`v&>>_Wc0<0rwIB1Pl5A`vC.34gdTL1O5j5`~CR$@dpL+=LP}.0to&00R063`~LkC1OEX7_yY<4`2+<7{|5r~1OEg90ssC2`vUvm0RsU7{{jL300I32^7{k{`~Us|{{;O10|5U00s{d80|Ns8`~Cp`0{;X70{{6000RO60sH{}{{jB_0Q~y}0{;v7{sI05`uqC)_WlR~0sjI83IPHK0|WyH00a31{`>m_{rvv{2Lk;F@%sM&`~m.2{00C33Hbg2`1=0;1ONvA0|oj00RaC0^#lF`1Ofv90RR8~0Q>+0`U.d92L%5G0s{O7{{a321O5L91rP}m2k!v`3i<~23jPoZ{QU*~0Soa21q1pC3H<==76bnX1q}W92mkp32.z53_yhO*3IPoO+X@8-3<&}K1^fg9^#}j`_yza_`T7C.3i|c~`~.8}3<CNK{rdk10{96I3;O~8{Q3h0{`(8@|Mv#=0QvR>{sIaB5dZi8<O~P@^!ow}0tp281@;625e4b=@(B0z`UwO6{`mR$3jG56`3n341.~a&^Zo.{_xSes0}%iP`xFKH5*QB$0Tmtq{sji~2L2fh|NH(6^dbZh5DfPT6YT^E3;hD}3lIGQ3<~@V5(Ebi5%~QD2K@aD_y+a^.feB3{pSJ$`Wy-z1^g2d0|EU02LK=f2K@c&{uKcJ4FT=|4GRbc`Ueg4_znQ`_6h_T{{a2}{sa8+2Kejy`~V3D6Z`<+_YC>{0`~y.3HSW<1o!~}75o$z`Tp|+<LmYa0Q&_4{|^2I_Vo=7_4)hw1_u-Z`~w8-2L$;G5(e!A{_p<$`3La.2MGNE`~v&<2>${G1^M*^{{-y<{{9I3
_x}hD_5}$72m<;E0RsX6`u+n3`vdys0|W&M0sRE|`Ud{~0ssC3{`LR.3;h5B1NZd+_XGh83DN%t{savD<.a0f{rU6<1_S>S4+{G51_bov`uzb20SX5R`2qw8{0Iab73u{13JCrN{RsgJ{0jd7>IK*B0|^TP9|{5D0tx;C|Mdd`3IO{25dQY|0{Pej`wIvB7xe`I@ecz80s8g>8u<MN5%&EJ5((%E01x;40`>w31OoUF{2c@S+WQUx{M-Z$2._!W_X-9D_Yw*W><ab%1^NvL7#|Ml0SFEZ2K@Q<4h{DP4EFvA^9alO2n7cV2J7w&@emUF2>a{+1N!&)75oMm6bR+v{tFEp`u+VB`UMaK{}%%Z9`^wG1mg<~2N4YS3I_ri_5%n5`2iQy7z7Oj6&48f0uu@c0|EK)3k3fM5dZiP>lwuS4iyb7009H|_x1z=^ZEt%1^NT>|MCI>00jB~0Q&a+_WAx3`vCj}2mSp1`vdy>{{i^.1OWa3_z4L50S5m80r>g}{}b>G2>$;2`SlC_{{RB{2>%EJ0{Z~^{rvp<0s{&E1s.$S0PG9|1OyHM|N9c~1NsB+`27C$1o-~(2M6~22ln6x`1}j+)A{b|=>+}${r~*~`|kn+0R;*K=>+i&_Wkn!<L(9z`}Xkx1M&d^2L}KD_xu6$0s=S$`~dpc4Cwm``Um>={^$M!0|Na10R;U81_Sl`_6!2`0Qdg^0Sf~L3JmZ82LA>W4Ep~3`vC_34F3%V0`L9+2oVeZ5dRPa5)T6U_zDI61Ofg51_lHR2mcHF0sX`W`2z|K|LO}11rz)9>iP5q.)38#{{I004h8lC_W1!G3;^{40S5{Q2><vB2=)&c2lV^){PqO>3<L@d0P*tz0Q~pE1_uTJ85IfT1PA;I0R;#J3jqTC0R<8R{r|%P3j+=j1q1m10SprY0RRF4{|o~J0s{F30r&$A^9b+(2n7QD`Tzz3{09g8{r&(B2>A;N_5t|^1^);F_W=U^4FviA0R8^.1N#CC
1p)j02K@H=@ca4u_6Py||NR311Oog7_5%ME`T_#|0T2HT{R;vF2L}oX2Mr1Q{09{U0R;00{SE#K2>|*G3H|~34GRJl1PcZK{s#X62lD#.0|Wa9{sZ#|`}zn3_wfb@`v.LY3IhiZ`~m<70|^-f{0Im200RLE1PllG3laqh{s$QO`ve&M1_cZN0|EjI{RajZ{09LD{RRFB2>k#42.+!P0SpED{sI352lWRB74-WL^$+;}3G@m90O<$^0SfyB3;+rX2LS~N3Gol{3;+P@000301P}B3{r.I5`WGD%_zes3`UnyL{q*qz0}S^J1_k{94gC!Z{s;W@6BY;s2>=ob1^oj082Atj3<3iV{`&L*|L*w`@$&@x`4a#L0`vO=1P28B0tf^A3I+T81o!*|{sIX50Qds~0rvs>3JU}Q1_1;9{{;N`0tWvI3H$&H`v&~{0R0L7`UCz00RaU6`~C_Q{rm#}^AH380|f*A4+01R`2h+20So&N00#&I{rvv;`~m;_2>SU34EFx{{00sA{0jmC|Ns2${sjvP`V92(00#dG0{Q_65()YR`2zd<`3D5}@C5+@1^NL1{`UO@_xlG9^9uv{{PO.`1N{FB0|5B@_6r94=mG=@`uh9${Pz6)1^M^m2m$)^|NZq0|NI2}1_lHJ_W}C`2.qS|{`dz21N{I71OEH|.*Rq<1_B8C0QmX`{Q>|B{Pq3)5C9GP`~U.9`~nLA4g>lB@&o_+1Ox^O1^)&A1NjL83Hb*E2loa51p5XC{Q~{;3Htg40|)v1`u_w01p@*G_Wt+){Q~;(`}zS30s0033H}QL0S5>7{RRR72KN35{{;p6`vv>@0SxsB1rqJ.{r~_00tfj50tEj4{{jL03knMQ{tE&A2LS#72LAf}`1}R``v3p`|Mdh03;zQ23JC`M1Ox>J0|5U9009C6_z4OH0ssF4{sI343kC=Y`vM612Lbu}1rGTL0s8^`00RC34g~=S3=0MT{s{X6{`mj_`3(X20`&s`2.O{F
.*0P$@d^b20s{gB0s;gI4Gi-11PKHM0{rOq`1TL>4)Os85dH=K0R;H~`u_C%1NH;~|M&p~{{sXE0Qd3&{sII95exqR^8)<>|Nry!`t0)l1_tT|2m1u~_yG|A0tN*92LAp2{`.F90{sR20{#g8{0RmP0rmj>2K@U82Ke~.`T_R%{rdR={RaC0{{s63{RIsE2Lk*5{`>~^`UCy|@d5_.{{Z#.2KfpA1poa7_X_;`_xb_^0|5Q^@(cF<_zd+0`VRgN{Q~&-0|WZ|2MYN94h9PQ1O5mX.)M4@1ONvB`~nIF1_k>C3<vo3{`v#|3;z-a00{~D^Zx_*1PA*B5efhQ0|^HF3jON+1P256{QvR@@(cg_@%Rb<_W1b%5eWAA0RQy+{{;p90tx{6_V@$+00;;H00Qy=1pWpL2ow4D`U3p_0RjXH0t)p2`TPp@2L0#h{r(U8`27701_c2O3-<l+`w0a94Eg;6`3>^}`~m_D_5$|}00He783FPP3Gw>%^bz&-_V4cR<__%d3GD9&{`nId6AK3x2>AN*`u+Rq0O#`-4hjS4(Eu6y0TTNB00tTw2O9ej{R9XQ0qqg^{s!a+9s2(L`3.UU`v.331}y~%5B3BI{p1%5{`}|p_xc3;`R@D-.+XPN9RK|W^9An^`}FY%1{DwO2qX~!3L*pq3hn>`1@#IM0Q>O;`~Um@=Jx#p^6dB!82$VT.fL!x.ga<^6B!2U`u!38{tx^F0}BW476|S64EXr=5(EYE0SyB0{R9H>`~wO6^86G8015l@3Hbd70OIWp2jTnz_yYq5>m>l@`~VLM0sR8~0|F245$_T4<LCqg9t`~c`}zXtGWY5P3l{kK{^SoA1^My+7~UN65(NbH6dwQw1pf8z<_G@z.icy+3>YOM@&OhD`S1|}4+IVk``qab|M~O^.hO^t2Knv!1O4wL+X)5r>f`g<`Rxnf5&i)R2=@)(DF^Zk{}>Dk{rn6V4Eg;D2i+U^0}&MU4-^Ie`S$hn^$pzt{TuN8
`3VRD1r!qh1M~#*3<LcV^y%yq.fmTk@BkRq`t|Pv2nzoC;`sXY=kWsW0_gz=><9w*2kG_dA@l+5{0j)|`SJ_=0Q>v_4*%}~1o`|D865or^dtHJ1N!^y*&OZs{}&$h{0A5A3E3hn2iflz_Uz;O;|v4;<tzf-`SunH{}25N.h5wl2<H3h-qREv2.OjM`3C;@9sU#e@Co|$1qLJg2=M>^ALae;`||Y#1qlib^&t5T.DPHn.<WrF0S^@a67K{C4EPuo^5+8~8U5-23jgg5-39C41O@>K3;O*S-V+V!6z2op>hJpF1_KTa01@~K>hlBs2<8X|^Sbx{1QPrQ-zM.}0|yxU`1Se=3i13G8V}(I3iAI6`tSh^{|(^x_XP6*`R@h!_Yx8G_yFeX5c2mN.g0T25efnA9`*zJ4;Tjj.-c&>0TAH&^#KG4{L%d54G94I4CopG;Rg-;07Aw2`34sQ_~rcu_Ym;VH30YB*BIvy{Qwya`WXe>0LKd*BD>=V_2=;F6&M8q0Wb2=;rSsO2LJ8+CLjF&`3d^w;SCx6BJ~0q{_zwG{|5g91_lTU_W%I@2n_=E008>{1o#N+00H*|4E_840{Qm>3IO~4>jw`5`u_U`4g&@S{09C51^xN~^#=a^{qq6{1P2BI`|tSs_Xqv}1^Myy0R9I0{{I692MhWM{Rad3.*j|}5(oSi000T>`u+z82@wer`uGeL1rP-i`2Gs{4*m!L76b4B4FCB50}Jc_1^Na1{O}V70|NW{`1u0{`27m%2nY=N{0aO6_YeOD3=9wo2mlQA{Qv#)2n+cA008>{`~Lm_00sF61@`_8`UCy}{|Nf}2LT8C2.7cK2>JZ`{qF.&0Q>p;{saX800#m05d8l800065@bw4$`v.330|5C2008^|0ssO9`v3|2{{#F72K)d0{Qm;}0{;X81o#910|oj1{RsRI0{i#|1p@*D{qy(r_yqk75c&lD1qJ*4{Sp8F`U(603j_TI^$qR_|NR2|{00a9`3m_1
`~.B}0Q>&}4Cwg)^#K6^1p)^K`2+j}=<@;$@cjb!`r-@_0rLFx;S>%D.G+UF^x^*$0_zCz2N.bJ|0we)8~*(A{TcBD`0M@!9peS~0O$Pu`x5~H4HpV0_52SG`x+4B{|)^9&<YLm2N.$h^Z@w<!w>EK^z-)u{RIB@`{@c81nTny.+z6A4HpL;1Mlnm0{Q^_^A!{c5djh!0P_MM{{-Uo3-t2)2LJZ+3Gep^`~eRG1r7rj2MO~L0tyH6^ace4(D.-X_Z|WJ5f1YM<_-Q01OEI2`Tqj*5Ap*5{`Un62.G8E^bGU{3H$u;_X7F|2l)66{TK}b`2Y0u<pccq`UwO21M34C=.De^|Ni0)0s{aB0{9OH{{;u~0qyty68#Gb1p5Z*1qAp1^au1M%Hsk7_VFP1{2LPa1kv*L*E-`0<`V+~^5*ym*az.VNgn6g2sZRJ8|(Mu>^th<<hvpl6x;I%>j&xFA`}fH`UvJW`}{@!2QdZ50UhWJ(jg)C4iP8y4E*jO!zBC+`~eR7^#=$82l@K_01E^B0|xy41_uN30Sf~3`11q.2.hcC_YMaE;|2u;{RIgE`~(C83H1pI_5}F`_5%3#1pE944FmZB{s|TQ1p@&G0}cxO1q24{`}7R`{}BZH1qb>C`TPO%0s;2}2=4{_{sam801E~R3+M+A1r7xT_y+w35A_2I0t5OB2KoT.^%VOK^bZE_4DR^@{QCU;0S5jA`2_F!{R0RH{s09B`2qnB`}_YM3i|v80rm;.`uG1M>-hrq`}zCv{p|k=7$E-s>;nPt{P+k00Sf{R2J{a06!rKJ`v&mz{|NRE<`wx5<^==z4=V-;`TPO.0u|*MA_.*Q_Vp0@5d`<<0~h-o9q;`4`3Cp`1.B(|68!xT.*t3}`1Aw<1qliV7%m0-^#2U~`w8_A`u_^~.&lHs`~V64^a}j|3jhTK`}^zr_w4fi0T3Y$_wW.=0~PfQ90t|@0S_7O3jq1#{0;pn67v503Ht>566FN{@$v^32mbr>
|MU3__!I;J6B8Br_4EG||LOVwCk6rh`0)M*Gt>P72nrSO3ismu-V+4}=@K0L7abc71N8j&0|M^$69Vl80N(rTBJuFxBo^``731;=`~dm_8s!QK`~~w7_xJwq0Sx^I{|Wy14h0VX`uzg~0q^.b9}n^j1MvU^4(<Z;{t*Q70|)~B.IH3E=L7-r0tgWQ0rv^>3<&N49scVE1ndCr75D%53=#Vo5$gN~{rUg}66**E1_t{U5CQ`b8w3XY`}za@=<W^r{SEd23;*~50tfIJ0|E~f1qB8M0tN#7{R;Q>|MLt52oV1F1oZ3m`4IU2_WA.=3jYrH2L1H;1oa3P0O|zv`V9&M{s8*}>IC}(-2)XOG56vO@$T>C2Pyse=@I.`0_+6.3fbxgG5Yra0`&A7BD.Az2L}`T^%CL>!2c=);X4ZdEAJfJ{p9=x3i15o%<vlm1INPw9s>ODGXm-x_!r;vBK__I64dPz3<&-b^8y9|`~UO;0RIH}{R8|51N{N=`vv_00|EFC6#EDO3IPHI^9A|<`V9sH0t^rY4)+HC1_|{3{SNl|{}%iK3kD7R1_KBA3<3@S0u2cU|NQ{*{PF.+`T+j<^ZxPv0QmOu{sR9C2>k&0`~(L30SO5W_yq*_`3DOB^a}h0{QCs{4f_KE`}X_<01x*71pWK<_U{V>5CQ)B0Qv$9{Qdg){R9dL{{06O2>kyD01g8h1_%4~`~m~|*7ynU0sH{@0{{T~_X7O|==|;t2JH3%_X_{;{r>p^`U.B@^#&C92Knap{q_.E5e@C~0PXAq_TBdK`xO82|KtrD#QYWg1rr$$2K5y*76TXk1_lEH{Qdv(`WpKZ4FU1{`~U+A_xu6|0}cuG^#BC}59|5%4g&845A*N^0|XNP2oVwl@ciri4CWgC5(ND20^HsD`~T|@^CJcR`1dFe&;k_m1QjI-3GE*e1oZ.42lN8~_6Gy^1.vX`@b(b+C-edu{QBzu`5_7f;PUkf9PIb~2.z5L|L*+|{0{gO0Ou0$
2lV*x66_8G9s2m>3=Qn`_WKj.1@Zj+1<4Wf_5>UM1oZ.S3f~YXDd_+H6(j-&0|@in_74RF>kI|(3jX~Q1P}8B_z.d8_x|ns5&`@T2Ltx`3H%Nj0|@>B>g@#Z0Q~Fp1L+b04-f6^`U&9!>H`V=0Rsc_2<#LM=>Gcx`~L.Q0q+hOAoc_X2@d}Q1^xo*`UVaS{R0E>00Q~=1qKoQ{QCk100j*90t)>H0sa631Ooo|1_1*74-D}83Jwbe5E<+O`1S`0{{$Tj2n7`T_2=&P4h;A62Ltg9{{i>@>ihBi_5k+!0R{!~{|E#G^8oZ4xBV8=RPEaU{OADf0Zjq}$@}yK6YUoq3i|s3BmM~6`4sOE^wjeK0Q4L7.g9D|<@g8p{UZDV0u(jq4%7bp8N&zT!uJyT1kdFe0qy`ELFM}T.lkxS4*vz)4FB#B0005~3G)H~1^)^C2Lkv3`w0I60{a652>1l_2LS!}{{H*@_X_.8^!^D6{`&z0{`UR.3HkQ~2le;#0{{#A1^xQ{`~C(30top20s#E|1qA;I2MhxJ{QUR-0R;I2`T`381o#033Ht#80{!*;0t5pE0RjN`2>Sv2{S5d4`1bbs2mb#4{P_6<`UC^|^#%g}_yzt7_yGa}0Q>m$00aU8{`&j`{{8j^@dE.+{SW!}3G@X42ml5E_Wb<(_XGC%1_S}~7Yz0U=mHW1_W=p|@CXng6zu-^`1tke_73R;2k-X*1Ooi{.E(b;00RX34EquY{}TWO4FLuN_Xha``T_m@{1XBG`v&&$=^F;@`u*+z`1>6C3HSW>`veK{_7M&02mJ>D^Xe4u5&`rS3Htc(3-a>z-~j~u_X_#~2NK=#{{b5J3it{T0v7-H2MiDm1quHA|L*Yp2J;LL0|OZb`xp`r`2Y6z_zm&@@CexS1@8v`2=f9V`waU5`Ud_1<^lc-3<Br.2@CiG3IF&02>bW.5BvH4_zMaA0SEN*0{964.D+x$`VR*L0{{U9{tfpE;Q<H!`Tqq6{ss^a
{S^!f_zD001pDs*{|4>`1_1r=0tFK57yJtD0`3I`=n4P.Ap-LO{S5sK_5K6{{{#a7`uF()2.6#72mk)}_Vn@u_5b++{RaZ}1pEmA|NjL2{tXEY{{spR0|5*2`~>+3{R{*D`vdd+2J!&%`vUU;{{{T&5DWqa4E+NQ1pV^.A_(OD1N{B~`~d{%`~.03`uPa)^797(1_l!P0sH&`;R^)._Xhn22Lb;1`2GV4(DwoU00sjE2MzWG1pWa64Fm=51@Zw06Z{$l`}z3;`W5!+4)g&J{{sdA{SWyE2mJp42J-<61^WU7`u+j^^9B|M.f.n>_yz|B@B|$G2m}Tb.gi-t3Iq2G`T70.2mAN@1pWB}3J3BB_6P.B4*.4M2>A>Q1PKNA|L^nm0uToO8V>gp@bLu^5&`!O`w0dQ.CAvw{{agB{PqF>+X@Z)_5AMy^aBk4.F#+>@bLWx`uYSB2oU}O|LO$>`48;%2Lt~B0Qm3^`2YP24F>-C5B~iT3;`nu{sIgI2oC@N4fzTM@ecP4_W}9^`SmIH`|}I.>IDl80Pgw*`v3y<00II2`T+s-0|W!*5CQl3^#ud{1ONjA|L*n+4F3@l1oHL#^7`ue^zsAj0`.01^7;|.1@apG1p^cF{{#F0>H`M#=>Y=#4-5$Z{tWO12M7fH6#W7K.)U=({Q33~1@-dx4G0GE1po``0{sC6{2B-X1N-{=0Sg=c1Mmy;.EDq}3J3-P_XO_``0N7<`S$z$0s{>K5BmoK{tf3P^zaP%<q-PW1LOD&4C.a$2o.tg74`=W3G(*>^Z5t@_4EVv6a@3^.*jb(;S>=I0v!<A_73m`{{j*R00kZK1p*Q28wCjg0R{0B`ULs%^$G6#>I4V#2@ekv{ulfK`w9K}1Pc4~`1$z_7x(T50Pp|^1.&j&3;_A}1_AmH3K0zR4gm)M>jMY<^#uV2.gIt`01x&0^#l0{@&N(w{{jjE4hH}I{umJv008^s`}_Cw_WuF%`5pA`1O5UJ3GoF11^oW^
1oQ+19{BnY00{~81^WI30RjUC4EPcH|MdRq5Cii30ssF9-v9mq{Qw390s`~}0SW^H2@CxR1qJ*8{Sy5b`vw6C1^^HO0RjaA1NH;<1pW2`{tOf81q}ZT{tO2U2>AF89S`^g`xOZP5&rZB{{H>-2=)E._5c3$0tf{2.g9n=<pdA{`}P9^0S)&62M7WJ0si&u_y_#@2nF~900<54{sIL30Rj8.7XbVL_VM%o3<3lH0Q~<40to~d2KDg*5gF_E1pEH{{tD>;69o(i3;qEJ0S*cc>GKEs_z46F>;L-r@$Ccv1^opF`2q0(_zEB8^b7O}2m<Z=`3MZ@`x*oT2LS{K3H$sC;Ro>i1@;sA3kC8f*#QY1_T2pV3.};n0QUp.1QFx#69N1B1qb#B=.wx6=lBK)^Z5Vx=m7fx0R{gO_Wb+@0}K5L4)_xA^b7U(`}FA#0{RdC0toyG{|E~57y|<c{tFEO{0Q^{0P_6<{sj2@{P7X&6A}pe1`!MH1PTrM5BLNF3Jd!a{{8O!_xK6-|Nj5!2@d=12KWIF^!f1y`u+m>1`G=b1p@o.0{Hd${rCa_@%i@v2Kx*00Q~s*|NasR`~K_w@cjw<.EC`g2L}7`9`X7L0r&6$6#5DM3HkQ@_6hw61PuNF2LS&9`uYP286o-t_6q^@`~T+v{s9m96!sDV^7a4t5C8)H3jh840P6+-`w;p82nquJ5&HuI.H%<D.+O$1_XGgr^9=t5718wt`4IpH9{2.G1N#FO{p9!m1.&s$6%hFC3k.Jw<qQA+2^JdW@C*L{^ZywP1osE<00AZOAM_ai00I9C`S$<n1N-p-0`.LA6%XkF^cea22L}BF1ONdD1N8m`4E_%Q2KoR22lo5-2Ltl&{s8#;77-Bt{`w94>ka@E*aZaz`TPU`0|)yH_Wb|<^#&E_3IhB52n+l8`3DLA|Nr;>`2Y6_`uX+%{sH{x0RaO52mS{E{RajC5%&WK8v+CO_y+_2`T7C+1^W&L1p@#C00a{H2L%80
_y7U..*sb)_4@h#`4av91_1m6{tN^O0|WU5{15=`@CEt`2=@~D0Sg5B^8f|}1NQ;;0QvtH`~m*~^auJ4{P6<}3k.GK`yK%V2>=ED`}+a={`da({00O0`u_dv`x5mD<pK%!`~nF8{}B2F1pEp4`~491{00U20t)T^2>%B2`1A(<^ab.t4*~Z4`uzU){Q.624*2*G2K@ya2=.y*5D)he4Fm=J2.X-^1p)5+3-$a0`xOoc;_(Io1P1#Q=n.q!^!5S@4g&-S0uS;D3KI<9<qG%(4gdcN{N)eq{R9RJ2lWdB5BK*63H#me4*LT60rvDJ{|W{h0{#R82^aYO75DWB2Mpo~6aM)G{_zL*_W<q;<@Wps`Sb(@_WJnu{Q.UP@BI7=`U.FB4gdlC{}BEH1Of920rL{`1_lTS`Tha`4E+NL2K)2#_W=6-2;Tnw`ttqz`Sc0.0UZMe_4D`W4Hf_Y1_1#G69@Vd_4)J<|NRL62MzKF1q=7^`1JDt_xb+s{QM2|7ySwX@Amct1MvLs4h{YF^yUK$^#cF^0u}rE4fPiS@AKjW_w@<r.*;k%7yAD8`uO(!@dOS11pod0|M~~{0{Z~^^!(}V7XkP4.i2YL_45e$6$=LX{sH#{1.~.P0q^tz^$!X2`u*|(_xt$|1P%WD@d*YC_5%s|2mlBg1O)p9>-zZ%^#=b83IzK0`2qPK2.7KG0uS=}_6-L5`}6q%{QUy|@&E@25eo+&>;3=x1_lc12m1sD{Pz6>5(Dz{2nq4}4+it`{qyw&{0j2^7YqUX1N#^I0Qv9.^a2A32LJ^M0P+PF.(O&f1r7Q32l@mH0{{IB0|EdF5&8oE{|x;M`2!pN{{aIL@CW(-`1%J4{t5^D0P_O^_y_j)`UCI@1pEN+_z(;L`vLv^2KxQ@{QLy`1qS)~0siI(0RRQ~_V@nw`tAb<75N7J{R9660{;5_4gBHx0`cz-|M&_10{IB|{s;O3^&tNQ_xKG2{ssU5`~eC800;R8{`ma$_5t|v
1pEm4`}zw00{Zj+_xSS*4e|H(_yG3.2m=WJ`3Cs}>*)yy6A}6i0SWL00|f{J_V4=y|NH_11OW*I0QeL02M6^G^aTt6^704$01o^S3H|{20`cPT`2P3@_W$+p2mb>4@c;$>{`~#={R9g1`~Lj^|NrF.`1=PA{s{m3{rm(4{t)mF@)7zC3HkT$2LJdD2KD&*_wWVs1PJ%|2M6~N=KlZs2.+`V;R_H14FCiU1pn#r`UVaF^b800{|NvI0`&^{0R;o~`TY+O1^NUT`uF<!3JLZT3IhKD3kn1W.)d`@4)*x|3Jm1@2@.7P4-NJE3>okU=kX9P5C#Af`}hI)0sI8~3iJdG{te~v77F$9`1<t&2L1R4`RxJ*3I+J~4fh)n{Q>wA2>kR1@bLKf0{Q^|1.%qo2k;334EzfJ^#Jbt1@-;*7w!QJ0}Av90`Ktz3HTBE5&!f75Eb_R^YIAs{rLp^1q==Y4+{1U^!4`(4D|#F`3wp5{{jRB.*S7D^bYm>3;zQU^85Jw`T8UG0PpVU8UPaS`~.{H_4V%W1_tW~6#D%N0tfs61_AQ=4e=fM00`&~3J(D21oH&{<plcu1Qz=E9R(N@`1<Aj0__L%`w8>*0OkYy3;Fs4{1*7_8~XeS>iq-@4*>TW5%=>G{0I*42o4DE^8)Vb^#1wi5%v)J3j+%K_!JoU`sf`9>k{M-2.gi$`0WP||MLd=1PuKG5DEPF^Zn)W0q*z~1q1f=`S$_.{`n0F`The02>J=|0QCz01^@OB0}lHN`TPO-1O4|B0QCU*`vU_1`~Uk52Lb>B`~dd<>IC->0sQ~_`1t||{{Qy.{r3#`0ssdN4g>A~{sjB{3H}550r~#)1^o2^2lWB|`uzU@1Nam71qSg53J3=H2LS~1{{aC7.d$mo_x<_@5(4=61P2)p{r>R`0Rr|7`Um#*2@L}T{|f&A@&o_.1Nr&>_5c(62Lb{51N#L80r&a^1pxx}0{#E@`~dL.{sHU~1_}xO`TPp|0{{2.{r>&_
^!EV#_4xn!1_S&02.qB91o!^{{|EU9{rLw0_X6(x1Ptv32m}2N{{i#-2mu2E3HbR03Gxi{0sR5{_WuU@2JQp*{rmm``~dp<1O){C_VWq=0Q&m@0Qmy>`UUUo@A.Az`~3Uo02>JU`vU>@0QCC@_5T3<1^n*w2m0~p_yzOt_W%O}4hRPR>HPrw3<C%B1Nrs|{S68E1pyKa0rv9$`1J(@.+5q<^altF0r(gV0tE002>%f01orp+^A`dF7xfYh^8f(x^#T182K@{81PcTE4fq)c3hfNs^dAZe2@>o1^794k_wxY+{tO223J4GN`uF1e|L6Jv`UUms{Q3L+1o-d.^A7Uv4gB-{`t<M)5Az5D5&8T25CQ%H`Vs~J`tl6=.Fsn.3-|T)`Tqp!_w@h=6Z#Dg`sDrX76kqF2nGoZ@CXL=2@d`O8|w2P.iKt5`ThnG_y_Cr^85Gy2mlBO1_%r869WD6`vmO$0ssE<1@z|z`T`64_wNl0{R8~@`vC#;2L1*D00;;X1O@*A_4*O<0R8Rz5eD<{0{r*<_74a1{tO243I+BJ1oiV34fXW;{`LU*`1c3%0q_k92L~1U5BdiX_yqX@3;p;W3-$dL2NVPQ2_X0Q1Pl5B`2qq90RHt64g&Y@3j6y7=k*&O`~deA0|)N)3H$dO{`d#`5%}{485r>l.d|Ug@$&8<0OkPm4HFn00p|r875WVd|NQmq.*Z@s2KV^~1p)>J3<3)K=>-G%_Wt<$|NQR=@&ok=`3DO0{Quwf>jd`<67&i5APoEb4hQf5_yY.13IhiL2.^^F0Qmm;3i|yF{rLg(0s#yP2KN&I4DkE{`Tqb7`VjjM`VIsJ2Lc8C77hah>+uc)0{j5~0RQ~_@d5q}`3V3E{top8{`~X@3IPh{0RRU95CZk^695GX^8p0{{`vJ05B>)N`T7M61O5K<0SN{K1PKKO0Ppnl3<diJ1ODdx1^n~}1NsR45CISH^Yjh{0R8^@{QdVC_XhwC.+Nz*77OMC^#Ak+
|Ni~!5AOW~3JdrE688ZC`2hR^|NZt45dHrJ^a1_{0PXt#_zD9C1`huM_xk_|{rd|4{rdL^_X!W;@et|i1_B59_3i{91{n+h`3)El{Qm6t^!EYz3G(>u3i#&x5drT68x0Bm5ETsf^!*3!3<nwa0sr_L^a&pU`vesV{@nTu^ZEY)1`qxX3keJS1qc=a^c4Og^ac*x75x1E{R#gE4EzWB^%n2<@dO9;`S<+}^#lk4{_gty3G4#$2lM<A_5$+$`Um{{{{RI15e*3l_ygw!=lk>z0P+kF1Lgn$.E.Y|.F9b|^atwv2J`j!{R0aV2K@B~`Sb@0`w#;L{Rj8`1`PHJ0s;E_01FEM`SbJs3IPHK`3C*}^Z*6-0{8|41O)^L|NH_61o-R+^#%w01ON~U5&;VE{Qv^<{0IO3|Na08_Wu0>`2_m{_Wl0=5$*=>6#3=s`xOuC.*1DI6ZaAJ`VImM2<8C)1`qoC7WDWK{{$5F3H$W{2@v)31m*t=`}7(Q.hgL=`4asR>iG){_vz^D0RHak5BCEI6z~rh_x1ty3i}KL=>ZG#83F.P6ASMC6&Upg2@4MP@(}Rn0`Bt%8T9r58~^$D0_*_.`tAMc@B-TQ6%GOA|Md+I0rU3%@BIe!1PTKf==uW%`~d;|^#Swm2Mz)c`tSbp2m=ZE^ZfY&<pTK)@c0Mt3jzT61qBHJ;`a~u^auj@{{a8}_wob$.)Uo*@A(1j4*>4|`veaC2loa177GLW.e+)<1NRO83+VR-|M.8`1pEjI`~~Iw1OEI3.+*$B{Qd+F{q+kH{rUp^_4@n%1Nj99`veCA$OZrE5BU!L`~.U7`vUg>0s8m=0R#B{{t5I2^7;|)3GoH|3I_!R1O5E.0s;RB2J-t6`2q_7_5%U^00{m5{Qv(51q%`S4FdTN_y+g{|L_F*1Nit42mKQN00IN^()AJV3hD{_^aut3=@AA41P}WE01NjH1O^Wi{P+j(5BBl~{{RIE4*B~2{rdX;2LApF2>$p3{{H<0
2m$m03H$f}3Iq-h@&*tD0{IC60{Hj`^zQlr0SEgO74i!4-~$T*1M33n=.M++_6r3O5gPdW68P;6_4ErG.+N$(AN}j}_3Qoi|K$Pl5exbU5Dxqj1s4AO@B#7;0PF1W|NHd~3HS^M`U.>Q`uPa~{Qd(J82|_D2MhG^0U#I!4fz}l1}5.K.FADC{^<b$77YIT|M33*`Tq^=>G<&Q0s-;&>+Sdh{{0O2_YMFK68`}m008a;{sHs%1pfE+1qu252>1LC1oQL$^7;w@0|xU40topA_W=U*1N;L41pff{{|5c_{{i~|.hX0>`v3v@1pfyL2nqlJ2K)vE`2_a;`}qm>{00gQ{0{y7_V@e({QU|90s8*=3<>-I^Y#G!0|fj0_5c0=`~(XA`tSt*6Z`!81OEQ{3IqcG`u70%_yGF(^!)t^{tNv51O)&91@r&_0S5%}`v>~_{r&g.`vd~~`~(jG0{8y-6#4-J{|p8I2MGWC1qkr^1o`#^{r&*{{s0330t@;6{{8^=0qqmw2>a;u@b3lZ_x~0B.DP8U0SNs61.3Cv1@ZX}6YK5-4*mD-^bh3+F9-.g3-S*9>Ejm+0stQE2jvGQ@%Q=>5##^&0|w{@`sW7w-}x5w2MQ4S2n87s`Sk213l9hZ0QU$D2>tl^2K)o}3kTv1`v&^^5BT&5>IC-z2l)5`4G9DX3l8}K_4*705BLBM{{#2|`1TO^_2Ul_4)zWG|MLa=2@U)j{09C1|NR620|*cf{QLj^0{sjQ8Ts)M.fL);{`vO*^YHTh0Quqy0q6_*5BB))`Um.5{{8>@{`wsk;{Edn0}1p1`ug+^3Iyp3.f3ft2mAu>3-<^30Rry*2m$p52lfO60qg$^`vVjE`u6kj`V;cx.g#|${`3R${Qmt4^a=O%1^X5X0}k;J`VIyT3-<l.@AUQx`2Pa%1p*cY{s;{I2Kx;6^#lt84-xhJ2od`I`3wCA{{ajN_W}{;`2h3@1P}o9.E~NT3H=2L4E_rN^5gyO3IPlQ
{{#UA|04|n0O}a{;|cB.`3.dD6BPyo5c2;C_W2SC`}hd(9|P_8|LX|~0{#d677q0K4<r*A@f-CV^#KXu`~>yz3JLNN5&!)D>+|#W{PznA4f^~Z`S}&&{o>j9{_Gdx`Ux=j.DzNE@)r2~3gi9&2nGiRChYeW^Xd)i^BUp{H4^RP{oW1=.Bf3L3<V11BMSln_WJD||M2|-_z36g@#Yiq4(%oY;SmM{3JoqC;OpNM{P+0!0S5r{`ULj{4fX{80|EvG|NsB-`~&<1@d*SI2mb~2`vCj}0ss2+0sj5}{Qv&.0r~y^0}BBK4EzKF0sH^~{{s97{`~_21PJ&90|xy8`1uI^`}+j#`u_g_{No7l3j^Ey76%CU`tc+Q=K}xZ_zV#p5bgZ^3lZ%42I=$u4gL`E^dI5j3mEzJ|Ly|$|M&vs0}lTHCiEN=>iPNs|M&d^{{-~+^6~-!0Q3<3`VS598vq;w><aP@_5B0s>H_KUCIAZl1Ofs1@(1|{Apivc4(kdD_V)P*`vc+l9`yR|@eKU~`~nQ}2oDG4^8)t&1{41G7Ww@T3kC)74fzNC`2q3~`uzU.`vdX*`waZ{AO8;y_zm$I_!kcB{R;fu3kVAZ6YCij_7eX54fXQ*3G)sK{q+F>1^oW|2l4y#01)~c@CE<&`~Vg1{RRU03jY%V0tfW)|MC*@4eSyN{1E&61pNmB_Vw%o`vCR-4iN(Z`3d.7{_g$@`UeC7{RsQ~0}KKN{|@^A3<U)A5c37<_xJbq1o{#F1N8j.01W*Q`2Ym`4GjVS^Z5Yx{Q&g`902eR0RH;|3jhiO00aRE`2G9>`u_y~_W=Y00rvX{3IGca{`C0-1P%iC_x<|^`wIR0{R#vI3H$;40s8Y2`3U|70R#*O1OM~{1qJ^B2mbj71`PfJ{P_0=1O)m12LTH8_W}j|4gCi93<LQG`2YR>{RIR1`Ud|E1_1#N4f+EJ1`PuI{rd^}@&5w;1^n{;_z4IP1o;K|1N;2*{`~v)1^xa21qJr}
|NZ{>^Z^O}3JC}T_X7g|1pNp7>jn1z0sROA{{asG`2zR`_Wk|z{RRU8{sRO21^W5{4g2{3`vU<12LA*4_4@$-2L=A_3JeMU0s;K`_y+Iq{Q&>{{|5X55d!%I1@`;=`uh_33<3rP_y`UI{s0F2`T_y@0RsU2{s0O400#L71OfK={s8{>{s9aA`3DI44Fm%H2>Ap51^WE}2LA&F0r&.F00a2}|Mm.0`UndP3I+8C`vCU.1_A#G0s8>.`}^|+|MU9&{R;yE00ajD2mJj91_A*D^a1_^{`dX;1N#XJ_6Gp`|MvOy0R8{@4gLuF0R8<5{__P0_Wu9<2n6{01po~E{r.3A^A7#^{s92|{{i_42LA^H{`>*^00IdC1_1~O1_TBJ`T_|1`2`631`7TH{r~^.0|NU3{RjU7|NQ_8{`dq1_W1Ys0RIB}0uA;D{|5yM_5$+r1_JN@0{Q_10RadC{0H.61NsI50{j9B.gIl1{R#*90|5C4|Nr|10Q.I9|NjX4_YVdE{txyG{Q36-1n>d`{|Ns92.GBC1O^EK0RZ>&`2YV10|EO41_Js4|M&X^1_|-.0`~|7^8oz}{Q>{@_x240`2Yz3>h}l;4gUcE_5}U{{Qm(41^)f|3IPEH^aTy~0R8y`1NQU#`}za.2Kxc}0sIIE0Q>_4|Mvy^{R0dC1o{93_yz.20SEW{0|EjP`1Jnz3jYNR1pfK_`}_g({`Lk0`tbtz^a%Y25d8Z2`2Yt6{{9F64-EkM85HmY0tNdC{P+3+`11t(`w9UE{r3V2`~DL8{PqI{`~D3S3lIJf`}g$<`UC|04FD1d1pE8+1poK!2mb^H0tX8C1QY@j^6v}s{0##I`4Q;).Dhct3HSd44hsPG6&Cg9@%`!o|L^z{`Sb.$4FUuk1oi&~3Hkg4^alC!>jv!$3hfLT{`>g{5&sJI3>EnN`0(@j0SfK)3iI*_4-)_d`wZF>0ptw-_Wu0$4*%})`uO|&^z`%j0ub%>E)xt8_Y&m>{^#Zq
3jO=^2K4{^0{I0000av96Z!@O;r-(a6X6I23jgW_5Ci@9{{bEO>GJ^i@BRiD8Rq~E2m=84`RV8d0`Lp>1qSEiI|uv%2IvS00s#Z%2nh21EBYQC>j&@({q^zt{siLi.fDE1`ur6B3JVDM5eFOt>F.$M{rms``v(*P@c{D+6ZrM%1pWXM`v(8|`v.B@_x%$5`vU(C2.+fA^!N=2;r#;#.ho|{1OpNe`T_(D+6oT#3JDAh{s#;Q0SF2W1PcQC2nY)I|N8~.^!)Y#2.Gh@1^oyA{sRaG@d5h=I0x$m{|*xg{QU+22nG242>Sm6.+z932l)f.<.jLx.Fab!.g<hC3Ip^K{{r~@.+yv-`2z$377P3R0sIC52nQAP0{`^``|b1m^Zo7T1OW~D0|fa50t5g66Z``XEC%oc{|*ZN2lx2}0|o~71o`*>`~.5}2m%NH<NyE*;ramk_6QID0txj10}T8E`uq+6^9~024-onp{rms.2L%fM1N{B^1o;mC4Djym0ul)H4*&cF00sE}1L6AzCJ^Wp0}cuL7Wwq{2>Af}2=fQ~2K@y32>%580t@^P$pQub0tO8C`2+g|0u%N6`wRa1`1JVp0uKH70R{XB0Qva{1OWW{`w0g31`F@.{Qwd41_1p0`w9dB0`Bh+Bn0^Y0SX5G{Q&Or2m=5L2lo2~0s{d01PlZA>I.x3$N~cc{Q(gE`UCh0{RZ#^^!*X@0r&#_{|)@|{RIsE{{jg3{Q.UJ`Tq$20txs41_TWl5Ci%G_5u6.5$yK|3l0PU{Sy8E2Ko5*4*CTF0{agD0R<ZY`~wQ&_znFN>Iek.{00g4{R#jQ015l|{t5)!^!xh&{sRB@1px^9_x=0)0{Qm>0R;H{0t);30Ra042>=EE{{Z;;_V*9}6#eP}_6z_4{0aU46#DSs1Ni*|3=bC%`2Py.5&`=O=.(n^{0jjA_y7U{`vv_02mR;o_W1q-1OWT#1OE>C0{Z{^2LAO1^z;n;1M}|!{|fX7_Vxw<_yhd{
3Ht#45dZrV`Um~}2NV4Q2m#^;{`>Fz|Nr;)1pWv5{0aXW;|mV``1=tH^aK6.0RH_05&GBf|M&9x|M>a+{{#sM0rvLy1_cHI1P}rK3Frd.00{RD1OfyD0r&R#{Obe&1^fE``~~^=2>t;A4)+ZF0R8p``v&>-{QU^_1_J~a5fS<O_4xw=`uh6+{s98.2n_J`@%8os0rmO)`uYa<|M2+%1^oI8{Q~&*{RImC2>u2O2.7B61M&g&{ssa3_w)-60RQ{._yGU>{`.sa1pxE}1NHR-^7!`h@&y0r69V@2`2zR+_Wu9+`}GY14+#hq^!x<&{`de41n~m<00#{O1^)#F{Qvz41p5~U^alPE2>}HF1^4^-3keMW;`|H>0tos3@%Re@2=Mn2`xF8H{Q.OL@&Nnt{qy|o8VvaZ1p5Q}1oH#|3;PTI1`GKc`1S_!0r~(9{p|kt{}2ZY1pfC4`|$Gm_WJ.`{r~w62>=NE2K@~I3J3%8@c<SI3-|r-^9T+I0R;OD@&ph32Lsa#`2_n3Bl!jC8U6kM3kCuA2KWaC5cCTG2LkRF2.!1M_X7PA1Mm9#01XHj0tx;G{`3U-1ON>R_VVBf0R9C93;z%R4g&=D!u1vM3Ihl6`UDF2>kR$;{R;5^1p(s<0|EIJ0Q.2!67B;490>dV0qq3.2.7KP{p$S`3kDVh_XrUJ^ZEe%{s#yV0{#>P2KNFA00j;O0R#LB^8f.=1N8j{{O|_#zYPuH|N0OK{r~+G{0H;z{|EX2_yYj|2>}KS^!ok$68;JQ2L%5F{R8>.2=@l}0Q&s`00{U80rUg.2@dZG_WJkt{tXBH{R9mD{Qms|00jRD0tXKT_V)b-{sH*;_526&`1<z(^$q#{5c~271_k{02LJg72Mh)c1O@r<`3d;~0{{*I00RvF1rQST00H;>{Qv+0|L*.!_yGj}3I_cC1_1{6^aBk1{{0OA2n7QB{qqI;2nGcM.g9z^74`A^3I7BM{r>*w@B;.`3H%5O0{8v;1_}2C
`}PA0;{p2!3H0^;`S%P100sN>{`emR0RsRC{0{>N.E(T2{{{;L`}qX)3IGHC1MmR@{r(Hw2K)XA3I78G4gmWJ3;zTQ1P1{B1N-v^{00gD2m}ZK`}GL`2>|#7=l25!0`>n1{P+L_`vLd_{SF2I`3CLf00spL{{#IJ{s;sL0r>.22K@&13<Li91N!<02L}uY{{sF91P}BE{qgt-5&ir34F&oF{Qd$H1N!X(`}*q%{{IpE_y7g{<oyTm;0gZ#0s;X41^@g1_zV96{RIFB0|NZ|{Qvj{{{R01{`m(01qA{D0tNL00`UR;0{{&D0|NdB0sjCC{pkb$0RH&%`V|8T83F<b4*2j0_WlL{2@eeY{Qm~^>ID4|=mZK0_6Gw1{Sy2G_yqj*1^^B4`2zj<3k3xI_XGj_0Sf~D0RjK_2L$^H2NC%H3;qxE0{{a800RL9_4ED$3;_!F{sRXN2.hK20{ryt{{HO$1_=WG0{#a183O_b<ox^k{rUn3{Q~y~^Z*C~`T7C({r&>}|NR5|3H}NF{{H^|1^@*C0RQ{<1n~6&2Kem*{RRd7^#%S00S5m04+IAi1N;I60098`0Rsj10rmg^{sj920{a313j_cF|NR2{{QCj^|Ni|3`Thn62Lt~9{|EN{2LcKJ^#uR@2mS~B{r&q03jzZJ3=aDZ`~}zn0RRC0`}+g`0sZ;*4)+iM2mu8J`~L$B2=@jR^Zo|@{{#620}B8C3JV1a3jqiG0|fl{000F5_x}(600$le1N#I71pWvD{|5B<`2+k41pfU5{{aFG0R{g6{`vF#{tf^G`~Lh01_J#9`~wR4009LC0tEgA2Lby4{QnII0RjH}0R{v88wC3O3H}HP0ssaC0|WyD{`(363;_WA1Ox;E2mc5E@(29<1poZ}1P1m5{Q&_50tEg7{R8p{{{aK|`uha`0sR5|_4Nh#1_uBE0|NZ|3IqBM`v3O@{sIO8{0sR51OEX12LSj2`T+j`0Rj8^{sRa80tN902Kod60rmw5
@BI1y1q1{H1qJ~H{sRFU0rB|%0{-#~00;&H`vd+0^$rXC`UC_61^Ef|0Sx{G0R#O5_5kq!{{aXB0tWR1{{;p14f_TI`vv*|1Ox^F`~U.10|)RD0rmn31^WjM`1$$&2muBF0SW^I00aQz`}_0%{{8_B{RsC1_yPa|`UU_7^8W<~2mu5D`vL;_{|NQ+`u_I=^$Ga{2LtvE-2eg#68{4T1_u8F3jzfI1qcNG_yXz&1pf&G0Qd+4`}X_<68r)O1`7rP0SE%_00IXI1_15z_yYY91qS{C`V0OF^!)(=1p)&E_x=9|{Q>~~`upnk_W||${{;I61o!~_3itv73IG5D{s99A0}ufB>IC5t`~nRK`vL*~`t}3_0s98|2.YxX1ONi@{__$8{s0R80RIOB2@m%D1qKQB`t<wt{s0aG0Rjd80s-{y2Kf2_3j+cF{`mg~`T7I%3i<u~1p5OE|MmL-1`hlQ>iyyb|NRF90}A^22>Jm6{s0F40RsyP00{^F`}_m~1pyB00`>j`1PK5A1pWB{_Xq&z0sRsQ|NjC0^8f${3G)5-68-A.0|o*N>hlKt2KEFB1O5gB0sI3B_XGzB`uhX<009gA`UeK#4F(MY0tyB9|NICD1p5XE1O@#A1_TxN1p^KU3J3N48UOhE<_P-h4FUuI{rCU}1P1!.1ONsG2l@K}`2q&`^7shr1NsUA0{9971N;pb0u2WM_y_Ru{s|2Q_7ef*{}S~A000B@2lf641pO2a3I_lL{|N*70`K++|MLR^8u<bU-~S2){QeF5{R<2E{RH#|`vV031^ev)1p@&L0RjT=>HY%-4gv}G1Oo>U1N{C13H$i|4FeGZ`UM2$1PlZJ3IX&11pEvD1^xf>0rwyL4F3WI0s{m800ij+1P1vH%>f1C`UC<2|NRj60SW#A_Xhm~`uzO;2L$&A`UL~=1O5jB00aU84g3QH4*duO`S|.|4+RPP_V@<*01E*G5Cs$Z`Thq11^Wa2{s{vJ2mb>2{}cfI1q%lS
`3MIF+5Qd<3;+oW0tEsE`3n64_5}a{3IzHC{t^Qe1^^8J2Lb&E3kLxH{`m_0{Pqj~0sZg$6aN<e`u7O{3<3ZH4hi%M0RRI7{P6V)^#%L|0s9C6_yPg~2L}-T{r(01-~9~t3<v)L1Nsa700`&x`Tqe6{srp<{0IdL=>rSt7X0@G3IhEA{r~{^1_K8F2mTfX1OEpC1OW#9`uX+%1posJ`TPI.0QUe0_x|w=00aaF00;&F`2h+91PB2J`uPs&3H=NF@&E@6{s$EM{}b~E1`78B^$Gt14E+P}5C{PO3jhK9000OA0RI5}3jFN^1^EXA0sjRD`Uw991pxvD1OxdA`T_a$0TTNK0sZ;{`2+p~1^)>D^#}z4{Qm|F0|y2G0|)>P_yQFQ1q$;9`~Lm=`~d&||NZ$01P1s50sHy_{09C20Ra301@!U&`1}I)000900{Z_1{rCk2|NR68{Q~_I{{;E|_5uJ9{sI670|WvF^9KX~3;Y2D0}cZB0So{5`1|Pq4+ZuA00jI0{t5i_2.G5G2.zZA{RjjB{008}2L%5F3;f;s^7I7v{sZ|22Lb*70saOC0{;X0{|E{Y0qz3>_6P3^2m%8F1ql5F68QlJ2mbvM0|o^61q=B20{QO-4*UTB0Qv;__6Ys>{sQ|1@d5_.`~v>`{|5aC2.qcM1_0~;{rUm{0RjH~{rv#`0{RL61pf;E0SX5A1qTxY`~d>%{{#8`0SNm84gduL4FLTG{{;v11O@^7{rmI(1o!&^0|E*G`3C~~+5!3+^9cw3{r&|3{t5*I1_c2E0{tEZ^8)$*0Q>y+{rdw91^f;F2m%5E{ssr;2KfB``U3z5{{;963k3KC^8Wt-3;zQ701X8E2.qW40{`#(1NsmB|M&_0_W=U<{|WyN00RO0`Tz(20|WsE`~U$7.g8=p`UC_A0s#5y0S5pG|N8<00{R911p5Wy0{;d8{{sT-1@HR*1_Sr|@Ad--2LJ%*0RsX94FmY_2mAj71o!F!1pfv8{ss&D
=.ec0.+XF>|NaU61qB2B0003200I^R_yhX{0|Wf~1PB8J{{jT`1^oyD01N{81o8s)`vU&j4DbU50Rj60.C=8r5(50|{s{sE0R8*y1^xZ`1n&+40Rsg7{09N{`V0yL|M&&|{0ap82M+!M{tNv10tfNs@c{i22mAo)`UVIA1_KB41Ni;_{{jg2{P+O(3<3t~1q1>7{|4{}^#uF^5(e%61qTKO3<3ZF2KeUn0Q3O+2lfL72Lc8700IU7$@>TR`uh+23ke7g{s#U33km}L`vvw60Rr~|`w0aI0tE#71pNgC{R0LK0{-y){s{j7@)`%{0`3vp`sVZg(a{444ZsEu67&1^`z`eX3-$L2_X^AR_zwdt66qxy{O<x1{q6SW2kROC1^.ga@&w)V5&7001O)j61ta.|8v*a(4Idc=6&lD6`R>{s0Lus.00a97{{#&V1p@j8.FjW9{SNyG3Hk;A1_Sr}1N`~=`T_3<`2_p~77X|6.)Clw0RRIE`49yH2L%Tc{Qv3u^a2G51`q@Z_4)_<0|5a8`3D95_zepJ@Duw34Fm=V{sjUB0ty8X`R@1%<O2K;`vCm^3jqB61qT5U0|D~>`S<tw3<dc8AqoEm>-+!@0RI652@U)J2l@XF1P1Tz`vm+72M_%a{`~z20RIU8{SyKB{`v&^=<xUj2LJ*R2L1m901X2G1^oR3`3MF4`~Ud`3H<o@3I_=o`~>p^1q1B)1^@Z;{{{O5>jwY;^8)|.0}1*70Qv<9{tfa90Q~q34*>7+{R8+10tN#B{|)^A{sjZ{`v&#+0ssU35A^~A{RRaC3Gf5}`u+p{`uhO{0r~.33;O#K1pE&C0SWH_2M71`6axJg_XY(2`u+g.0|Wd7`~eLG{R{O91OovJ3I+KI`2Yw8`418O3K8}J{`~|3_x0-d1qA^K1qu5F1ONsG`Sk_^{{jW;{08~`0|5T&1OoL71pxa2{{!a%3<Ul1`}qL|2MhuM@c#Vz1Q7fK_520.1qJi=`~L$92>=24
`vVC20S5^G|Ni;_{`&^@0}%251_Al~0s;pE1_uTI1Nj2~83PCc01f~90Qv|60R#3L1@!X@{sI>S2mtv5^8o(=68;7Q_W=C<1_S*600ssM5(DY~{s;j70s{s80{H*_1Ox;I`U3>}2nG%Q1pEI801N&E|MC6>0`>#{2nqcJ2mJZ&|Nja6^alqf1qbE&`~Cn23kLcH0tfv62mb%~4+s7K{{H*@`UU*^{saC41Nr;%`~wC51O5R14+sGQ1poyC2.huG{{;vF3iSmA2Lc8E2=oH}1^)d26#oYP3IYiJ0|^KB00RLH0|Ng41pWgB4F3uR{`&w20t5d1{QLz30|NX50{;B|1OWyD0{`v-2o3-P0QUX||M>g^1qBHP0t5m4{RRaM2J`_7{s;OB0{;2}{sa5}`~3&_4FCrS0|Wu~^#KX{3H=55{P_q41^)yB`Ud+31Ox&73H$&G0Ri{{`T+U-1OfvH0|E&L4F3QB1^@^U{RR8{0|f#I1OEm7{{8$42Kxm72Lb^P1_%8E1pWB.@(Tg`4gv%L1^@yA^Z*Uy`~(OV`u__C2K(#y|N8g~.gah#3;_WI2LJp800IC3{tW^G{QU.E1_lZK{{IC3{{aI61O)>I2mb{B1^@X01O5jD{{{~G0s;gE3Jm`L0RRFB{{Q{@2nGND_5lq20|xx$`S}J21pov3_Wb.@^ZEh-`2+v_0{{I9{tWy81qS{D0s<5T2.GiK1^)x{_V^3~0|NsC2.hfG1^xc`2l@*I{Q~{(1qKBB2lE610R;d52>c57{`mq11_}M}0s{d8{|5B|0|5pD1OET~1P1>D`vC$7{sRC31Ox*L0`~;~1OD~<3jhWN0saOA1N{d70SN~D`U3<60{;8<0{i^@00aN}0tE*I0Qd<9^9%j`1^xm9`u_.C1N{I6{`&VB1^.^%2KV>>`}q0#2MYoY-Twsy@C5q%`1=F^`|<w&00IK_|Ly+)3h(^|2MG)W`27I.@&Ek)_WuC=^!fAo_W2G4{Pp$;0|)^6
0Q~(A3;qiN`wj#G1pEI22K)ma{s{09_YC;%^!*C(7V!N84hH-6`}+q03JCiJ0|x#60RZa(`u+p`0|op30Qm#|{00E{1Oom51pfX40r~d#3J3xM{Q>.2{So~H5&QrG3;+A_1`GfF1o;N<000UJ0|)yF{r(L0`TF|!+xh+U^#%n3{{8m`0R#R10r~j`0sH6p`T7C<0tEy4|N8#-0ssC9{Q&v=0s{jW{t5#71_uuF2l)p6|Ni{^1_J{A0ssN~{r>*~`u_m}`Tzs^{{jRA3Jm@X1N#B}3H|@{`vm|12>b*D0|5yF{R;a6{{#mG0tW{A`wIR8{sRLC`w9W}1pxdA1Ofp51N#K=|N8+31`P%F0rLy`2lxK}2=Dso2Koa20sjd21Ox^2`~dd^0Q=q&_6Pk0@DBq1-~#vr1q1Q>|M~>|{`>s(`U3*{0{#LA0{{p1_529.2L$*D`2F(=0sH<7|L+0+`uz0.1poU91_1*M`1bz#1QYWL1pfa61qJ;70|osC3i|^50|o&I0RRjP@B;k{1o{F40R0090R{Z`{R8~}4G8r6`w#yD1^fW_00;^N|Nr.11^f#92=)jF1M~m;1O^B6`3ndH_5%6*1p@j52>S#0|NH<0{sIFB008vv_yYw6{`>y@3k.7H`UM050|EyG0sRL4`3U.30Qv*`_x$n&2L1;20|o&9{|W^E0sr;>0R{#F{{sZ_0Q3v|1Ofj00sR600R9aF`TP3-1OWp61N{L4{sQ~_0|EH{1q1f`0rv9w{r&$3`~&{>{`~;}0{{X40{#I20R0663IF=_00IC4{sjK^1qS>60{Q~~|NjC50s;X2`|bw;`vLg-`Thg__z3;@`t|(!1@`&.0RjU73i<*10sHa-|Lg(&`1}L+2MYcD`U(XK1pp5N1PKQQ@dx_<`~wIC1ON8-0tN^B2L%H83kU-H0RR2_0RjI9{RIX12>t&B0R#f~0R#d8`vL<800jgC1quNS`}YI<`~v;_0|D{^01E>E1_k~E{`vs|
@A~`y0|o*C1o#04{R0LG00R5_{RHy_00{yG1^@s800adD0Qmy`0|xy9`~mm-{r.60|NHs.0sR5`{Q.R8`uh9;0{s051OEj70t5T@0|W8=0|E8.0QU6x0Q~*{`v3p*0{sO6{{jU61N{O4|Mvz11pfT^{s9CA{00H{0RZ^`0r~#_{s038{RsgH{sRaB`~vp;1^Wg2{rvs|_WJn%`~Ce1{QwCD0saB#1_B5D{sQs`0|Eg5|N8#@@dp3@0RsO10s#I3{{Q|00{Z{}`~~m%0sa94{{H*^1^)p4`~Us^008~}`~n8@00{#C{QV341^fX30{Z#;|Mvy@1^)c``~C$11p)!{0{i{.0S65I0r>y>{{aL23jz8E`~&_1{r(901pWd30{sO4^7#x10Qv;}0{#XB`vC#}{Qv;|`~L$100RK_0r>#}1OWa41^4>|`ULw5^ZED#0Qdy*`T6ht2mK8M_yqR={Qm.2`~D0D1OE;L{RRU3`Tzt3^Z)|`|Nj63{`>w00sZ;>{QLj~1N-<42lxB}`veR4009aG0SF8K0tE&9`27F&1O5j9^85q`{{#F32Lc8K0{s8{0rmq0`vUd+`Uv{.2m<*8_5}e50tEm12LSy4^8x.<0{;UE_yhO{{r>|1{P_F^{P70+1OxK`1pEi^4EYB91p@^K{tfsA0{H+00t5;G_5<|$^#lF~{rvw600jO5{rv*=1ONU22LkX31OgKL0Q&#{0|fyB0|){E0{;L51ONa5{s9I4^8p0%`TYC@{{j5<0s{R5`2hX|{{sB_`u+m``v3_70{;8@0|Nm2|M>g+.En1$|M&gy{sRR2{rLU<{s8Cp1N{92`~C6#0sQ^`;RF8w2LS#70ss2}`vCp>0{saC@BR${|Nj33{r&z1^8@|@`~Lv{`U3+0`~d*.1pE8|{R05{1p){N`u+Fz0s;B@^!WG-1qk)^^a}g|{t62C5(D=O`uYC+_WS(#^#TF@><9k|`uhU~{r&&.`TPI.|N005`}Fqq{Q>^^
`~Ly_`1%C{`ThR{{R96C_xua=_yhU*0R{^81PJu$0{{L33F`y(1_S#D0qzC;`Sk(+`2+e31O5R4`vLy<_4xt`1qB2M2LcB70ssyH.*jny0sZL%1NH;`{`.371`7WH{{i~;1qSyF_x$(-1OEd6`TO|l{__R.`}PI><N^Qx<pKN!{{sZ|^Y{V-01E;92>SyA0`m0r2>|m92.7QJ@A&`#1n~O%0uB540sa362Kog500I92{tWv40tNa41@{OC0|Nf`3I+fI{s;^F0s0gA{O<z(0tN&F_3{Jv@C*3|2KNc|0SNj7`T*<b00;&80QUO(0sa3E^85b#75fbQ3knAL0s08`0RI2}2>TTV01XKG{{a626Z-ZB1o!y@{t5~O2MP%M1n>wI^#chN4DI>.{0;;D|Mmp.@d@|}{}l}H^7Il4_!Sk|84dd!_3QZN1^4q1{{Hyy82IZ22lfO1_5Ahu9t8*l|MC3$3hV{.{1ONY{Py<#_W=kO{r&^`3IhBB.H&0A{RamN3IqiK2Lk^41oZg}0s95^{{Hp>|M>#`0R#;e3H|*D0s#U5|Mdm^1PB2C`vUj._w)h;2Kfg73kU}I;{pr$1N{O400jN`0S*fO1px;F00RE;3GV<31NQy>1_1;I0|N&C`u+R~_yG3<{`.3P0s#g20s8y-1_uHF2mbd9{sj&G`uqa}1_lcO`v.I0|Ni|23I72A{{aI4`UeH|`~UX@{{j8@^#TO_0ssOA0{!^.{{sU0{0a&H0RH;$1O5C60Qvj.`vU.30R#H-{r&s@000RF{08Rc0SN~O0|oO11NQ|0<OKl+2l)N||NHs{0s#O1{ssC1{rwC9`u+X`0R8+000ad90RjRA{r>^_{{H~${OtY#2>%HC0|5pB`S|+v3I_iD@csN42><>0`2zj.1PuS}6#VK4`}+U(_yqg;@&5q(@C)|>_6!IE0{Zv){r&m=1NQ*}0r3I*{s#s81Ox&8{`CV0`}_L<`u_X{_yGs~`u_I#2Lkv45A^&2
0Q>>~3;YKS2=My_^!NAu0|xo`1ONC14GRDc^#cY2^8E+|0tNL4`}*_)2lWc}`U>*=0|V^`|NQX&`u6.-4FLrD0R`;.5BUHH{rmU.1`Pl1_WAGY1^fU4{sQ~~^8Nq>`v&~^{s8>|0sjE|1OWy1`~>v{2mS>F0s;T~.F|G0_x}L-{r~*{0008}1O5O0{sQ&)0{j010|5O4_5TC.{RRF5{s8>~`Tqm^`uhd_{{9U90s#C61_by7@can{1_Sr#{`~#+{sR8(0ss8<0ssd30Q&v|0sjU80{{U4`v&|0{`mp^|NH^~1_%B9`u+|E0R902|Ns931^om4009CB0|WsA`~3d;0qOt#`T+g^{rCd<`~&;{2>AX5{s{pB2._xL4Fmf92.hKM0RIH~{QUt1{Q>m+@csY&0sQ~`_67s@{`L#~2LlEI_5KO@{RH|2`u_k0{|g2J^!o.._W=X_1pxE>0`~;~_Wcj``uhg(00H^{3H<m31PBfH0Q(C60{Zs@0sQ&@{QCU%0si^~^8fJp5Ci!61OWm50RIH~1N8$3{Qvz8_w)7w|N8m<`u7V2`2PL-^85n&0{{c~0|WF1{Qds{0rUC@00II9000C6_y7I{0r&*@{sI332m<~X|Nr~)0S5#L0RH^{0r~<24gLZI{rmp~1Oov61pNX7{Qmp.0{#aA{{;a21NHq0{r&v~0RR5`0|Nj7{09T^{QL+72>=EI`UC<21qJr`^a1.(2>b&600RdE1^NCB1pf{9`uz.I1OEa3{Q>*{3;+N63kCrK|Ns8~_W=U}|NR62.fC`%{Qdy{|N8.2{|5gF{r&;|{09F0{Q>|C0{;L51pxvC{sr_0_5=SB^zQ5f+W7tb`sV`w2=4y+`U3pv00Q^>0ss2^{s96I.+X<2.*a7(@c;1h1@;C2{rl<#1QPTA`TOqv{P_C=1^@R02KV|25BdoR4+IF}_Ui!#`t||_2>$x~{{;mG{0->+`TzC+3j7NK{Q>~_`vwB`{|5B``}hF>2LS^L
1pNX1`~3j^1N-*{{r(62`~&g+1pMvv3jG5N0Q~~@{|o&A1o-v=4E+230t5m1{qzX<_xSt|0|xyC0s8m)^8Wk<4fhKI`2GX|1os0K`2qU^`vCj{{{RH`2L=HH5CsGb_W%0`{{8#~0SEgB1qS>9`~L<22lxg70QUd^^8^432.YfA1P25B0ssE=0{sC12mA;7{{;&1{{s2%@Av!z1Mmb0_yYw20`&k31N`{>{rd(9{Qds{1qA{6_yGR_3I7HJ`1}F^{{jO70sjjE`S=U>1pNvE0rv(1{tNvI{ssy6`vwFA`~&$11pom62>}221^Mv)@bmf=3-;y;$K(tL*yRZR0n{G^;R^)w0{Hg~_W1(*1q=`e{|XHJ`}_C+(&y(57yADU6!GQ&{QU0&5b){=`uFts0Qu@05c3rM5dkCp4gwks@%;r7_2mo)2>1Z|0}25G1P}EF<>CbT_4M@x3f3C+3Hb&8.EL@p{Q(yK2M-Jo@dyMM^8@k@<^AmW0tWsC1^oa1>;nV)4(b92`1=P01^e+E4E+({3i}lU1p^oC@(2eA@bd=z0rv_2{{aH`^9mFS0`~X`0S*85^78`<01gN84*.7k_5Swx3i|=}5C{7D2Jry_|Lgw!2n+f83-|^F_y_<31@;6H1@!*_{r>#^1O*lg{Ra5+{sQ~+1O@~40Qd0u_}uyh^$Y|F{Pz6&.iKd}`T!O93<&`e6Z7==^Z*6=@d5M$`v.I60}uKA2LA`}4iE(S`2qm`1_1vD5d#4M_7MW}1_Jy91qc5H0{Z{~3it#G{0SNh2l@sU`V9p84EO;3_X-dO`}z6v;|=`;^#K#.^X(1r>KX$CBm4sv@A.bv83pSS4h!i6{Ne-=0P_J40R#N{9R>aK1n>y{8Tak`0t^WI^$Yt10q_bD_!12D3JC!H.g0J{`t<no|N9OK@Bji44AuS)6d>^c@f-p14gUiG5CjG92lfy8.Dr4w4gvM.3j^%<1Oxy4.*Rk|{2%8I3=0JX1qa~r`waX9|M~tF
009a6{sI>L{rvgz_X`f@`Ths<5D@$a{Q&|24FmxK_WlM04FU=T1O5pK0S5cy1_b>72Lt~B`vCy}0Q&s~5&8iQ.EL`)|MB|;3jqKF1qJ*B_5%C.0Ri|20`~#_0R#yK`Tzm{1O@{80Ri>*{QCs-2l)!}2l)C24*LHL^7;e<{|Em2{q+U~1p)UK0|xHw3=0tk0s#CA{PzL_^#KR@2.6^D@%j1$4)_B40tfg3{RIR2`~~p`2LA#B{saXA{{jX90r>#~1pxX101Ev1{rm;^_V)_x3k3-I7yR=L#R&xZ{saIA`2PV15CjnP2=Mq1`Stw__v_B~`3wN.@cIV`@9G2a3h^2EBMJ!n.C=2s{{hnq{rd^@{TT`v>h}ip>meD@4+_=*`}YJ41K11!^#TF)8~*.K1PT27>ka(x0RspL.+*6^4EhQ90rm*<@B9)Q@9^sK@AwP@>G=Bt`1kYW3iTZW69w`A.f.1x@CEG@`}Yz7{t*NF_6Pg_`wkQ5693`&{Qv|83hEE|{Q>>}{{sC0`2PC^0{;OD1pWjJ2>k@{1qA#1{|Wg5`~Um@_x}F=2><^C{rvy_0{{H^0R932|NQ{`1pW^I0R#a8{r&t1{Q&>~{r>s^0RR92{sI2@{`d(60s#a50R;g82m1jB_W=X=3<U!A`}70.1o{RE0s#pK1^x^O0s;X6{Qd_83j_iD3IzN80sR361px>B0|@;B_5%j|{Q>s^0ssL90RIL4{s8;|2Koa5|N9LD0S5g32Kx>F{s;c+{T2lJ`StSw*#h+e2mAs64g2>F0rdLs`2G3>00;L9_xs@l_6+#<.*;@D{R9H*0`Cg_2LAd1^ZEJq0sHj<{`v|7_zeIM^ZWGl0TclD2nY800|y5N2k-s}0SEv22n_=L1P1j30RQ&^0t6EE0{sK|^8oz=^#<<&`u_m{3<3QI^#}s``S1z(2Lb*0_5cj}`vLv%{rdLv0R8.91NaN}00jN|2>18_0tNsA0ssN~_w@<`_4Ee~{{a680sR31
{Rj2}0RIjA_xb$+_x=X~1N`;^`UnQ}3G)C01qB8J0sQ~^_x}I@^#J_-1_A{G{r>s^{Q(2~{{9C9{{Qy.{{sIB1^x;31ON*E2>%2G`vw300sI0E0RZ;>1pxp3{{{g81p^HK{r.C21^WLE`1S-1{sH{||Nr~>{R9032L%BH_5cL@0|Wp800jR20{{X9`ThX.0Q~#^{{j620RaR40|5sA1N{95`~L$0{`LO{`T_zA_4)t*2Mz%J@B91+2n7)f>;DJ+0_X+^|MKky@A(Jo2Ji&|{Q(9A{Q(C43k~)7^Aqa+0s8.90P_SC2@(Sd0Q.sO{Q.92{pbJ&0`(I3_3IA#1o;~b^#1-A3l0PV2L=WI0sRL61P1{91P%uQ0{{dC0|EaA0{`#<`~v*_`u_w0{s0aN@&o(&1Ns2>1OfvF`3L.30{Qs>1P2HC0|WX60RH*^{QLU@0|5H|{{#UF0TBZS0`~p`{`&>>`1$k(1q}NX0RaRC{|F2V0`>R(`}qXz{sIXE{R{*A0|Wp60}KHN3Jv`P2lxg6{{;dI2K)gC00sXD3Hk^7{{;jE{Q&g}2n7ER3iJf}`}+s.00spA1q}Q90S5vA{r&y;1`YB56aD!40S)i^1p501`v>~$1N{N}7X1GX1N{E.0Q&y>=LYim2L1~B3jzWG0s;a5`~&_A1@;B>01x>G1Oxo<.hyn2{ssjE_5bhw{ssgI0Q&X){Q(3I6#)PN{`~R){{R6L_uCBf_y6t$1m^|~3i<5;<qQM+01EpG@&*y~2>u8K^aSJg@fGa^688!P.gIH1{S*ca1MD3O1@8Ow1MT<y8UX<G2K)&T_wE(`1NQm|0U8JV0RQ+70|*2g4G94A_7d;_0tNN__6hm<1Of!{2>}1}|Md(J`v3e2_YwOC0RH>{`T+j~`~dj<{Pz9{0r=$z{s;#F|NjH~1pf*7`uzC>1NHs^3H=cJ{Q39+`U(F7{{;UD1^Wi~1_Jl_4F3ZP2@D4J{s#61`TYL@4*3T8^Z)<+{0Rs9
1_1>I1Nr*)2>AR8`T7I@0RZ>={{8+0`vCm=^#T6`{RsX4`~(O5|N03D0{R5|{{sN~0t);9{s#IB`27C*0|fW}2L1a30t5g21_u5F`}YS0{q_F-{QLs}1pfj5{t5a300R901_T5D00jaA{s907{rdm_1qJ{E0|*EE1NQ(1`}+L#{QUp@1O@f`0SEf_4Fdf2{rdg_0|fj32.GB60|O2J2loQ_`~w8^`UejK{qzG5{QCX<{|x>E3;GWY{`&y`0|og8{15>A{{ICG2m$~7|N8I=0sa03`1}U|1qJ~8{{aI8^8pF^`wR#E^8fn.`uhU;{sj621pWK__Wun71o;B}`vU|60Ra91{R9L4`V0C100jR23;+lH1osOC00jj91^5L00qy<(0to{R0{sm40{aU8{rmX&2Lb>M0s;s6^#J+*|N8+C0{jU4^8yL}@DK*{0RsO9`Tqg`1qB8P|NaK}1p5a80sRB}0R9903kL!M3I_lP`U3{}1p5X3`vnO93H|>C_W2h7{rm(00{#2_{0RX42>$;71_uK61PA;B{{RmL4F>f300#m7`4Ic}3jF~3`uy_-{Qm.10QCR&0s;2+4h9Yi2LS-{2m%KH>H_@x0s02{_X7|5{s;H_{R0UF`TP<100sU60{{H>01x~71pW#92l)C4_yHOT1oHv>_6Q9H2MPB41@{OB1qTWS_v!!s1R&}N4JG#t6Y}lz>jn7-3<v-);`;082lEC001f~C`uPCu4)7WB_zVmQ.)L=&@&En^|MCR!1@{c`_Y.vG4gT@>2>j;$2k-;{000i~`vU#__zv>(5&!}E_yYO{{0#*B2=@o-{rVaF{qq6u|M&X@1P1j4`~~+0_XGj}1r-1K^#%h7`tuPB`S|()^Z*t60t5y13i$;B`26.(0R;W^`2i9K`u6_|`~ve4`2Pm^4F&%I_6Yp~1q2NC{`(070SW^M2L1y70{I5{|M~s|{saK~3jqK6^ZWw*{{IB{2KfmA1_J^9_WTC__5}b3`vLv}
4FU@P{Q&&^0tyQJ2mt;O1o!&`3Hb#S{{Zp>0s;C6^a%R@0Rsa71OWg2{sIOD0005|0s#dA{s8g-{Qv&@`~&<0`~d;@{{aL50|E#80RR96`}zd^`T+w5{rvp~`vC.30s{X42><{31P22G0Q3O>`2qb0_V@Mr2Mq=m{`&j_5*Y~u1P%NJ`W*QO3-Rmy`t=C-0QmkL.ey>h{rms)0|)#2{QdXz0qzR-3Hk*Q{005{@eTh80Qvz1{qqL_.gsw={QUy$4Fdi91p5664*~!M`ve8{1ONW}{t5^82nq@S0S5;N0sjR50|M^(^a2I=2ml561pfa3`u_h10rdv~2nYW9`33_41OEO21qBN81`GfM0Q>#@0|NaE1NZv;{Qv&}0uA{C{QUv@{sI2@1pWU81qJ{B0ssR0{000E|N8*}`~3>.1_1&4_W}|G1_l5D{saH{2Lb;7{rms<{R0940Rsd71Ofs7{r(L80RsN~0r&p`{s9952Lu5D0tf^F`vL_000aI30R06E0{Z|C1N{FA_51<`0|x^3`~Lj|{RaO900#sH0SNX51OW>I0sj648vy.R1pN8{0s;U72LJ&81pxF22.GrE`2hg`0{Q*{{rLp_1^oU50Q(330t5o%0R0362>|%}0|WIE{0IsR1_1T_91HjV1NQm$0tf;J@Cx%53jX&0{s9&T`S}A6`Um^@0{j672LJR81o-{|{rl_-9SY.I0SEr|{{Z~>`sVxk1P%8L1^*8K3;+!K_3Qcx00Q;_{R0001ONaJ_x}I@01EN{{|o{J{{;mG2Lb;6|Na63_6Gp^0P+I>.g#z*3HAg60RRC40|@Z`1p)yC`v3Rq^#=9>{{j2@2><^200I2`_yZ650RQ{}`3n921O@jL0RIC70sjU6{sR62`~wX91N!|100RH~|Nip%|Nr#+{{a653ke1V68!`T^#%h60sj8}0s{sH`vU*>1p^ZU2.G870sjB~{|y2O1p@^B0to&A1NZ.E{{R5_{{9F90QLL.0sH&`
2m}HL`2+z2{qhO|{`Uj{{{Z;(`3C&|2MYcK2MG-R0Q.E``UeU40R93C{RI8}{sR2=|NadI1pM>+{QUd|1qlNT1qB5A2MGlc_XGmw00jH`{{0dO3H|gG0`d*=1^@xy4h8D@9MTW||NHLs{0sX6^brU57akP>1P>G&4EX-~1Ns016!G*B`2hC@;{WgR8vDQ!2Kxc~`UCp%{s08}5drE11OM_900RE=3<D4E`}6|%`S=193<MMz{sIpD9RB$E1@im~@D20_{0jvQ`wIR21qTfO0R;~W5d{nW2._%I68HNC^aB6>@csSq{sG|z2KxN+{PY6=3I7WB1qSi`4gmHJ0t^NM0P_R)`2Yh4`Uwa70Ph0)5B>lC1Oo&K`tAb%{sRFG4hiu6`~&<A3HSr{2m}B9`V0LA{s9010Q~s+`t}0>^!*6<{{0aA^8x$*0{;Q}0R990`UU;`_5TU}{PhnB1@rX``vwC91`YxL{r>_3^9leA5eEJG{1Wc^3jh=U1_2H82K)aD_xJ.;`TP6`;{yo>{`d3.{0RB_2=)m25cl;80R<uf{QUj|0{a690`~y^0{;N}`1=g.3Iz`H0rvq1`T_Y0=>-%J@&En)1^Dv-*ct`y1oapD3jFcr^#At__5J_!{{{y63J3xI0RHp>_!Aoi0018t>nP^|@&xht`uF$u_yq^<1OMmz|0omy|NPwZ2><*T;1CP<3;X!;`TOSq@(KYB3j!4Q7X}LM{nPdR7z6hN`2F.>_yF(q3<m%M0|fyX-Tm$g-3Imz2le&|7Yf<_^6U-y.EMcD1o`a{0|OcI0{$fR3g!Ff0t@{g`04fy^!5w{{rdP0{0I67{{RL6{{I31`vm&``v4L5{QL(70to;0`vl|w{sRB|{|Em62.PTD5&HxO@%{t_0sjE_0RIRC{sIB{1q2NI0RsX6{{R01`Ud|11p@&11PBBD|NQ*=0}BHF0sspE`uhR_0sHy.4FUZF{QU+00Q.RE{ssIE0|Wx__6z<21_lKG2m$-|
1N;U1{R0X51^x#B{sRjH`vd~=`2P<E`~mm@`T_$40|^KT0{;B@1P=ZQ^$7X>0^|hy1pX2T@&XM40rCyl2.7cA6!rJ}6y*&C^8V-g^aB<W^#lC^2mulL3=#JM4Fv}J@ADA}C<6!T@d5n).*|g|;s)3Y4-N|L1^ox{{}KiO1OVFv{1oRL>;&)k9{vyk0|y28^#A.;{`>jx`U4K}8UF$M5BwJa0s#E@0t5i~@d^I%4gwMV4+;kT0s#B{_7.*H2@(hl^!f+;^!fq%_WSGo0P_$6`~eXC_W=R@`~c|w0tWU1=.DDw`V$5I0r~|70s8|00tN#B{{jC4`~&|7`~U.3{ssg20{{O0{00R71_S~E1^@y12.7BB`~L+01ONO3{sIID1^og20R;*E`~dy`0{sL9^!)z;0s;R70|WyA_W}I.`vCs~{{adL{{IL4{{sW{`2PR@0s;W}00ILA`~d_70{Qt1_yGk2{P_s~{|5a08TtGA2LJy31p)*52m$~71_Jy80QeL6{{aH~0sjL1`uza`{QUd@{{jF4{{a5w0{I021^oR2_Xh+0_W}X$`v3d|90C6I1_1N{4gdb}0Rry;{rT|#2<#Q~3I*W;^9Aw!_4*1178(BX`2YU;1N{pM|Ni9!0tpB23=ItU1_JR1`UCX>^aBI;1OEaB00jIM`waI1_yGj.{{r^_3Je7V00{K`^#l9|0sILQ1ojOL1pD;^{s92=3-|;6^bqy|1NR311qcNO1q<~I0r>q2_5k<q`U3m=0uBEC_Wk|-`~(O2_x}Y3`~e3O`Sbb)1p@F5`vL(11Oos25C8=J{Qmv=3jO{6{{jL4{{RCA0{;O9`v(RD008{~_5cG12m=QE0|EaC{{IL3`U(C9{r(342LA^A{Qv^>0RaL9{{sX90R;j80RjU51O@&5{Q(6G00aC31pEjD00{p80S5fp0|5g1{|N*N1Ofj01OxH_0{#XB0{;yI`u6()4FUfD009951ONX71PA>70|M^^`vmy}009O4
{{sL9{Qv$20RIK|1OEZ&{qy|*3;+KA1Pc8a_Vf!C@CO6|843IW1@Qp-^a}s.2L%HU0u2fO1rPiS{savM5d8}D0tyZO5BUNS`vd&=@%Z)Y7YFPC1_Ac}{rd9&`~U^`2.p~G3jX*F{Q>&={Q>d$0sHsz{{;I01Oo;I=.VS;0}uuJ`~n8}`~>y.0tFBN1^fmE`TPw81N{vA2oDDX^%4g4_V)$}{{r{;0|Wo~3JU%90RsI7{Qmj;_X`R8{{#E}3;q7}1_}cA5dZrA_X7(A{sIgA{Q&*{0t5vF|NaIG0RaC20tWmA`u+9z`v.I7{|5a60t5a30|fp21px;A0RRC8`~3a_^#cC+1Oxv62m1s10{#F6`1}9>{Q.91`wI95{{8j&2KWE|{{jF70RRI92.6~G{`>|4`uYX!0R06A`vCw91_Ap6{sZ^|1_t^3{`>j_|Na2&{{jaA2LAmC{00630s;R40sHm@0t5#8{Q3X@_yht1{{a020|f^J{sR300rvg>`~VC32nhKS_x}n93;7E85D4=8AM5@7{tE5-`wjp50SXBJ{SFQZ.e+^N1p)*00sHv<BlhhD1Ns8.^#}I-9R=VF1rH4X{`UOy0rLXv69@Df2>|g11_Ao`1Oo;P5C`-70{{dA3j6vB{rU+01Pb%-2mT2G_yqOu0|fgJ`~V5|2LbpC`2i9A<pco-^#TY01n~j~0sjC300a8+_X6tw0}1j10s;U4^auh00|@yB_y+t41^)jL4gvS~{|5m5{sRCH{{j9501O8K`3MO2|NZ^{{{aLC`2_6~0RH~^{Q.L55&ZoD>jwq*3<w1T2.7BH_X++50|EH<0R9aH{rdj=0|o*92.PcO0R{U1{09U1`UVC0_xuF<{RRFI1OEdC0s#gJ`U(38_yY^.{s9R8{{H>^{RQ^@0s{F10|@f=2m}KE^8)|=6#D}X1pNmI00;dA1^WO30{`>-2ml290ssIA0t*5I0{#T_{tEj1`~n95`v3#~0RRO4{tE&h`SAMl
{sjl}93BDb5cLZC_Y&&@`SS_}2N@sU0Tc-I5gHQ;.ECig{00^MAPgV`>JHia;{*xs`S1V({0SB5{uAo{`2z|2@C4=d{s-a|=nVe.3jPS~1pM+0^9lG3{rmm{0SEx|4D$j04e|^J`~.B}1OW#1{RRE*1^e>@00s3369oDF0|O2R4hQ=K{r.X4=>PWa0QT4e1^5s9`U.#X0|Er|0SDm(4*K^A@cIts_zMC30R8_3|Ns35{Qd&_0tEp6`~&.I1N#E{`u_j|{Q&>+{0#m80tW*9_5la|{{;X02Lb~6`uY6=`2hj}`2Yd={00I70rvm|1p5F8_WlI^`~.C2`vds}0RjB`1_}WE{{a98{R92`{Qv;`0r>>{`}qaz{QL<6{r.FC1OfN{`~ma>3kUQ70|fm8_yPd&0|f*F2mt{A0saC20|Es7008.300jO00sjL8{`vv_009631_Ap8{RaaF0rdX_1^)^I{0<8I.*0bk2mk~06YT%&5AXsA1pN8<|NRLE{09U4`t}g^2om-Y^#=9#_51`3DHr<i^7#Dp^ad9M;REUm4gDGL4+k0Y_WJYo2mI^`_z3F..g07&5djJz4;AYD`vn631pN5%5Apr|4EOx%1O^iO0`&s^2LbB>^8p9;2m<^23kV1P@B91<`~3m_1p^5P0to~U^ZEV$@&xn;1PA~50RjXC{{#aI2>AT>_X7F}{{0C53jF!{`T7O){rvz4{{saA4F3NF0Q&#|1qA~D{rm#{`2z_E0s{*D{|5g9{Q.96`Tz$72m${93<CcI0RIF7{s06B{Q.F90sj91`~v{.0sZ{`1o!*}0RI04`~m;@1pWUA{sRI60RsmB{{aO8|Na341O5Kz{{jO70R037`2hm||NQUy0sI951q%ZJ{`&.44F3ZF1_cBI0R#R4{{I371pe>`0|5U00RaH`1Oxs9|N8*_0RsgC0R8{_{s8>|0s#30^au+7^#2F!@&y9}754o60{aC11N{f-1N;F4`v.gB3H$^37!UaN
7XJJ8009sF5flyn{0#&D^8pR^0R-{=2L%uM3jzN81qTEM008R!{|xK^-U0aY4EOi`3<UfA_xu3>1pxZ~+WYzW2K@gB^a}*^{{8_H`}hDA|L^$%1o;j45&Q!E.+5n;{{{j7{Q~|D_5=D2@&W__0{8Iy0|fy41^xB}{TTcP^Y;by0R8>-@cIb#4EXT}2nG8M4FCKE{tgxb`2+;{&=3ar4+9DY{s;#72m=BU2oCiP2@m=W2oU)Q{Qd>#2>=lY3=aYP2L~Ds`33y|{{+_u3<&=Q2mBBP0|EU8|NHw01P}oK0{s5|1PK!b0}TB90Q>h90}1~E_67a}_XPs_00#mE0Q>(4{{s8$00H_03<K)@_Xq.11O5p9`wImB0Sg5J2Ll8E{RIB}0rvL)1O@!_1_Ji`5dQ-K|NRIB1pNE|2>Ap8{`nFB1pfB)2;>F;^YjGy76u6a5dru92mT5F1_1pT1^y8X2=M*~3i$mA2KW*D1PKcF<@5df`~n000s9RA0SN*I_w*AD0Qvs`1^W91{09a50sI8~{r~#){sjW.2l.3l_X_+K4E6^F2KogF0|5pF3kCoY2m%BO3kmu32>t>K2j}Y<2mc%h|NjX4_y`FZ7X$eL^$Q381qc5F1q1>L_5cFv0RaC14hRDk^act2|NadC{{H*@4h9bK0t4y#{R;~k2N(VV1^@>R82jx583FJX{}1>53H=8F{{|N14*dWW`ScnH4D|~60Q>g{=nDz}{R{i-2KNI92@whH2l^`*1Oos62j%e<{`TSo`S}F}.ehxy^9S$+00rOx^z8lu9q$4K|MAiL3ls<E4*mf50}kj8{`UO``uY9|0}A;B`w`gu{R8724DJOK2>|=#6ZaVP0ssX61q2WM3LE|n6Z8QQ5Donr{M+mT_yGwM{SEg95&HS|00JBB5giin0tx)|`~Ud-2>Sv82.F>42LS%~1qB8F{{sc~3k&-F2LJx_{rvX={sR66`ThXw0`LI(1_uQC`~w05^7a1w{ssF14gClN
00RE}_XGd{{15vG2KEL30q_G6{RR5<008&<1q28N^Z^S5_yPOy2lxT{2.+@Q1N;Q-3HSy900Qp=3jYHG@&*6_|NR31`}_d{2Lk^40S5j40SWgD_5l12{{IF22n7ZK68i)G1_lBD1_<~800aC0{t5&81NHq3`}GM38vqLf4hRMb2Kw^|6axqi`~nFd0uJE={{#vH0R{mCBLV;h>-P%;5Ca4A_x=O*`vCm^0SXBA00{*M3IYHM{|5gD1s3`Q2m<~C0QUOt{rLm~1Q7fh2n!4b@CVZU3-$y301N>o|L*hj81)PL4*v%54gm1{0Q({P1.=|w-uwO>G8Os$0sZmt0qF.*_5cO~4Hg6h^!xM!1MUtc1Oo*P2@UfN0Qd$E^Z57p1Mvm.@Bawb0s;OD`TPd|{rv#@{Q.03{QLX`4g~f7_5Jt+{|E{F2muKD0{#XE0{i;-|MmO<0|Wa2{r~#*1qb&5|NIF8`Stn!`}h40_y7L>`vn08`S=0x0|xp61P1*A0SE&A|NZ+5^$HdS1^^HU=.nt<4*v%V1qTQF2.`Yh{tWmJ1pxy81PS{D^!o+z0|W^L3<LEE0S^KJ0S5H{{{rj*1O^EM1P2QN`t<.*3<LZQ{1OTU1qlQE3k.zm`VRR4`~m<1`~.pF3<v)N>HrA(2.GiV`wRd0{0IaP2MY-W4GaJY3JLZF3HJc;3<d}a4FLK92.7TR`~~^_1_Sc{2MGHA2LB5E^bGh14G#qi0s;OA00#X62oVni0|WN#2K@O1_6!C0@c;t=<qQSr1OfW~{0svD`2p.$0Rj&Q2>tZ}4hsYd3jYc9{R#&B3IqfK3i$~I4+jSQ_XFnl2>Ss52LA>00R{yC4*>@X{rmL-3H$&33IGQR{R#x}0Qm&|00IpO`S}3+0s{*D3<~o201o`~2>=272m|{4`~mj>1PK2A0Q&w2{Qd.50SNy50{;U92mJI21qb~C0Q.9C0Raa72K4&_3jqrB1_%iU`~n69`27I{`Uv&-1_Sf+0{H~@
1_S>F|NH{@1OWp51p)#1`uGL^^#$(;3;6#8`UC>`3Hk&E|NIFD1OyBB1ONa11p@mB0s!^>0sH^}{000K{R8>._yqa}{P*$v`uhV3`TG9-|MUR;`UC.E00RLC{rn030R#X10}A*K`~.H@2.PHD{{8{`@dOA7_y76;{{i;={S^fN_x1Vu_5$|&2LuBL0s8j@`TG6+2J;3A0`dU*4fz27@csP%4*l{7_X7t01o#XB0tf^I`1k$({rv*<_x}L-|Na8_1@!^;1OEX5`~n31@dEt|{sjX82n7NI1q2B50|NX50R#8<0|fZ.1PA;7_yGO`6$1_c|M~d>2m<y61^@c}1OEH}`~d{|0`~z31@{9100R9A0S5dA4F~`N{15^J_5=q01_K831_%BH0RsF7_yqy`4FmxN`S$._0s#X6{r&_A{0IpF2m=N50}Tca{Qd_6|NRUF2mk*5`vLq10RaX70t);L2M!JV0Q3X!3jO`@`vvy``uh^`3jPEF_67a{0{{Z~{`&6=0ssaB0|x&H>Hz=-{PX.*0{Hs*5dZ)R00;s4_5uC`2nq2E0R{g800jID2m1c~0ssaB0tNdK0Pp+$|ML3!_7M;D2Lkl@0t5a53Ht~H4(#{.{0Ijn1PBWQ^7sr1`~.IB@(c9<>-GNw_67$2@&*3@3HJ~G2m$-..-&aW{Pph#2J!;>0r>(9`TzIs{Rs*Q4+ZW6{s;^S`}_|90|5mA`~d_B`wI&J2oL}K1_=ZN0sjmC1qA{72Lu880|EU63jh26_y73.4fh2I0|W^M{|E^F0tE~M{r.F50tE^I`v(ID{RI5>`3wXL`vCm`|Mw9B|Ni~~0tg5E{rmv;4fOv4_WS-13IzK0^9BJ81Mw5{1px#A0|fo`^YZ!n2mJ#8`1=z3.*ak>>-X^l4*>}b4*B)`=lKo)3;z2Q@Co_!{|)~I`vC~{1N{T^0Rr&^3j6W`2kjBz0SpfP0rd_45AFs8&GGpb0O<h)3Ip;8_!9W|0|EU83<K`}0tEmJ
3kMGc^z-x$2Lku`{{aH`1^N2|{{!s&0sr_51`G%V0|5jT0Q~{.1`H4Y00sO5{0r|G0rvnJ2@nAQ1^e^(^8Nw~CG`IR1_$*R1N->-3;pl{0{rj=0S*TW`}_s;0{s2|01);A{Q&*@3jqKN^#TY00SWyE{rUd(0s#XC{QwaB{|g2J1NQO@|M~g<{si^.1PuKG3<3QF`}zk3_W=bC2><>N022ZF0Pzw81q}xH4E+oY`UC>;1_Jp53;+iN0{8*@0_gVu1O@~B1^)R267&572><%|0r~(H0Sp5E1^WdE0}1!{5d;S8|Mvg+0|N&MBk>9Z59k2p7WoVk`qc#r2mB25^4t{-=n.%1A_n*&Aqw#P{^|Vq;qd|o_yGj+_SXCN6!8E1-~bNq|Mc_&6XXL01P1)@0TBA_0rvMI_yg<u80XIY`Sl0T3E~Uz7Xlaa0qF_j{tO2K3C;%$4*3fG0pSb..-lXzB.to+1PkW.4EqEK@%J0~(eeHf{NMBV694xD{s8#t^YQcZAnyVg2o3=U_$>eS0rLd}`UdUy9|X.._y+mf4dMX_7VZ<`=J*Tx{r>_2*aZ9k>k<gz.(7N#=q3&8FAM=9.dkdK6!zp48yocN2I%t#1mgG!{{QRrBlrOc1n>#@2lwp|1Rwte0u=rV2KyEw.F{+i_X++0>JA70`}hC)8|o1B2>1K%6$A+i=k^H%`x5~6;_VLn.;H;WAp-pw_x9@R2KD*-`vnUM`1k4x_~-Qc2L1K+5&Qe{0_zO>1.%by0}TZS1PA{J1N9mZ@(=j*{sr#-^Ys1g^6dQq.CJvr`4Rm71OEN;;R*i&2=)#D84dU22l@%}^#}&~1^xXA{{#X82>|`)@CO6{6b}Cc`tSn|0R;g84Gix7_zU*>0Qdd(1nu((00j931NjCD1qTH91`7iR`3&z99oYHy@&XC_01OcSl.~$q6&f1Q.DP-_(iidpD)ssW@bVJiBMjCkA0zVm1<D5f9OLiu`3>;vAK.D{Bkbzx3H$#L0u}-J
`Sa)g4&n_N@fHu=8X+bN^7$$U3H0m<2LJ{E3Hbd13IYfW3IO{81_1jA{sRH.{s9a90|xd42K@s3`1$_;^7#e>{|EF40{Zz00saI8_WcS81pxQ}{Q3+300IUB_x}k01pfj5{`C9.{PqR.4)^s4{s;>I`v.vL1O@#D1oa3B2LTNd0sjUD1O)^P{q^wy{RR911qBNK_xBJ70Q&U$`UUy_0s8<90SNZ~1^ELF1pOEG{`>s%|NaL3|N8g-1OD*`{|5pE0sa8|4FUB7{P_d|{QwF21pEU3{Pq9`008;`0|Wf}0RZs_{`mC;|Na97_yPj~3k&)H2LSs95dZ=E008{{68{4A_6Pz81p5sL3Iq=S`11A%>;41*00aL50|f&L0t5p2`1=O_0sH#{_5Aw>3IO-_{{{H_1PB23`vUk11Nr.1{|5LD`2h$A{sQ*~1po5^{{R001q}EN_yGX|{R98}_X7s`2nhfH`~L*_1O@v0{{sp31_}KC0r>.50|f{I{{RT{0Qv*{=m_~B=l~A^01F4|.>7MF2KNZ~@&@DY><s-20|Of50u>7CArJ)s^7HKa_zo=gAq_1U;~3ll@C).j.gHfW@*5P^1`_82{1X=W`tafU1N!S0=m!P=4gvV)_5|M$_Xh|O`R@Ge3kDGCApZsZ9@`KL_Wb1v{`mSA.+^0p3=<6h5fU9467~lc3;rAgGxQ4h_zC>^+W7V3^ZNM<2n-kb4Gj4T{}2`J0{Yql`Uut_)dKkc75Dt)3G(#&`0V}%^Aq&~@Z|v${~!VN>=yO_{r.LE2>km7<^~Gv;Sc=({`Cj{4-5JL0TuB2.iKj*@dFt45B%@.{|oU32>tT}0sjW^`S$u41PT`c_XZ94{s#vA1M>R&4g2lv@7wnq#qtmm6!Z$=<YMIi6BZ}n0VCA-@e%v)3Izk``05V5R1Osp`wY<z-1RlvHVZWl)=a.J=JxX7ALsA$>^1_.2@T@(0VVV8.9Sj4{vql1>M>vi4)ZVP3LV(({`UY00to;P
_y7U@0}}cB0ssO3`2+(C`wRaA4Fc->1O@^90ssO32m%2F1^Nd62MPfR{QU&^0tWL33jh86{RsXB0Rj9E.+^L~0saC9{sja201pWA|L*ky1OfF00RsI9`}_U<|Nrmw0RZ^{{{093_67><{QV9H{{Rp8{{05{0RjR93;hQR_W1n&{Q>m_{R9N_{R8m{0tXKF0si^}1p@>A{0IE}009aO2>t{C`}_m!@)7|E0`2_(2><;M@B8^1`vv*=5%dZF<ooOe8SEeO`S1kx)&c+C_3;V&3.dv61QZPp0Q.3F<_7-}3=8r8`}Y3{>jw_|7xV!D`uFe*2Jq)07ycQ`4C@~j^#>~f{Q3e8@CWwi82SSQ`tk-K{`%.!A^Pq1=<VqZ59b>F.F9z~@A&`h{{8mz3>^~*1PBfh>*xRp<.QhV6Au3w0_61k.hgn85aS08`2y|;4gmNV9seWM9PJtl5)&Es_xkDm`SuU_2L=B6{ssLG0r~<M0pA4x=<D(g72^*M1m@ZU*A5Zv2l)sW_XZ^l2.-4Q015N^;UeM;6Y>TT|MmSJ{~+o72=Fim{_+0>3Ekof761(L3Ev$U1.(pN^!fiF^biF50t535`vdj~^!e@$8}9<{@ZSdo7ugg50sH*|-3SHj5&8`T0S5&J_y89R2.hB9=MUZl4*w7n{`&721Qz@H2=o&P_2>ik^!4);6ZH-I3Fsvd1^X%q.g9T6`T-mN`TPF*{|Ec.1N;UB1@!y~3=;$T0R0T|{|52-0|5X3{0Ia2`}q0j2mb`{0uTcT3I+lM{s9F4@(K(90sP|m2l@mB2LuWF2mAu__yGC${08p>`vm|13;Xu<00aRB7ytki9UAKT6Y=}^<h%+2`3BPi3+5I08{q!~;{^5g3IF~n%MS<&2m%1|`XcKR+brSe4Co6G<oPov>I&!(0pvjY1@aL31;+6G1SBKs5zh=32<#aG`uhAF{~!zT`2Yw6^$G|1|Ns620000G0SpQN0sjRA`Uv;.0t5*8{s9B|5D5bY
2LS&I0RssA{|5&D`UCv|1OEdB0Q~|30002^`~w39_z3p`1os302LuBA{|gWF1@;C7{|5Q-|Ns5{0|)y90{s3400ap4`UD30`Uv{`^#T9<`vnR9{{aUI0R#91{R0RK0Q(971_J^C0RI960ssU8{`>;={0000{QL<5{Qd_9`}qL}0tE{F`2YL_2Lu5G{Pqj@)&%zU8V~>c^#%kF20H}m2ptF#1tZ-IBJTkc2=5Bs>-qs4@%ZlS`uPn7_W%C+4F(eN{qi0M7ZUdb)Divr-5&Q5`SBG6{~i$u<_z)w0~Q10_x;`e0to>U4C@Ez*%blaAPNlL0r~n78652I6B`r}02c852.YfL3hV~-=>7l_9rESn1@apI<.H|i0P+X&^ZP0k9SZOS=o0(|=nMHH2@)Lm3LXyw@&x$U1rY(z3Hi|e1^Va^4c-y<@(2U&5DW|y2Ko5_`v&^`9TMXi0XgRhAm8Ko<n!(X`TYku*6-@^1pfW~0S^5E5DDz)67eMj4hb0!_yO()@*nsU|K}0@`}z>~=Nk9z00j8l7yaV>3iJdK82JzT.*s|+2pR(n`~2.%8x8ga6Abwb0V4G14(|OA=kEFh0{96j>GRd@^#lv{2L}cP4EX!!2KOTS69)<k_WAh)@e%b8{pb<!{tXTa.hx(l{0<H94h`xB3jX*E6YeDa3jX{V2K50A1N;C52=fL7{RaI01OD.3{R#5&2mSW~3IqcI`T_+B|M~v={s92={`va@2mtf}{QL3!3j^Tq1ojF5`}_j@3;Y23015^Q1oQj|1^5RL3IP7_1p@&H^#c3#FCOm%1py5D<^2N)5e(rC`yS-<G3X5O687}}2n+sAt.B9X2Ko=|@)6+)`V{W$3&SiA{}>T0>Kf$~^A{!-`|ln81jiWR-YoYS5#a#_5#YlN02Kfe76ljh`~m+60sjF1`uzy^`S|+)1@#IB`vV3I^z{1u2mS^I00R30@B;b%0rUa@`}6.*@cjh&`}_.44EzHF3IYZN|N8p;^!N4w
`1t(+3i|i*{PqC=0Q&$00tWv4`~U#`_x%9`0}BHC0sj5_`33|70{#IC`~e04`T_y`3ke1W009682lxvD4G#nP2K52}1PBHM{`>y*0s8*@{R0F11pop8{{jID{r~_02L1W`_5A_``}+O|^9uS3{PhG00P*k&@(BV41M~I`{rlVn8w36o4F&)7{SE{74d(*z{0;lz3<~fN|Nj*I2;~F=_Xhj}|Mm7174Yy6<Mt2j1{xRo2NwPa0}l`p{uv7E0SM>=5%C8A_5$4a5(pCBBK7.L`uhb1`T7I~>;4hu1^N2=`1Shr7xDKE`|J7m{{`^y1N{6G01pN9@#_Q%0r}wo00RaM`vT|%8rC580tXcZ{s#~f1{ntd`VaUc6B+Rb^a1P%@c|SD0|W>43ls_W2lNK=1_b#7{R{RC5&r=H2>l5I3H<>52=@B-0{j310}=lP00Zv``0M-v`~>+00{Z^_0|4>;{_Oha{{ayV{sIdS0S^ZY1qB2E2K@2{^ZoMl{rva!1{Mzo^#=O`2>uQK1P2BJ0|N&O4h8%H0sagL1po~85CQ`Q00{2$1PA;90`>p|_5uO_2>=5O1_THF1pomB`vKw)^!Nb&_XPtE`~~;}2n7HH`TYkB`Ty`5^6lvY{TUJb4GskQ8vP0V7zFeK0Rr{s1O)#E`vD8{1qKBQ_5}L=^6U%#4fz8H0{sOJ009CC3<(Pb00aC0`veLC><;.-0tE5_4F2>B`11t#0tXBI0QUO_5(Nb7_XO.#{sadPB^3ku00apA01o#4{`&U`0RRUJ0ss&K000H{0uBuA;_UPU0topG0SgKF2Jiq72m1N|^8)tw^Z6A23mp~h3<moI4+r-I{}K@K4F>=1Ap`dT{Rac^2lWdC{tWW=5cL2C5efnO@%;Y^0P*(r1N9*d4)q1`.*H@.0{8>+@BsYx^#}n7@%Ih*(Dw@y5c3WG{Qv.C_5=kD@dF*}_Z0*M{SW8>1QG=G4Hg*o2L2NS2mB%X{rdap1oa5#4gKgE^A!IJ
1NH6*3kKr-1qKxa7XkDC=o;|$_wxVm_X-N}1OW69|MnO02<{OR{|gES0u}K84Ezrf^Z*M53J.YU^%(O5`VkBT3>*sn2m=N1`0x7${Rrge6apOg1qJ;95(XOi3jFu;_Y4FD0|NH|1n&.1^b!Q``uGj.|Mmd-01o*H`ThU{{Q3<G1qcfj|M&+4_xJJz>;4Ms0Qmw8`T!0J1`rDg1_t*23IhB8{QUp`_V@e;2.huH9{vX569xeK2jTGu@D%_0{rmO)0r~~=0Rs952>Jc$_xJty`v(OW-|z.r;^p`FAO`6v`Svj)>-X{V{paZT@bmWs5$pT`{UiA7`X>Yw`U&<C9|8po1N!yx{sQy>9tipX67mV*6!Gx`_6_^}3g++n0|pZU5dr=g6aN1C1L^k&1^V_8`}hS4-S_tj4h#eh_x%b7<nHnH2mtr|{_yo03;YHh_z.pP2nY57_X+a%2@M1S1pwyn0uBWn`3Ly@0tEO03;O%|@A~8i3itv582$zZ0sjLA3I`Db{`vC.^#u3;.DGE(`2_m{4*dH6_6Yn23IF={1O5>W`TYC>{{{>R0{jpS{sjE~{Rr^|4E+oG`v3O+{00F42.quP4g~=K1^w*=^#AYt0{8_13jq`a`v(XU3<VeW0`3d~5C#DF_5=|O.f(Dz7Xj!9`TzR)4-)b7^8x|~`Skq<2K@sK|Na5~`Tg+s0`c+=8~OzS0Q2Sm1Q!hm5Fr)!5DfJD{@v#A>Gl5w3;PuO^#msf>;CWs4-ES63h4m%9t!>i_ZR*n)%*hp5D)(J_y_gs|M&Fx^%&m-{POt{{resN{`va(1_<xz1orFw1Oe&(4E5{y>>mLF8VC>g3L66g0Pgkm|MCR>0Q(OB2M-_h@(u$801Nu^82tU{1^xpH{{{aL`uPa~2L%c8@c;++5%&WI@E8UF{`T}9^ZX(J_x$<$2>}25.cx3A{qXbg8w>yI=n4}70S^2B4FL%R2L<#51OfH{2n+HJ{0Iv6`U.2|_V4}-0S5s40SEE}
{sH;;_z4mP`~3U_|MCL@`1l3(_y-I32KD>>01E;T0Sf#D0{-#(00;&I1_kc{_5%473jg}|{rL#<1`Ou~0{Q^~01pZW{00T>3G)L31@rL%4D|u__xc3_`s4=({QL(Q1NQ#.`SSY-0re630|4~;5%&lV_x<bo|L*$|02uM`^%N5P2kiy=2M-7W5B&`K^8NMuArbWU5CZ=F.ELu%`40l}_WAYz2KNgH68;ec0rU3u^6BLF0sjOI4fzQP8SnuB6%Fbo{qP_S.(FUL7yktP{_pSv5&G~G0uui8.<4mb5f1VfDhT-w`wj#I@eub078mja3-|*668-cJ`33gh_w@Mw_6QRW1q=QK4E6u.2J`3%0{8w52Kx*K>iX>o2n_uc`2q$C@Amoc4+8@F{r&s}4E6#501^WB^ZV}j1q=EJ3<>=31OM>=^$hkA{`3R>0rUX;1@8a*=m+@#5cT{14g~`03GV~|{QwpO0{Q*~`2qR{5#$OK@&5!10R;Q}_y_wD3H<d77WESY3I6*D{rLa|{1N#86bktT`26.`1pfo-1OoH$1rGrR`~U_61_uiV75MB1^!Wq_5&H)K0t_nj{`>+000rs;2lV&^69EAR00R9O-312$00ja50R8y;4EXW%@dz6X4fP2E0Py$s2.F~8_W$kY{q^ex7z6zP2MOr)4GsVU2_ppg2^9eO^xpFL@9+ZM4*moG{}ea#^#AiB2LS;27Ukpv8v6nT`4jdR@caP*3kd%F_yqCe^#=6m3.uLl0rLJ9_x=R{`~Cs{@A&HB2mS5#1_#{u8usrD{T%cS3=IPB1r`eO.*sk*^YaAT0ty28{{JEg{0I^X2Lk@_4DA2#5BUND3k~=R1Ood4`wb27{Rs^06zuy3{tE;O{{Q(7`|}bH1O)yD2.zK2{{Hp)`1kM<BL)Tg@dy9@{rLp{3;y}+^6vo&`}qh300aH`1^5vJ0rLw0`~wB>`tSz#74`u1{rvzD@(TO(`1KD20Pgz(1^W312m1O6.gac2{QvS2
0t)^B3k3)P`u++9{0RpQ0{{;U`0@Jx6#oh5^!f1o_VxA)4E_56`SIoZ|NGku6!-lC0|yBO`vUX-`t1$@.h5`C{`&Ln0Ra65_Wln55(eV`4(Rp~_UZ5b0|WjZ1q$jN^A!FH02KZD{s9O5>Hqxg_XzV0{rUwF`4RsN4GjkX^Z5h*.fm=w021`}`w##i{T}J~{|Vdu`~w951pM_B@c04%`~C#p{s0j33;_KA`VH&#_X70~7VZZB^Xu{m3jh8C3H|o@@%#S#81Vx9{SWpH^!o.=_yGO~3j6s6|MdC)4f_B2_6+;(`2heB1O)j40t5sL0ss;K<PQB36$}Ue>jwbu00{-~|NZ>~`3407_4McT6Zj4I{0aLA1^D<31.K$w1o-&+5d{DO@dWu62._Z71Ns92`}PR@1Oo*8_WS|(1ONT-1OgZP2mJd04EGBG_YCy{^6CW+.+pF@{Q~<D{{{*L^Y#Vu4)_iA1oH&}{O|zt`U(F4`Tzh33jg&C695JG{sQ|93jy%<{15y8{s{yB0r~a$2KEH(3<CiB{|5s3{sav00s{&C2.q`a3Hk;B{|4.5{r(6A{s9m23<.1C2KfaE0|pWS0Qmy|1p5K#|NHp|0P+R*`s)Pu0sZmp4*>T70R#R00`dRw^#1S._X7(H{{9U01oZLy0`Tb@2KVd`@&E}4_Yc_a{Q3k07!nWr@)+~{{S^}q.EM)E{{HCp2<-Cz.EnAu{si_4`t9-y77GI$^bq>.4-yXL{`~j(0p95U^7;q^`2+p{_742|{Ph3y2L1{I0t^WY1Pk{h{1NK%{r=+#{{930@D1@8_6Yj@^Y9bu=LY}t2Lbr.3ljP9{QU$45&t6f_TUK%2mJ!`00ivz@B#S<`wR{b`~d_G5CIPM2K.sl`V9a6{r499`Rf7q2l)R53h({-4gviH3j6;Q66p)=1Pt;F<O=us_UH!e;r;;x`3m{%7XIfI1NiR;1N;d10|e^(2=)o@=;QbA>jwl11Pl`d`seKb^z;P&5C84^
0{{l}0r>p=@C^U{1M2zu2mbF95BCE7{rBbo1^xm64gUcR_6-T`4*T#E0`Ug=4E_D*0Riv=_wDin5&h-)`x5N+@%#@J`~npM4FwzxBo7W24EOH-@A&rv^b_^_;{pcy3Ht*R.EC}z_yY<80tW5=3IhQN0sspJ2Koy9@CX3*6AJ+Q3HJd03jGH91qBNF4-4=C`}zU>4+sGJ{{R0B@%H`o3<(4Q{`>*=2nhlV-~#ab`TPd`0Rs03`~wRF3I6~I_W}V30r~y;`TY0y{{!{`3jz-P{`eCB1PK212@MGU_5c3@{RRvC{0H~{{0j8~0{r^-1OxZ(0sH^^@dE(}1OEa4{`dqF3i=NQ`|I)P1`hlP2mSy2>i7u$4*~r0_W%X^{R9*E{r&s_{{sC61o#00{t5*F2L$*96bcOc`~C0;0tEyA`UUp&`upeg2Kxd42L=WF_6G;~>-h=+6$JSN`~m+J{_O}21ojaA{RjRE|N8<2`2zg-4*moA00;yE{{8&+00jy5_6-IH2n+iI0tE>A^a%I=0R;#G`v3s+2@MVR1^@g6_W<.(`}Y3>0|Wu=3IYTN`1TF}`}PX@`2YX@2mA*9{`LCx@&En^`U~_A;tLA|1poO9^%496{_XGe1ODzE{QUR-`vwT|_4@__=LZA)5Bvf12mt{9{{apA`ULp#4+i%L{{R9E=@Ikr2ln*^`u_zE_x}O`{P79<2@MMP_v`@f=jHYf{15u=|N039{0jUR{PO.-@%Z`b00a351qAXH4*CiX1o{L33>5zn76SGA`s@M$5CHS^6bc6b0u1T+{0RE@`w#x}0rCU@`}YF(_3{r9_67P06czs!{{I5_0RRj82mAO10}A;5_5c0*`u_z10rUa~2Jr#^2.YWL3;zTO5C;kW{Q>_B_y_p<1OEO2`0xY=0R{X8{Qv~^_4@P<0PqF)`U3R({{95.4FUr7{|*QJ4*LWJ`TF+@@%sw*3H<c<01E&6{SFfC{tXN42.h%R1^4~}1qlcK5%2E~^Z^9.
^bh<D01f};3;qoF@BbDB`wt575&-lQ^!oJ=|MU0S2KMdc.)dZo4EGic3=0tY1PA&F_XY$1><9)40ucTW>IwMt3Iqum{T37r`uzw30|n~<{_F|+{{9352Lt@{_5A.)Ap#2Z0Raa60RadG3;z820u|&F.F<3@{qpn({09N<`}YYA`S}S60QwQ&5C#qh|Mm^@{`&#|`U.B^{{H~~0|W{N_zejJ`2zk70{8^``uFt!4G8=K`T7U^|Mdpv8~zLT`~~^`{R9IF0s#I7`3DCK2nzxF1oidu`~Uv|2M7%j1qliL1^)r>1poyB3i<;D{09652>J#A0tN*8{{$KM2@3@K0Q~v(1O55x`2hX={Q&|6`Thm__5=dk3kVGM`~m(22L%B00tx~Q`}p.-1pEU5`1%3=_Wk|&0{#XF{{;#I.*H}@01pQQ0rmv`{`~q12L=EA4+jPG2LloG1pf>P`~d(B|M.I70Ri&}1^@pF00IO1<pKod7YqUe^#uO>4hZ=81_ucg0s{mJ0Sx*1_yq*_`v3w41OE#J0S6EK@%#M>0rCw01M>pw@%HZk2m<;9_W%bE{s{&X2NMVO{O#`#5di%M@eJ|&4iE<Q00a5<^a1kp4fg}_1po{M`T`OQ5exGN2.F~M2.GHJ<`eb$1M~p^3j_)d@Bst}2KNs53J(tK5BmQ9.*jJ)`UVIJ0|EZ_0uTNp0}1^31pfd700;a0`33m~5cvNG0{95~^$Yw7E(-.s.gIV.2@3rB2._o35CrW8_yPSD@A~ri{s8*|_WJ.)`t1)0=.D%31pN;g^ZNtv1n>d&4*vTB{00*B@$V4!_yhd{^#K9~4*LA{1^ogG4*vWL`u_O)00!.00s;H@2l^5M1NQ+D`u_0u2.q5E{`L(6{PYR;4fOEr3JMGe5C8=R`S$ky4E_fQ_y__F`vVd14Dsy(4EzN6BlZRZ.FH!X;0o&o8tM=I6$1hI0P^|{3iKNK{1fpN6b|<A@Av-&_V@z{2n`4Y8|V2W=jr7f5&Q`J
{Sf;9;qLhB0s8*)2nYKJ9t8*w@A>l~`|<+t0r>j@^A-yG@Cyn8^a}v_`~39+66pK;5%dKW6aVc63jG7@4*d-8>-+!w{_p@6_zDFM0S*2B`~D3J`4=4d0|oZx3Ks4J00klq2>=im2lNjH0rLqG3-AB=0QLX.`1=I@<pu`>{sav3`3C+83;68w`uYR<{rCF*1PciL2>Sl`3IquL2n+%E3I+iS|N0ae{Qvy}{`Up.00;&10Qmg.1ODv*4FeJp_X`CG2KovB@e2b05c&W9`t<(^`~U<91^xU70RjX71_AvB2>tB*^$hj~2nF~62@wnZ`3C_40SgBF2>}ZC`UC<12mb;92LTBc`TF_=00|HO`~nC33HbQ|1NZ*`00saC0`~qF1_lN50saj7{qy__|Nj671P1#61NZ;~{P+R|0s-{{@DU6D2mc8N`3Vyc{QCp~0R{v04GsJM`2iB~3IF;C{{j&d0tx~I{|)&10tE#E1^fgB2L1#92nPlE_VWo50t^cI1pWl@@7n.b{|5yE{rCj<`~(RF`S=G0_5}3^_W<b$1q}ZP3jqE5_4)zw|NZyu4gK{6{_-E{8vp<G3IYca01^}a1Q`MP0}1;3{p|w(4f6^7|M.LA.C$~l`SA$t3I7BM`SJ`3_~-He1Ns#7_x%O}^$P_7{{;355%d7_5C#hu^7r8h.*|F^8x{Ql=LGxu3;65&_6F_w{|5^87ytPK`Stt<3kdY-0s{{I_4We.850ln{Qw01^Z^hE`}g.&_5K3!_XqF!^#ln1`R@t)_yz.21OD&#7WVV_1quxU`}Fz-_xu#~{Ra2_5)u9W|MdR<0|op1`~.X43;zNL|MdD0`vUg&{s9B}^!EM>4gv}M2.7iN3H|>H^ZxJ(4fFs80S5I7_51h*0s-{|`TX+z1ODj-@&Nk-_5c3$`3.N{0S^HF_wfz|9qsh{0r&v<01gxY1OpBL`}F@13I+-8@(TR%1nmO>3IG8R0QCO.2K){D1_KTW4*Cf16%-2l5&-)H
`t|q!4H5$J68`f02m$u;8q)Uw@c;=B{rvg*{{8g+A@TD50QUp_`1bcE_5TO~^AQT_^xXUc`11P&2m%N902Tcf5Cj1f`Tqd(7X}pr`}zwI4)FH+5$O*81^fm100{F5{r3R_`ThO.2KfvJ4fg{C_V@++|NRL72K@2.2mk!|0tN*E4gdxV`3L>}3J(nh`}qC}{{s2>_5Az}0sZ#.3<U@K0Q>{;0uKTH{RQ^<1N{g92L}BL^#=X+2KxZ_0RR2.^#cL@1^W^d3IqKP.h5}0@bdl!{pk4v0PY6*{`mh61pXBf`2Y0z@B1GF{UrnU{`dd}{r&my_VEh%{r&*>@c{|z2n_%Q0r&y__v-W${O<(`_w@1r@(1_=1qcWg_x=g>{sH>{1`7)Q5Bvo31PuBD2nh@W{tgZ900;B-_y6$p`}+L^82s}E3h@Z|`~.sJ{s0351q1&B{{#gG3jqoQ`t$Av^z{M;4jKOi_4@hv3j+E000a300|o;G{PY|G^Zfqz^#=6*5eo712>}QD4ha7O4iF6p`v30u.)m-!3H$o<2>1I8{uclG^$H6I^#TJ1^ZN+=3G)5|4)O!{@&5M(^7-xv1`Y@N.IiL7`~nUR{093B1o`~>6afwg1Mutj><t44_yP9-_zKzf^!5q(3HSW_4)zBF1`Q1I0R05`2nPNd`|<Vv4+#tW{tyH33jzNJ8TbDu1PA;7>-z%&^8W4v5%Lf33<B^9{{RB|4GaGb|Nj692L=ZP5Ci%3@C5-0{QUg.1qTTN0ty5Q4DJE}0{;mJ2m}NB0|f*E{PzV20tE{30tEv1{sjH|_x=0-1^f>X2MYi7{sR*Q4fXi&`veXC1o8#y9|Z3Z^!f4w_6Yz01@ZL(0`2_(3-bc|5&-=30|*cL4E+KC0QdtA2LJT_^z#Y({p}123l!W4{`B)71N8h7`~v+5{2As81po^F_V@.x1^)mC{QL^$3Jd=N^zQ`T01EF00|y4|7Y_gh|NQIi3jFB@5cc2)5bXT-|NHd*|M.aK
`St=S3HtNr{rmn5_5BeM`x5-{4($0C>-YQ-5cd5I2NmxH`3(yT{|X5P4G9tX2m|yI0{80k2mbx~2mb*7=KBKw0S^He.e_ol^8xn{8~^.s{^R`v`2_d-`~.61^85uA5cTo#3i#v}{R0Xc0QC0e2Kw*r^7Z@o67&K32Mh@U{S*Zd01*Nn6bJ|Z@(BzS@%;P!00I99{|fmA{|)~A`u7F._YC|5`}zRx0sr^^0{sB``2_Fx4D|{30`&a{1^Wm01^@s2`UMaK3jg~80s;pZ_yh+J9sKzT0|oUC4Gabc0Qdg-_W%g<3i1a32m0;>1Ofj4`UeC9.*H@w@%sn.2MYHB`~ms<3ijUn{rv9z^#l9*2>=BI{P^.w`u+y_`}zO-`TY.F0{!~+2KWUF`UD9K68iN80tNyH{Rk2b|M>s^0Rjc=1NQ&|5%=;24+H)H1o{OB4gCZH00I5&`~mU^`~Ce63ibv72>AB~@&^F.`~Us||Ni^{1p^5D2n_fK{rw0I{{#R3`Skw({{{j40|o{E1`qxE{RaLP1OWsB2M7%N_yze12=@dB0si~<2mb>E3;F{H1_1#D{r>j=0{rm@{{t8V2J{O7_yGq11@{L1^!5Y&|Na9A2n_uW|M&q3{Qm$4`uqR-{s;s81pxW_2L$#4{{;U8`~d~}5d;Ye`v(602>lEH`~m*}{rm;_1ONj02.PG}3jG2C1po;02m9>v2KWXD1O4y>3kC!E`veC3{RH*{4D$mA4+Z!H1pf^C3=jYU{{IO50s{K&1N;aC0{;N`00#;O0SEsE`}_wE1poc{`3w923I7ZU4EX~20r~|20tE~D1_TEC_XHXT`~nXG{sIjE|M.02_51|<{Q(FE`~m|31pfQ@0sICE`3d;<1PcQL1pEW<{ssB>1o!;>`v3m`0Q&$G0QCd}1_T8K|M&p{1OEjD1N;K^0{;8z0t*HI0Rad5^#29{0TJ~52LJ*70tWs300{yJ1po;N_Xh#%`~d*-{Qmq2`w<5G0Rs03{sZ~~
3-<;61q%E61@HUv^9KIx3Jd!9_x=3|{rCa`0tWj0_4We-`~3m=2n7ZB{rn0H{s7+s_5=3${09C81O5i^1rquQ^#ug~{sRa02K)&71pWO1{RIO1`~~*}00{RG{_qL+0s#U4{rdy`{{jKo2>k^3`t}3={rV0B4*m54{s|5O{`vw2{sI93^#}>|1_1yE_yqa<`uy_z1n&>{`xXug1@r*@3H%Q71^o*A5dr-J1r7}Z`UL$81QqWC|Ly_%5CI4N00#d6^9T^~3HuBM_Wk+-{r><B{tN~B_4@|>{{96L`2rLE_75WQ`vv|e`wja21^@U23j6~F`wajV009080{#E`2MPV~2Lk^53mft8`Tq6^{r(2_|L+Y7{{;N(0{I6C=luf(90dso^Z*U}@9YEk{R{E)`~30t|L+6*_Xhp|0Rsm200#6D1Q8JP6z%c^6zCfF`V;po`TPX@@%a$!{|Wis5CjGN`W)mX_X6+>{RRyK_y6ks`uqg+|LO_t<pmu08|@4C`1AAt2=)*I1_|u(00Hg(_45b`^YIJz`u7tI_yY$75exYG0`CO=1Nr~;_W}75@CO9>{O=6>{Qn9F3<v`L`3Uh8`wiv>{0jT}1O@W^3j`VU1l<PR@dp3~4*.4G{P_p;4FwJV9QzRY3Ig#A1Ofp32K5UH3j6i&_W}s~0rdj+`Uv>$6AB3X2M-4a^ZW)2`~n2|_XYa+>jL@`0Qvsw3k.Ji{si<80}lWB1`GTK2>tr#1q%1{=KkXm5D5qa1SA3p4Fm@P4E5^->jmx(5#|dA5BMAe2LA^85%v1|3+3tq`U3P1{O<h;-SPqh5(o7X1O@&41_Ac>1`GxK|Lp(}0si_G2M!7X^$qp#00!.94h;Pa2Kwp&_$3km0Vn_d`vL#_69M@J>iOyh{`v~|4GR+U1^@~Q4FmrF`0@Y>3JLfL^Zf!9;Rg5p4gu^5{{8|70{8#!{1^8C2lWdE0|EyU0t5j4{t5c(_XYM569oVU`}OAU0TTca4EG5B5C!l2
2Iuqs>jdiv3ita47z`I73H$aI7yA$Q5A6g71^4_5_22~^<NW^p5eNMN`}Yq41^D>-_5lq8{s06J0sjF6{0Z*^`uqj*{{8m}4+IGA{{8ai{1OiM1_uQ1{P_U|3;6K`-TUqB75DK876A<Y2.rna5&j+h0rL0_0|WXC0PqPM*7OAo5e)kP0RRL33;6c_4Fl{F{rCa}1O@d6`3L>^`v>^^^!@.=3<LTB0|Vsh_80pP3km@E1p5R6^!)Pn^8x$!4fg%`_Wum|0R#dP2M7TL{`C3_1_u273-Ssq.)~`w0SWyI{PY6;1N!&<0t+es_wNM%2Kxa71rYi8{RR5~>iPTw6%qjL5EJqH0TlZD5*!ls.Ewh>1^fX8-2(sr5&HH6^b7+A2.+`L1@Qd_0{HL.3<3lR4d4bN<qPuy`33#@1Ox{D{r&It1q1T-{q*|+4(I{)0t5^I`}qd>0s#dB3J~}36b<<Z^#|<@1N8$0_5BV0`1%R<3H<*E|NZp{`3(E{3<~@j{tfT`3IqQF`~d<3<_-NC`ULj$|NIF2>-Px&2.hrY4*v!D{O|h={p$zj|NQ;{1or#^1^xd30tEi@4FCrC{PNQY0QUg;0rdp=*7OJH5dZZE^92L==Lq`z1o`>_0`mL@1oHs+{s0d0>mTwK2nhT3`~ms.`Tzn5`wj^D1O.^v{R{j2{S5%||M~s_^Z5h#0Qd_9{rCF+6!`-O`uO_t`2PV31_T2C;{y!!4+sGg1_J;J`1tno{QdL{{sjjL1O52=_5=g^2MPM|5DfnG`u_y~1O^KF{s#;L|Niy;0}B8D`wI2-`SSq;_4^A4{{jXH^7{i93jPxg`0(%b`33$C`~m$3.gRw*5Cjnt{R;^K`1Sc41^f8;{ru+${0#^B{s08{{R#Q#B.buu{Q>#)1PK8L0r~^={`v3-`vL{@0}%fB^z!=s^#cO|2LT5C_y7n0`Un&c{qzI!{r><3_5c9~@e~dO0s|8C_x}L`1N`s^_5cmq0txp42nhQD{rmj|
@CyOq4GIMS`27j.1OxyK1^od9`}hqE0}K81|NZ_1{{8>`1p5LC{{0OB`tc3_0saUD3;P56_Ur%z{r~y*.FJ120samB2.+-R{R8+1`uO_-0RavN2n_%S`~L.0_W}gu7YPdZ1osF52nGfT3<CoP{s9mM2nYuK`vw2|1^odA3j_rN000jH0s;#K1OE~L5cd4=`1S.-`3C&{2Lk^G^!oq;1NsF12m$!_.*s(!0R;R601*KN{r.361_uN73jzfF_y7<8`~M3L3IhcO`St}A{tEU6{PqR@_yhh13i|~3`v(5~0RRIC01O8C0{sU62I>6%{`>g({P^(*`~.6B00Rg91qlcX_5lb50}J>201N~J0RjO15&if03Hky0{s#sE1qK8L00aIE3H=KF0}T2A{q+V20s{U23i%2A0R{K_`U3U}{`>p`00;{Z0Ra90=k5Lo2>1f{`|$1n3<3fJ6A0-D0R8X+0{#XK0tD>-{{H*}3HkyE==u2i`t<|<{r.0B2MP)W0Ri;;`}_<G1qK5D`Um<34EzWJ@%aP#`S}d|@b~5I{{#L21OE*J.FIk(2>bH}_WSMk5&;MS2K)v41po#91o{mJ{r2Jp0s#X7=lt{;{r>y_2mJi}2>|{A`3e9A_yYa.{{;gA2mS>E2mb{F`~3*{1poL21O@y7`26|&{0Ig2{|E^L{|x~61^)R9^Z^9_3jYKE{sRsD1_1a63;yW@1o{R1|NZ_5_w@S%_yqb42K)j61qt>5{rma.2>=uF1Ni>`1^WQ{_yPv~1_1Z-2n7ED|NQ&%{}S~8`3.sM`3npK4FmoG6Z!o7{|x{J2LS#0_X8FN1_AN>0{Qs~1ON*J{Qw68{0IX7@%#e^3k3HC1OEj50{!~_0|@u}`S<_<2mlTY0s;T>2m|>0`~d.80s;pd4FLTH{S5pU{R#vG2KE8@{O|+>`~><13jzfJ{{<2O3I_uE1NG$u5d#hZ008<6`26t^0R#jH3kUuK3jYEB|Ni^|0|^5A4f_E91OEd2
{q_p@_Wu3z3;zE90s8{|{tNyG{|5N|`UC+60Q~&@-S`9n0tpKH{`>{{{RRUN0R9OL{RRF3{t5T_|M&s^2Lb#5{rv<20{;O6{__0<0|W*92nhfC3;PNL1N{mI2>$*0{|WmA{{901|Mmd~0{;62`~d{_{|f&D0{aL400#jB0tp8A0SN;H`uYL_{R9vL{r(UB2L1gD{RaX5.*jY;1^WsF{s#X42L=NK0R8;^2m%2B4haVN00aXD`~d&|1_cBI00#g4{s00A{OkY+2>=H81P%lI1qBBO2o3@X{Qe8+{R#j400aB^00a2`0tO8F1OoR1{{sdH0`>#~4E_fG{0sa5`~v+01P2HG0|N&J0s;R70{9F1|Mmj`2mk;8{RIL3`~wB|2LA#B|NjZ|{R9000s{g9-2.#w2K@#F015&9`2qj)1PAp90ssK{1Nrp@2nPTK.)wGr3jYQC`vU*}_y7n1`UU*{0SW&J1o;B}0{8^!_xcS21^fd9{{004{RIR42M78D0sQX)1ON&9_5uI>^92U}2.h!O0s#E_`vLj}1O5;P0Som31OxN}{sj8}_Xr5+4*m!I^#=d={0061{R#v9`UndE0sjID00sZ.`T+U-1p^2N0R0O9{{;i=00a8{{rvX<0QUX._5}d@0Qmy}1N#9L01gHD1q1sB0R#mE1Pb^500jO3{RIU3_5cL+9s2|Q_yPg~{Qd>_`ws>C{sRdH`TGL}{QLy}{{a02{s9aI2mS{J{{{mB0Q>|20sQy`0{jC201N{F{{9F31O^QR0ty5A3IF;I0RaL31Pt^9{|N&C1^)&G1`G)S5CjGL`v3.30R{m3`2`38>;VJ={`Ue00Rap23IP87{{aIF0|5mH`vM2>`2h+50QL9(2n7HB{RR341^fN{`~nOS_6Y{~{{8d;2mj{n_yP|L{sI&I00R605Do(e`2zv~_51w)`vwa800smA^9=a.0sRIA{sI5{2L%NB1N;IB1pfU2_xB0.{|OEB0Qmv~{to~I0saUB
0s0C4_yG+C_5lm{0sr|11N-&u0toX8`UM&S3-t&80s;I0`VRj1`u6_;{{#O6_yGzA>iYB!{QUj~{`Lp>1^EO21NsID`u76.`TYSJ1NavM`u+P2`vLz01rF{28Uqgb0ssa1^8W.!{rL6q3Hkr!1_%EL1pylb1N;sE4F.4C`VR*G`Sl6<{Qma.1_liY^7Q=p00I8{{`d^~1q1>61N#I70Qv_90RICA{rwC2|M>6!1L6by_5|.+6A%ap`1u9!`34H~|Nij%0QTwx2@3Z71^fX12K5O34FLY`;`s^s1N;8+2nF&12L%cd^7ZTd{1F2K0R#6L`w9O61OyTa|Md<6{QU(J`Suw90rUm}0{RFG`}zd@1ql8H4+{SO2L1i{0sjaE1N!*(1p4|0{|oyF{R#d50Qn2<2Kfj7{r>~}_W}M100s#E_zVH@3IGZN00aB~`w#v50S5jB2>JR31p){k|Mmh0`ve6B0s;O5{r&(1_5lY50R#ou`T_j``~LX>0sH3h{{#I4{0RO9^#1_<1p)r`4G;eQ^Z@|+00#F300jvH0ssC24h9YQ{s#pG0R#a8|N8m.2LTHL`u_a>{R{yJ`T+p_{s9I52MPrO@&yF{1_J~O{`.051pfl_0{##Q{Qvz20Rjm7`T_k1_y_v|4gmuL{QLk14g~-L{s#gH_W=wE2m}ZG0S5#10Q~<0{rw060|EmG1o{2|0samI0sQy-`U3k1{{9R6^92F{2Kx{U|NHq00ss60`~~~{{{r>~{sRd6^a29_2mb^F4hISW{|WpB3jzNA3JL}T1^W>P{{92.{s{`^_xbw>|Nr{@0tpQJ{sI60`veIA|M~y.1_J#71O*8F^$Yt10RROI`~v.32LlBX{R8*^|Nk2T4E_ZI{ssI0@B{$>2>}2901N*F5(EDS{`~|02LK5M`vv{>0RaL7{QCg^`}Y9-{{jI40s;aC{Q3g_`Tzj*0r~j(0SNd42mt^B{{0B_3IhiN0{aC2|NROB0t5m35cvZG_zeCB
4*LKE@CE<<0ssO7{Qw691ONs81Ofg8{rdp``1<_|0sR002KfL20sIL4{{;s53I6f<3IF@_1p5K~2oCiG_Wk.`|Ni{|3J3)O`~(C61^NQ}3kC`M3iIy#1O@^F2lf91-TMgy1pfj70R9LI0SEZ{1p@~P0Qv<2`vmw0`TYR>3I7ED0Q.IC0RRjD4DJ2;1^oyI0QUa=2oL=N.fdlr{Qvk60tyHK0ssW{0R#dD0r~j$3-|i}3<ClJ.ePKw`vU_42m%5N2KoX9{sRIA0tf^J{rdF@{{8s|{`l|*1^)yD{`vO<3Hbs14F3cE_WcM72.hW71`!1P@cQ-w`2_q3`T_e11pN#30{HP50`~d)3ikd53J.JZ(ewuU4)Ov03IqoK1_l52{sR5`2Lj#%3I+83{r>&^{rUv|{`~y^1M>R_2K4~^1|tFg0{Qj{5B~@M2m|>31p)s8_yPX}1po#A1o#91{|ELT{{Z&@2ln;^1OEX9`T7G7>-7No{{aF4`TGO`^aTU`{s_|j1ql8Q0S5;N3<d%R1PcH90{;022nYlD1MUg~{|yE45)}pb1q1;D0`vI==KuuT1N#C71_J=@0tw;${r&#{_XX(v3IhiS.)Ul`@&xt(2.hoR3I72C`~(B}`3d^^0tWg6{SE>A.)v=(|NZ#&1_Sv73k3e|1_BEI`UUp}0uu@J`05S.E(H1i_Vo7q`u_X;{QCs`4+a7B`~~<00s0LG|NRaI2.qTY#s>QC0{R5<.fe1&{{0L22@DAF{r~R`1^fH.{{`;>0QLC+`vC3z1quN63i#a#{08.L{0<Q!)5Ie7_y7(N7Vqm4^4|aoECk>F1pyHi6Yco|=_dad%.s!H5C#1i5g7Oa<l`C9^ZD}.0`3tZ9`6Cx8y*!2_zM^4{QVv;9rxns1}5zI(gX+pmIC+j0t5Zq015p13.2*+$^G&U.*Q-s5ex<p`~dm*`4#l^{Q&~<4g&-G4Ga4V4&VU_5c&uW{|y8e`v.;b1qb8v_Y4XI|LzO}2=x6K
`uhR<1qBHL{P^(x8vX|C8ukP43jYuV2lx8_77q>u*81-m@B!x&5BvHR5(^CP01fH@`2z;+{Q&R${ss696yF304*L8C1r-AZ_yGt60rT$)`v&;.{P+C.1o-{_2MG8A0Q>#={sHj.83h38{r>jm3<vS%3HbX19Ss5l&hqmR_x<bn4fhHI1PcuT3J.DN0`>>|2>kQ=1Oxm50r3Y14E+BH4HEnr1p)m41OojG_6Ga.^78%z{rm*v0RR300sa2<0S5OB77GIR0QUU!{ssdL4hH@E6A1(K*Z}zi^aS|!1oQg_{Qn3b1Pl-k1pf;J{_+<4{sag8`}Y0>829}80SNH|0tNQ@{s#pA00RXH`~d#`0002<0uKiM@dWzw0saF97zF$3{r~+4`v.RB2owMQ2L|>8^!Nt(^alU-0sQ~^^$7.32Lclg2=(><1o0LE3I7HE1O@*E.EMV+`vUk12mlBE`w9mA2nGNM{{8+2{s#!@`v.d3`2hv@1p5L91_%i51Nr;|0|p1}1o#8;`3Lm^6ZQ!E_znO800jT>{sI5%4*cx.1p@;E2K@I11ONy7`w;vC@CXC|1Ns9A2>%BD0SW;8`3e311_J^J_yG6!{Q&^>1p@^E0{;F84h04a3IOu_{s98}1O58``S$n(6#NMN@(B.1`~L^=_z3_22>tBk0SW*C0|ER80sjR21Pc83_y`33{r&.01Oxp40|WvH0Q39!0|Ng7|NIE^`UL|10|5jJ0s#dE`~w6N0tWa40ssdA{`UF!`vw322>l590|X5R01X23{{j074g3ZB{|NmC0{ry.009sC@dx<+0sjO40QCd`1Oo#C2L=TG1pWs41qA^I00jL0|Mvj^{RRIF{rw0C`u+nA1PS~C1N#67{`2|!_xk|<7W@YQ0|Wc_0|o;8`~v&{4geSf`U3q02Lkg5`3MO6_yYM01pos60RR8^1qS#72>=8K1NH_D1_=BA{|o#L`~Cm.{{H.B{`.3A{saU9{tg8N1NQn2{`&I;.fCx$
0Qe6C1`Yl9{0961^#=U|0RjK}0|)#80to&H{R9H}2Lb^K{00XG`u_g*0R#X6{QLv{1Nr(51PBBD{|f*L0|Wj51N!.2{{IXG00jUN1OWvH{{Qv``vLX{`vU+30ucoR2nr1Z{s{m3{R08|00aI2{|5jG1qulS{RRa3`~3p){{sO1{`~#<00smI|NQ^}3;qNI0tE;D2nqxH0{a900si|40RaX70RRN^0r.LF0sH&<{s{a7{{H|34GsST0R#l<3;h830RIdC0Rs>M|NHz4`Tp<(0uTiL0|o^K_5A_<`27X}0R;g4{Qw322mbQ=1_1{I0RaR60S68L2n7WG3<vuC2LS@&{{RF91OfyE0|El~0|o>P@BRV)0QL3x{Q3p|000UC1OE8_1O*28{{i^*_Wk.*`}O+v{tx{G3;X#3_yhm}0Q~w31^N*e{r&m`0sjI8|Na8~{{I31`1}9~`~&t501N~P1qTZD3=sha6$uXf@cIb@1q}`Z1oQ>.`vfHU{s;#71Nr&>2lWpE5B>ED1qt^9`u+U.5eD=U1o;K~_WSnn{Sf^B3h(><|NjF31pov4^#=U(2m|#B3J&l64h{tp{u2cI`2hU>{rdR&@dyL.4HEq${PzU<_WK9;0{-Xz{08C%1pE*G{0IB~2nz}E@c;M-1N!v>1P25A{`LCx0tEvK`~&y)0ssX50t5O50RII3{R#g80tEd04kHc__5Sb!1N;L1{QUm^`vML81pfm4{{jO4_x}C*0RadF0|fpD1^)&K`vCp.3jYHF1pfl}`~mv~1qS*6{R0OC1_tr|1q%TH{s;pI`3D38`~L+42L1&H00sdI0ssID0|Eg11@`^{_Wbt$5cUK3|NQv%{09X6`u^$)3H>Jj2>1K.2lem#0|N!}@$C8h.Fs|~.(zKk1_%WD`34020R9B>`TYa^0Qmgp`~wjK`TGX{4E_fG>;D1}_67A1{`K|}`~U+00|x^H1p@f~0saU23I+fK1_A;L{0s^R01W>A1pxa12n7rW
3<CZC3jzcI{RIa01Oy562MPKI`vm~^{r>.62.P@Z`}zX@{rdj>1Mmm<0RH~@5B~c02Ll282Lb^9{{8w0|M~(10Q.0J`v3j-|NH&<{{9XA0{a61`2hL__x}q7`~.mD{Q.I50s#O4`26q&0Rj;H0R9L6`T_U^`~w6B{s;X0{RH*`0s{j72mAyH0s{U0`~v<0`11e=^8^9~2>Sp32LAsB{{aL801N>2{Rjd6{0;g41Oxs3|N8v`{{0C7`~Ut200jW~2LAs60|NyE^a1k&`~(68{QLp-`~mq03i<*9`S}9-0QvwB1qJf^0RZ&~0{H*;1OojA2KfU31Of;A0RZ*`1o!{^1OE>R`StP$_5=0;{R0aK|NIF93j_lF2MY)a^alzB`2qL+|L+I({`~*|2mk{H{saK`{|N>O{RIRA4*(1L3<vxE0`dXw0tNg40|EX12Lk;7|Mdm}009E`{{#K}1^ogD1O@g00s;L40sRL62mSx~0tW&6{sRF70Q&X.1_A^G{r3O=`vd$00|5#F_X_y}0r~#_{{#d5_xk+=`~Cp_2nPBL@azKr_5cC^1^5F52.YQ10sH#@0t@{91OEW>`~da>{Qmy>{sR66`T_|9`~v#_1PA~C|NR3E{Q&|4`}ytw0R92|_yzg>2L$>82n7WS_y7O@2KNCB{qy(x{`LC`|Na662Kod3`u_g}1O4_91pfs21Ofg9{sH#x00H#`1N{O2{sjO8`uza{{Qm*_{{aC40s#L20|xs70{;mA`}qF;0sR672KfU400I320ssO3{sja60RRI21^@^i0{;H}|NjB|3i<;B{s9920sHy_2mSs6{QdX`1^@N{0r>(0{{jO52L1v9{rv&`0s#L50sQ~}{{jF22>u55`~Us{0S5XE0RH~~{saL30RI010|@*9{t5gB00sR51M~v`1Ofd64)^^2_WKX{{rUL(0s{vD1Oy8J_6QOJ{Qn3F3H<>80r>Xy`TzU^1pp2J{{;2<0sjI900R;J`vdm@{QLU=
{`CU.2K)f}`t|_#`3L_50`L6@0{s8(0{8y^0sQ>=`33$100{yD`Sb$(@A.k;|Mmdz_zm^{`vC<20s9011pxvE{`mX=0R9I40R#Q{{RR31_X+;)`u+C>1pEOB_x$(t0{{s90Q~>@1ONm6`SSP&0Q&*<0sjXA{s0C2{rdv~{{sXL0RsF21_c59`}_<91qS^C1pNvH0{;X9_W%M2`uP0;0RaL31OEa7{{8~`0|EL0{QwC9|Nj61`vm_4`~(2}{{a000R#g3{P*|(`~m.10Qdw00s;B|1@{920R;O3{{Q_20|NdL1O5vE{Q&m{0Q>j>0sH;_2>t;8{Qvv@0Ra31`TG6+0092~1O5I3000L300Z{{0R;a20R#d9`Tzq10R967`SJk)00IL0_yGzB`v3+4>k9q(`TYj}2Ko#C1_TlJ`~.FE_YVIC{0#{V{sIC7`uhh7`vUj=0R#a50s8&$2nGfI{tg5U{`~^``1l0p`1b)0`}PI(`~v>~`SJY>1PAl^0si*`6bSYJ1^fa5=mY`<2>S!{`vm*;`u_<61^*591N{C0`uzkA1OWs8>h=2d.FIMq1qu8J2mSH@`uP0${`39_`uzI@0RsU2|NRL4_X7O=3<w1X_X-CC`3e371qKim`TGL}`}6<#2=M*<1O5jD1qJ;A3itZw{PY6.2mkQ{1N;38_5KF{3;PWH_X+.41^)p21pNF169x$f2loy8_x%0>{RsK;2nX~C0{Qp``T+p_^#lqB0sHUt`Tg|j0rCX_@(Jkv59|j3`~UX&0|^5D2m<o`|NrLh{tEl}`w9g9_4^9}0{Z{~{|f>A`2+{@`uz$61PuKC_4fD<1_=WK000FA`U3e02>=HQ{`.01{`Lg}{Qdm!{q_6-`2Gv`0RjmI>h1Ob0}KoR4fzZP{|XcP`}yAO|M(XT6$1JL2KWI15#tL52@CxH4f^^80{R0C5%&l22oeke.eqlh0rvV5{{R3D3;qlH@&W}B{sIOE2KoN>{t5^O`VIX60RIO9
1Ni>_0S5LB0RR2{2mTM^0s9UQ4FnGZ|NZm&{{;a73jhQE0saF81pEOI0s9E|`Um;%_zCg>{rm<10PXk>2LSu_{rC3#|M>y|1_bv85&Q!a0|EsD0sjF3|NQ~^{{Q|40|ovN00jm71OWpU`T-3I{{;a61OE#J009C5^8W$.`TqL^2LAj20{jCA0|Eg12LAZ}{s0320sa5~0R9950RQ{{00902`~U&_|M>a=00IB~`}+R_0ss5^0Q&&`1p)c@2LJ>33jzcA{Q~~+{s!^_0r>m.1ONa1|Ns2}`TP3;{QUy{1pNW|`vn63_yqz5`~Uz2|Na2~{Qm<20{;L1`}+U^`2+w1{|EsA1O)x|`2z$10RaUD<qie^^8pJ7{{8;_4f^>4{{#;H_WuP7.gI-3`U3j@^Y9G|{s8#-2.PEO{`Uz30t5p7`uqw80{aH={rC9q^8@_}`v(I8^$i0K0|Nj11N!#*2l.><3=aJH0tEo->;(V<0{;H`{tN{B`}qa.`UeRJ1O)E<`~D0N2mk{0>-PBX=mr4#00R921Nip${|Em9`~vv{{sj62{{Ra8`uPh3_5%Ou2L%EG@&^9)`}_I^1`Y!a0009A1pWj2{r(040{j0B0Q&;`{sIFF{sH;=0R8I*{sjC3{RIC0_WA_>_5=j}0tW&A0{{W^1OWN_0r~{|`}zU>1NZ>~_4)z-1pfj10}1{40Rsp61NZ^|1pfmS1Ofp9|NH*_0R8&`0sjN~1^og90s#U6{sIH.2mSH<0{{R50tNp36$1YQ{r&y{0|o*81p4{<2L1*B|Naj6{Q>^~0sQ_36951I0sjE~0s;g400RFB0}uWO{R9F3{P+a_2L%2G4)p^L0t5;G1pNE={Q&m~0R930`2Ps^`}zd)1povC4*LN0{Q>^|2Lk;C0Q>_52K)j40{a#L{Qd#|0Q~p+{{8y`2KxQ~`Ud&_`uz3V@%{q``~&;=2mAu}{sZ>.00Q~{1q%lG2LJy3`Uw5&2m}TF0s-~;{RRd83<386
{Sx{F{sjUC0SEm73j75C2mbs10Pq9*1OER8|MU$0{|Nm41ONd21^fUA0t592`1b+.1_k~81Ox>F0|5a4^#KF`0s#LI`T+g=`~v.D1pWp30sHy_1_cQD1^fQ}`2qd~{`dg_0|E#C1^os20Q>_3`~Cv>{r&+0|MvX-`2GR@0{sH|{{aUA{{jL5{}uuL1OEf^0|5j70r>&{{s037`~d+0`vCj|00IK;1p4>-1_Ap4{Q.aE0|5R40R#8~1OER52.7BJ00062`~3U_`uGL>00a5|{{jC1`~v;{{{IL50{{O6{{H+5{1g2J{RRF02JZp`_y_^-2K)2@{r.K|{q_h8`~3zA_xkw)0u226{{!{;`uq0v`uYF<1_J#T2K*8F`Udp(_WS|{1r7@a_z(XH1O5Q~1o#320|N*C0`>Un`vUp=^7;h){Q3#|`ThR}>jDJ=_!0L32LA`|`T_d-{Q>v{_5k.@1PToD`v(6B_yh*^75fPb^$7$7`~3p.`v&<12nhZL`UCa-{P+g``TGO@1pf*C1OEL20r>*{`sx4n{Q~y*0{{Ey3I_rG0rv#-1OWZ~0s#aD0Q&{{1OEW~`}h6!1^fK^2Lc8M`T+m>^Zfh&_W=JB0{;dC{RH>|0{#sG0tfW<`2zw500IOB^a%U@0|o^80{sN~{Rsd6`wRjG`uYh00sjL23Hkv5{P_d{0tE;G|M~>@|Nj9B3-tL80QC9*1NsdB_y7R_1Oxo~.gan<2K)jF`~dv`{`dm`0rmaz0Qdp>{{Q*~{|Ns40t5g6|NjC70|@*H{QLq3{{Q&{`1TDC5c~_.;RNmc_x23`3hfLJ3lJd+<nRmv1`G)p`w09J>ig{F1@im`^8*ST5%x6q_xJ1P`uz_L03Hnn01*8M|M3C=2K4s-9|jEo0POqV0uc-B_44@h^6~-l{O$q@{qYL!@C5<{4gU!J`1<|>{{IHy5A*%}`}+.5^8*P8`}*zv4)y`|`3&|B3-}oP^Y-ub>Gc8t4*L`d1^n*{0sQw3
|M>m<5eWnc1O@{0^$i5.=nMA=^!57z`2zF=2Jj32`~3L^1ONC4{rvX!1OX2R0`=_)2mk#54gUQD{Q>g&1^os2`Sk_}3h.^{1_t^72mJv9`~e92_w)(_2>Sr}00RL12mAv5`33g_{Qv*^2mtx~2M7BB5cw7B2M6>H4*B^8^aBC)0|o!~00Ro|1N!Oq`W5gA{SFHK_XiUX0sr{{0S*BC`3ej5^8*h3_5$$.`1%C{0Ri*<`S=M5`1|_${Q~.6{R;d13JCoX4EFu;_xSeu;PVCq@BRk^_X+pz2mJj1`R.)mBL(6S1Mck-0~-h>02=-X=.3-m2Jj^M4GRJO0PzF-0rmC<9|j-;0Qw94{09*Z_5J+>{Q&3>9smOk=L-7{==BQr;P3&__U-TX`SuO=4+jDV0`KVt3IhK97y14K0tf#I{09CE`UwZ_3+o8|5C8KA4(t>I4*3iW3Kj(o5eNSS2mS*6{{a65^7{e{{qgny`Va8=3j_`a@%Q-#67&Z80}J!v@B{$-{RRm91@i+42.7BD1pfpL2>AW^0R{aD1o{603HtH>4EzcF00sa8`27I^_y7a|{rUC){|Nd52m=8L1pM>#00jgA1p@s9^#=a~{|Es92Koa3{sa2{`1S<-{R#{I`2Y$60{;g80ssR400RW~1p5U1{{jsJ0saXB3j*~33jGNM0{sX42.GK8`~3k0{QUm+{{Q*(|Nj01{R{c.{R9930sR310|5N~{rdO!0rUX=`T+a<0S5pF{S5vI0QLd~2<s02=>zl)`V9dF75U@!1OoOK0O|+~3i12{1tS3B_!IQ`74`%Q@(TL;{P^q=_3;i83i<5*1lkV;_XrRO3GDI)01Va^5D4)W`}6l30{Qjz&jI`E2^aVB_WTA0`Th*{@Co_.2m%E8{sjZ}1pWB_2>S&30R#N~{tE~12MhTB00;s10|@#2^YicI_xb.%2Kw~-7Wx.r0SW^Q{O|z#4Ep;G5&-T42Lb#B>HXvG<M#9a0UY}N2LS~G{0IX4
.*#w^0t5XE0R8~{|NRF00|EK>0s8&{1qBHI0{sE{{rLk20RRF51p@*71^@;A2LAv71O5c~{R969{Q3d=3;P891N!>`1pomA{{jX70t5d70Q~^;1p)#51qT5A0s#XA{{sQ`{`>&}|NjC2`~UOy0|WE{1o#dD0R9322LJ#4`2+m~{r>.1`2zp.0t5d6{s0C40RjUD009621pos6|Ni>^1NsL2{r&&|`~&|1{RsU14)Xp51PlTK3j6Z@{sIO4|N8a&@A~is{`vp`0`mF&1rhe<0S^84{O<ty1pEE}`Tg(y{rvt03Ih250r3z6_zejK1@`^=1OoL70T1j50{#01_W%9!>HYxp2Ll4`{PqL;^8W$=_Xz#~4E_x9`2qR.0|Nf~2K(~-2mA{C`UnRD_x%U_5cUNJ0t^NN{{RI8@dEt>0Q>|31M&R*{r&^~0P+R;{{9ID{{H;^`2+(01@!{)0sr*-1orXo4g.AS3I7B9_x=J00|W*M`~d#|{sR8|^Y;A!0|5>F{0R*N{`~y`0RR03`v3e30tXBK0Q~s={RRX8{R032`vn00{{aB>0s{K{2mb*72ml592L=T9`U(37{r&.11p)y9`TGF&`3n05{{i;&0RsX5`2Yg_0s8s<{sQm;{R0aI`w9R63H<>F`1|_&0RRE~`ThR|{sjU3{ss940Qmj@00I610to*80R;sD1_J#40t5yE{|W;E2K)i^0t*fD6A%dY0`mL)0t^8G4E-1d`t=9(`THCH`vMOD1PlBA`1An+1@rv>90C6l1@a94{r3X..FaV!@fiIE`T_t40sHa_{`&m$2KW*e0rC0h4h9DQ3j_TN{^$z+`UU|1{{sXG_Wbz(1pou_1p@~E_XY*``~(UP`2qF)1^oc~`T7I`{{;RB`U3&}`vwF41_%BG4gCfG_yYO{|Nj2~_yq<74E+QB1pE5{^8@<*1pEUQ4*>@M`~Uj^_Xq<61p)s4_5B3|4f*&C69WMG2MGZ01N;X11pW~G`3C+101N>G
`2qk02J{aD1_==V_yzp~0RjF70R!{)`u+e0|Ni~{1pEU33HS&3`TPF#0{{RA{sjLD`uzC|`vD09{Sp2P{sH;|_Wtz`0t5pG{{RI0{R;#K`}_|71O)o{3J3uM{tx~M0s0K>0tWp900RC16$u3d`UC(8{`mt4{{IOB{_h3|^#J+*_W<|^1^4|23KaYN0SEE`7XknB5dsVI5(x<l1_BBD^9B.A{PF<^5b_W8>+|~#.*b3^1_=A|1o86){r3G46Z8%P@&pF>-U9*r{}u!S2>l2A01of_1ppHC3I_KK6$uUR2@3)S0{aUr^ydWr{QwH~_yz$3{|Ws00rLR.1p@~N^!)Vy^92t8_zejE1^e;@0|Ej9|NQ{({{#jH_67&@`3V5<0to#6^acSD0{{i{0`&j~0{{mA1^)pC0_+R#_W1zu5Ag%`1OEE`2LK2M0ssa9`27Y81o8F^1MT|&00;Q}|NaH.^8Nk%1_uEH_x$|>3HbpD00;j5`w9dI3<CoG0too|0ssd10R{C11PlTB`2z#{009I0{r~&;{s;#5`}qg+{s9964Fd%7{`~|C{Py(v`~Ca|_4NP.0{jL51PK8K`uqO<1N;U900Ra800R2~|NH*~{PFqz{`mR}0rmy^0r~|3`u+V31qc5C_W}I~3ikl|{r.2;`UV36{`vd_{r~~~_5b<}_xl3+{0#X6_znF1`2qI`3IYE60t5yI0|fpI|LXz$0{R033-|a20Q>|2`T6<-{sIH~^!)$#2LJf@`~Ls``2PJ3@dN+<`276*^#%w14GIPX^$G|63H}260|WR90|@>91_1{31oZv~{0#j70tNd61qA~40|@~B5BUKK2Lk>H`uzd-{Q&&{1@ia(0sjQ`_y+*||Ni{_3J.eb0r>(6`~Cm|1ONj4{sRO8{0;mD{sZ>~`3D912L1m001f^8_x=M41OWjE2n7E9{RH&v`S$_)1^WW}`w9T`00#pF{QC(0^Zx+&0|WvB`v3+40R93G0{Z+0`U3n20sI03
2mb!|2>AU61NQ*}2Ltx^`1Jt$`UwB`1@->-1P1&C_XPU__5$(%`TG0.0RH|11^fdG_z3|B`2YR.`T_m{3iu260{8j$1_lQN_5}wC{rw04{|EaA{QB_#2LcHM_WlX@`}_t2`vd.62>}fN{tov0`}q0y90CIV{rdwE0~7iG{Q.3H5)SqM@CN-14gDVm^Y{7@5flsQ85IBa3<>T6`t|__>gnn12@..G^Zobs|Mv$43K#qI1q}fG1OW>N{R8>+8vy|r^$YU${q+VJ{v7`O2mc1~_yzy}3IzlE0s#I52MzlA`Saug{`.I8_W=a|`33j`1OWyA@$&@q2LJs7_6_|H0sImO^#$_r1n~n7`vm&>`1|+&0R#R41p)sH`uhL|1O5&B{P_a<2=)351ONm72mJ#5_5%Y10|o#A0{!~_`vv&{{Q3p~2LTTH1Op2C0|Na41p@m7`~v;~_yYj>0sH^_1q1yF`S}6>00aX7000B`0tNX40sQ.12KoU40s{B{`u_g`{tN#C0{#91{Qm#__X+.2{r~v#0s#F0`Tz#|0s#F60}J^A0|5dC{r~~{{ssO7^Zx$%000C3|NaB`0RjC0_yhg{0ssI8|NQ*}`TGC^`T+#|0{{O2{00C2{|Nv5{{;f}1`HAN0t5;O2>|*62n_TZ918vY>iqTg1ojB^|Mv;~8x8yF5)BFk`Uw645d{JU^ZD`s0|5v02m$H(@%Q}>`2hv~3-<a8{S52}00R090rUV11poN}{|5H}2@L=C0R{W|1pfgG{Qds_0s#a7`U3m``v3U+00jpD{r>v=0`~v*`T+g_2Kxs8_5k|-{{{dH1p@pC0}1{80{Hm.1pWX6{rd&``33|11ONXD_x<.=3I7NF2m=HE{`>j*1pxa50s;d63;_fG0R#H(0sa020{jE|0sZm^0|E&E`vmy_{rv#{@dEz@`vCz0{s95~{r&.30Q>+20tERE3j_Q9{s037_yqw00RsR2{R8{{0{{f=0t)~E{sR050sjID{sjm5
`vC>}`~wB^0R003`vL&={{a9100jO300jE.|Na2{1pfX1`1%0@00aa43jGH91OEX5{RjL3{Qdv}2K)o~{`mv}0sjO2{Q&v{`vU$30uB5I0{;5}{qz6^.+^j.`1%X@{r&|L{R#sH{Q>y^{rm.C@(23>2MP=G1_J;02NL)9{sjCC{{9T>0ssW@00R5_`5OiR4+RPa{|WXB0PG0@`}z.C|MdUy^ZfS$4E+88{O14%_yh_E1_}NE{ssX61^@#S2.756{sIf@`uhk5{s900`u+U!^#1_|`Ud^~6$k$R3j+lE{`Lgx2.PN5_y!RK1_KEL{r>p=3j6s02.hxO{r&v.1or#r0R#5-{`~n00{;aB|MUI>`3VI9`u+L+{`>*{00jc+|N93G1pWj7_zeFB0R033=K%iw`vd>{{s9O7`~v*}_yGX{_5b|{{Qvp^0|W#C`ve050RRXA0tW>81pfo>1_A*K1OWg82mJj9`uqC*@(BeA`}F<*`~Lm^{{#j000aXD{|OTN`uYM2_xJz-|M~*=4+;YS00j#C`~vs``veIE1N#U60s;B~{{0U3{0ajE1p@s61O)>5{{jc.`v3a.1^){A{r>j<*8unZ`3(*I1Lpqt_y`9H0Qu.$`XTrO_YwgK1o#mY{q+I^2N3@I00j#5@BIVF5D.|=0R$5d`ws~N5D)wG{|G1X`|uP7`tSYe1^o%w^7RJ=3<m@V2=5RL5dHuI1qJ^N1PBrN|Lg-02L=BO`~d$C`wJEL`~.E_^!D!w{PFt%1^@r.0{{aC`~~^q1Pt;200ssN5cvQ63<K=;_xlw3{0;;30t5Q}3<ekc;}Zq}2o3@I_WcF_2n+iL`}qO~`uzh24FCEF0SEg71_1j6_yr0E`vM9A`2q<40Q&s<69xbb`TPU`1_A~2{`.07{00aB`2Y<H2>b*B{{H|5|MdF-`|||_{{{*B{s9B}2mSsH0{aFA`3naL{PzI@`27I^`2-3G0tEvB5C#JQ3j+NG1`7WF2n6)|1PS`}
0tfp72nPNR4*UrK1^*2P2K)l_0t)&8{09aR1OW8.2JZO^3JDJl0|x*G1N8>){`vd>1^D^z0r33+6$kkW0SE2__Tvit<_r7*4D|;K`V{sV1qJZx@9hg3>-YZ`00#^O_V)<!1{L`M_4VKg4FdZV2;~m}0PFDu0P7nS`V;^7>-qcW{Rrsy0PF_-=kEjG2J!|3^aB6<.f.D=>-h!p^AQ3E0u~Mn`SR-l0{j2@@dWb;2Lt#31_K4}`Udp-`}zA2^ZfVx3ltOj`~>*&`UnvC1_%cH2mJZ`0Q>#}00a#Z{rL<B>H7r~0tNsE0pI!l0RaF1{Q3g^00#&G`vdp^`}zI+00IH#0RIIB1pfp9`v.F61N;U5=m!A*`vnB}_x%9%`~d.30sjL9_5%V1{{;L0{saB{`T+p|00aF20s{mB0|Wr=3i1F0015{Q2>tc`0`~k2^#TS2{PqF_`26_+1ONH^{saE~2K)^B{sRX3`~Cw2_5%m`2.+!E{09X7|Ns5~1qKBM2=N95{ssK}{Q(j9{s#yJ0Rs2^{{;X81pxl.^Y;M$2MGoB4guu+=JfRx016)t0RQ>`>;d5e`uNNI1rhxR{_ztF=MoJG.(-1_`Sc0<_67*;_V.xf{R9Xf_yYq31=b4$5d;J42.h@H_YMmM@B$7D1s@0p2l^HJ.)(H573Kp91p)f;2lek2^%NEa`}76*3k3ZH1NHIw0}2uM1O)u~{sZm%{`~<1^#lX+`v>&|^c400_yYP10R-*~7U%&10RIB+_zWNa{15;8`Tp_&0|^!d`V|5J>jVb@0Qvs.0{{X30|x&90s{U5008^&0{{C52LS;6{Q~#%1^xsA_XPX^0s;a8@d*C^`~Cv.{sIE|0{#L40s8>|0|WC72L%260Qv(4{Q.F70s;X300#L0{Qv{y{`CO_{s#aF1N{L6{`~y^@&Ez<{Qw5`0R;a81^@*6{Q>;){sj92`wa#B2L}EC3jF{9_xkz&2L$~92muEL{RR8>`TzU.^aA_=0Qv*^
`27Y01pE950RjF5{Qd_2{|WvH69N4K1N-*^.*9P>^7#}80uTNi00!&@^8Vcd2Lb={.D_@;`Vk810|o>93<CoB{{j00{P^.$0{;&P{`vOw{qh6<2LS^A2m<X30s;H`{00jX_yqwF3IquN0u28F3GxC5`U3<02mt&42LcQK1PTHL{{H>@|NQ&(1N;I6{{Hp*0s{B<`u+I-1OEX82.hKC2nGZQ`RoMq0R;5``~VF81^fj8{`>d_^!NAy{{;sU_WJ$.3;O>2_yhR%0Q>(10Ra621_b*73;zfE00sU4{{sF2`v3w10saf^{{avL1O@a00sQ^}_XYg}{rUw1{Q&>`0s;a5`T_p>|NjLB0tNm7{{a2}0t5m9`~(LA0tNg70R#i_0|W;L{sImD0R#XD1PK28{Qv(10R;sB2L}5600RE=0tWc}`vda-00I962Lt{84gLcE`vn3500smA2mt^22L=HE0s#a41qJ~D{Qm_31posC2mAc~0005|`~d;;{`~~~`~wFJ`VRv9`3nCB{`ms|0QUX*0|^5Q3H}WK`VRaG01EE.1^EmO1_%QE=L!Ax{{ad3_Xrd30|5T*4FCuK`VasF3<CTD{QnXI2kij@_V@+!`uP3y1n~po5%LKG{r&v&`UL<A1NQ.1_XF.%00I3H{QdX{0|x^A{tW^G@&oz<5d{7C`S$q*`2GX+3i$s8`}qX-{s9C1`1AS#0{R08`S<.;1o-{+0sQ>=`~vg<0R8p`0P6q%3h)K_`u_$G1^)pA|NaF43IhoR0tNgI`2Yd>`Tzd){{rp%0Qw5~`2-6C{sRL31ql232mJ#6`~v&{1N;04{rv>~1OWmE1N{E}|M&|A^#%k0{r>s)0|);D0tN;52nGKA2>=BI0R8.31OEa4_x=R}00sZ~00sm80RH&<1poN.1p@~B0|fd00|Nv91Ofg13jhfM{rmt00|EpD`uYU|_xuI|2.GEC0sII1{Qv<6`~e08`~v_40s{W_2=@gA0RsmD.EeP^-V*=>
@dEz.2Jrs+2@MYk00Q{}@e%X<@dyL{3<D4b5CsbR_7VR2{{ajD@(23U5)JI}3JwSb0vZMd5DxwK{RtQ1`rR4~`04=b`1%g*=kfIU7XSbO1o;pE0QCn4`Umy{0{;g7_wxbw`~m>}.EV500RIjI00;&3`1Ak.{PF$!2m<;C1q%rK`vUCm3<2^02>t~E2lfgF1PA*0^!^7B`Tqg=`~Ly&0R{m3`1}h91pWy50|*%g0RjO71^om1<p=rr0s#OL1_Jm10|E#H{{jj8{R9F2{QnXI|Mvp{4haPJ{Q>*=2n72B0Q&s_4GI1L0tO2H0r&g}0Qmh0@(T6)2>}8E0|V{=0t5y92_y^w00si`2Lc8D1^Na5^92L`_6Q3D{`vm`{re5|`~Ly)`3Cv_0{;I6_x$_-|NQ#@0R8>^1N;C9`~Lj~2K)pG0RsX11_S;B0Qd<D2nG881qJ^9`U&&|0SW*6{{aE|1qc8D1{e7A{r&qF{sjvA0`~ms^9ue2{0j8-{SE;F2L=l0_4fl2_4F7h{0<KV`}Gj*{UP@H2lD6%2o44S{Pz0z3GoE;{1XuD3I`4Y;`aaD{tf=}1Mdg-@)H6D3Fre80r~O#^Z*4F`3waD{qPI_`3V64_44}i00a640Rjg6`1<z+_wEe*`}YO=0t6NV^9K0-1`YZC{|f{G2kQX#0{{#9{00K_2m%TB@C5h-009B^.DqT#`1<||`ScPI0sj05`}+O-0{#I900H|A{rvp_`27L<{Q~>.0|E&8{`(IG00IO01PTE40|5g300931{Q~{}0s#a6{{R36{{8;|0RjsL{{jX6`v3X&{{a910tf;G1_Av81ONmH0sH+42KNF0.*IG!0R9I0`2_.3{sQ;}{{;r~1_S*70{;d71^fj60sI8|1qA^C0Q&*}00adC{0095`vd#@0s{m5{{R02{{;d7{{jU80s;m2{{RH@2k{6A1Ox>A3;y!~>i+i-{Q(yZ4-NqX>jCcu_VUU73;qxm^zaY.=>-Y.@B9Y{
`1J$#^#Ka}1P12`0s9v#@dW|w|Lq6>2lw~x1_1Nt1PBEF_6`Xe`Wg@v0R|8A{RjgL5a<X50qy+u{s8a{`1cC}_Wuy}_5lO_0`B(&4E+}Q{{#X0_x}F|^!5J$0sZ~{@C*L=0|xmC0`&C={Q3X|3-$v6{s8~{`vnXN2>}5B^8o+={RRN|1qciZ`Tz^}1NRX5{{j5|{R0O6{Q.5}0RaO1{sROB`uqd|{{H~)1^*EL00s2@0R998{sR04{{jF40s#B{{{;dC{{aI5{R9RH0t5g5008{}^#uI<{RIL72m${F{09Z>3Ht;H1Oo^B00sU70s8<00{;aI0R#c{`33v}{{s95{`~>%`T+R>|M~_1{RRU93;qED0r~&}0s;d80{`~~0RRC71^x>K1_b>4`~d*{1Ood10tWU60s#O7{{92}0t*2F2Lc8J4FdT72mJ*Z|L_R~2nY5F{sZ;{1oh_#1P1&P|Mms<^!*6_`v(FB@$mlh{r>{={|EaN0s9XV1Oo*A`1kk!3;6l^2lM|33jh27^a~3R`V#*G3j+}D4E6^A2lf5=`Uw920ssU1=lu2w0tEyM{`>s<0|Ey3{`v_8`}qL@1_bs4^#cL|^zj7z2@w7R2.hcR{Qv<1`}zC>1^E^Q2K)Z|00RpI{r>|00Qmt200Hp-1oHp}2JHs;`0@G+1_<~F{R;yH00;;Q1qlcI2ownZ0tN*F00jT{{|WyV0Syla1q%NN{rd+A2.7TO{tg5K1`Goh`2_(62m}ub3JC@P{{Z~.0`vL@0So*L_YDaE2.q590tEsM1r7QC2l4g<1qAT^%>@Gf^!fz`0|5#G1^W2)`T6Dt1O@m3|Na92{Q&&|_U;S->jwh)`~v~|3i<E}3jqWJ2l@&O3<v=Q2J-*g{qz9`2LtyC009L5{sR2<>j.q{0RR5~01E*D00jg4<_8G*`2_z8{{RC0{Q3v{3jh=80sr#=00jd8`33$73I+c6{0Q^)`~L|A0sH>`1O5K~009042l)R8{p<Ss
0Q&*~`~CO_0ssL61^)g43iki}{r>d$1N8v.{RaF068{YU{{Zv(0saOA0t5&91_ApJ2J{9H1_JK~0t5d4;uZoD@B#w|{rLw6{Q&&^3IhKI{QUq20S5^G0R{RW^#}z500jgH0`&<43Iqcc6Zs7Q2n!1l0}}=O{S5m7Ecp)p1OW5!2LKBJ1qT8J00;C8`27Y10tNU41pWF39UKA#Dgyun0Qm(90{#d900H&_`~>m50s9L701EgS1p@;F0{{XA2L%NN1`hq>6#DiB1qTHB{{RC40_O+!4Dk2^2kY7A4EFsH5C#Va2@(Ji3-%52_5~OZ{tNm23K0Yn@9hK!^Y8@+_!ABJ2M+fC@Cynd{sR&a5D)(c^dtus5eW$Z4E*^H1`P%G1o{sK0{R8)3mW$Y`2!9MDh&e%6$TIv2m$d76bbh8`v~(31pM|3=>ZJ}A_@5J+z$@w^Y{P~@&fqm009OO^ZEPt1PTD<0{H_I3=RMQ`}z6<_5}>@5CsAD0tW;A4f+TN`~n8_|M>&`2nF;2*a`Od`S}g)@c{(;1osO50RQ;x0|)W>3ikU00t5&84+Z=C=ll5o0s8^|{Q(97`~ms.2m%ot`v3_6{`CFk00IH~1P1v9000U200IgG5Bu}{2Lba91^WL1@c{w~BmMLT1pD_B2l)U43;6y600r>$`~e6D{R<5S00IjL{R0RI9Qy(a{0Rg54Fv-J{S5yB_5SkI1qKTA2oLxu{|o~A1_b;C1Of;A`~(H@_xT$O{`.N#`568N2l)g2@Dus~0R-n03-I{)0{#pO0Ra&q>;.=7@C^X}{uBB85C07W2o3=U@e2A62nqc4^c45<00;Kz`2Yd(^ZE!n`UVF52>A>B{{;*K1_bl;3ib;Y{s{RA6$kkM{RR690RjN~_y_>|`~Lg_4g3KB1^oE@_5BV3{{8j;0rdj}00sj6`2zg{{{j34`U(R3{{aI90{Q^>00{;G0SWUC_5T6`2>1c`{Q.OC1p@N@00Id70Qm+D4+a7T2@DMa
4-yIe1PKK83JL)U0Qn0E1qToP^$G|G{1OQP1PK2D0s9L07554M1rPlM2@wYa2MzlO{r>z53J.zm1^)*00r~p;3l0AR2MquI2muHL2m|>7_z.g83JUlK000L21p^BC2.zi3{ssU90|@&H4g&cG0R8^}`v.&M`wa&H1ON>E0Sf^701W>I`v(UG0tO5L1o#C03I+=Y0|E#F|Ni&{2><&73IzxM1OWX81^)pD{0{U81_$>D{saR0`TYX}{09O8{RssG0uBZL1@`{)0{;mC0|fvB0tN;R1pEaL1_%uN01E{P0|o*R3J3=S4)_K30ssT~4FLoC{Otz.1p@^R0|oj600IOA{`3S51rGcN2m}T81O5XD_yq(0{sRLD1p@;C0}BKG1PcTP1OWU1^#S|>5&;PY`vD36|Ns061po#M1OEgB0saXM{{;E}{r.CC1ONL00RZ~{`ULj._5cVA1^)&46#@hc{{aE~1p)&9{R0B)`27a{`U(I1|Nj932L=G=2n_%H0Rip-`vU<E0t@yA_W%a}3Iq860{#2`2L1a0{P_k6{`&+20tx^M0{{U3`S<w_`vLj+`~vzE{{af~0R;pB3;_Q0{P+Uz{rd<30{sQ~@BsY+2LJZ``}_p-{r~>{2mb>I{sR30_5B46{sRLE2mS>300;gC0{j2|_yPO@0R#X8{RIj2@d)n)`~ms>0Q&>`{0II3{|*NH0R#X00Qd#;3H|u`1O)Q^5%~ZI{Rss91^WK.0t*EQ1Ood41qTZN0}1^A0{jCE1OEvG1poy2_5uC}0Sx>A2L}KF0SEv80r~.4{{8&`1PloR0RIRB1qt~22KxQ_0}25C`2P9)0RIRB00R93{sI61{RIB@_yP$31Ofd80RH|32L=5I0tWl~1M>j)`3V9E|NQ_A{RIUC0s#jN0S5&E{{j2=.g9S+|NRC72.F{82>lTW{Q.I91_A>34*>T6{0s&H1NH|0^8)n)4fqQJ_XGe8^#b|^1q1%}{{8p$1_JsB^#lF_3H<v2
0sQ$5{{aCA00a{b{R9650{;XE^#l0z0SW&E2=oX10rms`1ONsV{Pgwv2mJv52=)B.`u_&~{`vp.1p55*2nqQD`St+=2>b#B0R#UD|Nim^{rCO){0RjI0R0C70R#jE4F>=F|NQ|71pxT.`SSw=1O)aA3-<>G0RHj^1q%2A1P25Q2Jr&|2.GcK5B3Z7`3d{~`33;_0So^W{s99B1pNH|5Df<i_5%v}2L$;91oQg;4*m!K1_B8X_x=L`1o{sX2M7cY3j78B3=04J`wagB2mb>30sQd|@Bak-2L=ZT{r>_2|NR305e5GK`TG;}`2YYF5%2r+6$b|j`Ue012lM{;4FwqE{_yem6aD}8`~3X^_W<|+4*LfJ0}ucN0`>$C1pDav4EzZP{{Hm^0R;>K`1|_`1O)s83=8G}3I6yB0}t-~=JEjw`6B}J1Pu8S1L_w6&hhpZ{PgV;3-<UA3lahQ^9J(<_x}3)=N<O`_XqR+65ab27XJbb`U.H(_zVIM0_XS_2LA`*5)20i0q_YA^9d0N4gC1=2MYrC`T76>;Qt8h68;YJ6cY9M5c>cF3J3l81_=KD`Tzm``2i6A2>=NB1o{I33;P290|@yA_XYU|{r3C.0tWa61_J{6^ZWbw2n_uD2K@r~{0aO0`~na7`T+g)1qlKP0TJ!;2mt{Z3ljPQ{09O9{`&&`^9Ta._6`B`3ibU32nz)c2L1dE2KfL53;^{D00{g14*&-W`~Cd=0|WXF4F~l92l@*11QY-M1o#900tNE@`~3L*{{jB}_6r9M{{Ht400ImP{|Ej3<qhZ(-{tfH5%mWP0T2fQ{saH}4f_k^3jqT29rgeS7yI@d|Ly4V3GfK-{`.RH1@G(#5AWp&1O^}N4HW(d1N9#1`Tpzk`3DXB=<WX74+ISm^a%Y0`uzqZ0ulcL>Hzo|>fQqb2J{9K1ONgc1po>077Psg1N;o{2HgJ!1_Bcf_4Vut-Rcqr1MU<S2KM{=Ap_t31OpKI2@3G.0RkWN0s8Xp
5)vX02KMON5dQrY_yF<)-u>$s3Kaqd+W-9l@azKf^8Wbp{RjQ@59|#B6B_>r1N7ew4EhQh9{&Ik@c8if1mhI`3iJ927W.)R4ha1dED0Oy038JX>-7)+1Nh<#|NR9M8UFqG.E.c5<nj~w`TX.i>-q5l+X4j;@9GKp`~L{.1qKHV2=N8_6AJ+O3H0;&68QTN4F3QW^9J+t5#<{R{s;9067BR100Zy;BLo@x6%qXa_4gF}0Q>C!0s0CW5BdG`{|x^S=>rA=^ZyC}.F#G!7Vr%8^9KP82MPNA_6GIt@EZ;P>ihcv1_b8t`w;^J>H7op1QP@O3j*E$>H!4t@B;qz{{sI9{{QL`@cZ=!3J2`%{{{*B1N;g1`||_|2n-754E+lF`|k|$5cK;2>Dlf5.fUi$@c0x4^7I4!5()kU7604d.d0qa`~m;`A^`*f=JxOK7UB}}3;78A4)X%-75)SvEEO9A4gC5Q_XGtJ00Z.80sq|!DefW(-t`C%`R*zH9tGyY0OI%r2>|;B1Nj021N{j9{Q>+4{|5#70|WvE00{d91N{d8{QUa;3jY53_y6|*{|WpC|NQ&|{|5;L`vnE.1pxsE00093{Sg8P`1BD9`UVLA2mlBF{QU+A2MGKV{s0N|2LA&4`uP6@`1=O{`~U.D{Qv.5`v3v}1_lrl{RayB1ql!O0QUm}6Ak|X|Ni^_{R{g5{|){E00;l|2mA&C@B{Yz{{I04`vU*~{0;vB2.YuI0s;p60Q3L.`uhU`0tX8N0RRgB{|WT}0Qdm_`~U<94Fw1I{P_d>0R#8>0`2_+^bG&}2m1W`1^Na6009CA`~L.51O)~E1Oxa2{r~+21_S;C0t^HN{QLa+{QCd~4h8!E2mJ{G`vd~}`V9X70RadF`1l45`||<._W%C^{{R952L}KD2mk*9`2+.91_=870`~m;00{g23H=HE_yGV1{Pzg+2Kxg6`ULw0@BjSx3<~)I{PX_&`~39#0|x^H{0jL8{QCF.3;XZ({0svX
`2F<&1Lyzt<_z`*2LJB)_80{Y02}!0<.{v+@Am>H^7<D8_4*X{1u6ph`~c+@4GRPe_~HZw2l.##_5vjM`3VjF>Hhra01Ni(0Okb!;s5mE4e|p74GQS~;0O5%4GJ0h2JHm;;0*o#3-IX#{~7M`1pfu>-|qwy@azv4_X`IQ7Wn=0_Y(8)1NP+t{1O8g|LP9v5Blus{U0Uy0}>bk*!%b62Mr7O@%s4;`TqVF4G8xH{Nx4p6%79e3G.yz+yeFc5(oeB3jh@G1MUFy4GI7O0R-~)0RZ.85%&oH{Pgz_5eEzd@$C)${{H.2{QLU}{Rj;M{rT|%2KoB~8wUvo_w57>_zd&-0uKKI^$Yv~@d)4G`55ph^7rKe>df{E3KZ)LA_&y|;3ozM-7gE=59S*E.(!%m2mUn+*$ETh7&Zw4|L+eDG9wHJ1Kscx.c2}@<lj3F`V-3b_51)3%MRS^BFaDfDE|1A0@VQs^#BV1{}KQP0{{5}{`Ua-2.PrU1_KHI{t596{Qm{}1N{B|1_1y900;pB{{$BK1_uWG0S5X25e5bb{s8;|0|y2R{`~_02l4|70{sF6_5k.(3Htv52J`y!`v(313HS>60}2WO0QdU;`uqk7^#TY9{`&#t`~CU@_5BY02>Jy6{Q3R^_67X.^9BX~0R060{RH~.0|^HS`~.992L}NI0|opD3;6>A00#aB00R8^2LS>A0uBT200I029`_RZH1`SW0|w{_`1A.z{`dt31_v1Y_5Jz(=NI|y+w%Vo<MIIk2k-v-`UmzUG6q8#.)KvN>HQBK@*42-{SDz8{`dY7_xSwdBN`M6{P^z64KN$@_X6(d.B5L&4-W|W1^N!>4*l)*^YZ)U|Kbq{92z42>jL`#.*jey=j-(u*z@TM4Dtd6=kN;>7X2~u_4.)M=jtO211JCc_yz6|`uqe81Nr&<Aps8g0QBzU4I~2Y`T6JU_6ZCM5CjDB2MYb<2nPof1N{W}`Ti^g>+baf{rD6M.Faw>>j3%t2=V{x
0QBw&`3L$O4E!Al^aud=)B5fO`Y;I!0uB5A0s-&%1^fr#4hRS)4)_b)2^9<i`SAr6_2UHg5eEbE2>J!*3<CoU3H<!~1o;^D1@Hm({{935.FRe#`vdg(`|knv`Udj%_x%YI|Nbrj`2h#~;Q;sz4HX0O{0H_7{sQ_63;6xy7zqat2kZjj6(tM)0QvO<`0M!!2lMp^1p){T3;z)S0tf>F`~(2>`S<.`0|5Nx1^oU30Sx~51p^5E{sRI11N{T.`v>X@4g&rQ0SX565&Z-B1Ni#;2nFx~1^EU6_y_^_2@L!a1pE#R{|o~95D5YZDE<Q976|.OA@dCX0TuV.@*^b$-1YkP1N8eD`s)87{{9IB3H$~B`{~;71px#j.)wA%01yKKx&rIq{0t8c022G.3=GZs2.-DD.GzUgE#E8d2`lvn2Lu*I`riBu2>1K@`~Uz4`~&<4`ULy_`~CO|008>_1p)F1{{#2`{s#L0{r>#}3j7WD0|WyA3l0Ph`2q$N0{aFB3H|>A{sH*}1Ns33`~&>_2m=HY`2zt54F.JO0|5E;0{Q&%1^oX3{`Uq1{P+6&{Q~+2`}_6_008*#1qJ!$1O^ED0|Nd6`~.O1`TPL.2mc8P_yqd|{sRgJ1pD{`0`~p<|NaC52LJ#92.6*7{{saG{RsU90tN^G0{Q#^1OE617yB0GA_4#b0Tb~M{0jg68~OJ03;g->0Q><45e5b63<~|&E-MHb3l8@N0RsHw=@sn({q!C4EcVM8>D}@7^dJW!1nn9X{r=tz6%yVR0`%7*_4L^R>G$yD133Z`6%PLb2H+705cmTR`3vm(5a{9c0TJ%z`|tt!8}s<%2@CS.5)$_h1_}xh`uF(o.FHWv`|TVNB<tG|5!.g&{1Ocd2Ji+J`~%<{4+hW-0SV+J0Qu+o=m!1k20H!<8~_Xh2@Dn<2m|{9`~U$7DHrDi.Edfv|M(R71^x;886@}FCmIa^3mWPP{0aZ_.eOC50}LJM^8e`o@!1Op0~!GP2ln&(
1_c2Y0Q&F.1.K$=3<>7=^!x)23LEzG6$lLb1OW{Z1qJ~E4+Z)D9uD^R_XYLw`tt${0Qm*)6CwHE7zzmg0T<*900IR7@bmZg0|XWE2lwa{{on`p2Nwee2KNUL{|oC30sQO+3+(.42m<j5`1|zs2ps1N|Mda`_yG0#0t5X5`uGX{`~.vU{s#N{`~m&{2mJj4`}y|=0{iy){{{N`1O5U14-E<S1_SO20rU*`3l$9X1^5d9{RIUB{{0XE_W=v<1q%D{008_04-Nzi3;O&85cdG=3>p3h4g(Pa2oC}C2O=5&&GriT1qA~E7Vr!aFB1FkHVzm4^9}0m00#yP*Zt+}1r`$9-VEFC@AnT52`~)j0SM^%`}q|L-R}nnC($Gh_6ExY|MMF^`w;m70r~.60}ci9{{Qy@{`U{_`w#g500R5@^!EPv0s{8}`3v~}0RI6B|MvO*0s{R20rm#=0|fpI1_}QB{_^|=0`(3C0sj35`}_b40SfT@0{{pJ_yq<32Lk~C0rU(1`vL_2.)&`+0s!^^_xSh<0tWyI{{#2<1_cZ901f^N`}+C<4E*))0tEmB0R#pE`3DaJ{rvw41pEL70{Z<12m1p9{r&g=1qS&O1^@o{{{IFF4+Z}W{{aR7`1bh(1Plxo@CpP62LJ*G0T%fW2._@a3l|am^auU&.*Q=x1rhl7{Ppnz^7s+^>jeb#3H$&N2^anN2.GxI2<!R*4h8Z6@c{@M`R(}l68j7N0_^.)7w`b{^$FM)3H%KP0|5{Q_xcM43;zQG1q}xi_xuO`^al(J`TzqC{Qma=2>|^F^$GX<0|5U1><0=40Q&(45eo+l0{a9B4E5#d2.+i2`TqU_@c9D)1_J#H|M~d%6YTo.0RH;|1`Pc6.e+)!`uhe1`U.LF1Oox{0`~v_@BIJf1qulJ5djYe|Nhtz|NHj-^84`x_xtw%^#uk5{0s&O1_1dD2M+o2`2-IA^9%zK0s{{N2ny`}>ICrj.g9P)3I7BD_5cL|^7-)Z{P+h3
`vL<N5&sGU1MdOx^84`h77GXN6!Qo20sZv-_WAY%^#%wG.D*;T3k(tX0Q2<-_y+j{`WgE9`UDdC<qHH0_4W4+`4ImD02uZO0t5j11`Yl63IY2L2Ke>~.(_Eq2mJQ&0ty552M`MX0rL.21q%iK`w#j590mRb{0#r~1n>U!3j6p80|E~O{0jaE5c~5E1pDv%1MdO}00RR500jT~2oe4K{SEf`1_k>4{s8j.==cQx0t5X31pNmL_yhh51q1&500H#@@&5q<3i<a00R{U0`wjvE1qS;M^7{M)`tSk+3i1a00|WN;0|f*A=J@;t{RIQ.1o#95`ThR-4)X*9@&pC`82kPM0Qmg}0}u}g{r&y>`2-RJ_y*|v`}qF<.fm`#^8Ez&{sI0B5BCHF@%Rb~1pEL30ssd4_xtk-{`U|34gUlA1qJ~B>j~uj`wb5M{08&{1`G)Q^$PkG1`_uR{{9IQ1`7@I1P=-Y`UL$40rdC)0{##M{1X2b7YqRW3iuld4GIAN`w8Ux0Ui(k1P1T&0Qv;;4EzNA4hZ!5{}cTK_z~|35exAD3HkvU@c<b401fl;2LS{20`&v>1O5p5_4WJ(@9+u+0}S%.4*vu6{r~;|3<LiP`0W7!`TPIz^$H00_x}72{q+M03<wYm1Pbx|1rGQK{RI2~1_A~M2.GrS{}1{O{|N;F4gUWG`1%0s7y9f40t5N&.e+%r{r3#~69W4E1qK8G5Cj4I4f_lI0}KS{0saE|1_l8D`33{.2L~1U3I_iD`}+U_`TPO^{|5XG{{8j*2mk^9{t5a6@&Nw=`v(d7`vC+3@dN(_3H=EA2m}273<L-80RQ&;2nzf20R0R23J(VQ1q2N42L${4^$Gd>3Jv}N1_1i>2=@&8{`dp{1N8#$4*~rE@(uL~4g&NI1qAs0{{H(3_W2A52LTBH009N~1PJ>9{Q3d`0Ri^|1O)j3`Uw5}{QLI#3km}O3JUrS1^5dE2M7K52=)IB2M7E81^NaK{RaFO{RIgF82<.m
|M~p*4Hg>u0Q&L-0QL+B^8XYI`~&$A`wRmE0ssj8_3#Y_8|(HA.e+NX1qku%{Q(RO7zz~j{{IH~1NsF06zv5C3-u4`1n~L$@Cx+;;|%Zl`~3j}_xSVz0{H(8{1OWV0{Qg)`27d%2>}EJ_x%D41P}rP2NDki`TqL(2mAf=1_1K>7XJ$e>;ne%0s9O5|Nr#_`2hj|2mAs81pWd3_XYb20tW*200#v7{RajF4E+550Qw32^7<C~1`7rb4+Z@M_VM-k{{aa700i.55DWnF{{;vK|MvX__Wkwx`v.I65AXp3>;nD)|L_6&`T+g~2Kxd00|WH@{r.I2{|5&82MzB03<vxO82ASI`}zd@2>Sx}1pNW}1^@XF2M7K84FUN0`w9Q@|NR2.3GV^*3-tm3{{9300|WmA1OE;F_xJ|)2m<>1_yYR{{q_C>6$TLS;{*x<`1Jhk2;=<s`~ms_{15B_0p<1j|NQjw4h!!L{QdU{`}70``veUM`}Ya<_TdQv`U(c_>eucO2lpH2>J|qA`1utZ2l@*O.fD4uCJN^Y{{j#X1^fXE_zdy{0`~_6DF^lb0sZ;<`~wI3^au_U;Sc@#_WuR$@BQ`y^!)w@6zB==7WnoK.F9k*1PTBR`}h$J0}k^M3>6#w0~PH6{_h3+2MqlI0Q(303GoaR0Q3a`|NZq35eEPI|M3d~`0n)e{OtYv^Yr!y`V|5K_V)bs5BvK6=j`.W1oRR6@(&L3014.02lNg63;p*52oL`L{SFEj5)uvv0s{XX3<U-O{sssL0tNyN`}X+r{0ja81`6{F{s#XG{|EI50{IjJ3jGQJ0sjF2{rmU;@B{(c_WAq.{tf{J7XttW`T7d{1p4>#2K@8#{0RLD^Y8;10}$*D`wjjB3;+rG3-kT)2oLc60|yKS00Ic^2KER9`uP9t2.7HC_WS_z`UB.l1`7H71_BNM3;GKK`4R#9{}S~73H<~I`vwaD@dx+`_XPq4^Zfz>00apN{{{a04fOm2`uqV11_bQ_
`u+z11rYf90Q>j)_WS+`0RHy~`u6$y|NZ&{0RI630tNU42L1j51oH#~_zeIR`ULv~^#%F(00HX!3iSg8_5J_^1qc2E`uhR|{R8m_{s0RB1pxsO0S5v701Ev31p){60Q&#`{Q&p_0Q>j=^8*t4{r(C30Q33`^Zxw*00sR7{PzF${r.651N{aH`2+j|3kd%G`U3n7|MLX=3J(MU|NI9G|Na2}`~&&^1_=iI1_bf-{ssgE1_S#31O5E{0SyEK{|Nj7@&)+-1^)pE{sjgH{R9XF`33#.1o#U0|NI64@BsG){s;o}3itQ(8}s)5_5BM1_Voz<`v~|83J3fF4g>@B1OEK_5eNSM1p@={{s;pE0}KEC0qp_-{RH;_2=4p{0}28N2@CWH0Qm+0`vnIC4Eq873jP5C_WuP101)^F`1}3t{r><9`vv_F`3nXP`w0F84EyT%`TYR{01*BF{QLv_`ThR}@(l_3`ULs}0{;a2|NjIH`2GI<0sjL0`T+*^{^|b$`TYO%1quoN{{jT;2=e&&{Qv*|{{sL63-<c$0RZ>#2=)K_{q_m<@&*VA{QUC;3IhNA1^ox{2>J^J1poQ.0R8~*^Y#P>3i|T{{OSG#0RH*_1ON&31_cWU1`G5I1^ov63;6l>{Qms<2><g2{P_Ut2MPT71p58|2LJsA|MUm=1_1m50|EU62mk;B2KxgA4+IGW1poX7{r.63{{{5$0sjX6{rdp|3J>-T{s9O70|fs43<3uJ`TPX={r~m^2mJd00S){61N{T{2>$~D0s9F70{r;}_yGR<0{{r`0SNc_2._fG_wfe`{sjyM1@;904FmTH^aKV41or_B2mk;A.)wl2_YVF50r&^|1^o#R1^)a4{{s^G3IPcF1o#5@0{jFD{Pq<G4FC-U`TF(+{RZm+1o!&{2n77}2n+rG0{H>={s9aH_WKL_5B>l81ON5.{Q>{;`}+Y65DEkW>jw$}{|Eg9`|%D1`t<e+4f^*3^Z^M2{|fyC2mJ*C1`GKE
2lEyL2m=WQ2LAW~3IF@|4FUY^{QdC)4Iugb82kDE>+kpa2<;B;4*m2B1`P)V@%Rc85dY@}3IzoW.EV<{`~ndE4)*}~0`Ug_2nGcH|LX$>{_z9v4+jbL`|$.+{q_3+00{sA2nGNQ5&#Af3<co#0}S#C5(Du9`vnUC.).7o{R0LB1O4#_`wRm80R;c{5A7Ni0Q&.6^8W%4{S6Ec|Mva=@%a1c`~dw3_XYV20|odA{RjLH`2Pk1H46a^0tW&V`40LD^9cY30t4;!0{;B>^Ar3G5c>B35cl}*4*U`O0sZj@3j_oP{qq9*`SsTb_zVj2`UwID{q_e43i|U6_4@(<0`~k1`vMLF5eNGp3<vn+{s{pG+V=SW_xb_!2o.PI^!oS@@d*M21{L=n9S!Rj0sa8;2Mz%61OVdg`U(mE{`>R|1NQG45CRe62K@W_83^$s^$7_E3IqW93JLJ}^X&!z.*0q{.EUuu0R;sZ{t*2069xMS6bJC~0to^L{PzX`3HToO74ZB62>;Oq^AiRK`S|t_+5i>_01Wd5@AUf(_UQ%v5dq@x5(oSI@&X6;3ho99{{HR&_WAGZ`uF<){{sdA3<3A;1o!v^_4We_1_$~I2m}lZ{qX|;2LTf2`~U+P0RIR0`UL>~1qt{I0sI65{R0yE|N96901FNJ{sRX0`T*MZ`349E^#BhI1OE;C1NZ_P{rUm@2mtp61poyF0t@m2{0s^G^ZpF||NZa*4G8%P{rdd{`S$<@4GZ!A{{#^K1OyHH{uTKO;rsUX1quBB68;7N0{#T|1pEj800{o^`~vy{`0@<;{`&y|`|be{{|4;_{{<2P{`}$*3jqcL|NRU9{{#sD`U3w4{s#*D{_X(!{|5d3{s{v4.E(h{3J3TC2L<-__3!)r_6Gg^`UMaC`W68L4F3TH{sQs*0sHv__xcF~`u-FG2KV{{00Q_700s*R{QmU`0}2NL`3(pE0|fmC@cab%0`><6`S=0_|M>s{{{Z;}`3DOF1@`O){s#E+
`vLmy1^@c+`v3.E{{i;*1_=)P0sQLz{|WW~0r&*@@e}_3{Q3V00sjFB1`7cN{0R2|{|^HI3-$>H0rdC%)8-5U`}+_72M7ZV@eK+35ccB}0`L6%1N!Xv0S*-Z@Anb+^zZ}u3=s$P_zV5~3jhTE`4AQg0{i*@0{Z&}{r3<I0RRjG3kd=D4+sGo1qAZ;.hghI1^WE*2nGNM5D51D2n6`{|NjR04EYrM`TYwC{}%oO0R{*K0SNi@1@QX;_WA(v`~.390|WU4{}1;9^Z@h)1rH1W{`>#@|Na8``ve36{sIdH2LAgB1oRaB1pxx{3<3oT2p9wR{RQ<10uuNC{Q3$A{P6qp@AnD;6$Azg2MPxR0s8m|;{N&a0w4+&0{-q43H|pH01O2N{|N;f1PuiJ3Hk{41_|{C2K)c~{qzF#`v3Li{`&;{8w&~V4FUS{0|Ng33;GWN3HbQ{`S1n.{SWu^{r>_5015a8@c|J27yJkV{{8#~_5T3!|Ns320sQv{69@eG^92<R0tOEY1OWU9`~nR34FdcM2.GZH1qBHM_X7F<_zU#;{tW^G1Nrv=1^EC12KWy1`2qw40|x%}1^@E._WctL`Tzh4_yY.F1_u1~3;h5E`TGL`^8Nq!{PP9<0Q>Xl{s;yS2Ll5L{R#aD1N`y._yGR={Q>&y01X8R`~eR93JeJS{{8g-{Phq2@$.J#00Z^|2.z5E1p@c|_W=C@00a5~1N;mK5CsDU2l@8-{{RF3^#uw21p@yM_yG$4_WJz_0tEF52Lu560Q>;-5CjSQ`VRW.`ws*C.*9Y&3k3-T1^@;D1o{U3`~3kB^b7*;1^@f;0Qvd){rm|7{q+F{{sImN{R9O33<vuL0|Wj3^!E$)_yq.E0}LDo`T_*}1_uQL01o^9^YR1+3I_fG^ZN7z0r&Ct^!X3)5f=Ua3-|r=000a3@b>)d1P%584hZxK2LTEa2J-I)3ibi{1po^D`1k=70t@*30SEQ%{QCj-1poR3015^F^Z)..2L1&W
0sjRB@cRA=3i|x.1_%7@4g~x4{`&R!{rLXs`Uv;``}F<>2m1W<4g>`H{rma~{r3V49{lp|1pomH{{RF80u%rO3;7B73j_M`3jF;3{Q>*.0{{901_K5E{sjR5{R9T}2M7%L1ON#F{r&&}1popC{`dq42.7E31ONa0_W%I<.f&)o2>b#A1N-~{1O52@1o#9068QH4`11t(`2+z60R{pG{QLq31^EB^1_uN5{{aE~3<mcE{rdv}2L=B8{{sK@3;g#11qBQD{`>j;2mTE71OWaH2>b&91Mvm~0sRT|3j+oP0{{gJ0R{2(`1Ak*2.hZE_5%O|`vnpa|MdU.00aC1^acn50sjvC^aly~0s#F9`vU(01qAr^`uqR>4FU%I0ssX90T}fE{Q&g^0RjB^1px*B1@HX*2Lk;A2KD{{_5T0-4gCHI`U4OU1qAx|{rCI-{|5&B0{R2{0R{g2`vm^|1O5pE_W}X@1OEI8{sH*-_x1ez{{Z~;`}+j~2m$~9{{I31`~L|G|MdR@1ONp8_5k|){ssr||M>$0_yP+500asQ_yPF}0{R350R8*}<_81w@eBg_`v>&>{{ry^`T!3C2m=1=1PBEG{r3Ft0}2BC{Q~#|1^5L73;O)+{q6h$1^Dm>0rvj@{{9680RRE~{s9E_|Na31009H.2LS&E0|E~N2.qHD{QLz5`vL#_2L%QV{Qvj*@&o$.|NRXF1^e^_|NH<3|Mms@{s8|0_z(#C00{^M0|x&N3IYBK`vUnL{s003_5=j`{|E*C1pog90{;F3_yhh4009p90|*lS2.+fJ{{{d73JMA94*dHA{{;L7|Nj9A{R9382L|d33IqQ4`}qPA2mT8D1^xv92LA&B0t5E=1NaUJ{QdLv{R;y7_Y3v`^8W(^0|52{2mb{8_5TA02L%2R`wR8}1`G!W{{#C501E>1_xt|&1p5F0_yYn31N{XE0|);F1`PiU^Z*AB|NjB=0sIXE4*CTN0sRIK`Um$6_x=Ol_5}n0{s{jG
9|a2n0saC1{R0F1|M~yy1_B880}Sy21O)j4{r~_7_y+pm`26+*1p@;8_yqp}3<d%P`TXDq_Y4L8`2+$A^ZW$){{9CB3;_@R2mJ{Q1PAd4`UMF2{rwOG3Iy{83H<{60tyBB5&;ef0tN*B3jz524fy~J|NH;@`~3<6@B#t^0R#X23k3i7`~(UA0|g8T00RX90uBBH1q1L01PA>L{Ra&L3H}BG0R0CD`t}0_0{{g70ucKN0s0*Q{r>q11_0^v{tE&N1pEU6_xkw<1N;UA^alF@4+;hY{`~y|0sIFG{|*BI4Ez850RQ>;^#~XK3IPTH{{af`{R9ID0t){H_y_j.`~mv{3I6&92m%881nK_&1PAm44f6r~2mSpJ{saO5`2+p~`T6.s1^W922lxjA4E_WJ=L!M>`V0L50rmI)1^oQ}{R99B_x<i40{{U700IIC{0sg3{rdv^5d{MO1_%WB00{o~`2hq45c3ZE0|V;;4D=2C0t6B4_Wb|y`vm##1M>d-{QCU^4ess)1N{a86BP6L.*sJr2=e{$0|o#62nPfN0|Mp!1^V>^1_c5a`49W<1M>v@3-ksG0|Es9{`~p<{rmv;{tNj30}BHL{R0OB{sIu|2nzuS1o;F5`U(vG{|@#6`w83u0}S{A3I7D`68#AC2._!U2M+uS{Q(6H{sIgR2nPZM>j(Mx`~d+42._xJ0SONM`TGX;_xcO_0{ips`~3w3^91|)0rdX@0{;K+{{RH~`33^~3i$W>0}2QE{q+R@{R;y6^9%qM_yGX+0`&v|0SEsF00IO9_5Jbq0{8.73kD7X0u2282K)mD0s{p84F(DH1qS*B|N9FI{_q+71NYqg{`eCD`1t@Q`Tqj&0}=cD5C07Y3j!7c3G@C24Gs$Y0uBE6+XVgd`}F|*0{R0B`2P<92L%.`^9J_{3IPNP{{#B@3GWLB{rCw35E2;!3<B*42Kf*I0tpBF1Ni{|`2+(0{{8m+{QLd+{tNl~1p@>5|NQ~>1^oB}0|f^Q
`T+p>_yqa.0{I360sH~<5d8!H0t5W~@B#w>{s0RB_W=A10q^.<2L%575eWnQ2mAj70|p8N1M>a}`~U.71N{pF1Ofg9`UMXD{QV3A0|o#I0rUI>{rv*@`vCL%`w9R2`S%0|4gUB61PTHM2K)L42._ZA2LJ;T00jRF{Q~<31_=E92m$;B_Vxq)@$dlx{QM0H2l^2K0{I93{_G9)0R8<600Qs%{rd^`2KWO72ngc>`33nF0sIyA_5}tQ@eBI(`~Cp`>-q@v{|5p50|M~=@%sD#3HAR1_zC#{_wf7#.fnV<{ssj08u0J{=mh)o><;(y00a#a3>fqN0|ERCAo~9Y2.q`C@D2a*0_ODj`SSeq1Ptf@75o1M7VZN8^$rX31p)>R`|$Su@&X9^2p$Xt0~-AR1nmp`8wLgJ2Lbm5`3n`~1p*BN2@w(E1Q-Dd^8XS5;}87)`vd>}^9Kk33<duT|M~&|`T^|#2>0Xu_yG(4`UC#%5dr@O{0RO3{tN~B0`(IE4eSHW0So&4{q+0^1pEp73JCKA1^@^B2LkdC`~(CI_5}F)^bGh1@dya^>kkJ8`wI&D3;Xv75&-%22L1j7^a1t;0tMOp3jPEA`2+y)3h(+0`TqI^{RaU0{rmC&4Fdqs0|W>C{`DOW{{RI5_W1S;^$Y*_@C5S)|NIB}0|o^95DWPO1@9FH2NLfY`vUO`7W4%Y3Hty3{uCMo2;&C!^7{A&3J>)K5#j#)@9zB#5CQ@50R{;M4fOQy68`=C1NHy+^%3z30s{pC5Cj74=mq)s4E+S|0sZ$31OzDW.*sS<{Q.aH>H+!q1N-zJ5eoec`VkWX{0aLG01*TU`wJ8J7Y6wLAM^$BBK{E)1{n(T3H<vH1qkv2`3vU^2N4qc1OWu)2KVt0@Dd3Q1_}QB3kLrY.DYW-2KNCE{|EdD1O5XB1p@y51pEE;{0#m72K)gC{{k53{QLI>|Mw9C2n+ZH1pfW>`uGS13kLrB^#1|>{|5g8^85D@1Oop4{r~gx
0s#jH1pWX3|NjC20s;N{`U.F9`~.RA2>|&1{{RsE1Ni^.1O)R0`UDCG3H$;7{0H;){RR38`v4UD2LS~I2KWF7`2iFH2MYWF0S5v94E_T9^8y1D|M>p>5c~7!1_JyJ0}cBC{{;R62K4mz@$mo(_W$.r{sj5^2>}Zc|NI09{uToY5Bcy5@B;ts_5k++{R;I7{TK%U4jK9g9qS183H%8T_!0l=5(5Ao5DV}K{}12>2nq}M2oeMJ`t}DB_6QLf@EQda`ym4z_5kq%4Ezo8AnN-S4H60(2Ji>@_y+*^=Mw(`2KDI$_XPa(2mA!|`UwjN`T+$G`11A#<n|i&1@#2@1_2om82=v%{16cb1qJ>P`V86t_!|-C925cq{^SS@1@r{.`V9yQ0S*);2ln.22><m666*&2_W1ev^8x_<_x1$#0S5g94f+ZU`U4II{|o;I`v3w9>HYl*`1=0&0sRF62@nYZ0tE6B@dyA73Jm`7{`3h51^xm31po^O^$z|22LJZ{0R;#C`1k_v5dZuC0O|ec3jFr^_X`aH_yrFA|NQy`7X1SY_XQaN69fVP1OfgG^a%>.00RvD1p5CL3Hl8U`}zJ6{R9vU1qS!._5k(<`~Cp<|NZ~}4EGBH4)ymG{{{sD<^uuy`WgKT_vHHm0QDCO{RA5J{t*8E0s!;~3HJl.5C{nSBJd9K`1kzy@cRw#.+Fk4BJ%hC0s{gR^9&3XAr>150tN#O^9KP300ZIt00;Z`5c3H3@dyqI6#xVc1_22a0PzL;_UsM>0SgKP{Qv+22>k^F@e}|4{1Wf``~>+A_3jG|2Lk)~^#=|23GD#)0|^=B`Sub12>Sg4`uFen{`dd&3IP4~5&{DN{`(CB<p2f={qp+t.*{`1{O=6@3<B;10qg.$_XYU=`uYO@@&x+;0s-^`7zO<Z0QV0H`Th<9@C5l5=KJ~g`0oYt{`may1qAy95(x_s@&fi12nhH71Na962mA>71oRLA^7aV<5%T%}{0jyG`0E7y5clZ&
3+w~)1O4^y`UU;*4*~fE1L_I|2l)v45#bd568Zb.^9uSC;Rg%y0{8#@`u+m~^al(5{O}6{^8Nw|{|W~6.EUu$`u`CF`u6.x0{{~K3jp&7^7Z}$`Vs#B1@s8@_VEP#1_l8I{RamB5e54W{RRU83F-s|5dHo868Zl44Gjtp.gIb%{Rj32`T-31>+=Q!1L_qC1ppER^#2(6_yO<|4+8J|1pou(1@-;-1_BBV_Wb}5`WNgC{|p@h_5k|__yFP(2.h`s8tniB_!0d0@&*O_.h6k72nzTN`Sl$N)$kh=^$-01{0#d8_3ZHk.F{$%7z+pj7%2S#4E!4y3=R7N2L1)>0Ri&_^$qI*5Bc=;1_1CL0s{#U`2X_)1q%5a{RsvI`Su0|@CpR(_x}I(`3.d2`~&.A3h)vD;|LB12N3V.0tN^U{P7O.`T-0M5DxSF5fR=3{M!}y3>5wZ^79T20R{dg.E.%00redW6Y~EH2Lb{M`tSGs|Ns34`3.dE`TPkC{0r.40SEy2{sjRB_XGnD8T1AC|NamB1Ofc#00|8b4Ga+V^9~OI0|o#A3J>=14*&f27Y+Xc`27hP`3VCC{RaRG{sRja2lxdD|NR3G0ssOE2Ll8B_xuU}`}qR__5=j|1pfH=0R;*T2Lb*E^$Y#<75ESZ{s;Z@5CI1F00RgD{|D{.0R{a21poiy^Z^C.1_1Z@2.GiT0r&v!0{!{@_5%eG_WJY>2mSg40QUp`1pe{^`vwX64gLZ1`3m*|_yz0u2mTTY_5lC_.gIn*0SgEM{`>^`3Iqf700jsF@(2n5`2_j+_W=3j3IF>03H$o{2mbyD1N#N{0r&m;0RRL41O5XM2n78E`vCj>`uF<l_73.02mJ;Y{Q&O<1OoZ;3iAC5{r.3C2nPfV^#Th8{`>y^{00dA1PTiJ00j^C_yYm.1Oo5_1qSu@2K@#30{R98`~eE-3hem#0|5y3{{;O30s#R66bAtV`~3;@|Ni_01^)!@1^xR20s#B_0sI33{`~|0
^8p0}1OE#P`vCm`1Ox~C1NjB=0RsK_{RH><2>$~G`~3I$|N8#=1^)sD{{IH{0Sos0{sj8}`Stnw5exhH@CE.}@c;t@{sZ+2^#uD00{|8S{0#yC`}zL+0SpBO|N008{{r~}|M~;}0S5yG1^xvB3kmiI`}zL;1O5aA{sjOE`~d_41O@&I`~>|2{reOE0}1g8{RsmB2LJ;34h9Da^#TX#{RR942>Sc^0r&v^0RHv;3HkH^`~C+8@d^6|0|5mB1OovG{{Z<0{|*KF2mSB)0|o*F|N8.71N{RC{RIF500s~J1ON8.2>JL42m}5D0RRE.3<LN2`~v{~_XPj=1qJm01_1^21oHX-2K4;=5&!=I1o{N{3Ih8G{rvj;1O@vB0sH+9{tN;D1pp8B1r8Af2m${900{sL_x=n80S5;63IYi3{{8v{3H%Q7_4)Yr4FLcG1M&a+1p@m12Lb&85dZ!a|NH>@_WuY02L=cH0ss5==lTBx`~ms+00{g3{{#99^8oz.{q_zD3;z!M{0j!^3k3cI`TqF>{saX269oAG`vL(B3IqrL`t|hr3H}2V0{;UC5CsPd0sZ.30sRX0@&NY-_y6+=1PcTB2Lt>58V3RE7XA(V4GH}I0sRC1`1}U}|M%no3IqiK`VI)_{`dz50txi{`~d&^1^fF7^!)<~`UnjQ^ZW(y2n+%O_w51$2lf685(fhU`v.jM|NZ+72.+%O0tyBK69oA64(R^*1p5a10T2M~0rmbC015g73j_!R{stHQ{tgWF{`&k30R#>S{SOBM{1E~O`w0aK{RI33`2qz1{00mO_6qj^`UCeS4-F9&{{I8^{Q~&&{rd$11{)vz9|!sJ{s#I1_W=d~1|SCS2LSdD1nv9__6!3V4*.Vc0}}=a{`D0I@Cx+`0|ou_1MvqL_V*753I`Yz_$2oQ`wAZq{Q~j`{tDyy776<n6Z`7>=^F|A^X~cp`w<HB6AS7N^Zp15)A0}!`5OoB1Plcd|K#lj=>F&Y6b};n{}KxJ
0t^rk3JmoC3=Z+~{Pz3_@d^9^3-0{;2^;wW_5BA43la|t@c#z${tyTQ0s0LK0sa#I00Ij60s!I-0tWXD2L=cQ_XYj~3+4m+0|6EO{{8>~5C0n21N;K;_z4IK`S|n+0t5&6@C5._<q8S~{{{v5{rU~{_6PX~_6i34+4TGu0168T1@-|12@DM92l)pP`2hL}0}Ryx000OC01N}~5cL5E0{Z|11N{T.{P+L*8}s|c00IB{.F0=J`S}9*|Nr~{3<3rC2>tmC{qq9>009O8{s#R4@b~}y@EQIH1^)vI1N-*`1rq-X{Rsl`^a1hw_x<Me0|E*I^9KX%4FClW2n6;E`~wB>1_Ac~3<m7M0QU9+`1BJJ01gcN1OogC2><y2{{sK|^ZEV={RQ{u01^8M`v468_8<NL{r(8)2Kx2.4h0AQ`wIyF@B<U|1_b~C01Ej6_XY#(2.GB82MYcG_yhX>1ONN{^a=g>1^NE|_VNVu_YMjH0{a3C0uuTM1_%Kb1rh@Y2>$Kq`vCd}`}Yz64G;kZ1qc4|1qAX44g~}Z@dy3~`}zO&0|Mdr1PJ;B00al(8TtMK4GaSN0So^H{{Q*~0}Sd52><#1^6CEt{0a;M0sH*}{s#E{{qXhp{q_9_00{pF1p5F8{r(XG^a=I@5&s4O{tNaA_yPC|`3d#^1p)W_0RbQT1pxvG`~3py2KfgH0tyBB0RRF8|Nj5|{t5O82mJo.^z#7z{0jvJ`33j{^#%F.`T_p{_yh<7^a2Fu2K)B=2mJp65ZwRz2K@mG2nz@X2>k;1{s0aM3IzuW0|5mE2.7293;+7.<@5*x{saa15BdQH2>|~F^9k$-0Rsj90tEH;0s#aE00007`t<h!2nYxN@eud}1pojK|M&R*2ow4M.AreY`TPS71N;vG3HAI71qJi@5C8!L3j{9z2m1gB5%}`.00{sB`TPC``u+b5^bZaS^$7<6{R;*G01)xw{sQj;0SycN1NsX50|o;E2LJi|2L%EL3jFx}`v(XA
|Ks!r0R#E$4gM4b2m}l80R;62`S=171O^uY0Ri^=@%sA*)b|Ym2MhfN{{jIA{sIID{s<BS2@3=Q0txx){s#sM4gvuE{{Q*`2.GWF2nGB41`Pll3i0;*1poy759tX41p)v2`uqg~`uGL)2mkT*3<(DP@(B|D01Ev3_X7I@-uwXk00|HT5BdH82>Av6{ssUG0|EyF1s3h_3HkyE4+i@D{RaRB0RsB@2lW8~2.+oY2I&9`7X|VK3HAH~_WJb>{RsvA_W=U;3;PBM4g3cD_W%k64+a7G6$Jwa0|Ej50r>~}_5T470sIC30S5a8_X7tB3Ig@`1N;RI2>$&B1@#a9`vU;%{rLX{1N;*P0pbMx82|VF4DSR4_Ve@U`3wN@`2zL^3jX{15e*0Y|NZj@4*d@L-T(m.1P=E8`tS+&2L=cb01f*A`3Cn9@BRA)1qbc{`vCw33Hty44f6;C_Xhy~4gCKA2mu2E1lj!g7y|SA@Y@6S<@Evj1Q7!G>G=Bw3ik5<6ZG~4.gkYL4g~`L{Ph1C_YD5`_zC>.0s#FE3JC@P2LTci_W1$;4+8EA`UMIR2.PQG`|1J$2><!_6aW1L{s0FF1.>Lx4FT-@`SAqx^!)br^#}j-^auG70`Tts7Y_Rb_V*GA0}TKB<pKjF^91wu{Rjg5{PqR{1OfW@0|f~s^85w}4F>K00RI0N0sR8|0QCC@1^fB|2>JE|3iSUO{r(C7{rl+u81MZ31pM;<`Sb$${rdLu1@8z50RH&_2K4#_2=5R6`VRU5*9!yf1@!s(_5Kg{{0RU51N`>.01o~N{|5Z^2>Sp7`}PM3_4*6`_xA_@2Kn*-`RxY;0{H#>{Q>&^5&{7X^Zxqj1O5>K{{938_4)t{{{asA2k-&}`uGC+.*RM`(gOVi2KxC7{{jc{2LS~E5(EVr|NR322K@^b00sL30RRL34F3QP0r>Fz{sRC2{|pBB|L^|s0{Hy>5B%`<|NZv=0s9F0`~~{~`ThR_2mST}2mKle0{`^^
^#Jq--U{~r0RsR50sjH~2KN2@{|Ev4{QUd.0s#dG_5}V2`~3Lz1^E01_5A.|`s(%k|M>tC{P_F-2KxgB3-t>41p@r~{|65D0RsH_1Oo8t1o-#`1o;jD`Th6.2mbsF`2YU|{00O50ssU2{`&n22L=lX00sm40RjmN{s8.1009dB_xJ@2{RIC81qb>21q2QY{{RI1{{{;I1@;U74F3KN01FTK`~v|22n6`}2.P5D0R#&Q`}zF@3<>}G-vI^;|NH_20|g8Z1NZ^{3IziH2L%WV1OxpF1p4~`1Of&2|NH|B0RjmC4+Z%1{00#G_Wb(v`}qb4{0jpD1_AN!2.GxT{RIE}2nGWL`v(IE{R8w601y8G6Z-!L2m=2E`vV961_cBG2LAQ|0s#gE2.7cM0s;i{|Mdd.1O^oT2m$;M0SWdD1_J&60RR0A`TO_$0tWmE`}_U+5dZ-R1Op2L_X7eA2m=)W{sa{P{`vd}5&#7H3ibi~3H<~700svA{Qd;}1p@y83jqxS00agC`uhX@.*04x0ssL61^oR00|Ey4{ssF10R0I7{`&.33JLrF>-q)+0RRL51^xmC{saB<2LkQ-0RQ;;|NaL70|o>G^Z*3@1N#F8`2Ya_{Rs#A2>%843IYB70ssaF`~d_2`TzR({{jm41_lKL`UUs=0`&m+0{!>!0s;d81OyKP>IVG=0{#I51OfsL2.PQ71q$#20{!;^{Q&d@3kCrM2K)y70RjC80}BWI3I_@M1^WW}2Lk!_2>=5D^!Wz*1^@i~`~v*^3jg{A{{j5@0Rj#I{Pykb|NaF31qc2I{{Q#_|NZv)1r7uL_Xq<80s{K{3k3%Y{00O2`Tht6{`CYA`Tqq5`uzt52>bv31p);G1pV*{0|W*8@CEwq`UeaE0RsOA^$Gv}00#g40{Q^>2L1^L4FdQC1^58<3k3%N5c~c72LJm20ssN}{Q>a)`1<.&1PKWL3i|v1{rCX.@BH`#1PKKL{Qmh7`Tzb12=nv!4F3rH0SgZP
`2qv~0|Ea5`S}L|2@3xE{`&.93H%B76buXc{`vO)0{;I84FLW7{R9UD`Uv|V1pfp7{sIO23Ig^7{0ss6H3|O_CHM>X`~437{saXS1^omI4haMi0`&w11qul50to#21Oo{F1^xW`4EGH6@e=a`0SWZ-2<!6q0|oK`-T.{x00I9C_W%h10SEo@0t5*5{rc++{09vC0R#&D-wON;.F04#|NaOG01E{P00jC6|M>w4`}_q01_=l8{Q(2_3jYE4`~w355A+cM0Qm$5{tpoh1Of&E0So{I{sjm9`waf+{Q.I83I+i8`vdU%2.zB90{{5}0s#v9{R8^^{|Eg61^WvK1p)&D{{{sM`UM2|1Ox;D2m$r``vd$3{{#O200IyF1^@;G1^ER4{|W)}2lWFB_Vow)4E+iM4*&}W0`>s%5D@.d`~VL51q%83_xub11N;B>4+H%R{sjC23jhWM{ssjA00IH~2Lk~r5dHoN69)$Z{s{;S5Ci=L0|5XB`waaI0SN&K^#A<>1oQbD{`B.#_3H--4*>r&3<&uJ76J.d`VR*a1O5i;3jQeg_Xzdp)$#cdBJT(Z1^@s0`2Pb71rz-K3=;<R3kv=J2@(6<3I_EF5eV%J1^@E>^9lX>5Bv`M@#_ft{0j^B1@{2_3j+lJ`Tq0*`~M900RI9D1N`&{1ONg52.GQL{R#g8{r&v^`2h|4{s0631q%iH1^EjA4fy~L{Q~.5_y_;{1_TKX2Lk-`3jYNB4fg~9{Qdj@1OEI83-k2=1OWmA2LS*L{RIW{4gmQ5.E(h+^#kn&{s8<31pN*L`wsF000;;9{rCU~{`>+41O@~N3IhZC0}J{H0|x^D1PuQK1o{UH1N;gJ0u1~F_X7kC{`Up+{ss#F00kHM_W1k&^8N+(0Qcz&2Lbl^6afAS0RaW~2M7NH^a}+L2l@^C.+6MU<`3}u00#N@`1t<w`3m#$^a1eW_WSq<0p|Gv{SEm3`Sbex0r>L$2@U@a3H#m(@cQ%z{tN#S{s0IM
2ORAS1rF}@1^xC2`2PX}^$ZIO00<xp1pe^.0|x>O^#KzR+yVOz3;zK72=oQ|`|$nu3itT;3=aJO>JRw.2I&6w1Pt}=0si^@4fzfX`~.T~3-Is>^#%t80R0F6{tx~B^#=S6`uz6({{{B@{`&k2016QN{QCF${RIXC1o{I0>k9=8{rmv{1_J;5|M~>@1N!z01N`~|_5A.-`v3g&0RIIB{0R96|Nr{w{0adF{Qmt8^#=<D^8o<>`w9a8`vm+9`2Yb51@!gv5%&WV2Mh!S{RZs!0RjR40sI2`>IwY^4F3WB0sH#|{rdU>3<3560R0FA009XK|Nj92`}y_+015;6{Qm6m{|Ey90Q&+K^alC;_x}F>`~.35_Wtw!2>lTU5cc#8`UwsM@%9P!>>2<52.GQJ2Kp2G5BmuW5&;J22muEB_VWYz2kiv(0|g2N`Thg.{r>#}.Fs+}`UC(20s#2)_x=+D2>0a`1N!&}`3ng37xMrF1OWsM_yYC-1^E304+{nk_YMRP2nZGt0}B8I4DbH<8ubMB`T+;}2LS*E5CH)L6A=&s1_uEJ2LB2D{_y(&{}2cQ`w9mO3km!E1_1&41p3.s{`3O`|Ni&_1^NN_3jzQ8_W%9`00jgU`2+#q@(T(D_y76;0|NdE_4)qm90B(V2>SN{00#a3{Qdj_0Q~|H0SWy1`UC;}2n7H8{sI8}{0syG4gUV{1OW*B0to)|`S|.@`~m;@3-R>=4gv=R`Stz!2KNH_4h;qJ{}luf`v(g83kmxJ1NH;%4hshY{|N;62lfO0{`(LH00;pT0RH^}1O5m80Q~#>.gsV-{RjL5_6+z5`}zkD3i0;u00Hm*`Ue!}8}9)A015*G.g{$=1or^=5)A<c0TB892@3xI5f1|y66f*)5&QK9{0av92>lEV1qB%X104|g2.+iO2mlG@0S^ig0SNvE^aTe01OET+3j6o`4F&rZ5)uIN=J^E;@AU`*3+oO16cQ2<|0Ej$&HDQQ.&9eN5&IJl.*|0x
0Sx^H{{RR90Qv{{>IC=.8wd3G1qTfA2.758`uYy`2mSs85APKI81DB29T5}*00IUC{SEo@0`&d=_X+d}`|1q@_V)<_3i%EE0R#&U|Ni^@2KE92`uz$D00R2}0tNr.1pM&)0rLU~{s8~_0sj93^8^9p{sQ|41qlBK`~3&`3<V1C4FUcE0~HGr_W$<u0}J=m5&Q1.3j+T7`Ro-51q28O6AcFe0tNmD00;5-2ju_p4F(tw0sQp_`~>X(1n>g_00jpI^7$4C2n6~50S6K21OfU63IG8A{ss>U6#@|R0Pz6-_yrFL`3L*({0Q{e6bkDI1Mvy.@%IxC`VRm82N.DP^8yO(`~e2>1Mmy+{Q46F{RHt5`}yhi0Qw6C`vDLJ^#2|S9~18U1{o0u1^xr~0s!<2_YMIB3iJm20rm.G.+FGL^!*L$_zD912K52%`snu#0`mX!0QCX+4)+8E.h^q9=lS~e{QdF^0P^.%{QMF469pOn`T6ky1@H>&_WB0)0|WT@0uKug0RI661p)&4_!9I11oik23ibK>6AKR.00H#_{Q>#-2=e;>{|)c__U{S<`TGs+0r(L1_y+_92>tR43;5{s67>Z71@{900|5aO0rLL=_xcF`_Wuw24GaMI{}}.!.+Wn`6AcOk`2h<D2n7Tb2l)R8^a2VE1.&R$`w0Hd1os8`{s-s;_~iit`S$|l3ls_W1qS!;`uGU{|LOYk5B~-J`}6ny0|e.2{09mF2LJ;C>kAGE0srpz_4Enb`1A<>0s#E{{tEyE2=)^B|MUd@{Pza}|Lpw)0s;ru6Y3N3{`>I(3G)B){QCa{5)1772M6>L0R#v25B2;J`SlO~4-WnV2M6{7{`.I60sQ;->Gc8n^9%U`{`d<B|N0LI`U>.703-Yb=I0IX{PO$^`4tHd6a4-E0t*QM^%45~0qPJK00ip&3Ipm63jF;D0R8.0`wspC1NR333-TBP69onP_Y3e3{|^Ka`v(a8^#A<)|MdU`^AP~${|p5X{tXV}
0{;vE_V5n.|NQ3!@&XF.`T+az|MUIp2M+%S.*0M-5(4cE0P+h576knj{R<5a.-3gV1NZa{_3-Wc^8ES<2@M4C9s2.e4*LQ91Oxa43h@N@2nrzV1{4nc4GsMX2l5W~_zepJ1PAv7|Ni*.1sVPU2m=xX1ONdA`w9N|4g3H7{rm_5022lM4G9MV@&W$~^7r%q1o!_23LFCZ0r.65<^k>h{QLy.01^TW0Q&{_2@VGS01gBO5&sVK2mba16$=Ll77+gl5(o$P5dirL0SEN``2!6A_xu0={Qvt51`G%P0|Nj22.h!A@B$9(|Nj&O5d{$Y{tO2a_yP#_0{9LA0{#m9{Qd&~2KoU7{`.I80{{gA0{{jF_45Mw{r&_10Q>j|2m%8a0{smJ{Pgn!`UCm@`vndP>;3cs3JC)K3<CrL{`>;~.gs<${RII40u2QJ{P_h34g.AM`2Pk01NjI1|MUa-1NsK^|NII93jGKF_6Gg_^Yrff{{sU60Q~&}1M>wg`2!0H{`dX+{Q3m|0R#aD2Lt*50s#K^{s;8|00RaC^7{Y)0r.9B2l@dC{|5v6@d^z90R;jF0QCj|0s{Z||NQ#}1_2KP3I785{r~+9`Stn!0RaU22m<~D1O5OD00ja32lV&q0RjU7{`mg^0{{E<`}q9-0s{vE{saaB1^5E}2>$;H`~C#}0{8^{{Qw021qK2C`~dy~2>$;A0QUU{2KxH@`1=6_0Q&m_{Qd*~{q_a_{`vp|0R{l#1oZR-4FUZM1Ns032o3@O{Q.04`TPL}`2-99{Q&~)3jp}{1^52^3k3f83kCl65C;hb3IFx{3IX{5{QUz7`Tz<B1rPfE`26()1@{604EP2O1^@v90s{O11O@!+{s0332LA;3009L93I7TG1q%lK^#=L~{r>>.0{8s.3H<*11Ns5}`~v#`0|EpH{Qvy{2K)E_0R#FD0tNj50S5yO1O@f|{`~+2`T79=3jGWO{{0F7^alC;0|NHp4gL860RsgC{rCa|2>b{9
0|p5U_X7Xz`U>~_0{H;_4FB~50|WsB3JCiI3jg^C`2GO{1NH|8`v.F80RssI0tNpD0SX5O{Q.F30|ER40|5gI_xK72`wasE`uhR=`uz#_1qA`_2LT29`u+p^>G=5l0R;gD3Ih8A1p55!0}cS_`T_O@2.+rJ0{#085b*o-_W1+_{|g8D{sIO74EzZ6{QCd@1qBQO{`mm+_6qz2`~U<3`vm|2`}_kY`T7S32LJ;E5ds4G@cj7q`1}9.3kv@M1OW010{{N~^a%{.`Th6}5D5zj0RH|91MLF^1pNyE1PTT8{{s>Z5B>l6`T+.2{r.UJ0QUm$1{eSR`2G701OoL300R0H0S5U3{R8j{0{r;%0s#c>4Dbj800#*J{{sLD4)^~5A_@5e2.g`@2.`bp3jq5F1.2Dp0r>X*{|*KJ`v(mf{tE~G3l|6d^9KA52K5H$`VRCG{|5dI{0IdA_x<.&2nhHA1P1gE4gUK0`uGR-@A&fx`U3(C1oZIz0p0}v2L>7d4)h53`Uvgz1_byP3jqM_8Se=M5eWDH4E7Na5C`=A`xhSY|NRs22Lc5R_52G1`3VOB@CEn.^XdEa0{sv43j`Sf{R090{PzS95*qvg2.*;K0TAQ~1ois|{00vH`RfGt@$dBm4gLiD`w0LC0s;{U1rGQC{Rj&V_W}YA1o{Ei0s#gJ76ta`2@wPU{00&S0r~j}>--4`{{{H&3Iyux3Kjwc{Q.yI00#mI@dfw>{Q3b12@weg^9B+W1Md.2008p{0Q~y.{0IvO.+Nq;{qz3!2.+oK`}z3.1^x>G2LS*12n7fR^ZWz}0|5dE1^@v30R92@2.*>3`~(OQ|Na9G{s{&F_5cL<1pojV0Q>|5`~Cj<0Qwpf0Sg5C_4(xk0QUp^`3C_1@eKg|0{jL43IziJ{`dU@5CQ$=3HJT^^!o$!_yz+91OoF5`v.a22>$!}`y2KO1Plxl`VI;M_W%S21P}K31pxa6`TO|)0|WT*0S5;4{t6HY`~>>|0So>G
1_1^L><;|~{Q(9D3jh20_xl6@1^V&${rvm|_Vxt.{`&*``~CI}{0Id93jX-_`U(9G4gL8H^#lqF`33+00uliD2mk{8`~vn10s{c_2MGfE_X`FM{}1*10S^BM9rOkV1PAy30Q~+30Ri;)0R#jA`2Pk43IGB7`}+U{1N#8}@&N)3`3.c~0|fK#{r.yb3<CEL^Z5w|_x}p~{tF250RII4`~>>}0092.{tN`@^Z^6|{R;B<{RIsM68HoU2Lt;G`~Ln60RjH|0sZ^._xT6;`uYR<_xJnr2l)W.^9J<;{0jm5{Rr~u_yYU_0{{6J{sjUD|NjX80R8{`1_1r@`~dj.1ONgC3kD7E{|*8M2L}QH0t5vF>hJ#V1O5a81p@j6{RIQ}`vd|21pep@`UMC9009B}0s8.000a2}`3D94`V03C`1%0_0sHa.3kd}N2KWj73hDy.2>So{0So~G00RaS1OVy!1_Jx|2K@sH{RtBZ5A*Wk7WDxF2>tf_00asJ00;g44FKyF01E~E1^EL50RI663<d)S2.6@|{{#B_{_p.<_x}+63hn*<2M6^D5cUcO0|@aA1MUp=4*vue^Zo+w{|EpO0}dAk3;_W9{`dCt4+0JV{R9LH5CZ%J{u22J{Q(ae1rPrM1p5c-|MCI.3keAQ1ql8G0t5pV4gUZI3jYe=4)gB(@(%L.|LFz`761Jf_XGy+4-5YC`UCtA|Ns6000;a15%&WQ7Y6$K3jPTG7WoJQ4FUiL4hsPP^#c#}2@VPX0{#FC1p@^92LuK05dZ`M3IGTG0t5Q}5&`+!1qA*8_yqq71Mmd~1^)yC4FUoE1^x#B00jL01oZy}0SE~O{QUs>@do$#1p5E`2mcEU00{yE2nG8A@dpX#3JU!H2KE630RsC22lEU84F3TG1qS~82L$~G{|N8k4EO&31^@sB^V|v#{QnaF69)|g00syU{QL9)5AX5<1^^xn{r&~}=L-1u|Mw09_y`IP_WuM44E_Q4`2_vh1N{UG3ke7a
{s#a52>J~A0P73^{QwXq0rmR+1`7h%{`dU)0}1T@_3Hx$^!Wnm3=ItO^acJ60SNN^2=Dd$3;zlU_V@<.5DNhO`vCj-`Th$F^!E@701W~A01OG{_4WV&4G0bU{Qmn15C97K3-JgF{|E~j7Vr4){|p1&3hDs.6a@4D@9Yi&`uhmt0SW#J1r7=W`vU+44Cd<f0{RjN_5lL@3Ka4I3i0{`1OX2W|NapQ2m1*3`TPXo`T_R(3I7Tf1@Qs}4EhH22KNdG0tE;J0_p(y_Xh#o5%UTD{0Z>%^7IM``~3j<1Pb~E{0sc>`u_Cv4Db5)74`!F^zrod6AJkT5cB%~0tXHL`2Gb21q1*5.*#$g1OfO50R#K`1o!~~0ssj41.>9(`U4dK0qynz{tN}r5BCc62nYWP5B&Q32mb@-0|5U20t5f^_4Ebr0Pp7a8TbVW2>K2B`3M0N5c>!R1^D*#{s<2U`U.FB4fhMt`2qY2|N8#*{u>AQ0rUq31^oB>0{aXJ0P_R<^86X<0rUv~00aI55Apy0.fL`q{PqO%0{;FC0RIRM2lDs({`mz32L1)~00#dH2>|s5{`vv^2.Y2B_xlS6_W=0T{R#gF2.Ff{{Q(FA{0IX92Lb;500IL0`T6_%1N;fn`RV!p1PJu{|NHs``~e5>0|f)|1q1K@^7;7v3;6d32mJv9{P+O.8U_6e0|EF31@Zp.2nGQJ{s#j9`2*{>^#lC}3jX{90QLU`0|p5F1Ofa21qc%V0{8a>1_cGv{_*$$1^)8{@b&`v1_AsI1O*rM2LJf@1NHa@3G@B@3iAU0`t<tz7!CRg>IC@(1M&a_{s8;^{|pKV@&5wi`u+q02muHO{ssL84+IMX1^)~E3=IPS4h8)B1quhu|NHy^3i$X0;PwRl{Rad40SpiX0|N>A1NQae2Ko992l@j5^8)w-;0F8~1N;F12Lb^M.*<AC0ulQJ`3ef|00aOD0|y8I`u+(51p5jF2=)sG0Rs#70{;d400;^3{S5&D{ssZ~
^#BC`0SElx00Id30toyC2l)Z$2M!1X1`PcT0RjF5`2G9-5da1R{{R9D`u+y|`VR&L0t5>N`vCd^{{{#B>;wD;4gLlA0sIR90|NpJ`}z6(0}KoH`~v#>{{Q&=`3C+01PT8a0RaF10tW;M`~.5_`vCv~3Hky8^9KI>.EUl%2.zuI00ROF{{;;9{R#g53<dTL`~my{{`Uj~3ikyA1o#362mJv8{`vj^_yPa|1p@~N0sjpH0Q(04@c;t;00;&K{|x^N1qJu_{sj2@{|5*I`v.RI1P1>D^8W(%{PzI@0TBcQ1^xj8`U3w52N3xJ4FUf6{RR5.{r&j>0sr>``w9L40R{E_^X~-y00!|12>l8E{{a610}1%}00{{I0tNgG2@C`U1q})g0s;^N0RaB}0R#gG2KoW_3JV1R0uBWN{ss;I0R#s80t^2P2L%59_yGX!2m1p5{`>j|0t5a30|y5J_zVOB00j94{{#v80R;*6@dFS22muWO{`.94{{ss31qKK9`v(O10s#OK{{IF6_6Y|65d0AY2nYK62K@X42Lt#A1OWB*`uqU;4+jVO`~Lm|`T_s``~wIC`w0mJ2L1f~1^fgE{|f*N1^NsE1OoK~|Nr&)_yhh0`S<(&^#=X{2>t8@1q=892Lu5D|NaE~`wII90tfs4`~Cn0`u+3z@&Fs`1_J;A0`~p<{QwIN{s8_0{Q&s@0|5F31LXez|MUje00sX71p)s61_$;9{rCb6{r~_3|M~;=0{`~v2LT8M0RRU93jYE6.FRr03;p{60tNs7{Qm&={s`~*0}1a10RIC91_k^A1pEL30tE#81OEd51N{E}0R{y90{Z.82Koc|0R-s*-~s~%2Kos01pWgC0R{Z|0r>+D5&QoG1N8|42mKEQ00;T{4fp!~{{RFD0|^EL1Ood2`wI2<{PzU~5)S&_3<nAK1pf>G`Sk+`0sRH<{0Id8{R0FV1rPcF00IUB3H<>A1_kQ!4FdiQ{r&*`1P%E00`=|&`}qj=_WcJ0
0`>y&00aOF`vUv{{0sRB2.YfT0{Za<0|W#A`3VUU{tf^B3IYoQ2>1aG1pox}0{#X70S5x)1o8g|=lARk<^u)*`~V*g4g>x91qKBJ1NjCE0|^oX^92D01OWm51_cQf5(51L1NsF5`~3X}1p^2D0s0N<2Kxj9{RIQ%0SpHP4FvuK3<3WD2m}H5`vLs`5(fS+{T~Pg`S|}5-Tw&u0sImJ`UUsr_XPnP`SlbR_!Z~<><Rbz_5$(w=>Q4>Is*X&0Qmj>2>=KN3JL!98}|<g1@{T>.)V1D_~{q}1N`|12nPfT{`Ub5>i+fm{_X(={Q(5~0{Hy>_yr0E`~(RD4F&T5^AP$G_W}.B{|5;M0ssO41_T5U`~e34`vL>{0RIOB{{9C33i<{3{{a5{2.7lM>-+l$0|);D`}Y3-`S=I=^#lq2`2YY13Hbg3{`~p|0|@&60{R2_{sH|6`33<30{Z^*2LtsC1p@2;_51b%3JUrG0`&n0{r>g{`~d+33k3fO1OEyK0s#X31O^2M{ssj1`27M13<~xK_X`OA2K@H>{rU.3015#41pp5E{Q&*;`~43B{R9UJ{`U0r1_tv52mt^81_ba30ssdL1^xy2;|u%~_XhU=`u_I$^ZWwr`T+U#^9Anq0{j2~0rUG3>IDD({P_a&0t5m72Luc84*vK6`T+v`2>A^24Ez8F4C)05{Q(yU`}_p|1^){E3;YHJ2L}uP_z4681pWF51_t~9{sI601Oxm62lfR01M~|1{rLv-^8xws^alhB^8N.<2mb^60Q>.A@e=zL1oQ.3@B9Gl0sa;C{sR601oHg*`v(3C0{RI40{r~%{r~~~_x<hz{s!#^{09C1^Y{$*1Oxg8{RjL6{QCL${q+0x2mbl~0Q>#|_zDFJ0Q39&{Q&{~1_b{D{|NyF015&G5C{JU0QCa_0rCI{0R;a5`vdkD2mJ;6{rn01_yG9`0QLj}{Q=.w_5T6>5C91J`wRpA{{{gA1N!~~0s8;}@%a7p1^);71`YiI
0{;sA{`&|8`~Cj~`Ud#(`~m$32LJd51M~d~4hi@L_x=71_yz<B{`nI2`W5pB3;yv2{Qd$H{{#FF0RaFC4HN$G{{#8{0s#j80uBEJ{0IRN|NH^{3-|i@0Qd$9{{Qm^0`dL*0|NFA{tX5a`u_X}{{IE_@&E)3{|o^F5AYEV3jzZa3jg!w|M~.80uB56_WbPy5&!c5{sQ~>02KP.8vOP6{{#2@^8xnn5B3BB2ng}%{Q(351oZCz_xcL|1po;M1OWf~6$J|a1p^2K5Bd%I`~ms+_4o}4^8@+z1oiqE{{!(10{H_8`~2|}1p)!{{QvX-2m=cD8S4K2|M>g@4gCcS0O<q!3i9v-1^Wc~{QLy^{`>w3|NaL12nYN700;f>^z-`.3I+iM^aTb6_xS()6#fzV^#~IG1^n.E_YM0B_4*MI0sQp^`wRj21p)~D3j_562>1;15EcCZ^ziuq{{{R46Y2Z!1O*23{1*iM=KTo<{0sO5{}uoW5CsVO{SguY4*vl03Ht5w0tN~6_yGe3==%Bo4+ah$2m%8D2L%h-{0{pM0{`y-{`=_%1N;X2`2hk3`S|+%2.GD{0Q~_72>bQ_4fzZA1OWjE`v&$6{rm_61qJ>5`2Y6=0R8{!_4oh>_y7d|0s;E.^Yj1y69e}G0|4~x1NR2~|MmJL2LK2J3;Fx|_yQIL0RagK^Zow}1_TNO3jGE0`}GR@1P1y3_XY|61qKNW2@v}60R{mA{|E{D|Ml|&2LlfO0sRU73jF@^0r>a&1^WpB{_z0*0RsmG_yz<80sIL9{`dP2`2qa|^$Yj;`~Ch05&i=82nGEB`~.UF3<v-P0{;a7{__Lq_5}L)0}u=b`UV6300;i~`TYY4`2PJ82loH`_5Anu_YMIB^!X731ork04+Q)W0|^551q2231`rb)`Tp|x{Rtua0rUU_`3waM0|xm55D^LW5d{JG_woAn5d#1g`vV8}2l)Z<`uPS700IL8_WuD50sZ^>`tcF|{__D1`u6_*|M~6-
2KfX377Gdq1OEgF4E6{70RZ{|{`U|D1_lEF2>JmE3j+fB1qcTE2Kxa000IL0{Qdm{^#cJ12m$~C2n7iB{PY9.{1E>E`~3F+{Rso}0S5d53;FsG1o#R23HSg080q>21PcE72mAg8_x%a|3H=cN@%sk.0R8v>0p<e(0sjc;5&ixH{P6kz`uF<x1nmU|4EhZD0SNl_@BbAT1pEB}00IO33IF{E`3.pH3;g^6`1}U%`1$+-0s#L4|Lyz*00REz3IYcJ1N{i^`~.XA`ULU)^9b.-{`dj}`u_v=0{{I5`u_L<`uF<w{rdU^0{r^<`TPF&{sIXQ|M>$0`Tza;3I6^7_x=F_0r3X|1^)!.1O@&A0{`>{0sR64_z3y(`~(CC1_A;M`vU<3`~vF+{s;>J1O5R5-v0;!`2Ye90R#R5{{8y.`~&^{1pD~`1qA>63iSp10R93600#d21P1>6{rLLz{|gEP1qKEM0r~(50Sy26`~L+1`v&|900a#N{{aF668{he0sHy}1p*HY5e)_e3k(AZ1q1#81o{391p5U61^EIB`T`971_b*6`UCy~1O5dE{PzR~0|@*E5d;eL3IPQA`33q400;d3{{#5{1LOPv1pxN%{Q>s~0QUCy{rLU~1^pcc{`&m>^aB3+-3kNz|MdI|`up<$_xkh%`3e92{|Eg93<3uI3kLP|_WJ$(0sHp@01O8I`vdYA0tx#F{QCj^1N#8@`uhJ00{Z^~2n7QE4Eg{1{`>.H`~U+51pWE|{0jU3@(cwC3<C@T^#}z81_uQB0tx-}`|JP+{0R;R^!^3}|N8w2{0ay80RjU50SW>C2>J!}{`d.C2>Sa1^!fSz3Hk^E`SJDn3j78I^%VXB@CE`D1ONB}1_S{12ml8D0sZ.53H=ZB0t@!_^7ab(4G04P0qX|<1p)^C1ONv3.g0x4{|fl|1qk~P{{R2{`4a#C0|fsC{{I330R#d3{rLg`2I~9`2Mz`C0|W*A`UC.21OyBN`U3y=1p(at_4on&
=KuEQ1Nr_00Q>><00jR5{r>y=4Dt@{0{i*>`TYqC0{Hm_0to>0`2zh1.*aS%1@aF0^#ud;4j1<R1_TuW>FNgn|M~+15CH-J69E751Pcra1ql!S`Udj_1_uT88UO()=JW;&00aaA`TGL~0|)~H_y5-^`~w342nPxc00amL0Ph6;2mtmI2M7iL_v`!w{P_3~01Ed31qcKE4g&-G{sH~}1NZ*``TYU{2L%HB1_=QH`~U+00t^8G1@{R50|5pB0QULr{`vtG`2-F8{QeIB{`dd*{rvj__yPF^{{sL1{rdp}0{Z|6{r.95_5la}_z(RJ`3vy<0qgw>2l@f`_X7s@3jYA@0{{#U1^x{C{|*lO{{i>~4gvHD0sRpK2.zoJ5dQuG`}+a^2L=8R3IqT91_lQC_yhs{{t5s80QLe05d8fL`vVRE7x.uG^aKY51P2EC4Eg~400<BD`2qO(1NZ.91_TTh`w9C51q%EM0|5m6=lu%p0sa2^`SuL{{{#d70Q&+3|Mc(u1^fE.`2GYI{Q3C%`vM36^9Th4`w9XQ1`GcO00a&R1^5C2{sjI20qp|`{RjL0{s{f~0{sL1{`dp>`3mj&`vdC*2>|;23;GQ3{Qw341pNF03IO&2{PYC>2lW{P_yYL;^8ot<0{#I701o#B2.PED{R;d32Ljpq_x$-6{R{yE2Kw{@3hn*={s9K~|N8m={{Z;<`}zS10tWf@{sj900RH_4@%#Pt{Q3w7008|10|5v0`S||^1O5>S`3DF6`~U&@{rw3300sU01O)o}{`~|12mb^I0QvhL{0a94{r~;`3i$i}009c;00Q~-_x<_u1pW^900I8_0tEs2`~Ct1>GuHk1^fpC0|WyD1_1#30{a010|56000;gB4gv@H{{sC100IdE{rCO;{sQ~}{{#vK{rd#~2mtpD0R{j3{tE#G`40W^{sR>N0|)*H2Lt&02Lt#51p)N^1px^K0Ra941p)W@1PuE9{`vL)1_Jv6`ST3|`}+j{5d#Va
0{9610R{#A3<3cP6a).a0}1u{_V@+>|Ns93`~(H}_VxVs4GR3}2L<=)0sRFO0QnRH1PcuQ>;nS._4x$^>I(P%5eWPS0s`{;`}h9){1g5M_W}U+0{;a52mJ#61_S;F2=fI40|5g94F~J>|Lq9.^7{q^0}2HG{RRdC2KWF50|Eg84fqQG3HAZ`|MUX{1O)Q=`v>&~00ja90S65J`~m~|1OWa30Q&s_`TF+<0}K8E_WJ_.5(WYQ3I7QG_V@_<2mbx^3H${K`xXKM|Nr~~.*jYq68ifJ{`>p$4)ps4_7L(0`V$Tk`~dy``}+6k1`GT83JvE64GR(9`WF2I<n9&}3>yyg`sf4&5CanW2mJ{EzW(|K`V;p601);6^c(;9=nD(;3;h2D5dHW9{P6bx1O5RB<oN*y`}+C|2mu5I`uhLq`v2hZ{QU(50QmX+{|Nj1+yeg!`uhR^2mSv20s{E`01W{U2LAf=1Oog00sr>;{RapJ0s#gB|M>p>2>JH~2mSp0{S5v4{qzR<3HkT~8UFkC2mAr}{rm*`1Ofm61q1&I{Qva.1OOEU0sa907yJJA`vm<4{t5c|0RaX7`uPC=6Zi}Z^aKI.`Tzt21qc5D|NH~~`vC(5{ssC6_z3g^`uzR@1_K5G{{H~@0RIa7{rUO@`U3U__x}70_5lY11O@{1^a1<@1@#H~_yhj`_W}X``u+z0{sjI50sQ#__WJt+00RXE`S<zq{Q3d&_WA(-1p5381qlHF2K)j52J-s@{`~j_^#cG4{_6P&`u_v.4FU%G0ssm6_yYU>`Udt60TB@T1NZ&|_WJto3jPrK0tpEL0QLz42>ks600r+53;YH52nGE1`v3s^^9Bb9{`Un0_zD90_zwjD4F3re|M~*|_5A+*_Y.*R01Er=0Q(320r~{>`~&~;^#%VA{Rr>`|M>m_+x7tT^9BU{00I610RsdB{QUg=0s##T3IzWD`27Lx1NZ.32><&1_Wu6-0sRCL1_TNH4h8}G`Ue000{R8~
0tNa3.D78v1^E99^!Et`{s{sM{r~v<`1t+<01W*L3IqN9000F91pEgC1osU5_5b$w{r1=l2mJg52>$*1{0IXH{{Qy^_XGX}{Qdm!_wEe.2m1;F1PKH8_6G.2009F70ss66{RIK}`2+w72mA!|_yYR@2>S>L`~Lj}>I3}n@do_.`vL|0{`mt0{`~*;0RH*@0RjC02L1y20sH^.{q_F{`Sk()0|x{7`T-0C0R!>(0|)~9_yPk1`Um^~`33j%|NjaF0saLE1^xU400#g72.zlO{Qdm{1^NN.0s{{O{RjX80sa341o#313;h8D1N{5|1O5a20sH#_1qT5E{s9340S5T^`2h<H`U3zJ0{Z*@3iT2J0{#X5{Q39<1^xl`^$7X.0QLC)`3VdE`~46G0Qda}`vL(9{{#F5{s8&>`u_X{00;X600H;.`~3z3`~e0B0R{N~0|5601^Wj52mb){2mS;70|fX200;r@{rdv<0s8;`0s8mz00H>{{SX2J{{I8*1P1~E8T<_!`34XB84CRg`~wdC_5S|){`dd}_3;Gx00jpI4f*s00P^<${1o#501gNW5&rrG2>0<G`sn))_5B(H`vCj>_yPY1`}6(;_3{1w`}qU`0s9FB{|5;L3-|c`^9T+C{{#vI00{yC1M>d@^#u|K1M>&`0QLOv`2zS10RI2+0TA~G`UeRD5Bc^2@(}j`0`~Fx1N;R7{0<EQ3j6y22>tl{3J3%G=M4u41OEsR1p)~S{}25D1^)*J1p)>H1O)y91PlcH2M+lJ3I6>A0tWyB0Qe3B{r>F<0tpTd{sjW`^8ft<0R#aF3JD4a0|xu^1Mmj`0t5m6{qX<){tW*E_5k<=AqfZ}`UCj>_WS|`_x%bJ^z;S!5dr=B1or>.-}d_x>k9q*1ON5&5B~!d|N8s^DGw.g3j*#15%Kj8{Q&p{1_$*3`tkMs_5b<%00H^>`t1WS_yPa`_X!OE>;C}{{RkA|009L8{QCp={`3v_`w9UF1_bs81qB2D
3;YK34GH-8{s;aA0SWpB0R{yC{0Rj6{r~>^0}KED_y_*}0t)^G1^E5._W=Uy`uqF)2>$s90RRF2{sIXC{R#g2@&EYo0rm+21Ni|40sr{.1^fO62L}NL0S5mF_xl0({P+h80sr|0`TPF;4fXj12><K>3H1H|{{#m90{{dG0tN8>_z467^#J.v_xBJ4{q^|@0s#aB1_lBL_!9yH@Ba=10{!;.1N;050R!;<_y6|^`3wjD2LA*G2LA>74hRGU2>=QF0R9XK0R;&E1_=iO1Oop51PB2E`}qI~{P+3={RapG{r~&*1nmO}0{s#I`27I_^91(+@d*3.>HY~81Ood0_Wu0~0{r{-_XGt4`2-XN{sROA<O~4w0|E{S0|Nc}2m%EN0r~y}4gd@I1q1&4000Q|_4@+<{sQ{}`2_s@_y+(0^92wE0QUO_{{Z&_^85.z0`&g.-T(mc2<!;={{aQ}{0jdK_W%I~3I`De^#2JN4ix<T`}GA14Fmc6`uhm`{__0;=L6IC1pfpJ2nYw>{Q&w2`3Uv`1q=fO2@m%O_5ub52Kx6D1N{C0_yhy^4gCTD^#}g$`u73>{0Rp8`~.gH_y+X^1N{m80|EgE`vL{@^!@._2m$x|{Q.611^xa3|NHv*{s8+20|*A~1pNL90tW&G1PKHJ1Ox@}^z!=#{s8.N1N;900|5;J{rdg+0|5mE0`&#~`U3;&0t5Q({S5a8{Q(O70s8.7`1$|;>;M7<{saR3{R0300s;gB{{9p8{saL4{`Um!{s#gK{R9I4{|N~O0|x=`{PFn;0|EvP^#J|.00jjA1`7WG0s#U9{{;F4@Aw1v{{aX41^)s4|Nr^^{r~p>{{9FN>;.q&|NHy~2nquS{Qd.A0t5K}{Q(RA0{{U83i$;32K(.02K)Z|3HJg52Nena_WcPD`T+m-^#BR}^XLKs|NQ;}2lw&~00;m20R9CF`TPR`6#@eY{RRI9.fe1d{`dn9_W1b*0s{>C0{8$01qJf=0Qd9__V)n-
{sj2.{rd*|00i{_{{09I1Ofl`0{j2|1OWN|{rmy`2nPiH.EC`z{P6|(0R9C61PT8B1q$#D3IzfI1^@yA3kCoG>I4M>1NQ*@`u_d-1N`{~0Qma^`~3e10Ra031PJ^G{`~p|2MGiG2mJmA1Oo#6_5=Y83-|sF{`UI(2Kx;A0s;mG`}h6@.+OV80tg5N0s`>;4E_ZQ4gm-M4gv-J_4fb*4FdWC_5Tb6`~(36_6+.4{{sgI0uBiB|NaF03H|y7{{8*|008^|0|yHP0RRg9|M&I*00ssF@C60^`}hC!`~&&*{Qmt42Lk5(|NQ(00Rj#L`wadB2>|^F7X$$W{Q3q3009LE0SW^2{{7GV1rPlH1p)y40R9950RjgF{`m(8{{ss45BdJ`5C8QK00H<04gUH77yAJL`t$%7009FD3jh5U`u+F{`S<t&2L$f}2L=NE_yqnR68-rA`1}O~{rLI^{SE*3{`dv;3H=BF0SNf<{SpHN2>$;2{PqL$4Ep&E4*c}{4)g;2{r.OE`1k|+{`&^}3Htj30Q>.8@csP)1_A*41`PZ90|Nc-0P_b20ssH_|Mv(32m}52{|N#83k(4P`uqX@1_A{71q1v84f+580{{#M1N{vF0{;I700j;8^a%X@=LZA@`T`9N3I_-Q{Qwj01pNXE4gmfA0u2TT_5l9>`Ue#B{`vp>0Rjc{.EeY&{RaU20R;vF_5||z0S5g44FB}}0R92)0RR070tyQC0t@*70t@;O1pfRI`uqeI_4D-x`vL+3@b(A=^92bT2LJy52.6)~0S5*F`TGI_{R9yO1OEB.2.zT2>jVb<^bZ8~4F~-G|L^(+4f^#01Ofp21p)u({rv;~4-5tS`wj{F{0#^G`~d$4{|EgB3j72G`uh0x3jhK5>jC-@1ndL#`~Cv+`U3s)0|*QH^8pS72nPEL@Cya@-Twsq0Ri^<2=Mp<`v3w0`TX(w2>bs81n&I*`33_10Qvg@0}KHF2L$;70q_O^0s8mo0SEa22LlBB
0{#m50Q&+9`S%9*0Q>;k{`ma#0Rs5}0`w60{RH~}@&5t)^Y;D${{s930sQ*=`}_t41os#K2m1N_{`Ug+@%;P-{Qmt1_6G|72L$y2{`Lw00sZp;{{sL44gdZG1^NK{4FCEL{`>>>1po&O0r~Oh0R-v_1o{aB{{{a41Niy|`}hL{0|)>90sQ{.{{R361^5p80|Nv00`&#_{sZ{`{Q&y|`2_*{2LSo}|M&z2_x=0;0R{X43;F{E^Zxw(4D|{I0sjI30|XEY{rUh12K^QM0sadA1pxvE0R;aD_zeL9|M&L*`veON`wIW|_W$n$0s#jC_V@_.{s9RD`2_g=009B@0Qvv=|M33#1_J>0@AV1(3;_xP74ilI3h(~+3H|~81q}NL67dQU{sr&;_w@Y%{s;j6@cjf9`T_e7{{8*`{{8d{{QL3@{P!LQ1pEI5{tN&F{|yBO0{;l`{r.L81`YrG{`>6!5Cr-Y{R0B}`}Ftx4g2^8@dg6|0QvR_`2q(A0{{gR{s#*J0RsjB0{;aB00RT_1pNp7{`da{|N8_50`dI={s!<14*3EN0R;92`4avE`2hC*`UMC30Sx*70QCO=2kimz0{;UF0RIsI_5KC@.+Fb13;hNN3H|&H`~(6H5(gLh1Of~H2.zZG`u_U={r~|C2L}ZL0|E*E_y7h4^#SJw0}2%Q4f_lC2K){G{{{aF00;X71po#30sI8}1P1l~0|f;D2l)O77xo7E4*2^9{Q(RJ2K@aA1NQt54f^r*1PA*60Rag72>kv82Lu2C`}hVD0saL0`34987y<te{Qd#~{`~z5{0;#G0|x)`0SE~F0RRQ~6$k(R2L=@Q00sU7_W=Y1>i_--00#*D0{#8*0s8>{{Qm&^{Q.vN{sjvE0ssC1.*94%`t}9.0|x#90|5pM0|Ep9^9tzv1PT2800j8`0s#O91qk~8{sj2`1qc8M1Mvg`_5l0p000040SW~H3j+K60r&s>{QC$G1O@~A0txm5{QmX%{R0662L=57
`U.F2`T_j@0{r|60t5O10R8~<1pNH}_xu9}1qBWX00jL20|y5B`u_U-2LbyA`TG9.{PG6*`w;yF_5J$&2MYKE2MPZK{Qvg-1^fU40uB8I^9khv0|N#F{|5j84FU)L<O2-`0sIE`1ON&B`2O.v5CRwt1^NI41or{{0{-^|{{a2^1rPiL`1|k&00RL60`2$S`T+(9{tEj51^Ws9`~Us}0R{u~1pfLQ2leL=`vLs>{ss;M^!oz-.E3}#3;+cH`~Cv_1OfR0`vL$04g>BM00jH_0s{Z<0sQ<61qA;G{|gHR`u_U`00sa5009FA0{Q+7{`Lj@@CF793i|={_51n&^ZfJz00sH(@&5w;`v.vN0Rs8.`S=9.5d!=J`2qj=_yGX=`~U.A{`v+B1^@U4{QUw3{{sR22mb!~`2zk0@&*9#^92nD|NaN{1Ooy71qc275Cs462m%851pWgC_x=R*0R;o)0R8y~3Hk~H{sII8=K=i%5C!@E00IB|{s00A0tf;C^#TO|`uz3@0{sE@1_J*3{R0aE0{#F8{R#*E`}hU`{{H.D{`&#|1OW#63;qiH1_Ax{2mt~H3ity3{R02(`~3U`1_S{E`veLB<O=--2mk;1`u_(11pfs6{{#aD1OER1{{{UA1O5N*0sjI90RRsD0s;F001N!_0{Z|22L1gB`vwC95BdJ^`0x4v0|W=}1qJ~G0{-p({{sH(00aI53<v=O0sr&<0Q~;<{RROA3+w**4FdoL{t5m2`uhR_{|E;F0|@*50s#692LuWN1pNUC1qKBF0R;dJ5diG`0SEQ_0SE&9{PzR}1p5jS`2_v-`~(O70s`+2^$!E|1_J{U2K)g3>I3xs>Iwk.`uhF=|Nim.00jC23;h)E2m$@_0{;U6000F4{R8v|3kw1O0{#B+`u*+*0{RCI1pfR8.gjoN@%#7+`SJn.^!f+`2.+r9`w9f{`TrFE@csq}0{spP2igq>0`B<.{0<fh^YjGy59<d30s{vD2lfW}0RZ^)
`S%O~3IOyA0VDzP@8$da{`>w1@emXS1oHs*2L=NF1pNX5`vv{-4GH}R1_1o~0tN*33Iq}f4+;GW{{8.41qJ&3{s99C^#J.z2M6~E01W*61N#ID0u1!{0Rja8^acb5`v(U30{jF30S*KA.gjk_{ssa3`u_j{0tNyE1O5T}|NR04`~wOH`T+.F{ssB;2L2HR`TPF){rm#~68#MZ3<~-K1q1~F{ssL71N!~{_WTb80sjL2{`mt0{{RI9`2+g^1O)^H1o#N)_4o$&`vnUE{rv(33H|~669EnV2.hu75cmQA3H$@|3;qM@2Kx#A0{{v600IRF><I$<1_J{D{s{a6{sRB~{sRX71OogA0Q&d`00ILK3=8=92K@p7{r&_0{{;XJ0uToW|Nrvp`}_q0|N8{{3IzlK3H$c-000300s-_2{rmLl0t^BJ^9u+8`u_U<.f.M>4GRJO`TYb40RsK@1pE8>`|<(<|NRL8{{aE`1_A#J2K)a1{sjg1`0@qz{0jg62LJd31pxj71_1^K`V0dF{rv~~0R#jD1ONpC0sZ3X`}qI{_!b2J0sjL95(fPS0R8_10|*5F1^xX5{rm(53Iquc{s#mC0|*5C{QLv@0{Z*_2MYlJ1qA@}{r3O-1_b*6`~Ck10{{mH83X.R6Z-`J1^)pF0s#Q}1qc7`{Q&<1{0j&A`2YX~`2+.D2>Ad62m=2D_y7g~{rdU<_yYzI3IhKI|M.2#{{;d62mJZ}`~~s+0|5v3{`eFE`vCt01L*k)@d^0-{`&.D3ikO91^f611_b8|{st8Q_5lq6{S6QS{Qm&|`}YJ50{#XK{RH^`_Xhy`2>t*H.(`E72MPZK1Of!^_x%P71@`;~{Qvv-_y7X}=k^5t{_p(!0P*_-`U3z70{j320Qva=`~C<31ql51`~mp_0SE&J`4A8H@B;w.1^@&M;SB-{`~&*|`vL<11OEU51oZU`{s9C32L%BG_WS.>4EzWH0s{U5{{r~r1@Q6v{QLh10|W>I{`~|3
{`Ug{2mbyA_WlC<`~(H@0{!**2nhTN0}2NQ_5%h4694}R=.D4;1O)m90R{dA1_A;C0sis<{sjI61^fXG{{Q&=|NQ;.1P25G`ve2|3HbT|0|5FC{sjE_`~vR){`>^|`vm_C_XPt2_V@q>0s8|81_JyF4gC22{rm.44)Fo~0R#mH{`dO*2LAs74hIYV{QCd~`uYL;00I34{Q~>-|NH|22>b;C`~v&~^zHT!`~&*}3Ht#B3j_KH`2Y6^2mcBU{s!*&`}+m<01xc^_Votz`2G#~^$hz0_y6+#`U>.3{s8.30{{B|_Xz$51^e~_2MPW5_yh&^^!^3!0`&O$0tN;D3Ig*G{Q&<8`u+p`0{Q_9{0{v90SF2R0R{R5{sI9A00jO80{sa72Mh%E1q1~K{QCd_1ON&I{`Ld|2.YNJ0s-p;3-}HQ`33#<1Nr_3`ve623;y~E{{iv=1O*281@Zw0=Jf;n0RZ&~4Eq8D0SW^E0|x*A0R;~F3JL!E`~~|4{{jx}`TqA0{tXNU2L%N90{RO1`vLzD00{g91qt;22.YKE0|p2F00{yA1OEj3{{#W~1OWd53j7WL2K@p3<Lmta{Qd&>0Qv#``}P9|4f^&00sH*+1^@R71OWa21po^O{S65J`~4FC`~.F1`T+m&`TqC;1pEg1_yqj{2LS#61N{E~1O5m9{|5m41Off}0s!~;1Ooi~1OWW.{p<e$`~v|5{`mX.3<3NF;Q0If{{00W0tEx|0{jRT3jPe~0{s64{P__B0tfv92.hK2{Q~>}1o#C300Z_32KWU43HJ{E0|f#I{QCnB`~Lg(`uq9-1o;8|3I6~R5djhW{Q.3F2nYZM0tEs40Q&m-2KxyO{Q.01|M~Xz0Q~v^`vd~|`2+p``u6$$0`vR(1OWj82l(~)`vnIF0QLX$^!)Sv0tW#34*3ZF|M~j{{`>s.`wRpA_W=hB_5lL~`uhz22m1O11^Eg23i$>11qS>91pD>{`}_qF`~MOL`}hp_{s095|NH#@
^!o)85d8)I`UD2_|M&a+`}q6^1^)~Y2>Sj2`vnCN`2G6&`U(61{R;j82MGTF{{Q|22@ehx0sQ~{2.g{D.*<72^$Zab0tN;J1Na2`_W}0v_5%a.016Wb3kCfO^auU|{{I911^@{A2loj8{`ma-{s02{2LS>5`~dmv{rCU+{sssE`~.9C1O5E_`|%9@2K)#8|M>X.008~~@cI7<`v&~|0s`{@{rdR!^!xq}_Wuh0^92nD2.F~96ZQcD<_8c5{r&s*2L=8G3;YB9`2z^`1_%HR1^)T~`U(L7{_*_%`~m<2`1J<t.*I1&{Pq6;`1t$%0Rj5}3HSm41pV+02K)yA0RZ_7{r~^{0sIXF{R9930Ri&;8TbJT{Qw6I`~UI*0|Na600RH{0Q.XA{Q&*`0RjRL2LAm32mJ*6`~Lj|1^))|{`d0z_y7a-2m1K~0R{E^68QuA{sZ~<0Q&p|`2hX>0QUpz`~Uy~{r&y.0RaE@4FLcA`Thd``S=3<{P+a-0|Nm70s8{|1Ns8|0s8_63I6~9|NH{~`Tzq5{sICG1^E5|_xktx2mSv5|MC3-{{#g4{RII6{r&$5{Rja6{{P|w2>Aa6`3Cy&1OWf|`1b_-{|N;D`u_n12>bu{`uG72{R#pA0{;W|{{a8~{rU<50sHv@0tyHG{R;8|>i7N*00jO03;zTL`u^+t{rLe4{r&vx{{8ss1OfdA|Mm.L_XQpL0P^|y@dobyCkpxsAOHaT1po^E2m<>2`1Jk@0{ROP{r>R(2M`4G1PTQ9`ThR;1OfvK{S5j3><;w{015o-1O5RF2K4p+1^od40tE#J3jg~60|f*K_xkw${r(652.X>2`v3V3=>8D=|NRRA1pWvB2mt&G3kU%L{rUn32>t#5{QLk21p^2G`uFqy0QLX={QU<B@%{Y)4EhBE2><-}{{;jM^Z@|_{Qd<B3JC)U{{a5`1O)sD2MrDV1_BNT3;6#4`u+d|009C1{}25D1^oL4`wImD`S}P81pog43H%B5
009I81pf^E0{0I71_1*E><0q~{rC.20saC1_51t=1NHj`4hIYW{`&&@{Qn2{`TO$<{R08~0sr9w{R;m5@(u9{1pfyF0s;p72LS&G3-$y11ppHD1Oo;C^Z@|{1o{W^0tfX11qk~A{QU>{0`d#{1^x8;{`~<20R8y=.ECxz1pEm40sr*=1_JgB{s{L32>uBH`u7O}0ss2>{QUh1`~d&{000L61ON&J{Q>~~4g3rd`UM96000E!0R9020{jK}0|EX2{RIT-`3e2~{R9I82m1g70r>v;{QCa|@cj7*{RRdF{`UL|6!`=Q@&yCv2.zTE1Oo{K2MqxB0Qv(3{P+3x|Nj8~0|p5Q0P_6*4g&c70RaI3{{;B>00Im71ONy4{RRjI0|f*N0|Nj55cT>2{{8>>_7MN~2L<}){Qdd;4+8!G0{HO@00jR1{RaB|0Qv(3AO!;i`w0XD1ONW`00Rd2|NR310si{>0Rj3800#jK`vCg+00#gF3IqB4^!)$<009vK{{#u_1Ni>^_XPj|1^EI20R0B{0Rjd53j_ZG`u_R%{{-;)1OxN_0Ra032LT5R{Qv_61_S#51PTHF`vds.0Qw2|{{r~~0RI2}3;hBD3J3uU1_cQH{{H>.1.v6y3;_%Y{POnn0`~s@4FCKB1_<~4{Q(OF{rdp^0R05_{{9mE0RIN}_yGd`008s>{09I0{{9FB3jhE8`uO_;{{i_52Ke~_{{{I1|N8+6|Mvj=1pxU00sjL7`TzL@1^Wg51Oog1{rv.D1p@v20t5sN{0IFA{Q>y{1^55^`3m{{`1b|;0R9RB{{j91`w#Q``v4661O)#Q008|1`40I50s;ID00Ra10toyA0tEp41o!*<2.hE400j8_3IGNJ0tEvC2KNO6{RIg7_X7F(`vwUB1OxOB{|5gA_Xh<B1^x&L`vv$51PJ#6009F70t)^5`TPU^{0{&J1N;641_cHF0{i_3^$G<01oQa<2L%TL`uhL<|Ni#_3j_HH_51Gz2nPxE
`Ue0A`~dX*{sQ>`{s{d40{Hs~|Ni.20sR5`{QU*~`~wIH`uYm}00aI3{{i>|{0R8~2>$#900RB|1Pb^10sjdQ0{i(0^!*M80R#OB{Rj90`2G3-1NH|11N8p|0t*cJ^!57m`~mL%`1J.;2.qiS1o`~*_xu9+`t}X_`uhC`2mSg50tpTN`Th<25&!@H0t)&J000C11p)j60Qvj#{Pza{{r3d|_yO|(0Qvn3^6>fo`U&^.^7aJ*1@rs}`vwE@2JHj=`TY3(_Xhp^{s02|0Ri|100RXE`uqq7{QU<1^7sw_2>ks71^x>8{QnIF{Rsp21_=HB{{;pH3jqK7{Q3U_0t);7{t5j92>$^22n+rH|N8~`{r.CD4gL8S0{;pG3I7HU`vnO70rms|2mk^J{sjOE3IYWN{`md}0{j371M~w2{s02{2mAvR_5S<.1P=WC`}YO~0Qdg*0R{OA`UD5}0{#O81Ofd9{rv+3@&6C|{_p+<3IzHb0rmC*_5S_<2m|>81_K8M1O4{|{0Ra63GDy`0sj093H|%_1qb>81N;8}0sag10Ra660RH>||Mva_^#A|;{sZ_5`uhC|{_+I^`uh+80R{I01rG58{p=0>4+H`g`2++50|ojK|NQLy^#2F^0Ra#M0|E~Q.Dzu>1po&J015vA1ON;B1O@O12LkvN`UeK}{`>+62mb{8`Tzv@2.z)F{`>.60s#5|3k.MH{uBBL`U(XG{R0O97Y70l`~vz41@#0F1OE8^.gS3z4g3fC76||c{Q~Ox_W20_{0Ro~`2_#{{0#U31qbm6{RQ_44gCfM`v3#}`w#dD2mA!~5&!!L1OW032LS>J@%;Aw{t5aG{0Rg43-I>^{Pz3+{r~;}@&gk3`S}j~3IFr&`SbP+>+k9Z^b-E_1osC0`V0j20}K4>@dNSv{rva._WlC`0t5L7=NtX_>-Pir`vL>}{P*<(4-o.P{t5j12mAs71qKBE3<3W00|EmF{{i&.`}p|_`~md@0tWm11ONpE
`T_a$1pN630|5T_`Tzv}^8)(*6!rV.{s8<6>Ie}70r&<3{Q.5@{|fo~2K)*2{s8*;0R;H-4HN.U1NZ#.3;g{1{Q3d-0sZ;|`40OE1_tN@`~Lq4_yF|;{rvv^`uza.{{Zy>0|EK>^#BC=`uYR;2><u{0RIFP00{>D6!{JY00IdB`TF_^{QU<F1O)T{{{R35{0RF4000IM@)igG`}qd>2>Aj50sjII{0IRH01f*I2>kK`{RRC4@%i=q_6Gw6{0ImF`1}I~`ThR^3<vxI_W=I{`Tz6s1p)mC0{a2_{Rj5}1N#B`2>AL83JC=e`~n63`~Ce00q_9>_xc0+2mtv000{dH`uhzR0R{dF3;+TK^8@+-8UX_g7zF(S`3ng1`~.02{R#N_1_})S_4Wn;|Ni{.0{RF8^8f<^3jO~C|NI9M`vw6B1^fd51PAs5_xb|-{R#*M3kUuR0tE&B`~U|D_5t|_@e%&`{|5;E3Iy{J76AVF6#EPV0|g880ssaE2=M*#^a$$=1O@&0_Vn`-3HSsK`T_e91o{9600;T*`2_+20QLk31p)*G4)z8C2MPfQ_yh.01OoU3{|Eo}1OfvA{si|00|){52nYoK0RsL5{{;>G{tpKO1PBBG0|5j30Sfc|`~nRB1Oo&D{Qd.61PTZU`w9L70RRE@1Ox>B0Qv^{3jYED2Koj700RgI_W%L{0R0C60s#8^00aLB0sjUC0SN*I0|5sC_x%I`2LB5G{|N#80R0610R{yB_XhF&`vC_10ssO81_AyE3ke1T0tx^A{{I950rUU;`T_w50|Wa11qlWE2K@>I{|x&91p5yM2>}5R0}A#51OxH^2m=HJ|M><D|Nj5_1q22D1q1r~{Qm+60sjI1`vvy-^7#G%1_c5G`u_Y64fhcP`veII|NR5+0s#5}{sja7{r&3u{r&t2.CJFc2.YZF5B&}V5eEAT4)*r-`}qS9`2q0!{sZ{`68-}e`t}h3{s8&^2n6%~1O*NU0Q.LF{{#N`{Sp7`
1q=5D3j+iL1q1~H{rLqG{`>#>1OW~Q{O$+r0s80){rUg$^$!aK1M~y-0SWc`5cUB283g<a5Bu}|1orvx^ZEl62@Cx0_X_^<0|Wa94gwhk`|lF{{`vR|{QUp.`Um{-{{ajK7WN7Z2=@~K68{4C2LAy8{`vd%0{#F50tE>F_4NJ#0R;g11O@y2{R;m7`TPd%1@;F7_xk$w1PA%~0{-;|3I7NM{R0O0{Q~;{1@`&`1q%iN^a23=0t55;1OE8~01EdE{{sC03H1N~|NjaL{sRF51_cTH0R;yF{R#jI0RjU60t*ZH1OEK}{Q>y|{sR3400IU4{`LI-2>u2D00svH`}76=2>l2D2L|r<4Eh5E1N;ID^Z^131px>I2mbv82L1i`015{G{s8;{{{RO40|f;7`TGa}0tWv11OEX41quZB{sZ~{1pxd4{{{aE1ONN}@%#Pz1O*BI{0RmK`uPF<2LJy00Rj2>2m1yA0r&(50Qmd`{R0RH0ssRA0|fvD0|X2F`T+y_0|Ny4`vL|30`m$40|@;0{rw932L$^I_W|zf_XqC&1PTTO0s8L=1^ff^_6Gj~{RsmE{rUa+0{;911Of{H`v3<11N;B|1@`v._woh}0tNa4`V0L41pWpB0R{&73it{A2Kxg9{P6+@0tWZ*0Qvp@1NsEy{RjsF2m1m5`uOwr_5t(-00ROM>kR(^{{{*X0tpE81Ns63`t%h4{Qd;>{P+X&_51z!`S=6{0t@{G^8N|_2mJl@2>}HQ1{w.k@$.A*6#MxI1^ej_3I6*B7Y6zN`UVdD_xJhw@d^|E`V9vI1p^ZT^a2D3`t}P9`tAG&1NHg-@%{bq`x68V2nPxO0s{mH00IOJ`v(2-`}_n1`1RNH2.Fy7`}zp_{{;sC1qA^62k`;>`2Pd.{QV0A`UnsT0S5v8{Q.K{{{sF0{{;sF`~Uw71N{X04)p;81P220{Pg|;1N;E>0s;H{_X7g_`vd+61OojE{PPC>1pNZ|1p5l}{Qmg-{ssdA
1poa62mSf}|M~+12L1#C`vm+23;YZI2L1s0{r>g=_6P#@_5=h70|5U4`T`35{rdj-{r~&}`}hI__zL|01O5mH`wag80|^2C0{{UA`tke#`w0d50Q.31`uhF-0tW&C00I930s;X8{|o^3{`T.s{sIC9{0RO90{saD@c{qz`}zU^0R8*@0{!{@1Of>C{{R31`T_O&_y_&~1OWO11OosD0RZ~`0|NpM1oHp~`v3g<`}+d|1_Av50Q&a|1_k>F2LK8L0sH|B0|xK~2LSa3{RIpB|NZ;{><0bq0tN^I{{IF3|NZ>|{|Ec~0Q&w90rvp_`vnF3`}_X^{s{U4{{#U80tEx}{p$h(1_}xT0rCL=|NZy<_WuI`{s#s9{|F8J0s;IC1^NQ-{{RF61OOEW{rdk0`}zFn4Fv@U|NRC32mJZ^`v3g.2lWIA1_%HB`2_>`1^e^>00R33{rv(30|ojA0s;R4{{#IN{Rsa52>$r{{tWmH1px-{_5uL~^!Wn>0SNd60r>a.2Kfj4{P+O$0{!~%1_Ay7{Q&|500j5{{{8.51pogJ0|fm8|M&I(1^@j1`VRa4{|W;D_yGM0`1bnw0tyNE1OfT|1OoO8`40;D{RRy80|Es73i%2C{s99100RC04FM1e1MmF<{r&d&5d{YV`~L<C2m<y40{j012>}EH0t)>B0t@{E{{Q|41`PlN_Wk|-2L|;6^8X0|@CySK_6Ya~0uBEN5%&ZJ1quB276kwS2JZv@1PBE3_w@t=1_c5A{{i;<^ZWby68ZiI2MGfG0}A*D2k-L;@dEhn0{a913jG2K`tbGv{S^59{0jvN{|^QT0RId90`~v``1$.*3jPKF8S)7N0S^TG6$$.R|MCL#{r&p<1NQ~_1^o#L0}A^5>;d-n3;zfP1_%K33IFm40s-;=2MPY~|Mc_({P_d)`1Sb&{R{*B`~m<6`vD0I0`m*_`vLw81OWv6@caP;.E(Sx2=oFF0{8m.0s#IH0R{O7`S|<`@cIG^0Q>#*
^8Wh)`U4011O5j3`U3m_3IF~6{0I0C{ssO24fp`^0si_0|Mvh6`TYS70s-|0`ug<(_xuR>{s;j5_w@|^@cab+0{Z*<4fO>71q%ZT0SE#C3IPiQ^9BF@`2Yy`2mSo}`2+g@0SE>I2L1W^3<>}P_z3<42m1d54E_H50tE*O`2hzA0sQ_3{{8+5`2O.%0|E~C`w961`|<<&^#}v@0sQ|51pov0`2z$A{QL6>00#vC|NR6D0{r^=`26.@67>i8`}qd.`}+X`1o;C23IYfI{rvm.1^N930RR072KovO{s8;~0SWr_1N!|3|NjCD^8ft)`SAw(;{yi*0QL6+0Qd*|`2q>@{sH_30R0pO`~U|A`}_m@0R#5|008^^{Qv<7_Wl0-0{aF10{{H=1pfg64fzQP{Qm_G2m<*8{|WT~{{#L30rCa~1qJ*2{r(620sH^@`2+w2|NaK=1p@>D0sa3A1q2EG2.PHD{sH_7`uzm&1o{6C00jO4{P_3;_4xk<3jO~C`vwB}|NH.7{r>+3{P_3(3H<^70RRC40tx-}1osF3{0aF3`v3n0`Th#{_Xhw42>%22|MdR~{rvg+1_<W_0sr#.`T_g;_W=9-5&!-P00s5^{rvF<`2Pg|{P+a~@dy3.000C52m$~E`||wy2>$i`{{;E|1`GQB0RIO7`u+tD`2YX;{sI60`Tzd`{{jN*0s;I40{jL0{`d&#2.7NC_Wb$;`U(s71q1&N`S<+<|M>$1^Zft*1_u89`UeCA1Pl8I|NQ_8_yqj{0saaE00H_20r>&~3g-g.{t5*6{Qv(5{|^TK`vmv}3jP4`2Lt;A0s{N.00RUH{R9vG`vdC$1_1j45di@W^Yi`(0t5aC1^fmF`1=3@_5J<;00II40|@;J_xk.<0ssUA0R;I2_XPkE`vCm~0RR305Bd28`~LX<3iAmA|NjXO{{avF`2q$R2mSyQ00sC60}J>81q1&31OEO9|N8^^1Pc2H0Q39_3I6>4{tNK~009LF4g&oE
^7{k_3Ht^C0{sU3{QUL<0|WE}1pER9{qzC_0RadL`3e91`TO|.4gLTA0Q>_8_5<.s`~vy^`~VO72n7cG0QLL}_x||#`UU<04gvr9_!tHO_yPj.2M7EI2m<{B00II42.F{51NR2>0s;~H`Sbw^3H|~9`vLv{{{R30_w)w=0RaFE0|x;H1pWX03;^!^{P_3)0}BHC2L1pA`vU<4`}_R`1O){H0ssI20s8<10}THH1N#K^`U3z51^x{G1O@*8{|N{B0{{Q.0{!{~2L$-<{Q>;|.h5@22KD+02>JU7{QLv.4*K)@3ikvF01E{600si`1pM~-0RIUJ0Q>|93;_lF0{ig%0SEv45d91M1_TWZ1OW;A2K@&D3JvxJ2LlBG2>tdC1N!v}`vCIr_x%e2|Nj673jY26{{Zmz1pfa8|NaI73IYQ9_W$w(`Tqg^2K@y7_5%L&1PJy600I950tNg1{s008{`~z2^7{b*{Rag9{P_L.1pN8|`2zp.`Tza>00;*G00#L8`UUj-|M~&~69WeE{Rr*){r3F={P6=12LJu}2KV^`0{I9F{`CzK1ncwn_74CI`}qI>|Kt+<3IYZJ0t5yU4G0eQ`u+<B1N-~^3jXvB{q6bl@A3u%`w9gC`~nLG{tN^G0SE&400H_1_6Y(A`v(F40{r;+2nPB11NZm-6#V@H`ThF@4*>cB{0#vE{saB{2mAT>|NjC21qBE7`2Y6;`T_d>2mkm000sX53j_iB{s05=1Ox~B{|Wi``}hX^2KW0C{{0aH1@#8#|N8p*1_J&E74-lE`TGC-6$17I{r2_z2>Jm001N{E2LSQ}1qk-{^b7(85%&cK0s#d6{0a^H_y7a@`1l6.1OET|1Nrz82Lu5K`TPL_4fh87{t5vH^9lA2`S<<x_y-UR{{r(2_W}O^0r2q)0{i*-0s;H{^85q-{`v>@1pNK>`TPF^4F3uH{RH>=_WJ_.2l4s{_y_;}`2z<92nPiQ`~Ua-1Ofj92mJ>52J`{_0SN&3
{O$<=1O5#V0saI7`~.5^{RR*F`~vz4`uz6%`vL^`4gdQE0`>(02mbg30s8;|2mk>G`Uda;1p@yE4E^>30sa5~{R9O30s;F2`vdw12mST}`U43D{sQ;}^Zo+`6!ZQ3|M~j!0ssI51oHL;3IXl``~.2@{{jW^{`B(&`vwLM2m1911p5a8{{Z^^{R0030{{a40|Nj62KfE_`w0dB0}t>10|fjA0rve21p)a5{{j011_A#D`40XC`t1k*0t5L8{15^I{r>{;00Z>^@d5Jx2M7TH|N8#`1OWsJ`uG46{rUd_0sa300R8>|1PlN82>}KE{QUU<00RI00SEp12M+@Q1pfj61_b{93J.DJ2>Jm71^Dp=3-$&2{Rj5>{{RLK2=NH.`1$.(_xu763HBBU1px#B0_y.t^biga`vC<D_wEz.1ONv6|L67)2LJ!`3IGfa3=0ef3;y^D.)vTa_wfYw^#KMD1P1^K{Q3.6`uYM12L1^M2L<u_1O5X7{{8{{2L=2F^aB72{{H|4{sR8~<@yBo4FUNA1O5FC{sjU8`Udn1{sR69{s961{RaX63HJd02nF;70R{f~0Qms^1oQ;~1^x8}_4xt&`tbby|NZ#|3ibx`{{;Z}`1b|={{adR1N-*`{q*_-0s;d91_1;6^a=w5`uh3.`~.F8_5k_<4gv-V{`&y{0r>s>1qb!={0#>F3<CuM_4Eh>4+8xH{0RsB{|NjB1p)l`1^)g1{sRR60to{G1N!^^1pEX5{QLj.4*LG{_5Az;3IhNJ00aL5`2zd.|M&g<_5B0<0RayB0Q>j)`~v;^0RZv._yYU{0tEc~1^NW^`Vt5M_W%6+1o{X901fyB>Fxsr_y-6Q`~C(30sRdA4*T}}{r~+11OEI72m=WR@&Wkz2M7rO0R;g81ONm21Oo{J`~w662.z24{rdg@|NH>@0SyEa00a610s#C12J{FF1_bZ;{P+6|2n7ZP2ml2H0RjN.00RI50tEp600#u{1_KBC|NrOy3IzNF
1O5U80RamH0|oy4`~D04_W%I@{{rj>4gClL00jsE{{;a01r7)M0t5mA2L=E01pW*H{|5^8_W}R>`vC>|`1l9|3H${B0RsUA{QLp}`~&{^3=Z`P0qpqy`~Cj^0r3P21@{R2`T7F;{t5pE{|OBO|M.2_0}A~D1N;IA2M6`{_x=3+^8NDt{{#sA1^f940R#RG1@#5`0RI693jqQD1qAX3^Z)V!2L%KO`U.FC1oQ;{{r&&{`~.RD|NQ*@2M6^1{qq0-{sjgC{{#UA^aTF+00IE{{|5K-0Qdp<`~>~@3;zuJ{sHg%{{jO72KEC01.&a+`v&*.^!x+{0tW)``3VH@4FLfH3;qBM{`~R%3Hk*A2>}QC`~m<30ssH{1pW*F0Q~<32LuEH5(@.l3;6;E1@{930|fi{{{;gF2m<~G2KoE^2LuHI000UG1OEI3`~&~|^!)__1qBHE0R;f|1pfZ~00091{sRd61OoyA0{#d90{i^>00smG2mu8B2mJ&A1O5U61OxyH2LJyC0{jN_.f.A-0s{g4{{#L20t5L0|Mv+3{s8_A3-AN{`vLd_^#J(){R9E#{ssW;2nYiM5CsJR0{Q;|2>Jp72>%KJ{|5N|{{#E~1N;dB1poa52L}xQ4hjbi2K@UA1N{F53<U!F00#g32>Aj50sjB.3;YE500IjE1^fU4`v3y|_WlL`0|f>F`Tzp>0ssR5000E}0saL0{RaH~0r.912L}A{0RsU63jzZC1^WgE2L1#A0|x#F0si|3{s9H}`vCd*0R#N|{Q.6B{sQ~{0s{pD0s{UB5#S3E_v`Ej<lhV%1{n=K0p#)T_xBP4J|OTa>jeS+0|o^E1~~aA^a>LC`0p0>66^^8A1ELe`T-O3@AVJv5ew.~1N!(K@b)3y@8=Tb`4avC{UjL-8tnS}0qfxc.hO.D7xfnP-s=eJ0SEOC6Ab#(_!1p3BlQI<7U<{s0r>R_9P{n.@cRuD3o!TR2ln>|2`B>Y.F!)E8t3d61_}P^3Gep-
5d-z(7z8}^C;kTv3OMcl@9_W-.eX;p.fD1w5at8a_Y5Ze{POn=`S1K1=;syT0`3~.2mKi}01OQD2k0s31P}2D9p4-m1Oo#G1@09H_Wb.->J#e(;OO%P+xrq22l)XK^#c(94(J~U036{B3Go;Q@z@dZ2KxFC@7Vnj5ESnb*7O.x8}|eS9r5%8`{x!7=qU6K0rm.G<rEj=7VjMY0}}H6``0Yn{_^w*@AU;3GV$R67Wo1u.+Nnw_#ONZ5)<;}5B2~F*8B(G4Gj7f`1arD0rvg`8Q=u>105IX1{CZC<Nojz5BnV.3jYlc3JK!|^85eo4+7;3>FNUl=l&M<@&xcM1kMEp^8p|6*$3+F`~nH)@eBJID*_wN1P=@e3>N_*^W);|<QMS%0|^fZ3Eue`^X>lx_xIrc3i=KS^#K3=_#^ZA@(I)e`so4t{@wxv`Vkis@BruP@$=&i`5*uo;O`&w2m~7Q1^n*;^7bVe`w9{c2N>uF{s8b2<_z)#85Q;q4GISu@%tM30sRf.7XA<3@FnLE1_bi^3H;&x4*Ks7^Zni!1qt#P*Xj823i}TQ2pIDA)(h#<>-i+;6dCjG2G;cR`1uL&9S`^k_y++8@Cg+T>nrs800jsTA@l$P.)3!i^%DW{=>7QV;ROv53Ht5r{s#o`^9L2$.i%{;2MY8h.eqEP_TTgg3>*OQCj<cW5(fJT`t%Cr2>ki=IphQY@9*vX69WzH0{Zzg@DukN.)&lk2mAX1*zNxW=<O8{@$w1o9Q*$77vL!n^5*v5_VeQv{_zq70tx9E5%.Pm2N>%C();EV{SyHD^6m-r=@9K03-<Qs{1W#D0QBqm`|IQd2^%aD`UB$jAO+^^@cjnr5G)J!`UUp{^A8#S3;Y-bC=Le}_Xq+BFaH(~;@}h=^&R>j_8AEB=ou0J1o_.^v)}dj^EBZs@%{b_$nFme`1aHJ84e2q`S<_h3+EjE9}@TY3<vn;`5gfG8wT#$4GQf).c)o=H~J(I{PPqy74-fB<^m2C
`TY|kDGvqz9qtYX{Pzy+0TA^H<q`4*4)*j1{^0)-@b>!u=LGW&{0j&M5#|c-0}1>4{s;v40s!{^7XcRx_yGkX8v6j<<>~nF{r3Ix<@FT|4;c>x3iJi;4BQjw;|13H6ZG{Q77XS0<Nfdb{QVmL3IYNA11>5C1QzJ#`~mIl1NiO%+aBHM@&pk3`~C0y=J@vg015W%4hItx8|U@*8X5QR5eW0+@(B6.4E*^nA@%DI@%#4&@!|F&2n8$p75N7N4@CR@>;CoK0qz0n{TvDc0`Wr({uAK{4(t2&0`)o#_X^Az4EGHK{PqCw.+ES_J^2ms@fYs@`UU7S1OOcL`ViF=2mJpB2KN{c`u^Ym&.Ej57ykO}2n*)t4iNDV_uKx^{`C3^%N6eVEeQ<&`sfS>>-ZcF9RB(T5;X1f5#<x^_YW24GxXyc>(>nJB;z6T{=)|v_yXek{S@l~G6xC+.djegBl`8*=otbh>-P2y4D|i-5ftM7`TGS96%P#g.&|6FAMG*x2@o3*`v(OB5ElX(@A.4&83ynM=@{Pm1j!8+^#t$v5BUQF3fuPd>Io$R@$CTi{0s{B5aJ6W2mK%R{sjFB<naIQ^YRet9r#Zh{te~(`2foH0Tvq44dMX=0rT}M`}WTevHI5U^8N_u6ASequo>75^bGv-2m<p8>EzuI@CV}J7xgv&4iDt`0w4<o{`g7q{O|PC^f3YT0}2=O_3`T!59{{%4EOvD=n@X`{QLj`2jKbk<^cfmA^7j.@A>&2`sL@}3hDy_3f~Fz^&1Zg0R18L.Gpb0|Me3g0u2HU6zLNM1N#sb{uAQ+3-aXl.DjkK5Gwt|_2~rE^Wp~.`P>B|1Ptr<;{xdfBkutc1_2!Q-USI0{{rm|3m^Cd1m6+|=;QL+3I-wX`2hs~1TO#b_w)n)_v!cl`0ghP67L-N2l4v=3kdxM==$O|@e0=^;SCBe=.59`|LE)r9rgnq.+Ez|8u#WQ0OJfM`T_Xg4bT7$;{f*a73>i!.Ii{B2kip{
^Cs^M2rcIL3F!&%3+DUj<pAO91M2<o2JH3>=hYtz77y#{_7VN#1sD19^#}O_6bkMO9`PLN0Q>v#`W)u}3lii09Q^L.^cd{w+6nFw`|uS40s8h8=j;Up^BNKO1kLdO@)G>^1|HWH>j@hG)(RE*{{Zsf4)Yxz<p$;47Z>ds*%Sl.1{MAq|K0=y{RtEQ@#zRK<QC5P{PPV4.C&Vx{SXJ`Ao}t78Tbz2@)Zc*{Q3R;@B9S&-~$;3@Dw2T`0yM53<Uhv;RN*w{`3*!=K}s14+;7B7x)A51poyO*X#onCJzVs{|yNNAno}R`1a=O`~~kC9V-t3_W~0R{sRXW.AH(LD+cQV)%FAL>*fjy{0!O)9^&T_`rO#t@goN8_b2D<`S%O(.&k&v9@_B%`rsP;.gAPR.hoqn2L#;)+4ud~>Eapv8{Y;R>j>fI>>=#-2Mq`0{QcR(1ON#b5Zn|NCj1T(7U%9UB>o35.Cb;e{~`79.+5_i^8@}A=pO_T4gKL2{r2_^`tj`V@Br}o=j{jt1.l(W7zhjm<pBE$.+E-I2J#ma5CQ$|-~RgV`{vr};S&Y_^#~^a`u6||=kNa&^$q#<69^d*Jo@SJ1NaIHBOC$jBK8Us5DESV^~~oL1^M|F.)3U8_}T9O5&IAq^6mci<P-e()8+sT^AalT^aR-S5&`!P@fijjB;@`L^YHrk{uc!%6buaY@&xtq`u-C5.FR}F80hK.3jF083Frj-_Y(~6-3H*)3+w{%69x|O{^j@P2m%rV=>zrf^$8FY^!oPv4+-}9^$hh37YF$Y_y`Ob7A6@1=>7rWDE<TeCh-Ff|NH^{1q1x~84U&y@8AvQ6$1qX=@1DV.&9$k0U!1a&I>37`w%bv{_*Se`v3&)@#yc~{|5UA@D~a6B.AZo^b6Pq<Pi1;2>cZ2>hvJ_.eFvf_WKqg=L!G=.+5z{.%NCd2Mh|@_WS!80TBBA<p1*Z0}1OA1_}fa0T&471PccE4>Jb`2L|By2krs=5BU}j`wi~r
1Md.2`3wy44aOVn`|{xQ{SFBO0siyz1oHj%>GkO9_ud-{^9va83JU)V1`qNSAot(u.eib.DG&ex-USK!=L_-q6#g0B{`da!A.gtH^ympB0RIE@;S1{q6ABX;72X8m`vL3$4+jhj6cz9k8Vm^a`1ShW_TdRA`v.#E0sJTP@Z|mW4&mkw4ej$02m<m4{0#K}3@Hc!{_xog7a{8U0R|iP5&t3v0qHUP7WMr7{2&Sc^6&}&`Q-rt2@Czy2KMyy4jI@G>jNM39P0.%0Q=<b4e;mo6YKc.92D;dAovIP^za1&{txOV.%MkZ6aNF{`t#`T4H5|i753f$^Z)7`)d.j2^ZW1z+wLaq9s2hd0pIN65$+fb@&E<$@$elD_u~Q`_b3AH=lKl~1Q7BY`S1hv`YR#t7!CCW.*b404D|N@4et2+{{8.F{vg-z#u)Sa5di(`{{rsf$qEwv{~Is.5+.Zp`4#mG_3i#A69Ezg2>$B(6&mRk694rE^d0{h`u+3-Df|`|0ulK4_X745^Ah#`1Ly$`3+oU16#M7=1Ofr{57YGj^8WQ3^a>T{.E4D;0_X$s{rmOy9Ru~_0sa)|2n+Mn>G(zL1q1sj>i!4@@eS<x>I(VaBn|)k_8KDZ{__C=`uYg*6YusL8~yqR3-9jf2LTex{ssE>4)N*%8`bp.`xy!c@Bat>59<vHBG(xI3Hc7@6A}9S1q9si`vVsB.*1G5_y`6A|MUFs`Umsy^z;Mr^#>*G`27(7-V74>2.q=O5a9X!Di#a<0T|#K_zxG.;28%B{O%(c5ApHb<_it}`VSB92LI9q^X38J4CcuI5e)wK@dpY8.;P_U-{|f5_zwi`0rUCl4Hpvz1pOE401pNO_~GXO7xE1D1Jv9c{SpM}3F{T.3<~K95C-xc@%Rt+_3hjt0tNsI==baL>h9R+6#)>_0tF-D=l|XQ.imgR>>BX$+}qj;2nOZd74{t!{}S-}6A$bA0^Sb;2^Q`23MT{CBnbid59!|_=<M(P00sB^
DEb2h0qXh.3>E|#D*p%v{O<.``TP6t0TkZ#5)Jkm^7Qol8!!ax<l))|`xOuC|M3<L.*9KG1oQO}1nCDI9{}bS((&s86$tb0=;<Zm{T$#F9qt1B1.lqm;_DIr==lW@{^J$#_YnT_)BfBF1^o*vF)H{c1N0do_52O+9sTb50uK`W+6^TH^#SGs^8W_&*zyqo{`~$9{}%lOBK8dK6#O3L>jxb0.&stM9_aD={{1uuFarq$2<QRr{tEsM2r>cl@fP*p7zX|s|L^%0{{r+a0{Phm7Y-8&1O@is@6`.U5EKsy`w9#D_x=440QLt37VP)<3;_Vy_3a7n{NwfX*z*$%`uQCA7U>xn2mTxx6Z`Q4.d$;c83Ypq7a0-r(joEJ`1tzd92N%m2pS3g2lV{_=s6M$DBbq^4(|{L_45Pj1m^+`.D_xa{sI5(@Bj+._vs%V_Wc745)2IFArSW4.Gq3S`10EW`}gx093cb&`R(`m>G<an=<5LS.AHDk00J2J4ixPg1N$J~00Qvv_AT`b{q_#*75(=U2.`Vs{rlMj2m}W21@!m.-um$q4DRptAPE8c&F{|#4*B!<+xQO@2NeGd`|d6M*azkI4Fa$Q.%5sZ3g0p14-*mx`T6-j5%TEb`~g(|e+3~K_VEDt4i@zzA@VB>8w3~g0HO=v2GSS%4+$Ii*cHv;^a))q*vRAK2K._5-.#kW|MD^#0Ro&F^7SPB3JU}$@)-)|00SQ-1nBz$^BeQ;-4FiV4B7Yg3+4j(BJlg~5D)tL90vLz{_FYc0{afy`}zze2LlND{Q~p^^8fYV0OJVl1@`P53lQ`D<NXBw>=p|G_znN`00i~&=l%-=Df1Qs<^vDz9TD&h6!-}H2J`$D2pksh|K1GZ-0c1m2mJOC2lDP6AR`F(>G}2z6Z_lr4h0|e*#7+c2KVUe>*)UF7##2Q_3jq&+w1M}0Sp2A1oh(q0rBnj0rdP25cBT->=OU#^!^$A2@n$z3<Kfw4)_%Z0Ra^C5fTap^#utM
{Ra8+HvJ9$@aYTm`M.V92owtO^x+K^{{#vT0}3As5$NXe4+#4A2h$HRBmwm&1_AmI04(YQ_5}G72NCH62Ppyi{{<KX4*={B`3Uy#2^`+<1r{R*H~t9@.g$PT{q_g*I|UB=.+F0u_t60n5)}dh^$8IO1^Mvw2@xP42<{951PAs03-<Z^_zM6C0RrX^3kv`5BnB804EXf{.E3us4h<Rk9Q*<Y2mS>L1Pb-|0}uHK_VgU-3-|r=4DbUO2k!j*1^E2<)aC{C>l6d@@e$.VCFlS2`UUU=0q*)1>+lH(;_Vji`tBSL<_Yfz`1|(W58eC;<ro3=7xnN96%qst;~wY+3iu8Q2j>Cl8~_3K_x<t(5#Av)_UZ2v`55T#^%fHM1tb0c@d*VS@e32@5)cdA3jXN!+VuAQ^ZyPN1QQMf`VJ!=2Jiy*5bGHE_TmQU6e#TLDC_D1-va*#^ZNk={|)>L1^^2OH17H$@$B*h-1Fr6#rh2P;0*x%1`Gn+5()kf4)6#P{PO_b1.%_>4f_oM3IPTb3-1))_yYsj83h3W+}`;24DR>*6BiNMAP)`u1r+k_0|5c{2n6-wFa+-E<.IgQ<.H3>3i0R<.AHJD*zNWL0}=u365clU4g.Yq`uGq1>gpQ+_2.cJ^AH9O{@.o65+4x`ApRr}1O*HC`TzC-1{OQ^83FL}.BfRv7#s2B+x#6R>jLv0{QnW=3F!6&B.0Z@0|evn`R^O}FY.;.1L@Zo@&EGu4JiKb;{p~O>FER!0VX~S{skBm1n1uv><0QI9|7PB`x*)PA>-N_.*$e7CIt)r01fl@5Bl{F;Pwp$1nw0L<rVGe%JBly_VNT8.(`@Q;QK5!;Pm|*10V4P2jU76@%9e*2@nwC{_+0x3IYliAO__88}thG0tX@q@b.P>=.wG>`S}nX>JsAn1ndCb83ykN{ucrS_#w#;>;LZh5B~xM{{RL8{XPBs@AVzf0tx&91{U`C3JmJ};O+SB=HJ)_2Ko@~^zaM{`1uq5^Z)qw
)CTPX@#*L6=Kb{^9V!v;3I!PY@DUga2NwSj671>p`2*M3DCYp@0v7}P73%f&{re08)${WB{qPR}@f+m;0`~d|{`lSl95dem>h|XAHU{+w9OUNV=>qQp>--Jf68rxQ6zTTj_yGG8`|kkt=JW>t.(Xv+4*w)S-tHOnBKPP9<L2xl<sjty@cskz>iP)k4=(5z;Pe;>10LZy2<!Cp`t||c_~j1$1{v-J2.G}h7Y_>z`WO@f_2.B4Hy7>#<qIAR=m`H65$+)IEb=G~)A{-T4+7*7Ci.jG2;~M1{tWFA@C^^^;^_+i8WjHi4c!d~5fAtm.AQL)7z6bR3+Dpu`QF.S0U8h;1p*%*0o.f$03q@j8txDY78VEq4guW_)&B49{oUW|4g38H;prg*7zE$o`1ct9_Y>(AE-mvBBpvJ)2=oCC{0Qa$0|WvG5cv=P.-L.5BNh1e@$m%k^!VrW{|^4>9o8Zi@%9=C6!iQQ0TB7@`W);Q^8Wkk3KH.|0rm;*4($yX0qYL=@Bs1y@Aw=A;r{Ob+tJ.F0~ZDqC-4CI2NMqh1@sg95B>)F.%@*I2<`n3><0J#1QYiT4*~1^0u3nq>I41aHu&J=4D1{A5&-HF9o^~v@%Ziq@&Nww7$Xw*DE$NW6dCdH0^RNqFb5YD_3<Mg5(D+|7#RQ#0tXN9N!RBC{r4aK`}@}+BPIU*.-.8a4G{GC4D9{r8Q%Er>lYB`1@sB<_uKOZ2n*l~7wql<`SkY-^2iGH.D`G%<M;#;=ivq4-VgODF#7=Z69p0Y6yNk56A$wG`~n^G7y%Rs4gKog{NeKQ`UMUB{Sx&3|Mc$l4GaAA>j3un{st!W1@#B#.DiS<Jnsc73H|yJ@ec143I7k~0~-|q6ZQo6.(Yl$C;=G-`x*fs`tu_v5BcyB2KWK^7W.%LBJckI{pbP;1Rx0m{O%9(=Lq@l^BEZK@ckLx``!-!`0wxf4JQ259uf)#_x9%*;N|%u^APnH5b`4q5)I-I)${Q5``-5n.)3Qn
2<jah|N8jq`ScDH92fid{>lRD^9KUa6#W4O>;vlV<@E*&2LUPE_TVGu3l#MT{`>pk{|NRD{0<TO6X5~|{Pq6_GWGE51ltP-|Mu|v3kU`B0Pgth4fgjc@&fYw69Wg$_X!dL@EHCEG3yoe<tg|B;_wA4C*cDG{2c@U+ZGW1^b-aT{R{B;0v+hg^Yjh>4C.X(1_=Ku<^$~#<qquu8W0*3^#&On`5Y+}>J26W8Sdut3H=KD1{)_34iD|;=^@e_@hto0^Z@<`|NZ+R_VwuZ+U@t@0|pZO4I<a}`VZj@_3-@=7Ay7%^6lCIApy$~D>(KX=kw_46)pG;>jWJB_aEyV3F7zp@-IU5*ZTb$016EG^cUz4`~nyN`~4pV4Gtd+@cix_0{|WC0uvYsC<FZY77`8m_v+;J6$uyj+XeFl5!Vpn2OJa(>I(`J=koOc017D}^Yz{GN&ouz`tlDI{qhI|0^scZ1MmRq_WKkV`tu6#F!IFy{{IOT{rCV57~Spv_vsG<7y${@-T4gn_Zs-+Ch#8L4%On_7V-246ekM_^zZiK-1Q~{+ZyN!<_HDU6)y|z6YCiL>>TjyAnWD)^$ZdW+vNcX{sH<EFb)dv;{E6x>kSq7+S~00<pvQR.+*nG0R|HJ3l|3G3fUX^2.E~+4i^OJ0qy+U_6P|0.*snr6cGLFG4c57.DqEs;rR{%9}e09#S{zy_Y(R7^8gA48}`!d=LPQ-3j_Q8@dN.^9rp_f3I6ib3HAL73jqWA<Pr8S{06=M0`&j(<KgcB`P%vQ4eJUE+xO!P4+H$;<r)g=+vo`X@%rxj7zFep2>S;E83-5e1@12rB=iUf@AD4+1<.7*Eb{{O5CIz!@Y.Y10VnPi1MT<c`}Xw^9Q6k!@(m362Nx0X6Ab_b7Wyjo{3iYQ{tgZf>=@+c;}i.<@8I+x.)eKD=pg3>9SG(N{s;>H3C|A|`|kJ%_4)AMCh_X&Di#d#AmthRDKP*lAlCO8.g0_s@B{DHWYY@r`2F+x^!~N%
9tHUY`}Gdz_y-5@_7Cp(5Cs7h0rdg^1.uw5.FTsD.&<&r@aGBy%m^3m=kd+(5CtaA0uuiQ.&|>(@%<C.0qzR^5bXQ^@%Q)->jD7p2JZI>{|Ns0_5~W@=k@pq0{#N)4G#DH<qR(O5d;|n{q^Sr`TGs-_4e`<3J3i91`qHE.GO$P0~q|`{0;pA_X`gHAou6){TJx^2n7TD<roSPAM6AW2oDJj6b1<u`0xED-~Q_D_zeB|_x&^)84}(V4*~`E3J&x8^b7y@>G1^q2mt-.@%{Pi0SMpwDe>g~*#qz<GVSZ;0S)pD<o^@-1NjN-2^{YD3HuQF2lwgy{SEF20SEg4{sss64iWAH`}FJs%J1<52m%BF4E_`J>jm2u{Rb8U2}A$_{Ri>>B@Xiw68IMk1qJB!8zSBV01*WQ^&R^e>jM4(2;~GA2lxm2DHHGq.Dp&s@%r}Y2Laj@5aRv$0`Ud_1q2%l6aEwy0|)RK2k8p=AQBS@;Rpc!>HQuj+3N@d2L|!>=n5G5-3I>_6%6nD4JHgJ<p%T}`x6b^1QOcm2._=dBj5)k5cT%n>hKU1+W0E*4iWkC^biaS_4OLu@f-gM;0Oow{{%49@xu!d.)(Q9{Rk-&^CJQS2^$0q3lP@z@&ok.{_YJ2^C1ob.ey^K^9=s}=nC}c*XRxO3Gx3Q.DhNT4f^!_As+<q8Tau6DERpK4H^Lw{0<B5-tzGp{SXZD0tWc+3;yoy^6~2b1`zz|`XUMl@(}$7+6d3%2JZ*<F82)>0|)jS<.tRL>-`Q89q<n0_#Ef->GJmO{.h;h=OFD8%;q2Y1pWc#>KE$z|11gY2.z2g9Qxbv{pj}m5fJhF1@Qb59|7tQ@dF0{^A{5o>jeb;8RYrk.*7pC>EO}r.).q=1oH0<3hEgF7Xc*n`}y..9tIF25&rGy)A#@E6Z#4G{pt1Z<s|v#_}32W`}p$*65iwX6B_w47WXLj{TCPn6a4iG0_pYQ7!4ih>;n(@|M>al3gYkg.fn$|`UvUx
Ar<`mCGHUr2.Oxp_YO4q&+7I2`6cfGAqM~QE&l=O^YZov5h3*hBm)Ts{rci26Brj1^cepG^6(`p<p22G^VsSi3JuKt=k)3j<^~Ag00t)s5ES12>HY%*^!M^G6ayCq{PXG!_6#fb2n_Th`3(6P{SENn.&$d8`RM8a2^Ss^59bu~`xF1&0_h6{_Ve5i@&xt(3-}r31Oo`u>H;GA_v;k)<@osZ3iSos6cQ8s>GT5|84B$Y+#Ut=^Z5-91ot5Z6${r6*)|Ll2Jq$q.EU@_3-|N=4fX)}HtXsx5f1J3+zIR+_x=YE3HRIX+yD3#{r30^^6>cW^aC6i.d0+64HqH(5)2aa7xEMV0rn8j{__#><;@Hq_Z#r<4fqiQGx7oy>-h{j1_A>F1sD4k^!x+@`Umg+{S*ZB0WlB_<`w!m*#h(9^Wq*47BvI<0Queu.*ttS8uI%7+7c872<-*@-U0~|2k!Uf_~`-.{Rr{=<LUJM01*KP_UH};N$(K-8x+*s_YD5<1p4Ul^DE!@>GTHp_z.961pxpG7~=36`|$n#=k@3V0|W!<1M.K^{Otl17XAhi0uS};^cncv^!oej1orRo4gwDH9|Qju.HS<p@dxnI>GA_N`1AfB>e)5%2jv6R5ELcf>J0}65d04Y{resK2@MVW-6Qw|5eD=L2nq}H_3jet>g^F4{wWK|1_R;q.Fj<`.f3W|_UR1x6YcEw1=SDy7!~Ru.CA~E-Q4#H|M2Jp`u_<L0R9vB<^B2j6$lgG`5Fry{_yhV@b3Zu;}jA5CH)ue{0Hy-J@OdzCK(_G`Uv6E<@)0EBnTM<_6P*)1rZMbHx$<H_5kqb3IzTI>-!%Q{0#>b@Cf(+>f00hD*YP<0N@+u8x8CZ2-y<lAPL<777*(2I1vRH;Q{I<1pd_._4ESQ7~cW.4gCM~7WoPD<P!Ym4*KHt<^Bf&`X~4E^Y!-x3-J-|_Zj%-7WwiM;`s*^0`l+m_UrxrC;IK_81fhS6X@^)3il)52F(En<_HMn
8R!-J>lgS1-|7YkAPfli%moD#3lI+)1@|HV@&NJb=>`+#4e=2L`2Ya;1Mm+S5&Yrc2mJo{4(<&8.+Xt16bS_N1^)^A9RdCU5%KXI_yGSe>Glcg_XPak5c~)A90nE`{TvGO3Gvj=1LYY1.(y>J6aWC=3K#bG^*;Rn=j;&l3<d`P_YW)s2l~bs{|FK62<{C7^ZoJs9Q_~Q;O7}42KfUX0RY+g_xkM|2lomQ_X-073+.<l>*K^E_a6iz|M(~Y9wre2`UeIBDGB`a`|&*>ydwJ;`UUDO@AL!wL.!tE|ML3)4I&QkF9;YH{s<!q<o5yX^af80%F+4s4EW;o4*C=<1s@_A1RdZa{{aH~75we<_TcRh<L(dNE$a&b=pF{~.)mB*`}Gm`3IGQC0T1}|_vZx%3G.;t6&Mu{=qVTc`RMcK@%}Ct02cr5`T7qW1O^%j8w.H*^7a4=0QC#}{Wtg*`0oGv@A4Dw0SVC(_vsGr5$X-*1^CbgANBO(^Y|I<^8pVk69ek@0TmAb5(x1G{QLeO;`8.r`4$!b`yDL^`RMQUAM@$`5aSsQ{`KnO`3vb7_7VIc2>I^s>J{.|_X-^n@dOhF0|62E1Ks)V|Kbh>1q=lX1qK8J0QB7t{|4~^8vFJ2CF=d@@AwGs0`v|J9}^tt5c(7V3gQ0WAn@%46cGOZ=LQ4!0|pix{^$w<`uGwK`>+`a=oJ6.4f5*!.gjSV<@oq4{Ob4W^9KhL@DBGd1rp*7_!bKM4;A<*_YUyx_w)td8UyMO;~WJ7_5SSh0vH7B1pfg2E$r.KA@l.d`SSoMCIS22^!NZ52_N1Y)b%<C<qGQe^!w%$_4)-2{P6A<<PQ-38|m)!_YUp&5B&B2@8|UnC=~$<_5BI)1@Zb1|KIle3i|By{txW}2i@fk4g(qi{pK9_3Hkf&{{jd0^Y#EQ_X+3#5%.S.+yv|a|NHj-5!wXf1M2qt9q#NEDFF}T{Qv^j;QbZ>1^@vHEer4m`T73<3m5bE^B3O^`W+wz
<NqHc6w&we@C4`L4FK}!836VR{QfEQ>*^QJ>kZos@$>!$^!xef^a&FI|Kir~F9-.p><0h|7x.<(`{w-%`uGI*2K4L@.;au^{u$`r59<OJ_U!-p@Bjhh2>l2S6!sGV><k#_3IO*24k8c#=Oh9d3G.j&0RjUB2>sjm6%Pjl3HuQ9`xFoK{sbHI0^0o).CbvL.)wf22.F&T`2g.q|NRRO2^s<n{`>G10t5i@_y!*W3<3@N2=)gP3h)pD1_Jo;>-Prl1<U*m2.r7$^%)2L-T(IY=Ij*>{Now)-u(FK.&I+t`}F|}.)mEf>=OJS{rvd*3G)8|2;&1B3-1B*_7xWn0R8q7_3rQv1OEvG_u>Ty02TfW.*ZEh2LTcD`3Lm}_!0ftBmxBn5+4E>1q}=Q|Ni|F4ix_H^UC`L3j!b73Je7C4g&Y~3jOy0><#Gr0~O`+{Q~^`2>liH4)_=<4gV4w5c>-I5Eu{yA@Udt7y=6x_WJ$!APdd(-v;{r3kMkh70~_y_4D)l^$G*<^#LLd@7(_OGWhfj3h@E`7z_>Y5d82O4F.4R6%79h@(%#({{H|C0{aRL2Lk8q{o&p0`SR}l==&z}.(yji9sUUN2KNL4{0-vT0|pBm><$hA2>0Fl`33Iu0tEa6^6uyO1Of*X<OBKp6$I}V0vGlJ@!$ph8w2.82LIsf{OAD-^!V-m^!p$2`u`B>`r7gY<pcZx>jM$$@cI4t@cji1@%i`q.hOk4+XoE(^Z*D75cBZ-_YUm!2l.j$8~OVb6dw@>_!$2Q0p#x`@9X^I3jFu@1OEvG`vUg@2>b;s1.LS00ss8}1^M{!@%07={r~6o3;5sp^Z*9<3jhc70|yBZ>IDfC3jFT|68HuL`1}L+^zr)w0|EsG{Tv1f_WuL-<qjJ93;^~R01fT>9sB+V0UG%L`R54>6aW+g^xOXU=@tJ93<T*4_vQuh0W9w7`U(X3{qO1T3kVkY5c2oc02UeB{SXG{3F#075%BK$91|4-`0@e!(gFt!
1^oT.0R8{@0p#uf_yQFA_UjcB4)6B$_Qvi76zTdB`_lOU@CytJ75o$i0q*<=2>avq4Fd)c0}=QR>iG%_{2dVm4iN.3^BN2C;K>6G6YB&83I6^8{|NZ|=Hm|#_VXD15%&N47xM8T_WAn`^#kb$3K0Vo@dEb`0R;*L3jq}o2mb@^{0IdJ6AT9M0rl_h4C(Ix1N{9O1po{9=I9m&1PcZI_!;pO`2-CK{o4rb{ps)u_x=y<@$BUl1pWE`1oZ&;1_u527yj@P^XT{a>G1#m3<vED00Hq1`rsSl5C0So`S%tR0R|8H1M2kh83-f@C=CP~1_TNE`~DIV5C#.c3GWON^U)6@3fm4A0S_47@z.wG>;@DB^xO;V2LtQ~7~KE_5cV4J6Cmmj^9uF&0r>9n`T5B2`u+Ur2.Glq8XNu-2>Sr^<>(R)^d1Ti6ag&`78nNy9S;Hl=<@*G4-ne;0NU{c{_YU&`Rou3Bm55L^z#A`>izQa4e=)d3Gx>r.*sVp68HZK4Ep=)4f5#+@dg*@4DR;r_6i9S4Cd+@2.74_65aa._!$856A>B@2m=WI^$hC{`3dvg`{da9`3eKt`uPX;0P+78`s@J>2nPfG^91n(`uGm_2ki#o0r&M04-y~!1`Y`7^aKm~5E%6Z4+91S;1UNM>;)0>@Ez{`2Jh($2>u=j1pxT)4)*~10tWl*1pxi`2;=$o77zB`_8blU0|5dE3-t5;3Md5z5BCK15aSX2^#BC..En=L>-ziz0{ar{{_+D22nO~93I^*A3I7)A{RaR801^-z`1$<#4h8V`9_kYV>-zu$5djYZ694x20Pgnr.*#em4;ljb3HcKB@)!Q{_Vf@0^Yr!qD(deA2p0ka7ZMT)=iB!N5fu>z2>1c}3;_7.1`Xp1`}p+@_xl9o<N^>D2KnL%<@NRX{P_U|>IMY;`veT{6X*pE2L1f{{`CU|4ddz)=`Z*F0{#mN+zSrs01^Za59|g12<iL^=ok|C2iy(z>-iQe3i|)`2jw2{
2>Jr&_z3(42nPrF2^Z@54HEwf_W%kA;|%`&>k0+^`{v;R.FjY=2L$)@`62cP=M4S}.g#_{8RG&14e$B.2pkCX3JV4H`40L83kCrS{P+(64ErDf-T3tT90Je@^z!=~>f<B;^c4CA@F(p#*Zu4L_X<NCV)+pQ2Ik-k>j&%%Gx_fZ`wRLZ.X(R9BJ39h<`5(K<l*hq>-Z)w.alr40q6ec`p^3y>G%`%0RH3u{{r{x`~LL+0Rsd267l=)`~M6b1tbp_6$Sp.3Fjyd2K4t169Eba^z;4.0s95{2kQCs3kL)J@#zfs.c@{r1O@pF^!W|@4fqZG2m=7=80rK79t9WX`UVaF4+ZM^8TbeG4(|Q|>ha_h`w0d73;6jC{RjvP7ykbR{s;*Y|M>Lu799Bl{2dAe`w8*z{{08^0u2!j)CCUQ0Q3^{)Cv6H6AlXX@ca7~_yqM1{{a^R5(Eqz`SSMjBi{+^<N^-&_z2.j`Sttx_UsD(0R#vV68sDf2<-*!1=#Ze3Jwbf|LOJn5hf1;1K$4f`3MLP.f)h1`R)AP3H$T>.*a1o^&1Hj1n&U;2Ji0q|LX`I>J0wu0}}}C3<>QG>In1a`1b7q`{DHz>H7Zm.gI%0{RZ|D4eS*U0}2WX.Cl5*@Cym.{s8F)_5JY_5(69m@9+Ee0_yf1`3U$F@dge1;so{n`uPnT`2GkG>iq=p1.>715)AYO3F`v^`t|!J-Q(;B{N4=$_4@`F{s0>7`TQ3H`Q8)$0rm|I_Z9p17Y_Xi1qv4z0ucQ3_yghc{rdqJ9RLRO0_Yg^2K4~z4G0hf{oob@0`>~+6$bAT{t7Ms_UQ)j.Emit74HoZ6%Y&@74-)I2=)d50^<t)0v7!e2K.p;`Sj`w`w9vc3h4(8`u!6B{POzy.G5t;^91(;;|>N96Zr-c;tUY^.h6t5.D7Ni0TcP^1q=QI^aJwm5B%@`1Lgkd*7p_i3-bK*><<J6`UC;;_wWMn3;+T6`1Ah@{q+nC2LS#8`v3&(3H=HZ
0s!nE_x1Sr^#uq05&-=E3lkCq=<VhG4D<^KBN74v3H<l>.B)X({rV6R`ug.-`vD5|{R9})^5G8l|L`CN2ORVW`1AA+_wxzu0tpuQ^a0@z9QEcF;Rf~aArk-d6#Ewb<^uK;3Jw7D4=xM_=@9@Q5ES3d3Igs92l(CZ{~h}N84~~d@fip03K9VD@9+=<3ijsx=>Yo+_5m3V_}~T`2NMJR4FCuQ0Q(f.@ecs@<P{I}_YVT^`Sbq%{`>aw3i9j&1LgqK(Ek$W`|bt*5f}s@4FLTO7#8gJ0R;UL1MwOT9T*Y@{`Lnb0T2KB6y6!@`yKid{^#Nf|KaZN0}=Gz6#fYI1qJ~U1Sj_Q0{8_0A_fE$1PK8GDGUnw^ymH8{q_#+0O|.$1sDzs`ur960pR}@^!^wD.)d)$0SxH@=K}T{{|xmB{puV3.g9.u`4aR3`xn~=4g&B70t6TY0`=z&5eNk-3=9AG69V%369DTB8t)PF^WqEb9Qhsb0{9mQ`Q`m45bhuO7Z@59{{8az1P>q|`t<JjHSFgM1{WO;4gvrV|Mv3q>h}8p0tycN{0AQi2L1>O=n3ip6BiBs1q2Ei3HSLd{@LvF!}AXo0tFEM.E(n^==cxv^Yac0_C^E*1quBR{{#L84)PrS_7(F92rn2I{Oc6#;06oZ{sQ$9{thAg&-Vup0|eFY4-FUm^bi~P_W$z*9{&CL.e+)``2p.r4+#bL`1U3M@C60}@YMMF|Nj{E4F(SS{PgPg4iNb6{~QJS`|t-03k(Yl==|gv_t^^&1R)6m{}T@Z5B(Du1LO7p_zCg$^70c11MS}(AM5(*{Qltk4)E#;4g~)5@ecO`_~Huz4EO2>66x>o2n6Et@%{Y#>kR<-|LFew;P.Uj0RIg4^Zx<*@#hi@6X*x_0qg$%{uU7w>I>)).DO&m_Vp6.1N-R&3e*`80tFNH1Q8(t@e%(0.f2^O1PuxZ{T>w&HU;tW=LGNB2>T4%4-WtY1PmJR01yWH66+BP`498%^$P;~
_XZXe4f5~}3h)IQ78(BL1qkg2{PNTR0`cMX4FwDP0|M0t2k-C(.E41)0u}f68};(&0rmJT0qO.%`1%hF66P8D3H{*r5(owK|LY+08{`iH3Kszq8usl0{{i{`6zB>E>jek%`~Ua~`ylxH3=j|f;r9*l^XU=z6yyC477z>n^b+kA_!I67^XvWc1{(hm@&fJ<2Lbp3>;Dh.2>tgN2=o>C3JUKK3I7KU^bq*.{{IWzAnpDK3<Cx801){576kno2.8b=_7)Ef8Po*>{^<q_>=7CF{S*}5_Xzg~_X!va`2_&>_y^_l`taQl>IVf4{OcME_xAYy1Pk{46!7l_8VU;Z=<@{p_v-`;0RjZ|2l58=01gTW{RRRJ5AFs070>bj{Q3|B{s90C+2<++_W$V&{SD^u>-iu5|MDsC4*&ua4FvsI2=e&r1_dY(Ck_Vr5c}>C`3wjA4D$s2^ym2i.a&Sd8|)DB1r!|T=pf+o2N5k5=H}o70RHO.|IY~y3HT5P.)BIU.c)&T^$7d~{_^Mi^$qd>7zFSH01)Z=1MUI*3<U24|M.645b6Bp2.+-P4k7mC5%uj3>HG@$_WAng`~U0x3i9(73H=rE4GsDY`Umw0@bL)<02}`E1P1i|_XqqB78D5u`1|e$_wE@30O|b={1_4a`V8_42K4<3{_*Yu2K@C968a79@$K^I{_X4d4*vn}^zHTS^auO^_wo$@@)sQz1sM<m{P_9-8T$kg@(Bg+0rv*}>j4TC@ZJjq`vCF)2JiR}1M>gq{ssg05%mW185Q;k{_Xkk{t^uS_Y45=_WB+S0|fjQ1_<8d`1=4F9rFhT*!2SZ{rCC~_wxb%2K@g0^ZE}G2=N979uy1h`~vq00{{*R3;YcI`wRN=3-S#P1_JQw1^5300Q.LD`S186{_YeG1LODv_x|nw9uEoh2K)C34e}oc76kd={_7X{`v>n32oVAf^8D`g==}8_5B&P@3=Q)m-v$W~>>v~Y2KDF%^z{k!1{x6(Aq@=z_vG;Z
2kQd`F$xF+_yq6y{_pz$1LXb)`3)J}`}r3876AMD7YOU~9{lwY3-=BZ8u$SX4EO~91PA;A{|^2F<qrn~0uTuZ@$U`y4(kp7`1J(`4h8-C-O>F65+.-Y1OQv_86)iX3k1Fe-4XNM)&Th<9|Z(3{m{J%i{<(d+6VFR`2`mFzz@R&1p)u@-9iEs-1Xq}2noIHG4dE94-mG{23Yk2@#`l9`6~7d75@0~@B0@41P2la4*C851MVa94+sVM^!@M^0Q(#82lD{z2KfOG5$yvT1MKzs3H<*T0{<EB0u=%P5(Nto`5gKB`~dg(8w2<U80PTw=Lhfi`u`96<pT%*9uxrl77z>H`}6.`^al188vph1==lo(1nTY#3GW9B`1$V{0rubs1PT888s!ZQ.)eGt1^@;Y^zr)d5CQ`S`Q!ct1M%nf3laSD@CW`6|J(uv{`~X^>iPW*.EVA)^6m2m3jz-7_x}9$>HOc}{pK0*_XH0C|MbcP`wIE=3I_WD3KS6>{^<-80|egz<pKNg3<doG0{;p9_64%a5DNU@1t$X&^bH9N8s`4)4iEhc@&N7(`x6QZ;2jYJ_!t8e0S5U93JV.t01gig3Gevy4)`PL3-<&22LJ96`~DR51@*.@`RffG`tbG!_w@G|`vnB}9S7.W0R#XG5c&<(3@7~g`TYU$583ec3jHA$3-spa2^kFZ_zV~Q2>l8B0R;I91.nFC_3#Go`U33w2I=_t|Nr;|>-P@%`wH9j_wxuh{R8>)4D#yy<I(r);|vD>5DEm}`}FAZ{rvm#5b_Me2J!$8;1&T67WV)P`}zy|{Oj`i3GV<282R=91t0<L5AFl@`0VTM5#tN=0Sp)C`2-K~1o{&O=.@g=`THCH2LucU{{IUB2@4GD{q+U;2L|%z0R;Kr@c1PO`T+m{68;hY{rLP39`XzY5dZ}x5D4iAAnN}b8~ObU81M!Z4Hyq20Q>s.5$_5F3>W(L.*|k5`2zsx1P|;M^85K91Q!kF^!@(^0{sI1@BIB9
77H5)`3nd1{rVg9`SubG_y6(K>gE3i_XFY!.fUZx0rTwq+vW}b^!*L-_VWD!@A(J>_6#8R5B&2I_2K{O3GxCX`TYX}{~q-I6!0AL2JZj^1`PcK{uc8F5d-f9>MQ)+1_}c3_x9{2{{#Z~2IT$w^6>=%@ay>bAMytd0RZ>|1`h)S5bx{w`vnR958eCN>h$#&|L+U<^z{M(3<&A~6bT9j2I>wA0sqwz8~f@00Rr^.4*Vqj2J{RE`tJ$.2l.^{`u-30<>~MA0}2iW4jcaR6#5Ys1`iDK1@Pqd{Qn6G^zR-Q*!Tbu7x(Y|_37{u4;Jk80rvCy`u`UO6!G`!6#WMj3;O%m_Y3>y84UXS6$%If_Y(#H5drQT4EX-_5ESwE1`O*G5CtOJ@(l_D_8<`b^Zn}q{`w2|_v;M=><|bT`2p$<{SgoM`3nmh0P+X;.DOXm01o#2|NY$v4)qY}{q+|D0s-m-.iA(i>I3o^><1G00Td_c0}m7Y.hyna0`Bqp65jv-0Py(o<`@6x9rXPA5&P=*@ZawO<N*r;3-JX9.dcc=8U*|S4D0.51RD7E2lx^U2><m51P%7~@cG^Y`tJeu3<dl32@UuE^Zxz|{O%3Z`UD0S=mH7u@c0D)2l4m{5d{|b_Vxbc^!@_#^#u$R1PJ#E8s_}.BLDya.*aG|=@9Ao2Mq%h_XP;{9tide5(WAG76k(R0Uq@15a|~i|Ni&(>+t;`0T~PU2=4X)@&*F`2KoL4^Y<1E2mkpA^#A_)|M>y}`ScJ5`W^4{1P$v75cwGg#ta7j0Pzp`0s{ct@%#1y2>9~&`QQWw0tn>%2KovE{{;mV1^y5U2@e(>2m}V@7!~Xl_}Cf*`uF)C6!!l9=LQQK5*!Zh2Keg`1Mvg<|M~|56d2_O`T6w#_VWe`3J~cD`SIui@Esi10^IuW`RESy@(~E.`v3y}7zGLp`4sT^|Mmv@{tNi|2^SIZ{}uu04Gane0|o{Q^biH^^a1_=_}Kyn7yl0B1^OBl<N5^#
`vn^I0u2TC_y`F4;|}=z5&RYu0Q~s+6#E7h4cr6$`T-2;1orLs4E*LB`1up}3+L(i`3wc@3DpJx0R9FB`v(8u^8Nh_1^5Z`5d`x5^Ya4#`V{{L1JDo@4EYWE01*fK>jVer_WS4q2LkLQ_UH`#<`4`G3_1+|^ZWVR;{*N%.F|L`6a@$X`vxNV1|9_f2.pr$<N*Bg1.UG5_3jG*`vw022L$)*$rkwZ2JHL%@&69`4c!9*4gwPP{uJ@^{_q0)ANK_50Q>|D=k@vg2lfO5^b-gM75@gu4DR>{1q2N7^b`T}4GH-F1N{pF`1B1F0R0XA4*vuL03rAW1OFEe.)ela`Tht19{vOX@%9N43J3fR3jFp4CII0S@CEDq2m0p+6ZP~C0R<2B1K9EE1q=oF^U)9q2`UO4^&AQN4*eAX0{0*91^N02^AiE|1^xc;+6DmY_XhC>@(2+N.h5l24Co#V_6Yy%1OfN-@(K3t@c<L@8T0xB{1fj1_5Sk%2N.h0`TH9D9P$hV_VW=0_Xq>-_zTVd^8)ez5Ca.u0Qda|0OjiS0}1mA^#uU+2@moR1o#R50RFhu=l%H5;3*3J0}%xG{}=rY^6LN*4;J$U0QVIG6XX2_{w)+1@e2s}3FH0-83h0o1_to&2mkO85a;*>=@Jnc3GVg<{uBE10SXHP2>|x+2<8^v1^@5u0O;xK1_lWL`1$wq<QM-C1P%xZ4d)3J.F9D*{`C0u2.gs01_%)P>jVt(6b}3j7U2c_;PUzC0_Wlk`wrdd4FU%H0s<8i0Q>O}0RRXP2G|Vy2mTlt9|i^j`SJ(={p<P$BJ~3G-Tnpp2GIx$83Y&t3J(|r^!(%a`vw{p.dSUk(dYI62lo^6{{9XB5C-J~{|WE|0Qng5|K}SQ|KR)-2m$Z{.EN6$`Xlif{Q>7B0QTSe-wgK%0|5mB2K)c@@eJet@Cp+32QdTn015Kv>igp!9QGR){U-m{3L^al`}`yo1Rw.%9ti;a69y#v7Z(8I1.~L<7WE7M
694Y^;P)H``T+d{{@D}t2^akN@CN$#0__Co4EzKI.(F#v4GHrT0S^HJ4iowR0Tc-e6YdH0^$iXH3keGY0vZSp{QLnM1Oy8A{`vPE^$ZgI0s|87^8^eC0`>6@`RE7z2MHYg3h.;v1pEH|3fk@c5cU}C4g&ZF0`~t1{PF|<5(fDP_xth._WBtL`t1Vt{R0CD2.GEb;P(OI`TYd;>k0%1`uYpl;{ELk{q`6C@A3Bx3IiDU^6c{k.ePo-|NaFB_4WJZ>G<&V{MiKe3kCY|4%83XAoT+K1ML0{5%>`V^au161^oFJ{1yw=7tjv``v3$14*L4>3HtdB2oeYg.)4Dc`uh9{.g{bs3;_xH0rK$%@CG3F_WKtG2nq%X6%hdr0{;%>`upGn^%C#{3l#eK4-NVR1LEoN69Nke1.~Un{TL1b^xX*L5BU`H0RjsD`wlAv_749I2>S=~{uK!I^79J-{@fT30^I%l1NHI^5Cr=o5&ZY@{RRB-@c;h-4fhH4`2Y3)@A3)%4D|>Y02=!A4*L7~0t)*L<Npf>=llx+{POnt_v-%x`t%3;{vQkZ3g6rV2oVqg`wsE;4gdfA_8<iT|NRT_=mg{V3k2;M_VXVR5b+TZ1P1335Bv(w1oZv*`4R~X5#<l_9tRQy2m<%_DhCq.0{7|-;{*xd{`~*T-0}to4E+28>jDS*^8Ne@_UIfB1Pc.~2nP5O6!roJ2l)0E_xKGA{R9sJ5BKE+.-d6X4hk0r2>1F43;7E71MlG(@&^d`=Hd1F`Unp83-$-{6!`}F67vM^015^E*ZuY%@Dc461M2eo_XYmv5A^mF6Y%^2=o}09^#}t21qT}X|N8I@{Nv>h2RR@I01p%c1_SsC`~>^$0r~9p@(UId7!dv91_lTJ760n)90)cO{{#sZ@6!wY5f=gj.(Y;J{v!JE7#$W2`t7{@.D_u>0NeWH00am9_73a{^$P$80T&|+`RDol^d%P)@Cp3~@DLaD_Yeye9uD~V^a>{NAO{KU<PQxM
{pkev8vOCz2I>n3>JRk>`|<e$^9UX3^#Tn7`VRl$_2}=_5dG`-Ec5#N0RaRa5AyW(1qBW73Gn^>_xlR_69NAg3l#MT`sm^A^c(Q*6eZ;n^6.Sw687=~2lfvL{^;o50s0yi$@~cy6Z!t${QUw9`Sbky`vegA68h}=3H}xJ+7tu;3mEy_<M{vi{3HSg{_^_p7wY}@.Fan<@828;7X0@11NQm^{t)u}{PE}z.i(EE@dE+<`{@h!@dEPq`vfBJ.E(Vk@$d%y1LXP%`SSVo;{p=>4&n0t5&ZxH9}4^M^!fzq{`Cm(0Oj%y5&--33F!3<3-bx`0SWRA1LoutAQ0#o0|5aF^#T^&_6GqH2<q+d`uh<3>H7%*5DNSJ{3Pxo5dQ)O9t!mt;1B}y5(xJD7Uu{42I2qx>g^N(Ap;ci{R#mWEAR9P.gS6|=l=yC{U`tb2N(MH_X_a(67S{+7Viu0^#2DR1sV_p7zygy1Pb>1{oEDY{RtBF3-<xh^bz^>`{4Tj`t$b+@EZdB=l%5$5(E4I>HhNj0Rs8T{}=TU`S}A32m$8.2>AOR_Z1HL4f+KQ5d-$(3Hj;(8vOSB0}T8N3+M+98w30(BLw~a2=M*!{Rs`(`~.=|_6q+93<d5E1MLU{2mb;V@f8&f^7s1_<O>J~@BRV<6axbT1OfE&0{`p&4fpv82m190{qGU^`2-936b<(U1.~X;1LFJ)3HSjM{|pi#4FnDg3j6H<0{jFI2LJK@_wW4u2mb{10}A#5`UU.E`Rn%a`~fNE`1%0+4FmQJ@DURJ3gz+G^$-F31MLC&3itgQ;{fyq1rhW98wvao1>_JF2j1xO67~HB`tb}ABLW-&`V<BS{0H|I4dnz1=lT8!2@>`0_2dQm1pEaO.G^*_5E}RW2>Jd9`}qJ7.gRK0^854*`|bGS1rF-$`ws{C65$aB^#cn70|pNj`~2|f^Wpsj83PO%1O(#e`xq1%1pEl|=>`kW_W}pq_6!R40t*NA^zIPs76SAE<^lx+
01^fK.(X{o@B8!F_7C*~5BCJ|.Dz`z_ZRL1_4)1q0rvJ65DEb82Lt{V`2X_+4+q@#0P+a~^!5G!1Nimx0`vXy5Bd57.fUEo1swtT`x^8T2L=!9{P^Sf<`.h)^aTe8.d%u;*Y_0&CH4UQ_x|t&`u_O`>-YoZ`|=R=0|xvJ_Wcq01`GuA8Ver*`10QsBK{5i`3DX03lIJl7WfYQ.)VSv=LP=m{_`Ia3jF~A4C4X~{^t@G0rUe7_xS+*|Lzg`1Mc_*0s{cx3k.DB((eWY75)PP{PX+<3i1yh3;z)D75euM3j7A`0S@r}AMqXm0QL0n=OG6T3j+NE{s02&(*yzG5c3E2|LqhJ;^Oz#2>SmL84w5y;s)vO.;ZvF83pwJ6&CIE>JA|J=j;#I`11KB4IKRL1Re.p^z#k{^a2O}`1J3`+#Bf)0|fpF5Ap8=*bpi9^AG9g0`mCw{s-~@0N.@%{Q.5@1n3as0SN{V@aX>x`s~*V2.zZY7XbF<+5-Xo`vwC1@c{Y)3h.C%1`-bE<<IW$4fO!<==JOo2o3c5{`D313hn{!4D9{^@bvNs{`VLA5CZ59)C1r1^Z^L..DYHa_x%0^3hDg(0P7h3^#bky*$EHzB.uSs83hpY{09m4`vn5<3-|pA3hfCL0QMZ|@dyAI`U40C4G;9}4fgy1.f.`b1rGG<+yv.U{PFGg|NIy0|M>Xc5Az2K_Ui!h`Tht83+Msz<^&i3{rdO=.d28l{s9L52^k9*_4)Dx@%;1k80;AG7z98N65{n42LI$G4F4tE1sC-E4-4KS_|en.1p(v-_YmzM_683D(GL9n@B<<m|KbP%`SkPw1qs>.6f6S.9mm1r4H4+{58oQy01f!V8VULN9PK_C`}qj`1@{{J3<wD21M=Da01^!M1Q7oX0Q}|)0pb1*_6P_D>hlr*_5%e60owHt{{`&@7zFq1_x1|z@DA_s.hg#.4g>-FBJu|f0}tl{{Sp2N^926~3FYYn2J!n7{3{6w_y+F;0QTS!
`uFuJ64(|3`3dp%_Vwu7{`TSb{|piSD)S%v6!-fU`41Bb9QE$`3IyT-;PL<x1_1>P{~!kQ`Vax^{TT@p^ylX95&{JU^X}*^3J>Dt2lW8d`}hzF0R#gA3k4PZ^#RNO{t)p1{rB($2nh})1_=ZP3HQSX&<zar>jMS=4g2r^(-O4>@DT_V.j-UH{Qd_43Jn7P3FZI_69@YZ`upbtH|rDd3nc(L^ZW1t{_7141LzF;.g;<=`0@)1_y_C(==}ui^$7L^1nu<r4fON.`u_DC{_XVU4F2l@|L6qx{P*Jm@9+=.0tNW#@$e7;3JVkd3Iq)f5Z3|;81xej_!;Q>_4w@n5(xVl.+Ez~<^k>L5&ii96do1y`0NAq@eK<G`vv3a.HC2._x$+v8T|zW5b69G@dW<|3JnqpA{7ts{`vXv^zsG){r&nA_tX_6@Cf(@.h60;7XAGN*4_FKChhe65DNhZ{s{^B*YWP+6ZQ-P1^)En2JQIw7X$<e2mkyW7YgqF0Nxb{1_~Gp@df`M_5t<i1^wj@3Jdq}{qq3_0rm*}6Ymn}@%jY#@%r)g@cq;C`2PI#^7{n)0t@x*3;X&B5(V)2`0(@v.d|;(_Vdvh0PG9@{RRLA^z8l#1.mC;`Sk4%1p6ic1_%i7{r~m{`1bJy74QD.2@&({1QP=L0Sy`z5C-Y`<Ol@v^U4Ja2KoZ~1OpBV`T!3<@ALlw4h!w..$!GT1Qh`G@%1VD20_>)8UO9u00{c-`5XV&`{(Bk.Ca_8%Lx+a+5`9i67BaC&i&H=_U`Tj+c5U|.Gf}C`1<kx8UY0a`tSYc{}1IG@$m~70tn{s`Tq.A`|%g+`T77C^$FW06)-m6!6MQu7qa)_%nKhZApj2_2@e7b3j+N++2;5b8xraK{{{yN0qWli.eORe@(%~U7xV-4@$vfl{1g)P0Tm7X_aFHC0T2NBAMx=93=0q*.EmTi2onVP3jG@O2<qDr=l&WG<NWa|`Um#@^zq~T_Xh>|`~mOr8Uf$~7wP#B
`0D`{0TlP{{s$Bb2n7!c7629J_x1G-7zX$M`~(LJ_zDUl`}z&*`TG0<1nBGe5fk$E0Oj-w74!e.^xX#)(+KYY4IJeM0|5;54+sqp4eSp14h!`W-Ov^o@%;(~`0+5.`|AiO6b=vc))WB#CH@Hm{sjW>^ydBY4(09)^$rjh66^{F8{_a43N`%7{qoEk_~jD{3;^N)0viSc8TkkA-q!p(8Uh~$_42S8)xq}.4.-I>_52X@2Hy}T`_bg=^BWBk`rG*t`Va{3{rLR~{1pWl<pBy7vmz_<3JMDR1Pl)f@*VZ;{rC3%.gJGc1=;He2.GA}_a*o4@c8%i7Y^tF6z~cL-stiG2KWRH1OxQ(00$B95&Z)K6#gLz+XMvi5A*sH2^1g${Phv-{qYL=2.r<#{`T.<9T_VC.*jb.D+B@x;`9an^!MNi-|_eu`T6`1{`v{z_4.lx{}S{M4eaU^{nO~^.gbX!F8lBV0TuE33l}3T_Y.RB>hc2!3F{6G00#Es.d0kj{qzGJ3;_KH0te_IHv|Fa;TiM^;0Flz0s;OD4h!A``U>gu>)-MT=nD$Y{^{le`0DNI1NQXw4fGBR5ESt6-`&prA5A7jAo%p~{2}TK;nvj6)ad#H6Yd2G3*-Rz_XF.h.E.G;1nTty2>1c`4+{GO_9xE){`>#{>i+Eb2@nDS2LvJ!^yc#F<qr@3@aGQ&0{Q3y4cqYZ4+jSa{umYX{R8~=@&M-P<q7l$03ZPu9sdFR`UwO76Y&Gy3h3tm`SAJh1sDVI7#$B57Vs7a4gK~0_xu0<2LS#92L=BB2Ke*-{Py@9{R{*L{}c%f2LSl@`vV&O_Xz~|`TY_S5d{nh2niSr{|WpR@bCK)4Daw4_5>dC3-SZ%77HC40^~0kBNy)Y0qp1T.*i-l6C(5A6c7yw1.B+qGZo.c1m+L{8~q3E@z*FE#v9-f*Bcux{uB521o9g5>E;Cd5f>Q>+UfKT@e&i.5zgn`)b0W3.=ciWAO8OW.&J&*<>.#<+5Z3z
0Qv&~_W2Xu0pb7>2j21QDfs>DA=b<43I7`^6v+e|1lRim_5keg>;(GP5a{{!;rHIk5bpBtLj@o*9{3^M82SM6^|mQ50R{2q2^0AU9QE_..Fj4d`w02^t`qp>2L}89{.YjM3>F9Y5(WMY{PGqD_W#`m8Tj!W(Ea$)``yy|@+sR6_}wZ99~=A%(kBMe=PCCV2nPc9-Vqi00_O4T1o<c.-s~+E1p*Bj@D2y!.FR@8^AZOA9{Ust@9it;9_A.a_wVTp9{BR~_4.`g3H#my1>zI&>Hi!9`y1;B8|>=p8S(=U-wg`nA^zO>-54P1`t$b``ywF#{3i7j`R4QyKKm9K8W{RG-1-{%-3<f}`r!B^1>X4*6bCL6;R-J4;r;9c=o9++5dj46_4)Z72^2x`+~EU40@T<r;S2x+0S5*8{16n}9}oNs5dH}o5d6(K1OgEt`1$o3`tR!b<J{~010vSn@BQ>JHx~Bt0`VXF^$GOa^9Baw=lA|56aM}M(*Xt)_7e^S2pa.m1PkjC3hoF95c=E%3=8-R2NDSk>I4n-=K=lo`3.vJ1n2}G@be7$;0FiX_5}U-|MwW-5&i`E69@|r4EO{D`x5vO0`dI+^6~Tj9pnTL@#r..AQRp55%=~KLq!+j3l1Xs|Mxoq_~jh)7wYpe<l+(z3k~)64G<RZ1@QX>^a0)t1m*4F{3Ig!7a;u(69D-00L%RV@&O6%5&-G}|NkA!4Ho+f3hXWQ03#0&Ciwai3l{w!8~p9~8UF_h@C6g.4Gs4D`3v~~69Etr+6LoH`RUQ)4E*H&4)G2U1MeOV.CAUe4&)Og{Qlnk6aNA0<mUke.*Q-<6bkYi<Oc~F4FUP.4*.Dq{toH({s#x_{~h`j0P*tq`U3zd1TXvq{P+zV@ckVV_U;rN8SxGO1q}Wl4+s(t`SJ!9@bL2i81DxR{P+s}8U+C52>t!=5(E$9.iKV5_U{Z9{r36x1o90B^!FJL`t=*~_u=LH^#up|68r%5>+azV{`%ex1_jOd
@9p3RDJAeK_WbT3`~C.3@Bje&`tt1;<n{g!<q{3w3kT>5_WT_F^X~@x2k-Ox<qzZW3G.gc{Qm<ACk_n<Gyw_|{|Va|@$(.-*bVXc>f!U)2I%w>`3.6i-sC9wDbVHw_6!Uh1^EBn2>bH-2sGdM_wx(r{lGT~-t+484(2BZ1N#LE7SZ_#`WWW#1q<B)0|NdX4GrQ368`}S_2U2!.*jY.BK8j<`4#pL^X}{K0pZ~T2=Vy->Id`t.fUBeBmw~q()rr@5&72h=nm8X7W.-I`ULa-`uPJG.hF0&{1_4x3I_89>I4Af^bF$u4-NkmAO8yp<`DP({U87N{r&Fo{SgQ30t^!T^6>%-1rhWJ2K@OM@B;t)1PSf!>;>>43j*E!.fw!6;qLD8{`nLL2_fO@4*%>C-XabO{Q&.l@$VJ|7WeD.^zQKjHTLJ(.H~99{0Rr>`40I32._Y%E%*oX{rL1A;LPz(=LrcX;3fka>-hjC-n`-A<pTHG@)hmz8~7a(@ecLs2@~}L`wJ2K4fg&N`Vs#C=.(}Q4kZB(0UHA6`uq+W{{$1&=k4Se-4PBB=o1Yr9r+p`4guTpITZX2#uDlb2.7`Xy$k&21q=fb4-)_i_yO<r.&u5y%Igs9><btG3l0tF`T_zT`TY.F2Nvz_@Eq#W7byF|_XOG!.ic(DB>Ech3.b.a-|Pk2@*5uq7z+&Y.CIJ9`3&_41.~Lq0r=.v1{3@G4gCTh8R`b_|M&y>2pJOu`tJJl.e7Kl00;^y<O>w~_W0QA4EG20^$+O~{OAWD`1TPW*#_zS{S5FD{rLwA4H4%94EPG)BY`&{*aq<u{qFYX3KZ)N3<Uij86M&4^(N^KBMK|-`x4W{&F<&r6#3v0@em0M3;+P^_XH6C1^E2i3jg).;{*HE_UQ-w2>k{C^zHTW;{O#E_!toq@Ae!B7vmY`2n6%|8vx@7@C)+*AP5NO^!5A*8ut.#@)8>g2H^|^{v+xY7x6U)0Ou0y@eu(P`RfPv>ID%600#E}
`2G160P+yq_W$=05(Ene1P&tFBl*_%=@1Co1pxK>_5cL.0uCD`6T1ETH|zNK{s<%p|MdJ8`TqG3F$@v(^Y#4f59R+H@%j+l3<BTa3<U%d^zriB1o-j%7Tx^`2>Jf=1M~P43;hcg{O$AZ1p(#){_px01n3k8_5B.E{{0Q}0s0OF0OuPA2o4Sn_UG>V68aY#`S>6S9PR`80NpM33Gwm&^9uj)1n&^$2<HF~@!$aU0{Qm$4EFEs>;(o7AouYF.)45E6&V%u2rBOb2nOx<5d8q=3I-Mb4)*>44eAuo<N5#%0wd}45B&la7y<A7Ch-IU>iY=*3=JUc1^(g<0~h!k*agZ~vore%`xF88_b}xC4igO&_zxBP4)g38CiMT|1s.nm1^g5j5fca$^Wp&W;_wLv#mX4l{0A=G@#X;._671a1Nc(#>+uC0*$5N{1p)r{_394Z0`3>%6bcFU1@O}#_wWG+665;<4h;7P0qXYh8SMua1M~Ru^8!J^*ZwEU%k(Jj3_JAD2L~3|^8p$S_Z1ETNfR6s|Lh3^_xAeu0rLX@^6TgU`|JYn_bCkb_Yv72<O1gl3kdc43(Ncy^56O1_tM2o=nVrE2kHhQ2=)0G&=nBk2Mr484ebjD9|!yn5C0YS2K52$0wDtj0sIKw1ql$_5}P9K4dM3!1.CU)4FmiZ@8kg;|K0Ho814V#5fTUV8XWck_Wkeu;T9eABpTuE3l<sp^XSpx``_mV0q+3q-0BDP2l4z3_zL.R_VDr=`1<n&2ki^<0uCD#+VcPP.D7Qo^$`B}.f4D.4ebl=^yvHo9u+4H{QU.b{ulW43G52j2>{9s^ZWqq4*dW9==tdL0{jFC>I.%10Qvg_2O03!2K.*i1S$<9{1pM~$om8D_y-{g0rKeu`vL_U4e00e`w!s+{1D*|2=)Qm_x<t+`UD5`{rdpe1rZ1e3GVU#@dxht0x1*.=n)zE7yJzx.9(3w9^WJ9*ZchY{=-ZvCJ7@0(*!8g4D<2t^aBPT^b7PX
{Q&vr_w*SI0tyZN3Hk!@_Wc429PS7d3GW8y4;Tds2mmDW@c#<->.jZI9q}gc<3I1v5(OXm*a_g}<pKTz`s~~k;N2MBGZh8m5A_!T{{Y<q^z9t|0`LX|5$iA{4zu|P2.PBXBMt)z3*i3_0|WWt@A3Hj2@nwI0_E!O3GVmY>hbv8_xJki`26qk2nY=f8~6+E0ssvF4hGvC>mvT}_ze5{`2YzI6(9`l66_8R2m1jK`r`2f0rmI#`u6S{_Y.i}+5Pbn`}p.^1oZmg.GOj.4;1j<5eoDh-TnF*6At|K{0RUf=HvDN^$7X;^#$z).BEda6$SJH6dmIVANKSR^z{tb73LNA1^WF100j#Z<nj>^^8*PU`1>6F.JEWM0Riaf2k`>|0vhfU4-FIk`}P(A67}s111jYm^$`yV0S)i}3IqQW4*vw|;lV;E-Xa4a_yFMW+Pv4>1{V`K`vNWS6A16.02|Tw7y#$$@d67Q^#bPc6!Q.=_S*vT5%&7{(hvpp_TS|8>)sg{0}Kk~CjtHl4iP5<0~iU%{npkO<NE*T@%#(p>Ja7g#Rfzu5I6O-5BvoB4ix(81M&L#3;7it4D<yS|M&YB2@Vwu1PKZB1nB)7@f!Wp2JY$h0|*TR3IO}w{P6_)6cq&-_7~|2_yy.a<M0;t2KWyO|KkAd{`eHv`0V@S_4e%t0~h)Q<}CdO3gr>~B>g7x^z!=j6!--M0RY<e.fD7)2><Q$3iS5x0sQ#`^cnm3>J$z63iIXs1N{LF`1An^7Uc!K;0y^7`vVvM_WSkx>l6d`5&Z<^3*z+w2^0JE5%mro`TqU.7xxqw3Gn*+_5$kV^7Z@s@%IAu0|E^H{|*!n4G8=R1M(6I0|piN00SiB`3M61{rw0O1_%)N6AlI}67dWL7y<qB0|zz)Al~jA*ytP)0O<n(8}kPK1P|&0=HmJg1N#H>F6!1X{OSqx@A.G=1oHVE4)y&D8tMx4.7;mqC-ofz3n&fn{|f%_{PynZ01*217XktT1M=_%
4c!.O^br98_w)AJ=^g~{=m7i.4G{tj2@~}4>=h#k4EqV}0|o~a83gnA6XFIA6!q```4j#L|LOes`R)f12@Wg~{2k`c0u0{%9ws3UANvC~77GCg2>18+FANmI7y$J1.(!P+4*>1y02A;Z^ZL^V6Xq2v@7)#*_Z$Na_xtVn00RC93jOc`.(hl=><9<)5&-l5^zRt^0sidy1ONF3@dN`1-}nys=kf8~>Hhoi.fMHGC=KK!2leCr1n&JE3GoU7`~4dN.hE.g1qJ610s`GD7}@VE+Vjo^>kA7*A1DkC%GKr.-vbN=86^Ap=<f&)+X.6W2lw0~5$g~5`Xwm-@CEZSLh$hW.)u)^_ZIH~{t*`Q2>v7L74_u!.eH7z8V(Q{.hxzm`QQKp{|.;W_5k7w^zHod1_2-G|Mv;~1OM&t5CsD60|E@>{|yup3GoIh11IDK59}TkDD.gN5&-rD^Wf>_=Me)21^xB+^6d5i1Lp(#75DuA3IX%&_xubE-tqVq2omrt^Zy6y^bP_1)9CW|5D@zl*Xalb2J`pt{QdUi3IF5x4gdWV;Rgi)2+02p6zBHw6WR^.{s|HU`}*Po<=ylu5*_sW;Q{{*3jG-k6aM=S{Obe^1N8vw90TtG{1E~Q0t56E8T}Fd00QUx0WsR&(*o=5;sz8U&@dF@{sjs@@glqy<*p$4{3Qi7Aq3C%4d(g<1qJ@_{tqtY1r-e0+Wr&i`VIo<>=Et`6agU_4-5wmBJ~pV-w^lp9tH~t4gUuM1`7NCAr%DT0s{p966zZK.C0g>2l)dG3l;hJ_zMR78|M%R{_qLe5d81!{pJ7>69p6m4G9Po2M7-q3Iz`L3K#1B7d99$.f.H9_742(-XH=O01pfVBl|4dAp-{M^DpxM><;|`4*vfH4*L-80P*|)5CaSf0T2la4Fmt;_5$<k2<r*^4DJFB=k@jc<PP}^4d@05.gjZG_VNV%{`MmA`2!OI8S(rI0sZIq=m`E681Vxi^ZFA66!8fd^!)7#{|F1`
|Lgke;Q0>y3>Xvo4*C}B>;n<f;Rp%|7w`-44f6!z00sO8{Qmn1Fa;AB(G0!t3-jsxHw+yB3-bg72M6=%$`kDS4+Z4$_ag`B;`a^(5c~f2`tk%L^#l>`|0mZB1oR2l|0&A(>HyR9<>VM7^eP_u83_LZ4j32g0u1Q*8UYIT{vG)Q-wp)^5h.Kr4b}&q1q}2100s-~5bx##5Ah2M_7(#f1NQCZALR)CAN%I|`wbibCg&9q^#JeZ5CixJ0tFfW3<&=U|MDaJ`TYDB0{RmM<navo6W$^173vWN3Gm.W=Lrnv>;oA0`Qr~S90Kj^{rlqz75@bz5(o|O3=s4B3=aJP2pj+u^!p3.1|}aC=;rVQ`S}Y8C*u9w^B.vK7xC!<^ymub_Ve})5d_oh{|Oxp4BFKsDk1g.`wRi+A^!B.|M~Fd{qMB|^ackH5Cs(+3KI.h<oEax0~;6{_Ve%o<naOu3HI>!-tp}29NX*^3<ClT7YYsbATkX9@blsZ7AWH%=KdY<>GaFs-45FC1nS`!0wm)82FwTn1_$>O>l_E`@Z|pF1qJpDAMXqT-~Rm#0uloI{s86&|NR;E0qgnb%lJ~a+v*tS<_<6m3^OMyI@BZp<K8OO@cQ^5;{O2q^$_yp>GSRI`{@JR`S<$w_#Nl;_z(B_1Q7Bl0rK<(D);>w6aNY+6%rfjCH3p)=.4w^CH49m9Tf=%2JZ0UE8yx475@+o-wz!6{OB773kBmI>jDVu4-N+a4DJ5~78C^P>Iv@Y{00&T3K8M~`|SZ1^y(Sj4GZ|^2p`}V_w5_>.*<e8_&Nm*.fw$%0tx#L4ICHm=@$SM{1yQP8wm^l=LY)|4Iu*k0u}iTD+%xw0Pg+e1_SmL00a8=1P&_#9R>RR5CY*O6&M}m0{-y%2=(#m@a5Pm3-tK6&>Z&f`3Doz+4KzY`t%GR_Wcp*zbXj&2`2RF{qPCz0SNN(2<G(y0r.Wx6Bz&d`1vdM{^}0+@eLvI_U-2I^VaL-+7AK^6cP#c{PX<<
_y_qA^Z6j<@gf}S4-O0i5(^ap^8*Cv`26A>`|Skl=n.Jx5BC=_2.+Vy.D^*REB5dM5+L{i2KWp6E9fi@_W%wF<^~4t*!}n!_WcP22KW;g_woS*2MG-C`{&!~1Off=^#t`G6crHbAodj|`1Aic4-D!3=>t3D@c-gK67>8F<Lmgw-|o`{5a!.sFDeVq.eGNP1r-bs7UJ~x9{Kbe0{{8|`1AM~=JERW_7L$H@D&aD{{jN-.Dr4$7$L^|AQ<n^=;<=k3l1Ir`V=Aq4e;gk1..Qt=JhG;2.PBO{`~C%@$Cox10ekw_Wu+I+bjm_{2K`75-ju_2=O2I_4WP+.CKKn.91-yb@LwXArtEjAk`4!%;N*e78(Z.3ik;W{`uY)67vu8B=ZRi{R8~pA0-9&@a_%+5AOu{4dnUn3;GBK`{(-e^a=.N`t0oJ5d$L}1oHLe4*TQd|MU6)@bUfi1_JB&^$`&i4-5tJ>-G-<0SoT`687K*2MGuN`uYzN6Aaq<1@`G7^8pLt`0WPx1p_bu{tqq&1pfHy{RIQ~<@o9Q|Nam1{tf{Y<Ou5j!!iF9BOU|*-~0se0sr&t5BeYS1QZ16-WbsgD)amB2MOQ#0Q(6D2o@6i7XlCG_WTOO>-7@s1QhtT<K+U(@9z@Q.Cbv;)DjT~5dQ=D1PcA`{@@e_;2IbZ@bmupB9rp`4f^o<^z;D@3-}EZ2LA>C5%&r6>F4to.dJUm_wW1{>HP%=F#+Zh*y{Z#`RD%e^7r`h{R;vH`4tQL7773T.&Rn1_7LRr{00y9_8a^K5cUB1_W}F}{_z3;{p{Nl*B;yRNy!}y(f9B6@BR!ICGOq#Kmz*u5&{4C2^ZD$*8chn008Xy`u_;u4i*Fk4)qTZANv397TWU%A@Skz0}lA={N(lj=mGfn&*&@a3KSqD#J=S4&b!L<=g|x#5g#S(^A7L&2N4ef{O$h<1N#RL5(y9e@Du$N@8<XtA~hNu@evX2@9^*m+W7|.2JGx390=$OBpKfv%M#`V
%+CWF3n2+F{UY!x6chmh{1hV.)B*4S`q&Kq1_|>54gT^32.YKS2@((*&+Q!c3I-774+#75<_H4$>@4&f`$HY>=QbGe0xS*}4blVa`0)MT((VP$.CuNM2^aX{>+BU2^$q#r{R9~k.C0kX>F*K`+UFD%>$Mv7>Idrt`|Sh*00jf_{~7ZJ=LHEB1_=BH858yR{`UF^{PGD7@9`A|1qlb|.+6d<_x=VDBi9f5{Q~v|8T|_T_yqmu0qYJ80tNsr^#lnA4g&273IF#A>=5_p0TAW`@7KBy>Jbd**9_zy91bfc1~l#L5Be4wD;VzY2e<nG`V<rX`2Y+0`|$7z76l9=0w($O0sjgG`|aZh00R*C{s#aK.)b.5>-ZN)-uw+7^BBu0<N&}G>@wURHwN.m;@bDq@FVy53k.t83KHf3(i!Xz3;y{C`Rn`y_W>dL<n#Ry1_%%b7xDe_B=r*e69C!&0UYK8{|fv9^9}+N9rN=50~78a;O6=Q;|Kf~0Ui.p4HOOL_~hLI_5%F=3I_x6|NImL^a}g.{R;vTBMuMe00aN^4C)E$3-JQ!0RsaQ_Y3&~3k31{{~6^R3+4Ip4+{nJ`{fGw1pNmD3-R><^8XR~5&;wZ7y1GNGzl65`urOKBmeaJ-WB}@2.O^L1`GBS.Cs|R`Rxb}5fTI(;_CMd=MC-c-{S)Z-4FO1`yc=w.)mHn3kM7T8VUOd2kSNO@-g`PBKh;s>n0Q07#0r*`|$@5^Y;wq5CHJ~0}1&X.e5(I`}+Rj.h6X_3kT@w-Vp}v|Lpnn.+)$x=l1;y4B!0`=Nl*k`Udj|1Plun.fm`;2M+Ju`Sc0_4j3Bc4-5tm
)B85";
}
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>
namespace v3{
struct PuctParams{
int max_depth=12;
int min_depth=2;
int fixed_sims=0;
double turn_margin_ms=6.2;
double first_cap_ms=1150.0;
float c_puct=0.75f;
float fpu_root=0.05f;
float fpu_inner=0.15f;
float pol_temp=0.75f;
float root_beta=3.0f;
float root_uni=0.02f;
float nn_val_w=0.850f;
float tac_scale=6.5f;
int path_avg=1;
};
struct PuctNode{
int32_t visits=0;
float total=0.0f;
uint8_t n_acts=0;
tank::Cmd act[25]={};
float prior[25]={};
int32_t n[25]={};
float sum[25]={};
};
struct PuctEngine{
static constexpr int POOL_CAP=120000;
static constexpr int TT_BITS=17;
static constexpr int TT_SIZE=1<<TT_BITS;
std::vector<PuctNode> pool;
std::vector<uint64_t> tt_key;
std::vector<int32_t> tt_val;
int pool_used=0;
DistCache dc;
RootSiegeBfs root_siege;
int last_sims=0;
float last_root_q0=0.0f;
double last_avg_depth=0.0;
int last_max_depth=0;
int last_root_nodes[6]={-1,-1,-1,-1,-1,-1};
void init(){
if (int(pool.size())!=POOL_CAP) pool.resize(POOL_CAP);
if (int(tt_key.size())!=TT_SIZE){
tt_key.assign(TT_SIZE,0);
tt_val.assign(TT_SIZE,-1);
}
pool_used=0;
dc.reset();
}
static inline uint64_t local_state_key(const tank::State& st,int tid,int depth){
const tank::Tank& t=st.tank[tid];
const int p=t.pos;
uint32_t lmask=0;
for (int d=0;d<4;++d){
if (st.grid[p + tank::DIR_DELTA[d]]==tank::EMPTY) lmask |= (1u<<d);
}
if (tid % 3==tank::FAST){
static constexpr int OFF8[8]={
-2 * tank::STRIDE,2 * tank::STRIDE,-2,2,
-tank::STRIDE - 1,-tank::STRIDE + 1,tank::STRIDE - 1,tank::STRIDE + 1
};
for (int k=0;k<8;++k){
const int c=p + OFF8[k];
if (c>=0&&c<tank::CELLS&&st.grid[c]==tank::EMPTY) lmask |= (1u<<(4 + k));
}
}
uint32_t emask=0;
const int tx=tank::cell_x(p),ty=tank::cell_y(p);
const int eb=(1 - tid / 3) * 3;
for (int e=eb;e<eb + 3;++e){
if (!st.tank[e].alive) continue;
const int dx=tank::cell_x(st.tank[e].pos) - tx;
const int dy=tank::cell_y(st.tank[e].pos) - ty;
if (std::abs(dx) + std::abs(dy)<=3){
if (dy<0) emask |= 1u;
if (dy>0) emask |= 2u;
if (dx<0) emask |= 4u;
if (dx>0) emask |= 8u;
}
}
uint64_t k=uint64_t(tid)|(uint64_t(depth)<<3)|(uint64_t(uint16_t(p))<<8) |
(uint64_t(t.hp&7)<<17)|(uint64_t(t.level&3)<<20) |
(uint64_t(tank::can_fire(st,tid)?1:0)<<22) |
(uint64_t(tank::reload_left(st,tid)&3)<<23) |
(uint64_t(tank::bullets_out(st,tid)&3)<<25) |
(uint64_t(st.star_mask&7)<<27) |
(uint64_t(lmask)<<30)|(uint64_t(emask)<<42);
k ^= k>>30;
k*=0xBF58476D1CE4E5B9ULL;
k ^= k>>27;
return k?k:1ULL;
}
inline int lookup_tt_only(const tank::State& st,int tid,int depth) const{
const uint64_t key=local_state_key(st,tid,depth);
const int slot=int(key&uint64_t(TT_SIZE - 1));
return (tt_key[slot]==key)?tt_val[slot]:-1;
}
int lookup_or_alloc_tt(const tank::State& st,int tid,int depth){
const uint64_t key=local_state_key(st,tid,depth);
const int slot=int(key&uint64_t(TT_SIZE - 1));
if (tt_key[slot]==key&&tt_val[slot]>=0) return tt_val[slot];
const int idx=alloc_node();
if (idx>=0){
tt_key[slot]=key;
tt_val[slot]=idx;
}
return idx;
}
int alloc_node(){
if (pool_used>=POOL_CAP) return -1;
PuctNode& nd=pool[pool_used];
nd.visits=0;
nd.total=0.0f;
nd.n_acts=0;
return pool_used++;
}
static inline float terminal_val_seat0(const tank::State& s){
if (s.winner<0) return 0.0f;
return (s.winner==0)?1.0f:-1.0f;
}
static void init_node_from_logits(PuctNode& nd,const tank::State& s,int tid,
const float logits[25],float temp,float uni_mix){
tank::Cmd list[tank::N_CMDS];
const int n=tank::legal_commands(s,tid,list);
nd.n_acts=uint8_t(n);
float mx=-1e9f;
const float inv_t=1.0f / std::max(0.1f,temp);
for (int a=0;a<n;++a){
nd.act[a]=list[a];
nd.n[a]=0;
nd.sum[a]=0.0f;
const float lg=logits[list[a]] * inv_t;
if (lg>mx) mx=lg;
}
float z=0.0f;
for (int a=0;a<n;++a){
nd.prior[a]=std::exp(logits[list[a]] * inv_t - mx);
z+=nd.prior[a];
}
const float inv_z=(z>0.0f)?(1.0f / z):(1.0f / float(std::max(1,n)));
const float uni=uni_mix / float(std::max(1,n));
for (int a=0;a<n;++a) nd.prior[a]=(1.0f - uni_mix) * (nd.prior[a] * inv_z) + uni;
}
static inline int select_act(const PuctNode& nd,float c_puct,float fpu_pen){
if (nd.visits==0){
int best=0;
for (int a=1;a<nd.n_acts;++a)
if (nd.prior[a]>nd.prior[best]) best=a;
return best;
}
const float sq=c_puct * std::sqrt(float(nd.visits));
const float fpu=nd.total / float(nd.visits) - fpu_pen;
int best=0;
float best_u=-1e9f;
for (int a=0;a<nd.n_acts;++a){
const float q=nd.n[a]?(nd.sum[a] / float(nd.n[a])):fpu;
const float u=q + sq * nd.prior[a] / float(1 + nd.n[a]);
if (u>best_u){best_u=u;best=a;}
}
return best;
}
static inline tank::Cmd fast_rollout_cmd(const tank::State& st,const DistMaps& dm,int tid){
const tank::Tank& t=st.tank[tid];
const int p=t.pos;
const int seat=tid / 3;
const int st_idx=(t.level>=2&&st.P.level2_steel)?1:0;
const uint16_t* atk=dm.atk[1 - seat][st_idx];
const uint8_t opp_base=uint8_t(tank::BASE0 + (1 - seat));
if (tank::can_fire(st,tid)){
int fire_brick_d=-1;
for (int d=0;d<4;++d){
const int dd=tank::DIR_DELTA[d];
for (int c=p + dd,step=1;step<=6;c+=dd,++step){
const uint8_t g=st.grid[c];
if (g==tank::WATER) continue;
if (g==opp_base) return tank::cmd_fire(d);
if (g==tank::BRICK){
if (step==1&&atk[c]<atk[p]) fire_brick_d=d;
break;
}
if (g!=tank::EMPTY) break;
for (int e=(1 - seat) * 3;e<(1 - seat) * 3 + 3;++e)
if (st.tank[e].alive&&st.tank[e].pos==c) return tank::cmd_fire(d);
for (int a=seat * 3;a<seat * 3 + 3;++a)
if (a!=tid&&st.tank[a].alive&&st.tank[a].pos==c){step=99;break;}
}
}
if (fire_brick_d>=0) return tank::cmd_fire(fire_brick_d);
}
tank::Cmd best_c=tank::STAY;
int best_d=int(atk[p]);
const bool is_fast=(tid % 3==tank::FAST);
for (int d1=0;d1<4;++d1){
const int p1=p + tank::DIR_DELTA[d1];
if (st.grid[p1]!=tank::EMPTY) continue;
if (int(atk[p1])<best_d){best_d=int(atk[p1]);best_c=tank::cmd_move(d1);}
if (is_fast){
for (int d2=0;d2<4;++d2){
const int p2=p1 + tank::DIR_DELTA[d2];
if (st.grid[p2]!=tank::EMPTY) continue;
if (int(atk[p2])<best_d){best_d=int(atk[p2]);best_c=tank::cmd_move2(d1,d2);}
}
}
}
return best_c;
}
tank::Orders search(const tank::State& s,int me,const NnueNet& net,const PuctParams& pp,
float out_root_pi[6][25]=nullptr){
if (s.done) return tank::Orders{};
pool_used=0;
std::fill(tt_key.begin(),tt_key.end(),0ULL);
const double start_used=tank::budget_used();
const DistMaps root_dm=dc.get(s);
root_siege.build(s,root_dm);
auto eval_leaf=[&](const tank::State& st,float pol[6][25],bool need_p,bool allow_delta) -> float{
if (st.done) return terminal_val_seat0(st);
const DistMaps& dm=allow_delta?dc.get_delta(st,s,root_dm):root_dm;
const float vn=net.forward_dm(st,dm,pol,need_p);
if (pp.nn_val_w>=0.999f) return vn;
const float vt=std::tanh(fast_tac_eval(st,dm,&root_siege) / pp.tac_scale);
return pp.nn_val_w * vn + (1.0f - pp.nn_val_w) * vt;
};
float root_logits[6][25];
(void)net.forward_dm(s,root_dm,root_logits,true);
int root[6];
tank::Orders base_ord[2];
for (int i=0;i<6;++i){
root[i]=alloc_node();
last_root_nodes[i]=root[i];
if (!s.tank[i].alive) continue;
init_node_from_logits(pool[root[i]],s,i,root_logits[i],pp.pol_temp,pp.root_uni);
int ba=0;
for (int a=1;a<pool[root[i]].n_acts;++a)
if (pool[root[i]].prior[a]>pool[root[i]].prior[ba]) ba=a;
base_ord[i / 3].cmd[i % 3]=pool[root[i]].act[ba];
}
if (pp.root_beta>0.0f&&(pp.fixed_sims>0||tank::budget_left()>pp.turn_margin_ms + 4.0)){
const float inv_t=1.0f / std::max(0.1f,pp.pol_temp);
for (int i=0;i<6;++i){
if (!s.tank[i].alive) continue;
PuctNode& nd=pool[root[i]];
if (nd.n_acts<=1) continue;
const int seat=i / 3,type=i % 3;
const float sgn=(seat==0)?1.0f:-1.0f;
float adj[25];
float mx=-1e9f;
for (int a=0;a<nd.n_acts;++a){
tank::Orders o0=base_ord[0],o1=base_ord[1];
if (seat==0) o0.cmd[type]=nd.act[a];
else o1.cmd[type]=nd.act[a];
tank::State z=s;
tank::step(z,o0,o1);
const float vz=eval_leaf(z,nullptr,false,true) * sgn;
adj[a]=root_logits[i][nd.act[a]] * inv_t + pp.root_beta * vz;
if (adj[a]>mx) mx=adj[a];
}
float sum=0.0f;
for (int a=0;a<nd.n_acts;++a){
adj[a]=std::exp(adj[a] - mx);
sum+=adj[a];
}
const float inv_s=(sum>0.0f)?(1.0f / sum):(1.0f / float(nd.n_acts));
const float uni=pp.root_uni / float(nd.n_acts);
for (int a=0;a<nd.n_acts;++a)
nd.prior[a]=(1.0f - pp.root_uni) * (adj[a] * inv_s) + uni;
}
}
struct Visit{int32_t node;int8_t act;};
Visit path[6][24];
int path_len[6];
const int max_d=std::min(20,pp.max_depth);
const bool is_first=(s.turn==0);
int sims=0;
const int sim_cap=(pp.fixed_sims>0)?pp.fixed_sims:(is_first?95000:18000);
long long depth_sum=0;
int max_d_seen=0;
static constexpr int JTAB_SZ=2048;
uint32_t jkey[JTAB_SZ];
int32_t jn[JTAB_SZ];
float jsum[JTAB_SZ];
std::memset(jkey,0,sizeof(jkey));
double root_v_sum=0.0;
for (;sims<sim_cap;++sims){
if (pp.fixed_sims<=0&&(sims&15)==0&&sims>0){
if (tank::budget_left()<pp.turn_margin_ms) break;
if (is_first&&(tank::budget_used() - start_used)>=pp.first_cap_ms) break;
}
tank::State st=s;
int cur[6];
bool expanded[6]={};
for (int i=0;i<6;++i){cur[i]=root[i];path_len[i]=0;}
float leaf_v=0.0f;
float path_sum=0.0f;
int path_cnt=0;
bool got_val=false;
const int min_d=std::min(max_d,pp.min_depth);
int sim_d=0;
for (int depth=0;depth<max_d;++depth){
sim_d=depth;
if (st.done){
leaf_v=terminal_val_seat0(st);
got_val=true;
break;
}
int n_new_node=0;
int n_in_tree=0;
for (int i=0;i<6;++i){
if (!st.tank[i].alive) continue;
if (cur[i]>=0){
++n_in_tree;
if (pool[cur[i]].n_acts==0) ++n_new_node;
}
}
const bool any_new_node=(n_new_node>0);
const bool stop_here=(depth>=min_d)&&(n_in_tree<=2||any_new_node);
float pol[6][25];
if (any_new_node||stop_here){
const bool need_p=any_new_node;
const bool use_delta=(depth<=1);
leaf_v=eval_leaf(st,need_p?pol:nullptr,need_p,use_delta);
if (any_new_node){
for (int i=0;i<6;++i){
if (st.tank[i].alive&&cur[i]>=0&&pool[cur[i]].n_acts==0){
init_node_from_logits(pool[cur[i]],st,i,pol[i],pp.pol_temp,0.0f);
}
}
}
if (stop_here){
got_val=true;
break;
}
if (pp.path_avg&&depth>=1){
path_sum+=leaf_v;
++path_cnt;
}
}
tank::Orders o[2];
const float fpu_p=(depth==0)?pp.fpu_root:pp.fpu_inner;
int8_t chosen_act[6]={-1,-1,-1,-1,-1,-1};
int32_t parent_nd[6]={-1,-1,-1,-1,-1,-1};
for (int i=0;i<6;++i){
if (!st.tank[i].alive) continue;
if (cur[i]>=0){
PuctNode& nd=pool[cur[i]];
const int a=select_act(nd,pp.c_puct,fpu_p);
o[i / 3].cmd[i % 3]=nd.act[a];
path[i][path_len[i]++]=Visit{cur[i],int8_t(a)};
parent_nd[i]=cur[i];
chosen_act[i]=int8_t(a);
cur[i]=-1;
}else{
o[i / 3].cmd[i % 3]=fast_rollout_cmd(st,root_dm,i);
}
}
tank::step(st,o[0],o[1]);
if (!st.done&&depth + 1<max_d){
const int exp_thr=(depth==0)?1:2;
for (int i=0;i<6;++i){
if (!st.tank[i].alive||parent_nd[i]<0) continue;
int cid=lookup_tt_only(st,i,depth + 1);
if (cid<0&&!expanded[i]&&pool[parent_nd[i]].n[chosen_act[i]]>=exp_thr){
cid=lookup_or_alloc_tt(st,i,depth + 1);
if (cid>=0) expanded[i]=true;
}
cur[i]=cid;
}
}
}
depth_sum+=sim_d;
if (sim_d>max_d_seen) max_d_seen=sim_d;
if (!got_val){
leaf_v=eval_leaf(st,nullptr,false,false);
}
const float backup_v=(pp.path_avg&&path_cnt>0&&!st.done)
? (0.75f * leaf_v + 0.25f * (path_sum / float(path_cnt)))
: leaf_v;
root_v_sum+=double(backup_v);
{
const int b0=me * 3;
const uint32_t c0=(s.tank[b0].alive&&path_len[b0]>0)?uint32_t(pool[root[b0]].act[path[b0][0].act]):0u;
const uint32_t c1=(s.tank[b0 + 1].alive&&path_len[b0 + 1]>0)?uint32_t(pool[root[b0 + 1]].act[path[b0 + 1][0].act]):0u;
const uint32_t c2=(s.tank[b0 + 2].alive&&path_len[b0 + 2]>0)?uint32_t(pool[root[b0 + 2]].act[path[b0 + 2][0].act]):0u;
const uint32_t jk=((c0<<10)|(c1<<5)|c2) + 1u;
uint32_t slot=(jk * 2654435761u)&uint32_t(JTAB_SZ - 1);
const float vme=(me==0)?backup_v:-backup_v;
for (int probe=0;probe<16;++probe){
const uint32_t idx=(slot + uint32_t(probe))&uint32_t(JTAB_SZ - 1);
if (jkey[idx]==0u){jkey[idx]=jk;jn[idx]=1;jsum[idx]=vme;break;}
if (jkey[idx]==jk){jn[idx]+=1;jsum[idx]+=vme;break;}
}
}
for (int i=0;i<6;++i){
const float vi=(i<3)?backup_v:-backup_v;
for (int k=0;k<path_len[i];++k){
PuctNode& nd=pool[path[i][k].node];
const int a=path[i][k].act;
nd.visits+=1;
nd.total+=vi;
nd.n[a]+=1;
nd.sum[a]+=vi;
}
}
}
last_sims=sims;
last_root_q0=(sims>0)?float(root_v_sum / double(sims)):0.0f;
last_avg_depth=(sims>0)?(double(depth_sum) / double(sims)):0.0;
last_max_depth=max_d_seen;
if (out_root_pi!=nullptr){
for (int i=0;i<6;++i){
std::memset(out_root_pi[i],0,25 * sizeof(float));
if (!s.tank[i].alive) continue;
const PuctNode& nd=pool[root[i]];
if (nd.visits>0){
const float inv=1.0f / float(nd.visits);
for (int a=0;a<nd.n_acts;++a) out_root_pi[i][nd.act[a]]=float(nd.n[a]) * inv;
}else{
for (int a=0;a<nd.n_acts;++a) out_root_pi[i][nd.act[a]]=nd.prior[a];
}
}
}
auto pick_best_for=[&](int seat){
tank::Orders ord;
for (int type=0;type<3;++type){
const int tid=tank::tank_id(seat,type);
if (!s.tank[tid].alive) continue;
const PuctNode& nd=pool[root[tid]];
int best=-1;
for (int a=0;a<nd.n_acts;++a){
if (best<0||nd.n[a]>nd.n[best] ||
(nd.n[a]==nd.n[best]&&nd.n[a]>0&&nd.sum[a]>nd.sum[best]) ||
(nd.n[a]==nd.n[best]&&nd.n[a]==0&&nd.prior[a]>nd.prior[best]))
best=a;
}
if (best>=0) ord.cmd[type]=nd.act[best];
}
return ord;
};
tank::Orders out=pick_best_for(me);
const tank::Orders opp_top=pick_best_for(1 - me);
if (sims>=80){
auto lookup_joint=[&](const tank::Orders& o,int& out_n,float& out_q){
const int b0=me * 3;
const uint32_t c0=s.tank[b0].alive?uint32_t(o.cmd[0]):0u;
const uint32_t c1=s.tank[b0 + 1].alive?uint32_t(o.cmd[1]):0u;
const uint32_t c2=s.tank[b0 + 2].alive?uint32_t(o.cmd[2]):0u;
const uint32_t jk=((c0<<10)|(c1<<5)|c2) + 1u;
uint32_t slot=(jk * 2654435761u)&uint32_t(JTAB_SZ - 1);
for (int probe=0;probe<16;++probe){
const uint32_t idx=(slot + uint32_t(probe))&uint32_t(JTAB_SZ - 1);
if (jkey[idx]==0u) break;
if (jkey[idx]==jk){out_n=jn[idx];out_q=jsum[idx] / float(jn[idx]);return;}
}
out_n=0;out_q=-2.0f;
};
int marg_n=0;
float marg_q=-2.0f;
lookup_joint(out,marg_n,marg_q);
const float marg_lcb=(marg_n>0)?(marg_q - 0.20f / std::sqrt(float(marg_n))):-2.0f;
tank::Cmd top3[3][3];
int kcnt[3]={1,1,1};
for (int type=0;type<3;++type){
const int tid=tank::tank_id(me,type);
top3[type][0]=out.cmd[type];
if (!s.tank[tid].alive) continue;
const PuctNode& nd=pool[root[tid]];
int idx[25];
for (int a=0;a<nd.n_acts;++a) idx[a]=a;
const int kk=std::min<int>(3,nd.n_acts);
std::partial_sort(idx,idx + kk,idx + nd.n_acts,[&](int x,int y){
return nd.n[x]!=nd.n[y]?(nd.n[x]>nd.n[y]):(nd.sum[x]>nd.sum[y]);
});
kcnt[type]=kk;
for (int j=0;j<kk;++j) top3[type][j]=nd.act[idx[j]];
}
const int min_sup=std::max(24,sims / 35);
float best_lcb=marg_lcb + 0.035f;
tank::Orders best_j=out;
for (int a0=0;a0<kcnt[0];++a0)
for (int a1=0;a1<kcnt[1];++a1)
for (int a2=0;a2<kcnt[2];++a2){
tank::Orders cand;
cand.cmd[0]=top3[0][a0];cand.cmd[1]=top3[1][a1];cand.cmd[2]=top3[2][a2];
int cn=0;float cq=-2.0f;
lookup_joint(cand,cn,cq);
if (cn<min_sup) continue;
const float lcb=cq - 0.20f / std::sqrt(float(cn));
if (lcb>best_lcb){best_lcb=lcb;best_j=cand;}
}
out=best_j;
}
if (s.base_hp[1 - me]<=1){
tank::State z0=s;
tank::step_as(z0,me,out,opp_top);
if (!(z0.done&&z0.winner==me)){
bool found_win=false;
for (int type=0;type<3&&!found_win;++type){
const int tid=tank::tank_id(me,type);
if (!s.tank[tid].alive) continue;
tank::Cmd cmds[tank::N_CMDS];
const int nc=tank::legal_commands(s,tid,cmds);
for (int k=0;k<nc;++k){
tank::Orders cand=out;
cand.cmd[type]=cmds[k];
tank::State z=s;
tank::step_as(z,me,cand,opp_top);
if (z.done&&z.winner==me){
out=cand;
found_win=true;
break;
}
}
}
}
}
for (int round=0;round<3;++round){
tank::State st=s;
tank::EventLog log;
tank::step_as(st,me,out,opp_top,&log);
if (st.done&&st.winner==me) break;
int culprit=-1;
for (const tank::Event& e:log.list){
if ((e.type==tank::EV_HIT||e.type==tank::EV_HIT_SWAP) &&
e.a / 3==me&&e.b / 3==me&&tank::is_fire(out.cmd[e.b % 3])){
culprit=e.b;
break;
}
if (e.type==tank::EV_BASE_HIT&&e.a==me&&e.b / 3==me &&
tank::is_fire(out.cmd[e.b % 3])){
culprit=e.b;
break;
}
}
if (culprit<0) break;
const PuctNode& nd=pool[root[culprit]];
int best=-1;
for (int a=0;a<nd.n_acts;++a){
if (!tank::is_fire(nd.act[a]) &&
(best<0||nd.n[a]>nd.n[best]||(nd.n[a]==nd.n[best]&&nd.sum[a]>nd.sum[best])))
best=a;
}
out.cmd[culprit % 3]=(best>=0)?nd.act[best]:tank::STAY;
}
return out;
}
};
}
#include <vector>
namespace v3_app{
struct Runtime{
v3::NnueNet net;
v3::PuctEngine eng;
v3::PuctParams pp;
void ensure_loaded(){
if (net.loaded) return;
std::vector<uint8_t> blob(v3::WEIGHT_BLOB_BYTES);
v3::NnueNet::decode_b85(v3::WEIGHT_B85,blob.data(),blob.size());
net.load_from_blob(blob.data());
}
void init(const tank::State&,int){
ensure_loaded();
eng.init();
pp=v3::PuctParams{};
pp.fixed_sims=0;
pp.max_depth=14;
pp.c_puct=float(1250) / 1000.0f;
pp.root_beta=float(0) / 1000.0f;
}
tank::Orders decide(const tank::State& s,int me){
ensure_loaded();
return eng.search(s,me,net,pp);
}
};
inline Runtime& rt(){
static Runtime r;
return r;
}
}
void init(const tank::State& s,int me){v3_app::rt().init(s,me);}
tank::Orders decide(const tank::State& s,int me){return v3_app::rt().decide(s,me);}
