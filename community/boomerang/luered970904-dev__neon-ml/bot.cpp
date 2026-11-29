// AstraZero-Apex v8b - Safe Asymmetric NOP (2.63M) + NNUE Dual Leaf Value (1.85M) + 1v1 EnemyMind + 0-Timeout Guard
// Built on MIT-licensed GPT-6.2 Astra (boomerang/bots/gpt-6.2-astra/player.cpp)
// 3. nmw=0.30, mind=0.35, nTh=0.50 | Det-2496g BT=+355.2 (+416.3/+294.0)
#include "dart.hpp"
// brain_v7b.hpp - AstraZero-Apex v7b Multi-Network Brain:
//   1. Mode-Separated Tactical Knobs: K_1v1[26] + K_ffa[26] (incl. exactScale & nopDashScale!)
//   2. Upgraded Neural Opponent Predictor (NOP v7b): 30 -> 40 -> 24 -> 7 HardSiLU MLP (2,407 params)
//      Predicts enemy (vr4, vl4, vr8, vl8, p_throw, p_parry, p_dash) ONCE per enemy per tick (< 0.02 ms)
//   3. Dual NNUE Half-Split Leaf Value Networks (V_1v1 & V_ffa): (16 ctx + 16 pos) -> 32 -> 16 -> 1 (1,601 params each)
// Total: 5,661 FP16 params (~13.9 KB Base91).
#include <cmath>
#include <cstdint>
#include <cstring>
#include <algorithm>

namespace az_v7b {

static constexpr int KNOB_DIM     = 26;

// Neural Opponent Predictor v7b: 30 -> 40 -> 24 -> 7
static constexpr int NOP_IN       = 30;
static constexpr int NOP_H1       = 40;
static constexpr int NOP_H2       = 24;
static constexpr int NOP_OUT      = 7;
static constexpr int NOP_OFF_W1   = 0;
static constexpr int NOP_OFF_B1   = NOP_OFF_W1 + NOP_H1 * NOP_IN;      // 1200
static constexpr int NOP_OFF_W2   = NOP_OFF_B1 + NOP_H1;               // 1240
static constexpr int NOP_OFF_B2   = NOP_OFF_W2 + NOP_H2 * NOP_H1;      // 2200
static constexpr int NOP_OFF_W3   = NOP_OFF_B2 + NOP_H2;               // 2224
static constexpr int NOP_OFF_B3   = NOP_OFF_W3 + NOP_OUT * NOP_H2;     // 2392
static constexpr int NOP_PARAMS   = NOP_OFF_B3 + NOP_OUT;              // 2399

// NNUE Half-Split Leaf Value Network: (16 ctx + 16 pos = 32) -> 32 -> 16 -> 1
static constexpr int CTX_DIM      = 16;
static constexpr int POS_DIM      = 16;
static constexpr int PHI_DIM      = CTX_DIM + POS_DIM;                 // 32
static constexpr int V_H1         = 32;
static constexpr int V_H2         = 16;
static constexpr int V_OFF_W1_CTX = 0;                                 // [32 x 16] = 512
static constexpr int V_OFF_W1_POS = V_OFF_W1_CTX + V_H1 * CTX_DIM;     // 512
static constexpr int V_OFF_B1     = V_OFF_W1_POS + V_H1 * POS_DIM;     // 1024
static constexpr int V_OFF_W2     = V_OFF_B1 + V_H1;                   // 1056
static constexpr int V_OFF_B2     = V_OFF_W2 + V_H2 * V_H1;            // 1568
static constexpr int V_OFF_W3     = V_OFF_B2 + V_H2;                   // 1584
static constexpr int V_OFF_B3     = V_OFF_W3 + V_H2;                   // 1600
static constexpr int V_PARAMS     = V_OFF_B3 + 1;                      // 1601

// Flat parameter layout
static constexpr int OFF_K1V1     = 0;
static constexpr int OFF_KFFA     = OFF_K1V1 + KNOB_DIM;               // 26
static constexpr int OFF_NOP      = OFF_KFFA + KNOB_DIM;               // 52
static constexpr int OFF_V1V1     = OFF_NOP  + NOP_PARAMS;             // 2451
static constexpr int OFF_VFFA     = OFF_V1V1 + V_PARAMS;               // 4052
static constexpr int N_PARAMS     = OFF_VFFA + V_PARAMS;               // 5653

static_assert(NOP_PARAMS == 2399 && V_PARAMS == 1601 && N_PARAMS == 5653, "Unexpected v7b param count");

static inline float hard_silu(float x) {
    float g = x * 0.2f + 0.5f;
    if (g <= 0.0f) return 0.0f;
    if (g >= 1.0f) return x;
    return x * g;
}

static inline float fast_sigmoid(float x) {
    if (x < -12.0f) return 0.0f;
    if (x > 12.0f) return 1.0f;
    return 1.0f / (1.0f + std::exp(-x));
}

static inline float fast_tanh_clamp(float x, float scale) {
    return scale * std::tanh(x / scale);
}

static inline float fp16_to_fp32(uint16_t h) {
    uint32_t sign = uint32_t(h & 0x8000u) << 16;
    uint32_t exp  = (h >> 10) & 0x1Fu;
    uint32_t mant = h & 0x03FFu;
    uint32_t f;
    if (exp == 0) {
        if (mant == 0) f = sign;
        else {
            exp = 1;
            while ((mant & 0x0400u) == 0) { mant <<= 1; --exp; }
            mant &= 0x03FFu;
            f = sign | ((exp + (127 - 15)) << 23) | (mant << 13);
        }
    } else if (exp == 31) {
        f = sign | 0x7F800000u | (mant << 13);
    } else {
        f = sign | ((exp + (127 - 15)) << 23) | (mant << 13);
    }
    float out;
    std::memcpy(&out, &f, sizeof(out));
    return out;
}

static constexpr const char* B91_ALPHABET =
    "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789"
    "!#$%&()*+,./:;<=>@[]^_`{|}~-'";

static inline int b91_decode(const char* src, size_t len, uint8_t* dst, size_t max_out) {
    int8_t lut[256];
    std::memset(lut, -1, sizeof(lut));
    for (int i = 0; i < 91; ++i) lut[(uint8_t)B91_ALPHABET[i]] = (int8_t)i;
    uint32_t b = 0;
    int n = 0, v = -1;
    size_t out = 0;
    for (size_t i = 0; i < len; ++i) {
        int8_t c = lut[(uint8_t)src[i]];
        if (c < 0) continue;
        if (v < 0) v = c;
        else {
            v += c * 91;
            b |= uint32_t(v) << n;
            n += ((v & 8191) > 88) ? 13 : 14;
            while (n >= 8) {
                if (out < max_out) dst[out++] = uint8_t(b & 0xFFu);
                b >>= 8; n -= 8;
            }
            v = -1;
        }
    }
    if (v >= 0 && out < max_out) dst[out++] = uint8_t((b | (uint32_t(v) << n)) & 0xFFu);
    return int(out);
}

struct NopPred {
    float vr4 = 0.0f, vl4 = 0.0f;
    float vr8 = 0.0f, vl8 = 0.0f;
    float p_throw = 0.16f;
    float p_parry = 0.22f;
    float p_dash  = 0.10f;
};

struct BrainV7B {
    const float* W = nullptr;
    float owned[N_PARAMS] = {};

    void bind_external(const float* weights) { W = weights; }

    void load_zero() {
        std::memset(owned, 0, sizeof(owned));
        W = owned;
    }

    bool load_base91_fp16(const char* b91, size_t len) {
        uint8_t raw[N_PARAMS * 2];
        int got = b91_decode(b91, len, raw, sizeof(raw));
        if (got < N_PARAMS * 2) return false;
        for (int i = 0; i < N_PARAMS; ++i) {
            uint16_t h = uint16_t(raw[2 * i]) | (uint16_t(raw[2 * i + 1]) << 8);
            owned[i] = fp16_to_fp32(h);
        }
        W = owned;
        return true;
    }

    const float* knobs(bool is_ffa) const {
        return W ? (W + (is_ffa ? OFF_KFFA : OFF_K1V1)) : nullptr;
    }

    NopPred eval_nop(const float x[NOP_IN]) const {
        NopPred out;
        if (!W) return out;
        const float* base = W + OFF_NOP;
        const float* W1 = base + NOP_OFF_W1;
        const float* b1 = base + NOP_OFF_B1;
        const float* W2 = base + NOP_OFF_W2;
        const float* b2 = base + NOP_OFF_B2;
        const float* W3 = base + NOP_OFF_W3;
        const float* b3 = base + NOP_OFF_B3;

        float h1[NOP_H1];
        for (int i = 0; i < NOP_H1; ++i) {
            const float* row = W1 + i * NOP_IN;
            float s = b1[i];
            for (int j = 0; j < NOP_IN; ++j) s += row[j] * x[j];
            h1[i] = hard_silu(s);
        }
        float h2[NOP_H2];
        for (int i = 0; i < NOP_H2; ++i) {
            const float* row = W2 + i * NOP_H1;
            float s = b2[i];
            for (int j = 0; j < NOP_H1; ++j) s += row[j] * h1[j];
            h2[i] = hard_silu(s);
        }
        float raw[NOP_OUT];
        for (int i = 0; i < NOP_OUT; ++i) {
            const float* row = W3 + i * NOP_H2;
            float s = b3[i];
            for (int j = 0; j < NOP_H2; ++j) s += row[j] * h2[j];
            raw[i] = s;
        }
        out.vr4     = std::tanh(raw[0]);
        out.vl4     = std::tanh(raw[1]);
        out.vr8     = std::tanh(raw[2]);
        out.vl8     = std::tanh(raw[3]);
        out.p_throw = fast_sigmoid(raw[4]);
        out.p_parry = fast_sigmoid(raw[5]);
        out.p_dash  = fast_sigmoid(raw[6]);
        return out;
    }

    void precompute_ctx(const float ctx[CTX_DIM], bool is_ffa, float h1_ctx[V_H1]) const {
        if (!W) { std::memset(h1_ctx, 0, sizeof(float) * V_H1); return; }
        const float* base = W + (is_ffa ? OFF_VFFA : OFF_V1V1);
        const float* W1c = base + V_OFF_W1_CTX;
        const float* b1  = base + V_OFF_B1;
        for (int i = 0; i < V_H1; ++i) {
            const float* row = W1c + i * CTX_DIM;
            float s = b1[i];
            for (int j = 0; j < CTX_DIM; ++j) s += row[j] * ctx[j];
            h1_ctx[i] = s;
        }
    }

    float eval_leaf_fast(const float h1_ctx[V_H1], const float pos_f[POS_DIM], bool is_ffa) const {
        if (!W) return 0.0f;
        const float* base = W + (is_ffa ? OFF_VFFA : OFF_V1V1);
        const float* W1p = base + V_OFF_W1_POS;
        const float* W2  = base + V_OFF_W2;
        const float* b2  = base + V_OFF_B2;
        const float* W3  = base + V_OFF_W3;
        const float* b3  = base + V_OFF_B3;

        float h1[V_H1];
        for (int i = 0; i < V_H1; ++i) {
            const float* row = W1p + i * POS_DIM;
            float s = h1_ctx[i];
            for (int j = 0; j < POS_DIM; ++j) s += row[j] * pos_f[j];
            h1[i] = hard_silu(s);
        }
        float raw = b3[0];
        for (int i = 0; i < V_H2; ++i) {
            const float* row = W2 + i * V_H1;
            float s = b2[i];
            for (int j = 0; j < V_H1; ++j) s += row[j] * h1[j];
            raw += W3[i] * hard_silu(s);
        }
        return fast_tanh_clamp(raw, 3.0f);
    }
};

} // namespace az_v7b

#include <cstring>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <limits>
#include <queue>
#include <utility>
#include <vector>

using namespace dart;
using std::array;
using std::vector;

namespace az {
struct Vec {
    double x = 0, y = 0;
    Vec operator+(Vec b) const { return {x+b.x,y+b.y}; }
    Vec operator-(Vec b) const { return {x-b.x,y-b.y}; }
    Vec operator*(double k) const { return {x*k,y*k}; }
    double dot(Vec b) const { return x*b.x+y*b.y; }
    double sq() const { return dot(*this); }
    double len() const { return std::sqrt(sq()); }
    Vec unit(double length = 1) const { double l=len(); return l>0.00001 ? *this*(length/l) : Vec{}; }
    Vec left() const { return {-y,x}; }
};
Vec vec(i64 x,i64 y) { return {double(x),double(y)}; }
Vec pos(const Player& p) { return vec(p.x,p.y); }
Vec vel(const Player& p) { return vec(p.vx,p.vy); }
Vec pos(const Dart& d) { return vec(d.x,d.y); }
double sat(double a) { return std::clamp(a,0.0,1.0); }
i64 ir(double x) { return (i64)std::round(x); }
double segmentSq(Vec a,Vec b) {
    Vec d=b-a;
    double u=-a.dot(d);
    if(u<=0) return a.sq();
    double dd=d.sq();
    if(u>=dd) return b.sq();
    return (a+d*(u/dd)).sq();
}
constexpr int FUTURE=22, HORIZON=13, MODES=14, HIST=80;
constexpr double PI=3.14159265358979323846;
struct Body {
    i64 x=0,y=0,vx=0,vy=0,ax=0,ay=0;
    int st=S_FREE, timer=0;
    Body()=default;
    explicit Body(const Player& p):x(p.x),y(p.y),vx(p.vx),vy(p.vy),ax(p.ax),ay(p.ay),st((int)p.st),timer((int)p.timer){}
    Vec point() const { return vec(x,y); }
    Vec speed() const { return vec(vx,vy); }
};
struct Terrain {
    Map map;
    vector<float> room, core;
    vector<char> wallNear;
    vector<int> wallPrefix;
    bool wallsInBox(int x0,int y0,int x1,int y1) const {
        int stride=map.nx+1;
        x0=std::clamp(x0,0,map.nx); y0=std::clamp(y0,0,map.ny);
        x1=std::clamp(x1+1,0,map.nx); y1=std::clamp(y1+1,0,map.ny);
        return wallPrefix[y1*stride+x1]-wallPrefix[y1*stride+x0]
             - wallPrefix[y0*stride+x1]+wallPrefix[y0*stride+x0] > 0;
    }
    struct Edge { int to; float meters; };
    vector<vector<Edge>> edges;
    vector<float> brush;
    vector<char> usable;
    int index(int x,int y) const { return y*map.nx+x; }
    int index(Vec p) const {
        return index(std::clamp(int(p.x/CELL),0,map.nx-1),std::clamp(int(p.y/CELL),0,map.ny-1));
    }
    double sample(const vector<float>& values,Vec p) const {
        double gx=std::clamp(p.x/CELL-0.5,0.0,double(map.nx-1));
        double gy=std::clamp(p.y/CELL-0.5,0.0,double(map.ny-1));
        int x=int(gx),y=int(gy), xx=std::min(x+1,map.nx-1), yy=std::min(y+1,map.ny-1);
        double a=gx-x,b=gy-y;
        return (1-a)*((1-b)*values[index(x,y)]+b*values[index(x,yy)])
            + a*((1-b)*values[index(xx,y)]+b*values[index(xx,yy)]);
    }
};
struct Past {
    Player me;
    Dart dart;
    Action action;
};
struct Line {
    Vec a,b;
    bool on=false;
};
struct Threat {
    array<Line,HORIZON> s{};
    double weight=0;
    bool known=false, returning=false;
    int owner=-1;
    int signal=0;
};
struct Model {
    array<Body,FUTURE+1> b{};
    array<Body,MAX_DELAY+1> history{};
    double w=0;
};
struct Forecast {
    int time=-1000, context=0;
    Vec location;
    array<array<Vec,3>,MODES> point{};
};
struct Learning {
    array<Forecast,HIST> record{};
    double success[5][MODES]{};
    array<double,6> aimSkill{};
    int shots=0, lastShot=-1000;
    int parries=0,lastParry=-1000;
};
struct Fog {
    int entry=-10000,phase=-1;
    vector<float> reach;
    array<Vec,4> center{};
    array<double,4> weight{};
    double spread=0;
};
struct Evasion {
    array<Vec,FUTURE+1> point{};
};
struct Person {
    Player observed;
    array<Model,MODES> model;
    double confidence=1, dist=0;
    double occupied=0;
    bool enemy=false, active=false, hand=false;
    int ready=100;
    array<array<Evasion,4>,MODES> evade{};
};
struct Rush {
    Vec center,aim,heading;
    double weight;
    int owner, time;
};
struct Route {
    Vec move, aim;
    int action=A_NONE;
    double value=-1e20;
    int follow=-1;
    int parry=-1;
    int turn=-1;
    Vec after{};
};


struct SegRec {
    int time = -1000;
    bool eHand = false, myHand = false;
    double dist = 0;
    double vr = 0, vl = 0;
    double avg4r = 0, avg4l = 0;
    bool hasFut = false;
    double fut4r = 0, fut4l = 0;
};

struct PolicyKnobs26 {
    double alphaVal = 0.0;
    double nopMotionW = 0.0;
    double nopThrowScale = 0.0;
    double nopParryScale = 0.0;
    double ffaScoreboard = 0.0;
    double ffaThirdParty = 0.0;
    double ffaPincer = 0.0;
    double enemyMindW = 0.0;
    double nopDashScale = 0.0;
    double m[az_v7b::KNOB_DIM];
    double raw[az_v7b::KNOB_DIM];
    PolicyKnobs26() { reset(); }
    void reset() {
        alphaVal = 0.0; nopMotionW = 0.0; nopThrowScale = 0.0; nopParryScale = 0.0;
        ffaScoreboard = 0.0; ffaThirdParty = 0.0; ffaPincer = 0.0; enemyMindW = 0.0; nopDashScale = 0.0;
        for (int i = 0; i < az_v7b::KNOB_DIM; ++i) { m[i] = 1.0; raw[i] = 0.0; }
    }
    void load_from(const float* p) {
        if (!p) { reset(); return; }
        for (int i = 0; i < az_v7b::KNOB_DIM; ++i) {
            double v = std::clamp(double(p[i]), -2.0, 2.0);
            raw[i] = v;
            m[i] = std::exp(0.55 * std::tanh(v));
        }
        alphaVal      = std::max(0.0, double(p[0])) * 4.0;
        nopMotionW    = std::max(0.0, double(p[18])) * 0.45;
        nopThrowScale = std::clamp(double(p[19]), 0.0, 2.0);
        nopParryScale = std::clamp(double(p[20]), 0.0, 2.0);
        ffaScoreboard = std::clamp(double(p[21]), 0.0, 2.0);
        ffaThirdParty = std::clamp(double(p[22]), 0.0, 2.5);
        ffaPincer     = std::clamp(double(p[23]), 0.0, 4.0);
        enemyMindW    = std::clamp(double(p[24]), 0.0, 1.5) * 0.35; // K[24] = 1v1 enemyMind weight!
        nopDashScale  = std::clamp(double(p[25]), 0.0, 2.0);
    }
};

struct Bot {
    const GameInfo* gi=nullptr;
    const Config* c=nullptr;
    const Obs* obs=nullptr;
    vector<Terrain> terrain;
    array<Vec,32> compass{};
    array<Past,HIST> history{};
    array<Player,MAXP> last{};
    array<int,MAXP> lastSeen{};
    array<Person,MAXP> people{};
    array<Learning,MAXP> learned{};
    array<Fog,MAXP> fog{};
    vector<Threat> threats;
    vector<Rush> rushes;
    int now=0, lag=0, seat=0, n=0, enemies=0, focus=-1;
    Vec here, home, previousMove;
    double nearest=30000;
    double recovery=1;
    double pressure=0;
    vector<float> strategy;
    int strategyPhase=-1, strategyTime=-100, strategyDart=-1;
    vector<i64> kickDisplacement;
    struct Landing { int x=0, y=0, vx=0, vy=0, first=-1; bool fatal=false; };
    mutable array<Landing,4096> kickCache{};
    mutable int wallSlides=0;
    double flank=0;
    int blockedRun=0;
    array<int,MAXP> contactTime{};
    array<Vec,MAXP> contactPos{};
    double dartRadius=0;
    array<int,MAXP> enemyBlockTime{};
    array<Vec,MAXP> enemyBlockPos{};
    array<az_v7b::NopPred,MAXP> nopPred{};
    array<bool,MAXP> hasNopPred{};
    array<Vec,MAXP> nopDir4{};
    array<Vec,MAXP> nopDir8{};
    static constexpr int SEG_CAP = 256;
    array<SegRec,SEG_CAP> segHist{};
    int segCount = 0;
    az_v7b::BrainV7B brain{};
    PolicyKnobs26 K{};
    bool unlimitedBudget = false;
    float tickCtx[az_v7b::CTX_DIM] = {};
    float h1Ctx[az_v7b::V_H1] = {};
    int myKills = 0, maxOppKills = 0;
    double leadFactor = 0.0;
    array<Vec,MAXP> leafEnPos{};
    array<int,MAXP> leafEnReady{};
    array<Vec,MAXP> leafEnDartPos{};
    array<bool,MAXP> leafEnDartGround{};
    void set_weights(const float* w) { brain.bind_external(w); }

    int phase(int t) const {
        if(t<c->col_start) return 0;
        return std::min(int(terrain.size())-1,1+int((t-c->col_start)/c->col_every));
    }
    const Terrain& land(int t) const { return terrain[phase(t)]; }
    bool pit(Vec p,int t) const { return cell_of_point(*c,gi->M(),ir(p.x),ir(p.y),t)==C_PIT; }
    bool wall(Vec a,Vec b,int t) const {
        return wall_between(land(t).map,ir(a.x),ir(a.y),ir(b.x),ir(b.y));
    }
    bool pitBehind(Vec victim,Vec direction,int first) const {
        Vec v=direction.unit(c->kick_v);
        int vx=int(ir(v.x)),vy=int(ir(v.y)),x=int(ir(victim.x)),y=int(ir(victim.y));
        int last=first+int(c->kick_stun)-1;
        i64 ex=x+(vx<0?-1:1)*kickDisplacement[std::abs(vx)];
        i64 ey=y+(vy<0?-1:1)*kickDisplacement[std::abs(vy)];
        i64 pad=c->body_r+2;
        const Terrain& z=land(first);
        if(!z.wallsInBox(cell_index(std::min<i64>(x,ex)-pad),cell_index(std::min<i64>(y,ey)-pad),
                         cell_index(std::max<i64>(x,ex)+pad),cell_index(std::max<i64>(y,ey)+pad)))
            return cell_of_point(*c,gi->M(),ex,ey,last)==C_PIT;
        // Adjacent hypotheses share a landing estimate. Keep exact phase transitions distinct.
        int tx=int(rdiv(x,40)),ty=int(rdiv(y,40)),ux=int(rdiv(vx,8)),uy=int(rdiv(vy,8));
        int terrainKey=phase(first)==phase(last)?phase(first):-1-first;
        unsigned key=unsigned(tx)*23981u+unsigned(ty)*17077u+unsigned(ux)*1031u+unsigned(uy)*733u+unsigned(terrainKey);
        Landing& cached=kickCache[(key^(key>>13))%kickCache.size()];
        if(cached.first==terrainKey && cached.x==tx && cached.y==ty && cached.vx==ux && cached.vy==uy) return cached.fatal;
        if(wallSlides>=70) return cell_of_point(*c,gi->M(),ex,ey,last)==C_PIT && !wall(victim,vec(ex,ey),first);
        ++wallSlides;
        Body b; b.x=x; b.y=y; b.vx=vx; b.vy=vy; b.st=S_STUN; b.timer=int(c->kick_stun);
        for(int t=first;t<=last;++t) advance(b,{},t);
        cached={tx,ty,ux,uy,terrainKey,pit(b.point(),last)};
        return cached.fatal;
    }
    bool kickProtected(const Body& b) const {
        return b.st==S_STUN || (b.st==S_FREE && b.timer>0);
    }
    void init(const GameInfo& game) {
        gi=&game; c=&gi->cfg; seat=gi->seat; n=gi->n;
        dartRadius=c->body_r+c->dart_r;
        kickDisplacement.resize(c->kick_v+1);
        for(int initial=0;initial<=c->kick_v;++initial) {
            i64 speed=initial, distance=0;
            for(int j=0;j<c->kick_stun && speed;++j) {
                distance+=speed;
                speed=rdiv(speed*c->kick_keep,1000);
            }
            kickDisplacement[initial]=distance;
        }
        for(int i=0;i<32;++i) compass[i]={std::cos(2*PI*i/32),std::sin(2*PI*i/32)};
        const Map& base=gi->M();
        terrain.resize(base.nwave+1);
        Vec sum{}; double total=0;
        for(int y=0;y<base.ny;++y) for(int x=0;x<base.nx;++x) {
            if(base.wave(x,y)<0 && (base.at(x,y)==C_GRASS || base.at(x,y)==C_FLOOR)) {
                sum=sum+vec(cell_center(x),cell_center(y)); total++;
            }
        }
        home=total?sum*(1/total):vec(base.width()/2,base.height()/2);
        for(int f=0;f<=base.nwave;++f) makeTerrain(f);
        lastSeen.fill(-1000); contactTime.fill(-1000);
        enemyBlockTime.fill(-1000);
        hasNopPred.fill(false);
        segCount = 0;
        K.load_from(brain.knobs(n > 2));
        for(int k=0;k<n;++k) {
            last[k].x=gi->spx[k]; last[k].y=gi->spy[k]; lastSeen[k]=0;
        }
        threats.reserve(140);
    }
    void makeTerrain(int f) {
        Terrain& z=terrain[f];
        const Map& base=gi->M();
        int t=f?int(c->col_start+(f-1)*c->col_every):0;
        z.map=live_map(*c,base,t);
        int nx=base.nx,ny=base.ny,N=nx*ny;
        z.room.resize(N); z.core.assign(N,1e5f); z.wallNear.resize(N);
        z.wallPrefix.assign((nx+1)*(ny+1),0);
        for(int y=0;y<ny;++y) {
            int row=0;
            for(int x=0;x<nx;++x) {
                row+=z.map.at(x,y)==C_WALL;
                z.wallPrefix[(y+1)*(nx+1)+x+1]=z.wallPrefix[y*(nx+1)+x+1]+row;
            }
        }
        vector<char> okay(N);
        using Node=std::pair<float,int>;
        std::priority_queue<Node,vector<Node>,std::greater<Node>> pq;
        for(int y=0;y<ny;++y) for(int x=0;x<nx;++x) {
            int j=y*nx+x;
            Vec p=vec(cell_center(x),cell_center(y));
            int near=0;
            double minSq=3500*3500;
            for(int dy=-5;dy<=5;++dy) for(int dx=-5;dx<=5;++dx) {
                int cell=z.map.at(x+dx,y+dy);
                if(cell==C_WALL && std::abs(dx)<=2 && std::abs(dy)<=2) near=1;
                if(cell!=C_PIT && cell!=C_WALL) continue;
                double a=std::max(0.0,std::abs(dx)*double(CELL)-CELL*0.5);
                double b=std::max(0.0,std::abs(dy)*double(CELL)-CELL*0.5);
                minSq=std::min(minSq,a*a+b*b);
            }
            z.wallNear[j]=char(near); z.room[j]=float(std::sqrt(minSq));
            int cell=z.map.at(x,y);
            okay[j]=(cell==C_GRASS || cell==C_FLOOR);
            if(!okay[j]) continue;
            if(base.wave(x,y)<0) {
                float priority=float(0.13*(p-home).len() + 0.33*std::max(0.0,1300-z.room[j]*1.0));
                z.core[j]=priority; pq.push({priority,j});
            }
        }
        while(!pq.empty()) {
            auto [value,j]=pq.top(); pq.pop();
            if(value!=z.core[j]) continue;
            int x=j%nx,y=j/nx;
            for(int dy=-1;dy<=1;++dy) for(int dx=-1;dx<=1;++dx) {
                if((!dx&&!dy)||!base.inside(x+dx,y+dy)) continue;
                int k=(y+dy)*nx+x+dx;
                if(!okay[k]) continue;
                float cost=dx&&dy?707.f:float(CELL);
                if(dx&&dy && (!okay[y*nx+x+dx] || !okay[(y+dy)*nx+x])) cost+=500;
                float nv=value+cost+(z.room[k]<300?85:0);
                if(nv<z.core[k]) { z.core[k]=nv; pq.push({nv,k}); }
            }
        }
        for(int j=0;j<N;++j) {
            if(z.core[j]>50000) {
                Vec p=vec(cell_center(j%nx),cell_center(j/nx));
                z.core[j]=float((p-home).len()+650);
            }
        }
        z.edges.resize(N); z.brush.resize(N); z.usable=okay;
        for(int y=0;y<ny;++y) for(int x=0;x<nx;++x) {
            int j=y*nx+x;
            if(!okay[j]) continue;
            Vec from=vec(cell_center(x),cell_center(y));
            if(z.map.at(x,y)==C_GRASS) {
                int count=0;
                for(int dy=-2;dy<=2;++dy) for(int dx=-2;dx<=2;++dx) count+=z.map.at(x+dx,y+dy)==C_GRASS;
                z.brush[j]=0.7f+0.3f*count/25.f;
            }
            for(int dy=-1;dy<=1;++dy) for(int dx=-1;dx<=1;++dx) {
                if((!dx&&!dy)||!base.inside(x+dx,y+dy)) continue;
                int q=(y+dy)*nx+x+dx;
                if(!okay[q]) continue;
                float cost=(dx&&dy?1.4142f:1.f)*CELL/1000.f;
                if(dx&&dy && (!okay[y*nx+x+dx] || !okay[(y+dy)*nx+x])) cost+=0.28f;
                if(z.wallNear[q] && circle_hits_wall(z.map,c->body_r,cell_center(x+dx),cell_center(y+dy))) cost+=0.52f;
                z.edges[j].push_back({q,cost});
            }
            double jump=c->dash_t*c->dash_v;
            for(int u=0;u<32;u+=2) {
                Vec end=from+compass[u]*jump;
                int xx=cell_index(ir(end.x)),yy=cell_index(ir(end.y));
                if(!base.inside(xx,yy) || !okay[yy*nx+xx]) continue;
                bool crosses=false,clear=true;
                for(int p=1;p<=6;++p) {
                    Vec v=from+compass[u]*(jump*p/6);
                    int tx=cell_index(ir(v.x)), ty=cell_index(ir(v.y));
                    crosses|=z.map.at(tx,ty)==C_PIT;
                    if(circle_hits_wall(z.map,c->body_r,ir(v.x),ir(v.y))) { clear=false; break; }
                }
                if(clear && crosses) z.edges[j].push_back({yy*nx+xx,2.45f});
            }
        }
    }

    void updateStrategy() {
        int f=phase(now), ds=int(obs->my_dart().st);
        if(focus>=0 && wall(here,prediction(focus,0).point(),now)) blockedRun=std::min(100,blockedRun+1);
        else blockedRun=std::max(0,blockedRun-6);
        flank=sat((blockedRun-24)/40.);
        if(strategyPhase==f && strategyDart==ds && now-strategyTime<7) return;
        strategyPhase=f; strategyDart=ds; strategyTime=now;
        const Terrain& z=terrain[f];
        int nx=z.map.nx,ny=z.map.ny,N=nx*ny;
        strategy.assign(N,-100);
        using Node=std::pair<float,int>;
        std::priority_queue<Node> pq;
        bool hand=ds==D_HAND;
        double late=sat((now-c->col_start+70)/110.);
        for(int i=0;i<N;++i) {
            if(!z.usable[i]) continue;
            int x=i%nx,y=i/nx; Vec p=vec(cell_center(x),cell_center(y));
            double q=-(0.25+0.64*late)*z.core[i]/1000+0.53*std::min(2.,z.room[i]/1000.);
            i64 fall=cell_fall_step(*gi,x,y);
            if(fall>=0) q-=12*sat((now+48+std::min(22.,(p-here).len()/c->run_v)-fall)/42.);
            double closest=100,second=100;
            for(int k=0;k<n;++k) if(people[k].active && people[k].enemy) {
                double d=(p-prediction(k,2).point()).len()/1000.;
                if(d<closest) { second=closest; closest=d; } else second=std::min(second,d);
                if(people[k].ready<7) q-=(hand?0.75:1.35)*std::max(0.,3.9-d);
            }
            if(closest<90) {
                q-=(hand?0.46:0.17)*std::max(0.,closest-5.1);
                if(closest>c->see_r/1000.+0.15) q+=z.brush[i]*(hand?5.2:2.4);
            }
            if(focus>=0 && closest<9.1 && flank>0.10) {
                bool blocked=wall(p,prediction(focus,2).point(),now);
                if(hand && !blocked) q+=4.9*flank*sat((8.4-closest)/3.0);
                if(!hand && blocked && people[focus].ready<6) q+=2.7*flank*sat((8.6-closest)/3.0);
            }
            q-=0.86*std::max(0.,5.4-second);
            if(ds==D_GROUND || ds==D_RISE) q-=recovery*0.63*std::min(6.,(pos(obs->my_dart())-p).len()/1000.);
            strategy[i]=float(q); pq.push({float(q),i});
        }
        while(!pq.empty()) {
            auto [value,i]=pq.top(); pq.pop();
            if(value!=strategy[i]) continue;
            for(auto e:z.edges[i]) {
                float candidate=value-e.meters*0.54f;
                if(candidate>strategy[e.to]) { strategy[e.to]=candidate; pq.push({candidate,e.to}); }
            }
        }
        for(int i=0;i<N;++i) if(!z.usable[i]) {
            float v=-99;
            for(int dy=-1;dy<=1;++dy) for(int dx=-1;dx<=1;++dx) {
                int x=i%nx+dx,y=i/nx+dy;
                if(z.map.inside(x,y) && z.usable[y*nx+x]) v=std::max(v,strategy[y*nx+x]);
            }
            strategy[i]=v-0.6f;
        }
    }
    void begin(Body& b,int act,Vec aim,bool hand) const {
        bool cancel=b.st==S_DASH && c->dash_slash && b.timer>c->dash_post && b.timer<=c->dash_post+c->dash_t && act==A_MELEE;
        if(b.st!=S_FREE && !cancel && b.st!=S_RECALL) return;
        if(act==A_NONE) return;
        Vec dir=aim.unit(1000);
        b.ax=ir(dir.x); b.ay=ir(dir.y);
        if(act==A_DASH) { b.st=S_DASH; b.timer=int(c->dash_pre+c->dash_t+c->dash_post); }
        else if(act==A_THROW) { b.st=S_THROW; b.timer=int(c->throw_pre); }
        else if(act==A_MELEE) { b.st=hand?S_SLASH:S_KICK; b.timer=int(hand?c->slash_pre:c->kick_pre); }
        else if(act==A_RECALL && b.st!=S_RECALL) { b.st=S_RECALL; b.timer=int(c->recall_pre); }
    }
    // Simulate a single body with the same speed cap and wall slide as the referee.
    bool advance(Body& b,Vec move,int t) const {
        const Terrain& z=land(t);
        bool dash=b.st==S_DASH && b.timer>c->dash_post && b.timer<=c->dash_post+c->dash_t;
        bool airborne=(dash && b.timer>c->dash_post+1) || (b.st==S_STUN && b.timer>1);
        i64 vx,vy;
        if(dash) {
            vx=rdiv(b.ax*c->dash_v,1000); vy=rdiv(b.ay*c->dash_v,1000);
        } else if(b.st==S_STUN) {
            vx=b.vx; vy=b.vy;
        } else {
            double speed=b.st==S_FREE?c->run_v:(b.st==S_THROW || b.st==S_THROWN)?c->run_v*c->throw_move/100.:0;
            Vec target=move*speed;
            vx=ir(target.x); vy=ir(target.y);
            i64 dx=vx-b.vx,dy=vy-b.vy;
            i64 q=dx*dx+dy*dy;
            if(q>=(c->acc+1)*(c->acc+1)) {
                i64 l=(i64)std::sqrt(double(q));
                vx=b.vx+rdiv(dx*c->acc,l); vy=b.vy+rdiv(dy*c->acc,l);
            }
        }
        if(z.wallNear[z.index(b.point())] || z.wallNear[z.index(vec(b.x+vx,b.y+vy))])
            move_body(z.map,c->body_r,b.x,b.y,vx,vy);
        else { b.x+=vx; b.y+=vy; }
        b.vx=vx; b.vy=vy;
        if(dash && b.timer==c->dash_post+1) {
            b.vx=rdiv(vx*c->run_v,c->dash_v); b.vy=rdiv(vy*c->run_v,c->dash_v);
        } else if(b.st==S_STUN) {
            b.vx=rdiv(vx*c->kick_keep,1000); b.vy=rdiv(vy*c->kick_keep,1000);
        }
        if(b.st!=S_FREE && b.st!=S_DEAD && --b.timer<=0) {
            if(b.st==S_THROW) { b.st=S_THROWN; b.timer=int(c->throw_post); }
            else if(b.st==S_SLASH) { b.st=S_SLASHED; b.timer=int(c->slash_post); }
            else if(b.st==S_KICK) { b.st=S_KICKED; b.timer=int(c->kick_post); }
            else { b.timer=b.st==S_STUN?1:0; b.st=S_FREE; }
        } else if(b.st==S_FREE && b.timer>0) --b.timer;
        return airborne || !pit(b.point(),t);
    }
    void predictStep(Body& b,Vec intent,int t) const {
        Body old=b;
        if(advance(b,intent,t)) return;
        // At a pit rim most opponents turn or stop. Preserve lock timers.
        if(old.st==S_FREE || old.st==S_THROW || old.st==S_THROWN) {
            Body bx=old,by=old;
            bool x=advance(bx,{intent.x,0},t), y=advance(by,{0,intent.y},t);
            if(x && (!y || (bx.point()-old.point()).sq()>(by.point()-old.point()).sq())) b=bx;
            else if(y) b=by;
            else { b.x=old.x; b.y=old.y; b.vx=b.vy=0; }
        } else { b.x=old.x; b.y=old.y; }
    }
    Vec selfAt(int t) const { return t>=now?here:pos(history[std::max(0,t)%HIST].me); }
    Player hiddenPlayer(int k,int t) {
        Player p=last[k];
        Vec old=pos(p),myPast=selfAt(t);
        int age=std::max(0,t-lastSeen[k]);
        Vec estimate=old+vel(p)*std::min(4,age);
        const Terrain& z=land(t); const Map& m=z.map; int N=m.nx*m.ny;
        Fog& f=fog[k];
        if(f.entry!=lastSeen[k] || f.phase!=phase(t)) {
            f.entry=lastSeen[k]; f.phase=phase(t); f.reach.assign(N,1e7f);
            using Node=std::pair<float,int>;
            std::priority_queue<Node,vector<Node>,std::greater<Node>> pq;
            double closest=1e20;
            for(int i=0;i<N;++i) if(m.c[i]==C_GRASS) {
                Vec pt=vec(cell_center(i%m.nx),cell_center(i/m.nx));
                closest=std::min(closest,(pt-old).len());
            }
            for(int i=0;i<N;++i) if(m.c[i]==C_GRASS) {
                Vec pt=vec(cell_center(i%m.nx),cell_center(i/m.nx)); double dist=(pt-old).len();
                if(dist<=std::max(closest+180.,double(c->run_v)+CELL*0.72)) {
                    f.reach[i]=float(dist); pq.push({float(dist),i});
                }
            }
            while(!pq.empty()) {
                auto [d,i]=pq.top(); pq.pop();
                if(d!=f.reach[i]) continue;
                for(auto edge:z.edges[i]) if(m.c[edge.to]==C_GRASS && edge.meters<1.35) {
                    float nd=d+edge.meters*1000;
                    if(nd<f.reach[edge.to]) { f.reach[edge.to]=nd; pq.push({nd,edge.to}); }
                }
            }
        }
        vector<std::pair<Vec,double>> locations;
        double minD=1e30,bestWeight=-1,reach=age*c->run_v+CELL*0.82;
        Vec likely=estimate,danger=estimate;
        for(int i=0;i<N;++i) {
            if(m.c[i]!=C_GRASS || f.reach[i]>reach) continue;
            Vec q=vec(cell_center(i%m.nx),cell_center(i/m.nx));
            double dist=(q-myPast).len();
            if(dist<c->see_r-CELL*0.59) continue;
            double stay=(q-estimate).len(), sigma=410+std::min(35,age)*47.;
            double w=0.20+0.78*std::exp(-stay/sigma)+0.85*std::exp(-std::abs(dist-4200)/2500)
                +0.48*std::exp(-z.core[i]/3300.);
            w*=0.12+0.88*sat((dist-c->see_r+CELL*0.65)/CELL);
            if(w>bestWeight) { bestWeight=w; likely=q; }
            if(dist<minD) { minD=dist; danger=q; }
            locations.push_back({q,w});
        }
        if(locations.empty()) {
            double err=1e30; Vec best=estimate;
            for(int i=0;i<N;++i) if(m.c[i]==C_GRASS) {
                Vec q=vec(cell_center(i%m.nx),cell_center(i/m.nx));
                double v=(q-estimate).len()+5*std::max(0.,c->see_r-(q-myPast).len());
                if(v<err) {err=v; best=q;}
            }
            locations.push_back({best,1}); likely=danger=best;
        }
        f.center[0]=likely; f.center[1]=danger;
        for(int j=2;j<4;++j) {
            double best=-1;
            for(auto [q,w]:locations) {
                double d=1e30;
                for(int u=0;u<j;++u) d=std::min(d,(q-f.center[u]).sq());
                if(d*w>best) {best=d*w; f.center[j]=q;}
            }
        }
        for(int iter=0;iter<3;++iter) {
            array<Vec,4> sums{}; f.weight.fill(0);
            for(auto [q,w]:locations) {
                int idx=0;
                for(int j=1;j<4;++j) if((q-f.center[j]).sq()<(q-f.center[idx]).sq()) idx=j;
                sums[idx]=sums[idx]+q*w; f.weight[idx]+=w;
            }
            for(int i=0;i<4;++i) if(f.weight[i]) {
                Vec mean=sums[i]*(1/f.weight[i]); double best=1e30;
                for(auto [q,w]:locations) if((q-mean).sq()<best) {best=(q-mean).sq(); f.center[i]=q;}
            }
        }
        double total=0; for(double w:f.weight) total+=w;
        for(double& w:f.weight) w/=total;
        int central=0;
        for(int j=1;j<4;++j) if(f.weight[j]>f.weight[central]) central=j;
        std::swap(f.center[0],f.center[central]); std::swap(f.weight[0],f.weight[central]);
        f.spread=0;
        for(auto [q,w]:locations) f.spread+=(q-f.center[0]).len()*w/total;
        Vec h=f.center[0];
        p.x=ir(h.x); p.y=ir(h.y); p.vx=p.vy=0; p.st=S_FREE; p.timer=0; p.expose=0; p.cd=0;
        return p;
    }
    Vec priorAim(int policy,int seen,double travel) const {
        Vec base=selfAt(seen);
        const Player& self=history[seen%HIST].me;
        double lead=policy==0?0:policy==1?double(c->delay):policy==2?double(c->delay+c->throw_pre)+0.5*travel:
            double(c->delay+c->throw_pre)+travel;
        Vec v=vel(self);
        if(policy==4 && seen>=3) v=(base-selfAt(seen-3))*(1./3);
        if(v.len()>c->run_v) v=v.unit(c->run_v);
        if(self.st==S_DASH || self.st==S_STUN) {
            Body b(self);
            for(int j=0;j<int(lead+0.5) && b.st!=S_FREE;++j) predictStep(b,{},seen+j);
            return b.point();
        }
        return base+v*lead;
    }
    Vec modeledAim(Vec origin,int seen,double travel) const {
        const Past& own=history[seen%HIST];
        Vec start=pos(own.me),toward=(origin-start).unit();
        Vec drift=vel(own.me)*(1./c->run_v);
        if(drift.sq()>1) drift=drift.unit();
        Vec smooth=seen>=4?(start-selfAt(seen-4))*(1./(4*c->run_v)):drift;
        if(smooth.sq()>1) smooth=smooth.unit();
        Vec goal=own.dart.st==D_GROUND?(pos(own.dart)-start).unit():(home-start).unit();
        const array<Vec,7> motion={drift,Vec{},smooth,goal,toward,toward.left(),toward.left()*(-1)};
        const array<double,7> weight={0.22,0.18,0.19,0.13,0.12,0.08,0.08};
        array<Vec,7> positions{};
        Vec mean{};
        int len=std::clamp(int(std::round(c->delay+c->throw_pre+travel)),3,20);
        for(int m=0;m<7;++m) {
            Body b(own.me);
            for(int j=0;j<len;++j) {
                if(b.st==S_FREE && !motion[m].sq() && !b.vx && !b.vy) break;
                predictStep(b,motion[m],seen+j);
            }
            positions[m]=b.point(); mean=mean+b.point()*weight[m];
        }
        double best=-1; Vec result=mean;
        for(int m=-1;m<7;++m) {
            Vec target=m<0?mean:positions[m]; Vec axis=(target-origin).unit();
            double score=0;
            for(int i=0;i<7;++i) {
                double error=std::abs((positions[i]-origin).dot(axis.left()));
                score+=weight[i]*sat((dartRadius+325-error)/(dartRadius+180));
            }
            if(score>best) { best=score; result=target; }
        }
        return result;
    }
    void learnAim(int k,int r,const Player& p) {
        int when=r-int(c->throw_pre-p.timer);
        Learning& l=learned[k];
        if(p.st!=S_THROW || when<0 || l.lastShot==when) return;
        l.lastShot=when;
        int seen=std::max(0,when-int(c->delay));
        Vec origin=pos(p),dir=vec(p.ax,p.ay).unit(), personal=selfAt(seen);
        if((personal-origin).dot(dir)<0 || (personal-origin).len()>c->range+2200) return;
        double travel=(personal-origin).len()/(0.81*c->dart_v);
        array<double,6> errors{};
        for(int j=0;j<5;++j) errors[j]=std::abs((priorAim(j,seen,travel)-origin).dot(dir.left()));
        errors[5]=std::abs((modeledAim(origin,seen,travel)-origin).dot(dir.left()));
        if(*std::min_element(errors.begin(),errors.end())>1450) return;
        ++l.shots;
        for(int j=0;j<6;++j) {
            double likelihood=std::exp(-errors[j]/600);
            l.aimSkill[j]=0.65*l.aimSkill[j]+0.35*likelihood;
        }
    }
    static inline float cf(double v, float lo, float hi) {
        float x = float(v);
        return x < lo ? lo : (x > hi ? hi : x);
    }

    void extract_nop_features(int k, int r, const Player& p, const Person& e,
                              Vec chase, Vec side, Vec carry, Vec smooth,
                              float out[az_v7b::NOP_IN]) const {
        std::memset(out, 0, sizeof(float) * az_v7b::NOP_IN);
        const Terrain& zr = land(r);
        Vec ep = pos(p);
        Vec myAtR = selfAt(r);
        double distMe = (myAtR - ep).len();
        double minOther = 1e9;
        for (int q = 0; q < n; ++q) if (q != k && q != seat && obs->p[q].alive && obs->p[q].vis) {
            double d = (pos(obs->p[q]) - ep).len();
            if (d < minOther) minOther = d;
        }
        Vec relV = vel(p) * (1.0 / double(c->run_v));
        double vr = relV.dot(chase), vl = relV.dot(side);
        double a4r = smooth.dot(chase), a4l = smooth.dot(side);

        double room = zr.sample(zr.room, ep) / 2000.0;
        double core = zr.sample(zr.core, ep) / 8000.0;
        int wave = gi->M().wave(cell_index(ir(ep.x)), cell_index(ir(ep.y)));
        i64 fall = wave_fall_step(*c, wave);
        double fallUrg = (fall < 0) ? 0.0 : sat(1.0 - double(fall - r) / 45.0);
        bool wallBw = wall(ep, myAtR, r);

        const Past& myPast = history[std::max(0, r) % HIST];
        bool myArmedR = (myPast.dart.st == D_HAND);
        double inDartDist = 1.5, inDartAlign = 0.0, inDartPerp = 1.5;
        if (dart_flying(myPast.dart.st)) {
            Vec dp = pos(myPast.dart);
            Vec relD = ep - dp;
            double dd = relD.len();
            inDartDist = dd / 6000.0;
            Vec dv = (myPast.dart.st == D_OUT)
                ? vec(myPast.dart.vx, myPast.dart.vy).unit()
                : (myAtR - dp).unit();
            if (dv.sq() > 0.5 && dd > 1.0) {
                inDartAlign = relD.dot(dv) / dd;
                inDartPerp = std::abs(relD.dot(dv.left())) / 2000.0;
            }
        }
        double eDartDist = (obs->d[k].st == D_GROUND || obs->d[k].st == D_RISE)
            ? (pos(obs->d[k]) - ep).len() / 6000.0 : 0.0;

        int j = 0;
        out[j++] = cf(vr, -1.5f, 1.5f);
        out[j++] = cf(vl, -1.5f, 1.5f);
        out[j++] = cf(a4r, -1.2f, 1.2f);
        out[j++] = cf(a4l, -1.2f, 1.2f);
        out[j++] = cf(distMe / 8000.0, 0.0f, 1.8f);
        out[j++] = (minOther < 1e8) ? cf(minOther / 8000.0, 0.0f, 1.8f) : 1.8f;
        out[j++] = e.hand ? 1.0f : -1.0f;
        out[j++] = cf(double(e.ready) / 12.0, -0.5f, 1.5f);
        out[j++] = cf(double(p.cd) / double(imax(1, c->dash_cd)), 0.0f, 1.0f);
        out[j++] = (p.st == S_FREE) ? 1.0f : 0.0f;
        out[j++] = (p.st == S_THROW || p.st == S_THROWN) ? 1.0f : 0.0f;
        out[j++] = (p.st == S_DASH) ? 1.0f : 0.0f;
        out[j++] = (p.st == S_STUN) ? 1.0f : 0.0f;
        out[j++] = (p.st == S_SLASH || p.st == S_SLASHED || p.st == S_KICK || p.st == S_KICKED) ? 1.0f : 0.0f;
        out[j++] = (obs->d[k].st == D_GROUND) ? 1.0f : 0.0f;
        out[j++] = cf(eDartDist, 0.0f, 1.5f);
        out[j++] = myArmedR ? 1.0f : -1.0f;
        out[j++] = cf(double(myPast.me.cd) / double(imax(1, c->dash_cd)), 0.0f, 1.0f);
        out[j++] = cf(inDartDist, 0.0f, 1.5f);
        out[j++] = cf(inDartAlign, -1.0f, 1.0f);
        out[j++] = cf(inDartPerp, 0.0f, 1.5f);
        out[j++] = cf(room, 0.0f, 1.5f);
        out[j++] = cf(core, 0.0f, 1.5f);
        out[j++] = cf(fallUrg, 0.0f, 1.0f);
        out[j++] = wallBw ? 1.0f : 0.0f;
        out[j++] = cf((home - ep).unit().dot(chase), -1.0f, 1.0f);
        out[j++] = cf((home - ep).unit().dot(side), -1.0f, 1.0f);
        out[j++] = cf(double(learned[k].parries) / 4.0, 0.0f, 1.5f);
        out[j++] = (n > 2) ? 1.0f : 0.0f;
        out[j++] = cf(double(r) / double(imax(1, c->steps)), 0.0f, 1.0f);
    }

    // Ultra-fast (<0.03 ms) 1v1 Enemy-Perspective Tactical Move Predictor (Theory of Mind!)
    Vec compute_enemy_mind_dir(int k, int r, const Player& p, const Person& e) const {
        const Terrain& zr = land(r + 4);
        const Map& M = gi->M();
        int seenMe = std::max(0, r - int(c->delay));
        const Past& mySeen = history[seenMe % HIST];
        Vec meSeenPos = pos(mySeen.me);
        bool myArmedSeen = (mySeen.dart.st == D_HAND);
        bool myDartFlying = dart_flying(mySeen.dart.st);
        Vec mdA = pos(mySeen.dart), mdB = mdA;
        if (myDartFlying) {
            Dart tmp = mySeen.dart;
            for (int j = 0; j < 6 && dart_flying(tmp.st); ++j) {
                Line s = fly(tmp, meSeenPos, meSeenPos, seenMe + j);
                if (s.on) mdB = s.b;
            }
        }
        bool needPickup = (obs->d[k].st == D_GROUND);
        Vec eDartPos = pos(obs->d[k]);
        double late = sat((r - c->col_start + 70) / 110.0);

        Vec bestDir = vel(p) * (1.0 / double(c->run_v));
        if (bestDir.sq() > 1.0) bestDir = bestDir.unit();
        double bestSc = -1e18;
        for (int u = -1; u < 8; ++u) {
            Vec d = (u < 0) ? Vec{} : compass[u * 4];
            Body b(p);
            bool alive = true;
            for (int j = 0; j < 4; ++j) {
                if (!advance(b, d, r + j)) { alive = false; break; }
            }
            if (!alive) continue;
            Vec q = b.point();
            double sc = 0.0;
            sc += 0.9 * std::min(1.6, zr.sample(zr.room, q) / 1000.0);
            sc -= (0.65 + 0.90 * late) * zr.sample(zr.core, q) / 1000.0;
            i64 fall = wave_fall_step(*c, M.wave(cell_index(ir(q.x)), cell_index(ir(q.y))));
            if (fall >= 0) sc -= 14.0 * sat(1.0 - double(fall - (r + 4)) / 36.0);
            double dm = (q - meSeenPos).len() / 1000.0;
            if (myDartFlying) {
                double sd = std::sqrt(segmentSq(mdA - q, mdB - q));
                if (sd < dartRadius + 900.0) sc -= 28.0 * sat((dartRadius + 900.0 - sd) / 1100.0);
            }
            if (needPickup) {
                sc -= 1.8 * std::min(6.0, (q - eDartPos).len() / 1000.0);
            } else if (e.hand) {
                double ideal = myArmedSeen ? 3.8 : 2.2;
                sc -= 1.2 * std::abs(dm - ideal);
                if (myArmedSeen && dm < 6.8) {
                    Vec rad = (meSeenPos - pos(p)).unit();
                    sc += 0.9 * std::abs((q - pos(p)).dot(rad.left())) / 1000.0;
                }
            } else {
                sc -= 2.2 * std::max(0.0, 4.8 - dm);
            }
            if (sc > bestSc) { bestSc = sc; bestDir = d; }
        }
        return bestDir;
    }

    void trackPeople() {
        const int r=now-lag;
        enemies=0; nearest=1e9; focus=-1;
        double minCost=1e30;
        hasNopPred.fill(false);
        for(int k=0;k<n;++k) {
            Person& e=people[k];
            e.active=k!=seat && obs->p[k].alive;
            e.enemy=!is_mate(*gi,k) && k!=seat;
            if(!e.active) continue;
            if(obs->p[k].vis) { e.observed=obs->p[k]; last[k]=e.observed; lastSeen[k]=r; }
            else e.observed=hiddenPlayer(k,r);
            e.confidence=obs->p[k].vis?1:0.93/(1+fog[k].spread/3600);
            e.hand=obs->d[k].st==D_HAND && e.observed.st!=S_THROW;
            e.ready=e.hand ? -lag : 100;
            if(obs->d[k].st==D_GROUND) {
                double need=(pos(e.observed)-pos(obs->d[k])).len()-c->pick_r;
                e.ready=int(std::ceil(std::max(0.,need)/c->run_v))-lag;
                if(need>3600) e.ready=100;
            }
            Player& p=e.observed;
            Learning& learning=learned[k];
            if(obs->p[k].vis) learnAim(k,r,p);
            if(obs->p[k].vis && (p.st==S_SLASH || p.st==S_SLASHED) && r-learning.lastParry>c->slash_post+c->slash_pre) {
                const Dart& ours=history[r%HIST].dart;
                if(dart_flying(ours.st) && (pos(ours)-pos(p)).len()<c->slash_reach+2*c->dart_v) {
                    ++learning.parries; learning.lastParry=r;
                }
            }
            Vec target=here;
            for(int j=0;j<n;++j) if(j!=seat && j!=k && gi->team[j]!=gi->team[k] && obs->p[j].alive && obs->p[j].vis &&
                (pos(obs->p[j])-pos(p)).sq()<(target-pos(p)).sq()) target=pos(obs->p[j]);
            Vec v=vel(p);
            Vec carry=v*(1.0/c->run_v);
            if(carry.sq()>1) carry=carry.unit();
            if((p.st==S_THROW || p.st==S_THROWN) && v.sq()>100) carry=v.unit();
            if(p.st==S_DASH) carry=vec(p.ax,p.ay).unit();
            Vec chase=(target-pos(p)).unit(), side=chase.left();
            Vec item=chase;
            if(obs->d[k].st==D_GROUND) item=(pos(obs->d[k])-pos(p)).unit();
            bool still=v.sq()<1600;
            Vec smooth=carry;
            if(r>=4 && learning.record[(r-4)%HIST].time==r-4) {
                smooth=(pos(p)-learning.record[(r-4)%HIST].location)*(1./(4*c->run_v));
                if(smooth.sq()>1) smooth=smooth.unit();
            }
            Vec radial=(home-pos(p)).unit();
            Vec nopD4 = carry, nopD8 = smooth;
            double nopW = 0.0;
            if (e.enemy && obs->p[k].vis && brain.W &&
                (K.nopMotionW > 1e-4 || K.nopThrowScale > 1e-4 || K.nopParryScale > 1e-4 || K.nopDashScale > 1e-4)) {
                float nx[az_v7b::NOP_IN];
                extract_nop_features(k, r, p, e, chase, side, carry, smooth, nx);
                nopPred[k] = brain.eval_nop(nx);
                hasNopPred[k] = true;
                nopD4 = chase * double(nopPred[k].vr4) + side * double(nopPred[k].vl4);
                if (nopD4.sq() > 1.0) nopD4 = nopD4.unit();
                nopD8 = chase * double(nopPred[k].vr8) + side * double(nopPred[k].vl8);
                if (nopD8.sq() > 1.0) nopD8 = nopD8.unit();
                nopDir4[k] = nopD4;
                nopDir8[k] = nopD8;
                nopW = K.nopMotionW;
            }
            Vec segDir4 = smooth;
            double segW4 = 0.0;
            Vec mindDir = carry;
            double mindW = 0.0;
            if (n == 2 && e.enemy && obs->p[k].vis) {
                if (K.enemyMindW > 1e-4) {
                    mindDir = compute_enemy_mind_dir(k, r, p, e);
                    mindW = K.enemyMindW;
                }
                Vec relV = v * (1.0 / c->run_v);
                double vr = relV.dot(chase), vl = relV.dot(side);
                double avg4r = smooth.dot(chase), avg4l = smooth.dot(side);
                double curDist = (target - pos(p)).len();
                if (segCount > 0) {
                    for (int idx = std::max(0, segCount - 12); idx < segCount; ++idx) {
                        SegRec& sr = segHist[idx % SEG_CAP];
                        if (sr.time == r - 4 && !sr.hasFut) {
                            Vec d4 = (pos(p) - learning.record[(r - 4) % HIST].location) * (1.0 / (4.0 * c->run_v));
                            if (d4.sq() > 1.0) d4 = d4.unit();
                            Vec chOld = (selfAt(std::max(0, r - 4)) - learning.record[(r - 4) % HIST].location).unit();
                            if (chOld.sq() > 0.5) {
                                sr.fut4r = d4.dot(chOld);
                                sr.fut4l = d4.dot(chOld.left());
                                sr.hasFut = true;
                            }
                            break;
                        }
                    }
                }
                int usable = std::min(segCount, SEG_CAP);
                if (usable >= 16) {
                    struct Match { double d2; int idx; };
                    Match top[4] = {{1e30, -1}, {1e30, -1}, {1e30, -1}, {1e30, -1}};
                    bool myH = (history[std::max(0, r) % HIST].dart.st == D_HAND);
                    for (int i = 0; i < usable; ++i) {
                        const SegRec& sr = segHist[i];
                        if (!sr.hasFut || r - sr.time < 6) continue;
                        double d2 = 0.0;
                        if (sr.eHand != e.hand) d2 += 1.6;
                        if (sr.myHand != myH) d2 += 0.9;
                        double dd = (sr.dist - curDist) / 2600.0;
                        d2 += dd * dd;
                        double dvr = sr.vr - vr, dvl = sr.vl - vl;
                        double dar = sr.avg4r - avg4r, dal = sr.avg4l - avg4l;
                        d2 += 0.7 * (dvr * dvr + dvl * dvl) + 1.1 * (dar * dar + dal * dal);
                        if (d2 < top[3].d2) {
                            top[3] = {d2, i};
                            for (int q = 3; q > 0 && top[q].d2 < top[q - 1].d2; --q) std::swap(top[q], top[q - 1]);
                        }
                    }
                    if (top[0].idx >= 0 && top[0].d2 < 2.2) {
                        double ws = 0.0, mr = 0.0, ml = 0.0;
                        for (int q = 0; q < 4 && top[q].idx >= 0 && top[q].d2 < 3.0; ++q) {
                            double wq = std::exp(-1.5 * top[q].d2);
                            const SegRec& sq = segHist[top[q].idx];
                            mr += wq * sq.fut4r; ml += wq * sq.fut4l; ws += wq;
                        }
                        if (ws > 0.0) {
                            segDir4 = chase * (mr / ws) + side * (ml / ws);
                            if (segDir4.sq() > 1.0) segDir4 = segDir4.unit();
                            segW4 = 0.14;
                        }
                    }
                }
                if (segCount == 0 || segHist[(segCount - 1) % SEG_CAP].time != r) {
                    SegRec& nw = segHist[segCount % SEG_CAP];
                    nw.time = r;
                    nw.eHand = e.hand;
                    nw.myHand = (history[std::max(0, r) % HIST].dart.st == D_HAND);
                    nw.dist = curDist;
                    nw.vr = vr; nw.vl = vl;
                    nw.avg4r = avg4r; nw.avg4l = avg4l;
                    nw.hasFut = false;
                    ++segCount;
                }
            }
            array<Vec,MODES> dir={carry,Vec{},chase,side,side*(-1),chase*(-1),item,(carry+chase*0.6).unit(),smooth,radial,chase,nopD4,segDir4,mindDir};
            array<double,MODES> w={0.24,0.12,0.10,0.055,0.055,0.045,0.045,0.07,0.16,0.07,0.04,nopW,segW4,mindW};
            if(still) { w[0]=0.15; w[1]=0.24; }
            if(obs->d[k].st==D_GROUND) { w[6]+=0.24; w[0]*=0.75; w[2]*=0.5; }
            const int times[3]={4,8,13};
            int context=p.st==S_DASH || p.st==S_STUN ? 4:e.hand ? ((here-pos(p)).len()>7700?0:1):obs->d[k].st==D_GROUND?3:2;
            Forecast& forecast=learning.record[r%HIST];
            if(obs->p[k].vis && forecast.time!=r) {
                for(int u=0;u<3;++u) {
                    if(r<times[u]) continue;
                    const Forecast& old=learning.record[(r-times[u])%HIST];
                    if(old.time!=r-times[u]) continue;
                    for(int m=0;m<MODES;++m) {
                        double score=std::exp(-(old.point[m][u]-pos(p)).len()/(380+times[u]*46));
                        double& q=learning.success[old.context][m];
                        q+=0.04*(score-q);
                    }
                }
                forecast.time=r; forecast.context=context; forecast.location=pos(p);
            }
            for(int m=0;m<MODES;++m) w[m]*=std::exp(4.8*learning.success[context][m]);
            if(!obs->p[k].vis) {
                array<double,4> group{};
                for(int m=0;m<MODES;++m) group[m%4]+=w[m];
                for(int m=0;m<MODES;++m) w[m]*=fog[k].weight[m%4]/group[m%4];
            }
            double sum=0; for(double a:w) sum+=a;
            for(int m=0;m<MODES;++m) {
                Model& model=e.model[m]; model.w=w[m]/sum;
                if (m >= 11 && model.w < 1e-6) {
                    model.b = e.model[0].b;
                    model.history = e.model[0].history;
                    continue;
                }
                Body b(p);
                if(!obs->p[k].vis) { Vec q=fog[k].center[m%4]; b.x=ir(q.x); b.y=ir(q.y); }
                model.history[0]=b;
                for(int j=0;j<lag+FUTURE;++j) {
                    if(j==lag) model.b[0]=b;
                    Vec intent = (m == 11 && j >= 4) ? nopD8 : dir[m];
                    if(m!=0 && m!=1 && m!=11 && m!=13 && j<2 && !still) intent=carry;
                    if(m==6 && obs->d[k].st==D_GROUND) intent=(pos(obs->d[k])-b.point()).unit();
                    if(m==10 && !j && p.st==S_FREE && !p.cd && (target-pos(p)).len()<6300)
                        begin(b,A_DASH,(e.hand?chase:item),e.hand);
                    if((m==10 || m==2) && p.st==S_DASH && b.st==S_DASH && b.timer<=c->dash_post+c->dash_t-1 &&
                        b.timer>c->dash_post && (b.point()+b.speed()-target).len()<c->slash_reach) begin(b,A_MELEE,chase,e.hand);
                    predictStep(b,intent,r+j);
                    if(obs->p[k].vis) for(int u=0;u<3;++u) if(j+1==times[u]) forecast.point[m][u]=b.point();
                    if(j<lag) model.history[j+1]=b;
                    if(j>=lag) model.b[j-lag+1]=b;
                }
            }
            e.dist=(e.model[0].b[0].point()-here).len();
            e.occupied=(target-here).sq()>500*500 ? sat((e.dist-(pos(p)-target).len()+350)/3500.) : 0;
            if(e.enemy) {
                enemies++;
                nearest=std::min(nearest,e.dist);
                double cost=e.dist+1000*(1-e.confidence)+(wall(here,e.model[0].b[0].point(),now)?1300:0);
                if (n > 2 && K.ffaThirdParty > 1e-4) {
                    double vuln = 0.0;
                    if (e.observed.st == S_STUN) vuln += 1400.0;
                    else if (e.observed.st == S_RECALL) vuln += 1000.0;
                    if (e.ready > 4) vuln += 750.0;
                    vuln += 950.0 * e.occupied;
                    cost -= K.ffaThirdParty * vuln;
                }
                if(cost<minCost) { minCost=cost; focus=k; }
            }
        }
    }
    const Body& prediction(int k,int dt,int m=0) const {
        return dt<0 ? people[k].model[m].history[std::max(0,lag+dt)] : people[k].model[m].b[std::min(FUTURE,dt)];
    }
    // Own movement is current. A body push can locate a nearby opponent before vision catches up.
    void contactObservation() {
        if(now<=0) return;
        const Past& prev=history[(now-1)%HIST];
        const Action& a=prev.action;
        Body solo(prev.me);
        if(solo.st==S_RECALL && (a.mx || a.my || (a.act!=A_RECALL && a.act!=A_NONE))) {solo.st=S_FREE; solo.timer=0;}
        if(a.act) begin(solo,int(a.act),vec(a.ax,a.ay),prev.dart.st==D_HAND);
        Vec motion=vec(a.mx,a.my)*0.001;
        if(motion.sq()>1) motion=motion.unit();
        advance(solo,motion,now-1);
        Vec push=here-solo.point();
        double len=push.len();
        if(len>12 && len<c->body_r+36 && !circle_hits_wall(land(now-1).map,c->body_r+34,ir(here.x),ir(here.y))) {
            Vec other=here-push.unit(2*c->body_r);
            int owner=-1; double first=1e30,second=1e30;
            for(int k=0;k<n;++k) if(people[k].active) {
                double nearestModel=1e30;
                for(const Model& m:people[k].model) nearestModel=std::min(nearestModel,(m.b[0].point()-other).sq());
                if(nearestModel<first) {second=first;first=nearestModel;owner=k;}
                else second=std::min(second,nearestModel);
            }
            if(owner>=0 && first<3450*3450 && (second>2400*2400 || first<0.18*second)) {
                contactTime[owner]=now; contactPos[owner]=other;
            }
        }
        if (now >= 1 && dart_flying(prev.dart.st) && obs->my_dart().st == D_GROUND) {
            Dart simD = prev.dart;
            Vec dp = pos(obs->my_dart());
            bool wallHit = false;
            i64 speed = dart_step_len(*c, simD);
            {
                i64 sx = simD.x, sy = simD.y;
                if (simD.st == D_OUT) {
                    i64 m1 = imin(speed, simD.left);
                    sx += rdiv(simD.vx * m1, 1000); sy += rdiv(simD.vy * m1, 1000);
                } else if (speed > 0) {
                    i64 dx = ir(here.x) - sx, dy = ir(here.y) - sy;
                    i64 len = (i64)std::sqrt(double(dx * dx + dy * dy));
                    if (len <= speed) { sx = ir(here.x); sy = ir(here.y); }
                    else { sx += rdiv(dx * speed, len); sy += rdiv(dy * speed, len); }
                }
                i64 hx, hy;
                wallHit = (simD.st != D_CALL || !c->recall_wall) && seg_wall(land(now - 1).map, simD.x, simD.y, sx, sy, hx, hy);
            }
            bool possibleClash = false;
            if (!wallHit && c->clash) {
                for (int k = 0; k < n && !possibleClash; ++k) if (k != seat) {
                    if (dart_flying(obs->d[k].st) && (pos(obs->d[k]) - dp).len() < double(c->dart_v * (lag + 2) + 2 * c->dart_r + 500)) {
                        possibleClash = true;
                    }
                }
            }
            if (!wallHit && !possibleClash) {
                int blocker = -1; double bestD = 1e30, secD = 1e30;
                for (int k = 0; k < n; ++k) if (people[k].active && people[k].enemy && people[k].ready <= 1) {
                    double md = 1e30;
                    for (const Model& m : people[k].model) if (m.w >= 0.012) md = std::min(md, (m.b[0].point() - dp).len());
                    if (md < bestD) { secD = bestD; bestD = md; blocker = k; }
                    else secD = std::min(secD, md);
                }
                if (blocker >= 0 && bestD < c->slash_reach + 650 && (n == 2 || secD > bestD + 650)) {
                    enemyBlockTime[blocker] = now - 1;
                    enemyBlockPos[blocker] = dp;
                    ++learned[blocker].parries;
                    learned[blocker].lastParry = now - 1;
                    int remPost = int(c->slash_post) - 1;
                    if (remPost > 0) {
                        for (Model& m : people[blocker].model) {
                            if (m.w < 0.012) continue;
                            if (m.b[0].st == S_FREE) {
                                Body b = m.b[0];
                                Vec off = b.point() - dp;
                                double od = off.len();
                                if (od > c->slash_reach + 50) {
                                    Vec clamped = dp + off.unit(c->slash_reach * 0.85);
                                    if (!pit(clamped, now) && !circle_hits_wall(land(now).map, c->body_r, ir(clamped.x), ir(clamped.y))) {
                                        b.x = ir(clamped.x); b.y = ir(clamped.y);
                                    }
                                }
                                b.st = S_SLASHED; b.timer = remPost;
                                for (int j = 0; j < FUTURE; ++j) {
                                    m.b[j] = b;
                                    predictStep(b, {}, now + j);
                                }
                                m.b[FUTURE] = b;
                            }
                        }
                    }
                }
            }
        }
        for(int k=0;k<n;++k) {
            Person& e=people[k];
            int age=now-contactTime[k];
            if(!e.active || age>=lag) continue;
            for(Model& m:e.model) {
                Body base=age?m.history[lag-age]:m.b[0];
                base.x=ir(contactPos[k].x); base.y=ir(contactPos[k].y);
                for(int j=-age;j<FUTURE;++j) {
                    Body& current=j<0?m.history[lag+j]:m.b[j];
                    const Body& next=j+1<0?m.history[lag+j+1]:m.b[j+1];
                    Vec intent=next.speed()*(1./c->run_v);
                    if(intent.sq()>1) intent=intent.unit();
                    current=base; predictStep(base,intent,now+j);
                }
                m.b[FUTURE]=base;
            }
            e.dist=(e.model[0].b[0].point()-here).len(); e.confidence=1;
            if(e.enemy && (focus<0 || e.dist<nearest+300)) { nearest=e.dist; focus=k; }
        }
    }
    // Trace closed swept segments, including the stationary part of a returning dart.
    Line fly(Dart& d,Vec owner,Vec oldOwner,int t) const {
        if(!dart_flying(d.st)) return {};
        i64 speed=dart_step_len(*c,d);
        i64 x=d.x,y=d.y,st=d.st; Vec a=pos(d);
        bool caught=false;
        if(st==D_OUT) {
            speed=imin(speed,d.left); d.left-=speed;
            x+=rdiv(d.vx*speed,1000); y+=rdiv(d.vy*speed,1000);
        } else if(speed) {
            i64 dx=ir(owner.x)-x,dy=ir(owner.y)-y;
            i64 len=(i64)std::sqrt(double(dx*dx+dy*dy));
            if(len<=speed) { x=ir(owner.x); y=ir(owner.y); caught=true; }
            else { x+=rdiv(dx*speed,len); y+=rdiv(dy*speed,len); }
        }
        i64 hx,hy;
        bool hitWall=(st!=D_CALL || !c->recall_wall) && seg_wall(land(t).map,d.x,d.y,x,y,hx,hy);
        if(hitWall) { x=hx; y=hy; }
        d.x=x; d.y=y; d.age++;
        Vec end=pos(d);
        if(hitWall) d.st=D_GROUND;
        else if(st==D_OUT && d.left<=0) { d.st=D_BACK; d.age=0; d.vx=d.vy=0; }
        else if(st!=D_OUT && (caught || segmentSq(a-oldOwner,end-owner)<=c->catch_r*c->catch_r)) d.st=D_HAND;
        return {a,end,true};
    }
    void knownDart(int k,int model,double weight) {
        Dart d=obs->d[k];
        const Player& p=obs->p[k];
        if(!dart_flying(d.st) && p.st!=S_THROW && p.st!=S_RECALL) return;
        Threat h; h.known=true; h.weight=weight; h.owner=k;
        h.returning=d.st==D_BACK || d.st==D_CALL || d.st==D_RISE;
        bool any=false;
        for(int j=-lag;j<HORIZON;++j) {
            Vec a,b;
            if(people[k].active) { a=prediction(k,j,model).point(); b=prediction(k,j+1,model).point(); }
            else a=b=pos(p);
            if(j+lag+1==p.timer && p.st==S_THROW && d.st==D_HAND) {
                d.st=D_OUT; d.left=c->range; d.age=0; d.x=ir(b.x); d.y=ir(b.y); d.vx=p.ax; d.vy=p.ay;
                continue;
            }
            if(j+lag+1==p.timer && p.st==S_RECALL && d.st==D_RISE) { d.st=D_CALL; d.age=0; }
            Line s=fly(d,b,a,now+j);
            if(s.on && d.st==D_HAND && people[k].active) people[k].ready=std::min(people[k].ready,j+1);
            if(j>=0 && s.on) { h.s[j]=s; any=true; }
            if(j<0 && s.on) {
                const auto& old=history[(now+j)%HIST];
                const auto& next=history[(now+j+1)%HIST];
                if(old.me.st==S_SLASH && old.me.timer==1 && c->block) {
                    Vec delta=s.a-pos(next.me);
                    if(delta.len()<=c->slash_reach && delta.dot(vec(old.me.ax,old.me.ay))>=c->block_cos*delta.len() && !wall(pos(next.me),s.a,now+j)) return;
                }
                if(dart_flying(old.dart.st) && next.dart.st==D_GROUND && (pos(next.dart)-s.b).len()<c->dart_v+2*c->dart_r) {
                    int pickup=int(std::ceil(std::max(0.,(b-pos(next.dart)).len()-c->pick_r-350)/c->run_v));
                    people[k].ready=std::min(people[k].ready,j+1+pickup);
                    return;
                }
            }
        }
        if(any) threats.push_back(h);
    }
    bool hiddenFrom(int k,int t) const {
        const Player& p=history[std::clamp(t,0,now)%HIST].me;
        if(p.expose || dart_flying(history[std::clamp(t,0,now)%HIST].dart.st)) return false;
        return cell_of_point(*c,gi->M(),p.x,p.y,t)==C_GRASS && (pos(p)-prediction(k,std::clamp(t-now,-lag,FUTURE)).point()).len()>c->see_r;
    }
    void imagined(int k) {
        const Person& e=people[k];
        if(e.ready>=HORIZON-3 || !e.enemy || e.dist>c->range+3800) return;
        int start=std::max(e.ready,-lag);
        if(e.observed.st!=S_FREE) start=std::max(start,int(e.observed.timer)-lag);
        if(start>=HORIZON-3) return;
        double interest=1;
        for(int q=0;q<n;++q) if(q!=k && q!=seat && people[q].active && gi->team[q]!=gi->team[k]) {
            double dist=(prediction(q,0).point()-prediction(k,0).point()).len();
            if(dist<e.dist-700) interest=std::min(interest,0.48);
        }
        const int shots[4]={start,start+2,start+5,start+9};
        const array<double,6> prior={0.19,0.12,0.14,0.15,0.12,0.28};
        array<double,6> weights{};
        double total=0;
        for(int a=0;a<6;++a) {
            weights[a]=prior[a]*std::exp(5.5*learned[k].aimSkill[a]); total+=weights[a];
        }
        for(int u=0;u<4;++u) for(int m=0;m<(obs->p[k].vis?1:n>4?2:4);++m) {
            double place=obs->p[k].vis?1:fog[k].weight[m];
            if(place<0.055) continue;
            int at=shots[u], seen=std::clamp(now+at-int(c->delay),0,now);
            if(at+c->throw_pre>=HORIZON) continue;
            Vec origin=prediction(k,at,m).point();
            Vec self=selfAt(seen);
            double distance=(self-origin).len();
            if(distance>c->range+2400) continue;
            bool hidden=hiddenFrom(k,seen);
            array<Vec,6> dirs{}; array<double,6> mass{}; int count=0;
            for(int a=0;a<6;++a) {
                Vec target=a==5 && n<=4 && (m==0 || place>0.25)?modeledAim(origin,seen,distance/(0.81*c->dart_v)):
                    priorAim(std::min(a,4),seen,distance/(0.81*c->dart_v));
                Vec dir=(target-origin).unit();
                int i=0; while(i<count && dirs[i].dot(dir)<0.9987) ++i;
                if(i==count) dirs[count++]=dir;
                mass[i]+=weights[a]/total;
            }
            for(int a=0;a<count;++a) {
                Vec dir=dirs[a]*1000;
                Vec release=origin+prediction(k,at,m).speed()*(0.40*c->throw_pre);
                Dart d; d.st=D_OUT; d.x=ir(release.x); d.y=ir(release.y); d.vx=ir(dir.x); d.vy=ir(dir.y); d.left=c->range;
                Threat h; h.owner=k;
                h.signal=at+int(c->delay)+1;
                double nopMul = 1.0;
                if (hasNopPred[k] && K.nopThrowScale > 1e-4) {
                    nopMul = std::clamp(1.0 + K.nopThrowScale * (double(nopPred[k].p_throw) - 0.16) * 2.6, 0.72, 2.15);
                }
                h.weight=interest*nopMul*place*(hidden?0.14:1.0)*(u==0?0.34:u==1?0.26:u==2?0.23:0.17)*mass[a];
                bool any=false;
                for(int j=at+int(c->throw_pre);j<HORIZON && d.st==D_OUT;++j) {
                    Line line=fly(d,origin,origin,now+j);
                    double possible=c->run_v*(j+1)+c->dash_t*(c->dash_v-c->run_v)+dartRadius+600;
                    if(j>=0 && segmentSq(line.a-here,line.b-here)<possible*possible) { h.s[j]=line; any=true; }
                }
                if(any) threats.push_back(h);
            }
        }
    }

    void crossfire(int k) {
        const Person& shooter=people[k];
        if(n!=4 || !shooter.active || shooter.ready>=6 || shooter.occupied<0.15) return;
        int first=std::max(-lag,shooter.ready);
        if(shooter.observed.st!=S_FREE) first=std::max(first,int(shooter.observed.timer)-lag);
        for(int q=0;q<n;++q) if(q!=k && q!=seat && people[q].active && gi->team[q]!=gi->team[k]) {
            for(int at: {first,first+3,first+6}) {
                if(at+c->throw_pre>=HORIZON) continue;
                Vec origin=prediction(k,at).point(),target=prediction(q,at+3).point();
                Vec v=target-origin;
                if(v.len()>c->range+1300 || (here-origin).dot(v)<0 || std::abs((here-origin).dot(v.unit().left()))>3400) continue;
                Vec dir=v.unit(1000);
                Dart d; d.st=D_OUT; d.x=ir(origin.x); d.y=ir(origin.y); d.vx=ir(dir.x); d.vy=ir(dir.y); d.left=c->range;
                Threat h; h.owner=k; h.signal=at+int(c->delay)+1; h.weight=0.18*shooter.occupied;
                bool any=false;
                for(int j=at+int(c->throw_pre);j<HORIZON && d.st==D_OUT;++j) {
                    Line s=fly(d,origin,origin,now+j);
                    if(j>=0) { h.s[j]=s; any=true; }
                }
                if(any) threats.push_back(h);
            }
        }
    }

    void prepareRush(int k) {
        const Person& e=people[k];
        if(!e.active || !e.enemy || e.dist>7600) return;
        const Player& p=e.observed;
        int pre=int(c->dash_pre), travel=int(c->dash_t);
        int total=int(c->dash_pre+c->dash_t+c->dash_post);
        bool known=p.st==S_DASH;
        for(int seed=0;seed<(known?1:3);++seed) {
            int at=known? -lag-(total-int(p.timer)) : -lag+int(p.cd)+seed*4;
            if(!known && p.st!=S_FREE) at=std::max(at,int(p.timer)-lag);
            if(at+pre+3>=HORIZON) continue;
            int seen=std::clamp(now+at-int(c->delay),0,now);
            Vec origin=known?pos(p):prediction(k,at).point();
            if(known) {
                int moved=std::clamp(total-int(p.timer)-pre,0,travel);
                origin=origin-vec(p.ax,p.ay)*(double(moved)*c->dash_v/1000);
            }
            if(!known && (origin-selfAt(seen)).len()>5700) continue;
            for(int m=0;m<(known?1:2);++m) {
                Vec d=known?vec(p.ax,p.ay).unit():(selfAt(seen)+vel(history[seen%HIST].me)*(m?5.:0.)-origin).unit();
                for(int move=1;move<travel;++move) {
                    int hit=at+pre+move+int(c->slash_pre)-1;
                    if(hit<0 || hit>=HORIZON) continue;
                    Vec point=origin+d*((move+1)*c->dash_v);
                    if(pit(point,now+hit) || wall(origin,point,now+hit)) continue;
                    int sight=std::clamp(now+hit-int(c->slash_pre)-int(c->delay)+1,0,now);
                    Vec aim=(selfAt(sight)-point).unit();
                    double w=known?1.0:(m?0.38:0.62)*(seed?0.32:0.36);
                    if(!known && hiddenFrom(k,seen)) w*=0.28;
                    if (!known && hasNopPred[k] && K.nopDashScale > 1e-4) {
                        w *= std::clamp(1.0 + K.nopDashScale * (double(nopPred[k].p_dash) - 0.10) * 2.8, 0.70, 2.10);
                    }
                    rushes.push_back({point,aim,d,w,k,hit});
                }
            }
        }
    }

    array<double,FUTURE+1> flight{};
    struct Shot { Vec dir; double quality=0; int target=-1; };
    void prepareEvasion(int k) {
        Person& e=people[k];
        int react=std::min(FUTURE-1,int(c->delay)+1);
        for(int m=0;m<MODES;++m) {
            if (e.model[m].w < 0.012) continue;
            Vec side=(e.model[m].b[react].point()-here).unit().left();
            for(int option=0;option<4;++option) {
                Body b=e.model[m].b[react];
                if(b.st==S_RECALL) { b.st=S_FREE; b.timer=0; }
                Evasion& ev=e.evade[m][option];
                Vec move=option%2?side:side*(-1);
                ev.point[react]=b.point();
                bool canDash=option>=2 && e.observed.cd<=lag+react;
                for(int j=react;j<FUTURE;++j) {
                    if(canDash && b.st==S_FREE) {
                        begin(b,A_DASH,move,e.hand); canDash=false;
                    }
                    predictStep(b,move,now+j);
                    ev.point[j+1]=b.point();
                }
            }
        }
    }
    double testAim(int k,Vec origin,Vec aim,double cutoff) const {
        const Person& e=people[k];
        double sum=0;
        int begin=int(c->throw_pre);
        const int react=int(c->delay)+1;
        double parryMod = (0.58 - 0.18 * e.occupied) * K.m[12];
        if (hasNopPred[k] && K.nopParryScale > 1e-4) {
            parryMod *= std::clamp(1.0 + K.nopParryScale * (double(nopPred[k].p_parry) - 0.22) * 2.2, 0.55, 1.80);
        }
        parryMod = std::min(0.95, parryMod);
        for(int m=0;m<MODES;++m) {
            const Model& model=e.model[m];
            if (model.w < 0.012) continue;
            double natural=0,early=0,parry=0;
            array<double,4> evasive{};
            auto contact=[&](Vec a,Vec b) {
                double d2=segmentSq(a,b);
                if(d2>(dartRadius+180)*(dartRadius+180)) return 0.;
                return sat((dartRadius+180-std::sqrt(d2))/340);
            };
            for(int j=begin;j<FUTURE;++j) {
                double a=flight[j],b=std::min(cutoff,flight[j+1]);
                if(a>cutoff || b<a || a>=c->range) break;
                Vec from=origin+aim*a, to=origin+aim*b;
                const Body& p=model.b[j];
                double cover=contact(from-p.point(),to-model.b[j+1].point());
                natural=std::max(natural,cover);
                if(j<react) early=std::max(early,cover);
                else {
                    for(int u=0;u<4;++u) {
                        const auto& ep=e.evade[m][u].point;
                        evasive[u]=std::max(evasive[u],contact(from-ep[j],to-ep[j+1]));
                    }
                    int canStart=j+1-int(c->slash_pre);
                    if(c->block && canStart>=react && e.ready<=canStart && model.b[canStart].st==S_FREE) {
                        Vec base=model.b[canStart].point();
                        double sep=(from-base).len();
                        if(sep<=c->slash_reach+200) {
                            double chance=sat((c->slash_reach+200-sep)/420);
                            parry=std::max(parry,chance);
                        }
                    }
                }
            }
            double average=0,least=1;
            for(double q:evasive) { average+=q*0.25; least=std::min(q,least); }
            double distracted=e.occupied*0.19;
            double late=((0.44+distracted)*natural+(0.29-0.4*distracted)*average+(0.27-0.6*distracted)*least)
                *(1.0 - parryMod * parry);
            sum+=model.w*(e.enemy?std::max(early,late):std::max(natural,average));
        }
        return sum;
    }
    Shot aimShot(Vec origin) const {
        Shot result;
        for(int k=0;k<n;++k) {
            const Person& e=people[k];
            if(!e.active || !e.enemy || e.dist>c->range+3500 || e.confidence<0.17) continue;
            array<Vec,30> dirs{};
            int count=0;
            auto add=[&](Vec v) {
                v=v.unit();
                if(v.sq()<0.5) return;
                for(int i=0;i<count;++i) if(dirs[i].dot(v)>0.99985) return;
                if(count<(int)dirs.size()) dirs[count++]=v;
            };
            Vec average{};
            for(int m=0;m<MODES;++m) {
                const Model& model=e.model[m];
                if (model.w < 0.012) continue;
                double error=1e30; Vec best;
                for(int j=int(c->throw_pre)+1;j<=FUTURE && flight[j-1]<c->range;++j) {
                    Vec delta=model.b[j].point()-origin;
                    double dd=std::abs(flight[j]-delta.len());
                    if(dd<error) { error=dd; best=delta; }
                }
                add(best); average=average+best.unit()*model.w;
            }
            add(average);
            add(e.model[0].b[0].point()-origin);
            add(average+average.left()*0.085); add(average-average.left()*0.085);
            for(int m: {0,1,8}) for(int u=0;u<2;++u) {
                Vec at{}; double err=1e30;
                for(int j=int(c->delay)+2;j<=FUTURE && flight[j-1]<c->range;++j) {
                    Vec d=e.evade[m][u].point[j]-origin;
                    double delta=std::abs(d.len()-flight[j]);
                    if(delta<err) {err=delta; at=d;}
                }
                add(at);
            }
            for(int i=0;i<count;++i) {
                Vec aim=dirs[i],end=origin+aim*double(c->range);
                i64 hx,hy;
                double cutoff=c->range;
                if(seg_wall(land(now).map,ir(origin.x),ir(origin.y),ir(end.x),ir(end.y),hx,hy))
                    cutoff=std::min(cutoff,(vec(hx,hy)-origin).len());
                if(cutoff<100) continue;
                double v=testAim(k,origin,aim,cutoff)*e.confidence;
                for(int q=0;q<n;++q) {
                    if(q==k || !people[q].active || people[q].dist>c->range+2200) continue;
                    Vec rel=prediction(q,0).point()-origin;
                    double along=rel.dot(aim);
                    if(along < -600 || along>cutoff+2000 || std::abs(rel.dot(aim.left()))>3400) continue;
                    v+=testAim(q,origin,aim,cutoff)*(people[q].enemy?0.30:-1.8)*people[q].confidence;
                }
                // A distant wall impact strands the dart outside immediate pickup range.
                if(cutoff<c->range-10 && cutoff>c->pick_r+200) v-=0.042;
                if(v>result.quality) result={aim,v,k};
            }
        }
        return result;
    }
    void build_tick_ctx_and_cache() {
        std::memset(tickCtx, 0, sizeof(tickCtx));
        myKills = int(obs->me().kills);
        maxOppKills = 0;
        int e1 = -1, e2 = -1;
        double d1 = 1e9, d2 = 1e9;
        for (int k = 0; k < n; ++k) {
            leafEnDartGround[k] = false;
            if (!people[k].active || !people[k].enemy) continue;
            leafEnPos[k] = prediction(k, HORIZON).point();
            leafEnReady[k] = people[k].ready;
            if (obs->d[k].st == D_GROUND) {
                leafEnDartGround[k] = true;
                leafEnDartPos[k] = pos(obs->d[k]);
            }
            if (int(people[k].observed.kills) > maxOppKills) maxOppKills = int(people[k].observed.kills);
            if (people[k].dist < d1) { d2 = d1; e2 = e1; d1 = people[k].dist; e1 = k; }
            else if (people[k].dist < d2) { d2 = people[k].dist; e2 = k; }
        }
        leadFactor = (n > 2 && enemies >= 2) ? std::clamp(double(myKills - maxOppKills) / 2.0, -1.0, 1.0) : 0.0;

        double late = sat((now - c->col_start + 75) / 110.);
        int j = 0;
        tickCtx[j++] = cf(double(now) / double(imax(1, c->steps)), 0.0f, 1.0f);
        tickCtx[j++] = cf(late, 0.0f, 1.0f);
        tickCtx[j++] = cf(double(enemies) / 3.0, 0.0f, 1.0f);
        tickCtx[j++] = cf(double(myKills) / 3.0, 0.0f, 1.5f);
        tickCtx[j++] = cf(double(maxOppKills) / 3.0, 0.0f, 1.5f);
        tickCtx[j++] = cf(double(myKills - maxOppKills) / 3.0, -1.0f, 1.0f);
        tickCtx[j++] = cf(recovery, 0.0f, 1.0f);
        tickCtx[j++] = cf(pressure, 0.0f, 1.0f);
        tickCtx[j++] = cf(flank, 0.0f, 1.0f);
        tickCtx[j++] = cf(double(threats.size()) / 12.0, 0.0f, 1.5f);
        if (e1 >= 0) {
            const Person& pe = people[e1];
            tickCtx[j++] = cf(double(pe.observed.cd) / double(imax(1, c->dash_cd)), 0.0f, 1.0f);
            tickCtx[j++] = cf(pe.occupied, 0.0f, 1.0f);
            tickCtx[j++] = cf(double(learned[e1].parries) / 4.0, 0.0f, 1.5f);
            tickCtx[j++] = cf(double(pe.observed.kills) / 3.0, 0.0f, 1.5f);
            tickCtx[j++] = hasNopPred[e1] ? cf(nopPred[e1].p_throw, 0.0f, 1.0f) : 0.16f;
        } else {
            tickCtx[j++] = 0.0f; tickCtx[j++] = 0.0f; tickCtx[j++] = 0.0f; tickCtx[j++] = 0.0f; tickCtx[j++] = 0.0f;
        }
        tickCtx[j++] = (e2 >= 0) ? cf(people[e2].occupied, 0.0f, 1.0f) : 0.0f;

        if (brain.W && K.alphaVal > 1e-4) {
            brain.precompute_ctx(tickCtx, n > 2, h1Ctx);
        }
    }

    void extract_pos_phi(Vec q, int dt, bool armed_at_q, double dart_dist_q, int my_cd_q,
                         float pos_f[az_v7b::POS_DIM]) const {
        const int tq = now + dt;
        const Terrain& z = land(tq);
        const Map& M = gi->M();
        double room = z.sample(z.room, q) / 2000.0;
        double core = z.sample(z.core, q) / 8000.0;
        int gx = cell_index(ir(q.x)), gy = cell_index(ir(q.y));
        int cell = z.map.at(gx, gy);
        i64 fall = wave_fall_step(*c, M.wave(gx, gy));
        double fallUrg = (fall < 0) ? 0.0 : sat(1.0 - double(fall - tq) / 45.0);

        int e1 = -1, e2 = -1, e3 = -1;
        double d1 = 1e9, d2 = 1e9, d3 = 1e9;
        Vec p1{}, p2{};
        for (int k = 0; k < n; ++k) if (people[k].active && people[k].enemy) {
            Vec ep = (dt == HORIZON) ? leafEnPos[k] : prediction(k, dt).point();
            double d = (q - ep).len();
            if (d < d1) { d3 = d2; e3 = e2; d2 = d1; e2 = e1; p2 = p1; d1 = d; e1 = k; p1 = ep; }
            else if (d < d2) { d3 = d2; e3 = e2; d2 = d; e2 = k; p2 = ep; }
            else if (d < d3) { d3 = d; e3 = k; }
        }
        bool hiddenGrass = (cell == C_GRASS && d1 > c->see_r);
        double pincer = 0.0;
        if (e1 >= 0 && e2 >= 0) {
            Vec u1 = (p1 - q).unit(), u2 = (p2 - q).unit();
            pincer = -u1.dot(u2);
        }
        double guardDart = 1.5;
        if (e1 >= 0 && leafEnDartGround[e1]) guardDart = (q - leafEnDartPos[e1]).len() / 6000.0;

        int j = 0;
        pos_f[j++] = cf(room, 0.0f, 1.5f);
        pos_f[j++] = cf(core, 0.0f, 1.5f);
        pos_f[j++] = cf(fallUrg, 0.0f, 1.0f);
        pos_f[j++] = hiddenGrass ? 1.0f : 0.0f;
        pos_f[j++] = armed_at_q ? 1.0f : -1.0f;
        pos_f[j++] = cf(double(my_cd_q) / double(imax(1, c->dash_cd)), 0.0f, 1.0f);
        pos_f[j++] = cf(dart_dist_q / 6000.0, 0.0f, 1.5f);
        pos_f[j++] = (e1 >= 0) ? cf(d1 / 8000.0, 0.0f, 1.5f) : 1.5f;
        pos_f[j++] = (e1 >= 0) ? cf(double(people[e1].ready - dt) / 12.0, -0.5f, 1.5f) : 1.5f;
        pos_f[j++] = (e2 >= 0) ? cf(d2 / 8000.0, 0.0f, 1.5f) : 1.5f;
        pos_f[j++] = (e2 >= 0) ? cf(double(people[e2].ready - dt) / 12.0, -0.5f, 1.5f) : 1.5f;
        pos_f[j++] = (e3 >= 0) ? cf(d3 / 8000.0, 0.0f, 1.5f) : 1.5f;
        pos_f[j++] = cf(pincer, -1.0f, 1.0f);
        pos_f[j++] = cf(guardDart, 0.0f, 1.5f);
        pos_f[j++] = (e1 >= 0) ? cf(sat((double(c->range) - d1) / 3500.0), 0.0f, 1.0f) : 0.0f;
        pos_f[j++] = (e1 >= 0) ? cf(sat((3200.0 - d1) / 2200.0), 0.0f, 1.0f) : 0.0f;
    }

    double positionValue(Vec q,int dt,bool picked=false) const {
        const Terrain& z=land(now+dt);
        double room=z.sample(z.room,q)/1000;
        double center=z.sample(z.core,q)/1000;
        double late=sat((now-c->col_start+75)/110.);
        double v=-(0.72+0.92*late)*K.m[1]*center + 0.9*K.m[2]*std::min(1.7,room);
        v+=(1.0+2.4*flank)*terrain[strategyPhase].sample(strategy,q);
        if(room<0.38) v-=1.65*K.m[2]*(0.38-room);
        int cell=cell_of_point(*c,gi->M(),ir(q.x),ir(q.y),now+dt);
        int wave=gi->M().wave(cell_index(ir(q.x)),cell_index(ir(q.y)));
        i64 fall=wave_fall_step(*c,wave);
        if(fall>=0) v-=17*K.m[2]*sat(1-(fall-now-dt)/36.);
        bool armed=obs->my_dart().st==D_HAND || picked;
        double near=100,second=100, distFocus=0;
        Vec nearP1{}, nearP2{};
        for(int k=0;k<n;++k) {
            if(!people[k].active) continue;
            Vec en=prediction(k,dt).point();
            double dist=(q-en).len()/1000.;
            if(!people[k].enemy) { v-=1.5*std::max(0.,1.8-dist); continue; }
            if(dist<near) { second=near; nearP2=nearP1; near=dist; nearP1=en; } else if(dist<second) { second=dist; nearP2=en; }
            if(k==focus) distFocus=dist;
            if(people[k].ready<=dt+1) v-=(armed?1.55:2.65)*K.m[3]*std::max(0.,(armed?2.55:4.65)-dist);
            if(n==2 && armed && k==focus && obs->d[k].st==D_GROUND && dist<8.0) {
                Vec item=pos(obs->d[k]);
                double enemyWalk=(en-item).len()/1000.;
                double myWalk=(q-item).len()/1000.;
                double open=!wall(q,item,now+dt) && !wall(q,en,now+dt)?1.:0.35;
                double guard=sat((enemyWalk-1.2)/2.6)*sat((7.-enemyWalk)/2.);
                v+=2.3*open*guard*sat((enemyWalk+0.6-myWalk)/2.2);
            }
            if(people[k].ready>dt-1 && dist<5.15) {
                Vec dir=q-en;
                double danger=pitBehind(q,dir,now+dt);
                double nearKick=sat((5.15-dist)/2.9);
                double cost=n==2?3.1+7.3*late:2.4+5.8*late;
                v-=cost*K.m[4]*danger*nearKick;
                if(!armed && dist<4.6) v+=(1.7+2.3*late)*pitBehind(en,dir*(-1),now+dt)*nearKick;
            }
        }
        if(focus>=0) {
            double range=people[focus].ready<dt+3?4.0:2.6-1.2*pressure;
            if(armed) v-=(enemies>1?0.67+0.95*pressure:1.38+2.35*pressure)*K.m[5]*std::max(0.,distFocus-range);
            if(!armed && obs->my_dart().st!=D_GROUND && obs->my_dart().st!=D_RISE)
                v-=0.38*K.m[5]*std::max(0.,distFocus-6.0);
        }
        if(enemies>1) {
            v-=1.55*K.m[6]*std::max(0.,5.8-second);
            if (K.ffaPincer > 1e-4 && second < 7.2) {
                Vec u1 = (nearP1 - q).unit(), u2 = (nearP2 - q).unit();
                double pinc = -u1.dot(u2);
                if (pinc > 0.15) v -= K.ffaPincer * (pinc - 0.15) * sat((7.2 - second) / 3.8);
            }
        }
        if(cell==C_GRASS && near>c->see_r/1000.) {
            v+=(armed?1.7:0.55)*K.m[7];
            if(obs->me().expose<=dt && armed) v+=0.8*K.m[7];
        }
        const Dart& d=obs->my_dart();
        if(!picked && (d.st==D_GROUND || d.st==D_RISE)) {
            double dist=(pos(d)-q).len()/1000.;
            v-=recovery*1.42*K.m[8]*std::min(6.0,std::max(0.,dist-c->pick_r/1000.));
        }
        return v;
    }

    struct Path {
        array<Vec,HORIZON+1> p{};
        array<int,HORIZON+1> st{};
        double terrainCost=0;
        int pickup=99;
    };
    Path routePath(const Route& r) const {
        Path path;
        Body b(obs->me());
        bool hand=obs->my_dart().st==D_HAND;
        if(b.st==S_RECALL && r.action!=A_RECALL && (r.move.sq()>0 || r.action)) { b.st=S_FREE; b.timer=0; }
        begin(b,r.action,r.aim,hand);
        Vec move=r.move;
        path.p[0]=here; path.st[0]=b.st;
        for(int j=0;j<HORIZON;++j) {
            if(r.turn==j) move=r.after;
            if(r.follow==j) begin(b,A_MELEE,{1,0},hand);
            Body old=b;
            if(!advance(b,move,now+j)) {
                bool locked=(old.st!=S_FREE && old.st!=S_THROW && old.st!=S_THROWN);
                if(j==0 || locked) path.terrainCost=std::max(path.terrainCost,280.0-4*j);
                else path.terrainCost=std::max(path.terrainCost, std::max(0.,(6.0-j)*0.73));
                b=old; move={};
                if(!advance(b,move,now+j)) { b.x=old.x; b.y=old.y; b.vx=b.vy=0; }
            }
            path.p[j+1]=b.point(); path.st[j+1]=b.st;
            if(obs->my_dart().st==D_GROUND && path.pickup>j && (b.point()-pos(obs->my_dart())).sq()<=c->pick_r*c->pick_r)
                path.pickup=j;
        }
        return path;
    }
    double meleeValue(const Path& p,Vec aim,int hit,bool armed) const {
        if(hit<1 || hit>HORIZON) return 0;
        Vec self=p.p[hit];
        double result=0;
        for(int k=0;k<n;++k) {
            const Person& e=people[k];
            if(!e.active || e.dist>7500) continue;
            double score=0;
            for(int m=0;m<MODES;++m) {
                if (e.model[m].w < 0.012) continue;
                const Body& b=e.model[m].b[hit];
                Vec delta=b.point()-self;
                double d=delta.len();
                double reach=armed?c->slash_reach:c->kick_reach;
                if(d>reach+270 || (!armed && kickProtected(e.model[m].b[hit-1]))) continue;
                if(d>c->body_r && delta.dot(aim)<d*(armed?c->slash_cos:c->kick_cos)/1000.) continue;
                if(wall(self,b.point(),now+hit-1)) continue;
                double late=sat((now-c->col_start+10)/90.);
                double sbHunt = (n > 2 && enemies >= 2) ? (1.0 - 0.16 * K.ffaScoreboard * leadFactor) : 1.0;
                double strength=(armed?32.0+13.0*pressure:12.2+5.0*late)*K.m[9]*sbHunt;
                if(!armed) {
                    strength+=(15+6*late)*K.m[9]*sbHunt*pitBehind(b.point(),delta,now+hit);
                    if(b.st==S_DASH || b.st==S_RECALL || b.st==S_SLASHED || b.st==S_KICKED) strength+=2.2;
                }
                score+=strength*sat((reach+220-d)/440)*e.model[m].w;
            }
            result+=score*(e.enemy?e.confidence:-1.8);
        }
        return result;
    }
    Vec meleeAim(const Path& p,int hit) const {
        if(focus<0) return {1,0};
        Vec sum{}; double best=-1;
        for(int k=0;k<n;++k) if(people[k].active && people[k].enemy) {
            Vec v{}; double w=0;
            for(const Model& m:people[k].model) {
                Vec d=m.b[hit].point()-p.p[hit];
                double factor=m.w*sat((c->slash_reach+750-d.len())/800);
                v=v+d.unit()*factor; w+=factor;
            }
            w*=people[k].confidence;
            if(w>best) { best=w; sum=v; }
        }
        Vec aim=sum.unit();
        return aim.sq()>0.5?aim:(prediction(focus,0).point()-here).unit();
    }
    double evaluate(Route r,const Shot& shot) const {
        Path path=routePath(r);
        double value=-path.terrainCost;
        value+=0.20*positionValue(path.p[3],3,path.pickup<3)+0.40*positionValue(path.p[7],7,path.pickup<7)
            +0.40*positionValue(path.p[HORIZON],HORIZON,path.pickup<HORIZON);
        bool armed=obs->my_dart().st==D_HAND;
        if(path.pickup<99 && r.action!=A_RECALL) value+=(4.3-0.19*path.pickup)*K.m[8];
        bool strike=r.action==A_MELEE || r.follow>=0;
        bool slash=strike && armed;
        int hit=(armed?int(c->slash_pre):int(c->kick_pre))+std::max(0,r.follow);
        Vec strikeAim=r.follow>=0?meleeAim(path,hit):r.aim;
        if(r.parry>=0) strikeAim=(threats[r.parry].s[hit-1].a-path.p[hit]).unit();
        double melee=0;
        if(strike) {
            melee=meleeValue(path,strikeAim,hit,armed);
            double discount=1/(1+0.085*std::max(0,r.follow));
            value+=discount*melee-(armed?4.1:3.7);
        }
        if(r.action==A_THROW) {
            double sbHunt = (n > 2 && enemies >= 2) ? (1.0 - 0.16 * K.ffaScoreboard * leadFactor) : 1.0;
            double need=(n==2?0.29:enemies>1?0.235:0.27)+0.14*std::tanh(K.raw[11]);
            if (n > 2 && enemies >= 2) {
                need += 0.05 * K.ffaScoreboard * leadFactor;
                for (int q = 0; q < n; ++q) if (q != shot.target && people[q].active && people[q].enemy &&
                    people[q].ready <= 3 && people[q].dist < 5600 && !wall(here, prediction(q, 0).point(), now)) {
                    need += 0.035 * K.ffaScoreboard;
                    break;
                }
            }
            if(shot.target>=0) {
                const Person& target=people[shot.target];
                if(target.ready>4) need-=n==2?0.083:0.065;
                else need+=0.20*sat((target.dist-3700)/2200);
                if(target.hand && learned[shot.target].parries) need+=0.13*K.m[12]*sat((target.dist-3400)/1750.);
                need-=(0.075 + (n > 2 ? 0.055 * K.ffaThirdParty : 0.0))*target.occupied;
                if(target.observed.st!=S_STUN) need+=0.12*sat((now-c->col_start)/90.);
                if(shot.target==focus && target.observed.st!=S_STUN)
                    need+=0.15*pressure*sat((target.dist-2100)/1900);
            }
            value+=24*K.m[10]*sbHunt*(shot.quality-(n==2?1.32:1.28)*need);
        }
        if(r.action==A_DASH) {
            value-=(1.85-1.1*pressure)*K.m[13];
            if(focus>=0 && people[focus].ready<7 && nearest<7900 && !hiddenFrom(focus,now)) value-=4.8*K.m[13];
        }
        if(r.action==A_RECALL) {
            double dist=(pos(obs->my_dart())-here).len()/1000.;
            value+=(std::min(6.4,1.2+0.85*dist)+1.6*(1-recovery))*K.m[8];
            if(obs->me().st==S_RECALL) value+=(c->recall_pre-obs->me().timer)*0.55*K.m[8];
            if(focus>=0 && people[focus].hand && nearest<6500 && !wall(here,prediction(focus,0).point(),now))
                value-=1.5;

        }
        array<Line,HORIZON> own{};
        {
            Dart d=obs->my_dart();
            int start=0;
            if(r.action==A_THROW || obs->me().st==S_THROW) {
                start=int(r.action==A_THROW?c->throw_pre:obs->me().timer);
                d.x=ir(path.p[start].x); d.y=ir(path.p[start].y);
                d.st=D_OUT; d.left=c->range; d.age=0;
                Vec aim=r.action==A_THROW?r.aim:vec(obs->me().ax,obs->me().ay)*0.001;
                d.vx=ir(aim.x*1000); d.vy=ir(aim.y*1000);
            } else if(r.action==A_RECALL) {
                start=int((obs->me().st==S_RECALL?obs->me().timer:c->recall_pre)-1);
                d.st=D_CALL; d.age=0;
            }
            array<double,MAXP> returnHit{};
            for(int j=start;j<HORIZON && dart_flying(d.st);++j) {
                bool back=d.st==D_BACK || d.st==D_CALL;
                own[j]=fly(d,path.p[j+1],path.p[j],now+j);
                if(back) {
                    for(int k=0;k<n;++k) if(people[k].active) {
                        double hitProb=0;
                        for(int m: {0,1,2,3,4}) {
                            const Model& model=people[k].model[m];
                            double d2=segmentSq(own[j].a-model.b[j].point(),own[j].b-model.b[j+1].point());
                            if(d2<(dartRadius+320)*(dartRadius+320))
                                hitProb+=model.w*sat((dartRadius+320-std::sqrt(d2))/460);
                        }
                        returnHit[k]=std::max(returnHit[k],hitProb/(1+0.04*j));
                    }
                    if(d.st==D_HAND) value+=1.4*(1-j/double(HORIZON));
                }
            }
            for(int k=0;k<n;++k) value+=returnHit[k]*(people[k].enemy?12.0:-24.0);
        }
        array<array<double,HORIZON+1>,MAXP> defeated{};
        array<double,MAXP> interrupted{};
        if(strike || dart_flying(obs->my_dart().st) || r.action==A_THROW || r.action==A_RECALL) {
            for(int k=0;k<n;++k) {
                const Person& e=people[k];
                if(!e.active || !e.enemy || e.dist>c->range+2100) continue;
                for(const Model& m:e.model) {
                    if (m.w < 0.012) continue;
                    double prev=0;
                    for(int j=0;j<HORIZON;++j) {
                        double chance=0;
                        if(own[j].on) {
                            double d2=segmentSq(own[j].a-m.b[j].point(),own[j].b-m.b[j+1].point());
                            if(d2<(dartRadius+110)*(dartRadius+110)) {
                                double react=(j<=c->delay || m.b[j].st==S_STUN)?0.92:0.55;
                                chance=react*sat((dartRadius+110-std::sqrt(d2))/270);
                            }
                        }
                        if(slash && j+1==hit) {
                            Vec d=m.b[hit].point()-path.p[hit];
                            double len=d.len();
                            if(len<c->slash_reach+170 && (len<c->body_r || d.dot(strikeAim)>=len*c->slash_cos/1000.) &&
                                !wall(path.p[hit],m.b[hit].point(),now+j))
                                chance=std::max(chance,0.98*sat((c->slash_reach+170-len)/320));
                        }
                        if(strike && !armed && j+1==hit && !kickProtected(m.b[j])) {
                            Vec d=m.b[hit].point()-path.p[hit];
                            double len=d.len();
                            if(len<c->kick_reach+170 && (len<c->body_r || d.dot(strikeAim)>=len*c->kick_cos/1000.) &&
                                !wall(path.p[hit],m.b[hit].point(),now+j))
                                interrupted[k]+=m.w*sat((c->kick_reach+170-len)/320);
                        }
                        prev=std::max(prev,chance);
                        defeated[k][j+1]+=m.w*prev;
                    }
                }
            }
        }
        double speculative=0;
        array<double,MAXP> maxKnown{},meanKnown{},blockReward{};
        for(const Threat& h:threats) {
            double worst=0;
            for(int j=0;j<HORIZON;++j) {
                const Line& line=h.s[j];
                if(!line.on) continue;
                if(slash && j+1==hit && c->block) {
                    Vec delta=line.a-path.p[j+1];
                    double d=delta.len();
                    if(d<=c->slash_reach && delta.dot(strikeAim)>=d*c->block_cos/1000. && !wall(line.a,path.p[j+1],now+j)) {
                        if(h.known) {
                            double retrieve=people[h.owner].active?(prediction(h.owner,j).point()-line.a).len():0.;
                            double reward=(9.5+8.9*sat((retrieve-900)/3500)+(n==2 && h.returning?3.5:0.0))*K.m[14]/(1+0.095*std::max(0,r.follow));
                            blockReward[h.owner]+=reward*h.weight;
                        }
                        break;
                    }
                }
                bool clash=c->clash && own[j].on && (own[j].a-line.a).sq()>4*c->dart_r*c->dart_r &&
                    segmentSq(own[j].a-line.a,own[j].b-line.b)<=4*c->dart_r*c->dart_r;
                double d2=segmentSq(line.a-path.p[j],line.b-path.p[j+1]);
                if(clash) {
                    if((line.a-path.p[j]).len()>dartRadius+c->dart_v*0.72) break;
                }
                double pad=h.known?(h.returning?620:300):430;
                if(d2<(dartRadius+pad)*(dartRadius+pad)) {
                    double d=std::sqrt(d2);
                    double risk;
                    double sbSafe = (n > 2 && enemies >= 2) ? (1.0 + 0.16 * K.ffaScoreboard * leadFactor) : 1.0;
                    if(h.known) {
                        risk=d<=dartRadius ? 1+0.30*sat((dartRadius-d)/350) : 0.65*sat((dartRadius+pad-d)/pad);
                        risk*=118.*K.m[15]*sbSafe/(1+0.15*j);
                    } else {
                        int freeTicks=0;
                        for(int u=std::max(0,h.signal);u<=j;++u)
                            if(path.st[u]==S_FREE || path.st[u]==S_RECALL) ++freeTicks;
                        double reaction=freeTicks<=1?1.:freeTicks==2?0.85:freeTicks==3?0.54:0.31;
                        risk=(enemies>1?48.:46.)*K.m[16]*sbSafe*reaction*sat((dartRadius+pad-d)/(pad+250))/(1+0.055*j);
                    }
                    if(enemies==1) risk*=1-0.92*defeated[h.owner][j];
                    else if(!h.known) risk*=1-0.8*defeated[h.owner][std::clamp(h.signal-int(c->delay)-1,0,HORIZON)];
                    if(!h.known && h.signal-c->delay-1>=hit) risk*=1-0.96*interrupted[h.owner];
                    worst=std::max(worst,risk);
                }
                if(clash) break;
            }
            if(h.known) { maxKnown[h.owner]=std::max(maxKnown[h.owner],worst); meanKnown[h.owner]+=h.weight*worst; }
            else speculative+=h.weight*worst;
        }
        for(int k=0;k<n;++k) value+=blockReward[k]-0.48*maxKnown[k]-0.52*meanKnown[k];
        value-=speculative;
        array<double,MAXP> rushRisk{};
        for(const Rush& x:rushes) {
            Vec d=path.p[x.time+1]-x.center;
            if(d.sq()>(c->slash_reach+450)*(c->slash_reach+450)) continue;
            double len=d.len();
            double cone=x.aim.dot(d)/std::max(1.,len);
            double aimFactor=0.35+0.65*sat((cone+0.15)/0.65);
            double risk=sat((c->slash_reach+420-len)/830)*aimFactor/(1+0.09*x.time);
            bool blade=people[x.owner].ready<=x.time;
            if(!blade) {
                bool lethal=pitBehind(path.p[x.time+1],d,now+x.time+1);
                risk*=lethal?1.65:people[x.owner].ready<x.time+c->kick_stun?1.05:0.55;
            }
            risk*=1-0.9*defeated[x.owner][x.time];
            if(x.time>=hit) risk*=1-0.94*interrupted[x.owner];
            if(!blade && (r.action==A_RECALL || path.st[x.time]==S_RECALL)) risk*=1.55;
            if(slash && hit<=x.time+1 && hit>=x.time-2) {
                int ahead=x.time+1-hit;
                double slide=ahead==0?0:ahead==1?c->dash_v-2*c->acc:ahead==2?2*c->dash_v-3*c->acc:3*c->dash_v-3*c->acc;
                Vec counter=x.center-x.heading*std::max(0.,slide)-path.p[hit];
                double l=counter.len();
                if(counter.dot(strikeAim)>=l*c->slash_cos/1000. && l<c->slash_reach) risk*=blade&&ahead==0?0.58:0.13;
            }
            rushRisk[x.owner]=std::max(rushRisk[x.owner],risk*x.weight);
        }
        { double sbS=(n>2&&enemies>=2)?(1.0+0.16*K.ffaScoreboard*leadFactor):1.0; for(int k=0;k<n;++k) value-=rushRisk[k]*25.*K.m[17]*sbS; }
        for(int k=0;k<n;++k) {
            const Person& e=people[k];
            if(!e.active || !e.enemy || e.dist>8000) continue;
            double risk=0;
            for(int m: {0,1,2}) {
                const Model& model=e.model[m];
                double worst=0;
                for(int j=1;j<=HORIZON;++j) {
                    const Body& opponent=model.b[j];
                    if(opponent.st==S_STUN || opponent.st==S_SLASHED || opponent.st==S_KICKED) continue;
                    bool blade=e.ready<=j-int(c->slash_pre);
                    Vec d=path.p[j]-opponent.point();
                    double d2=d.sq(); double reach=c->slash_reach;
                    if(d2>(reach+550)*(reach+550)) continue;
                    if(wall(path.p[j],opponent.point(),now+j-1)) continue;
                    double strength=blade?29.:10.;
                    if(!blade) {
                        if(pitBehind(path.p[j],d,now+j)) strength=31.*K.m[4];
                        else if(e.ready<j+c->kick_stun) strength=22.;
                    }
                    double danger=sat((reach+550-std::sqrt(d2))/720)*strength/(1+0.09*j);
                    if(strike && j>=hit) {
                        Vec target=model.b[hit].point()-path.p[hit];
                        double l=target.len();
                        if(l<reach+150 && strikeAim.dot(target)>=0.48*l) {
                            danger*=1-0.86*sat((reach+150-l)/340);
                        }
                    }
                    if(r.action==A_THROW && j>=c->throw_pre+1) {
                        bool connected=false;
                        for(int i=int(c->throw_pre);i<j;++i) if(own[i].on &&
                            segmentSq(own[i].a-model.b[i].point(),own[i].b-model.b[i+1].point())<dartRadius*dartRadius) { connected=true; break; }
                        if(connected) danger*=0.22;
                    }
                    danger*=1-0.90*defeated[k][j-1];
                    if(j>hit) danger*=1-0.95*interrupted[k];
                    worst=std::max(worst,danger);
                }
                risk+=(m==0?0.46:m==1?0.25:0.29)*worst;
            }
            value-=risk*e.confidence*K.m[17]*((n>2&&enemies>=2)?(1.0+0.16*K.ffaScoreboard*leadFactor):1.0);
        }
        if(focus>=0 && people[focus].ready<4 && nearest<7300 && !hiddenFrom(focus,now)) {
            Vec radial=(prediction(focus,0).point()-here).unit();
            value+=2.2*std::abs((path.p[4]-here).dot(radial.left()))/1000;
        }
        if(r.move.sq()>0) value+=0.08*r.move.dot(previousMove);
        if(r.turn>=0) value-=0.14;
        if (K.alphaVal > 1e-4 && brain.W) {
            bool armedEnd = (armed && r.action != A_THROW) || (path.pickup < HORIZON) || (r.action == A_RECALL);
            double dartDistEnd = 0.0;
            if (!armedEnd && (obs->my_dart().st == D_GROUND || obs->my_dart().st == D_RISE))
                dartDistEnd = (pos(obs->my_dart()) - path.p[HORIZON]).len();
            int cdEnd = std::max(0, (r.action == A_DASH ? int(c->dash_cd) : int(obs->me().cd)) - HORIZON);
            float pos_f[az_v7b::POS_DIM];
            extract_pos_phi(path.p[HORIZON], HORIZON, armedEnd, dartDistEnd, cdEnd, pos_f);
            value += K.alphaVal * double(brain.eval_leaf_fast(h1Ctx, pos_f, n > 2));
        }
        return value;
    }
    Action decide(const Obs& o) {
        wallSlides=0; obs=&o; now=int(o.t); lag=std::min(now,int(c->delay)); seat=o.seat;
        here=pos(o.me()); history[now%HIST].me=o.me(); history[now%HIST].dart=o.my_dart();
        Action result;
        if(!o.me().alive) return result;
        const auto started=std::chrono::steady_clock::now();
        const i64 cpuStart=thread_cpu_100ns();
        trackPeople();
        contactObservation();
        threats.clear(); rushes.clear();
        for(int k=0;k<n;++k) if(k!=seat) {
            bool multi=people[k].active && (obs->d[k].st==D_BACK || obs->d[k].st==D_CALL || obs->d[k].st==D_RISE
                || (obs->d[k].st==D_OUT && obs->d[k].left<4000));
            if(multi) {
                knownDart(k,0,0.37); knownDart(k,1,0.20); knownDart(k,2,0.16);
                knownDart(k,3,0.095); knownDart(k,4,0.095); knownDart(k,5,0.08);
            } else knownDart(k,0,1);
            if(people[k].active) { imagined(k); prepareRush(k); crossfire(k); }
        }
        recovery=1;
        if(o.my_dart().st==D_GROUND || o.my_dart().st==D_RISE) {
            Vec item=pos(o.my_dart()); double myDist=(item-here).len();
            recovery=1-0.64*sat((myDist-1900)/3200);
            for(int k=0;k<n;++k) if(people[k].active && people[k].enemy && people[k].ready<7) {
                double enDist=(item-prediction(k,1).point()).len();
                if(enDist<myDist+500 && enDist<3300) recovery*=0.45;
            }
            if(pit(item,now+3)) recovery*=0.62;
        }
        updateStrategy();
        pressure=0;
        if(focus>=0 && o.my_dart().st==D_HAND) {
            const Person& target=people[focus];
            pressure=sat((target.ready-3)/9.)*target.confidence;
            for(int k=0;k<n;++k) if(k!=focus && people[k].active && people[k].enemy && people[k].ready<7 &&
                people[k].dist<5900) pressure*=0.39;
        }
        bool armed=o.my_dart().st==D_HAND;
        build_tick_ctx_and_cache();
        bool free=o.me().st==S_FREE || o.me().st==S_RECALL;
        bool cancel=c->dash_slash && o.me().st==S_DASH && o.me().timer>c->dash_post && o.me().timer<=c->dash_t+c->dash_post;
        bool canMove=free || o.me().st==S_THROW || o.me().st==S_THROWN;
        if(!canMove && !cancel) { history[now%HIST].action=result; return result; }
        Route best;
        Shot shot;
        if(armed && free && focus>=0 && nearest<c->range+3500) {
            flight[0]=0;
            for(int j=0;j<FUTURE;++j) {
                i64 speed=j<c->throw_pre ? 0 : imax(c->dart_vmin,c->dart_v-(j-c->throw_pre)*c->dart_dec);
                flight[j+1]=std::min(double(c->range),flight[j]+speed);
            }
            for(int k=0;k<n;++k) if(people[k].active && people[k].dist<c->range+3500) prepareEvasion(k);
            shot=aimShot(here+vel(o.me())*(c->throw_move*0.01*c->throw_pre));
        }
        array<Route,5> beam{};
        int evaluated=0;
        bool budgetSpent=false;
        auto consider=[&](Vec move,int action=A_NONE,Vec aim=Vec{},int follow=-1,int parry=-1,int turn=-1,Vec after=Vec{}) {
            if(budgetSpent) return;
            if(!unlimitedBudget && ++evaluated >= 12 && evaluated%6==0) {
                auto elapsedUs = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - started).count();
                i64 used = (cpuStart >= 0) ? (thread_cpu_100ns() - cpuStart) : 0;
                if((cpuStart >= 0 && used >= 38000 && elapsedUs >= 3600) || elapsedUs >= 5600) {
                    budgetSpent=true; return;
                }
            }
            Route r{move,aim,action};
            r.follow=follow; r.parry=parry; r.turn=turn; r.after=after;
            r.value=evaluate(r,shot);
            if(r.value>best.value) best=r;
            if(turn<0 && follow<0 && (action==A_NONE || action==A_THROW)) {
                for(int j=0;j<(int)beam.size();++j) {
                    if(beam[j].value>=r.value) continue;
                    for(int u=int(beam.size())-1;u>j;--u) beam[u]=beam[u-1];
                    beam[j]=r; break;
                }
            }
        };
        vector<Vec> dirs;
        dirs.reserve(40); dirs.push_back({});
        int stride=n>4?4:2;
        for(int i=0;i<32;i+=stride) dirs.push_back(compass[i]);
        if(focus>=0) {
            Vec toward=(prediction(focus,2).point()-here).unit();
            dirs.push_back(toward); dirs.push_back(toward.left()); dirs.push_back(toward.left()*(-1));
            if(pressure>0.2) {
                dirs.push_back((prediction(focus,6,8).point()-here).unit());
                dirs.push_back((prediction(focus,7,2).point()-here).unit());
            }
        }
        dirs.push_back((home-here).unit());
        if(o.my_dart().st==D_GROUND) dirs.push_back((pos(o.my_dart())-here).unit());
        if(canMove && n<=4 && (flank>0.18 || (now>=c->col_start && land(now).wallNear[land(now).index(here)] &&
            land(now).room[land(now).index(here)]<600))) {
            for(int j=0;j<32;j+=4) {
                Vec d=compass[j]*0.52;
                consider(d);
                if(shot.target>=0) consider(d,A_THROW,shot.dir);
            }
        }
        for(size_t i=0;i<dirs.size();++i) {
            Vec d=dirs[i];
            if(canMove || !i || (cancel && i%2==0)) consider(d);
            if(free && focus>=0 && nearest<(armed?4700:3200) && n<=4 && i) {
                for(int delay: {2,4,6}) {
                    Vec at=here+d*(c->run_v*delay);
                    int impact=delay+int(armed?c->slash_pre:c->kick_pre);
                    if((at-prediction(focus,impact).point()).sq()<2200*2200) consider(d,A_NONE,{},delay);
                }
            }
            if(armed && free && c->block) {
                int slot=-1,frame=-1; double priority=-1;
                for(int u=0;u<(int)threats.size();++u) {
                    const Threat& h=threats[u];
                    if(!h.known || h.weight<0.30) continue;
                    for(int wait=1;wait<=6;++wait) {
                        int j=wait+int(c->slash_pre)-1;
                        if(j>=HORIZON || !h.s[j].on) continue;
                        Vec intercept=here+d*(wait*c->run_v);
                        double dist=(h.s[j].a-intercept).len();
                        if(dist>c->slash_reach+120 || dist<dartRadius-260) continue;
                        double score=1.0-std::abs(dist-0.78*c->slash_reach)/c->slash_reach-0.06*wait;
                        if(score>priority) { priority=score; slot=u; frame=wait; }
                    }
                }
                if(slot>=0) consider(d,A_NONE,{},frame,slot);
            }
            if(shot.target>=0 && (i<=1 || n<=4 || i%2==0)) consider(d,A_THROW,shot.dir);
            if(free && !o.me().cd && i) {
                consider(d,A_DASH,d);
                if(c->dash_slash && focus>=0 && nearest<6600 && (armed || people[focus].ready>2 || now>=c->col_start)) {
                    for(int moved=1;moved<c->dash_t;++moved) {
                        int follow=int(c->dash_pre)+moved;
                        Vec expected=here+d*((moved+1)*c->dash_v);
                        if((prediction(focus,follow).point()-expected).sq()<2700*2700)
                            consider(d,A_DASH,d,follow);
                    }
                }
            }
        }
        if((free||cancel) && (nearest<5000 || !threats.empty())) {
            Route r{{},{1,0},A_MELEE};
            Path p=routePath(r);
            int hit=int(armed?c->slash_pre:c->kick_pre);
            if(focus>=0) consider({},A_MELEE,meleeAim(p,hit));
            if(armed && c->block && hit>=1 && hit<=HORIZON) for(const Threat& h:threats)
                if(h.known && h.s[hit-1].on) consider({},A_MELEE,(h.s[hit-1].a-p.p[hit]).unit());
        }
        if(cancel && focus>=0 && nearest<6600) {
            int remaining=int(o.me().timer-c->dash_post);
            for(int delay=1;delay<remaining;++delay) consider({},A_NONE,{},delay);
        }
        if(!budgetSpent && canMove && n<=4 && nearest<9400 &&
           (unlimitedBudget || std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - started).count() < 4400)) {
            auto shortlist=beam;
            for(const Route& r:shortlist) if(r.value>-1e15 && r.value>best.value-18) {
                for(int u=0;u<32;u+=4) consider(r.move,r.action,r.aim,-1,-1,4,compass[u]);
            }
        }
        if(free && c->recall && (o.my_dart().st==D_GROUND || o.my_dart().st==D_RISE)) {
            consider({},A_RECALL);
            if(o.me().st==S_RECALL && o.me().timer<HORIZON-2)
                for(int i=0;i<32;i+=4) consider(compass[i],A_RECALL);
        }
        if(best.action==A_THROW && !budgetSpent) {
            Vec release=routePath(best).p[c->throw_pre];
            Shot corrected=aimShot(release);
            if(corrected.target>=0) best.aim=corrected.dir;
        }
        if(best.action!=A_RECALL) { result.mx=ir(best.move.x*1000); result.my=ir(best.move.y*1000); }
        result.ax=ir(best.aim.x*1000); result.ay=ir(best.aim.y*1000); result.act=best.action;
        previousMove=best.move;
        history[now%HIST].action=result;
        return result;
    }
};
}

namespace {

static const char AZ_WEIGHTS_B91[] =
"AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA0k6EjnAAAAAAAAY4mJAABbDAAAAAAAAAAAAAAAAA(,3AAAAAAAAAAA=p]BAAAAAAv(DA1]0@DG'|AAAA"
"T}J{M05+n=AP+c{E3mVTv`XTU*+Kx6pgtA1m!_Ak`Q=&nvhYWLClz'&MK9=QFou@~>=rY6)#tvqVNgj:I<^>xJK]AliwLdu~nkd[D$[(f9kXgduGPfl&MAWv"
"ij9Be7&sVc}@vJQ<Q4WW)+Yi/l-i<cLYfh[*<!4izikLgJLdP=O&Cs.[$.am5h$OMw,N48Y_1hD~B,J1g9<4Lh+xEb.f0t|MU_LC484tPWvtOu5Kw7zFyc'`"
"E.}nr{F,.W:pgUmU$j0.<@DJk#x(^51&A.dg.C6QGPd;6Ndvhww03tBJt)F5VjM%Mmug'^9HTyqCwV.8)b#dKxGKr]Weo,^+8P^k/=+Uz-rpOT|#^R6/52A<"
"=*j=u{eD0Q`oCZ2X=h-Y57o5eJG++Uxgh$:Y*tniv.{q2dgh[5/o(72mv:HsZMU;+.nH2gnR6aqi,yNcCIFv$6.zRcD!0l420(&Q*j#/LxFcqvM&f,y6K&$2"
"c,}v*U];V):$ZH[Z78JnC2YZX_LNQ6E]f@OneP&Is@'6`_nplQgjQmb.IW9*2TD<-Y{bv{,g3[g2Gk;qk_:aLeo5zsqp)%0=x)CxlM1G<0M:]#%c~P_eN&!)"
"jJVv+OLp=$`c8{<0L<zx^f;quxQoy$[J>!pCX9}qG*lag~.fC]3Vz5&SX88oZbbQ,1C|UU(qY72PkM2Jb0i[pUt*~aNjhlXM2en;H7_x'1*#q2OH1#}R9~QG"
"N^FiBGajDix#bR#v$7*Y0)gHJxQKnKgN,.'h+tukv;26>Ti&%4Yp(%7f);u|&GDJ+^&eN'{cn<=Dhg![fJ>.K6'DRj/%>vu4iHZ99WJ[!d$zuJD:xdFj[+G_"
"0iWt$5|y1Y$%G9+B/<;2#J3@RT6>g|{6.ijYdHy+0CPLV%SZ,~QBZ2Z&J-VQJXaEsdRhE=Z_;*/Rr}UP9KLB!2K7II>Y1Vq,+hl(~>r}$|/90mqZlY'fkH4/"
"8!nKkbu,Ko6<ECtEy6)${OPG5(e5eKS@=L3tY6Z.Efo_`&EdBH6PH$czy0n~l<>&~Y6)q!p_LdgKl6G|f6d#`b>Z|&)ziJn|cY1[C67m8lAniz8=AZrPA8+J"
"e}s{d1[#O>0|$OfPWaPX2Xz;XNF%-15EHf6)/<=@nztLwH<,$l<.*3i7bZ8!<vGldQJ=r1R#JHkz9[2x5j}]|UTm/|sO8qU7PUTPdff@<0t71<%,DnSirYI|"
"z6o9|e>BaQSP`Kt|dHMB}#m,#izW$b@*8H5IWgYn!KQ:4Ii&`Qd4e349(i9LhG4+*NW$jwlw<gs,K3$=X5giu*Faeo3|]r*8W|`9zn5oFfZ~5HH;.[f1JlxP"
"yn+xCNZtFqZ#:b&=0IY~{Ij9<oQyrRC9gnr5WfsjG+AT.9[zwNW5TJ45xx.'L]fe[M{.NE99g,t;1uBBJ0/[G9Fnx%H%JKQ|fQ5svC!Xj:H<,=a.<h2Ae1s!"
"xp{IRhL~90s!lJ2$z0sP:e0@^t%81*^N9kIjm*c:BKq5:iIqFQ)+pjd}(1VfuYs#;7bON_}wO;4<#z@V:ucDTe}P7Y'$dCc#Qw]Y+sa~Wg/#3_'E<El_ocLu"
"(l$.eYy#da$H:fBd#<R^7Nbk=#Ia^m!'yNV{i5S2;%bd`T&4jb`f3Tt@:kX$JSy,tAj5107xbmnqR>RF3;.#~>n!rm=%5K/+Zf(8PsgxPch^0iC@iYi!jM4}"
"M$-DQI{*H1aEmY`,EqkLq(c>=0c#-+s@fqOS9fh:`O^f|S/bYq+fyrz-[|KN64uViLXa`Iu!&wfie|@^CmcC&7m[9p_#9m;SZcp,;2B9*v(/Zp0wsqCED$m&"
"LkB%hdN).<zok<Z&OauW,n*67UVB+#G@#6_6L9V)m#W)vet%C0A1kKc^-iM7GEjjJ;R$=mV~$48o,JO{#/%@!xGb_c}ucSA@tp#SQhnyjr*^-F0v3Px@~km,"
"&ZB7ZrU<b;dR~sX^`VZ~c=R7:u8xc.u.,fTVt&#P$|k7Qb6F);(zXfk.$AAp:(pH+#[DQqajaPv:X*_{b!k|[x[i;XPM_yk]08')I(HlHj6ggz9,@SkwsaAj"
"}G'zDpmvq$I7z|I#*/Tfs<s0!.v/DF}fTdabM~FvtS{'j{P@c658Qo>,`9fa-deRJ%}&N,.woz&v3DCp@=om/kl2:F2+^[*LNb*IzoCMwI{<5-MeVpex(jZ4"
"]TH.cB-!LBJf@,p{;27@6[/EFb`wBg<^*3_,*[RSefjepT4^H1!0GoU2D@.NRh2Tybu}(*$SvwVE8v7^X<O}tZwF30^wif5>H%lCzX&4nnat+<xJHhq+NvGt"
"Wbv8mbbC[5sx7*G!7pRcHl#l>Jn(r;RMs3dywcGoNi`]#ej#zjbq&~Q=#<S;LfeVG^}aym#rv/I3|*,PS[,&*S>!;IH/y04qN^**FroT=S{f2ek$CdnO)rYg"
"yZd7mEz/t7'O+gBdib9gL+8Thq<n1{gry:;*4.jJB-D_<bl;2ME8@B}N>,j+Blw%*>F|t38b^n@,<ZOH]_Z50*^#-p,K+f3Xp;|&Uc=YG9yP|rlv7oP!ZSdT"
"m!=MTO2wZc^~2y~k4Hsm^o:!`FjJ(|DPxmuN:6z7'df+r=R#O6t8$fKU1K^y&0'7UtRg4v&DtfG@|!!FSUNxGr&~iY&1iNf$q/d4bK:inzR*xZfCU.Da'fVi"
":z[]jpZS4+X^gx1^#1n;$m6UAX8Pjl4QQ/H3:u8S=nt$IyG=}257G^-Eb%+OdlvN,MTFB]2#3uu=3ibr@2&)`E+6v_~x@nDp'r=]!CER2t}eSCf~s>;^eAfE"
"PDL+w(s16%<UK:z;C8EESp;guPQgS,z=ij#d`Qz14v%!rr-eI2=}s7h%E`6ncu~B6gs1MS_wWlh)H&#hR*=loq=L&mwZgY>n]T/er&d^W1<-|Gph7/m)s!Xz"
"_DBjaMFK1^wv6QMVXmTBzMe24&DNZaP_zE,mvJJZ,3a]`5Im)#'Ec551D['6^sElUPAb627{g>_HrPB6w()rL,k1=(Uk!4OzxD*mia{q^~%YhRX#-[z7m{Jz"
"./[2=bQ!VPAmWXL4setN;RWZxcT70Unf6;YO_Zs*2PUk,ZI5pJtvU6xxWFZJ2%w1)!73!4T^h.9Z,Z(FO~>SFR-53mO=AENI^/^qysYUiEUktyYG<~d;dO*9"
"'NDRT{e3B(@/r]*#8PSfhS[-mJ/0`#=wWBz.KBk;>9yw|$C9PD.Wm3}5zst*[9,Qwnx%T2i2;:55&-&EwPmbMlGnT*zY[SzrBcs=qaCfp>;30|20eEKqvbO@"
";:L$k2*tRMTudr&HW0ye$#w0l,VfE;@GpqBNy#mk_>.6,zf;`(-*gP^BG_Ci9gesZ$<j.7|*WdWC'A!f^89b.n>8Ex8koI:T-TVN(#y(hUHAb|ub^Y1E]O/w"
"UTI7d.z6@Us^3JL%*f}'/raH-SU1ATCkXoJ3:*q03}sAF]USqt(GCrka-1u)qIOb)}P8GirTrYx;GC&$Aww(-|[f#f<(Q$W9]`9^Qkl964~oF05Pi!jmcK/<"
";10v(vO*lYV8Pl4zPpc,Dv98+lG5e:2zuIW)^G0mufVmyfeM$%m[.YS!>XE3KzJdt2T;5fkznf*E8i&G0d(IPC*9w8!J!j_RMeG.8~r%ytS9UlhFjQB1M1]$"
"i7_6fqZo+2,/`cn[DvEnAo+nz{vl&p!![9cf,<_D%<_/t5Hd(Ey8Uk0#B(kv@BqQxi#|FyoM6H+/#{elxt8x#gq@iofOspk9c#<na2Ud9=L:<Kb]u_,atmls"
"74Ry~[^5e&,mly|%^f3C`U$lJ-~w7iYUIh_y7*%SA66t'JHx3KN2zJiM>IPQ4j[Xv8_<.N%8`7;S/5T8Xff%6EWT8q*l!lS.~]am+6OQ1*),sgN:Y<Z2@va)"
"gD`wGh~aun^y]|z!;9#KjYwac2Q;Yu@{[SZPOj6)<Fl9<:VQI7;u5/7{F3f5T/^/1tS,RiYYgB-a@dD$0(-~omkoDHR>5PE+lK4+@l=*rlQ!5NLRQM03Vi7X"
"aI8,D/SMR'<0mSh(f'B@|BOPHiZ!r{AbGI|#jsPi(LPuJHT;+WMrXz88]ivnx>{$sS)RNw>1AXgooJ.)9/`Q:=Z_Mk*/JDwlH$q!#7nuo#<G]Jm.}V#4.n{P"
"ejBSx|}_u0:P/,o(~vl,z=R[28X6~8[P}nC+7tpj!|Q9R38_`.QMy2U+!OMO`=D_~lhb)tf72vB9_8n'Nr875wTo_b$xfhyTR$T5LmQBf5%gd,yw]P}g@7!l"
"ZU@00#'j;#Lis@C]}D2I+:bdb%>LnEMlwo=&2s:YER-T_C4PhX]e_+-J>i~1AQ|iZb8=d7zNU74#zGH*/G&f+:=%eY)/!wDkIOO#Ryee.#WuxkcDU~8e><,x"
"P{{`$8Hl`ighVfuk:Q*))T%!`'L_Rn,>&w^!dCq#WY}S*LirT3+>>^Rfo!LmKiUlVCI3[*'5J,oTRh:ls3(`_p@FfHqmri$.l^pZ=S38}wB0jl3%<eH;_j$S"
"O^CwYfdYf).dSCB59ad[w%jGn2v($ax-'WDw$nUXdS*p[oYQ:0V`v>m2[d`>G0+96&TmlfI0Ll3Z2*@R[2lYrN7U72E<Z1J`k_&EjkT%+kc'j:t1A._Zysrf"
"7lXl>cxe_*)0=Sc5_G~&lGvIZ:eU#Vq*;aMiF^u<~A*)!<Y/w!E|CN(^5i5N:LaAu,ff2>tTisAQaxXi-H=S8N%6R9*(mZmy]@*f4(*Bvo`Pgmpl:y$50gwN"
"NRXiRAKHG)Wx*apl)9b$pT=#G.K{0Vd)g1J8K',<q9cTRSk96-+^Og#fz:^wa)!S_,{k,e$JlJ;#|!=G36:TiMU=|i^!:U&j'ahnCQ#MEi7*$P!5X+{VW,Td"
"3!vb2wi@kmolua^4s[gv-9/8UTK5hr-2p:44uVQGMw{V2Ku}6=W$*!+#nCrHB=g2>/kO1G1Y&D%m@_BQ*PeN)#v4aN=TN=33>@VB,tS-TQ6l[<BD^$,|h#>%"
"TK~v>wy;d6[)R#m0rm}k#ZSIJKI]k!X7A,Xilo4J#*AE(MN%ZFKRZqf`4+966S4zud+M>UrgA+Cc9eyO)8cl-5xG$IQey%DdP6D;ka51a+@xjm5/lxAl~>]j"
"hV~jLO6*h`!!Gu81/+CQY3=dO+~k/;(N%IJIY6w3e%bDk5]J!*btAy6O1msf^k1yZmI0[Q[1E,,MP:JeT<MMiZ`1aPkj&XDw]r8*'5zWdQKmj2}0@+Tzz5{n"
"[ubj+tdq}_DkVTyUa/ajbB3;((44s!uft.AZ3Wj[3=qC>SdiAf9QN#L:b*B93dSU:xJneo/etE%NjT%CATP0<^J1(tA0;OrYlmUoxCGX)@fC}Qs5y]b(lo2:"
"b%-F)GUz2PXl/je}kCkT:OL|m6O'[r`jmlk%/G.3kHnM]3hUd[pXdK~!79Gti@8a`YX(k'|@Tuq<$%sGCZ$jD_+nTku0+|;:#S}lV)V.9zYdw[CM8uutME{f"
"gM[pYmDZ@9I3/4**!zxGQ,;]H`V%_8vdeT-OPR~B8#uEQ_%xE#8d:3]l3=|n,^~j|~98RYu*'506!J(~W8uI^nw>elrm8ELa=>pjVf@S4#36L6rN.%Y<u#}/"
"/n.#8)$XkPz$o[aCU7N$aF}@^/ggD(rDh8<S)]'Z!ac9&IEv)P9piFVb8wA1{:yOg{oY)lwR.PO#$1OTy9bDor%!]<T2Np0&cbY%L]OkoX*ae[1|U!ojdYLm"
"1%6c14bZ7x#ctxsj$d/!z-K6H$Xk:FVP.wSdP#/Z@l:Lz,Mg*.Rj8NA|fO#zn!rmCgjep;XBP~O-}xodJ+#hi>N}sT-x{g+Yhde=l^&>TZ<EI`<j1(di.WJ6"
"gR&0Pye[raC<K;vB$cSs{_'n:+NCk{.0HU/0,u!9A8H<~<+wf{of)l6Zx3/m|tC1<Pf*$X/<w,tI;<CEsBM6n9FqSypm6+9;HUL+K/w0jrw2u=NN`Z2<3_Zr"
"^bw%P3*H6B_k(u=BptgHJ,q[@~2c0^le0LdCs}JCkSw:Pe%xRgk0r^#p}K*VFbol'A($L3SC&RWuJUV1bMJfU*HH}QxV*aXg7ol#nqE|N!grZ.KmeM=HS/8M"
"9>n!`lTj<NN&IP]HLStuE_wUDdO2#*+$Ol*}Vx>i>.P-iJouPN[w&1v,[tOfY>vLrUnR$PqfN20Kxl`6$U1!x82@6)[Jm(hr|wo*Dy.h@,K~U<~[-!(a6{If"
"-Dh2:9IcUG./wxLj>EMF8u'jiRssO-B<Yr$Gw:[>Fz9}B7pk7gM94nF]E8p5DS&fc~9eC#q0iZ+4W9yqH<g!St=jS%yt=Y%E7)6eW;vr5U6c:PdhYB09F|4N"
"5R}$FkSuu{w1v)RLRvIX1Eqhr-2cw;q0MM($!{nT-RdHG%bzGz*ER9|ckO23QR3Yx9[NQDx%+%=J'/<O0zgwj,pn&O`9fenN~O1fhUWCXrw0/+-@`_[#Pxxi"
"dh)FzS6HUSvmq{x7X51Jb+s.~X307wCk'haT7G=[iT#dbqT>;iH<I*Ia;UsYf_]j[OBO2Bse7Sx+u:sgOS.H250Qhf[EZxXm7j>}^5|ME8{OiVhk_fA0l8w4"
"8B67XE=fhSsd^<iNh9*v'N3vpl*1|8j/+N{PUb#ni=NH~Mw6ESWZk3yU6G2;G*W)A@lR9Pbj<sT4*W-0AS^1nG<$bdX1R]d71$ciyZ4i$s!Etx;*LP~oC5Is"
"*z2g>)GmcYs*%x;ZW;7tojm;KRu4IjY@K=J=%=Xn#l[L.^wlW,0aWye;VR@seN)~$wZIE*=X&s'IL9ek{3yrqXJ*{Rl;Oth~H~LJQ#uQ=7pR%j:lgG<d(1wp"
"V%U0]`&eU5:Je+=V/Xx&fEUj-GXcJDmdMTw3^=/-x{y;_:pN5n!H;8dhX!v]*8|[_P~7JQo%-Wwe%,m!~=RGnE)i4dBeD@K*:PMwd8WCPdPIV..[9.EQFxgm"
"yDU{Gk9059Jx7y_VN:a1R$^uAyFlM.TXWZ)F%1xp.Prc.LSOkM;<G.1=[PNs{DUhqZ7[4ZPC2#ty].q=}!+J{.GE7u/8v,oig/Q2tL,XW&T.=gl^_ij1&y$."
"Tmd.&P9dWHD$S*}j^P~09EBr0U'1J#]R'}kKhPSeUXB!E8IkZT6xcz5pB#d<03^Wjpd6d6Qf`'E(L$s{7f_.-HnQr<hxRV[H(48iG6!R~ZUr[OjMyf4[BnlQ"
")j;8^ko%~>qez|bP^l_'>.d@uEzl1m='1VsM;;(+/l7%$[`,MjU^|<*|<0tRM+BsxHdo%J}z)kE+2&~anjBr1CPD(|%#5uZcu=j:6=!/*Long|M8)i=[;=+("
"WC]Ss6HCUB(JaJ!-a';tp96e)984^xdd=!s;E+dxzpB9$EOnHvabo/1ey#m!3>P6n^]I3;[gP{Hlr_jk|NjgXma]zQ<he%,f4oR<A1^KWA3z^[&9460ng;9%"
",1e>#n!4<4j^afCI>@rSOkhQ,ShMkMSdZcW&R%Ai_ZMQOnl<'~]'QuFf$#9#zJ'1QD6i,GNa3nZ*m!YV:FgKO5=HK,(9/H]8,xdiIYdSc0iYESvwVw*#x5OJ"
"^(cw|_S%B.Zl[iUl>~809!%tDG}v}wof5<r5_+|n-_&n;X)tws(*=!.99MJ<<i,;v*I<wv#Sz_ajoWN:uq.p[$~widUI~%fG/[Iifiz0`lIi(LlqB%Z*7R.N"
"6%iLIBu2W!@/I6I-mmqg0MJWfo&Yo!}6~Ds+VP_FA)o8C<lD|Oli1/IGE88H3S&x.bFlPuT<O)cyv*nRP.Dlpqh>KKF]b!,v7+|W(DU0T8/3~:>=qE%b!`1'"
"Ks_D_eA<0SsO_S<Z~X8$}BRyL;^O%)'9N+$%j=~<g>{jj!qnhdoe]eaa%p18|q]<a2krPgc[Eq1_D)q7Ji=DqD3^lN98uvudqzx{@dQ$y2bYq!P_LlD:NKTF"
"~HdMA%:JMm9)cGc.gyi-RzZx,dm%u8An-dA8YqOpDr0)D1B$>y[itmfxUh>BAJ*p-j4O2w;uU7USmhB[9_XkSbYm:q`fl}g4g*s!cynG72md&1=)$O)21<}a"
";k-V5W)@XC6#t6fe{Vy{jfG;U)4a9&`6`i+0A5m2iCDR{*[rCRV2C2Z;Wy!~m_Bxri_LktP]dkR$ufX^cDbd80q::I4K/x2a{e_Gx!I|o6T!-iR)XcbdO3@."
"L]7xUz0EshtkX-e/}uYRzk,i{puMF1S/sK!YYDxDPc#ZfZNF>:mS:M;C4@^R$I-0<+_WMz*_{gMg)K:*NC!RP!aVVC;@x;p:{FP*:WvmAn]NS7E@{*c!z2Yz"
"%*32ze{+i2iJhR4w+h:b)t3+D$K$=y/s@6@D%Iz(&iisc.kmqg1T9:P~@u~R*v2J8WlMj<cKL3+A^YXe0#Jo)H/+@R41W*:[o)/B4EFja]CYvxL]E6mv@GXp"
"g:ie7q=LCcOU<+#iv$3Bp}]YP9L4<bZcsaRJq=#R{28/#xNh,,0'NtvJhepy3f$Vcbo9jfTma_!u<*p!A7_^R>ga+1w6MMXk+ET^*o#H|fCb7NN%D1NYsN9X"
"g1#7pFY,b|}kdf~k1nRygp-OS1|h.gTJLdN4T3>I|1!7BYZ<^Y@~I;p#|q>d>nCgd2t&f9Jk67Kxnc=|C1Ew.jh!bX#&&lIr.1U$dh[*q7dbYiGLl&$i@SVS"
"=o:hyOS:8162'aanr3J.(l;62k&bY*n6<5o}RUJPy;}4Yuw&X!Kxri$WqD{T2eT8F(=EOta:-<!%*j0/pK'_Vm%G[J'$9eN&/jRszhV:=g#/~Q-E[I!PUKBM"
"~-]rfv>$dg[T}P/%!2;<h%KkiD,a'jiH&7>]KeqSZz<TCe!G{d))WC~dz0/x+e7J_A1I=}1fO<pl;h^njayl~v13QrqHaR%4W1U7V8r1E0BNdI]`ux!kyJm}"
",(c$7P(43:*FXuSFh$cWiM}`}a<k;T<tsxV*vRit*I>=zX}<p:Oy02@g&x#naB=ST__|29/O{M{vAB91:*H]_Wi|Ay'nvFd#Vt<*vSa6`3{{lr-1Y&2q~:Wb"
"D_FUd<6.ORQCL!Kr8}BeM5f<v56WIq:4y8Tm*ZWv66Jvd#zX[X9Dh~*fY8w8n=eDP.DmN!I!>]}Bb9a6[vfk@%31r=]=UQ_SzP)kJTh+UH,Hb5*zkH$xg~eJ"
"P(k0P{IQf9bY8tP)/r)|BR(xMX=t.^]/0!Uyx@PGyP)mw)pj-m{jnS]./0g)6lCgr(k!uF}PhaNll.WsxSveQRG<pgX@`cR2l@0MIauf0mGkpJgZ}5HT,#ta"
"!1Qo*zm2g:~KfIG.Bb]hXp!Ux#JTJS{uSxyOad'IY(]LG($V`Dtk,25LJW;5L7R5cT)Lf)qGTzc$*A~0nBv7lx<LM$W:}<b*=-yZn3qO9fi,[|@~r63#clx<"
"KG5XT2G)0+#&~IE.#j,Bn`KdXH|Qud%41P+7&I)%KkZ)%/-lGpiV:(9n@jS9kt#ax>>zu;J;}*(ZJs2Emp(82P{MF1^N[)=YlMB#9;R;R7w#q<DE(knbOM(I"
"#)T#|7ZQ58GaGF@lbJrRnf5xIey,+kAPqeL9=v.vKTc:Uf4sa46>2O_a]kwC){qEf06S5tNwNg1),f{1Wwf*B9BQRY|V[5EP+0fO)t1oPa$/h<s%dL|Ns*:_"
"Cm[Jg/h{vH)$sp<v%e82N:z7HDtbS.2Dvi$RjI)(2|JN'>/U7jbdBI-+bLv1fpkEnj<;AOGi>u8Ra*]U:sb2!<]o1DQ*m!+O/f<R5m^M@B^Q[wydBe6XF1^3"
"Rr>.Xz._Kk#BcVs9Y;8R6d)bShqJq<o*<$=IX%#E;en.7I-OHCiSz^gQf:Yd9;|,n7Uw:S68VV0=2)n/zjg%PkHWfX]LP<n6H9DT5/<8CitC*yv4.Hb%K+xM"
"/<4JT:m;Br9rj*#_@j'=EqRMTC6R&w)L1C[D#f054wVABP}BzRC0kPJzco)0<&MMHNNN>a7i8,UySMDC4$!%>9=Ay<abEnRp%O5ZST*Sn62N'/*^,<'<x*[^"
"Xi>9{VVX%G]!d;$Qux-g$E~w}e*,KUN4t*0,aikO0d(IpY:Rsr`D=a_U&;#+1BpH;LBE(gk8x(FD&[<7mJdc7(tJ{2{*mC=uK^<^Bj%%`ShVrv]%<#iZs_dr"
"/034rt5Xh|*Ppm0IkN9nOInOhusHD^yXi=4<YKD/B{km:njp7l^Fg$xR46<@'/rJe<d[zT>F%}3xGgc[nRLdGNxR>w$Lh]5i9I<.i+ZEd..^'efDbIKKiNQS"
"uyq*!LddF0S*eu&($LmE.hHLJ|6N%|PPVg7&nM(X725(;n{zO-R8RjZ/rVQYdC&S+q,&vn|!iJ]*hFfV|PJQQmVfir`yNv}S|(AfWvm5<fF;LzY:gbJ_@l*]"
"+cwxKTk$KOonGMgog2z!7JkW,S/lLf[iXk@~3YfShuMTwHFBpgK:U&fCgbdmNkDF.5)i&6uP+!$j;$SM}zh!ko}XcwImSi3UYRGpm#aSI8PuyufrKeC,H,na"
"qR08mptUwp,DB1qT-5Da(LWaF2&!19)|XbGEAirKHsn}]0^#;43iXP2U+<=%EAly0s^BD$$#S*EYPPh39;YY+jF{RaDjhpd6lQXC(9q81Qews53<=#pN!.(4"
"qDHe!c74{_DkTOb4e-a(vJOJ5:XvOiNU{xhpxQKb,Dbvt#PaAr!:8)d;<#Vv7e|5H,=c7d)anJOH5Qk3K9,fMBGI[)S>tVxH=,;mpL9q]F+[`!HuTGrz~/Rf"
"5=s2$&zOPyPqh[3het)0W#x9tI+Z32Xf`(L*y|$qgE9kX%ztY$CkAS>i%su=`f[;*!&u_pZN6_ynZsPcDW{YzR/jM3)r2JbJk9~:/:40V9Jm#u{6_yZC8!8B"
"5wap2%N2E7JXO.P^#P!gtXk=_ys;K&5),:0oMS:2C^M$jzTUb_FaS.K4h7[N{O3)lwsns%$In(:4@15OlbRhME=C;:8#Y!>7SdzOv2v;~*{b;%rf~lCm]L[Z"
"(IVC<P![7,Fs2Rl2)*fLw&xVzaJkHL}U2ZL]m!T9~;Hs'w];,,M0oqD2bb@gR,AWiC+N0$Wwl)lFKucfX!3H=eYs!Oxo;Wp2k{HIWQt75Mm<Trj0P@[cMudU"
"Y]LVD*GB(D-*d$A;b6#q,^s1P0Qk$l]gbaii>Owx3z-S<T=C&h72P8S2x=Tf|_Geim2jRgZbF@8pWT/1RQG^^!q<n!((u4jpxP4n#kp2e06:^$(y32,M=zZ2"
":#`Ya}D;$CWnL1/GJW102!C6.jNtZ::eq&&sY6+}5l5k^|=P<K'uQKpu-Mf}]@s16@maVm(E^aVhaB#)WHWY=#v2iRHSEoH2L!*%}=Oi`^Wp~{4G76y6*Pb2"
"-sgRia@e_/{b)Tj|sm2j$0IrAPRC^RET+pQBPorJB)(t7b<82E_kNp:w.:5YkRudtAT8+}LEhhMC0tr)&[e!`u!9t6[U.1@#{dXN^`,PGnDb/2ys@Hc$+x@O"
"+y5zpfK*X;D+%[D9rp:DL46N~0p3p5St11to%;c)B]Dme3R_xjj&GECPtenQxlSJ#3w)g<}3k0P^|nBbTl:C(g_T%*t!DqvmQHu{vJ0:(@9L9uObUfw0>]aH"
"HpBR86!R>NtlE<:/mqy8)E>avZiCdC#BT$'S(%N07W^AR,yolF^7D16N;!fypQ48m,RI,#]t,=k<!D/j.uL9IKoC#SDx!pDr/U6ID{S:0DL^iPmX^W~J-AEk"
"#8yt#K=_12b2=>1pZHap/8%dIW*6@r6dO5Yr_u#)worIi+ESq0iK,^|kq]B$#b_*G!+6j6}cGgG<u3]R!o(#]^zjCC;[F@vedRA-gzErHJm=G:B3oK`P}wdc"
"I!t,X$D|oPA[d{yIad=JL@Iya%1H),MgSN!c;:W*rT<9u-Aem{q;7)&<.}1&EEZj[XPER*LYI8ot!Z~vVaY;&4hnnNQsE9&pN4IpRRF6p9^p6RA3@ix=+)v3"
"u.O^x_WlP2R>.:f6R9Go3Wh]Yd5I#+TTj|&q98th%fM=<kdvq7*5!{rT0{uIW/71[fai-PTj6Z^I5=%|D8U6]8pZXufzc0CG`Q~F2v8gaD;g%8vpsS)q)},f"
"i~'1{2Ce-X;Z_].kx'rm5pBP;27>(7,:kDObci%;3]}tB;8#tiBo`1.ln=T;+kFz4'UeiSx0-k7Wmz$ei.AUrxw<$8YnBn=:g>STz5P6:9ShDgj<s<PR:x[`"
"%7klPtv+!BXpeR_l;ik~A,s1;4=#zjfi8w{kCwt,tx`[EPex|5(4dJ]dO/)K>.57`,@g+Caba,evz#)Q|V2Jx{~eR%;x$^/x1,>fs$tnIKgNC4:Y;So-hrOJ"
"c:z#9~T-Nm2pVem3KD5MJ#~t-0`@@!Y;e,:a[&iw1w[TnfU&T5]0t$(c)vCL'fLJc>@ZUW*4R_TjmyRLMFJIa$QDsj7/))z1f,OW;B7V;a'k.NQZ/D90|9Ew"
"UHsNuXQfv@siGdRlp_(dba,0vLdCrQH4A_n+,D90`::)0giboE7lVioOU5Qp0R#zP!5Wga;Ij%us%vM)2.Ufa/YuCIAT482tj2L_(G6047LX6Ubw8lxi%SL["
"|,AkMR~J6VNnNPFck:`07eClaP!kR!+08UR$GN#p}6E4yoRem%bxsOYi0EMeP(7lf7`0GOHo'hN'a%4DxlY;,h-TA$ZRUMu=gR`wyd5.l]-E}1},;h-XyT%1"
"$*s3!9nuq$NfLfR;oSDp*x]l*k>.U:zZu6E69V94<ZJuh2<[U0Q&<n7wKc!Zc=}T{:XN,[/~6(j:>;M]Fx-}#c*E/ZB)q4]*MvMQn7hw[Hwa&2m;/x]#978E"
"'iJadiZtT;;9Ex_&BY]inf%)OATQ1nET`OfG~jPU6@&<7*kwUjD9nb(k15JLrq!|ORp6BE1Ca:D<y/jrBPp!b,@gx'uRZ/Jg;IYui0uYCXg_AjP<L=8`~0HR"
"rwrWg)`iEgC@8`/%^`4joiwVV6%b)*2S]mQXBR}Dn1=2Hv+Q>B2D%dC;Dt+w-#iPuw%sPhpf2I&:3pScom/a-j&'}6(!o{,I(5eU'0!/:l]gKYRW~h6*G5bz"
"hoJ-I~}eV%xNUG@L$Pajm]:4>!o;C!0nQ}e:C{`fL1xBINlpR.Pk7jSIQ_0pGQ.9>NcQAjUH%$N@uy,Z$aNX3~h;!|+07OA,NJ+yhUWJj!H3CJYb87Jf<LyT"
"b7y*08Vu:-dK{fPIhvqq=Ytfj8Qja1uUB.$|GSkviBHS7%pet).$B<,xgmMh'~5zRr]uWPm007!:@D-zK:l*/]}n@,ck7,Dlx;'jK#ejuxF~BP9;`4},JUkR"
"AE-c;N=K$pdpe9xs+5f)4Up1:6h536QU`NRj~+bNvl;He9ackb#Lu2w;K5##T+y&8^=dsE(gSFbCW9;mqBeE8%l10(KS5EEQBPckROo-E8pY-#ZvV)El3)CJ"
"|5vF8!>Z.ZhjfhWM7=:HwLI&KdW2.Uac0ZW8d*N^D,/cmHst[{ejoR1yhsJ5tlqI0(Z*uo|uDbRi|{qYj}$pD#jhvm].!GpHn)hJ:!w'D];R+X{oJ5aoR<Q$"
"pd6)5/WEXe&X*S;Rvp}!jza%b}cr#/0;'AbxKX8P^k+iA|m/4B3#x8~b,^n@72M)UO`zY@{,aiUH}kqL:0AQ2T|x/gto(;$64wQCu<@OZlk+({m/*[e7r7Ha"
"'3-cS1D)f93qC9X,aiV*.+5`M139R5zai4r5|IJ.2Q)WZp1EXjSEiI}H)*oTX5W9dQ{<dJY){{lgBQQmLPEqh7l;H]y8|k9syB&%7I8;)k8OKl%ati->l#Yt"
"}[~R{oB)@`zXJH;*R,uy0Z]+7eFY-2(PtB(9W4WpQBLdXIJ(c&-hum:+:knF74`f#*[5u]7;UC]<M0h*zFUmg!r8qRw]estL|:eQzNQXP`a:pIH#!o*ja<aw"
"1eS=$Du4jpc6@vB)bw*t-;y$e8$f|`B.dcBk;d8BsY]RouJ07D/%`e}$GcjmWNBQ7l2eZO$uSk4!+9=<!X0o-;d:1Z_-OseE@ih'B";

struct AstraZeroApexV8B {
    az::Bot core;
    bool loaded = false;

    void init(const dart::GameInfo& gi) {
        if (!loaded) {
            core.brain.load_base91_fp16(AZ_WEIGHTS_B91, sizeof(AZ_WEIGHTS_B91) - 1);
            loaded = true;
        }
        core.unlimitedBudget = false;
        core.init(gi);
    }

    dart::Action decide(const dart::Obs& o) {
        return core.decide(o);
    }
};

} // namespace

DART_MAIN(AstraZeroApexV8B)
