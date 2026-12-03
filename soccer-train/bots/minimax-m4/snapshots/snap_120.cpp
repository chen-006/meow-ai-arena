// player_tpl.cpp —— 交卷程序的模板：特征（feat.hpp）+ 打包进来的网络权重 + 精确射门检测。
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <emmintrin.h>
#include <iostream>
#include <string>
#include <vector>

#include "soccer.hpp"

#define SEARCH_MODE 0

// feat.hpp —— 特征与动作空间（训练用的 libfeat.so 和交卷的 player.cpp 共用同一份代码）
// 输入是裁判发来的局面（自己向右进攻的视角），输出 DIM 个 float。

#include <cmath>
#include <vector>



namespace feat {

constexpr int DIM = 96;
constexpr int AUX = 8;
constexpr int N_MOVE = 17;  // 0 = 不加速；1..16 = 16 个方向，长度 40
constexpr int N_KICK = 73;  // 0 = 不踢；1..24 = 800 力度 24 方向；25..48 = 500；49..72 = 250
constexpr int N_OUT = N_MOVE + N_KICK;
constexpr int TMAX = 60;
// 每名球员 12 个特征，从 16 开始：+0..4 位置速度冷却，+5 相对球的 dx，+6 dy，+7 距离，+8 能否踢，+9 最早几步碰到球，+10,+11 拦截点
constexpr int I_CAN_KICK = 16 + 8;  // 自己能否踢（距离<=500 且冷却为 0）
constexpr int I_TSELF = 16 + 9;     // 自己最早几步能碰到球 / 60

static int D_TAB[TMAX + 2];    // 从静止全力加速 k 步的累计位移
static double C_TAB[TMAX + 2]; // 初速度 v 不加速 k 步的位移系数
static bool inited = false;

inline void init() {
    if (inited) return;
    long long v = 0, p = 0;
    double c = 0.0, pw = 1.0;
    for (int k = 1; k <= TMAX + 1; ++k) {
        v += 40;
        p += v;
        v = v * 9 / 10;
        D_TAB[k] = (int)p;
        c += pw;
        pw *= 0.9;
        C_TAB[k] = c;
    }
    inited = true;
}

inline void features(const soccer::Config& cfg, const soccer::Obs& o, float* f, float* aux) {
    init();
    const double bx = double(o.bx), by = double(o.by);
    const double gyc = double(cfg.h) / 2.0;
    const double W = double(cfg.w);
    auto X = [&](double x) { return float((x - 6000.0) / 6000.0); };
    auto Y = [&](double y) { return float((y - 4000.0) / 4000.0); };
    auto cl = [](double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); };
    auto unit = [&](double dx, double dy, float& ux, float& uy) {
        const double d = std::sqrt(dx * dx + dy * dy);
        if (d < 1e-6) {
            ux = 0.f;
            uy = 0.f;
        } else {
            ux = float(dx / d);
            uy = float(dy / d);
        }
    };
    int k = 0;
    // ---- 球 [0..4]
    f[k++] = X(bx);
    f[k++] = Y(by);
    f[k++] = float(o.bvx / 800.0);
    f[k++] = float(o.bvy / 800.0);
    f[k++] = float(std::sqrt(double(o.bvx) * o.bvx + double(o.bvy) * o.bvy) / 800.0);
    // ---- 球的无碰撞轨迹（精确，含撞墙）[5..14]，[15] 是否直接进门
    static thread_local std::vector<soccer::BallPt> tr;
    const int code = soccer::predict_ball(cfg, o.bx, o.by, o.bvx, o.bvy, TMAX, tr);
    const int n = int(tr.size());
    auto bp = [&](int step) -> soccer::BallPt {
        if (n == 0) return soccer::BallPt{o.bx, o.by, 0, 0};
        int i = step - 1;
        if (i >= n) i = n - 1;
        return tr[i];
    };
    const int PST[5] = {5, 10, 20, 30, 45};
    for (int s : PST) {
        const soccer::BallPt b = bp(s);
        f[k++] = X(double(b.x));
        f[k++] = Y(double(b.y));
    }
    f[k++] = float(code);
    // ---- 4 名球员 [16..63]：每人 12 个（位置速度冷却 + 相对球）
    double T[4], D[4];
    for (int i = 0; i < 4; ++i) {
        const soccer::PlayerView& p = o.pl[i];
        f[k++] = X(double(p.x));
        f[k++] = Y(double(p.y));
        f[k++] = float(p.vx / 400.0);
        f[k++] = float(p.vy / 400.0);
        f[k++] = float(p.cd / 5.0);
        const double dx = bx - double(p.x), dy = by - double(p.y);
        const double d = std::sqrt(dx * dx + dy * dy);
        D[i] = d;
        f[k++] = float(cl(dx / 2000.0, -3.0, 3.0));
        f[k++] = float(cl(dy / 2000.0, -3.0, 3.0));
        f[k++] = float(d / 6000.0);
        const bool can = (d <= double(cfg.kick_reach) && p.cd == 0);
        f[k++] = can ? 1.f : 0.f;
        // 最早第几步能进入踢球距离：k 步后可达集合 = 以 p + C_k*v 为圆心、D_k 为半径的圆（线性系统下精确）
        int t = TMAX;
        for (int s = 1; s <= TMAX; ++s) {
            const soccer::BallPt b = bp(s);
            const double cx = double(p.x) + double(p.vx) * C_TAB[s];
            const double cy = double(p.y) + double(p.vy) * C_TAB[s];
            const double ex = double(b.x) - cx, ey = double(b.y) - cy;
            const double rr = double(D_TAB[s]) + double(cfg.kick_reach);
            if (ex * ex + ey * ey <= rr * rr) {
                t = s;
                break;
            }
        }
        if (t < int(p.cd)) t = int(p.cd);
        T[i] = double(t);
        const soccer::BallPt ip = bp(t);
        f[k++] = float(double(t) / double(TMAX));
        f[k++] = X(double(ip.x));
        f[k++] = Y(double(ip.y));
    }
    // ---- 离两个球门中心的距离 [64..71]
    for (int i = 0; i < 4; ++i) {
        const double px = double(o.pl[i].x), py = double(o.pl[i].y);
        const double d1 = std::sqrt(px * px + (py - gyc) * (py - gyc));
        const double d2 = std::sqrt((W - px) * (W - px) + (py - gyc) * (py - gyc));
        f[k++] = float(d1 / 12000.0);
        f[k++] = float(d2 / 12000.0);
    }
    // ---- 队伍层面的抢球时间 [72..74]
    const double tme = T[0] < T[1] ? T[0] : T[1], top = T[2] < T[3] ? T[2] : T[3];
    f[k++] = float(tme / double(TMAX));
    f[k++] = float(top / double(TMAX));
    f[k++] = float((tme - top) / double(TMAX));
    // ---- 几何 [75..80]
    unit(bx - double(o.pl[0].x), by - double(o.pl[0].y), f[k], f[k + 1]);
    k += 2;
    unit(W - bx, gyc - by, f[k], f[k + 1]);
    k += 2;
    unit(W - double(o.pl[0].x), gyc - double(o.pl[0].y), f[k], f[k + 1]);
    k += 2;
    // ---- 射门线上的两名对手 [81..84]
    const double gx = W - bx, gyy = gyc - by;
    const double gl = std::sqrt(gx * gx + gyy * gyy) + 1e-6;
    const double ux = gx / gl, uy = gyy / gl;
    for (int i = 2; i < 4; ++i) {
        const double rx = double(o.pl[i].x) - bx, ry = double(o.pl[i].y) - by;
        f[k++] = float(cl((rx * uy - ry * ux) / 1000.0, -3.0, 3.0));
        f[k++] = float((rx * ux + ry * uy) / 6000.0);
    }
    // ---- 标志 [85..88]
    f[k++] = (o.pl[0].x < o.bx) ? 1.f : 0.f;
    f[k++] = (o.bx < 6000) ? 1.f : 0.f;
    f[k++] = (o.bx > 6000) ? 1.f : 0.f;
    f[k++] = (o.by > gyc) ? 1.f : 0.f;
    // ---- 比赛状态 [89..92]
    f[k++] = float(o.left / 1200.0);
    long long sd = o.my_score - o.opp_score;
    if (sd > 5) sd = 5;
    if (sd < -5) sd = -5;
    f[k++] = float(sd / 5.0);
    f[k++] = o.idx == 0 ? 1.f : 0.f;
    f[k++] = o.idx == 1 ? 1.f : 0.f;
    while (k < DIM) f[k++] = 0.f;
    if (aux)
        for (int i = 0; i < 4; ++i) {
            aux[i] = float(T[i]);
            aux[4 + i] = float(D[i]);
        }
}

}  // namespace feat


static const int MV_AX[17] = {0,40,37,28,15,0,-15,-28,-37,-40,-37,-28,-15,0,15,28,37};
static const int MV_AY[17] = {0,0,15,28,37,40,37,28,15,0,-15,-28,-37,-40,-37,-28,-15};
static const int KICK_KX[73] = {0,800,773,693,566,400,207,0,-207,-400,-566,-693,-773,-800,-773,-693,-566,-400,-207,0,207,400,566,693,773,500,483,433,354,250,129,0,-129,-250,-354,-433,-483,-500,-483,-433,-354,-250,-129,0,129,250,354,433,483,250,241,217,177,125,65,0,-65,-125,-177,-217,-241,-250,-241,-217,-177,-125,-65,0,65,125,177,217,241};
static const int KICK_KY[73] = {0,0,207,400,566,693,773,800,773,693,566,400,207,0,-207,-400,-566,-693,-773,-800,-773,-693,-566,-400,-207,0,129,250,354,433,483,500,483,433,354,250,129,0,-129,-250,-354,-433,-483,-500,-483,-433,-354,-250,-129,0,65,125,177,217,241,250,241,217,177,125,65,0,-65,-125,-177,-217,-241,-250,-241,-217,-177,-125,-65};

// ---- 自动生成的权重区（骨架/pack_tensors.py；需要 <cstdint> <cstring> <cstdio> <cmath> <vector>） ----
namespace weights {
struct Tensor {
    const char* name;
    int mode;  // 0=f32, 1=f16, 2=row_i8
    int rows, cols;
    std::vector<float> data;
};
static std::vector<Tensor> ALL;
static const char* B85_PAYLOAD =
"d=IiMiyhq;DjG{0bsD}HuNkWx+8Pxc8X5)~@foukjU62v=Kn8hARROr<o~/A{~L!JRvhIUei=vOh#93Er5Z&UdK-<!aTppJco~<(SRGOv<^8=DAR7`Hd=KR<VjF82Od56=yBpdXejOqlTO0u#0vnteUK*GfyBr@H{usU+&l)Bf*%`+iA|1FIj2Yk;#2VWf4jN}0T^dCjNEt60XBj~pt{Wm76dfTQR~R@Mof*^^aU3BWYaAsU2OTCG_!%x5L=iPE+ZkFJLmKEAAQ{scl^UrT$Q#EPP#HfQf*Nfaxf|^nSQ<*<zZ*Rp`WkK/^clYzS{wHoNE@RYI2!I6nH<UBG8`ruZ5x{!{TYfHqZ}6/KO9^csu>yMxg2vDZyMekQya4y0~`4mwi(bFpB+dW^%};;_Zo8<6dW!Zha31Am=h8$I~t!Hs2m^}j2Z+QavK*MI~|A{%^La}w/2o_78>c}*c{y%IvM2|o*Q`>OB*p8w#h=b/REjx&>EfzCGrU>uOZq;u<4`elkza_z{w6J9@Wa*Gu00#5Wd8*/@JgCfjADx_s+r%y3GU;3HliT`0KO)*9bWO{U)hP0{Ii{DJmff{od&C{vdAmx)s6>%=g3M_|E_g^a=C)Arc%%(ldc0@iOxKA|Kr!KnVg4AMM_`vhET!0wCoW2e2gqf/SHD_~PXZ6YT/5^&0f{(bM$$2FUo}/XREm-t8p%x70Nd`0Vfi=iqc=$^!QZ/o9c!1nln)^%4O2^$HyU1(YR$0}2!G+v(N{_~Z}e9S`{X@)!pZ9p1|P0{/H`<;XZa@z3}A<>>Aq*W3=M6XWw44+Q<F_YLv`0}DA2K^^564e9a|2L~MR;RAqQ+8Gqi)!_IJ0txWf*%;xQ/i%Ej$*4ao7}@9V`z`6zi48Y@+Ac%w2<Ddx<IS/BS@#6&/0&Uv{zv-wQ#Cis^v)a|A_W5*2q79xWCsuuNm9$u9TM3pb_)E>UFQwt2^81b_x/)G(#/GY{{7}bO%#79+s_6hbUx^_0L1+P<Nusm_u%)+4-V!h/~>n~S|i{O6B0EX2^!Sq>h@KOIqKaMHVhoMXXZesy#wq7;u=my6dMdY+VuYMDCHjk#{C`q=GT#8+b*yH2L=1a)kD)}Hw(}eu/fd}(9r||^ce5-2/&J28srVy0R9ElkNR4H4*<lL{Otq>-7WsL;qr!D_XQ6V^c>/b$m;#&)-fjK{RbQC_xBRu4&x0O<oR)O9R)n<`UC_C-Rl9`*R/e556dD29Q*LmDe~Ai6!8}s{pA1@v-v49M=gIKsum&B41W_WED65#4i3-yKG6^8%n0k~1vZg0Amra5D(AwHC^Xk93i<<p<La0k3)KhQ59F`kw=Si4TnP`~z_%JM`!~M;`aD1)(fJwyIJm&c`uOk}/(`F=`#=;&mFTYb(Is^b>(BgA#xUp(%^MPO@-i{;_^V0<#2Y^QEIaqN=>PIN_!YU|U&9F&IQ-yVKMnuJAHvAv5f1S2`kv{IDi{VKfeiZs#P8fDSWyK%ARPqnEBYa|=Eiw*Al{(A&K5g6Izh$~NZ0sc`U1ovRQTQg0y)7A@fY&dGZYC=;5S`X^BfZ9+a2#0`V9LC4h<x>Q5F*W>dtmq2a+U$4)iGOA`;mM6Z!;<{1p%V{R#E~0O{D}Bl-Xv7!Uwy_VM-+Bl`ah+3)@/0vZqp4-D)L/}Pu#fBfv;G$#HR;`Vh}5*hmd>hNVwBN7S_=mKI~%_r#*<qug^6R9DA0|Oo>PYV0>E!#lgF!SuK^B2;2EpYn|=fh))778G$@w>Wq0VW&X-vTfV7VjeP{}ltx4aOY63m4!HJIL8s1pfIi@9pLF74-B10V3uH3iIm}<<<l)`1aW8AAEml==bb0$>h~W_XYJK2JGDZ4+QW4>m+ht1R4kp1{C}X4+Z}I/|38E9q/<W{p#f=/05{B;lhVW%=4cO>er<U1@r#_>)UB5CfVfkyGRTd@&g+$7%|Z5-NwoKzueD(1X4#k=aj<d>hOS*CG!O4;{k9(CsPMsu*#dTBefDY;vb>&$s_L<&=|Sr"
"^&TSA8VVi$+xQaKM)0xr2)H`l`uqFw`xg8!@x}EgGAiz}>))G))DHjq^9RcE(Sg^I7%V{sB)B/g8|UUO$n){g0vqtj3_$HAMH0)^BmvLM%iat+r@;iqT@32cvi/UdCiWcw3FK^I66U590RjyH1nA5<xBJ<h/Mo-RA@`v0Q7`-#;lws&_^b^5Cd;s7*aY!d_1)nm;>gn=05{zzEH@qBe+mEi<kWO5^#Ru{KkT/PGgl4j<|}M11|#d{R|oYWB>KSqI1Ap%@cl08yze99H0BKPD*rM0P0TPF/z+hIwj&89A`}`tMu95Ab_y*0>D|5hEc9Sr2-e=V=/4}d6$R~C!Rh<M)e}6!`@aYo/=QUE6YKH_65~T04C)ah@Y>wq*yRKfPwDvD4BhVf*980hFap@^_UZc=_3$Y25)1_l2mJIB4uK<Q>)4f4_UsEl1_t/D2MG7>_7wFZ@#Xmj`~4yYB=nq28T;Vn5C-fR0R#T@1l9@z`s)t&@cb7S{{t7>N)Gl4>C2Ev`~>#DD)tQ!%{Sid^T/&I8|m2k0U83_*jm+p)bHUR-q7I<+7bZz$_WqZ2Ji{w{QUOb+s94~2K(p`|2+{tI`{b+M;4V3=J$bA`@!tv851f6^vvJh>N%D}GAZ~MB<HIt_~G0QxDS8Z4$}Q6=kI)30T2pB=EgcB{RJNj*&r7r+zT2GMdjA`3h@8x<<1p/1q;&OpZiGS>iR)R1LOD%=+%Z&_dM0)2IThI_WvCKL-G0+5((%81=+=+0PW@^/2074P2Au#AMg|G8Sx(y8U6>MN4$U8OWGO&$n>_WClLl3{|Wgm>;V~ASNq@`@7NF)R`}y(8s9H1I1u#j_x2tFK<Uof4cZ9ZA}/Iq^7|MDJp~H+90Sob>f&WfEdV#^{^AfTA=jDzCkhVj1|#P84}t5aCjBrBHRk=R6W0UXJ=%<^0|@8s59t3R1m6+=7V/4x1p6Bh<=zut_~Z}+>cfag`T_m*<>lm8CIkHSI_L8C2@wD201y}g6Ab>OBiJ+={5RSR{tssie/Yv+r~&_ox***bOV8|Pu999K!wnk(5YP_/^93j`lI+Sz$vE~h*Ww&Ozeec!(;un<^w`N0@AA{ou}g=;&$uknI^k3|+sWhg%puTH/szPi`soz}>HDKl|1baw<=-4Y*U7;w_ap!N^aULZ-QNNcI`tLp7Vh)z`|<Y2{`=I@za<dI01Wmm*96KG-|PGO)E>IR/1}&0@f!#HG3Dz9^#2I~`^N4y`T`9F{r3zJ>I#@FIs_gh3jXQX)Z`Wt_yGnK8pQ|t/Xl(02`wm09Qf+c`@/a!t{&R&E-CZw$Us%H{RIvR_T~`#/^+Oi+70*<-W1H/CQ5+~&G_<^=Ge($71c-T<Km%egd6_/;{kPgH31(43lH}R;{/(f=3/ci+}h6=^+Uuu3H&DQ8WArg5Aq58@Z%E*1rr}C6~+M}@GBP|C(-Ev>-C#l-tF!8^%Vr>LtQT0&EDSwfdcL1`R(uc4A>&+*aGSf)g-xB2/*PjGq5A/9Qi{7>)u104MH~Y!Rh8K1pw95#oYrI=lw/AMJD1A_5s($UiHaK7%PA28M`>JEh-5A-R~yy{NqQ;;LL$&9ryC-QS<-PAq=&gGvllF1@IjD5E#k}B/W@b_2~NxF!uxh/C~!m#|gvYS@ilC8yDmU-0Bz64dMRu>-cw15DN_N`|z*n`2Xk~5H14*=GkgK&lUabEc+k__Yv+0=+ux=jRN~1A^G;5`t/`t^ywKg>+N;XArt)X5fL*42L%y5/`6/IDhMFz^-c</=@NrR6V(dW)bruv7rFAOTCxj5F&EYX{skmOC>pQ`9P}qT^YH2nA@~IL8ZOfF^zb7AEd_tr9t}hM$plvM4C@%*6t5LGA;-f3^fLbu(g)qm0j*+zAk-cX<qw7*^VuOl9^&Z%Gwv1*`r$o7HMh+C>l{s567wPByxA8rk=m#nISKjo_yg&;@e1gXHQg*kedi;_E%QAQ{};fv;{Zf*4d>kE1MT7hDJ2c+_zLF#{3qsr2l~w)+!h-8`U>i="
">fdW84eR9jFH#EY5VzL`/|;~T9PJk<)Bh6=5a%1=(D4BM<lvAl0~_BAu<ybl0J<8{9{L0L*%B1<2nzl9{t-&E0KM1y-X8xJ2p8%T;M6^F8uu8{2oM##=O}1W=%|P>Ef3L9oL$rb{RFfVI{|0*={CYbxE%%zYxna52tnok/v*2{B%yy88Uw<b=i!e-TJS5&5d8ekD%}41|G@73{~*EzF%}&jFd_o$-+=dG7ZD~MF7y=a@8SRP/Q|o_*6{@o6$te13/osd^XByo8TTX~^Apqs-O&3c2L%880SF8I4/;>XQt<lQCng#D{tN^U@a^~K0SyHcAJsPN0=1_26Ao7ZL*8rq<+-O}`8Dnu!Kf}CA=JAb(go-CP6QAI*}lI5A{HFPiWuDd-+>uv)/Q|-1L(ulkwWV24=RX8r1-QNyEX*_4e7`E4-ow->)<W@9|ZmaEwU5vAK&Z/;Im`=3/Pv9$+p;LIv>)#C9wpxI|{$m<QYVo0rbZj9@zOx-1!bCt|Be0GnT~lEa3m_#2WI*83O)5+8F*B3_F1;@dafOXbJ8N`3utq1NSZ~g7(A=-vuMz>eoa/2j~/|F!c<^#pF1F1MVOX1oiw0;jfDo495!S_Urum)Xp60wYBf`3-$94FA6yP=B#Uc^b7kb{2>kJ1TPXH2m&VDFA)_H@%HF21Kj<74-p#d^%&gy_!1e$91PgeuO8SV/{^2R1%F6LRP@Ky5&!tP(=e;eAMPT-;r)piB{Ur#F5U^^*9py(A^2;g83Fa&6$mit7YXnI{mbj#69Yv3uKxk>&;qdz@be7H!O;q-CHwmLuQBum&i3+>Al4*E@c$hR-5twbjUeRy7ALeX_b3~<58dy95sIl8pA`z}{P+~{^)ei{6ZY^PIX6%9_6aE$#n03Ls1L{/1T=L5;uv%@EGiK>5c()Nxg!Zzy~EhN{`lKN2R0%h86yN8=qP;/=%`3YQRr3Vf%Of|78^Zo^CT}L5aJTu4)7^O!oe};SLiw!93JXV+6=y|z!vnx@9-fLO3oP!{UeGMFhAQa*VhlP9t-Z<9Sg(;y!Rju>lT!J/@kDp_3X)8=No}<8qO<^)z%f}(e%fG%*Yu`@!|FBE9MtyzWoeiwH6xCFXq|~@gwO_Oyrpa7UKrxJ1-dX0y`A})j5h3*V7x^nDG6/_82+*>A9^@pA#k/M-K`c9t0E^4h<s6G9bP5e-nN4B*W>^&wS1WB@8hj0}Aog75678Bh2Cx-Ur|RKn^2v_9x~y7TO68;tx-K5~3lwV9pfIM)FU@zasA$)cEAgL;{Td6a@kI7ZWK49w7oK`V9mR^$z$2^84Ks|9<<l{PoES-!B&P4g3cA`V12%2@4bN7zrW~=K*;W5BmcZ1qvkVBncM<>GF>GECBZtKqMpw1_1ROy4U|2%o+R<`VZv)A_NQ#695+k3o7LB0s1Kc`v4^R2p/6~8y!f0Hp<n;HXP*sFc}Q#<LYWd@AEI>@m&z|6+I2`>-uXz1{ekl=ev;P`r+jyBk&aV3i<iMLg+&0+y&q70^;e`_4pSQ5$z-0`UL#-4h9bg6&MEn6CmCkA0_z%Ap#!)BJutFMlA#t5C0I#@dD!=*CqcG6-4^f61@iWe+AMN^EK;$;n/w0AK2zNP|Vy8;Olo>BjQoeAo|(&=jV%I`tt)n3J5EvMg|f5-VOdN=Gm@h3lSdm_y_wS_8G%}1RD+n_zLkx@+1%iM/p~X00;rz9x3Gg-`wmX-wYWU+zjgn2{s({!|y2w_!aFV8T;DI93$Q7+5^i6%knoH=+A9h76uFc0Q(ybHSGKL63y<W!wO08^W4>+^xlyg#ANLcfxK1`BG=sF84({2-u};)>E=%m/RE^29-$id-4hVr!uk&XN7&ix2<xUS5+&~*+lM>8{qxLBn)wkF#1RJg8Rg}!AL-%>2@nhtDJ2*ElMS`/<^>&CV`VOXxAyz;Rq*f07<M|S/nM9u1jV_@DD=WwpHT|HS;TM@{Tw^hW+UJVN*X%RCeO~^_yPs8$Scy<DH25+7Cr>nHw*eG7}qB7_TxM5"
"_zy}Z|L*q+BOv)A2H-*ok<}vUqZdW`)9*+(=nQCw{S>&NMD_U_4$(a+9=)Lj#=^fa{^HXR1mo8C(gp+W&P4PEDGtfiq#4i;AQ>XvDGCzt/05tL{rK@5kH-@>+#<}m=<XLeffKh9`WQAV`Y+*R8vd&i670>Z$qF0}-~rheGVKTL3g`RW(+3XJ=J/gXDJ9+w;md((0uASp@&Ebt)ddtK6a(bz(a<o`-ufi>3IYPp1Pkiw`wbu)4%99M0q6-h*D4JYA_E-mD*^&3_Rr|u8@T8nGzR;x0}tXB;{CN`73Dbhff30d)*(/v)5pZ80#-({3g$xq@(t$(@AcgDry`v5<@%x>2Oc0e!UEaW0P6`swj1pHA=GwT/T^s9F&(BJ);GZ6Stofm-M1^y$-@LgCC&2V5dIVeT=<IFEAVL;8XY40H5aPo{cJ{m!QSf#g#QCVEc*ru3fJnx&H<tJDH6lyrWd<;#_jp(FZKmS-}>#_+5-MU>DT)|P(D5$AmZ<K/lKy)#Oo^&{J98I)8zRH04=-V>ho`8-V52sBPJdp4;Gjs5X|>#6fovBM*9dt{3h%J<m5Yit_!dqG$RSyWZwlz^!oiA*6KCL037}%!Wr-o>dQ$o$IsHU2t+C)0(v%oB-Zy9Kt`>R0xdV_me@orEbI2/`e`B&>k*P{*5~uMJ75w38W|-8wB)qP2&^dV)8yCFQyB1_u/=i|$IuPw2L1@&008ST!UiKC{{SKv_XYnq9w6Qt/^x{2&fVtR0yPH`naqFN59$ONKJyLe!VDf45)<_A6!y^k-V-Y|3HLzm))pE/7yKaS*#jfy6B07^&i&/n4k7sN5&{zE5DobF86V/h</Qbf@)aX5<//L6<K#w90V4Dd5DW83G2ZpyNiM!50{#sQs157!4iEP958@RK2=u/P-xK!$`GN1G9V##_1~tvY64%Hd_B{vh2x`Ux*gFyx0`&(@A^`8a+2kA{`49jY2JHwM4i^9qBMbos<<B~A;gMs|^X@qT8wCL7=i{nXBNX-r=EaOh5$*/E8U*4T@e3Rp8TtC_1@Hk5{{R8*`vwLN1_;W=9sd9zAq({%LI&&r``-B#{_6`9{SPtX0runW@CVfH@d*4O{^<b9<9JQb/|(MHQXTW^3H}8d@csJ{_u}fV2LcB@Ce/<P9M}Q;<)UqW1n2kx;QMx4;@WCZ9O>+l`xN2sJnSI%Pa6s)*Ygv|92OH00qXS#^#m^Z_5}nO1MB_fAo$>;;4OmA5*^biM*9<682|>K$KM3x9`p_p^##-%8zUD0^yU5y8U/W1;@f~`5&7@r@azEg_uUZy=hK2lu=lhV6!+mP-TDn5>E(ta>i%a>Ao=F1;Qv<$^&;QR2O8`1K>5HZ2I&SD0TBlF2oV5CBPi>u>-d=;O%5MQ2I;rjuq7;f1T-Z(_yGLazWx/BJ=4eO2p/k10%EJO5h5oOHrN8y{n@oV&H=bawC@A(DkA5d<H<t+>DjC<IOp`<>b/WC%@+*f6wNlu;vEoU%=oQR#4!H@{an^CB^k^2Sl`e19pt#)&J-iz3I*lL*6{Ho%`qMy/M=ST>iw7{80GN}6#o4xHuDN7@ecs}>*4)NB>{<r=C4X>G7Ur|NMt5b`_#PR6hMm_3i<-6!W/_VKJNMtHtrq7vF#5d!~DLC{p7IqVaFET=/LB(JBIZP47~p1FDUBf(EaS|/1A#i4yzOcEASNTBjGRcUG@AJ5g@}J8A<C8786V&I_@bo-Od2l54H1B4>foy_R8AO0v0j_0KFo*DJCoXpg0fkCgty@<rJtM>-u+33/EnA-scnTvp0bdK(GC}Qui`4&j&5o+}#{M|M=0b1X=)t!V@C$^&u7G1Ow/{5MvQR1qJZI#ogPW0TcJ`gZfD68qiK;)O`wa@=/&Q>HCYZ4_$32fva=<uqW)11X>i!u^B4A;OB2&xf}TTpUVf`AUsn9a0vn%mkjUL&-45p`56P)4(t&5;NM_#<Yj5(80/VtDg5vD;nHzT3IOx+1n}>$(f$|m>CJ~$0~7oJCDQsA_5tMf^794w"
"1M$}Y`u_/^`v>0A9quUeCKm1!2k!v|0rv>n`VjNw$rOL>0wf7e2r~FP=Os/Z+dr93+(!5b^d>pV57Fu73)s#05)>B4`7PB39n=*3ybC}Z4c+hf3J=`O4k|Ct#1#j-3>nVJ`rac)>(OXXF%#zcD&piK_Wt|u+4ve3_a=%G0|XR`JpTe2+uou5_o`x-)U*)-!s40c-y8JnffE)%0~hlQ7WN;^*zwr711f_K=gy^XB/4P_z5=Jn7>cF/7xC%(=QKM(@Cd@x0ND55>EeA<6B6|{xbHXf806Fe@%{1+)D#8o8{8ZI5G~eL&lRLl*bf%w9{TGD3GeIq`Q!8eA0PJd{oBqP<HvL)@bLKyF$pZ$^9;wg2O{e95h3gv8Ua5Zf%-xSBjFtt$okb4@B#;o9`_^g)*4O#`Q0ceCEE%l/0V;B-9==;_d3>`=-i2i82<0C_5a-X;nI$B>h(Do^dkZ=5+e!{`5_bQDEa=oEAIy|_z&~_AtfF7)%DXB/@;TA!0Hau@XZNF9suhh)%zC$2_=Hc+4{}`tU0J(=ijsUG/APa_R_RB*PlbE^$i|4s1q/$D*r1F>BnGl{u~SI^#khQ<-dL{v)&Z)Iwc&R9P8/F>$hxP^}8zCf&LsVtZM!(/P>ak;N5B^Krk^M>d~<E=l_9NDdP*-;P8cKtohNE13>nyDV`QL0N(c(<oIK8t^^P*7%/sE7X/VUf4LcGG!>t`t0FKO6&MH~#RE+ZA>6t&(Y7LETKeGk)A1Zf3hVI*Q{79bSv3/z4%r$U@G|NA;niq15$i7B7lHV%;OdKA#Q_-BF8Cqz_dodz0=1Ae9L@qW`4#R5_x/<r2-@uN|M<Vb-wN=m81eiD`Oo_U6y*~K1p^5sH1_)C@DuU/2;ZhR*c$yC`P3Ef|LF+_9Qi5^{vQ4X`s~Po>iT6g<o;JN`RWMt9Xtu}5bP2L7|IOm80RPa%nb;(/`rh_{T}H5;LC++-Tf2-8xRTm_8QdzI{f4H@Cy3-`0pn87W*pj-1qqV>E@D-/~Cx(sS)EA#Qy5^!Zh|`Mf9r|BTp&j2{;X;D-8YyKLPlG$;QpC+X@E+qboUzCl@UD-SyDw_~I+$DkA_55d/4x{0S7<%0W#22o&D#Dg*5O>Ef6XI>o6K7U&EJ{Pk1sSR!5k=Os#V4XP>P&(T&G(HQqE-~%)/)a=0FS>JUCzw6xi|3V%M@e&y^@GCt)e-z9o=L5E^JOTvj%=@>M1N`y#IS=N*N%Zr$FAhC1+yS@mF&FF|M%e}E3_I22%JA>MA0-{ce/j^bNW9cM3j_8G{^Kqj>+mi*HPi=sCG{zg6%^J1%k;nU-yGey9Q^Rah~53gK#tf4_TsGa/R_w7uI=sI<KcWh/^Z^e$1mv52J08dFul$o7Y`!|3@P=x^b7$L7e`|}NbbM@|0mNA`1&R+^A|B83kONTKdA|a0Pz>axa{s81Lo-HF7(O)+$tmrL/(HiLjf<c97%x#0Rb)$)K4f0|J(<a_X-3y+tc#m4f+B33hN2{FeWo58CS/!9}5%tDdZ9S=G<FB3Fkaj6&dRR_VeTJ#W`Oz5HX@8@<78t_xl#tf$;3z_X6hzIPVS$%QoL%0s^PfAUpX1aKGX_A;Y{r_tdBhJ<GBZ{xQq/5ZVsr`s>7!0HodSTK_K2`v}%NTvg)$-60zu{~iJY6Ur#gSPcI)&yW2fG%D!|0O9WsJ{b_w>h5Jn2hb1sK*S#1e-9h5IUha9=)=)Dz(*+s>)5YED)<1W)8(fl2kh$N6X*x#637b}-{GcW;Vm#&8b1y73hU(X`}PSX8Up^g5YNiIJ`)1_#n2ZS^+A6`1@N*Y/1%Eb!Y1_O2@nkpINwtH6bAz#6$bs}A^uV2<NZTV3/y#8&<~z39>~le5Frsd*vHw%n8ktH24x2lvEmx`@YmniD<8rP{|Mg_^aKI^`REPm^ZnEC@Dv=8;@w#ySN9Y0/v^dd4/%PE$h{m|9}DjZ-1gnl931}U{m{|j>B)wA_W)_x0S)**-zUBY4(8@6+i<uQE`P`xv)nPI1V`NW"
"{`wF0KL!BU0^/rc>Dgj2!0#o/`ScbB3jhcl83-@q<rjfj2MYZP1JoBgr5YdstOp|x4;7g/97Xd682/T3QYIS{>%@JO1_<G>6ZZB`{tcijUg$E`9xNb&6c;fdK1KKs6CPC<8wCj(`Q_&Yw$x=ie>u4i<otq{*BV2t5a2}TD%$hY_cfyj!ssZi9LgW!73d`tBEkAF^b`U86a7R6^9{)j86ExXN#G79x>i#m!%zGdnBP(*J{k!PKsWs4yzVC9`Sl6%;NV{#h1Xf=4kqXy-U;gE76%jP;Rlvi8t4z~5xIX18XUeZzyS{B1@Il%D(~Oq8XEfq{}=%!@dzw8E$1Zb_QnaigtdXVu;u/_8Px3;=bSlW%qQUP9NiMq<l2ra7A`c^1^PM;|GU_/;sAYL5E<*k-8||4y%*vEu<E2`O8_9>X%5#M+9e/~/rT`m<KlKX`Q{>*3C!Q<@%/$qJLUNY__*hd@&q=31N7_a(/D#~0}18/_WbN90{8$5<ML<K782s&>Y!3OA07STEcyc!^9&F4/uZPj0^U9<7VQoEfBG/g-xdu0^Y##{KnoBL1Pkx{@)q(1/r+`2@)_OkCPNi}{0Q{txcK7N8#49/+aD0|6z%xa-{<6~xC<V!2jb89{|^%HRU7aC3jfQn7U3`o^#dja1leUIuJQf<^8W4Z0shYqzU&g)Hxl^W1OY(q/T+HnsQ2&R5#|Xj<UnH1GV!x5$s{w-6f@^U2lC7!B|P))AOj^b5(@bH*4Ff{)hhG`@aN;i/1Ubj0wm}Q;QMA=KHxvfkOABJ)9dWi2<DR&+W83d6%h/&5&HcM6Za+aBo-Y67Zu+7=wgAj/0M$G{SpWR;rw;@{P`0P`vdI){Mr559RCyk_95-c1pV{$-yJFo9{u1s=;/z`5ccK;GxY5b@%#t)#WW8D00j^Q@f8c{_YL9m&<Wlq2J/vM4+9Ps1=pM<7C!%fF%r_{sSqCf_6-*LG6>nMAr2B51po)>)&(~I@E#WD2LK`g>BX2p8ubS5@%i`b@c/M/_wwcI%=vj8`3VdJ6ZG`}(h>#N1_k5*EX)5UJK04tc<mraGd%7v<fknTv1lZ=ThvKvg9qs9QwAXb-!k*_G@`r_PUT%G(+~14@B}Fn-4O0C>$bJb-{Z>P6CF0+urACGchn#96YUZ>4F3+|#n<rYp7HzaH7^zDARp&9`T!ICwfFBg7X^4-ZsF}%e<F1~FC`TT0OhP3`VkuQ/ZEld9u2+^FdZ-)G7z8S;^cf-*ca#mAHNvr|K$1NEdqFq{|*e+OXHpR^Z)P!10WX4Oz0*PvgZ0S-5gx%5eE_%1o-r{;sh4XuVDSqz0)uv(%kmGo8ITq9|oEBuiyy1)a^6E1mz0{_4w@v1neFFJ_9P>vm*omy4eNW=E8(^-_Ygs{t(jw8xJ1Y)92/Z-`N-9zSdaj{VfImr3Stq4f_fPuG-Fl5EC}&BmP(}5aS^DPRbJF#=E)C;JJExKq|!i-{>yd|Fzlly!Qhp;@z-u)<U!V86eyq%/o_c75GFlG3p^B7XRBG_99Ok<Laq-6#wrJE#v#*3Gp88^ZWe$K1V3_4EgsGS{fty^9cIs@b2sK5)J|iBlY6!<Hmkm7u4Af`U3=w9Tw/GIqmZf6#fYW3+43=6y$&A+vxTC/v)hj*8mUn{y$2~8Waun2^qrQ1Pu-A)!hW`=-gmq9NA0P<gLtqOf;mM<lcTg^7shfA_>yH6!Zo)#`N^s9T>CF@f0%jB^=++>ep*B4E6i~_bLS&8|Mju_8H*^3CY9<5ZeXo@eu7g($@+a>)mu<`uHU5IS>oD76;_v_<q0N|KKMbCiejEBO>+d`_<2g{ss5*=G;Ks6z&r=6%YP84fFsA>Gpe56ZjQP0^}0/<pP2h3LNRzH|j6_f8QJm|Mwr=&Iu^~{U{hK0o)WI90ua_9Q*y_4iydq@P`0_2/WNkDgWg#%pl$p/2IG2)&u4R#M;ow02K%+-v;R6^3=<oB/fP)^XUWZ8~yVb0S4/c^ZpnVM+5U7A_)fe6BF&@8}R}V>D_@t"
"{Ma4~015/Z4DB8w<k@yF=YX})Bk<=/6B`Kk{oMQrL^A&L<=Qb>0_PC<3J3BP`34=7;=1i{76|C>-}UJB7xwKS`25`z5aI/&8y)fwD&X}p2NeqW8u`{2{~Zqs$/}@I1rQ488w~ys>dkvz^ufP@6yZkz8w}|o-|PD/DfIy08T|ML{0bu;5(L2-)XL})^%(dBM)JKR*#Rc{#@@=&;o4_Q)iCV$H2K&5+4R};5cmTO1LzSQ=<_{i9S8U;/13A;9{35#5JwN!G_zvS`^YQJ;m~w/=/U=%Eeq)_0UpBegW2FZ`YG!X<PU2f-RRlI+Ya39/1L1ie+ypu-%9gP<g<9+9UKb{3j=olyh7(4=-+T&ZpS0u3i<gJ7S{+Zb{RX|0{QUe@Pzq+zxYl6a}p*3A=jxcX5teP4lDpV*9Y>^<N$UqaR=!$5CsMnz2fQe-4O=l6Z{A0`2z$L*!w=1C@uLu5)keu5exqKHy8~E@bM7y>+8u%1=+7FCJhq}+ATHsD*<Bj7=4xhYihhV5gk7S6XERfN%iCj9>2W-I{ozzzDXAK<epU/RS5M51mimO5AXmf|49)t3v/or4Dt){7y<(VG1m_s=Io_<=I}f`5fUaC0tXZF6zv5DG!WJ80UuO/$>4_|KM(Oh=@U{//PdS8CIIav4H5UTMhp%OHvG#Q{{#8a&<mmSf9dn~8}bSL/1DGFDFb8m9QN}Iz8CTUEdBf*B+uo/D99h{2`fkC^WEz12Ro;$0{%EK{5m3#fBDKdi}(by*e@Z*Xulgg03-Q~0^S>K/KS_;;@HRo2@BxpFYN{L2;|;@DFEXS^Zn@Y8MhhXM+@5x=IFea0|PY8FcS)fGa&)`vjH>3AM*O!2nj3U{_Nb^trnZj)MEwV@~a^`39|*}{KW3s3J@$4x70og-w*5}2Pae`-tqrZ!43<^z7F=H;0CLE58W8*0Mn-%A0o=K|Je-|A14VC/pOx}f%e}o^A+&Y{ygOY-V5~U7dJ<uA~}Cv#MSck6vf*b%;{zQ+9W0|+VSP+/gaRd/58fLWdRyy2NL;j@)-0b6$bg>I28Z(A2b{oEu<UJ<J_Qq{uj*z`4I9cC<wp>9OWAC4$SlQ0rBeSIQk6f@!#sHI6-fJ@QBtB%>#ZG^ZV}M{7vxrPS67iCk`Pnz~t&296cVv4-)89/R)~ut>%=PV*8xZ/}8uC<Owz@%<iDxD;<Ce>9wCA^ySh=y8->6&F1*`2^2{%_eswDBMa6A<n<d-DkU<h=jzlk2-^qD*5o;oo$miN9cDRyL*}61(Fy9#EdKZ/h{r<f5AZkG%|+VN0_L&c#x2_|/u72h/^+k}71kaZ&+k_;wEiPN8Yr+;-#Z8#+V;i{vh*Y!`VS0SEGOMRy$ch8MnWMqO5g7T2-ooK4kzp^A`9m()%W-CCg$hr!QB|*a|j#7Bs%!^ApRuV^wtUyy5QsHDiJRLHU;mm@9n&}Y)/wV/{L4zANcXjFBKy4As/OP-+wbdwB6J293a3h-~|T_)ZGi=59j~c6Cv)f0p}qVTE>$e&M^i33F#O2{Q}iWy8YeYAM5>|IUqIK_2<&jhE*2eE$$UI5h5xKGU@{#<*`X0{`2hm@A3$Ry~_APB8h+2FcSG7Br_EX_XS;O8xHgc`zOcfE&vZC-1yM)7~6!|3F/0Y@E#4@HZJb#^4bCQDG3nOKjS&s3-k=BPzm260O`@p;Qx=KFW%1%6$t+b@-+$pCgvsW2L0$+A>N@2Xyg|h))g5I6z~uP@b=r#Cc{JE`5*)F!|s{>^~WO95Dr8B{p;Yf$rc+ZAMY0TLirN+3iKTo;M/p@G<bjV{qq&z(9p!sC*}eAhBj/k-o-op16W2B@bCY}%6ZU#/X&W!*429~00XfP6Z;LE6CLTu+Scy$BSBy6zuNf(y*3gvh9l-X<ep>d06*;8^X%kiO9<Q7!T}KVf+i6B>%@&U<lu;1x)1N<zT@xW0@&@=JjNRq6!vExH$Q)S7X+*jOD&x;-swQa2@y2#@X7r|Ro&vk9u4(U-#+0W^~f6E3PUG2`zgFR"
"TeKJgvk40y2sz};>+Rnc5EVlo|113X;oZV%BH7vfA^0QJ(-6lP@ZSyT{}T)Q7k~P7=+75NOf</E+AH7;)d1cP{`l)E@&HK%`3~0R>giBb<K;g!6!GcX/rZt99QOVt82RlI4G/M#jvgoA#mU;V2JHU~>)K=c`uq*|-~lh|@FL_t5!oj1Dh(w7Xt*7LBF6eGp2Y;j-Np#_M/7G(()sWD@%;|p)Bv*f6%PeICFu_My!pl$F5cn+B`y&Y3JM;`_zK+mCEhR)C&BQ)3gYkz6$<0A6Y}Wo^1o*};S-BT01p7<&bI^QqUP2<=<YIn<*lrQ`QiWqPuCdH5YzAJrn<n)#%dDR_vix-3@HsEfg#`~>D!n@!xl3A)&uF+yZ+k)_w7ao2P5vh_YN8<2j%7t-TdMK!yWVz9P$7T1>UGpH|q8vB0C{}9P}y!0uuBLAxJhl2Grf+BH;<0@&_6d10ggHuPiGFC=K2`1=yP*84Ljg>-Cjj=k<m24m!2<)(sf$`{To|><0~g-`NKa-1h;<_z*Jv8z<>^)*j~$<=RhSEdfFY0+bp!Qa0o!@bRr37vbd!!Snk9@CEA*87TW6NHXi>^}fr$87DCmKK}9)^~D|D0v;06f9^/JCo>MyV)6Jy5Z19S76`>-MA$n8ChwOqK;~M|zpTdd{^;>oLChdaDufRcKLXY8@B8NVf&2{k=iik({G_n6{|GS7<o_gF5}^$i6bd8h5eU21AKw5N`Vr$A&k`Hs2jo~1W(gJh%@+g!+7c7eBh=Q~_aF7(yWkD!65S*I|Nar`Fqv$p0n8lp8XMH15(x$t<Ops+JLUmuFZAyaH4g9gA~w4#_#ZYd672N*f&BLlCkYA({pHc-3^MHM-s;x!Ap`L0{0Ry9<knYi$qwiVAn3Z(*9Q&l5X1Kq68/_aMhJi1^2i73UP!t73lIntxbyi2F-i6g2kZb44&>je9~0-^9qr!({w3xexd`F@8Q<E~^8WMm9xK4w6Y<O1A`0LR;OJviCI;je!u1*L3NQ2*BnTHK9^oD91|Zrf-zV-^3Gdw@DmT~t9sMxpB`Nn4HU{(fGP(Zo`Pm&H!5bj;{{0vO7Uc%&$r1q@5()1eC-wgNAAEuO$SM911swSV^!)n_4!7l8nE@=JAms)MJo+//@Z{m^AI}3S2kW<+CmAd7R1(SC93|-`@b4cd00a/r{zNNg4h#I;e-Zi=HbOCDY~KVK{5a(h=</iP7~TQfNhu67J@B_76!OBs0YU%nYT*GF;LL;mOCrV{LkLjuF8*KDMiE~3E&3*72K@T@4#N}{CGHdU^vm}IG*$r^5DW>r2MG!C|K9O`C}KI~*83gB7YXM%3EVR70UaR/A=8=E{RhDL$q4-74g3HH6&wl6OZxB_9bGB`F$X;HAPd/g4np7f3%hlW6cm3G0wW6!1vKyH1Q#y)3_KF{0eu5{Uj`NPP|6fc`RWb%3k@m!HQ4Y2Jni!M=*n9-;I+avbOWCEy$jz|`QG<+JL}<M{`lAYDCpc3z&F(Y@&D`o1ku^#VB~+3=+a;j69wq%CI&g|!|W&-<JFT*>nV_byDja)OB~StARh88>fVV${R/{VA`MsbF$)#m<J6uZSpnkW&&uEn8SBmVI_}~+JL&Hu`wY+u7aSh;A|CeF<n4Y_0!R|=AtS=C-THszD%vh2BJl(H@fINF1{n$&`0Weu_TDD+>d103<@9V}GXeSg^za;q59Zzs4(&nL<otqkwjbvD@E/8q9u>N|L-_dm69o1r6y@=i-5JRw<I/sI6fN66%IwzHzVZkA3CR2P`rbW1&L9as1Qr1lDfAE!2Sp$Z@4D0v-_R8lf7<-0JNFIwBH+m!>Z*+^4/l0Xw-W*v;oOC13KTEp/`/pq5%mxf)%zJHEBq%W4gUca{oLin2N4J@uk%m{8u/WnI{f7d;{lkD`}^-a0~!j%4dh)B0S6W3@C4idB^fX2(Ge=G4BH+e4dp*f#T4Bg2PNOQ(jwyEA{7G4f9wGL3;B)*4dd4Q%^dIa{NEAY>s}qs@GQF2%IpO62;+b2"
"DHRzY^W^jeJ>Iqa^ZF$%yz=myA{Pzl9N6RH=LMcl@aX~h8xceL0Wrhy)e;<A)Ce^f0Noz(uHp2^=gyNh`~BRh-URUMxDw+GDAEW#Cx13{74+-~w;qTsEn`XIxbzta{OJD><sFb{tIX=AEfFxv5hEz{+VVjm_c6-U;pde{<IHR~<mbRN<Pd0F;j3&K|1BM}U;d674GRR^2HMf}JnY~07UAFn2lEo/`L*qTGy@k14*V7C<MCQo_4wWP!ZQFp<lRFE_zv3_<sGdU5|QNL;^lTo9SY^h/sW~z/_>acC>DoP94Z>TZVl!J0}Sn7-3<G<HTF/L8ZIE$1`9A10`nW;4gL=EFCQDB)Aa<8ECAvl<LaU&2RIWB4*4$&-wHVr=mU2(-VF=5*8l>703!M6&F}CU5A@~*%hd54{QCvy5dp5(fdS;H_~-@(1ne6%%JUEh#R3uzCk`bq(-2b$>B>>Mz2|{CA#K/~DDWUN<<i!F5een$0<EU@G~n/<5Y!1X@5S-v3GwO&1/qvyN*DwK(C-)y7Sk2G777(<;^%u%A=$fF_vt9@;@nM2;;i;42=sk7C-W8283zpy7xD$&9ymRJ=-@;P-{/yV6!-i1+zJi@2L}EC^6NC>{SX87`R(cT*dpWn`1}C-4h7u&9P}Fp@Ga#B+4Z{b)eQOD!wNU/4I1;i0QLjq2OsMZN6Wn*&g|sPVe/eXDZ@~W>k#^2-{2w|gp2F&1Nz}D/{W&+!yGe05YYv;i~|npFd4>+;n_`(*7VcYg8b-6I0RTC6%73=>)thE>^x#+wC~i/$T0r}9xm70=KFq84NPS87!LbTD-9R*IVmkn_kZGOBIW<2KnLs$-d*|n<kEsy2=uB|;S-Qj=GvJ#@$}=98%y04_Z2J<5Dpvx85Il!+z8+lAp0Nq<mz%EzyspP|JNrQ^Xbp!>C<IB79<$WAT1Ku-xdcB-ysM+6ww%oLD)I|sLuQAB<z+3LpeDe^A+wJ8Gi*O/1$dODbO;u@C_2R)*v1X$O7oD7z_jb;K`CP2IS)kU=O4Q;q8P}>-v#JF3Q~L#V^ti+#=q/8}~3&;mD6o5&7Rq=nprb`RF7BauPtuz6b(Q68j-12;k{1nDX(<8a+4}ydCzH(8%qRSpgytCF0WT_(8@HwmuC<<I;)$fdnZU8v>`zCjbyW1oSWk_1pI5AONkx3/@6B<BVE5!2YDUTWn)T5P|N&y%x}uCGh*y-w+TJUk(80+#fRSDe>s`;tm%xBI)<fCi@5#$KdjpHqzDz/<8*82Kv^un)4Oq+2HF3=fZYg4FCfo@AnZI/0zlD2k{a7/r{sD`q&cZ=_f$W=<D%6!ovLN3>Ss+*47aCBi/4)0T2Y{EAkZe*ZBO|5AP%q0T34r3+Md<vgH5b=<x+x@$w2L;P_`W;nrtE_x%I*3HJW%0Q%tz3<8z~3poSq<J*K;>f>)IIXMD;IqJ{$@fjWN`Y|g1`T-/K`t1DU4FKN$3</hX+Vm0D1~%~>0^JN7-U9Xx9NFsy{q-go6X-j`/281#=<^p``|ukJ=/)vr^8O=@@c;es+ZhiK)$ZQ@8Rs>p=(#~z_wN_{3J4kO3>v&TD--kT=-q&H&<bSvEjH<{fkGDWL-Pc{0|g)p0u%>g67~l1_XiB#w/GWa#vLQ~T>FX!6yEs!3JB<z3<Qo358EISS^N+d4DBcU{^{QsB8+dtF3~s_f$g&PEbAsOTRZCh8Wji/-4sF<-z1Ck#2X;68Xi3$Kkn(v7x}MTAQT=>01OTRF$6x~Cpi-N7dHY@`YRU`v*hIsMGFM}s`*9y1Q#g>1sezvIuiFP(i53~1OX!b#~f%=5Dho%=--$)Dib9i%HH|e6azCd{2X4n@B6/hffnf$GV%Q}uTe+>/sx>A3di{W9V^H-!|4&)6A&BCJo($KQZMwj_btcY1ol!61n%J(@dW4-{Ce+L@dgPN/O^xb8#V3by#*l>`3nTc;17yR{t^KiXY0`5_xA<02KIjh8y5ZJ-!=Nk)hy8d;o!7t2l)ln-}V_X`y3hi1qUbt`RM5O"
"6yE3&4(;lO=ihie=/3KF{(;_q9|/Zw3I+At5ZnvpOzQn83hCbN_2Ta$6c6>M<o}Ky^uRChC(_aX_!t8i_V@n{3ke}85f9)QCG-pbX&wU99SI5W0}uBX2-p(+2lx5kBHHQe`s&FQ=(A=y*>/M4APl(!+U4VhCO9gE)ckP-_89}*9#T5dqpLat{/|W4BNIRM{vb993iUm%=Cphu2+/EF`Xr(kuqyNOk=B|1^5zo&/=6qy_bKxV#stv7_W$YG&;qI*5d#h2^MB7=HW9Vc#~dKz_uvT)#u5kM3M>BL#Um6u0`k-$_1yl>vH{i0(DM4>L+jiUBn#gV5c}~G@3dI@j{gGCvnulv*dOWR2R1qI^8Y9q+Ymw)_W</|X7CyI>d;^z;AIo*8Xzp_5+EAs`|`{t0QLFw{Nn5^;==&`D)9i|&*2az/Pn&uBiRq+4%YrE$`Kw7=J9Y~9|Hgv6A%ds2Gt_;-R(T#-uMFm)7udG2{IBP5f9Ww-w@Ur>K|K8^/PUDI3ukI-T@&5=fbBpXDSLR(G4ZJK<l9(#w8Fhtp+85Hvj|</|cX85gqO2`|$iG>e{$e3=qT`#}7vI><t%O*bfvR;NpcS|Nivs;>$Nj_7N5/!2;I7=hBOM(&@#-3EwK})$R%1$Kdy3IwHmc`2p(c_WlS#3>2a`*EK-Z<kN5x0TbQw)EY424DS8-)hQ_V$0vb0AL9c08tn@t`UM&h3iS/`*e=fA=m<_ZGuinLBj(%eBkT8=`6v`j5C#bsMt{W-0~Puc%HaF%3+UnW{09x=N)sL(>;&G664WCf90MLF%rxd6!vh2LD)sZnGHbBU-O3(55)c~#@DKA9(C+vW$v+3^`~w(U1oig/@BiiqzCi86F-SU1#KyZt6-WwYGr}6xD(OS!;_Glsw))o1%je5Q+V)mkA8uku@4fj+BKSt&Mf}$@3/!tiH}MnDCmW{p&>z>hGy#F|@azux>jr63t^hgy1MK@XF%J&c/PC;}w&$Ax8GQTJQAkWoCkO)c5epvG=+bIx5AALL2m%EH0JZq/|N9~zHR<QvZx{~5$TBS7D/oeIGz))tI5xEN9Vpt|%q;WzFD^L8DEuS!|LX}$<k#Lz{5iS<8Z%}CX6fv0->}5r3a1RQAp#&+8V4T{0vj1iEY=_gktQ(r>;Wf0$GOeQ5>(DazWW-^^$zal/OGf7@EC#m6zV`C9ZLTl>Cu5+-{2A%*7MOP6c!x#CISBw>i1hs3;m}O_bc#!{_y-M;n;fr3H;%$3K|I(6%+Xq6GIZ{9s=Ud@#Pl!9q;6-{}%uS8x8mV93KhP3Jdk*6$}0Z{`CkC<JX)%67})^>-3X92;QUu;P1E(/tmM>);4<71uPaH`l9WD48A56Cj1WO58gZ/0}LGi8QlT^=h2{44hG*U=H;sYAl&c55&#1S;qiP8G8*v@1Mn6C;R8Hl`uQRk6z3k#2k#XT=I@i8)Cltf_uu/v$>eGp6#xn$)G!FqG5%74(%|0>kIVt|>#jaoJnIlV7VaBHui47z^FQAUA=H)7;/|`AsQ2{T/_(j$650#y_6HO{!^;A=yyEx%5CsVz/o;z*;_rer4hs;f`t<gR*dyH/)Zg*/NA(!$=c/1R<PDNiMg8C(^!oVt`Tzj^;^1o_1>C$F4c!3`5#/$P2lez0IR_372@VYP{R8$64BzkV<>&EpD(MOrBmDaV84v3I;`nw|+3NcZ@bVSZ-Vq!a5)L8y73m7y#}Ka%*(%)H8|M%3@)Ql*`UWQrE%^}S``{D^AnW5Q%nkVf=ip5_)b-^4+9nc9z7X{I9TVO9Gc=P18rkRmwh/LH>(HQc_#8(-ffU8>)+Oc%>+G9c!3q7q^8qsk^ncB7vMR&8Fw6(I*BLY_)Xgj4`T^qlDBB>D^ztzxviS441lJiE@h%S2`}_sn!{8GN@&VQv#{2Sbve6a+*!BGEBIob<><m7I|Ml}L<Lr>O0{`*)vi|cK(cZO5/(zT/JTlWA4fY|W=NguPA>yw5CKoB)01NHm;qH`S*AN|*Fe=Wv@goK4J}eix"
"xFjYV9t{{KBJmt0^ZN+t$^gyg|32aB@+2P#LI>/N{|h!3^TP8uA5H&65*7*_<Mcze6DZx-6ygWf7zhYA800DH1S~cC_a*J%9pLB$-Uti|1IqN}@7pgR_1`PtmI)XZ/qL^;*DJ;;@d+Ui2m|l}3=4@F$@}|0_V)G+91H0H2IL0m_5;Pw$Pv=7Jxw2fMXufjMhEw}<tA28(Bl#aCI|`RFc264-~0&uI`H<P85$(=+~)Qb*wpjNG3E{%<Kc`N5d$E}#qkIK2K^i%{MQ8u-}~_08x0!gBkoV(0yoz@@($M#0>F_E*!i2q3``RH$I>w0A|V$6F9s+L!{7Pg69f+|5atLGf5kCjE3WpZ>kWx<KMOSL=/O6sC=#(et*J/kGZqjD4A}wt;^$OdJmy!d9oiP=2mKK66Xo&+_VU^q4h0e5(7+vm)f5o_CCmB)75=&EAl={5Bp43r<iTK41R>tP{MO&>2KwY55gpp`^b7Un-31y9@%/oD{ORh}5DORq93TDz_w^PB|LpY)4%Qj@6zAwkI|KF+3/Xci>KkQP/0@LcULF`3/@UGF1V^^<FOLBj>/!#G4&=#XGzvEc)Z!it{wESA8yV{Y_vsMt9q~)&_zN`<0IE+kAttfv;Np!C@)YA3MdJgOf9)6q2omng=N(*b_#z<C`YR*wGE+<{Nx0SZtsM%~cm*U7M(`Bn)BPUJJ{Sxv@8$~!xEJ/$9xhZn`rN;d(CHyHDCqUn>g;vC0b91u=;Qif+w~1EJufa3zxDp|/pFBf`Yrt@5&H`f5g`ls{r2+c+J7E(`}>*A!~X#N^aB(c9TW-&917nZ_!{^483*>H3iKWd93uSl2@W;I3JCZR{Tll3/tbyz>f}c|<=Z5Ju/&8{^92;9*zp4s{2A*A7VhQI0`A}V{PNum2Jij$1veq}5AN^@+ZGb~JPrc@A}0$1{`nKc`916=)+G1L69EAS7Y6VU%<`iW4Da&}{PY13=/vu_A=M!P5)k4J!TagW<kh1y8w~E|CiM/M+W)k#^WOB&>$-PVAN>NW5RRjP%jRHH+sF@!wh!9|+Ai+^1_QqB7AfsaA/q@Q7d^)xNB>H!Lm>0G02}4)Kmh{KBJ~pb$Vjl%_xn=Zao;eu>*Z&O<S2M(;k&JA_TbG8N9x+z`Q7vH=+jy=6S)>FC/k}+HuDhw95L|xBHHK%01V6P{;Zn`YVp>!*xUR32EITOXBYbA7TXx{*YPdr`1=L2{QCUr74iZGMjrqR=E8(4%;lW+Lj4*46#m-b*Bs`~2i&{;4IT&9B0<eY9=dDiVF<TP`D)uQ;oMYI4F4f5HWmZ*9TU+xsw)C1=*eF%^d9xpFW<ekBizgm69DoHD<EYM&k-l<_5vd+5E/P/@ahc@5h&aZUo_YWCkiqc/K~E/(H-wGG#n%$H~8x2J2cnV7y$YB4)5t6u;!5lA2%iq-TBN81|Ht/8uu+Qf7BieBKGVeG2sE{0>Y!{GZX{@>BxmLF8v`l{}S6U9{o)sDkvZi(-$4%*9z_$6$}jA78)uA+9cFC1OO8Gu@(Xr;lzqv8Uzp)0PsNm4gUWfC-xFT(hwuu@)!Ol^Z5e|#PjAI/UE1e0{qS3_zi(41r!41@Ae1){QV6T{{8VR=I)11Ehp/y<K&Dv1QH4a8v*R{4uA1d-2~_RCKUk{@Bk6`-UAN_@(L9H5e+ll>&%Q}3lr}K111s)2K@m23K9MI_7wjV3Ecn48tM<2%/W(Fxa0E=3<a_j@#o&/3lsMd<mjJI/|Q@D%MG+0y%X^>0OkzS6x!e(2n`;&_wz9yPaqN#A_Nlm>8y~5(*XSOz!)<u<bEk+3i/pwuLuvC-v$T}{PX({{u#gL+Tl0vAp{l*4%-LsoEARs@DKYT0~7*2Dc~jaA_NEn9SQyA*!-^_<`A1q6Z#YL^&bZ77a$WF^8D@b_wXAf&bvY+5!x6K>+YL`0s!qIB1`Q9^!DWZ^$W7@**Aes*W&yC9Puj*`VqkX6(1Nh2Kp)X4eApu^&AZF{|g-NEb{f!AAt&(A|)Rn@$Cs1Apac*"
"`S}Ol=HH7`=iE(I@eS_t<jHA#2PO^-<OMl<6dVZU4D|T/|Kc0&>!G_/Nhb=<HVfq8*7*tN8u8%QF$4>#+z$-#$p&ECavVh-yaVSG5v3o555G_KORn)V^5OII77_-+GWYHU@f!my;<N%MM&;iYEYR}F<_4`QLaH4H66XpI75o#&53V<#f8PBvEW-{j4f+7z_#pw0Y8ww74dLMx8V~IM@c!!k4GHod1*H3d1_}ZA2KnLM9t##3_5c18`S;zl|K{gJ6Yb#X+zBA|2<@@{{rCV1/sNXI+t=gG0ss{c=@U9^A@vj#DG~|v^8*3~3LPFQzXJaD59Jcl>+`Zj2p}Zq1Kd6+M>nJu1o8#hAm0i904wYns_7FTBkJ@fBkF%f_bd+Wx7FSL3`Zpt4Rqbm=d*%*2F1eL$mG!Hv>H(VF3z{RgG3Ei#_tT*E&wzM-`@)G<mHr}@BADYI}-T!/tI=v#SIPL+!O8t=(jgT;o5#8+Ykcc3-s/^B;3pS=bDN-f7jhC1qtu{FB2jixd/gU`zi$W_T}Rc&/tn|9S{fV+Xy8k8Y&#sCG+3$9s&&I@*wNn<<|pi4*MeU2JsLS27ml(2MyH-4Cwj+0RRy8>F%6C-Xr-Q)Cvs;%MlU!7xT&{7Y+=&{OuJEBh(K01oRQ`_T&EN2=$L1*%0XJw&)7};`Mb{=i!7_3j^sC=X*|x9p~%TwhTNBMk@u`pyjju*&L1$6iXKQ%Hj_93k0^x*Zs/B=D1=B4CV+72{Gy9=iG~&;^{7W&L+_$)-LHF(<YTV;V5fCfe97~-3#BJ^zzX}1Nw>E;nssm3HGH04%Z;0EwU5/@kO%2NSP/@EU#UueP@;P+$`@GEb0Xb_749R8o}CcN-Es-E=+$IDiaMOMc<*^`VQdmanJMF2h{ubM>DIbGl9juPvIBwB0Ayk4g<)^z7Ev+`t%(4v(OXo{LDNuA@KLs1%Iw/`vko7=#|AQ/Na#2#vuX*0S($&%Ht*CNADvD0n83T_t*rN#~L~5P9V-0`R&&5{4g5*#+chN&hO&%$_^y/{xum4)8-1XCkOlK0>owxy7ABK>&kB_5c3V<3oA7xCPsl30=K^(>1|zIA0rCtCI9jK0kab1^AF9~@e%e42hjc$h4A/y+Yj6O^$FA53/p~c+vDZ$&<ocm84}#@>dbC7;`C}C7z+R80}k!rF5wLRIR`}sKord)4xW3M(BMD)d/E|N{tNX8E(`YNFH96e+Xu}y4L<OjNoERvQq4#MGx19ZuKf/H^X3XC2__A{{TU$90q+4LD-FXJ0~8Ik12j7n<KcQnKq}e{>dR*{+ValT|K8}_;TbK765`DZs^s#Y93>Ey-9i=3)87ZxBNZX|/RX^a-OwoQBmgESBKR)z_cHnF1mE<i0RZF6+h~FB$tv#//q>W;`{DEg^6uv$wHXEv3F|HQ/QRC*93T4s2Dt$I^dp`Q-&wyB{DD#x7SqZl<;M$Z<>(c3+^81c=nA(exCki<_xkhKs~Z3wLJtlw@A&l)*%/a-)!Y0iAo9`W/3u{CKL8&t-|h48EfdBDE2ZD5==-#apCpthT%va;Kc+Yyq#Dkd0iZOceJBDV^r1kZv8Jz~R-%2Si<nfq=7ogw&ZHlwj3m#Pqo5C/Or>DsH!1|Ej-<%$x+S|LO(YYfuOVxt;qjpE>IaGKfvwLOiy`_NX(I@tr;)g~B&uSmu_y(lZmM)6L=*nH%a|)A&!v$K;{~{HmZi)gqa_QeFDoW2T^==-YbPxxT&6xFRH)e@`KCmh#v-Ahf}<d652|z<T_Qc4V4#K^HX_ZaODuCIY8`l@ZYQmzJuFC_6QnsIMjd/g7@$L!Bp`7nohv_~E2Kv$QzWON-j+5evmp#3uO5P$*(CLlG8~{3)Si|n`Kvpjvn91DZ=9wr1tRR6EvSm54x-Z~DkyfA11e0Y8yb+FrX_bHTAPZa4j^-/(Ih<18zH0<vZnK<ZzwjVlNewc<p`f+9/##/*^&7t&!^v+v84|jN0j5JEhE{WdZx9crK(IQyCX*`@u6UyMVeSB)u3IW"
">-_&{5gKI}6B%O~-5F&Wq8Wi2iWtxt3L6(0G8zmSNE&b#s~X%J!y54!N*hKQKN$lXU=vU+-Wb&xXB(j!Um2+w<ou0jWf~|NKpHU_KpNB<iW!0#>iUssU=f5XvKt#27#hYKq#3ywXc+(*2OH8EqZx4+S{jcT*%*l$i5cP=k{Nj#;`^&<f*MpBR~f>@-Wtsr2^j+%`52lQ>HP;32pP&5G#WS<dl+mQi5qhp%Ne2<=lwZqIT`92$QY*@(is=UI~f`pR2iul=KTq0ei@7zp&20<J{k%cCK@9e#u;1TdKobrdm7LgP#Fvv/2QiH9UBB1wiqKBnHt>1h#I~bW*PArLK#9CRvC^Md=Pjnni}LAD/h)_;{CU2>io27${0x*H5};0FB#(*#v3#lS{lU~r5ZOGUK}17g&Ff2cN#Yu#2AAZffzm+N*d<HYZ/at=KdjQC=eSg4jG0QF&ZTq#~AGzsTgq@+ZoIn+8N&&y&1z8Aq&w4*6uSp^y$GDDHOx^_d-d>F_QZXG5rM|14Tj#_T1z%3<mlt>idNx81l/_ffob}1Je5b^&%1il_yQwD-tpY#=V6%4$2bJ%VjVP6%hg9/UoVo_uCup)c^$t$^6s=nb#aY<Kx+J0p<+<!RQMRFVX10=Gu#EvBmfOG#Umf#upO$5bFXd;UPjH6$LpD8uu9H+y>=9I3X{-G3D;2_yOr;2O;p({;HP`@WmJa1P1Z+B@^G`2Mz@EQ#DKX=MjBs8yybI<Mu*d_Zj`d$T17#6^8Ha0{7bR`WWvR))YR;{<DSp=+dBB2rl{I6dw{I>@Qnx%G53i4c`JF$}TCf>j>WJBlFn&B;UWr-{mt8_qg5m`vJENG&1${CGg-M{X!BM)a<eF>gakS0^8_5CrbC;*5CRl)Ik8w*zey3uF~7E`~d>P{nIJl9_IlRE&<}p+bsbpZV;@$`sNm+HO1oT2l3}P>mFZ4s6z!Dwmjbx7wH%#2EG6h6xs3-Jou&r${Gde7Sg9|B-_B#0Z!rm+YZ|C8yEe);U0C3CnOR07W3u)+aTEV>-ljF{p$_>*&g%F@B#nb3oQ^l7`pKt4iX&=BQy2B^h8bbEF|/K3fAru3g`>S&Me/MECAOB;}V%/Hz4)/4(kLe84-U|@fq{#OS}U14ORLm5b*dn75M2+3kl!s{s/pFEBHj(`Nsdj^y~o3{u132;t!B&{@4r5=$dG7>G5Z9DJtX#>d|IFrqb*+=evwgOe`+58Mi{L(PH)pDgv&sNB}!i(A)ss7cR!R#ufzvH}N)G1w7OQ1`!W6zVp&n+%V1Y0M6SJUfM(GD+wDECB`uK3ojiC3K8zjCE8!P`Qzm4EA*iz3;vKo8yf*A0q*&`B)Z-M`5=Y07V-A)_-#EM&erY|>JEWm|L#BX)hhtZ%In0R|1DMz//7vWQ~n=~IqiqUTJP}m1ro^&`w-)|CGtk)8p(eN9&X(U>%N&U*$m4t6Ce_$zg)l;AI|JP8Vl0h^$AD/*C#k26eax111s9n8x;Fm{{H;I2+O6|8oCwp>%VAi`r5YVHSyRp5g7V0OE4zj-#+&p4)i1s5I6<8Au195>Qzm!G8sS8*4W0f@gBg{!=kW(*a/c^)&}>w&AtQ|*rU(~^E%`KzWchv-5n+Z1%L7mq4w4QS=GHMwf*@*<nP%MFx&g)2Fdyu{VE4H&>cxV7flQr!MGt8Bjh;E)FuD`_d3`&HQ`zo>DqaT>+4@bOco&$E/{+V^!MY@4g(7T$;{tA90nQL2H^!!_}&tyue$<-GZGIs`QaEK>H~pB1G709@Zej;Ko-Oy%-sqEn+)drM*KYQ;g)}j1OFfF=b^GJI28FN^ZeYq82<9*^xgL<`w7>z<KBe;)zdx$0sQ2F0=u/z;o5&&>iKz2p&Td)0K@OY=J1)fJpbz$1=G7B#R4rH<_nuxAQ2u7-_Pg)K05ix{3Z&``wJi=<s61L{OCsI@$97w00SiSCJV;A0@WGW05H$J<qlypD+l{7@AUW9^w{z$4IoL`4DSC*<q&g0B^nGD{2BfB2+ZN_5%a;>"
"0n|1LJ&w<=/jk^/7Vq^42sbVD4-Yu|`|b_%Ioi^~vhmm(+6Vtx5e)7aL(Jq@I4AHx_Rs9H_4_t8<jA5%@9piUVE#SjRSP*F`XzzYJ5K!/-1NuB1l%I=`myf(5-~&*6A$Ji4IvrA)b7{nF1B&%=iYvTB+Ane;pJLT<wL|U@8<%MH4z8r6#uaNAP4ykGXQKQ+RyvcB=dAg_VmQ~8(k#u_0xg$/MqX|5MdY={qeg7@<Ny!-4+7s0R8nbAsRHcpcy3d>o1Q*FW>r~)eGi75{(cfx$*qz1S~fU4dfmm+c-J`<L!xY)DIw9@xZ;t6EdRC!5;7q{14{-#NPrPv;UV20krxJ*RSL1AKMj1@%;;W1Yb5XVGZXW@BKc~Nj~oH#nas}_9*B8_x=Q|<PlCuFzqMVBH8!w2GT{VHV`%={2k&y(eoG;61T<XA<$RmAkZK4pV|Ks^$_Ls{tXisIR(_#/{6/I3/-C^nj-x8@(1;fHVhge%JbIQ8d(Ma00bBF1m)fyCkDh0/`jNy/yVlmI4lR&5an#sAq@cV(f0|>+sOcu0WALs^#;DWMM(x52*pJM6Ak_K^Gpjm`WE6N/r|UD{SMn7yARaYFEcEG(W(T{`V+AdTq7;0+3Nfz/S#=n5)LBk){G3~/R65e-}V/e=I}^#3%KCv90n2P`12Iz`0VTU@b~<g>i>Eh5%2g8-qZR0CgR50G|n;Cvzzby2J{N$8sJLGpfc#{&^X}{<OM@k+8hS/Fj^Bo<QQXl94sdXvj`Ft6${k~_VDY{!Nv#*0>ODO0y_uJBPj3zECTBh2;ra@miZ$J2h|D^)B5lb$@0+Q1`qH9=fAv9K<$$d{`3IW>8*2FJ_R2c<MW(a+a5zV4-xtT4C2dB-51sl9DmIzSLz$-GBKY567i0y0WmuT9OE;Q{01EV%`6242F=U62lV^~0FlEB=ot@77t1kQ#RyWSe8~3q4=56E(kt`/Dlidl-Udd)PUTqJ-QvyvZsEWCR95s4#>2P=OEseozf#<a<KjCeLE!S%LF_{d%kV840QV!><+Ut1/3N0gU9-~jwD/|!ZbJHtHwyvV_Zup#Aa0lajxqWW5C/16e+`pW5Xc7H;nfEgKo9TvuqyQ=5mYDGLeu`;^NbAw#{U!>*%R6Q9tA_fKpHOt=f9LN{TS11<kyfaASw9C(-^)*A10yD=@vOe0v8cC4kIbI_XX5H0Sf}+4SxbE0v+v12o@{179A`Y4f50F/u8Y`Jt)QJ((~^_{_NSy!UN^Q_8HR7/vUc|+%e_k{U`S15DOL!Hofub7&Qs*6ClS97Z@G_HTNF&7A5l^@A>;x;`VH;t-KTC1s^3O7UZV|`4SB8^5fwWLICIl)g1aO@zxp}#wrjZ+3G0l;^*0DKL{~eFeL{W@i5ZS*UT9H3^)7O+UM^9DD(3W/E>>#7%KDO!Q>a44e;K|=NEQjBG=8n=IM<I@zpvK1K/}mtL*wD9Ox+(=lahE-`(Fj{qi8<`uY^y_4fP@A*JI$;/Vi#_4EDNW$Wk3Dd~Yj2jk`l@8KTo_VWx46_@5U4H5zh0<@bNHY6G5wKM*v3i31D9^54j+z2ub7zpMkB@P_z7ce03-whY!`261r%K+v4;_P<Y-}BBL3*_V)2*6qP$Oi4w2M-$*/2#V16znJc=m2bM%<I(ZJMq%R5>l1R;~9wZBkJJ~v|$A_MJEvr_6Zyy-tR5Y6B8Xj8q>kU/q~|X%iSCR@73W87|=P(E8_^W)jI(Vz|1KF5f*T~E/lXrGBW4$>jrE+yz;a3fhi%&)h!sxE+DNSzr_Ii5vefFv<1lWEWao1;v<w5u-P0c``!B{@i/8~yZ}QK69FRArv&%s{3U+Uy%hop-A)Wj)wbK$MB70H2KMiy)DF@E@zvto9HtE)@c|%2=-gvnU*EDW2O-DH90w*I<_4R;H8~V6#i$hPxAgZ8`2G^u*+{Td)/s=v5Bm(q=_Q_9FiRaRLO<r+9YM=+>/8g!69)Cq*7W<d0p#%M3eot!=DvYT_Zd&~9}o+H9IV^g2U#Bj/<l^}"
"=kmHe6Z#KB<=G&W+aU5UA=0iF6!Yo#Bozk$FaPHC9K`(O4(OBY076gV;mnC>G{@<*$p#4>D&OSr4cz_T<BOF{K<tF_4m=zN$qMKABi8jN_2%f+&YSf+=f;dp$D5HF#~mu|*DF#t^aR)3T_Pvp;mtfJ*zLsVJnHiJ(#jR_0ImSRKOF-7&Bf-`+1=In@ec1N0$b(@Pz)d&I@Vr2{~X%!{uJFA2nPNHB;(Q@J62cm&&91ZJM/BC0i<QM1d#dGF)9Tf^a1DsDk+tpIpF*e7%s#yLF72-y{Gr&3G(zOJ{ctaLH^;<2q(w<UZN17BDd#V^Dcws7<It6)&BSsx$Jc$HzDCR1iu#kD/pR|#r62>K7AeXCJyY>F4Pe4>a|!<*5~d577Qc={0QIg1n4~!)CwaW|0v@4>gZ)o{{Om8)g1c{2Mp{(00P408RPUg-zqcfKqfr^^7``yuL2;u93@ucCH5f!5E1hO;h;M9=nq#d)(s^Avm6xZ-s}F/^yNqz)$tM>^-eG&8SS+0/{;Bu*ZSKI/Q0x_>d15rDL&W!@CWkUZ}A%}|05S05%Ub>J1/CZ%{3&@+ZfXxp1R}32{c&@76daSAU6sPw7+^9Dk2-ZSN`q|I>K*uoZA8)QRF-X`PdD|z8cPf5E|}N2-0EhD%24gQ`G;@z^^W3;tQ%rwYM7=Q`8p_-MY3O=lqXHGCe*gBE`D3C6(A&Z2C#}3gWK{PYyOs)TBN}5ZL-vTJXC>74#*tEZe^7P5UVEAyovZtt{U;{T5d4Vd5f1#@pc7;xLEZ+{ex!#Goza<`S7t2QH/*w^92Q`tKDGu<6P*>+Nn%=L}y-57-/!7$>sP*cK<CE$}V/Q2gr83J(p$>cvqp8X5%l90nT_3I6vM2;3nO{y!+&4cqAm@$cBz2>gRex#0!(>c6X_-UIo/%e>Ltx5pGn8}<Lz$`tiJ3FI{79r)<K{0$oz_AmB8>ZEgf@88-T0m(8O`O+CO=/*ci`<=8B`OhNcMIZ0=-@p1&)GA5V`S#-m-3v|&=;{k-3i{U|-3t-p>GzRTQyt>!7bFHI<iwISDdHIlC&v/5_TCN%_xSEF>kTu6F#YZn92euv_y+GB{Q4p21|z%CxH$4d{~Yy5=rTrK9uVm>0~//REbzi1z5dx7@k%ie2jS4b0=k6M4F=${-xR#a^G(|6+vW;q7y|(E{R-m+{sa~D@*WlH8whzeC;ze;5F*(P%{K%88^G<z3k~=x7Xc=`tMC3k%Gvu5QVF*h0}dS+-U!/VDCipgEC1&Z04G4_9rE(}=KP=w1PfN{00=Fde=ObR<R(x&IO!Di0Ja4a<=|DM-8LZpSmD!J86wrx=mDaj%G3lX5zrX+$NLLO2/m{*3<I7B^&GoJ/@UC_2m2NU0w>wE6fRBP7XaVk>eVk_BK-X+=JP=UbmkBM1n|-FLG3ru9t#~hG$#VlKn>-T2M7Th;rK@^8rk/*;~G~`/Up^6yTl0f1uEnH@Uk8I0KGgGMhF<h9r(r>Mhyq/{oCv6M<IX/1r|610RIfV2NLb~*v{h1>&1m68R6&mJ}M#z(();%`~m+178rlm``Z/L0`$m6MFd0u%;kp}7ziKp3_NG{-V`4O@Am4_CGi/c-|6x2_Z~6@{`Cd!&%o&daP{0V2-=>DGWF`f;uWZB^as8oDo;MH<QR`{Z6+}g7U%y267umA>EVoF7$E}/5&/teCZi7WE}JAFGRW7+7y@he@g<wYL%bO14;_gE`$HV-92o7w$lv|}63HI{<GG0*(D4KK@fGdbNaF+H!R`(7$VHgJ{pIEV;LLAR+5Z+8`U0/n_w_IB4IwQS6d(bO5&QfP>Dp&E{5=rj>*h/H@75Lv-6{$m4(A%*/!pJX>>VYF6YJ{!_b<ce6ZQ5S&FS$1^%C/j-uL;*Gc*1pfdcyZ@fScM3b*QH`|&LQ#oYuK&I$nzEC$mKECc%N(mMD3_457!3Ht*i@Duv~-2)a(4+i;**z4)<{Sw_52{j4X|LN=3<JzM{{~q}Y;Nx>T6bug0w)ZU!>+O=m4EXih"
"Ko{>v(+MCb5kSQV))mmM@lpPp;l$6eHOKb(At$mC*X&Ry_yskTzvzU@066yp-!bm{FxTrs_Cq8K>K(kBG3NILxY_6a>(iV!%^4ZX{0uhP4/1l#E3+H;(DJuE_wwBn$@~H=+5#v6Cg;rW+9c~08;7*k<n3c3^$OPV@H*D*1U)O&*azkO>hXvb&nzlP&;0T{+)@z)2qG9WIV;H0-n>D{WA_fmIo=W83J6@e+5tw<PZ{#w@c|+u!56/Aw*mka8le9mC-1w!(+lR&sp6U|Py-qh6i)S{^7}x@&A/p++BWgQC-(C$)ZIdGn$64T8Y@<o<Sb_g5D;R@^g!1OAp+)J<V~qPDe4a1-BbIbxDi1p(/YAU/_V/T_88wQ`Xw^l8Lc8)6&Ck9Gba<P2m<reh-A3SmiadB@9YCC{QdqIF$)*m7f=d=McCKuQPCCG_$49a4$bQ23-tBbAY@MYApY$fJjJ~8%LMuRY%LE08TVxt2NuQ_%LDBw(f;oD7FpKjB^K)l2/L2^(L4MX5A-Q64*Mzh^xNVLLi76/GS}+|!@A;c4!Z8#6_GQ@&ic(J#3wB<R`K4{`L6gN=Jvo/<Ro%a^dlJW_Y_7h9ohfwzvZ|gu_Eyx0kuCfFYd>-;^r$@&KT>Cqs&1r{`Vv/H|`(Z-w@`$<^6L$3B=N!H31#tDBJ(0_Zd/3^YZK|<pQOZ(tqeG^ZOzh6X@a1A(P<3;p2~#H45JX>dh!>6z<d44y!l$5hwWr)7t=<BJJiM3=yC#@(Kd~3k2pA73cZN3iJo^#|``P-vsjS7E3(*+5_(ZvL5R*Cd<cyCHeE}0QVQjE)6Ui7Ygu!y4Mrq=dhMHDe=U<_XjX85f458AP4W{7Bu^t66x0)GUhoR{3A9PH|O0Y>H<L@%oE-Y0mV`k_YA`n6xjm=/{Nj7_3FRq66d@$/Q<k{F8{3G1Iz~XBM/)_<M3@}^YP&S6YC-e9~>66^8*zD-u5&oK`Q0-T*>d_1_m}E<H1/RyzZAD2oUS;/0*N9/w9rN_~_^R76St%)G_e(0R`;*2Qc5=0UrG+>9b`PBn0~&(Jb8knk=T$8Vl6`7WL#KI3gSb>gik^7B05-^4J#DB;cX$94q0/;U8yPLnZLm1SV!D{Sy20;MH;1+8rDR5W>/o03a8C{z(n=%KQ5w`n4zYA_MFfA<wM_^coh!`|tJe1SAV2`8r7i0UPq%#uXpi9qa)2=%4v84)PWH%/C--<wubu=/LK&HOn3}e;Kp@621Q#DjfkVDe@~4H48WOz<!Fy#wiNTH8k`F/rkz5_qE=sBJ2j-2kpJ^trSHCIUL5&!}i0Ywwz-q@8i+FRPYv3ELStoAs!khdhq<f/RX2QHv1heB>$@#^$8pq69niH*)ZTS@3o`n*Sz)a5F;DT_r;Bf1Kjtl2S~Ew9^;qK!eJmaLhPjs7v(_c9lX&r`ya0O/{^2y2MhczuM#vS*bd0~+JD%a!Q<uD*x3={W(GZ^4)g}o+&X^V0y9ugJy6^d3/GEU5)Sj$;*M*V3f3Ge9_=8V{=J0e7$WTd58eaz4/Fm06u=CF2JiG3DgFcI82Ab3w+$%O3/#O*>LI<i+/W4u59G=Fqx(1X`P(Z55e@DW4A8_A/S<WG0@ot}(-9o$^Z@tX8RNVJGU3F_3FpNx9X#j=WAFn1;RjErBq0Du)bIt_6;7ro</rh3T>aVm`2#TR7%3DK/PesaBAf+08UQNw4/}5E-0czR_Am6l`0vi}5%$#5-GTb<`U~~L3k4G25A+2B95@j2D/>wr$v6u8;MSf}De4*({Neo/{w)jgFZ1iv<=Grg<;j0_3HA%p1;4fr>g7d{3/!Ym9S-02V%V;S</W|21K{jU/wdZsC>*l/>F-Th=ebH%B-`Hy3Nu{b{t5<W02eFO`uzAR_~QT$9uD*J1uWg@2Kp8OzSs-@@E7X;$od5O-x2s0-r55l;{T9r+v`*Mc>j3L82=C2^D/FA4fWIm3hMhN6vxKa;IDRZxe^yB;qQcS`a~k>(fR8j{1Dm{3/QD*u}2mY-v091"
"2pY/C@*3R<1qAK(8s-A%5&9(U9PQb(@CM<&0SD=;CGivP/nW/~I~4vQ{TurI@7DzI$qoP|^VRM3C^sMY8viV`H@fEM>G5JW%^tz@0saCLD!lSH%>8@q7#9<S(e5JX5AfmD4cJBz4*A`-<`+sdFd`ey)88Q31`HF#F9-Fu/Rwtl*ToKh&gS$m3%lDc`}p>-AlKLLG&0<`ECdS9/_u2v{08|f5zy)W>jZ`t&jJ^a_UzRc7`px{;0o7T009U%WkxkByBq}j0Xgsq;SGJI5D4}T<+p+j+1VQlRs6{F{X@m|CiNa98YWBu5%SXH;OjPY!vyo`Dq-`<@Cz|9<>L<*$RZsnIm8/ZQ!g#=>;w8P+r&1{)516A2NCB05ja!Z_5BP0TLRBc7v$v2M>2yRUI8u&`7x<o5%)gg5CO~a=GbRHp$xGRo7}q(5+(=E@f`B#AsPS^`z2j1$PBu~*59<a`6k8+z}NZS9z0JM=2Ec_Wz`4J<KM09=ka$+5(WJE6V$@--51XF<GzO#nmr@&;r>Jj5DKt6<OQ%78So3_K5fy)I>l^}K4DHP!$6fE1SH$<5y2K{=K6d#F9Q51sUiG7Ip>ns9/w_0(%{S0Y8<`^>5xy@CqUjB&rt6xA@=icv=XrcM@N4sDQAD_Ei4Mo8XgruC%umyDK&xhyEz%W3-%H3I9BTEO9TJs0`5yc76268`wqyTM&a`%i8JZ~3&-%*2Q(Q2qG#(2{u>{q$lJOB4B7Jvo<Zm_-y0FU126;G<bI_}ndb@/8uI<d`0>327t;j~H2mWQyt3KZPp|$B%Htdi-45H`2vs38qbv3`%-zQK@+Qvk1|2&S0t*Z9@GlUL_w@x1P7*2_0n_m%>CAa&-n|1};FpXi<nSzc4<ViPEBM;E7Y0ZY9^W&};^CAoqM@80PQ5GrH7>RV-81yr8RF=TDLL`AOc_-<;2SA(j_CaCDdjvc^ff5eAOz(zE<mytN8`cK&f@_WDE#mU@T0N)FNhrk=BtZP>/7+PyCyIO5*sr+G|C+p&=s!z4#OVZE9Tw`Pd34S88JZU>;(Zh+sFayDZDBI`TI}F4F-8H63{=4*AC1h<%<f2)->~d(;l4@>auhAEb7DI;r)$1-X;y6H3CTq@6t@#$|fV{3--qW_#ep$(}5Z^=(TW4=KqXKtPqXu4EH4VAW/ns7zZ/y@81d@KOYS61jY>D_WjIJ-vhtC^cV&|7aj8U^f3en_ukbj`8Y2t3k%T`2lBY~2{K3~3NQT2@fq#f%Gn6ZAQKY7>+F6f1_EpWEp{lzC=asz9Q@`d)e`FE2}4<z@&x>@9_124<^fPr3ghPP5X~pzCD#`D_XX_)A{/5}H4pQw9YFRL-!v5/HyGUD>B5OqG55wOHVow+>cN*eJ_rixCD`K;*xcvy@g&MD+5FrRVJ-F1A_v37^F/6d>)LsNAvduW=de=d{_^(WBqaB=E>5Bf>J4i/1OX&8_Wu4M3-dN1{`=beLhSv41S;Vu;nGJj(eCQj_T;$M0p_3e9U~eN64&%FJ0aZ(<;Wt28eQiS(+~eu_#gZE_!;Wb*Cpvx(MJ*!3m6&lIM)@^0y+@$LmtlEG72mp5dgv/LM#0I%kU{UCi*tV!te6#B_iJh{Tl}n4*Y8G)*uQu>d8@16guis`|C%+1*R_^1=n%l^5iS!5/qqp5*|R&^ANE#KFHfI12`7y@bKsk=GBEr2oUu68Nl%q6*WL01NZIH*Rv)t4%hb|H6Eib1K$o-2j$c7^#(m6=WMNF/^`g!<-f~q(DnNa^zzxy;NFi!@A&B8I>5mJAnEHN%>uUe-wNH;Gs+kM9||fufdDx!+A1Up;oY82BKHJA_qz!B<HA/PtQ-Xa23/xY/o{2G1J=~!^62F<1_TTmO#0-tKK%j-1uXR&2JgrF9X$E;8vye&/T/F8*-%0YFw_G8*3n$W<iAD{7rZ+`@YVp-$37|+9_SgJJQ@D+C9ns_C+`^sLdY%Q(e&!sA;gI7^6LFd2RGnU@D21A@fj8M5FHHi&JHIO5yin16-9p%_ZPG-"
"(!BY{`RW-(`2-fa`|11h@/eGOu={^217=C13NXPW81xMU)%yzP{oU=s;fHx<9mq@q9`wZ}0re0zl_LWV>8%(k92XS#)wb&@{Lc~j82R8wC/8|h4EXCr/|2``_xlPb_y!gzCk)==4+rt_>%N7E3>T}q^e^uD6Ar@$/W8io^Sj*r6AT;WAo2_nG~=;M@*L^`7%2+h$;-Rj+ZD{>7wG-q5iZ&V`PeZS6EjW!0|@yL(dOqQ)))u)^GYn`+z~7A>*Qd4>Eul^8`/JM=hBN>|0S5><KA&k<<=q>7%JD<C4c`U/2an5MK<pJ{<g6J8yn^QBI6+M*A5f}2kQvt0qxlU^Zp/s_51Ps_7Ei_Q1$vB6aLv6-2eRU1}ily<;ewa-Tx5{CN%IU5BAXJ;tO3/^e6H88~*hK=i8D&%>Az#3F!O%{1fh;@zT)<>Bf6a@D%I;5-IZuAmr)=92MY!8{7Rw6b1Yy5WCVOH9g|s4+{Ml-0$$e8_5|4`y;^1=<w@V`0VT/6bS|P2ORz%<nWqZI12*j{^<ydL>{yn(DC=C`T6bt<MoAACITD%0~-6`+0Z8r1nu+@=/mo~vc=5qRt=R#0|~l{{`$$&Amh#*@ft((%jyg/3-lVv%NZRC%MAS7!UPW*^d9^x{Pi*4^6|Xa_T&%a6+Q^)2O/XC+29`sJI&z985<M44Icmp;lEv3<NZYQAk>+#Jv$N092N}~{S#9rQT`4dDmA_5V&elq{PgDm8|K0o%oG#U4&fEy%HAN`(E/)v%+m<mkMi/F4H@_r`O)Iv4J;U*<L9A`UM&>R8v-CC^8@eqpC7y$6W^!1<P5$)T>85x*0S;G>ai^@2LsURCk*87</$Wj#!9S9FBdFo;-!-jA|CeHQ9>2@4P_An+B5#|{4@x!3g_>B*y12JDb3IXL;*4Lfz223C<}oS0s/-X8|l&~F%|q2%}r({;<hy>0{iW&4MF%b94|Q^_#+e)3DOuJ=of`o&Hu3-#0$v_E+iH1p9<W)I40Z5C<|f}5bXRMyY9Q~ISdZmwH+kdLkk@8@eu3<-rNk`F(nI!S>U$^93A%KIMU01&X)}KIyI;!U0=KDwMRcLMlbcn9m}}t8SeGcWh>DaHr&loZth/k5fUW!0=n$lTR#Xx/yfNK_1(ET9Ty>}(&wUM$;+{82Ld!/5A#kR0H{F&-LNwZ73~R8D(ML=FbU_-MkX=n0ZAOF!S<@<&9llFDi+T<)Fvw-;_$Od@$O-AF(AhZ*s3-XBxdmzVemb-&kIO2eE;aG+C-7>k125(FV{WHE#f6N{J-6LIuzO|*!2q`B_aCzOeg2N0j~}ZBqRGX^8N$uKLpZC0Rq@6=JZ`B#oamW4zw}`<pX+N<iN&0^x/S#4e=N663Q3r3JOH>5h@2985c!>4FvQTPtgGU<-=v63O&mPb>O}i`#HP+=)7M^BpJXBD*wy;7wR|$x&+1l@&+Q};^t&L4*0J82_YKe_CNgt$M*BQ$ld_-2LA^g1qsUo6(0x+Q3LML=nJQ0#jW`h<NlgU!u=f!/Yju@xAOP%7Rv>NH#Y1Q(FF-60^t~zM+W8b74jPqKqF8q(/eV1B@@=K;mCVYCLRn9!+{>6{mVH&*xTdk/v)zg|J}nB00R^s&HN$!6Wiw<3funj5i2kJF8crK;L=+U4$3#_+5ABp3_+^!^uZezo%lEz1>y1u^ZM!w-w(tB+6M96$=8e(0Uq}Uw)y}0)ZE|I`sNkN_v0lJ;PiJi3l-}D0};pf8yOe@@ZTT~70|pM_}2d}1n)Q${}}IB-byFh{LTOZLbv}Y<pG>O3G}u!<<b#cL/U*+J|NR8k2kY*1k&v|1sc&4<gJH7&&1{z@&+~W64Ymt`QGv7+226l;ho`T1N#5|_|zsbND2`F*XuX+1PvxZLk2>@H|7K6{DC>p0n8o=t`pON49(v%LE_l^0})a-5dU8Z`osMg*{k@yEga}9k{B^K`qD8D{rPSaBhdn|_$SjT7<aHP2/Q#&3*tA<s`5M!#02{q8vW1w#`R;}5CrMu*A3@S4$3en"
"_4M*Pvjq(vAS(+8Bp(/*;LMyi5&Bya/s@gQ/sOpH{rd&i-u2!2-uC|uH}MDb0OtR^A<(>x>c6BD01x&s*atfDP8drY5bfy}&I2em4o@NW$paN43ECGN;g^0{1Pt^!`VJmF9K/m*`v&SA{qi9R>f-_^*53{U^b0KPE(`>K_(}Wx4e{%N@Zbvu6z=P~;qrD(&/}Cy=k9%6LJ$B-tUnPb00Hm/->qda*zF1o{{r6l01}-R1><%V=GrnaEav4e3j>_Iv&YjS2|Fqc&ZzG!Jpdm(@bnJ/(1AJ{(E%StL~$JM0{*)gsk;H!r4ipP)3VAx$Oj1s2geUTA;M<IJM0Aj73#P41`#5=B/s0g6h8p(MdbWFz6J3oEp8G55z@6WP7fUfA/H4*9tRra+foEUH|Q}F*~u2p{U7Gx72Og8{72|1Bq#~L4-f*#APghd<=E8|%Dd6l9Ou;N8~X6A1/-%w{*A*qDcPn>Ipr3&&r8e;2o<ZRH5lRFM&8^$=;b=n<~TqNoE5ShRX#WPybkZH/`&S#C)LmS91;uh5f9tjAtxK{@&mxh0rbj56&LsR8T/}O8>PS*>er862LLD({2TrN6be#*57r3oCFR8R6x#6jD>R8DALaM%9s=C~798`)$JgHb@+2lV|JDR6<Qs5DLk~U+EdWFu8|;wy=K&pX9@8!QBkKYQ0>6jl^zktJBkkr1^mP%>@Av=CSl&O-zo$Y%P44YE`~40h)cwv78p|%y1ULTP0oLZ+_VEBS=jen(O84=#*%0aV+U5QHEEC-s{U00U^e*w>5Iyl00_xxs{3-Si84A+sCD9Yx^&$<JAL%70=%$BD6CugW/o%eaAQ/2s^A`^L=^AQV_x}$6=nbeu-s>vn7T*o@>)1=/6(1DpG<D(|{vArFMB4$>KqlTI3+=Mh7yH/J0@w=7@H7VJ7ZC_6FbM10=mAAXZXyr8$Ji4rD$D--+7tr`1K{4|<hiLK3-0zFz8Yxr0v`GAF`ND<D*-s}8}l&c7Tx3f-@^pX3d89x4S!d&qu!|_=h1*}Q91;$_X+Lw*!aZ#W9IY}@!iWL<DQ8}JU1op^34nKD+K)#4eibM_4x-6+ypz/>@J}+6zN9VEeXKh(7r78Ch|N9E7Ab;%kQ``-tr+2CD})~@Tw{M5I57nM)c>jF#-4Zx+e%A#^L2tBq0+Kv^5S21_3`=6ddXA69T00_Bz<)6$V-B<jb@@|LY9}/6dfUG|Aiw+#zm8<-=;LwFXDi+F(vLK-)3f*c}<Qs`2bn56b8j`rj;)r2W;HDC62f_cj~K0}RVMTNc|Xq5uo/DBukg9W+|*8wSN0_a&vX!3Pt^/dH1~!y-SrD/~0-O5hd-0@nk<`0XP68BZo7++@SKDlG!W7Y^~_`XgTP4jKdOIm-|Q2<5lD87S<Y0O3^g4;+B;DO=$PK_&b/^$qa`RUsj<y(2$Aet)*~3ltB;FWd91GZ@m$%/E$/#wz^ZJ{BYH2FXCk#|7Ky(epz26{$R#{+G88A=!ZQ4G9R-Db=#X5A8PxO(fz9^%VW^rULNA;>{{U$@~5ix*!(e4JQHB+45Q$<m$=R6B;n2;jW)x86v(cH$q}1+1}Rz4*#m3c<5qSB>j;p_cQ7OIxqI_`u-B_G4#^7Dc3%K#tQ)D7}Fi(3l<=JAHV4VKH~d51-;|ZHZAJn$IlrHnIi-l0sFf1(iRR@;_I7+%up3H3Emzd5co1A=F(qA9RMlM3{l;i+#eg)4Z9Z3)kzAZ=B{<!E/kXPJ>HF|+Brb<VJJyh(iGwbuLdkZp`{k)1SRv;-S+!QL;TH4(7}Q6=CF+zw+KHazU9aMxyT>u!=jEixYs7~+#V+&E3(HbFdmT^F4>})tv64KHmnsCH3#zx{N(-e75<j)7#`WU2e;hDH%{mt<IR6zy#!J63z-QotO+W^/%zoQpxY$l=IB=YqZTRuG0)asrWe5_@aDD~1{mr47Y-WJ0PVs03((}V!4(;ZyC2y`9~2J#7x&ZO)%F$q8tx1X0TBBU&hr2_{|Pt$fk@*at`z(*`ZYMS"
"W9$g;`Qix@`41TXI3xtx|K3XA;@_N7>#~U#@DvCL8}9h}/}93{;x0xlAN&3g6ejW%^V$~w5Dp99+3~#Sxj/Ya8Ve~!4gK9G0TAyB5JvMP4BiIgG#lvp#Jb8OGVb}+POSdx_BH$J;=nSMFUvir0rcxpDFPnc_w+yF*)S/3Q1cW6H`)Lwy81W<z|E=O%jUlu1tl`wBi5$T@lM9_6&3C5^Um1XrvnH5A0+wm>Gpql8bB!bASmzL8Z@`+3_kh^;Q!8n=+tCeF4M=m0p#z<ClIUX^*jy-L+=!eECnOv*!T;z*c=R^F&6gP|MCcGOK1!3{TJQn#qHA>5YqHQ;qI(*-urS$fgi<~^9$rM0psT*7#bh>A@uwC`^M/@C@/kU>09P9(d!DEkt99d4-hl>4e&Ce`MXs*EC<E0>DYf+>)GKE1_QAqt*YY5@EPXS{^IWG_U8KD2>*u`WEcKECGEZB5#sX0FX9yB|I;+w00+e&!Xm*gL_f~S/wkLGDcBkn2kRT>Eb;rB>+OSB__>GW;bf#s{0it5Mh@UJDL2KQJpBmvtRDE@`sL9cA4U5k^WzaO6YmW)+bHK+G7{$c{2SH/0JihdxcJN&8^z2Fw){Hkz*6`G/sYx$*8S!F^}Y}uP!ZoZANti#BH`R66~y#K@+2be`HUw!*Zm>tB+JO*j6mz<kream`SJSaMf1cv^9~2j9Q*xAKG!M{6aV-X/jz9E^1@d)7rzM$;yX^EJ}&GvCKmS{>GWoB3l{8Je^mVO#AGVy58cbk(bHPs`ziD9Ks=Wr;m58(21O+w)^IKD=W9WG=MkbHeds|d0Q4IM75M5sL><2e9U$-1NBqhE%a!>m`{H~r%>b$IE(%2Qx*`1~{XnbL0QL4U7rxc>{~f>0SM)dz4%0O%_5&Bk%HSaX4B{dvFwzt`Gd}+@0oLsWGz04l3mwk%zfbrP^WVb{00J-pe-GvwCPE$@4m{u8P$B/9{}S%^{Tm+wAUj4Y^wj;4eAEc$uji%*8Wqeqvg-XT0}JsFI}X_X_#yBF)zu{P>ie&f@fZ0L0S(=j4ICNU|L@}I_Rr(/|0xa/%hEggJQWBErv5ZZ`0eB{4N3j)-TVPGCH~=R9Q5${{sQ6r;74b2B`FUN+S(ilEBhAXB|_Bfvk#TaC)Dme0S+&|&nTDM&Q1o)^#ffW)&}g=7_03RH}l!vA%QCsHyaD@BmYg_0u-_oJJlZ#{n`902`mm1LFg^k(D&)@A};g)-3C1gC(u(vFWouj5d-;p^zhs92=JL(4*(Yk7skLiMi;T!`7H|I/{MAF/NSP%_z4gN0x1^//~NVFQ>%=9@KUE;Gxh}!{LuF*2j=PeFFoB4A1=Yj>`xF{{rv*%a5Wts7`#9+Gy2YUF%ll~0sbn<_VNux_0uaP1;&$N@zx8yO++ek0<wAM1QQky4h;Lg2lNYP2o@Fe@R;DZ=($RS4JHgM+y{gG{sbHK{{158#aJaA89U(#-YCGZ2p8Y#-xaJYEO6osCK4t8DjZ}gBCOdB3oP#c@Afk5KFUb~2Sfx0`wht1@ck99ARRFs00-pZ`}ZmV%N!ar7J)/w3/GZF_Z#fw3kMC*w9X&g8R^CQ5bpu-JrM#L#XGbHI1`bp10ChddJn$>HXI_t{^!y5Ko{Kq(BsShA{Gq|B;0TE8rCaU69)4T8t3r&4cNjs>fg{l^34$F^4<KC-ZB~!<h_W9_0jOi@c8%I0`Tc3_5lCz{`TJX;L1*m)#NiC6$aG<WB2tD@6x=KB>;KF67&7qEbiXoSuPBL@e1(+-7~`o6_5Pm@KE9qA29{x_4p/>&={f_@)r2@LLKz!B</Bg8R+/bQtk{J-vYI_Fc91V3iKdMQ5/XwN5/&|8R6q16cO(g01fjDM90e*FwMp~@A3rhJ~i7Z3jf2n=mn/i*&^%+H>Scs{<U/SHzj|_H$SBM<iBr9!3nPLAo27(_|xbA`V/aUDfj~R5jqg%CE@b_8R*PT5B=b)=k%yMZ_rcpzzN>3B2yCMHvAb9W-T296bj1)8z&q1CCvgQ3=X~l"
"+Oib;9S0/57R1ge4_mDS1Ni(4^RDltD_|YP0lU@&$~^M^*az2FLH6z1=ElPGDaO$C9LyLI81MfH0}|}$FcTC96$`Zm6&m*Q-0v6s<uHFr*AU_k|MTW49N`5A@$M};@Y4D5*7_gs2NdxV^c3^!xexs~(5Dq2|KafG=e}uw{o4Ho^$#JZ858vm-wz8Q0|Fun6yVnCf9CQf_S4k6/0Z6c9Q)eiM-!>J8U6Rs)XE0i`u^nz391bS4IA$06w<}l`wIaJ0t3q50`l;gLhTd#<<AvD`1k%23M~%h0qh_O_w^w2AOaKO*y!{I(FPm)_3z*$0~GcV+(5ns<Abq`5837T`WZ3mJSwq46g~#l+guhu6CwjMGwkf|`TYwL!1@yO;0m`D3^W+Hw#oH2/sGA=H~Rs#D;}0Qy&49vIxGGpG!roC!<)A)4-xmv^Bnq/9vM6l{1FWN6-1n`fdc{n-t`^q^%v{cJS{#x8q6hB</HSZ8uht7`p_9x8S=yr2g%`6@8}(>5h&-dXA1J~<D*1p0r9c!)y)wkBPRbQ13Cxw|HTa=<mXdQ0yIkzy&T@%aq1N8^bg+d{TRmn;>ZSQ4kZf_<q$+y2odie<o#_&3`P+31;OzM*WR+`_zw@^6Ziii`Vsf&82B3_>pz(|FwPhK4;6RZHWujxHAO1o>+NMe6es)_5E&WR<rIo;4JWhR798#v86Fb`MDXe42p&A~G0qHQTqPpz{S}+p-WL7}{_-J6zXJ3J{1*ZQtKuD~1@iV4Zs>ievIP_mK;C`-7t+w4CJgX@2N_T7^ZfJ8%_1x$D/zEsH4i-9#vJS84ThWe(AiG=>FtnmBl5aE=*vV(+wBq~4Gla3!8kcOzT)Hy2Q6&$)!3fQ1qIvO`Uunm0JiNj/IOd_`Xbx-Wy|C3#T35sNWsI`o#5~)2g$b0%6}xhP!j>N^4l8V`YLk-4$|}_W>c=7KRWfkH53<+DaHOU^<;kx0_kTo|5D=31_j3s>*P^Q0b=R#>GX3jN%}6k%h<{9vBCNI04MVIBn%u0@+VZrB<Qpxaq`tQCEVt+__7Py1K2tm=^aisB;lzA-}xW~1RCB<4hs*X(=LGB{qWHt0|wda=NVjSe+~c=A@&s9BoPjtIQ;VDEcV^-1O4^^`V0OYKmQp!$<NCb-t_w;<I#B^=KyYK>%@ms_R6v47QH183;BimEc_k=/OgWA69(q;z%AL/`9~fN3-nGa9R|+tA2;^r`5^)g-{S4*75fDI7Tgj5+2|z*0K@~p8P6Fo3;2yr`6U3f!3p3z0_YLw>Cabw(gFxP2/;j5%DN5!-tElwAL#--7zXa^^ToaH@$1**><}0m+ZO<K3k@0nwGsZ(4ei|Nf94G9>D!PqIP~b|+t_B~`}XtL08RnRJ_qUz^|Rv~@f2_^10G9u`X4F+61^Di1CY773gzzyr0x3i8vrB>)fW2d;T*^|$>Omb`QPU{4hIF{G4I+6^)m}3_XP&_`|0^Z*9PS76ax(n)yfU!1h73GBM<Gt>I-aRxFJO#9OxDBL&Zwa_2|;B{YtZ0N)r1d=F(AF^V{eD^zRibCRhITEBzAr6!kT{$5Qh10RJZ@6#xqb=+8;s3<J^!Qu^fhqS4/c{gDPAKD/!_to8&u`3W-SK=Nt!(X`^->ptU-<RO@eElwopA^-~#6VC;G%EQ_SiW}u6vA7ph7cCX*!ujCu@ch8c(ym4k_wptcLKGD3>@hI~{q_Or(%l{e{uc!V`YZXs1ou+W0<>cB{s{mU;Sz_J#m@HW3)n2^58whnG5_W|0^5Nv;o3xx6dV7}8qy^3JsSM}/^ylt{sHI;6za1+56(/s5Ml)gMkw>Y7O^HA+9s5(0rSrO<>B/d-YdfvLpCQiB{FHqEG51-ty1a43>B*IBo@*DB&yl>CNk^#_7jn;J6Ig~4=k+wCmrF#/5zCM6hb1@AqN)5713jQJ2wC5_q*KE&=QJ13I`zQ;1-~K<++<gf!QYo8yxamD67)WuMQLC;{0su2!RaV/rHJ@Bvc2^DA(Zz^bI%$5CBsq|13Gt"
"8!qFf/_Tz#*(U%I__^d16$DMq2s-aV731aV0}dJK4$1ut7aHLP+ZaJFu=>Z;2pUJ|-xmk)4F7=KUoqi04Bi&UBI{E4UIyYT+v>N*7YgDRn*iN0J^m2+pdC03BVQa5USre%^9#xs{i*^KRQ37NRv76n{7BUd_paFT0Q%$V8T;I|GCd;1Djr5DP37so)gJf$@HpfJ/T`$i5!DRs{nOL$EKmUM@%P|LDG%lzC-3J32H`&Q=;Y*qG2u4<`vC=&037le`SJ<L2_yI^;petKEZFql+Xdqs^BLgJ`VsZ&733Zx/v4Y)2PXjk3DPy<B}EwE2lU@32KFXC2JmMd@%S&`<inLT76uc_9{V2&9o+60^ZD251{dNJF7oQ#NCv/f53jg>`qlg|=c!=R1}4W1=jN4c<1k4UKK0}a<PnfB<L+D/+#lcz*5(<@$SL;H5epOhV=b5v^xy!_3>Dc2uk+=sCj};$/|TQe1lH/K-TWUf0QkJs*f}/dyNl%%%<Wnv0}ny!7|hU08wKthD;S#34Fn4W-|X}*BU}mct;Lcq(%tz!(OJFG0y^wR(EuXq;~8U9tF@6K5</IR$^ZjM{sr*`Cw~oX<sEEC`xNL7;nR=rJO}d~*)jhT>nXQj`X&qRZ1)QG75Fvn(h2PH<{q(8(EbVaN98yv4/eWW83+mG2oNmP4+_KS^&8&$*A*Z9G>mOB4ea>3<u8j${}$<q)#lCM86OY/7vAl$BqItA0MqLOMF<Kg7USbCKnDf)R2kIt(-G!t6+K8B^|b#OKJpsV3b7^*CBG9J)4Wgg<M&o(wA2J47x63S^IQ1&@zvG}7o5rhdL-<h)&}f;%<$FgDcuATIt6JPIRx6#2p9SF/lLO48bCCsB<1M8Cp{Yy+{4Px%9PRY1l$}ZsSfn)/`Jc*GQb+_)6M<54DZnm6^#}86C5Nz93;iF@c_~{n$ogJ9@Ri7Hz*$tU+2q8^B_hN7Y5Yd_`(VkB$f@@5><%1!37Qr{|wSAH7Dug2lWFAB=wdw/_>U00Tu`{zW5~l;t_u>03s0b=j=!txeyN=^4luiDb4T!1NSMoAQd1H{Nu)w&%p%m%fsiZAOghV{v`t~0WDGFIy&vu7AWD|BH{b*4Am{})gB@*SPlUf^DnX@;ht+_2HO8D{R!hM`RU/i0P`8)%;;F*^dQ$D_y#cC{M^2;48sBV2+iF46&3~m0NM@p8ZI5={^@_%@DUBxi{/n|3/HSV+0-!`W_V5W%GT%o>(a36_}TL7>Bzl/EyEW6*ctL5@-OKbOo0^Fy|xYYNP-!#7|B}4x%r=/5D^z5R6!!U2NAXxqyTXJ8fTp$DITb/74QH=/_uY~y&Kg8s^/V9%i1pf>gBIN#=Xb^`SP$3!mac;75F#QU+XgFAMXt}9vt%_0q^t$THNFJ7&Fe_#O>Cl1Kmp@9{Jh%/x!c@/r@0H2;F7+L&6Dc6w1jFI|T74B02RC@65#9_&Wpm1F8fC6zumM)A7Yb)!M@77C!_5N/U(l=FF6l)lUpq@-aQ=3FgK4$mzWi8`{Uf_b}Nh!w=-=4iNp_xc3tz`5Pz6J`lqpFZhAS07mFVo(kE)9ZSx-tkR_=B>~;v-T-YF@CHcj^Bx>kGSB>$<QBAe4jSwA`&S7F>i&E<`}7NOIXSC3<*svY9rYQ(IQ0;SJmI{u^6mr=PVmS*dmr2*^$;uxJ=x/Y/s+|-7_;7svu/F`8nG5G4l*7m8yda-#1/Mga0}lm3hXTT>;L_Q{s-e9E7}p/@hRXN{SPPN>aO2c{{cG0y6^u6{~ih09MT^C-q`y/{xaudP9*pL+3!9d@$FtI6B$7vE*k*O*d6&y;=x#T6o0zUHPWaQ4Dt&Z2^RDeSTaa7@%7U%1HsI`Hm8_0+2#W$=E9pP0PaH_8u%2L(h}>IN&yxVFa/bS!vP`I5gFzX/mZU#B>Zp)vhoUE1N!L+;tHHf89lz<7uE$J/_d;B1Xc^#L<+wVJOUvULhwV>zz@Fi1=6{F;L%&*1p)K&)#~{N_#!mN<<dDBI`k^j6X55mD%L3v"
"1%Vc*S0E4L9Lo3l!xRnx3jI>Dz0TqQGVCk|_vA1w_zo=T+c(fa7QYwr4eTHd2%qvi3k=A~=*+Bs5)3/76U*lp6$ADw^aSys|LpobQV$BetV68|{`(~g@a_2Q3B={K*%l<R(&*Xg{o)AtukQ+9L-zI<!0amA!Vt4F%;<C31JWV9B^VsVf87KY#la=W<OqskIphVP9XI6)!Se_C>io613l|*-^u7-BCu|KP%=)hQ0VMk$FgxMwFthRJ2rpNd@;sy<E#$WZ/S<$+$oa{@9sjio;6Zjm7Yo`oC/{j&u_NN9{;KpN6EqGk8_T#XA`;2b9CtVC{`v@sQ`8+NH#W)x>-9NU7wU)K+&Rq=ry~+c@KZ$Q^X&8E/~NgpELuV8unLp^c{l;i{~JR9GZsGO6&M8;0_ZM5<i)W-wEheY*&*u;_VeDA/1tun@Y($tuNCRzDKrG*_TA~->&kIM*8lMJC/tus-7r7!8tQ-Q`uE#6$syPA`_/<2_Ttg>)e_Sl^X=E>@ckCb{0s~v=J#$$*5f!B1P7w_FUK1g`~w5/BNqx9AxH_xDaZN{+y~tJ{MJoB6~O`jCGTIV5BFKi0s9fuMGC+L4CXHU@I=k<I1@|/<^Ftn-v$d7GCBqs@DA}L+xP|JEhFC|HzcoQME@!Z9VpDjItVW!Nca#C69DKr_V^F-{O7m{(Ifoy%1kHe_!7;46RZhD7~3e@2jC~LC=I|B8~P2=!mZx=02BBeBMuY|^~oI$Eb;%(1@R/+BBCJnC*}PN1E=`uG|$`nvcMwx)D86/$TmyZIPet}&/Zx>_5|;G|LM}u41WzG<RL/@)IQVc%n$|<^Z@xC<<}pL<lb&~>DP`W4DA`)=@ds^(jNXK1nvwt`5H#^E7ZRXKm_#g@&-Z/G#ftY7X<TePQEP/MGosuD!<c4CoCxT4dD+@*GR}x(DCv*7Dz$%0=A(D4G{t8_B8beEYaWD@Cf8X3!VZJ>Gxt_0uKHr5Jdh1IsN;iLgLy2{Ojr;2LC7U6zo9J!}H3@we}#a`VJ^q/PPG4`|Qmv3GE2-{ua*(F6IId3J}6Js%icN^BlbS!V>dS-tz@6*u^f{2OjX*;`5+fr2qRgBqZ7qHsQ4g5Y`M8F-STH6A&R9@6+4P73v@40~ZJrx-{|T=LzH=VIgJc*78Tn8UcD*6zkvN@cjhg<-tN-7Dord$/aRqB`wPvAO-D03+VP3*ALeY69ND{G5Q$Z-RmL<4dt^H$TCj|2O%u=_rMm_#}gZKq8R|k+eN(D1nDbc%Qpx4!<*O^fzJR{;_y@k6&~)wS>&R;{ZHGhQVG7|!e-qKJpAwPD&-&Z<@BdN2jJxa/0oS37{3SB5!+MY4J9@7DBiZv>sbds=freUwI=IJ4EF^ZTPq8y><k4c=<Y=w2+h_A#N`(O`91PO/DIq4B;ut7`7GKl@6jR^/wTLB5V`3GJ__^#@*)rL09y+QEAzPL@)pts00sT=+BYW<Dd6GT0t^24@hm+(>GUFlDc;_qShot(I@jw2_W<3t-wGEtARy!L>hyhZ11F!s/LQ{R{xmAx3g{#Z`3^ZW1r7%H0UQe>IsXwu^8Uvu>-dgFC@~7_=($cP7eEpr3=f@RE@I`R/>eTw4h_@*3d;4DEe$8q_A=kj1^(/;{P-0K>h!Gx_8$uz^A8g1*c0#mCNm%a_xmXFBI4X6Bozw`<kn|8Jm3KK{p{EG_Z{Uq+B6Rf<>)>g=HG`Z@G2rb8YvC!9s&U)^ZXg^)QQgW0n+aFs_zgc<;4_/3hNgg_9XEe+t<3m-VGnuEY2>wCO8@w2L})E`}Y=v5A_TF7aSfQ1n(/a>DGK&3GEOL4J|P$vK9dK{~pTP_!8CrCma;HwHOKQ0vUk;DBK-2>*I}g>C|CD9ufW_{t(v@GzsETLJ{WA$_wa!1u7pIFz+e*7whg5;Kr~p`x^8d7WyF88Tt7D|GF^}6u%Aa7a-Kz0|BuA9~Ke_2I%t!{ow3J=CFE5+a3oi^x-`O*4@(|3i~eB(gFY$AQT|769pdd7Y7#t_{$7B^DXh+"
"0|gx@m-6fU;/1`e9lY!);Kz>N<n&i2`0d{S>(Hi)=-Yxv{yO3EC(*|<btf7E2lWc!IP&KDB`6Fp1})s@|NQ{|@}eB#0AudK5CJdCC*|%>6ATOA`xe&%_W9vd@$(9s8!i1J;m;sR_XpvuCIAKy`Wox%/3y60-QXS}Bg*}xBP<%WTnQZN_Z9x>$p<FWxSG(t`7IRI8XiM77C-Y46k4kk{|LjV2JYDK5C*I80U7QMK{g&U{xE>D_{rr9CH=wS=CDZh1kC0w@)iWe$283gG0-gSyBY{O9OLNZ;=TWb<p)|b8Vu$K|JeWdGV$OT>aFKh1t$#(+WZI;%Oeu*s*wFD!7BqH0!WkNsygq>AQ(v0uO96TCnnFp;Q>t^FAEwjFbLHzY$h%!QUU-M^YiWsL<Dmy&@x1D#0lr/<)ea7!_nF$z#/J+2pktnKqD5u/mWq9yp}i^>my4;Has*O_tTe54%yyB1uN_P_p}w&*)qThGW0bP;-`=+GCM)}K<De{5`V-m%fea+67m330of$)7cvem2pI+W%`KRb(I2q^*#{{G(9/Y4L9@vr`^Y9;3cl/@T@k(w>fB&r@82S~=Lu8L+zbN(59lAs6zCbx5XTWH7LozAM(N${RO#gf0}#vf)9TFVDB1$`B-shv%vR4r3-t6LnfT|r6#o;dt1kNyO%xI8^Z5PbSNqcT=d+z=/sG5A1>-GK4;m~u5#Hw/qU06c>Ay&M68tgy1|a16`sFAL^WXmUMg05N>*/o7W8>tk7Z==54ZjWn{1PO$|MyJ}3h^rk1rFo@>a<$*=DKBD*XZylKJl;QFh(fu%{1Tt=hu!+=+JDg^}lG_76bR<Gsl(U@zvBk0t@)$-z3}&2_^G2JGfct2Ms8~Hy0w~z7_Nc_4EPe{o@oID*`v@=/WSa%+d<fBuDJ;/@{3!_yXk{zt7R~8x9O1^2PWK6CWt^wAeQT^vw|$AMe<2rxD)w4D}OE1||m-3kUrH8Xynl*bo!zI^Gl04/T>Tfh8UTKM^6_651IT`5MFt2<Uw0tgG32@)rH&6BO&#>8wLR|K<0|)&}dr$Oyp{^_a3B2EO3iAN~&!(EaHB`z!>z&Lakq7VqOT<ngka4)@gIQ}+u3`raPx>8wQd^F{XjFAd1q8c7zs7)cWEPumYJ4_P@93@FLyI&hjJ%;>SqsvYFi>E4Sh=iy^lE)@L$=k%aq>rvZ-GY26x>Efw3%@*0{75@qnx83X`57o$3At3zq`{eZU8xkfZ%HRF_4ErA1%mV`3`n=Ay7/#$6!0`YF1`xy3*Uc6Oe--)|RMJKA-rn`;{o(5^;j3bGE)N6m1><>^7W6yX%QFDv008v@I/!O4_~ioyBM0^&KLNe`B/z685YG7AOvljn@ZcEv^D8^>2Kn*`A^G(_+bb;Iz8)JPDi8kn2skzd8S&`g{_HXxyDcs23$@oYAqnpW_6qPg%rPDz^vK#90}velPR#fG/@Ue0^84xR58Np0|MddA{Rbq$;MR9*39l=1tmFyWB>&Am*a$QUH4^`U1N+WFK;4Z23K#|*6#UE%%*5`}5e5axy!shO4+7ct{71Jt)Y#h/BMas$KqWyO=Gk{}>Lb972V_U+K@RQWuK6hx{2~DnR^s&f^&/yE7#H$1N%`Q==Qu<84gIu%*(3t*/q%}8^eNKOx^6Mc@CgGUQ9<dGL-sc<AOj8IKOsokPcj-T48X$t4^Ff7&e}Wo=9yG}BnrxB9$zaR>i$ZX$q~)sH8aP(3q~~Xf}FqLV(ZGkH52#v>*tW<TOI1)b+^jZD$*_~>k)1K;n#I&4=#cP>1mod74{q||N8O`<Fjy8<t1|j2n+h_3=EJ_tNQf*NE_>y^C9g-^8dy/AO02)LKPM5yf5nN^&SEo{UGgL@WS}k{!Z6&e<*(oKqT7=!xZ!N>)0t%8TsGl$iXPx5Zc)(/X)s$BtFju-~ij>1SCK5<Mop*`X5X#{u<K2`V8~r@hd0;{s;B^`P^Rj;mvnxAV$srxC<<H2krq83G_5I/R!(GA=7UJ<|9W(=IB5mBKaE#"
"BNFXY2qw(/Ec5ydw*>xs7f#Lu_vY`TAz2q6`7P_$+~dtN)dTkD8VO7G/9BY!`3pbb{8H5W{oT>cG8PyR/|3lG9i!wKOX3b7{}JmF>AS%dQ~);DB=WlZ72)|Bw+-X<2}(H*DB}nHHyrW/DGU$/=IWv}_81xt*>|H7;pJL^`Y{j5Pv!nMHVo+MG7#$$/ujm~Co2K@M9t#v/5hO6JM$>R+BCb&_weNm3Ft5060r4L>fM|^@CfSw^X$Xm9wg`X/V=xVD--A!`T8&z73tm#><R_C_1fm`4gb;0F-W@v5FH63$KxaG_w^4u%NjN!3ql_X(H-j!-t`&7+~4p6`nDM)9tH>45Dqu#)a48hVE6D5*gy&Z;m;iwB;17x{|g@I>Ew4r|MS573IXT#3P3=3|NP+8>A9O)|1#CX_x}Cd0|6cF6jTQTj!Fmj8~OYaE;cb9{>r6B5(L;~^Zg6|#mN|d6!$^m1t8@2=f9Eu<|Uft5D(YeyaX6Y#<Hy~=+3)q#kA$9rXC9M@$XCa)&$b-To~&F=5JUu+4ZR&8SfTFQ49bS*(=+KWE|@f{Se78;bL`i4)X/w+8`j~7E;je{2tp5G%gV))-4Sg2JX421hxOf-1CL}=+sda*2+m1Q(oU6EAsf=<=YW!kg@Ca931gd&<EHa8`3T>Mgu#nLBP%fN&ofrCD9P-0v/OoC4W2~/NcrU*9Qao{T#^*F(B0psmJ<P@G/3dL9xMR5xOEBC/S5M14;081GfSU&;Og)843moV*JtU0m&Ekw)G|h_!R9a`6B7+_8RfovGnQ$_VP^f04)OS(k&LN+P=NA)g|Tx<kG8I9v|-17ZL{o<hnK-&/6kC3PTkf{Zt<0`q%r~2qX#b84ds9>A|aJ0R<P$9uM`oFjUa;)BpwN1n//Y6dNod)e!LP=EtK&+yLVX;_#Lz_a^KN1I&S*AOr*Z8sI7<>9d>u_72qsDIon1)el9I11dh_EW0HYAvYT&u+h%_rL5A@5`X#aqT1r|MA91X@U*`S6c(!7-r6KmJQySY+6d&rMhpJT62$1dK`6B;BJ0Hb$m$;Y@fQ49H~$#o<lb^P{|gY%4ohh>/_~PV_zcs^q{3qmJ2}(>a3-|)7`Lu@^77V0YV{<N89pO6>%Mwq2I9pJOxr=)D%)ij`e0qrK@#`mD$pC{()T+765JY@ZYLh>>E@3=@HZRNtO2>C>CHfB/nWer=H@n$)CB`p1|r$~*{snM#=<uV9rfSo<uia2(GTgG#x#E{#WW;nBG@YvHp=i<-s;$}{}{~kH#0IBuF{c7IOa;73{%kY2tHN%6p#n3sL%A_w=cu(wH@ss^!/rI2#Qql=)HJ1pcm8n-!}vg0xJyaH~`g5;~r0mf#m2g^`Yb=8tmuh+h!iEJU|)sT*C!oYUaS5_9v%HKo_&R{gLScsIcuJYG||zF!vJ}9wWG^@7~}fS;b7)65VzDTqw(5B<!0~FY5#O`#AS9AJob!*!KGLRX+>O4m%~/DIZ-Y8Qmrh4F3l$9|bE51=nsM88p@Z6G<GT<=p0B_JOGZ8QUfO4&o0y-Q5c$A>X_I@#_=uuk1thHT`HuE1e;RM$ql<*V-QZ/Smh&4L9I04eQ-n4+pm(1ryu{1N_eo5w1fL_AIsXB>1V&BKjB~4osas1QPw}Eanm+8TZ*c*U{=-=JI(w3AJ%59Vz(a3kA`^(h&kA$paTS_Q%T@94z}P<eFnA3nF378Zpbn0N~&-HO~L&dcHM4{4uAzVh<y$FR=<`^X5ZA=G2rd8sOH^)F4^vGXNkP@v*bP_DML~<kf*_7t#MaZ1Djc4gLb_/osx`80PT#+V$}!cSQF+@ij3-G16`F{|Mjb4k$GJ-NQ/MA`Mr{&XfFHJHapRKD#0P(#BEh`v&z6_we{OF{f11#|GXH_AB!Y+!GUlsIMH(I4l}3!ZZx_2/3~!uATcpSOn@P!p00S>Mk<*@__&}5)/Za7wri60U{+27Y_yi{|H6ky{8Jx%J)VI|HSh7{rK6=_Q)jUQ$hUe/snyb9oZW-8TSwF|BT-S"
"q7U#Z_6{f^_75<Y5f~Ns3nvN|S=hesrY;HHJub`4_UHW$-t/oXN$EK/=qG_s*|+#4<NKldz0%e4A0r|oI2Hf)<LQ;u79/!W>Jv0_0P*6;3<K2x%H#m`=)/h1&;O0e6)8mn;<iaY_66m@0T;o#Ovy6i@xYh(8}/B;=fja+c*6h=9`(HH(ia!yFY}WA+vUa0QSJoF_UYC/3;2#0=lr6GyFeb}^WEhK@$vN7#TpXi=is-5^$ZxnGw2x~`Uoii0`eUl|LV@#4!8yMFXY{U8r9O$A28BAGaMxYAN|7Qb5*=y1L@ZB-!%~L*c>g}Rv{4u9cKaz6tmd|Gx`tys0~9RyZ6<doZAz^4apKB-v8bCz7ILu`lIcb`Pvc8=-rKa<@2g7>eZ5U7%cqA1u/Rw4^S1)-Np_-@bVZG<^G%wH2fbi7PZs*a2G4&tkm89D)Qq%Ht{Cc1oc1q6z;C6JoW|o<+)KvRq+7R;P$y6`xpNY+y4#q-7NR@QZU^y2k`$1^a|}Y6%T=SyXx-}nl&B<S0Ews^S}H00_y1az#HJa&kZ9C6AB~W1kmx{-eCbD9H<QMv+*NG&PVzE391>C=+ul-9Ols<=Gb&#8zWCIkogDh3PbG*BF-2JATR0L!wa@gMGfKb_tWR/8QSLNC<A(H{eKe_=9h&u-3mb`r~&@I*V-x){Nx_g1`Q#CvHcYg1^>%@Q|tofASe1+$s@Z3@EPw4;T33C*8%5I(IDJ@5b)bP*Z|+/*zq(5AU_w^W)>2{%KRhS;ixq&%<zfh=i<HO@Bis-%<Q}pxyR_<1qA5R4j%2>;>2QaC0kl7>)u&F6z~Q*95*z_KLr*tJBbi0&i(%n7$6Apr#UCe5F-2!9v%@H_ukql))UkEnE2S/#^b~NDzPXe7}FvT6bK3IE7S-I{ZcR)wD1hj)zJGH@$um$11lKn>e+mfwGQO4HX{h^Fd^MM@a&ugEdc~5|NjLZ1pNiw<JEec&/i#F&KeE!<o0`#LO01DN(m7|&kNku%gF!h|Ii2I)t4yT*76oZ;sJwV%@z3#@ZR=s^3NB>7Zpw>{{S~1E%){oCHWu*8BH1aDB=k79/zG-0~7iT2Ja-/-6&$=EEOLr4Cgr`7$XA<A{P7bf#uobzT_&)-N/Q2oYV/IJcQ%;Iv*(R#Md4LM&6@DA`-2%K;Xhq@6FE=^`Qd||HbH7@n9Ar+zgiN<ME@6kmeQq/!Fxp{@4_*3H=n0-XsOp2v-sB4eYUj{q47|7X9ML>ia4gBTNMR_P_`u4;qH$0}P`EN<y#6Q5!z#85Jh!Np$8BNpa)H^ymxY^Y$bTEaUK6t_<P)`w7$Kxxfg#@BXm#>A#nT!rRf0E7K4aB<YS60rENB{TVDLWxDa<7T0g#/VSIp1m6t+{qY72JO%Xl=&_7e{ogpc$nFU&Te0<^;i73L0w(|o5$WjA7(L+i^cE@&AP@8+>E3V__3YjQ4BYbw9Mc#Z*&/(46Fd_q1{&(/>h*$63KJAK1^>po10=ug`S3vm0o4l={SB+&/O4(D;m&Mi{G#0gCV%An5Y0)_CC1+eL;9sZ9UeXs)-nMX2O9g`00Jg0;^T8#D)j57KKvxX<@akl2Wd^n+Thni=m}R$u=B&J/q2n~^$`{v%oxS)@#6=y@$vW{+Q!`O%LxY_92eQ;ED#>E_WL2z`^@ge;Q6L*1{Np*>H|S-`dtGW1qjLB+2!#0BK_k4`UwK_Aok@PUIF>I/SS/F^Yxt2#vU2{>lJQS6A3c~v)LdZ8yN)c82H*IF4YJ9{SYhjB>!|G5$6v$6n`)b5z1HS@zg+FCjP(_3LLZBK;p0!54`gG05cK=@5)Qm-NXsp6zK9wNbDK03j8GMIO^E}80I7KN$2_8)%WuSN&^DsCK1mw>$1y4;h&D3L&x>jSIOHB<=eBXL>8A7_}>1`(FqBEEe~c4%G3zY+5+=*G|v/=`Y5dy9_iRU<;yr_7w{r56#v{G0U`Jv{vxL2z%<GQ4f($aJk<z~$O-EK^#=<p&-^z@8|pZ__2(Ao8|m{T%G~8B9_sur"
"/!^1Z!3y/E4fW/}<MV%TF7yQ/{`x8gxA*PV8!G_F<K<ux8T7+FV*St9JQYJ52hI5g7T@^%zW(Ui-u$@(+9(AF2<fO5{N(fg@#Yxp==a<g3<)Cp|1tdm5$xRr%-{bT5fUUX_y*qJvj`UE%M$iV@g~>m&<2u;5cUp=GZoGOz7OydCQdr~ULUx+4%pA&0}bXA9PZ}B99aMK-vk2e^ZMkn+WqDH76jqVASvYM7z/E$L@f^G4e!|5)Dac&|IijG80znJ<q4Eq&l=P75V{xq>&{~^^!w%Iya@WGB*NF_BOMC!/3q<b>EeA$Aph~%D&lAL3Lh)Y8q^U+`xh+VhZD/z$Qug=9{BA8-Sp@I@deM$(Wx8o>WOn<4H6^_;`Mel;3Z=TVo~lTJTUa|_Z{d5Dh>DS2(`*h1t$O55D)wN-MoSE4b=X$-Qo<n=ImBJ^85>q^yx(%_$=yoaQm&t+3C9zOzrPV15_$G{{ba3Aqgi#Ew$dSK8_6mEjBv5J4ZhB90n)~y9>_O*3{y4;|H`coAv42H_bm1NVp/F-2as)sR+Uw_VF>WyXz+$^a}m}{~Y!C7X|Vd4hr8ZyWsTNMnwSH%;<~4EdX%y-s9ot9R1`IH2F392/%$}<qK6`G$J(O0~zbn9NF6)G5zfi1K$`l0=k>S1Nk}x)(Pzm$MYQ#1o>kTH|9y%EZ6VzoAMXv=^t1_{Uq@cDe&G!PR7nZ{=Av+1R3NS0;j(G^Df*375NznG~)y59rO1IHzU~u2j(UG1SA+n*YX145i0l%`S}DFEh@*l^V/SFEC2Bn%i|Rk8WZj=`wZ(yOz%y;2N|zD5D^5&v/p@OEcY<FG06q%0R_(mIQG~=_Ye^54dU$}3n3Wd6ebxAxG~eb{s{sT<>lys4d52Y`|J(&>&}-`E#E-r)%*Gl>+yDQ9tanIFWesVBlss6@ZSq4@doM/4>@K;5b^^d1K`i=EY$(u0#fPg0i6dL5c}Hu)iVhP>$HkX%@gbN`~oT4@FEEV_tQ4o<-AQ5_1*!(BgY~j0mb*z;=CAB1NR/J@E8*+uS)Rr7#ZdTMeYjA>QJn17xy9b<Ee;v/PpKo2|+6T)CIKc5a_ZI6DI;r<|A)9Knd$8F8w/<2of=HG2R=R_yx@84dc5m#X9X2>Jhkx1MFocvc3%iARZG2;/nIsE#%-&#/hOP0@Vu+_4fu9DFWE`$K3h}2-hAo<Dh2#!UUcE5(YCMA1/CR3oj!Y^A!Nn@H`m~6!jn0!WeTSmJSm8At^J;9}_nS*9rC)@#nqd%jUQf!3rM!5y%DQ%+0_X1_CKHx8<X)E|3uWz8T^X5Y7GI5i8|O8RhyOf9whGztkoNr3D!|$ItnBPFY6s!zq^SAO7AR{PX75KO_9ywG`I~<HOcH-SyKK@EaKk7bVB-{Q~B!5e3lct7W3rFAwJR6g1TuOd$O4PTivRKoT6#K=YZ#4F=Ao;q`cR0Uj9%CF=I&2i-8<7wQW>!651Hl{5zT)T6}#5I)!x76c!;5(EL^Q|9gF3@rBy6D1hkT<3xR1T)=^{>atp)&dOn/vEs5xz*Yt$PfJMMdS`88^BB56B20UzWzG*CcW1v9whIv2@MhQ@d=&Z/I@7kMgJBO63h7UyVVxY-$v2UAqz&q6b&3U7xFwY-ZDxa-Blm^i}3cf7r>nAm-aC61Su&L>!@g~F6}Fp@6GWJ/n@62LDR@FCO8oZ!w4(P{0#*3$OZ%qy7u+&)AR7)0l6O1vrh6p`2Hpr132w0e+K9o)B^0m_a^H|)fe1p<N%E(01Wi#)lbv`C-&*|=IXLq3CPdw>j+#{^7$6kG6NUw{`lwRA<vZf4c*@k;}LKC{165K4k{-V;QM%8/VUoF{r(2->8O@PD=*0j1J@Pf^YJk4I~N)(^bPdZ>DQlFf#mc1I^q8XF%1vl04Xje1UCc%1>lL(DhL4V-Q(->6$Iq-672&979sHb1n%tlIt(xh/q&_2<l;l=/^-E`)/8`E_ysrm-QE%J4vpgM@dn`b<o}C3=(l+_6!6CHGYSOA0QxQ!_ebr^"
";mUPjEF#(H@RiIixyl|3A19#}^Ye${3^xfA7B&5WClK^($_*m~E+H85^9STIE<u_>-afzY2mt*Y{T;xl11Jk+(F@J!@Ie0;-S6!T|J<y|5GW8a1=6}MDeS)M=)I6T+STi|A};pk2M84-1Uw<2%>3Cx82a%j4=1`N_Y^ML+3E{92KzdF5E%c>+Zp9hMYIhZ=H3/O_9al/^id)4aqHmt_23yZy$9OuLdN&R1OY1!4;hUwF#9^<2JQ6cxjF>;_v-Jx2G1fX1>vOyBFgu__Xzs7*zE852M!1O{~{bo<=35TTE-a$=Ltt$9lr(P/w0$&)b8sB4eAB%<}->A5+2(62PQ88`ZVtlK03_l)chXIw(ZC00t+GBoayf%<H<!BqWd)r;{TLxExOh;>%W6k2qOIEQSdh0|J46rw*$552<Dkh4XY~D8Rz%|+4Bg-0PPe8G3p%J*!}-3_ys}w2j}Mz>AOOpz9$^@`%L`sHwf(%(hkY`($^@u-`cv*Um6qj5Ch{56w;f-BRUxM9_<*7#Iz0T<T8Y4Ao}{$5J=qK-WT=08vOzk<OsSV8chEd_5L8F_X7R=_0Q!MCH~SF8Wz/9#N)/M@b<2=!5;6%-yZ2d9{U#+2o4Y484W_K8WA+r@&*4t4+l#Y+Cjf60p=/c@e}#({`lzP{P5)p-4gWuff>fW0}KM#0XCo}!sHc7F$dA+9SP;z1O_Sg7xnq`0T9>95&J=_)jd_T;qzlX0xtwIxXZyW$/hMJgrp>7hcf3m_R%)h_cGnte@qME0LTB|EgrG/<pI#7IH}hQ^-A-lWhntP2{soM!9Fny<nn@A5eGHI/|vv28$PtjEeB#s94ZtV8tlKO5bX$$B^<o(K=nWk*5wFaI&QZmL=lcEI{w4@u+$v*2_rBY{W|IeUY<zU86zF7D;l/)6Q4o{1Kdj91pzdyQB)K$4c9~fs~05msO+~/M@p93!X{1KNDt*0bJiUo<baBA{P)T0&OW!`D;LiNDKi86$hW%X@<z3~yRZi;AnpHw0uZJ23>C5wHvr-A/vW>90`eOF2<ZIr{!X700o*P|7#S4o2bHhl^1=1qq7p~f%F8/{m*geN/nx}-$F%lY%tN|9Fxdbr3HiVnxA5xw)Y|(JBe)k<8h/Zt{i7-KBK7w=I{XNi@cTFHHbe2m0@TLNy%iPcK;M_+%&X)hnj}0/(/-RB>ccM%(xwL>/`-;x*A%`x^K9ooQd2AQ0wLiO>dtXw^!wo)_zx)j4dn6z^z%z2{RAlJ2@>(<^#}^#B</<uB;TeR5DwbVI|t;e9@fp`<@hhou|e!24)`bv+3O;04;aR1{TT!7+Z!253-m)4JBt^/*{Rs$0rdnB=d_TM<IsC/02<KlBg@qG)fMg$_n$<@C|54Z4<mpYI{oe1M*!/NQvMA4A4m%TD*`73ChqL}<wu#5$Nv&46F|G&BQ5F|8u}q6*z)HH8~u_m8Q|>R/P4/tJ{%eQ0pa`9B-1H2$I2_-`U)8kG1mpK/obQn{Uagp`Rw{2BpTrjF#7cD)$QC1=-ZE16eR%((GLR&_#E}s+#eqs;sLjA6&U=/GW-7%1Q^@~;uAq+15M}4fBp{*4&o0M;__@bq%SJm/^O`01Q6R2`z;Q;1o$<mH~/1D4*l5e(**eq(/*ET^Wg#oB@hQ5)Bq9I-y8G|DDfZMC-(al;pWdK3J<BY*8$o8At&kc)GqSR9r_XbB>d$F0wX/mLe%W$/l%t(|KIgFKH%gX+Ums>8t(-v^*Qt)(GKJ+>f(KC&(#g{==>cE/q(LI3Re0L(Bw5P9}yzinF|3j8W$uV6(A7$Gsef<;st/$0R`Xz/Vcj$TkjL`GzX=xy-45(;1_QV9SI8ZLFNS^AxiuF+q~e>GX=sA=l_FL(*Xqa!Te7u(X4/f@;96qKN|c03;D4759!eu;HPU/3+ePD9}6AV-47-J$RD)I(l{yO1K2b5FB1Rm@gBPVOAYq|7tQbh+$cv4Nh>8=v|{j4>c=%Z4D;yO`0LrdyS(S~IN>he{@yU2BJk!t^D^k*@5Rjc"
"=p<bh86yz#>#~|Z<^/Tz2!Aj$!Vy2pK*Jdf7Nj2Z)Zx}M#qcNw+W!My_zV&d3+vbZyT9P)^Ds6A`^g&y5Mbcf(Ma_s;lC0P4gt{oJhj~ENfhe*65Ipo0@L>HEc+@)!WiluJ@U5O4in#A_{}o}*#7$i_|n!eIMoU|vHhql5#)`|3M&EC6+A7(hcw~2*5%XFCMf*QAn^X~7#;$|8yBDCI1eKOPz)Oe/}x_3F$C=6Bm_O<{vz4~-`x-SAp8v9+}YdxBJCag{}3_E>d>Yy+VCL;86fJxhUB&NsU/y01>NC#1=4pa-3Y%Vf!X2Z>/ltq8DS6u;p2%u^ZVERIyEmMFAmJAEJ)#7;mVkIH1`M)Qs;!gN%%<01S1v9(=>|Q>z7|hHT=$w*AM>(0OtwU&Ky|>a`-(4Iz-(N>/-`%%fZC;^GN0N2>wB9FTmK}BIq0D)*;WtITQaI1MyfSuLKGC8xZO%>oST$%~S3*_BH;c``)_U=Gcl^%}o*t8pqAtGQ!<^2<WCpF2k+}(>tU9UjE@8KGE~aFi{7}_wNGk6A1M3{QcYJTYc@u@WJK%y&5MR8V3j5^ak)AnL5|P8Ws8&AHW;^6Cv/v4oTbv8V0v9AmV|yDlGi{p8y0<0V^bh^zrK%CExP51SaXN!}K-~=e<>U0(~p=HSsU_Kll+H6*=g$)c4Z$@zMD<7!T^n^aTD5&*<&$68kHIEG!(uNeMn9=H{6ZL+JArAFB+%aT`AS+w&g~1<TYn<h6Ncvbf@{ITQ6P1^yr$LHP3%^a<f1+4%;;2<f-o`1S1f<iAQdv=N#Y7a$1`I)UQc8x#it`6ao|%dEFk4kHNH{y5S4zVRLp`QZ5c9pKswyGis;AR`=^B-|p~%G~@$K<TDZ^}-4J5Foh)4g)X6MC;k4^&lVC/R^5M{@+X@=*LiS-Tvz;{MEzaH(KB2DC^Sv<@`KS%^kcAF0<M22pSqBK14X}5h^Vl@ZuNZ/pl-dDBJP()DiC%7}FKD%ozv|<mq)*xKte$1l|xJ-{;Wh-S-_D(kkuwC+_nv5;C9#EL9<^;l+hr#3sWl6zt*m$M_%7E-F;j$=TZ;tmzL(Y3cJP/2P<s59cB!5#<e=`7#wH9VPk<(GCXgux6|6<m`0*8Z/mQWGn=`;`ojqq7zco3)9->6+|`=20/Q%7xD=N`}!l<wF282MNu<-%@E%Kl1{-IQ3lmH;}CYv0Rp8K8S_aF|JuhU/L+h3Dg*HfBch-52JG^>%Dnsc`!ESnvJf#9r5O;zP68p+_ar6_@v0W%;@x3Z{6gp3E-ml#DE$5RtnE>k=FL+D6)Xq|DkC1DG&(Oaq5LH=2s+It5j^%Fm#-}qWd!s4D6rW12=vSW)>EbK)CmFOnVv$(oDJ(6FCD1~+ympc)$Yv(3lHAe_b>VD$`H)z&Ma^^1p6Sa>(|8*9^ZQK^ztv;p8PP`BKJ}J1rE>QIOR}E*iz^eDKY0I>bE`@^vAdjE)NTT)CUXy4ftyH{0l)ZD+D7Jzxt!>=i`}a+TSiCRK)x0(&8ZS#<^!KHU2X|#4i`w2hvWR;v`KoEF/w{cmbB+&}Ifd3I~>$NYvo+@fji^OCaDFISd}K9Y6Qr_xB^q8nhGS6(UN0HRR$Ww*~vn%D<1~E!Q!++bHk|/|Az6|IZ25*YSZQFWuS!)a5D6p8x$i6};@+GGj0%-wlxt&kO`A^z7}m4d(~f>MtNv>E(Sf3g/6O{4>|b_VoRO2J80&=Hrk^/7QsK0~Z_W`z7%H/UmY)9`+Ov>;WK4Db@{2Bq;3l`r8frA6ohM`@{e49|HHyEhrN`4fE|b5/yP}>IXhw;=LFP6%hFU#tJ4F5ewH84jdiw%pMU7bRW+dHoGXb7Udl80ruFM2=!>&00Rc}w+P@F;;RH}>iT{~;`dAw9asR*yeLv32NAFe`3LYCKL#2I4i4B6O!5%Z9Qnk!5*PmMHBQ1Zya{g|DdhtoF#I_O)fEx<@+|b>+7doI;u3`+vcbgd!W`fL9%9o7AN~mw5#AOv2!Fr}``@Sw5Be%)2o5+2"
"68sV*0u%>qWegGIIN24*GZwz|@ZACD%qQX-6~(UMA@UGh<m-YOAQ<_f-Wk{XJMQiH/PwlwL(cCs3Jd5x1_<oW;>;a2B2qTPHX/xcE$%!dXXr@H6yE{{6aNHZ{~8O*+WPeZ%L>}`G3PYi>j;(JbM!DR2lp0%5#|jH&%6J|MNcLB9<_5E{tQ9`6iXN31j*~vDCQ_Z)z2CO3k(e`;^c9K{K);B)dCIp;K6xa3C_X=xalwJ;Ma2_`P0W71{c%b>GOlv*yaNcA^Q!y%~je93@Ty;CIp^hHrEXrwodRC+uY>A4czzR2^A|_F(Cx(@z(kl_Zz-HEgb0K;SP^p4%z(_0uA&p{Q*|;+xUOq59;/a+2Jto4/}d3@aNgo`rP^YLg53~0P7miW7GNf90~<l-wE(!su>l>8T1DM`_$d}+4del@J;c%{Sz1>HY5{O^PUFk@$~p4#orGT-O2O^>C||Q+Tr3N_WR1ahS=q+0>acAB1PII>;m=J=+l_zFZ1/JDF^oBEg}jX2KN^I@9^dN8U{T(/}QWO<nmWI`SAez/0E^+/S=he=<BIZ6Y1qz1_jmi4FM`MvLE;E&lso8<=bTV*zF`57Si>QH4RGkI`aDfH~tdgw/Z784Ibw8ArS!;0rv*P1L+js{(s-{_RAdo^9|DlPTY(nhuj7D`4RI03jX#B`Q8Kjha34J_5mN~%N-068`d|&_S5(&p(Z6}8sz&a/n>INLiHIZ4c!jl`sVKw5)v`~71uNTDC{BR>-aci!UzBP2L1!h{_gQ3@&W|M82C8#%g^aL^7_o%`tTf`IUWoE01ep@L<M~=LJsT-7x47&^YPu&5jN}l*UHHZIU6Ds4g>nC#r+sBE*t|1E=ArI2jU(Q^br9F;rD1n{0q1w;pU;@8vq40+b!7x^bsl9Js$fD=o5Df6D2<>2J8{%EFJ=e+xx}(IYa&K842OyF*NQGN(svb1o06P5>&TE5Uc$u/0_H0_6suo8_D!f@;Z;}1_%<+EDr$VA3_<M3GJxUL+<0j8RDV>903XK<MMb>GxrSr+~DjQ`tukG_xc9xCr|*x3F_+v@9*x|^a$k`>HGT*5fwxm_00Gw6$lgK=i-M^L-sBL{s#mH-@H!v7cKw^>%xqF;nP4Z{uCf6@aFIC)A}{+|K/-{{ps1zzzORC(G=|&7}^ya2oC@Z/!)k|Si<G!(E%Im5Wn&$`}zF=GWD(y%Rbf8^4b3k-~kQQ84MbUGxhoa`ySaD2_EGW2Mo~e_7m/d`xp5HH{H)9^xX@|CI{m(_}=2>2nPzT_z5Ba;^cL5`Y6Tq8%EH{^TqbU_AS!{7~|yj*bMv!>GzMFe/_YE6YTD-@9PH$2;$BzFe1Pm>)}&K3_Z/S4C@H<9PiEb4<e{59v(Wb)YT32|L`B**9sRq^7z5C>du3t68/bA@F4FDvI^QP2Ib/W&*co<5cc3J_}l68=E_!L5n)0yIp`_e_6P#@H8$Ak3kcWr`wq|q-S`15_+1;SUNQzG2ln0aTO;+O>dJQ|Dg@-|/ME)t6X_tx<Kt=Z7wh`l#upsvF>2)F/O)@y6c_!T^b-^E_Rtix@((~I4e0YJx&x{5@gX<H2prh-uj9oa5y(LU00#Bz#^CZ4$#Mrb`OF8|_~H->`v70@!WJ^#8W;qn`6m(J*X`t2>5rEw+z/Iu6&=jX`vvhb-URrj#u@Kb*YyB0($VHCC3^DNI>NmY^)vJGRU-Q-<Op+H5(I(!G4i-5PEGM5<=QP+</+@6Z4;}#&ch%72;aZ!_YK7_zW)L!&h!k{@EHpBCEx(x3osbW>FsDxGvq<V`SAn`9>/f*Bs&GW>eHcL`z^gfCJ@ab&>zYQ+^*^b{0trN5&#GP@9ps70T}8J2a*8g2rlRF;`N3^0Wl2|GSlt)zWS#U<OF{X=<g(N5(Oy*{SP$Q0oCy6/_lHd2_rDh79uP4@$M1_5EkP8>gAv_76<6l9Sa5/_~@$y5d#_B*s0#%_WB$D2h!3t_yGJ8_80&1`|I-^7Yp7sCSDf*;QEty9RnQf1Tp*WJGt)m"
"`40AI_zxZ>Gyj=+zyKzdDqhnO4%qe78ztH/=/}07tlY8f_#^!~8st=r3nyF_&@wRe7u_-{oe/47M@Rz}3Bo4/Cnw(<bI~)p^*BWL=GBxS^fz7P2K^N6_m&>6;I<h/qYlv/B-pgyPsHXI^!5J$|JNcT>HMIp7J(r%3EJcuxf}uoHqQRT;_yV3/~Z4p+t<#LR17Bk=HVzdIPVlC|0wB4x&Q$n&fEI<`LaOg9O%I{=G|_7)eRu%{Nu+0_}eS^uOT{M5Ce}KMic;>`V0Fk{{z_ND/a+h/F$~-DMJ>y86^x0*G0q=(kuTh_x7m10r%pkOfIn7-sUxI0^rHvdKA+x{M5_Y;KF5f5h2z=2Iw!v_Yxy86$/wz3v>Ip>H=3/FXJX5!3+f`X)+w$tiJ95|269FAp!v2BIWDQOfMA%{S`PT-233vu;i/3;Wl1z+$b!)mb~u}I>MeYUHVAR7}(Lo4fL%BT(=B{<JWzk@CFVE+ReKi0qzg><lK^z^%CRk0NvyJ9P8Bs|27Tx1P&e4|IP{p|L*hy9w!3Z^Znu#=HO=t1p@!`Na-5V1tjhP-ZUu`7uA6dF!}KV00SfM`MmD!5$r1C`~nva>eP-B#oqz/0X_By`qK;M`S$|Q05aMk1|bdo_v$(O3MUK(^7G&m%o7#c5aJaT5epjyC`c0v_|*Ey8W9KiBKHmA&IQ&Y@Dl(N^ArW`9~ej4=+t#q1o8=^H~}~L_Yxfk&=iCM^*8Mhz@gy!E/AGq%=EGE@6p^V@dFp}0QBzi5E%s>vg+FJV(`fz3C|5b=IAnSG%NGrLJAn}AYbt`/}h%u6YAbY;l*Yq@GlBue<80I3OnW%^acqWzsj)M1=4v4+RP0N2J1f~+yM*a*B$BgEW5ek+Ymha^5z5QIY}}X>=Euf<;hiS928FY@e~{j9PKy{2i6|(B<o)c;_$AP5(n|_`~Mge_Y({Y/1}Wf)JVYK75u-uHyH^H_A=_5+5Myv6S@Ru)fEHs!}+e>>K$GN`Wj/V-%S>R0ju*gDBIB78u=RcHXZi*9496H-|4/@^tazP4iCc&=KM&39kt<<*D%ZP68tXz-9Z3F3K}vOCA~NtDz4DrzX$B~-8u-o*AeIkCJqiZ8xi^n^dIT!`qjx%5)K{n{v*lLBpe>(DckBte*=+{>/4^f1rqe=^w|~;0ILn^E-4B0_3r*LG8hW_@i7(QKGQzv1;gSZNb(a&@#E>&@9X#NLf1#}6&(S^zTn{eCmFE=78TM8CJhl22/ABN+~^77A>+q23o/n@(DTdz4J;h<m_hXz+xYrN{{;+^J>Q1_{2=U{Ef6T}5AuVk=z(Td9SrZyAr9K7@oows6Ba2K6EwrLI~1zK7x&@VU*QG|`}uKyd=aqj)*!Y8sNWUk60j9B_2Lg-<+gD}y3zgXDaP|1MiaB^@8%=y2Iium0iy`b)xp9a1TG@(3K9MHH{JsD79=g54d)Z7EcoynCMf9X0U/6Q-wY!Z-WWg!!`adS4hQTE^x+H9f$R}A@9O(A9}`dn^)a/m3Mlsc3ncgU>E&2P1m^Vl=*>U^58f39@$wDX760>*Ndo-=87nUb0}9~9KM~IU|KjNU4Hq-t)71_m4GaYf7ux*$uo(38@a8<IGW-@k*%Sr*IO6H^R1*gUJ0I2rE;5KC1SJLc@BlO@C/!Ft;0}#57#Qs=C@lrz2KY1x5C-+;_S5|x+Svv2j^-8hvh;*/qxOIO;KF)JNjDQ%@9GQ-3A+~s>_&>y=<s7t2bT!<)At_oB3B^+MX=>P0@()DS*F=x`^hES(L1#;2^t3oH{!w2FZP~1;p5zT^E<f$/2G-!-Zbax7y91($sRix!aV/Ty~1)G0_P9m/SCS=H0JB{)3*T_A`2)MN9yMPxDpCC@)QCW2`4ubEDQwqAtC(F%^n-l-{EbZo~#>-AMVgF`}/8EEDYcRAmH#kFVX47D*fXYAN;|mMafhIA{yHjEd(qh7}@FoHS+Bw{3dnY)T-$a9}v+m5)mHqJnsj&)62j!4&MnH1nEcCALkJR-n$Ot61N^i"
"<<uu}5e8i!6#E_X@cbn8@AyX%{>sZG7P{XB0^lD11=z;89}fl/7ZBw0+|v^cDEA3o>f@Af;n5&5(AnPS6#Ied5d8xv#0eu37~szH)a3Qs{^<hY/RWgW_UAtz5)9Yg))Oq`&IiHf*%Rgd+%m-7Q~~i3-r3e&E(rA|0U|ct(@Y`^5bF&32_yP3>hz*ICoeKO;pB6e4It;eGaeHn>e+EB{nW@A0>HK}B>LX`Q4A^#(D)I&>)>TM10Xxj@BH=H5B}l*7&!tQ9OXO*8u#t+{}US<@ZkqM03iVL57#H~-7okR_Y3$E+63(;2KVm!#17cX/(^h};~R5I#TxJX1^5oj{{AZY5*Q5h4;0ZV5zy%O01oO#2_X6e(=6!p-te=(F$W4LukA7*@gm/s&^q7z<+_Dox!&>2_TmxkKOZ160oY8r;Or({@aEstA_giUx$DFQ!tKZY`UKql0sl%RFE8He66*s15EI|s>Asp$__=@0;u=~eL>{pUt>}#ZMBEPx1_<ZJ9T`c}5gPKpB-G%*`0U8s-x~MKE#xBI^X&@XIse$n$qeW43-AddGR#B~2lxp3K>EWQ6$;y-6aU+=^E%T>8Rg*F_VgtH7wz^9Tr>Q^{4MAC;R1vg@(LKye-!TlDfbQy6$#`%0nPp(Mh)riCIG<NPAaka<=W&yXlfDAq$<tpBnJ=R^40OrDM1tNEX(}xImG;9-Ax}00oX6y#x<(#2h)Kl7WO_D_3r/X-uyHPH}4MP1^OK>wd64v=+CUILE<i)8r<j!!s{O#`7j6Y3mdEY6&$@v5c/w|=*P)!-4NOa`NH7-=obWFC/c7aHV#AORu10;0M7u%_4q369qaHK#*W$WA36F65y2eiw*R)f7}E3bx)K8}+sgI|{NU9^`uXH_$/1o~`TG>WJn7@p1PKuN_4|P;=h$T<3m6~g`3k}HEDrD*3K1~+A>(iKAPolA`WN^A1@`R(^y~Hi_ty-&D-+<k1Sb*J/^g;p`V%Yr3I6^OC*TG9>&1OB11r4*Apz=(!qv(K^&<48<N}FR0vhi1_TUU60wEa`0{IFDB@F<<2mu~N(CN(&1^D0^#sdT/2>Pb=4&VhI6V@aF93TJZ&jkDV>dSU&8wU/Q`Rynd@E-*oDIggwDhEyW%Jt/w_bK;}ncE6u79Q+3<dO/V<Mm#K{mcT40z2gn;0K&K^7o}hEJ6mw2Kep!1_&(6As#5g>FLi{3TVX^*8A!CCL|9802KvJ(aiJV9T~b2%jMn*#2D5Uh2+u;Mi~|S1|Y%37c*QY/W{eTDOw1>3nca)9=mhgC@3fQ4eVA*;OnG+n)3JP+ZS>w3jh$(7Wpa_)Bh~z94r_9=$BYb=+`(_{3#gv$1D`_1{n0>De2eCJ^ukLH!bkfHvcUN>oS8%4Ye{P*%u)r$/TN7uJR7u2ou@>`TffS1qQ<Q%;Rty`vt<xAp+$B{sG@4Kl$#u3M~i<Cil7+)+-DG_6*E05FIP+2>+}*SWnR$8UOe;9M29hot>n$=hbE~@3|M>/}}CW)*n3c0uaV3Any0e#2EM/*WCCk8h-^T6Cn%+`t~UrDN/r+C/k=P=b^rL3LF1GW(L&g0URhZ_W}zP6X6K_0R9qRQ3D;Mgb^I_^Cjd48Q>J`_W}q20rLaU<*l1m+U!W;5d-Nb@bZD-zt//L;N5OJ=r2_^>/rjW9wHJi0S)C3U=fcP<oJtB@9`b~IJfR0/W!%lJQu+2%>dv87sbEzH3R;rCI0%v{4>_-J^TB=<i{rp3<0zOKnn=41@HOtC*SY/6dNnq1qt=s>-vgm3/`GQ4G0=~4e|N_80+QB4FTvq_QdWd^zrH!JNxJ%3mNM13OXPx9o_fL>L-9Y4ix>N<OZluDf$sM/s*8__v{Tl5d00mFH{EBDHs{^MjP<(H3A(D#2e8a-`qp>0xt)|_74<@*6tw~@e%pJ2<pzm7sx9H;<q3Y-^@b$4Z7x~OdmMS9Mcfk-t0};/^r>c/epz!^bH=U778gE7C`hp4HX8!-O}v/^C|G{<DzCqt^*V*%*-;v9thha"
"|G4Y@Am7dw<s@t({o(x`0sR/4q#@-M%f|2n5ApH!-OSPD^auk3*WS_uAngI`#qb*$ejFn<o%JcU+z9IW^W)Mw2m-z2-Wv)m8W8uq8z}a$Am/k<D-`rYO4a8c%F/=k7~2F8J3K8LF!t/b!VK@)@b=-z7OCa;0<o$+6bJwCN$DK#0N&B^8zK}b$0pp_^7wZd8VoofTh#g%0O7S3%rYDo3bP75UJkVr835||yZYdi+26S91keyo=JiZR**XWS<KuK%<|qr$8xQ~!FEviT/xz`h+Op=DybK<N3=fbP=nRD@BH/_X0TB4|W5oGM0rTHGAr{&|6D0vX;@wsQGNjtL4fxdy5hFDl)4j_O^k(D^^V/vA+9;^Q%YR_nBp~tw^%NpN>ck>W0!1DK1nBb}5Frs75&/Y7B+m}aBK#lp)Ck9KDnR$=_esA$_4(7v<@H^6-ps(j=D5^d><u>y3giv^&@!sgKg<)kG)*rL5zQdu#|ly56DH*TN_F2W^gi0a1Zk*25Do!gECl)*<lQts_7n/M0V45E&*1CdxXvFl1jbjcjWP<a9=BAz(e^#%7L/NdyfO1S5&Z#(-w+otA<v#kFa#$&_>5IK3(*n@4;/_vyblLv9T)J@@eZBPxC09ZFdlpP(ar_Y-0mVML)y=<y-e*a$rAp#)J*`!MgURj)w/jy;@4cMzc2r6>HL60;`44$K;nx8)#dX036lNG/PnRy<@&-$B)Z-TMjgy9&$Q1b@Eb;=k}N-T*Xe((wfi0#AuIpFH%IUp5vAMC+#&oG`<=t<Ztf2_nh4QA7+kH`;iqCk/TjRjD+wtW*80ykBP;97_7>>5<HVaWBP=ifL9C|^3Lg_6LLn~*G1e^656P>-H1-I(+`<2S{h}Z1`8fmE)V&`w^bL6D2sIz|A@gql2p;^$^HTch$<L!d/`ZKe%ONW9yXxoD`l$/I-1OPh95@*P;nR_9{oCLF;$uQo@d5bLL{Tda%x~@y%(eZj$MFd8@!AdvB;B>H5dku&*#r*@XZF)L^9=Z@_5TMqA-ohsqWloTzh;Q7(>R6x81o;T{vQYu12bqf_Q3ZVHU$ev4btu;_rnOh-PY=v&HDk@6C2jo(q}bN4DH+@GXehjyFa$g2d}A}-}t%qwFV!{AqE`u=|QMvAvF/N(iaf;0!6zXLUf%l#z)b>yam;bG8h9E#^S8a/L)fawFG~xz%6((bF1Dq=go4FzzznoY6&q7@!}+V1k2U<1L5l=6_^S7Ef5Jgp2^4d@$+ur<+_(K+XeI@{^ME>-VNmP&l&#>{1YrP77X7S7~2/H;_cW;qX!oX@<@w4Bpnb6BJ5WpEgwz#!N2eH5%Kd;6ZsCT=<(f348Z^wDdtY@=H-tY3f@Kq=lz|~D#8~c=BlJ7Dcmf{3i;Bn=iQG=>j1uq&hg{pQ6erty5tctHZdGU1pwqa1>KAD)eryz1mw/^_Yc$w58xQQAqW5U6xFl_3-Q<0;P-3%^T6aO2;!C5(*55)_{2R7%IWki9pLr;zX=nf/p5`}<GfmF&jaHXNIm5s*!%1F10RP{<G+J!!{9y;7BvwiDOdahFy0/oJoH)A)Y;h7@z>n;72g5h_7MW*%l-5+B=xcS/TS2}Amj<7(*ypj`RMZo>CI#!5)UZ{{p;ky9}gq&3k5>K>zG#=H2VPj^!MfyA{9jg<HSy&+07Fd>D`rI*x</`5ZJNw)A0}lAn6R)3+cZP;~jT6`w#ws<J4qD0tYIoye#Sh>eIAQ`u^7s{o)}cyGIZN`Umk8@6ZY^#o!$zED7KAzX$u*3H/ms|6|qNGrs8w*~Xtu@d(Hs{Sn6{6bl%S<}H0z1TYKg`TYJI;rxce_yJ}t**6i|>&j*w+1SG9J3*Zo7rNE>>)3K$1Ox-r7yB|A4KUj52o|aMOB=59;}5zqH4zY^&+xe(_Z9Es5grB=A0Y$$@Ept;DgFsC)Y}LaAKezfAQ1}h)cN<LPzKd1;~@ND^~381<IJem;|y(m<gaQ!xb6TPDhCGvKM)GO^7G-qDwW+bH@_qHG6n@VG1bs("
"ARH16^b-LOz!Lk`(&5k$5FIMi4I~690s!&>5BT{9{u=q!8U+/#)fD~{fgTzOHR<Ng{VVqZ1qa_IC;hD)1K95M`R5r15(gX!=*mqr8rS3r_zd=+1py8*4/m/R{v-SuQ|}uE{t)m4{qqwE3-$a86F~S0{sZV31O)jh;^Kfr8tMJk{q*;-947`6{|5Es/{4;v5FhFd3@rW%(H7;(8PO8rGVI=%<^OeJ/TGZb77GUO`Scvy=;!)Uv=DXg#QlF8`QjM-CH^lC2)Xzr5&HT=4*uiN{O#fE9Qe5E4KWn<)!c&/`5F)Z_!tHfF6uey8vpp$5f<6PC>FZ<>;^1KH~#Ac{x2E(IS3j9GV-~{0R6cDrzR%+`Xu}42*sQZ^9<bF&*Mkv!xl6pQRnGL`4JBl*%Zvm4%-=}{tn^w|1$X@1iCgg*TVk)&p_`P$JN9d1Rfym#`5ne;May-0ow5n0~@&z^XV5dx<;>X@+>FP2ntoz-Sb}J9Qp(HRwW9<+~W*e1/z;N*X#qo|Jm8mK=VUI{7Lo%trWHofBzmV-JKKwFBLP=Y3*G1-Ve#p4XfcM1_bE^;T)Ak-SkQ_CLPfW92wor`u/ij{284L5Z}fXF6b~W`NaYb5dQw>xf3|h7Vh`<5;u(N4l4SU1tcygP6X@!I`QsRC-lVO!~NeK_~$eD@Xvb&w^vCS{~XLKGSCPZ2oK/A7!dB|^|}})@-Hj_@-*86*v!qX0tq25+}0i--~Z0+RLu7NJ^^_b1nR$k{-(L2&K~q2rOd>Y(i7tH/~J_88`a7nAM4N93Ki>!@8QZC))W36|DV_T_f6=y8v8T_<t2wDOZo)x-Y&`X4H`ZK+W4/dIt$&t)WhlKw%|3b{2Z$w^hy!$<B)DExD*_~5&qjTBn~_bDlruP^a<me0Z*{*==L6|{QKcK{;}rh_tp6cLY)ln_6pL>IV}M~`w;dGFA5|Z4)_THA{h$w$nE>8{>`7;0`XD!9vAe!00~~#z0!aCO!om4{Y|>6j{xV}PSXVW&+&%h<Jv;m8~MHs/}/eXe+V;`5LX-v>H2k7RNw~e_%!Dt6&VN$88q>)3+$2KEa*WT>Ay)l<l37_${O;%8p{P1SNRdjK~B@-<N9N6`yJvTu1XL%05rYFA@/`Dq7WYa930BpAZ7MV0QxKY1v3Et(I4|E|K{RaC`1his>!GxG!fIc*yy+0/7kG59ykvd3*#&<_M#*)3*ZG3-mlb51^5Wc{Se}iN(Vso/YA$t=FWKQ<sUPi-N-)(=D=Mb*K!5>B/8jHOYT7N4/B%=EB!q-njJ/w>llSJIsNGv6WiF*LZYe`7{LtwJS_`3*z6(V_`Ki=^aaQ&#U0cZ2<6p5`{>`i_RReQ+|xtc>jFtk#NlnqKcU;G(X&VS^AWCPH8Ab)`P&8^2>!PS2^SJ0xxV%x5Z35Fp)dk5/xrL1%gn$c#QH`{(=Hnp=F)YL9_|7pfhuDF6wEW#IHln>DIV!/;Puc-PYIfs$23zW6W9%y{FLAR;M%c-HOxLF4e`>Z9Xi13`Zi;%Bnja*_m3&)IQgOG@9YTsEzUF5z2e}#)%L`wy4`ywKAry)Fy}Bl5aJ/t1c)H)2FBoHPA3oA{yhB#srw9E#Wv/r+Nlo{06^vw8b#Tc5-JKGx)hwe_W{WL/dh9tz</(U/2hB=<_M3/AOPj-25T>Y0Dl}D{M{27IuP9sE$9|WecG<z<qC;X;@@bS1NIH&1tSX#|JTOc3knAiK)Rs)*C`Vy*bXVs5$!7(`P9wa6&)lmELNoJE5aqu_DlKfE#xN$1k$oD$o>MZGtsjO6$r`jHq+hu_uLBe>BNp-2PO{tFw{iO!_p@z3Ly/c4$bCF_~F=i2NkypDSsfl_3j$|6}1cg-rXVc05;vxFXIdVIRG#R@f{`A/Oz>KJtZ3`F!QI/sS5ia8WZm`{ROz~_FYra3e+47E%UV=2Hyw={u<Q9=@zq30Y<Aq2K%$)1Qq)q**GNR1_Jr}0R{T)0=UOFL/)S}(*ObCFTTdT>DF^|r=ETpy5P9)RQ2c+t=qBB"
";@4$d^V|Y32>5l~%6}*i$|&#qV@O5r_2o4/8za{pBg7dt+v*`41J%|)K1kHT5*_#tT=29Q3L+~S+4CLECk@ALtL-rV*U$vg/|CA{6WCn&D(@c6VB!_~;>R9zA2cEi/KDEG-n%IU9QYFw/>+SQs1>rh0C2(7Iwlqc34s#_GW-c8z9J&Rh~4TC6s-<Lv!#&c2L8C~`R*Ln2rFbF&h7I43s*+mF7L_j-0MaS<^zH`1=FD+0@dV<_{^CODg6%>=f8DM{MrT+5H3IjG7=-/y%_&bE6n{I9jjj0)F1BnD-iee@+4Kt1`O+<;1aDv@7MMl7}+xjL;b583FSKFLNj6Y-%#xuEe^u=ODHS}^1E0J6X7Ao(BA{$Bi+dm&/&Wl9pVGuwgj2D9H~948mh}#_ww=VMKmSd%^C{<4)+M(FE$A&_#Zm0_bFO8@&F7a3or}|Khy6<DJ~wq>dId%7YA7V9_%aT6c*qU@6rD3/@BS/-2vz$0saf$;>9LS*#t88`Tr#l2>Htr0N^VO&&u)&4IS6f^8F@2s}>mA<*/CI$p73I>a2B4{p0NI<7ID0{0qnd=m=2-`RWn54hkXQ2nQ_/2q)>i3J@v;<mPH*MKKB#|HlsRCG_$T@dWD;%>B0j`91g}78wQq{owi^wvQ>cBN937!V=NQ#MK}gDCpti$J62v$<BKK@vGSaDjKKh73;RwH9Y-9A}Fo(!RIpPhF%jHCHC^^8nWfw_4e@s07B=S5H<SSvF-*K8yf-)754}t*&(F$O&bID0/EjXb~)_FTjiYQ;PpdmPwxmLE@C;n3v8q/V>q<EJ@oSKaLe!lI#z!l9XdH=&q=+C*Y67r<hqhvF5nB&^9niM&;Ps#ArKm^v@Hm|uN<cF%lHVay2%J3E>x3Q+XCzi-7pF^{^tP}DFqw<91jB4()%6$/1UJv<oI%87wz#a>Gp6n0{Z=}ECB-k<mgBb3Z4ol73~r8*$fZw^YRe)AW<vm^YSA14>tuL6-x~VE(GiX^uPQFp0m*o/RC_7nfx8^Akfdz67d}d&Hhgq27v+f<EmwA0|4m55/70x2_NkU4H&fm;<++Fx%&hq73VH2&+iQ6@ygsu9~=3(=jvls_2V<83H<u#_z5yH0Ol$UC;^=SHrER^ve6R~1L_42*(wn2<^sN75~||B^XTQfx7i!G`}rI!AqXD!yyw*Y6aoSaR}0;qD&rF001NZ^4ABA&>a3hn{3i56+%e!N_5S_)#3~L7zb/fp`RU<^;PQVR0}Y_)G0/c~zxfFC;P!7f`7-L<*VD%W+4CL;_3-FJF%DY){l4HdNDmSH6Z!@E`03hKBKj}bBmw~r<;PK17rrM9>$Z{^^c/T;nz;tQMe@>Q#5cro2hjZ=!VJ>Q0r=wh&K&nJD#|e0_7DsX/Pd(07#aQ*{RQMG7X>iVMCL8z8w$rGE4u=+&;@|s(@oI#/QsJ*$`r&i2G|><5b+`4K`IEyzwq4p00PPbIP1U4)xWtHFZ&OHtzjAT7%LRx%KhT-80+W+w#)PRJTw5*;ObjV4Gm%-VfZ@z{3hAX-SHp*BcbQ}1;cV&8xr03kogTX4aBV7W6uHo#Kg`g=^T6sALJAS#_r%7A0J5C`O3lV(/xf+=KiHB-wp2j`$yFp6XOvV^!WkjCMV^s6(imWSr#>x3kn}C87<S`_zN)iDiIXK&)WUo%-am)68-EU5&hnO1LFMFC)5HJEFIzM1K}Rn*YV%%EE_!D=DL(I$j<I^SmkK+{6Hit(G}-K>f3Bx@Z2=AO83qr4Hxbj3C#j8A^ivq^aj@t-rM*108k*o0Mn@JGUBqS^7hjj_a4t1DE|Q>sQaf!7aQdc3eg>YGTHAWCK*D~M$AIe@BT0_Hs3Mx)Xy{W^a8&&5d;8ZDfrym0l!7n5f|(huO;`sMhyDt0O|;G12wA~-4Xs5NIFwr&i(n{fByFvDMI_I!t&81FwMW{2_yyV74i`975oAC7o8p80SNK@3d}nQ(*g3`79ZCf{o3&0DN*vnBKqCZ`StfBB/dOW/w0wbBnZv#TkHQv"
"{Ivw~KixLiLt8/54gLZR87{UL`1Ba_#rOI;C=g@_/RhT6;`B}VzZ3fa#uWlQ3LF~/Gxp/l;ktBqul6Jm1tz%N0|VmI`P>i`=HRwV=;JFp-xmwn0|hDr<^q5}Cmr_>9}ej1@bmo){U6KqQxMq-2X)ir8M)=*2N=B775dWzImIBu@dNws4cHSK0wm/8#rpmQ1M=+Cb@IsU>*ttkArKuH+Y}Yt4(lcrJO=QP+QZ5DD/)L&APP3p/s86a`1WV^Me*7KECHt0-RPu63</3v`_mO6+~W-mIw=Is05in4^D5`O+a~Y!Q$XJn0Q`SGR`0;{9lZ4L|1}fvBPaE!F7|)pRU-rU$NwVgB/jEBwzl~E)A~I$%g^31I}gy0$`3LT82{7_AJ)(a2j<)T>ivp))~_)8Ax-x(-SG)9$pFAcKnDQ#3QZXt-0!/Y*bW;6@ZbdEP#NUF@9s_cvgH^S4IwAI&CBgjqAl*}+u8<>A@m8_<>dQ0-W&0m*aj}c=>{@g_$@=S4/<Wv47WoQATJ*@>HbT0>@0gQ#Q)bW8Y~LWNe~;JR~aYFz(W(!0@@F|Ff0lrWh`zk^{E!BVWaJ/fuck$1gaG!Qz&_!87(864y|;@Yp1xWRw&Ubqafs{c`Fek6|Fag#/V7y;fMtBfh$&<q%KFQ`X%fvcc+akos{mWZl/ke1Sy~^l9pE~3M#uR(4%asMXtE0zZAGC6{uvLktkxQAE*hgL=+4_U7lbm(x#W104XCZ7AX)YxTA@y{u*s7ekU8K#u_dxrX3q4D62gy4lG2fW2u87Q4GVTv!RWtoFKL;86Q(7^coQ=ha@8_BBeqoy(x^Ytf*uwo*g16877x0Br0Gct0M{{Ln<9=#H%E%J1Unb`72Q*Qy@zlM46{5(->3oQm9@f+bvHbA1K@^5~TMkqp23GYo+_8N+<(j>xYPRVXTv(WUUXVfGT*YrYMps{/f8nHlx-jP^7(}^`e`k{HFmWv>;l6qNR!|qnuqY)hEdz)fo/X*s5fzdaS-J9Vj)dizIKVQ!V@}H!CZu79);R&>D<t@vP0A>5#MYYaI0%#26AB02(;N)fu81up18<GZ;VMG8uRoP#YT=dm2j`ycyRS791!WAR53KyBZD}ZyJpnBpDMKD/NkGT^U6hSsEJ}-WdWJIT/xnOBwJO&=LnMjv9X%!WbGF`xzY=3=lOeyBJ=@Ivdm&tQx%-JsF1^cNv!$H5mdKwHZ;w#~NH2&lz_aEF0Arof~r)M/lie;{9r9vK!$U)f(&<d=ZT+IvHyjxETH!sTnOA6B@4=dmFhK>HT77G8xw!q!_Xq3mM-U/Tl&N8X9I9A{sv%<^2;9t{Nj64IA(n>io)SC=cQ+2_0V;ZW/6#lNziUQ5v-y${C{=;QeZ60UD|qni/Mbbs0Pyjv6%>VHhVGXc{{i))_e(FBvcx!Wdl~lo_TNA{ky9p%@_<&Kda{xfom/<@;qX+8J0Guoxv7h#K%1KN$iU8X5H&Fd0P}lNihy/~JP5kQpl(<o#Y}8yaF6O&Ylw2^!)WvK%ZLP8w7itr_bW=)Is^=*WH/_!}hb{sr>B4htU**Z|w&0Ve+k7xV>k3GU;L4B_Vk4ZH#i8V3wB4+87%@97&G=d+f2</!JL8VD!t5A/AM@Xx~lK>))S5d>ua2>X@v{6_ox3G&cN3-S5X5cv(~<NS(f9|-0M#rXvA^yl~x5!=wh-YfPY`~epe;n{/=;LmyzAN=I9/M=v+{1gid@gny003Qbl_yGee0t>>1@aqC3<iK7<B=)-LC++nF_~0B3/ScXA7e)Ew*h=5%A0E/5+6)`f0T~+E=mN028s!I~5laU1B`{P}+}hIUA1UYl{5x3uFYeOW^CSQA0sN7*&c*Q!@7~oc(a9j{;TE7nNBOn$/vxg=v-uqVAvg%(0=u{8@5js|/2HYm)fuTI9oq{0<in&i)$K5}-AWg_vIFU&`t}a<7zrJC_v75dEG/$h4Qdh!>LvR$&%YAd!zi!x&oAc5A@1xjAJ9}2%<*^l$muxO7542%>C-fE_@=VA"
"7$YSuV&4fB1^-heS^pumra*;=B_!zI64&1S_bmG/#%<I_+f86d)/ZVhBET&CGPE095g`P#3HL+F{|4+20wu-z&-wqz3NTp1nAG=/r5bh8z|{CoB#^r}0@EGT$@l%$8NO9rLnFM#BJ$>;Pygcc2<o}=`s)t<<L6#(8B/X>V^-;w8UzV6%MKPYWDOmn73i%g64LDc1@La)*6I#GD4s{@1t=N7_DB&i{1ouz2h1zr6ZhUNtSB>;{SW2q0S)~U6WHJT^#cwWy~5{zDgyK6=+v`hBk/f>7!>T#8!Noi0pc$O1OxB`hYax!^bGvYAT|<-@b47@0_-CWB_b6D3F#cy>l1liJ=k=!2OsG8w*&*>CdvotN!A{`<0M)#_zN6g+WhcA@fQ>h/}!;Q835lF1Nq71y94mO_zn&T03tQ^;g4u^6Bq0n@b>+n9AM>*=dOTe<i&Al/q4P2<hXGo5CsJW7zP3z-W~>QAphPVG~4aY{1O`onj6}x_3*s$CA$XV)#<bb5ee6&0|i=~6V3fp69x*;;0j;N4g5k5zXjFSsu;EJz$eikz7gcs(5D=o4YB6!0_4W&@5%wy0e}7z@(l67%G%!%#Op8q6YmT02)E>_#q!(auoVLl=froqAto##)3w>PUI+Z^^upft%*Wug8$;{k0t6M>C6)E=%qH/k5EnP5&{i!J$_@F$Fe1exJN-2~6dVXG{srmu$l(Lt_B#9M^YM&W{n*F`6$QuwF4`y~`S9X2{1p4%>DGuxbNDkn7NG9u>mjI47Bm(jy#8<903qG@;^2@Z<pFSN^<Z!HBSOcx4e0ay>eC-|A<CV*IygGaw&BYfx93$E!z2qZ1e*jT_!bPL{tw(E<MMz&_A4v/75f(J2sTG1_w@Gy!{q$LIp+fK<r8{dHW2t0DCp%0z%ktEGfXAy>G6(u2<L*#/@}G1%j5##C4p8WZy(F*3QRW{oa5i}4e}2W/3MZ9AnY;j0OtV^BrS2=5z8*M2rCR0&/APVAI#_)7w#M)3@!j2*4)(_zWn|w((LHOCjs&e0@/5G>)Bk94fYQd2rh/CHA)Be9SHlU_4XI@3n)74!Wu8{${I{C1K$_158MH|(e^6f=7ofkN8T9~DI5LL8ZYR)-eXMXyvh#<7w_dT&-9@1HZ3a6GF%YJ%L%/hE&H<p70P1hPyGS)61WZ#{lnc{{qt1b4<fZJ@gW`AE!P<2=i{YN6%QdL`t&yk;0Zz~&K}|N`1279_!`CbA1>5iH4_8(0mT&mCH>fn2QKydG#BCh{2$90GRqL{E%MIk/!QB_7a`va8yx&I1^FKh8SK~H6%`<o)$+IF{~9>g^|IM9<k`4aHh~Ku>%dq=A^9vL>c31l{O;Pj9JTM+8~y~!8usAV-3$me9Pc0k95o*d5-r{oBT66&BKGR-2HnyH2+!TP-u@IR%{Jot;H)(|5W(vx=nG~U@(0fKCJQ18AEfmZ<=`GqM+q>AA<Aze1}5J883y*e3or}_(EC5~1JCg0`tI)K3k=-h_v}/pH2WL%3/`C=7vKmAE9nm63JT/R@dh5D$*~gl<=h)h7bO%%/S&rD7!&=c_Z$;(5Z>CY;r+Wb/vo+NLg(+{@L2*A0QKJj{S^!s1Me^h=lyk8Yb+b^>erY/>D`-B@h;+_5)UEJLfrWFM*9B&$JPB2>g!KQHU|Lv7sV3nNmcpw9sz&O^40bH>lA}z=nZUU-UjdSGUWj*4D$d60MZE-4&43X74F+d+o$ab>P3l4@z4A`3C0QYA|3AB0QOK5!2G)Kvpm`lAnm&p_SpT>`1Jw&IP;^U1~Do>)bI<Q@fbTY/^N!&@C^j<0~5=vAb;Zf2qGQp>*/d``SutO3H${l=rFgM(IpE^_vQ<+Clv>YvLWa}-nRqL@(1WN0^PV9{s}=3@a)qNB@H9&;L5CaBIpuC14HlL_!Z^&DzelyOusG+B*(+Z^E@N`7&#CJoE{ecCeHZKwe9@FuuK)T8b<`c6BTT-Ftq$d^(zMp`a}9PDjp6D-d5Z&;26q4`RNZQC$%aRe>;E9EF~7+"
"Mcy(1zYpQw3k1~*r0&fr()2Ll<f6UkBET5=<*tudzG%x-FXRtK76=oF9TYl<4+*&<DN8QL%S!3M_$<ORIp^vVAko|F91kKFo>HVM1F6p_F2kfUM8Wy%vldnm-7f18r|QTH0Rji{#tvT)+&jfb1Puxk;Ksot9H25OffM%THn9W*HkA;^=@&jl1r9g/{qicW+PfnW01h;c_5{/a9NDB43quVW4fK!/1Gw2SEF<-^81fqGel8N#<gb){^V8m^{Zu#b84ud+-uO`b/2Gdj%LNoS+sD(<7yY/%<;qNQ/|t^ED&qdaI~CE*LmJ4+DJ=}Y5;l-J_BHM07!=OjZt_b*_bt}FPt4{9@e1+o^bg&w77y0|sq-Q#)yUQH)y~W$2P/qR<0e{s^W=<MC)n#I4)z6<6r&}=%M=HT5ZUJp>b|==AKei/0}8yu!V&IJz@pqG3+w6YGVJ3EB-NhrDGb93rVUQ+HJ&#jH@qKW1LWxbHy$g^22}SB#P9k&B^7rm5xAN6>/Osh`7np+7;vmB94iUB6b1(GRevDmBsfYQ3{39`MdK_y^6t)0`N*!~>%ur@FV@q(%Lq6Ar=Pjt%F)U41wP#A;MsX;HqG>->hH<p68WqJ>F`Yc_}uC5cndG/9poy<B^~#!_CXl+R{|cs(i!@_3Jto|RtC|otM;>Y^%n%U$L|&DIgK;R#pw;4ybU)2pY$WdI$MF%4ey3T2lX)b0lW|g0q+g;2|V{0/0z}MCe1A3(HJ%5/ZGGB7t`w#`Lig/0|>|81VP%>|4m`mWO)ocBq$37Bg6#k8_N{hG}Z6j4V2*P!7~rZ^9Dl>/0Q9>OO^uqy1)*&#lqGPq$mlfHVrKt>cnPKH7>sbQ5ZZHsR;x61=~*%u=*I{Rt*z6-U|DsDKEwi;n/M3`wHpG0oMT{Ar1>u`y%EI*CzPY6b$eR1/`ZUxY|7xAn&OQ^5!WZIuQ2w6AdUC%GlMe@ctJn0wMJ8`1Cs$*C_tuD;~Dq`9A~CF6jhD`|mH(OD7u`%=V=V>FHSi_#Zq51MA51{uBnx4BH;D=H_ef5#-_U_YE5o@Xb=l@z(9)c}_>88ax}@/Q-Uo@#O6nJsa=A(;Y()e/TS3BNIeb>)<dP^1#vf@eK_ez6T8S0|UGm-vQW4#S%T&$QmBw{qh6s;|wuN^7r<fA>NwJ9W5H{#w5r%@$!KtH~8)z3=F3tBqKT_&-c*o84T&#;R8=FA1VVRLHqsM01v(r<*Z&wFxB4f+4{)V1|d27$IkJ~-RwmlR=;`h-30*/1lO}h_7VyV*2~e{0`nI9t^^kw9se5-3&0T(C@C~e<{68E=kg0<9|K(R3J5IUAqy5W%K!KS`ur~N^wdAR6Bhj8@%1qtAsGzn)YHugVM7x7A;q@M2K4#i;q{4>^5zF2Q~5JR@52<M<maMm>BD_RBH$718xj5D9Q@7HGVJ/h{on@o{1F2y<<mETM;zY)(k(3*@Dv{!2@UfY`SC31E#W9283p>2+zrDXFAx4(ATZRr5BwtQ^Ftl=CL#wn=lqpH82kt_|NaCbe-/%13HR(S+^FXAy4K$h$L/OT^2/PK=-ris5)b1N3kT)<0Vf}<2;_;n<^E|#CI}K8GA!8H3fc;e0xu}Yl=-0F*6RY~_0;B>{@4c/{PP6y-~!>r5-0xZKJ4&O%j)*#$`IT!2{+T-G58`1_3IK3(<{y-4Eyl@Cw~MZ77*P18XFcV+f44pF$0>(5Bt&>^wj19;sk6`B=mw$/Pw#(/2zyAWAjoW0^aWd(jzJE3)uQ1E;6^>)#S-C`84>r`xf#ZCJ>=!4gBa7wFlm0r{)mx0o_4jHrfs9o5~{W@-rzN;JvUx1S8tvG9m3W7dUAI4Du}T1G@(^2RG/1+(i%B9^SS7/w#kn+3VBBHxdNQvl~>EN$&S03tj5X=L}qD0~GP(*EH51%%e3-2Ib`f6VysC2M+5RBS#VV*_i;fw%PNyB=fE/KHNde2H^4Ks>/6b7akJ|/to0t;lOiIDx|vo2m/LAGacmG8UmpL1s>glyCw%CMB67C"
"G$jZ6/q~tL5f04!/3e5n@+(I7`|#cNAl}6%2mI+OJ0t>/8u|+D8So;MEg65v*z)(ssT2VKvJ*zt5gi}w(*`gk-~k=P@Z{x|RVK~|)cp>J5a8ec)ZR7AK/JjZ2<3!1wZqrw#5x-35*X>nyDFvJ`QY=O/KT=q5-r=t|1|X;`1J|;)+|r--(}&#I%x/wE&B5I%-Ue)-yh<S_tPjf%o5$i/Z+kwL9Bs7C@BLB^z8B4Jy|^R/=Gg}r9;}C(EUFZ0xtO0C+qU#7US8%IVaxe7v;ygVC>uB+yAoJQSuod^BWfl=Kqj1#~jZO;Ld^xCKv@Z{pAwk5e^yM))W8q1L)x#8u|qW>b7300uucQ5hN`+>E(7a3>v-u0SDUb)$d&Z/t}T>fiUY1{qpbW91Hai=i`iM0|5v14AlqkDf06P0zC#aA<c9b*#hD3!UF/4^1Kq$G`t!03q$Pq^7i-{@C55P3i2R8`1L5h1Jd*w_s{ar*Z}#}A^Y*^0Qw{Xx~K09;rV(`2Ok&*22&UK)#Uv5Iuscz0R{dB3NF/S>fVEP+WHXQ_4NJU{MpVzJLu-(@!tyfD(nUF4*nz{vDzi-{y*&75)=m7&JmmR4;Q%y@Y4<YG!!fj8uG{S_6Ai8851-EDF7hn2;`#_AtUVM9rOgt>HA`E-3#R>{ErOz^uYQW9Qh#}Rs8x0_7VLZsbMk|F~bw=6Ziv@0r)r8`4S4`3nS(!@D9-d77/NUG$bHnBkRQzG3(eD7JnTGZR!F6DjMKVA*J{k{ypN~!S*NQ#w$4C77PO%3=owM5*$SqCH~zm0su0^{WkFCJWlZY;Tl/&3Lg96;ir}=5%f0U1|9Yr$>O{OAmcOm;s9zw;jM03>++6Cr3fS8=js<2_wK/g)fk}7w1FZk1QhTJ<l1*S7wj>h9uWiW$R_3{A{pd8-2X1x{s!rY65XWu$3x56!=%sx;|h)}1K0fa&6gR~83_ZZ@Y~<0%MT&b2s9q!2-z9*QX<vH=/f;m0-yr_yZ/Fa*~JaCA=+*$KKJ7<;q0QE(9kdh0MHER`7ika>&kbC<;>V9{vh+`;M_fg$_5zp0v!i5JSJw|)~6{M5C<K1J=mKbAusp~)(86M3jzTXGq(dk-`x$cBEB*p1N-3vvknIM$L{MB0PQr^_A)BcI4|kwDGTR3yy+I><Qv3!3i&be-{IJ+>a>pw8tC}&GsA)h!CVWz-vR4HvQpgY1=hYn7unb@/VdQjB=CGL4b}|%I0psz<NuN!{T_iKRVB*sAP>=K8Pcf@03bp+Q1$cu_dF&OJ2b)Y*7o_X1M(-;z#9enGbH{Q+X4#g3=y{+{Kmo~S;Bi<6!{quAMwxl9|1JY)&Jl4KluU@P&oEV7}F}71n0l3{od&j{|g2S7+M2<+y@9U4(;fm`SI-8BM#FDOI-~U_A}4pDB1w*0R#}j;n<-U8wWH7_WKGY`q2j4*%tc-2<n6*3Gn0lEcN{@/<JbP*&>0{CM>gv-2UGD`~42#_50-K3u)5~3D+O^8_nGkO&ARt5*PCq2PWJ7-S@KQ5eXRy1p4P34+SqC1keWx$`3n39RDc45)ryA`q}XI1N7B0%qa8Q;^Ss^6Mv}$2;hQG0QLLq-{siI*%~tS1PLVz&H(WP*}+2N/Q/q0Ci(J8+{MWeEY0<e2M6}`5!em+{I=lO%JvR-JM$3!5zW8$%hN_23HbmA{rMUF`{dRo-z-(qLqc<+@%QLS@ZbYE$Vu}w><A<66XNkZ=h<~E#V`3Z_5&pe#=5K%Hr3+vD*F!R70(mM1``ME{_+~_FazM~-4Pz#8|m5~^CsO0<<UG%G5`PezS|Kp0XzEqD8|9=Umw@~4D%|}A=b;I_mKhV4=9lT1<RW$-@p4D3j;2Y7T*ZT`VuGL/pXiy3kyv01@^;|`Muc{Ck_S3=KrdR8W7|N7T(SK@=>(yQU3xh<_&R1*#rF1@$=pJKE@Bu1QHMr*5C8Kyz~_e^x7/N-s}tA=-XF02I&qTAI7{9Ggcs/6v^u_+J74yP_#+{An@7Q$^uR73K<Qp%@`Ne"
"6czIL2;87T;=B58{x#z40X`4)Ex;Py4&l<v&=|PR/{m}D6ypr^4+PrT6ay$DQ`iCBE*u/PE&cZ%J0!`j`P=io-xMJo@)-{p6Ohg0A+z`%*Dn>ARm=13*asjP%PA}cAo=PE1^=^|OfliO/tb%rF@Nhd#`W4E=;%QxILiAQ1=5BRRV%>dAS3(v`Q08XI{dPK9M9M67ZvO|*X;kj/r|ie0T1Wz4IBaM@JKZG(dyVR+ztBS0`WWu@dHjfG37hv1^fU40w@*B^+o6m3mVoO=AU(eH-F}ywh71|5gX_^A`%J$-2@p6Bj/Wu61E(`I4B;TApy1B7t<gXuO{6N_#++y-M{_z=GusE76~M-J=v<u4CFNAu1XN$X6Oq{C/Roa+!_VFEC<}}ElL{q%SbQ`MKV>CC/9D58|vyh8}y(x@;789;uud+L9W~bTca^L-VrwNySoqa=60>U^XKmkKq^)4{UjU&2o3)`0~q!=B1jk=I>DXH{VN*h=(Mj^8Q>Sk6(9BV4_WyU{5S|B@wi4b!s;p0`~n|BugvqT1s|t@+dcrf=)HxIwD<4G$<c)=E-;mz=gfJ8uMF<X&q3Zn%+~Tu+<2@az3K84O%U_{8^`Jh!TNpd9@p{T=o4=2Bl0Hf6W&n#OSU@#*zznjDDw-h8xY+3!`w+kAskryE;QQ$Ki<i$%<H5C^g1L91vvvBI%3W}{N>Hi2Jyiu^xoC|5)U`$4%FNO=lg;nQL)npnRVpI8{z%m7mNcw>5!OL==;<3%0%)4F`oMO-Q+L/l>GUo;H/EM/qA3K-7>wz/KBD9lJwgJ44I<!6/>2j;s%R-)zk~%UNBz*AsZgm;Ojxc+6(LN;aYVTRq6bt^7j0@#lr132qGsf3PFDu0l`W`8Jn=@1Ly6f>B5@hugWFa8{;x|8kyhw1mYxG0_X@7NOSgO!RYS}W$p{ZH7W<G;tq#@&8>DDH@ra1AFLI$Qr{G-9Vrsr5(+y3EhFs~Ch%SR^DG136+Z2O_$l>};P)/j;2eun!P6fb1O-_-`2>-%20u*LU&b)SJLOmm+~4&Q9Vhmt>EK``/teY`2r~f|Fr*<_;/(dx>h8W#Mh*242OK0sv1B6nYO~YTKouj(3MWOO)$H@q3@/@nrSd2f5#BunPBH!++0FaL4C<s7+/a/1{KHZB;M-ZhAKMKv1U^s(yY*(x@ayi@2SWD>8xHUB6%hpBJInwb$JHs^+#Cv7P)q#^!VCm02vZ3aAi41pf8s^o>CR;06eRcy4f*sk7Wf*A82tFB{q5i{`SSzu`|bVH#0gM6>ibv+$O#Ms*9GVD|NJm8O2gUbS{=-Z(lOWP/|Aes_$DCzT@UT-BM!Rq/T6Bo{p#<r6aw+-2=uTC(+}e2GvW#Fz_0we%-zW9;r6O(9yT7zBlRu&`tU3Oq$DWy`yK1)$tTj`G+XWtJT1Z^5Ay#7)vCtu>9t-y+Y_;<=I(`5DFq!T+wJ)b/5RGF2o&>SfAA#{/Qs8-6aKr+2OuFVCdfhe{|e^c8x/@g@W3k9%nhjq1^eCl9up<;(UfH(7sV>z5Of09;`xhDxcJ}dAW0ka0r;`|y8P@A$TlPS`Y5==2ny572O4w&1I`2t*fux)@E|!73;L>!2ng~TFvH^U_U^S6@XiUp/L`W~Amr!y>AIJJ%<Fdi7A{!o$>Fr~=F)U|_3|>j^YkY)6!_cyF-ITv7xMYb7xWP++axUR2<nv/G2>&y3+(sd3/z`S^8NbqF$N1n7yJeW<>m*L`Tp$+`&JVXz*HpqDgEl}9Q|b@C@3WN`tj!e7g!1OPbd}jEgT382MjRM^fc-Ym;=b|&lcp%`u-9EWbZZ(_T@aR6XXJIM(qy}<Mo145;}e=_&+%RA=9!%A>MT#5dMuNKj#63DNhJ279{n/7$>=o4dE=DZ@wt%@xmcD>&s(k3myu@$PNSZA@mXi7(4!3u-W>s*hu*D@UA<&A0-mq/v>!82GIKHMxZeY(9+u<Di7fK1QJ/AIMn1C8~Z5q!vq5R<*BK6_XY5Y$2HLt&hEF;#nb<4#(@_M"
"1@qwp7unzb3FH#/*)cF1wN2dO_V~jLzBlEq8R7BCTC)5m{6zQM(fbq@0oc;#8tNU`@~h>RX9@!8F2VZ-0~O@8>))YN`Vm=e1<-c@<^W>9-_9Y>==CW%&H>e{HVoo2M+Vw07TNDK_6-vJyu}XH0y8Dv8PUfHJI=Pf83F_n;kbT#KGPKSAnhhX{`|`=_}t(y`bQ1f_Za*XBJ)k=@e&xyD%bzh7VF~r&jcJSC;M3~0rL~!{N(8I3Ni@q><3B2+O{R)^B@<vAm7=5CR^(25A^Q*9#jb(1=f`=3)uM20}LK9ANn/a^Cv;)-sU$/2K+o65aHnG<jrh%49ocCu->{G)w<vI1`I#}/vCrU3`t8PA}Rk74Hx$N<Ro-#;Vg_3^#Sw{CdmBL0Phju^B*38|MU;s_|Y8;/>d!uT+c56/{f|U+4K@8>2+A(0x|;y{@wNh_;^XoJ{b!BCG9ZjBv55UzVQef/Tc{=0^$}fQS&21<KkUA/~DWz+%x>~IvgwlA-eAm_4nK#*9!Lc@CXYnLQ4*$G9C`x{yz8jMtWj$2oM+vHPrMhD7yqj0{8L_uLC5T{pQjJ/P41a#IF74(Sh;E{pi~y95f&b6ACK*5EeBjw({~9-wWQ@>)2wjXcRy08w0o1H0L4el2jx2^}-bc_{|OZ!RQ7ixkJjsB>;!Z*4p>J8|awj<_;h5#u&yw5m5dc81Mht2NMYr&f`H1Bl/2xHbNZ/K1#jX5#Ive{(sxo-8wQ|#I(fL46Aek!dnK~GVuL0u)kR(wRk<OQtc-|E&907O(4(8!!h*<MPS$|{Ui5MElwF&ILHk+6Rh;3^dzxXs4q7{`~M6Y=gPgZRNNK}>FAxf6Wb*cwAebI_zvZ&Q!4%F)E653N9~~^0ua^W7(PJ/`PU^40VICAL)se&0sFz=!8Z%t4Gqoi5#R9P^#t_^-|02t9~ILT{Ojry{vi+g9VSC42*~9d6a_Zw`4gwtSl$yn<n4u$-3kZk*%9{m<l2c>1<`-f*cKJ+H01aA0Wp8*1p){Q7XAG6*bgH9=k}X8-UtEs1|a>N7%}lI_4U6XK)v/|<p/2;DirkU10TfwNCg;>JP/QJ0P`{#_sqsQ4<McUya(/h00Z2^F98bsGw~YxG$aBJ9r`Z#6bTad^!)%QHozqb0o<=-==(~}^Z>gWvMU>+/p*64P_hJ_8|x;j-vABy7}-1K>DX#>3/5Ve0J0$H8mc-%Nz~KD0})/{2haYv_$*RY9L)O<^$7yz2>e_a6GrPQArIQ~-vQeS_1psj92x{5^5-x@=%s0E<<A=tBG=*1u<4rxF&^peu*Mku/e/*n!N45!_#WE%B!4Mj2P>xy68/Sd|4HrM4;+6D0mH~N5W_AE5yBu6{9xd}CcfY>lk^-n^)n%_*ah7I=0S5vsVnOi2twY`{V>4FL)-@Uz2m(7QOh/|w4guE^<;h-=;vi>w2#Fn614x=HS)J1PADA|=owkF#~|b18A;B_ND}l6*pLv_;W4++7U(1q=;Aj@3JcZ{SQiNv=J#Sk)L!`n/R+-uA;<mnul(>54bKZ0{HP)z%J(|{y$*{0%L~!p9rNJdHxDk%0QL|v7w^{}8cZD3*(lWM+u*P8N%to6S_T8~&lx<FCkzna3l0JJ1u7Zm86pZS_!tuL`Q7(_@xuiF6Yc~@)9Ve}9S{8fJQf7|AOJ+$ALr~5y$KNU5e35Z93J/65)1p>@D3an^6%~SEAJE{;M-Yg4zl/|{}}@d760xi$L;2y6!`oU3L`l_@$=ZC7Cb8w4IUXm>Fi-x9N@>%6!ie<@d3rc0TH$B>(8`Aotg*r(D(BP*y;eu3J~@X#P{^@4ipa*z~vt9(*dli<@cgY_Zt(>00r{<1^(&>@euy/fgisI)BXl3&/l9_X%_|X&lBzP1F8513G~qg@9!5Q&@#Ca02s~f9~cd|9r^C^7Y5b|A6G^tGCLFn7(U*c@Zi_Tc@&rI7z7mRh&Rgs+367t;1`O37r5J6^y%CZ_7Cg>10z}3BM1O5@;_;>(A;/pA{C_uEa)9XG5q=9"
";LKw=220%^F9IVF3H/at#^Ap4+5Hps9|8+B*60C9Blze>2f7Xl=k`c0`Zh2H3r^`RH2K`H1p@IEr3<aq3PBFa87u%%@ch;5)/tc#K;N4Hx%f78EX4rW*cj0dSQdX96$T#q=ren4x6(i39^<F-1@9dRB=|q+2C4YN#S9bqx5x;/4<XS_=JkSG`VJ|>8RaJMA^Z0D=hnJ${SNmc/RVhr>DFg7A_CyR5gpwn2JLeL4iW7L_(wPs*){mo2Mogw5*Y/@6ErRS<O$#=F*pb24&C3|3-Y7&3ex$>3fTl2Av!88B|QJj!u9CZn+GyS2oVkO3+CqDKl;YI=L;>o;2C~}`uNNh8sp>0$nsvh1PA3D_^u#8{_N<a8Vxt}<dkWK@Co)P0`v3C+sWx13*qw+>d&}NBGTr|{_`dL{@;e)5W^O!9Hf-_4qZh69W56Oz%tts5ns&Z_0cE1zX40J{#8lJ2<6KVxbXA`(&DH0Ht+x}FdaA%>z5(}3$4k#/kQTZ#DO3v`u@2S/NBTS=HPrOBrj~*9{R!_CP(uu-p2JhKm#__6iF4t^&A;y<lkYn!TvKc/Lix|_r=%eBndXx2J1vN/q(HzE2@DM*+<uc|0&NtU_sX!<MV%iyz|#5*#}>O{S61zD=Y=<JPsHx4JvaXFg=0JRTQux6rJ$!W6BTA(8Ip|{Sosh+r32c_4i<}UfujU)Yat}>j$}$E9#aJZx;K5_6Q>#;v~pbSsMk=)AqXg5+(FE&IvIszTVsC5Dp$iPRsHCnZ@(*-T>y;xTY}E=g3>XE8z05B{>sQC@cQ>F5W@/+YchZ+0ZsbM#U-JFzhxe;_#qY1N^rO)BnN7<@$!eP5M0u=(0)u02CM4^wJ6(/1u})+!7lfE7T|&%/PFD6y-z0`QbOk6j$=5%(Dgj)EPb*-1H;003+oG@!=9i^fxpy)Ftj2H2fzRCk#f`A`Ia${94RDH2TgF0;8KwYyD;47&jaZ|M&v^;JSBh)CkKFxY`/$`3&^>8Uhy/3Gy|~CjkFC`sfkv`T(!`QO_wVR{H_*3C07YEb<Dof/dVJ==~FB@Hr16<wR=EA~DAO_xtz46X4;i4cs#L1Q|9A1QXEc/Fs;@*f#XdB@_w^KEk!}4dQ;s;^%@j/sVPB%IDn=(9j^x2O=7t+9&;g4jTSE4&Vk7(D5<669xL@-r)Zo1S|#@3j7<^`s~WE=L9qZ9{1t=B^v72IJ)RD7xL)~Ekq#b_(smyNHXB&2^Ti$7{1cb2L0IbDg77=BKWx^GxW{@`S39uvMcJd;>J*b!9mb4-{AA_Cld4L4cJo7CA}070Q3_U2&-Y|BL|mt0|4$o2>5p{%<W8CMDrTTF>cN082l^_81&N5fjM(A!2QF%=/xhB^Wx#{7ycVDA~C2S6)X1xrpHPH/L!%a*9xHMDeC(6{VP$#E9n9w1Oy@/JjgN~uoojA/Po;C9UUnJIM5>mE)oay^D^~4FwX7im/^K*oz=n{-s%vdGE%<h+v^xY^{DV7<=7;}<qxz=0TQv=H@+>t`5gW61|QGVA_mT(9O~)u75EA{IR5Q57TuiaOf1S647VA#*%sMfr9T16AfpKf^x`GhnXMJt<P;y=D(buTJma/_!UReQ0s{)`r5yRtw/uiK)(jZ_/KG0I>qpT$=M0Wh`n~*2rti`BQV-(r7MRBF3>}%<2tX()A^*f%FZSQX_nZL(@jLv|JG~{=%P$1rxgIku#_pi4PS5|hJ}N2J=Bq$p#5BbqGA!oWHR|2mA^7WC1D+&Er_}Vi{{YzZ<hf>`AK~xy>$RsZ3D^e#$L6NxAJgpiQ9asW{TJcd77hOLxolGe>58g+`uzU<x(w;y48Pss0!8r}<n0jbvKR9U!K(oA&ZYtSBq`>)/07Q@H~|H{;UB3%0#L{iB@rgy<K1E/5*zFlH}l8ymdFT-D1S2t8wdOp4%JQ21r6yK{W%E$w+G1w1t99w1m_gO>D^l_6yNQ@@9fI{4-Vzz)j94u$pz%~7$L^{L/TfX{R3MJ(&NfO{0zFq1LOY(ME3^j2@duK"
"()qC|6B9xL#UVm7035mD@k7(d+ZX&4IgaMX4}UJSo-Fhl$LY}(>KRT2<n&)cT/I{t<@|&`Fa/yV^fNguwe`~$zZ&MUA=/t#(-h*p*!uWPnk(J/{0%MY<B<3!2k|dF6&x-N@6ERv5bECgHnE`n(C7#N75yBhw!tg=2^}i<8Aco;1}gOEb{jX}2;jyC7|#h7@#4-16cZc>5U=6151JDR3eYkq*-pFLne-h%8!IV0FbCFdLGs8a^9cj|@Pr2-;p<@^1~/!1*#Zpd((3^N00j^w4F3Mv6*T>(00zx7-5VbO93lNI1FIM3OzIjv_Yw9ZD=daR/tUrh>b!+k0TepIKHbgJ;Ouo&Kp7Ap3qUL*`4#o+)&d9f>)C8`C+s5c_SdbX2nUn`/!D/l;s1X+AIRb*AIkFt_X04=Awuc_>H;3_01X<W6~yH=9~rSLItcLvDEQYK^X;*+76c9{2l@925F#X0-tf5{@igV(e;<p;)+OEe;UHel==(u`9}4RA/SvAi_3PF473=>n59vSyxB$}h%Krx|0SfyI=/4xm`vBe48~8IE@f0m77x(P`v)jT7<>@0-@9-4N_URS80xk$5G7;es8usb}@!Ia^1mWux_7xT@>(_i>{QKg~9Mj&=6yVY4!6*93`N#13=((a#_elgD`8@~h8V)4X>eIp>+>w|C6CK{<E+/D8^WfnnB/)%z>&&}/z#LBL/So3r!wmxd(;A/81~1e8(X}-1+3y0w^%@D|0m}zC*VYst_E8pr%(KDW6uD>4>i#EZ8}/<+<J6lm<lKj22ntBoB<jfj#sl~vVHNKLTHQ+X7Utu@5>!$$9`rHQ)aCQqssP~k0O{<oqS(hU5GYn&`O/nNOJwQUFxW}`<pN>#SQi%Z@d)<TJVpiuA=rx8%LnQkQw2pTHwga`Jl(>g6hqZS2+;N9AmijC/snqeHLfd4l^XyhU@q_GBP=g}I_5{w`mrfJxfd@9@X/qH`PlLX/0OOQ`tI}b&k+gQE8wy94BOck-S`pLzC`S26&d_Y+~pzwEjjNeBH#S)1MdgzAu`zu5#bI98O1dS/M3LWFDL/N@5b)(I1BmbDFN=32/ej5y~ywN;`5Ja3/-J@9@Ns{(fJ+sC(7a^6C&!`0N@b{&l(N>9Pu~yAm`wJDFqlS@C3%$-z&<E{Mrje`Q8-y7CI0I`|m|F|Ge%P{^|n)2S_0Q9tYwB4iNei9>RoV9sTqy4aWgK0oDf{1w{)4B4_jt)%xG!QW*1(3**4A/QTJW/}^2(H1bF;BM}1)f1;YwRpb)pOABqlAN%zq7dgS=B+~2(/6UW@`QI<f+}-/W<1>X<{/j4RKlA)3<gagd|1SCG_V-piX)*3PME3Ca!bB>DKG6a67UcaO77xq_P|({&9Wo37S9a{(Bt81nGx)7L<ic/8BmMsavhz6y/RfUp+T<UhuQUAw1OyNP9yTNyEAlC(PTS@z#`//|E6x`->f6Cc&lC9R7whyZ`V//*;s#D6DJl<+AMzZ)P!Hbn-@oiS{I5jxM=N)F&nYnQu|%oWv*H-_5Zo0FA`Six;NyV2_ae6#O1i}IVM(z)2Ri;x6;{yi/@9wM=)CoC`>%fP_xT*f3/Fi}x+eVzBs>4jD*+hvsR~A_Hth026}|oK<+Phr&=HW=)5+vHG$uU;;r^v^4lLa*z9kF|2TsrGvEAhD{^i0u^blVNe<GvO6YEJR76r^A>!FuO/nE$yE!zs=I|M2(/S3BB-P`Ek2i3qB`+*+~@YuBI`OfSA2juS6*$U|H7#bH7{}TBo3;NOt*(miCT@v!rKJ_c^=-*Q<>b9~(>e6&y7!&Uc{RsvbATlHe@dY;9<^-co6YwYU<<B66`t/@rJPFkb^4{wj1@_Al{s/&J9rY3V00}N4_uua#@e;q#3gi&}DDyNG%E4nc5bE+784fxdx)kW/CidzjIx/yE7}rPq0vsIP(mosbD*@=cL^P`z4=i*HDe<}F9P%3Q{{!eZ7IZ$J3*HPF_m}mu$HYqG`w_bQ/;o9UR3qQH{~r@T%I4Dpq817x"
"ty0L_9{dIR1S}`*PFyDh#3vKhEbs;3;nklre>$-13&qg!{UOTM#3C0j@7BTq=%j!Z7TxpmA/vtu6v)FD^)*!0xDp!P(--2uL(>o2GZr>qu>V5Ez!K33Gad!>7#XwlC=jMH3K<Xj*5uR@wd%npCLJ634EG7!CiLX%VmbXDuU+!t_VJs)A`|c5<;x~I3/oR%1Rd`ND7j5T_aiX5-NgU}$KYP|3+9=|D;;Ib2HOVg+6mzK!>gq</X<^|@a6C~<ejez=<wJu_-)@qRTBR=;I7jvD*3vd;>qSzw|`aJ0~T5I^bxdH8sg0N7Xt9|M5h0~|GT!^0z=qX=`P<2`K122INr{$mgiLg&gIJtyfGXPE79@AKd#JCW%0^s`s5d0x4!KO5$E+V*g`J(S7RMHk;/@K6-gV(85QaV`!weCW81fz0psJI8spZ{{q4`xI{_&Y)(sURy%qZ#8!GtB+FT3K8r7S!</r(j>m5t=<;eA=r@x&M-MP!<An+XX-1__0+er=03)%1u{=4TX;F&on>#00{^#1hY0`2o3BKWJ=>z7#$_|^LGEJ@Ft0SzhX{S*Sg;24)%EE(^@Z$HZMPBjhq9k3Me$_d<v{Ou/o58}}SDCq4#2/6Hzy%/Mb/Pczp=hkgeB+mAK{~Q$eWd+ux<L+ZO/5N#x%mL$7G5A!zE!+UI2>/O6FWCD<68H-BAI3N7^RM=<3&0f@=&lU&E-U~c-wW|C+wvhJ(eK^=Mb~LJ72f=~FyPm-Djvd5St&9g$`dx{_Z~Ad8{6gg^%dH>fdy9oQ{LqB)$I<H/|abPzXHL^3$GgJ>Gq6c&=smK69>GoP9z8T/m^GFn/P)ysxGGC3o@;Z_*}3PLiEh|/w#w`-0T$r+2u>5+)xM!%q}>s{1)IRfjq-M!~qrr@aka;3n;w#qTAU8LGlcrqL<~;B-uGn@aMHh0SD{;1`N|J6hias*YVc_HUkvK3<{kTRunK6@+9d$a~Y)596aRx>JBh4CodNR1ts+{p4UM$)&/z>5ZtB&9uy;Z@&*>DAmsS&/0omuRtwQU5gjAj+wI!!0_@!1_D=2VSn)L1GX~Y{1K9~b+4=3q3ccjCPSq0qy8RVBJ>Q8+^3W#k3RLtiAxI!cI/*zIK*ZG&8u$+>EWYi_HthE267LK*>cYWB3<`WtEG|zI;Vg7qst1w{UM(jOM>gXO6~O8F^urPF(ft-1A0z2K7a|rm4(tID83F9~(K;FZ>m6HW(v$x%9j@y67eOxaU>igkR3<_e6/}^KLDw1i6(ir@-(G(O%>4Qf5Jes*%gp8T5eg~j2@(5O65!6|$@oJoxBG5t!xH&9$RsZp2ly5-mI=bS&KDx;p#>v@E-IY-7t{O@>)^CTCI=An@+Lav(e=ja_SG%y*3Ajo-sK-E6&nx-$N}>s$iyt+=/x1!>G7L3*yia6Oe+ud`XO5O`~U+kx+B*40|vn$HWDZ_EGG5eA>RKk4Kefi-Y4M!;NOT;IE(S+;Mrah<Qh6o/uqx#EcsBx3H<ij1rqf;0PyjC2Wbi&2LRal807_0HRuBGzvaB&5b)*K=^L3|fwA-%@i7295AzuQE>E=1^5FInE(ZQ9@&HV**C@cyEH(lU5Ev5j5BRn07$OWM0YC%F2l)%T^bqAF2p-eo3F!+GIuUmq!~g/`5Ctn0=c;TB/|C4N8!r&a9TxP}ED^gR(#%f$Rnrp/+Ta/q4dcx5A~nqa+7lD{=C_au$1yGb`rHjZ+T`sfs@>(r@/NUeLI=%c7!@Ej9U1^KNgw<1Lj>B>H5mOL3HIAEf7AK/1@XKR/}R3;_Au;v7Tg}^^7I`S+Tp+MFBri^9=BaT91zma2+!sK0XZwx`qeW67v1U}uq+|A5Z(3G1p5on0QxQU_rFB#_xJ|&pc_C6zUqM|Fbn`0AFKB;1Sa7A;L3DW4_Wsi_!|oP59r_-/zv3}O#adl6B-^6M-=4N@gzR=6ClCwF!&BQ_rUY*>Bp`>_4w@51jEw<z0mXM+cp3*Mi3@E8qC_+&>G|V2lFTnB_$Z/=(uB!3IPr;"
"`xo/%=g(X{EdSXqo&3KoHy#oWJ^UUQ9RNbX=<z|I$NoqM;/^>U5Cq)vG5;LC3FIy62RQUL{sS)+7UCNJ=C`}7vhEtg{<NU;RTm{jzd+gw0|4v#{1mhe*~ahux5|mcB1+sADA5l5Ar#Xq<n4@N{Rj-*)B_^@{57H_DnbR/`}Fhd06Z@<Cid|YAN$w{{}Sr$6*U1F-}dZ8>M`IsU&ub_^aaY~@-87O@A3E@VD{znR`2c#0vrG176s_p{{Fu%0P+GdvE|$(;HUj8bSgAQ0>7I{Cm%`$yv-I91Oz|O!RX%(7zqjGG&lLZVa_2I2iC{(B1#Mt<Dj8n63qVc1HmE^>fEi30L;WI0suJd{VoasGV#O!7S/Fg6*|fK+7LVm0{HeL#5@WZ^!(QW74r)n`TF<CPWS!k4G0W7>k5Zrs{l;D8P*)L`r7E_/p5#B=GJ/tA@UIT+5Ha<EhEwq$N&#xFD4*f^%*1#^yKv*9N+!`wgue+_W<d%>;6iS*r5/x`5y4~1oAlSBY!b2C%Eqr<=r}31^Mgl@ap8yMhW-oF8|O68sqrU6)XVp5jiB<DcSn{@hJ+#F3<g|3K!-L1OYHI_7Ba;nLY+E6YCY=/+7Yr`5w1D`</yIPaz-/*b*c35Y6i#)xz{0+y=(W6-@|}8KM{c0S@gsI1w-89u2wrFdM+V{6_Q>2Mxe2842i+zyiwhMBnZp5Y_xD+_N+JDkeP-^7ZOP_wLK^=(Sor*}BHkpY#&V#k<s}&+^;JY7+YgANk`MB{dit6$beb5myut*7)}92fEPMe{vQHX#XZ4{#ZiV0;IJj3=-KeBLDIS9r-#0{>QcJ*8cSh2-Elu1Mv^@^5FvxDk13M^7|zi7byuc%MtVA1_|+h^e+F|4fqx8_x|-2*7VE@91`xu3lKu*z9l^N!!8y4@HG746v7by3MkR<_Q~2p%kLHF<*j`*@C(i/79#lT/`/Os`wlhNPyhxo85i~@K;YEk+Z8hjArTE36Fwo>=*WsG>En>_!q*Vf<rZv25(Wba1uYlxJIDMMAM^hS;OS{r`yDL#@c|d+N4>I*1I-KmA/v%j;K*);_Xr*W#pbu~)<MhPzwEaMCc_7``61b>_n9F62fnw}l`H}K{14V1=7(ZP$Hy)>(IB7uX!aLBlHvOeD_v(9A32<|5ehXb>+v#j9bpVi8`%s|56$M+/q;mO/4(~VA1omCyut7;A>nr(KdK6@x-B-x#*!HGq_#rZ4V&aC<QJ4;()%B|BYz${;l6`n04);E2}}0}/{gKNF5i&`{tVau07W3yehd5n2VEfKEF#hi92>U62mavI^A+Oa9q9P71V`&31tQ(81NRFX`_Tg7=;BO~0PMHw@!%5gJK+ou05bph#^Bh$0rnsk/~uvZ_4p1N^Z)(-1-}#3)lLNtKMolQD&;qz6Ezwe=-FU<1@GMB@h9xx`0xC>_u2l%3IPQQ/wAyf`yCk!E/0cg%mfq<6u{OdOl}DRBG&TK{rK%0&4CjH5KRvr%r+RmMHTB#Gx$hP<<TQb^zGFJ4gVH6@f#>f{@V5<AOF<O<s58#^z!4aaW(%AuednzH0aI-@hBnG`~(#=*!UvP;-9gD-UkJ_/z#8K9R;%TK<cYq_qx`>>A$BYJ}&DS6ZQ8KIO`&^+ypfM@n{4q`SBj>/{WZVFeIAt2=8sruuC8ILNO`o`TFZ2Km_p}3LEe@_tx/O(ahip;Ko*2=(~qS78d<#A`A!11-&WG/pu>`>E>+d8yfQ8)ZO(<E#dSz0nJz<^x_sl7w60F3#ZrWO9of*+~>Ex^aT0`+p!zc%<qNZ/Q=8I2=IFr>;+F5H1@$SFh`rfGv@*BJQl;t{Oap7IMdoe@-jEI6bt6*0QMf#_*@tjB{WF=`WgiA>HcD9Md<aeRPzQ27Sj#_20RH8-P<S$;_9JVBhU)}Q90TN>$h4m4JRWY_G&~F88i/_/rRq0DEto^@bUcB!~Fa@)&2+&68C`_FG5rW665tL`X2QrvL*iY6a)Pr3)<+kP7M(J`se5-GycoU{t@ZX=;1mf"
"`eND!2;hl3-~i_2(Gd2vNBJAt77{S;`2H`<^I7rgKqC)37zF_8_#X3V3+@RK2D}By0`Jw/`XIaiM(z47#^&}x/U&z!4*}sd{RiUc2NLe#0ci~_91sA|%KJX&<J)3`_wma84$a#fD%kS*4bH9/ChP;b;URKJy7numAqde%*#`=W4)yOqL^BZKI#FdR0L(HE`RakkDiXc{#R@a97U%lTRV5}jEG!u$!`lT2#!IMH)EdYjEYdj!2|~O0@Ga^i^$P0Q8voq@D/0nB/pQ6;AKyLCK={@c01+__-Nyy/02JKKIve*J8nUg_2NMYh{^QyRD$DBdzbM)T63`6Z{4EC48V2~x_ACYu4<)HA@(UN~<LgRd^}M>Fz7z1&^DibO2ig()^Xlf_{Nncj|4$0l0oDKb!RPw^1L_k8BKrXMS`#dw^wI+&-yr_m=iyT/P(0uX<m7HmCiBn&9O@n}yaoCQ/S|m!@EGAc^cniwE%W~t+$1pdt}@XvqyfRu;1YB@2@MA)1LpJMLdyLY1!Moc4Mg>+8W+a!{{kT-_A4>j)d48y&G{DOP**tC3>$7b2rW@M<$iQmF#5g`Ln)f@E!n~8;l`vJBQW^;0)hVlFyThn5Z1#d841Yp=jn@K@7fvbBV!1Q/W@>Z4+$t34YLspF$mr7B=p8DqXFC>;J;lFQz9)H0vQm;>A#Y6Civ74<g<oC*!CK}9R=!OxHdi(^Df*_-v#|I5(*dZ<N#7h{o4{1`YtR278&UO-x>qz+~N}rGSRjM1P%ii0TZYy6zvZ481wM<KJNl1`le9>7S$024Gt$Re_zY!2kjXDEm0%s2MgLF@SOVY3e^w_1M@AxME2J<@huS)7bZObHtrchI3d=J/}Xrpw<(wsAyXj)%O3Mb5bGfr0nNu3LHO|uG*0X>#R4Sw_UG&!<Na;-E%nz4<<kn2_{A_M$r2};%n-cq4E^N%+(R|{`pg9T)%Y9I@&6*`5hBX*7j_BhRV26AXzLaJ4%Iv#)#b<2;nZsS8<F2T01olb;LM/=%Pb9*G%gM4BlrRXSR=~Y6%|G+{|hk||4xA*E8`3Z+0GgZ=nGI$3{z4#7SPQ{7(g%KHT37f7b5bo*;=2}4+uv5CoA$0E$$5wKs4>X`pf/(FysO0wB4<x7C_eCF)|9&8qp(~wC)wh^82J0<o;c%FT^nc420>>RxJ)M{@@e=>cfOU*3/t;0SPh(3Qd$VP3JAVFw_C_=n;(z6ClOjKKV8y)#dIp-u%(|>9&JeDAX5Q7RUy~(&!Mg+we9E9Uj#d+9mw_2-d~=`4b%SHSZD6Dh~4o/`tjO>9=nM1Ahe}A1Jr>>IF/%%{JTH2{8&ELBlBiuRYWLAwdxuK<;ww6)h_wNA({55%uZ;@CL{4/mOGg2HYlt4ITT%^yU!H-2C%DBM%qL2sZc^KIZ8*5&Xp&0x#_k3J&W52k-g|RVDlL*%a!)88`gj>-CsH$n8N|@A)me&+-^CEBEm<&HN1DHY)w1%P8dk$LT%rj~&wbG3~+!^T9XOHY<O`4HXt4;P$O#0NptQ==%_!69e;n#4q=Z_8;02-R;uI9TX3L&;v=s6%rUED*K<!-1uAK9@1hU{Sw^D3+N{HFf<~%Sp&Sy4bI&w**YNnHUj_r<<9@Q_cIIt_4fD<8|9oE76UO868a(s%idVP=GcF30Q&vG)yU/E+C2X6JuDj~PyZP^Jp~6T#}W5P5d23GKOpxXP72@/{p#NqKI9Jrr{K%({wxRl7S7EeHxU+u/2HMdDw0w!%Nf!v1l%>A&w<|Z0u=}b1|8n-3E&$3%SlLd!>_6p=HIq0GvCqISH<&u2^8WI^jP{+#2_l72o<f!;05rc9tjyS%sB2=yzfXO$o(h*^E2BQ!8#4;4dL$)zYzPH#-I+&(Ek`30N=TW6iWH@7a{U1d>>}8_-(xg/w~!><at11a_Q(T^vm>i9zHR^_t(e-{nz30Tn#uGF490n;`(MOEj{iLEb#6jAp{^DzC7tR91/i;(Cjz;56k!jD)A;PEe/ni{x{>DHYYyY!UpBt"
"_1WJcEAI9m(&s;F&Mpc1iTxkd8Bq-o;;#*@81^#DFShFg*bl}U&bKAd;ly(*<o|Clw#~}n5xgAl5D3g0_1&4oRo^r9/t>{_CM3;&6%r)#0Jl5|=Jc9TGW0j|<IG)f{TLYI;UQCP_SQ8PAo~g^D%0oi*BSN)IpQGc#7y2Tq-X902p{~z4GGrp($EvU-wsbH_{PjD;PLxRlLGTd(+U{@-bLWMl_~D$0ooMx45CB`5)3T}_xb{p-Z=8=n$YdjI3Eud%lRbcE&BQQ!o(<T*03@<5R=`>64<@p2IUzVPYgov7Z4kYK/ZZ6KYrfQqCXwSZ0g%36&;}5^3FaI2MiPd4/VQPK$t$P/PIph/VTBiA/jYvE!_Oc1lJPpGWaqABmY#;;`EeQs!9>f@z/4DBnDj+1ttI-z7g2eE#ediF~cYg/Lf)08xGJE$`CB*5*FP)@gp1r-|-CJ8Z0eY+U()L3}FET(hdRl>G4exzp>Hn<riWl5iG#%82B0K6eTJ>)guGd58~TJ(hV<b2e{<73%@20(H+mi=<MyL@xZ}dA@~6kx|/pJO$0E#>Gno2&{-Yd<LQn#2MsN~H}Bc!<YIz4@e%Ol$2DEm%@6v`8WsfWQ}o$#6z2Ii=k{V_8iV)BE)&_%`RcniG6%^8%`4spCgv0y#4a)*_VwKh3`/w&;Ky>S9P8xxyf#MS{1w;50q_;R863k0M*0N~BjF6_E;$%a5BV1lDoE7o@e&Lg&Lrc<=m>Ng;g4J~Dghu+FZ>nc<FtuKC93c+k`vY(f7C(X@YeMR_68-r9{S(cP9xOz^$EcF;>kysF2@25`RM/U^7ZsF>_(Dx-~8w-^4|7A6S39|_45MW;MAj4#0=D#`W7w`@CW)N6gATi5ex1A5HJWB#vbU{<=Nb7^DF%u)etR49t-de7D+KM$^/zwH|FRR=/D$v5-Y#^IWiRb-Rt|PW5@yk7V}ifYxOJ!|MOQGIWybIIx!X|>IRxN7VsAc*y8QNMYi@+2o)CKBh>^g@bnTQ1^y@ZO28f^M6)dR)$;O/)jIk=PJc8E{p#Lc`_el7EUczHGUNQ*{PpWP-3l-##J8=d/TLJ<3(EZ)8S@__`cFM7+Sci+-4FKu5bEC)*flUQyX4*!zfKn7{XQ-8;iOtow*Cdt/PNl=GYkzf3f}lPP$uLQ-~#/+_4-fy&cW2-9TxNUAlwBD7k|7z*)8|Z/TEX-FaR=$6b$W4J#!BY;}&aO+W9o}1`qJ`I051mU`yZN+W^_~82sJ}D/+iY))rb2B>}ke;_iz)-QFWIF6q}FG1>Fis~_|L)Yl0Q^8EF}1KjNi<J^5w5d6Dp79Tbq6z&}gHWEq#zUmMhB@Orj;-`T``X0CQ2ssV~A/SVJDH62Z3LX9n-R}bw(en!K4*(bpNa+(X*~/t-O2^~t%l/lK56TG&1J&ctAjkFCEA%MT98L8Z#{UA>@ER)N-|QG3*BSIp8-GVFC>PBS/i3%`{w@P15AKZ-O5q&}{V&-F@-+tK+1@F~6DQ5y`KR=/9^=aB*zNHr8>zE56!{Mc9^%&G8tpIUzZf;W5g(x3_1w4~+Z#bwMc>PZ08_fz>/tP{V8|Fn{tyS{*dOI4@DR%gCKCMi0=Q@4/{fC2T|X7e_WTha/O#%CMBw`MV+;J)f%51u4%hPm^e_kw_trZE`uOys>)>)F_3%8/;UZOS9SI2@3>Rq~E8Qjd0TKoqE+-Es9VzrM4&dna-4@RR@8J|FMH2(}^ZN;nH3#tz/U6yg_#8nP5bO)/%>$(m;0<g78z27t_Sx(E{qf~5Ar}-JBm)Kd{1yQf>ELZy;`L5T58nVFARr=|)$%O#1/qX`AQBSk>*a4G4C3JRObH1S2<F@LJOKtK>jQa3/s/*w^pVTB{qYyt$jvYM9M/QH^|I9o-X/|ZDNLUaEGY)&@fz^-/}s$bvj_Da`ScGk(Khe-H3b=Q6Ic)%a{gWtOZWl*9v=SW@){#cH4*XI4-oi_3=YQp`6ntK0^lU<O)tzL0teUe+v(9X;RkqK(HuCrFb76C+~gEJ"
";q|av#@7Px%/p;s6Y8TH`w!>eA<VGhKUE>2<HfCx1tR>AvkmU;_S=S;f9&$SChL(n7}dz-<Kdb>@3bz_)9Eb-M-(U$2;Hb(s1(-n0v{d9CHyZ%QOWz~|1IwZ{cHw55D5@M1X<nJ80!z^5d%3i0vibrCo<!E6g}k*>Wzta0SW}HO8@rc;@Vwi>f5)_9o)>Z57R9d!`<~@^y|n4As*/L-4epl^z!uU3HAUB6f)Za;S+B/AUfCx3L4o0R4Ez^7#RmLK0@+6QARxT0O08*BEB%hJMHPb)b#<KD5N0V*ctW_5mX!R*-rK_;j~nS^c&$c83z#h*V@xIwixZ*zw=wm<RNNft~~zu/1dPHKGzoZ-}V*l^!}Ua7Rd$|<m*Fsi|{`hGC}bX/@(g7GPC#zU0eMj7{VX39s=!+2Kv>58o|1x/|nSk*}NX=Hvt|&9n_&d+u$hj3A`B~!^/QDq%UB`_utq38$IB|-v<86rr{zOYVP&$66f|L1=F|X5F-NPz3D&7!rCxU=>Kns;<8kS*dGEcDAfJq/+O0G_zL0v*i9r9fA;kZ/_r6OTSW(1)ZZXW7`q7Ir36PN>f*R0nkTK_F80L^_qe1G1T+`m=J0K20vN>O8S&Z^;}@_r`2s-u1~}HrDKPod4I;/q47fAo@j}bL6FA{G2Di/7KGZ$`8x{cL8`=P|+rRtXvHS!we+eiP0Oz&V/O`#^DdHsr5NW9H3hMFw^F4O@1soO&6YseuCKd5TybR1>06N6UH{&oi`v*h9&n^}p)5RO*5ZyibGvXKr92*`K;stsOJ59z9F8T!x|J)<50S^NoA>*kV>/SY$WfI`u!wLr2`3m&v{pAY#@C7=q_X6`40V3%o6*%qE)+zD$>)K<~*EK5gEd4|E{qqv<BPS=*/5NqA_8<q|!}!|`1<I}r*RSsl0^kS)CgCFS5%vE0@CAP%`RL*e5#P<D1<-^P|LErjF6/am9t$fs-6HPd1ryi-^a<;W{~`7-2l)8_`v>6H@cskC79JQ3@z)^#=)!qWDe(/E@hTGm@$m}~02V9sCjb~E#|irF4RRkG1n2x5/Uyg@xm6Ca3NEa!B+V#F;nR/;7d{#H02bLJ!t(G_+(Q{^s0(7qD#@`Iqaa(eB;0bt=9gihx5_E#;>RE*Ai)Co*&*%x<S9/jG$=m3ME(|`0i>40wHnmr^82O!vFFS6^#k;8`|H@t72pr$s~QCA&@VCTB~fSG2W/_Fb}{WAK`zhH4hJGJ7nBe-^4HMP<ur`YT>o>iI_2i_8TJ_Z6*UbR>ezKg*mLYk_{}vZ2k7x9=KNGL4LR&U(-zIR901M!B=Y*&4I&XB7YZQJFYO=2=iVZa@w*q$=>r}|6!-D;G{S}Z9QzO_$mR|v+SK0xrxp4H-p(1%D!mEk88`^(=<6GeDCO;_{v09cDDwdd|HRk3=h8wx$L;g{C-l<F6WIE_0o2js9vuS)<fmCXAFJrk)fwzD7YYvMK`$YJ>cCxS7y#_>-s`9l9Rl9pC={C+7SG@Q|K>#+t^NGs!4mBt)/{$f/PD3d3kd1$5t|I1T^IJsI|~^`*T&<BE!y-Z4*>DF);9zs5%sGf9Ni53@fQBm_W&_8^Z5C<>QZ1<%VdG)_yhq7-^w5z8wLKpJ_kcA2K4{rq%%SS2r(1TIzsXs0x%QxDN`5XBjU/35yYXtt+R6b;l/m-E-NcU*47dr;rOFR3G@Zu>l{Z#^QRm4tKwSH6!sJ(6c7_3/tv@77ZEKtA/8$%95CMx&LANF05lCHMDG(aW(<;m`N;R55fu8%4&dGr9s<tB3pCyp<Lq%h0q_XNG4U4T{Af8YJQF1A_$vht4-(xL^~Ar<{SF!U`yvVf59bv6_B`;U0w<2|#^>>K=j(k|38DuNCj$5ue/vvN_5$xF;gF7A-XQ7F0NCl$^5Y}`ALG_E49m{|;tY-w1PSrl(kI=5_ze2=wh;P`9N_fg9uMyt2nO{H2o*Tq5e(k+1qnRu5d_xp*9/E}0~`7H^%Kns6}kiTx(oo_*5mU57&8JI2<eS#59k#W"
"AsF/4^a92e`TQRL8|(Jx1|S5C<`;7Q$~+3x9a/h27~TKxz25x)(G1)_)Bzp~MINOS>=GtE{J`C^*7p7_=J0he0KDiB0}TS@58oiq>Mm$(H{=G-/sz|cJNfbqobS{R^$-7|2_pa`GP>4+0n_xl<(6#w1w9$Y=j3QN1}zs9xeYfo3J3ZCY<88|K^7kJ_5if{!uRt4B>$fo<^)wVJPO>WA;9lO<=^^T@aobKyaWU+@CX0r6cPjj5$4;vkkbbi0ioy82/TH~`vX8T{s|-j2^JLxAodmp@)rU$@(M7m*2>q6Zr$)ztPSk@Bk|iK+$Aa`79j_70xTCuz!DZ779/xvJ_-cxRW;AHN/CK*&mSC75eLXp2<fBX0|_q(5GnHh^Zf%l{||IBGBgk=D^C0$z3&|88G+/d7xUA**UnH3>cP8$/<#HM96c`JB~uwu0~+BO%|Rq!+%V53=G1sCE#=0q/T/6_1>%$p7a7C>z%Sns&GNzQ`q8%!w%/D^-y;mv{MYr@SnmAb^04>72jtN7{twA3z7`k&;uTP8GzT/x`_1|G5gz%S8&CEoGztMn!us@2O4Yx&J{su+3>1J293%$e3;x6q=fIi{@b%dB2^--(00agV3nC@q6bSep@xj/kAMwQZ3>1JF0S^cC;@WU}2Yvz|e-!fl6-M9L`WO<S)UhD|*Yvmf0tz_z=*ezwDZ<O%/oLUQ`A|U=@=wq|`Np6lDA)cfFhd=/{}SX2HOvxX%@Jcq(I+ShJ0{017YQyi-Tu%M;SnP>@ZI4P7cb@lIsNS<9LoO8@!w+X5(Clh77!ctK^7u^>hEG-DM+{j*&zGi_wF9@1JBDwC_E@c0#VN@/T`5B14T6BBAD(O4hjDj{VGQA_ZK1Q3jFUb_T<X^xHlpQ3IE3/u+RPp0`3>`=)%f-0pANV=lYJN3hJ~)Ay3--/zCOF<+z4N-tPGK2<NjC&^Hd+^ufkL*6-%p2`ZoL+`9wC^E2G;5&h{j|LFGd`|QFbD+mM-OU=kC<O7v))GG@4CNkXw{QUUsr5Yd~<oKgL4Gh-GEKlGh+VS<C3l$p)_43xu53$@4/>va}^oHCa6%-2I85r~/-PZKrCn6XEGaxw(;m~|K/|~$y*1{JxC=0{<0E5aa*+~N=2nP)d5-`psLLThn#{(`X%JC2V-2oo|_4r5Ff!_xF1_Dk4*WD&1=J+ZI4L2Cu)Hg%s_!un/-r4B~<K}Te0S^}w2oVbi1|sbp{^9S>*7w3AMA`ZGNX!T1`yuv92sPgbvH=16/xY~u%Pc9!1JK>~=IN4V4(ip+)cW8g5!K}&Cild^0lNI}0RY;/;I^kX02txY`wRQy-UQ~_!2lQ5=L&FTGq=#H`5N0J`a%Wy=;9t^E$ai_`w7$s4FUQDL^k5~MK$H>Bl*b~8Y$iz^0L$e6eBa%&i5(iH-YgMC+$J{>EnYY{QVgl4COKk@cFs*$LjYgAItyr!_f%uxJ#BC@+1ig/x!!qBO2lV/1$<`>(f;h9R2tIp5piM<G5V@Cbuyu73l^P*-@$F#oDd@|1%r(1Ht!i6bJzFH4iHWCfm&H948Ue_`0|-FBS*e<s@Zk10)+26A2C~/qIgj#u4+#2q_%kzT46EzQEqF4*VeI&N$lX0V5;B$<BgJ4C5T*`uQHo=-gFr>-us##~%bc{V>GA94+@H5B=EI<>Tdj#0cO%^d*1bG7<of(aa6{IPBIfKK3=V/v4J-Bof0F$;O5#JwW0*;_yI@5IZvY*#-D9Eba{O54Ir4-YwKX^ZDoj<rc53<+Ni`6ZH5E&&|*0AMW)C>hG{b#smcR9v4L2`Un=H=(w2y8zsULNj)FMG6W{wnl7B{`_|OVusbL%A1gTj<fyW7somlL+@<p0>A(d_CG-)cl@#py9n^RZ1Ttlu4-eJkL1HZ`8n)62HZ%Id91P6!=Q)Wl$$`BRPs9yJ<LZG#<{O/l`^_lwwecVh56&0U>fWY5Cm_-e4-MG-6bTOMC)ML6@(lXK_6g`06ad2>3jom@^C;Z(8`j{s%;cZiEi=KLIS{KL"
"CLk~^2JXbKBOCt(4Z6DPG9MT%G#&%_0u%Tl^N|GR>ejPC-|9s#Am`M^FT@7Y6Yvo9{T1H>Bv2L=vLWmuQySO}>=qbnL;Hm!*>/)*5%jzrOd}aE38u{5=mUsg-{;85=+IU}2kq`61|AHr{WBX8>*`Ks75&Hx=FD(R>w%ak1/zf-9=6IL+4Lv+9{3kp)dT1L-V(_f0RPwC3GvAMNe&YD48QXN{}c5r_u3TlBDysr-vSLM=Kon*8u<d8=<^=`2^st$3gR^r9HJlz0SX<N73a|d`A9Md<nf#-M)CbBGx!ki7$-v6;qYE|Bxo{WnF9;97YES*4fV>{=e8w3(k0X*g$o}hC(r6G`|;AuMD5xW_2>ZZ+|vjIf%_Wu<N-J^Fx=hTI37Lg1k~EqE)*h|<N=uf/3wJ)1o00b7x@wU{{YnZ170>d784vE4i((k`T!im6&4x%=lz~`{|D9vAm$DRYQ+BWEEN6-qty+^BmLvx-}BDf;O<x))DiOS`u+FF<0g)I6#5(/BIy$<1o`=}@*(B#6W;RF@A&oE0PNe#-s%N`>IFx12O{F#7z+zRKIaDg1^)m3Ar9#SHE03xEY{`r`||Q2(Y(kK7BmDf0SyNV9PR%5BmpWj=>Q^M)DZ9#BqstN`_TX7/|bgv>alA+#p@L9{Q5t)C=-)&$0*Jd;RsJ9j2k=7/J*|z28_SI=goa#S@{m@J0{`*/V/YhD+AKY#Gd6V+UrPa0YJmL4lp|+(Dh0zNgePDa`U>rBqI#Ny(|41Nm;~^6TcPw6Iv9Y4<_F}1s)wj*%Q/*`1//4{r@Srun_dk(FFjp<m/S4r>1<+Ji7zs3IOUq/4%x`xj^/}6$CO8$2SxZO*gP}FZ}&W*Q=@(5bFd}Oy~s|^#tAV%U6L0`3F4>3DEZKX9d_08Sv{2)FL_S>f=-b%;20S^}$/t<HBlcDepoVy7=V7uL8C5_%8!q1_lKU6y/3i+3pbc{p$zhB|zxy2M!&)$~*om>)VYh_W{`}0nGKy<O*yH@hhqy/vg68<LZw~7}y5)1Qh}xFUQgT==C9c8sX{/`y2J__y-E|3/OK6`Tg!By3c>645#h>4&g)v>$;Cy1_aMs4EG}ozzx|6xC|Xr4Jz!~`x83JIP@qW-USy1J-aFT`XT)ENb|}47WMHX2NOAA`5C)J@GBSlDCFt(_RCzi+}{!I2*5}4Boo#!$^{|~1;Tnu@Vg!s*Z}Kl`YH_S_$x(P-}C;!{s~kHOzFoM5!(c``}Xkz<`igp0T1)%1|j7Q>GgVf!V4Y%7!*h%`t~&&=I@VB0O{8b-{r^k2#x=)o#^uJ%*j6V1^*_<2`j_*AP(&%^!FG069W|s9AL<)2Q$#p9ngXN0@<~&3+x-#94#N!`{wZatq<V6#o6f`y6Hn0`vd06@goDc`zspDBgf111~=V_>nw0s`1/rg!8O;x;K7%`MCj88>LIEtCMVVj3p@Kg=-QoK5eCbXOEv}K58B4o0qh$A)!qmw5A7B5^Ox54`ZWj^Mdg1A<MduB^u*T6@bTv6J`XUM3>ucdy$lfz3hg}i9}wx-O!v(z5gI-C=/A_n`^r8`2dUk;#v2|csuRH)*0;9g2eR8W+$AKW@Dj<PGXv^H9@z&e{_7Ou^d1KZ3<8yJs0*gmBpn+4<oSsr=)qn&5&i-1<K(GNwFRIW#uF6o@*&K!_(tpo@(3&cJmxSJ<>VcJ*f_-A8WGgj@)7XR+vQu!%<Hhoq$C687yL5|4!j8W^eGM4<_Cy*(hDULMbQ-w4f(|4Hz3f$Q4z)px6|wnRl4&K(-q$}E;7ahK5F98N!HZy/TA0W_;_>XA}A8V5W^!DFXsXmRKz3/1~xw3<=Hk%6Uy~umLUfA4H6s!ElmOAF9rf44f^mBD);c{3jO`j_Y~Oa@a_#K$_e)0>*{nx6Yll^#u6=+3K|L+@%S0&AoUAP0|y2N0=Rn#;>Q|<2=Zz23O@Jq_}vfq=jNAP>-Bg(CJGAbBK#K(>tk>3&m`^j|MTD958>;C@dye3-Wv@8_30^01K}S1GTrPF"
"0}k@<;p>gx{0IC1It26#{R~41>AON}^b0Hj6bb;2`w9mPJ24*VBoiGB^6LRR57h$|4DR3#`7GVl2NLk+/oj/B>Bp5H55NG_HxU5k/0zMc3M$sx#7Xoc^VSF<A<=n>-P1Do5g0e_8yE)i06R4T6*#vO0|y2Ovdr{XNj)FiU*#$*{7LBfW&h~i%{vI|<Q{B!9Y7k_4E4zBDbH97_&5g$|A7wc+|bwd*7pCw%l0w!3<I*y)Tr/Y2/=0K>e`|w3l%TfEHfv|EmZn1;_7HqI_M_;DcATc;NpvVBTWas*&rDI{pH&B-~tTL0ID+;{LBtf|MxxM3F;fSLgWkeJJ2~Nz5^*Sxw+mp)6VS<-2f6o!kPya0O9h}^$R$~6zW7PAKbp>(iA8f@W!w{BIH0C+!wg/FA^uZMN2$1(/pn`2J|l^{^`Bh81Us5=)q@4IwVLB693o_vLe*9P7pBq7DF*Z%L@v0-uDPJ{pAt}L=c<x@A&W-!O9T$)bjTDpTNEg!TBvUGz+@-90nsT{K)>Y2n{U<E*SyPsxh;r`sf1ye;vC52<DZ{@G1K0-9+xl`liYc;>|H)AGzoD%pFK0Ng48Q^w!KR&nXfT+VjC6E&Ut9E7|qN=f$OL-M8ll%`p&H;<=_!@S5B5!sg0R^CAcMFXT%x!sbrOFVG$qTF9)/C<Tr93|HR%rc>+9`RhOh#MzL{BfcLy;nrc6;nl@j0oDdb!{rPfCi~Io2oDJ$-t`x;)AlV3Jdf~GBp&HED^A$4A_M=T1a1KR94*|n1T-Y#@%_=NPz|IID)c<N8WtPZ)@=;)CFbWd>7jjc69pLW-s2bO;Uq*j;qi@A{>ru$4f)Pa`AF#J*ZAEE1p*o-{Oi}o7aji}A>`dDDHuKd5HL9/FkhqW6eTVo6I<J^%Pl3*/KA40{J#DEC@Bs1Q0w>MC+G(A<^ikzAFnbZIQjqavcU)h^C%Yh>M5F_@wEd};n2Eq5&PWz4Abu478K-4-7WSVHA(Oe3*7%Kf65jFD*r1s(cMWX>H>J|*%AB6K{*>>*$4&w|GfeIK@|>{|1~w`<@S7N<I0*x6F461A2/^K/2/Ln=n;/-0;pjHA}~(u!34fk%M}neEh+/ufmSQ$>&9$R>C$~*F*FqO6#u}(6stcY4C~=I3)=A6*Sg&j|M3qF<hev7P2(yM$Hyfb+d(znFx6fe4guZM`PS*7>C12-3D64R2qonG3p*4hOcys;DEIFQKsfIR@GI@^H{<ll5ajGgPt*MQkn}0#_xlOY@4O}d+CUQ5CpH<X7CjC4{Uzla)6Mu9+XXb^`|b%8-V{Q=@cQch=B{lr0~aRs;oOih9t-+B@*!3S9u<)0B<O)W$m--G-4NK#{pkxJC@1gt=MqLJ_wnD*81f|<8t3QpQV-7+{=lRc1_%})%EuGw0{;@T3V{/B@FOZNP9Plu@Gt1${KW{w|N6r33)u|@2K@XU$1oEd3JK`)0L8-++6O%58eaJZ;sZ`49@1De2Gb!8$>7Wm`UV3o6Yvk&8pieW-r^k7*Yx`yAQD^z3JnrY$`<j-5e^FT-0vU381)7d2h4vT^wP^1N)qMt`XUe_<;xCx6!`u4HVWwC66zj70Nxn%+&BUW)IrkS)dmL++20{fL/v^y4*LBB3jXUc4<ML8E(HYJ{Ojce/VJ{^{QBq$EB^BZ1JvpE;MI=r>/Qwf)H53dy3`c/PVooo_}&G|0|EIY_Up;P4D>m$@$l+6-X8q!866YW$Q=*g*z^SK1{>qu<Jx>4{1evU^ziT!4-FFj7Y6Xr6Y=Bs=g4$(6MxC`3hFCr@B-rq_1rO^</tDiHq}5WHuow322JAq_EHHn<2+$p$|&q7&<lCsQrkQf5c4GbLN5OG2Kf%F)D;f;+tlvYBDWw5&i>23$0!95>fMNB8oe=n-{=05&&s|81Tp0{8`9_D6x;cgHsQ_&=+3HO@;svULk|)nBO1pABmO>c1~dOF4QU8F1P%q^B/DGq8mRfi2odKL^ym8=49zUgSS0!SEGusK)bZsiq%99c6b#<FI^EFW"
"1Qh&OO6v;qz7696I4JUg=;8EaLHsghJF@)i2`=)8qb_4F>FS1pmon%g<I|7{3oR!7/{pX3Mh^zU8ansV9UCLs0zv}m^)w=|!<AGo=<!n^=)JE/=6/|>vBNR3KTQP2>%nSMFT}Iz;mVaj9S<3y#XKMX>+FU)3<kzF7ajT7Su^zO7gg/p8zi|5H8b+s5$oSt6XfXVz5>y~{MGso_wYvz^!f@1/W/1W=+}KN_e/K3{um7q82KX%8Eq6C>-jlL^91C@E)V(t76st/{Sfi))c+ym4a5yMHR<@H!0a~7=^Bwq^XByWBPYHstS#wB@csj>wX/AW)(p`4K//HG=BSSW/zae{D<6yf{Jqrky2%G8DID|v3Hrwt)Cj%Y*xC;zA-DG+Ez$_`(Sj-XIT0bxKdIUE(qAR%^dSZ)2n0|3A<vBS3MU-b^2OQBq#zi$BK!5wfBMAjF5l}WC-O!^@&W_}663WR>j};6HWv/U{/;vTAzt>03</J4DB|m4%QFG@8W}4ivokO|9rxM^6bPawBG_&U(84$;w)raLpy~zgyu;R&C&va23-#6yF9Q#(v^Fj(nhERn{MH)_7RVp+ckUtb&IvFA`uOxE<mjn/FDK0vrtt_3-7WbuM/bHMNYEhTEGS;cwJ|UC{}T5w!0Gqa!wwGezMC2h=dQ_17OOZU/C9/Y^y9>;DnWr8@htj><MKc>E!GqyIuaihyYJ+<wNlC3ISn2NBBCt{*|y{l#u6piG51I3R_3)e$n@tM1vb*r_8aur{-`$e^!SzV@AdEnD7nj`H$J{M7hVwh{z#`8&+{%N0rmVl2SDTADk9rJz2C$d@YV4Wx-jWF85a-I^$Yz1Egcgd1v2aC{`P4FG5P)q0q79^2Oae4BnE-<0Q=0(0{RWx9SqR@<^hC)5!w0o5!UMd8vC$8^w<yc*6&aj1^I3n=bmAwNGUA(>AiVQ3K8KdB{1;UOw|&!JN3yn<w&z-vXdn0(<`>60+ln}B>;uN/qg8i^*06}3FQVE-vJ8a*5tzv0r$<U0_Msm)Ed8B/Swo25!MP2D/HrvGbExa4MbZY&_VAY;~ZT-=goaNC8PwwGw<4_{0#g40qgrV+1N1)8MQJtDjpLlE(ZMZ/{K)(ItR!A+y}icur=85C=SycDd*M&9}V+D#~NG~)$FuC_1P&jWZo6n0uLZz/KJL)BK|1ey{5T<HxSa^u3u*j2Dktj0~{C*#V#xCASUD}EFS~}CIHby_zN)1+wcwGMCs}bFZuWk^cV0S=KHCA4%SmAyBG*S1nvW|E9Ao}+$bQc8UyvW^9nT9#isb#0pj)LDFP|Utp>m6h8`8Z+a>niRIL9Fk_gWN;Pq8/(JJom_wOG9<Bohv6c`UN=)I&y2HOVaM)|)I_&ntR7y;4CF$m>zJowcWD//Sa=w)$m!p{`(1_#y#A/AFwAEp<+69(Zb*c3TN3-|2w&IcR(2H@WxHvkJR/>WF9V)}iv0=47>Gu<YM;4p|_G7~<cG87Kk`bG`o=k/}X@DiLK(L%5K5ay{HH9I3rG#}&>Me|pv1p&MZCJs;b/1CxM1te9#()&J3;z6VeJuL*v*alYkBKR~L=BoN-@b@7vHv9FsyUdg6{xAp>E_OKm2`Ogc1W>/!4l&OmDknDT^dlHivPJJEASTG~J1-Q}D#zORY2IE5)1n*y2>FQmD5eF>DH{zF*~0rSD-TEgN!/cj$5{8%6WkSFV-#G*`r!ll%sJ|+EZrU%3h5gB+4;t<y&EUwsy_b@E#3z;=Lu+B>J@Kn^#*e/>xPevDd;)74@aQD0oG0b08Co{&/wc^*5nER>~oqR3=xwI4y7v$tOZgA/w53V7TzpuVB_@e*5C8j$nVVxL0|wq$OI2z/wknf<II9bED-CX7A*KLff>@`>Fk3!{uRy<UF&e_9^DmA/sg)Zizh/bwLtjvIxhqd5e5_#7VaNGRXGIX@IWN#5);wf0Q$!P^VjXW+uIEN`abuA=O1H4<Qj)KEdvea4f_`5;q-lX6#CZx<Ke+VN73#D5e+Xc(f9>x$@=Br"
"0t@T+4C(*~;O1jHJ{9fI;5}MgDC_>c0Qo%OP#6vT$>>t_^w#C!3ljq10^#2B{QwKd=i7i*/Vm4~<pFqX3;MZ8>D{zG2KL+sHBbTn9Skk$9Q@qi>$z`lCHe^X%=c#OEePHf8T@}Z;;r==4(tmS@AMxM*!UO4`X&hwp!ygbAmlO0@AeKZ4h&ZZ{tyv<;/WhnCJD(b`UE8O5cUGt86(aH5fwxc0Uh-p!V3`L7y01)D(p}7EhYg%3HB54A4LEe4+/Yf$-^<n74!hy^61gz<Fr0YBPLKw9W55}F$EeIBk<+;-6IB3I2hz75EnBY{sY!OKm0!03O3*M65QbE#uxuW!`-w-#N++oGyD>*DG&SS/kytBBHaiF(dr5B2L#K_T>FpMJ3HwkDj5U56&Ne*x-1T-&F;01*x&pd+9e#|`8DPdDIi<ewy8J4A{gEU%i{y_0}k*E149b%EAH_bJOeB(#mG;OMFar=FbqcYPz=MCCFVL73nmZq%J29i^R6iGCY@#A<;)jF90CVt/T1t3#s^H+59Z8SLm3+6@Y6f0woJ_V{axxY*iX!I>(hOB|GmCa*T1B%3nrjff#y6o&!=$u4<Ma5VdvK=2O;$6;@fytg!@{^w;WWb`}a%y2OIiHzxF6H4n_Qx03sLU{pKv#=<oR!AOjN7<^60uFK_rV&odt@/a1Q6_d53I@zY2CLZ!vg8Pp73/lVg606EbBmPoDg-OT(D$oK={LGTji)Y<mT>A@AGR_6874FMw^>-a_s9c2x|/}Y-ecITHWuLu0^%-_Mf$l*X16Z-q;sLdUz;`vDm+8j8r#ZEf6vfB6|fyEi`(+YQ{;=%x4k8vK|6Jit^6Fl+/p;fZGDeuVB<9e4ujP|hU>fLhnQd;JY6!fwPF`(`>`26Dj3En`~^v)hh$S_s7*Y|-RITi&*_`A/@2{HWc5a/|bGiK8D9V7T0>*t6>+$9;A/}+QDH!KR~5*N-ZKm{rE*df&v^B<S;@Z#Yx=E`{x+UDf9>cC%7zu5)+rV<_eK;O|o{_fY)(<7tw`S;i3{1YkWC/<xXy*)@DK=Rr@0sXfZ1pw_-&lby4D/Mv{S@r)s6|oi)<Q0xb@A&l~_53R63C05$6g%JS`zaj={}lcc7$U5}@%#S<6W#O+)*1W|0|Ghu0qzGr=/dx(9}W5k$q4e_@BQ24^$6`2_5R++0QU|R1q4JV=oxN5$rJtm^Xn`i9{~v+6T#%;F9szy&)6C6FCP/c0nDB|3J1/R|8VyX@E+wRIn5#t{w3(%`Pl{R>EgV9zVjDK;=%Tj-5Tu*!UgXDAn_y+-RSo|_};j>_|5nC)e^l3=H1JJ/Yub9)qe{0`|TPE>/ZXu1<0BU{o$7@9rYONW9Q`I-`5in{UV+>O&&t<{(sB-DEy}!)c+tbV+kt|x#iDF*%~PC1I!6cGV>*U/59e>@~!j87qiD1/2A=L3&-B#+3ei^s^ufq$5cMf9L_L97s&7EYAiF`2V1_}3Y^(8v;U;89Y!()2k5)j;r38(1u6L)+x+bfIM5Y53-wF<=KHj58sZx^&KmdD1oQ&vg{%+m/IL3R3i}c6B0}HJ7#a!*B^jvdR|fH}9~;5o=>Irc4ECJ&/Kld=/`|X6GZOi~__FT@8uB(!RjMVe3/#z+|IS#r-RXuZ10KNz{`l8D`aAp)9`QvFEneWz7!e8U%l_<q-#Kwi=/L@xDirR$@GIpCSnVbS1tj1U2s<;N*r@1OD%2O$0ssKkF2edN9RnW$=^N04Uhy=/7s2$<+A9z!9n>%c;uU{3G1c+o`YZZ41uGOa3J&fV/S22(we*O8IU)nD5%A|G7Uet9$1e#Y$*CXV<K4$iOX{-e9RwHTFhV{TUI)(8A@dge1{dk(70=w#>H1DvR@4Xz2@C5WB|-ohzd{UB{}LJd4I<XI>H^_gs1!64*skpU@x&SH1_KY&1<sy5-^|nm@#p31>f={d^ZF22`WhTU6&nNB*%Jxu&ieTB`yccV=^s#YEb1BQ@$ma1BR;Xq8RY<R@f!FCKFkLK=FFf$@Z1J7"
"@yF`k{>6|LuJ$w+/j~}N!{rm8&429}=O//d84|!4@(ta!=Nf(/7$w*m_v7r/@X`jx=>h|E2p{L@2I%1O`s5xI*#PzqMfLytA@d>M>F#rIBKyC){x>tpyy~$(a>d9F5$smg8t60H_wgk4<rhtXKtAD5$>5AU2);!46(jKE4)9$f/m)})FA6Ol04Dgs2nZGq_dWE}CnXdc76%L+(>kWswdwT`B>w4X$RuAR*XRHy4YB_H5a{mY>CJyF%)#>T0OlbGLd4ZNss`{20u&+f1W12Z3fcbU/{3>U6/lWR@mIC<H0lOhD#aZ6Ve<~n5;lI#)&=S5`}XJ{{x{z2+2l#C<|I>5OYZOk5grNgLP<vO`ae79xb^x8y2H!s2qMG57ZpJw7tz$B%I+1a_W^+q#t$w|;XxTD^$6HN9mqNZQVZ1G*iMWH1P6XL3ik`;QN#!p4zdml#Xi0((bXajxDMGBti/bWy}9|pDFekI/*|^E#$`LvDfsUl4bs!n5F`r90q{xF%<s(Ww*B_(UVhNe4D<fXV&%/OE5I~1@*&wYvpTa#<{fo`x~jqd9T}*1LOkoj*je`v5e(3>92MFT`yoHZ-uO-^!&^ky61E)~$trb=weBnN;p}JXLIubW@y_4w8Qb1Q>epCb)8yvL6My>9%H0b-&)^=l4rDtGt}+T2C&C9P<|%kKB4FF!M&!ezmo4$0+WBQTOd8qc5>vnq9`7m%JxvtX|H6=6%k|L@0`(i/)A`znY1A6FHT5kk*+c`|{ZHNk9O25}F!0c+6y(Ja@C5;%)y%{!0p`XB{<oM64G6#H72XdI`{*C}@#!G<4&=n/^9LFc)xP|H2Kor$@$x`42M7ZA1`_-V6cq3A1NcoB7Xj50ltC%}8Rh2fOA84W>*0x54do#N9pK6k8vhOt3jy{rDa{My$Nm}svK9jV0_OD!HrzeT>*{S&8WQ+G`|24%7zO@C`40@<7~TCY^7YQxuKD!O1sC1}`3oNZ!;hgW=IuO55EM7||8D%}`@H-FB=nvs`3={u;<@NL5&Qtv0|fN/8~VxB@!AbNC=sj!n)25E`s6ha>9nvU0VVn{KKBw+qW4etK>d;G^8T9KGxXf_B|ql<@$&)@SNIe|%PKtFf9Lib6gU$iN*>jH5Ag/mH%JU8/Q10x;nQt<|LGs/;_r1}_(0`F=M1Wl0Ov*%7U1SOFbvMAFhV2z*I))H6*;`/+z1|LGwKF9AMw*Q+3EiEzwQn#s@g2`*5vOQ<lUK$G2`VI/_((K%<0NP%LWg{{{*hEEb1EjJreya@&Xd}yaxn~CKn{f4;OhcBn=wb_9RV2DNf;VRwv>-8bdK8FyZCo6*>O9=H{4}-y72<6vD/tsT&ybH{dAp!Fvu1B{SRV=(Ioyzbq9<_oc7dSqBFf!PBa_x*#$d>&dJpG0yi3A+/L%$pY&v<UpZH^7Fm)7}=hb=dk@Fz`oti{$a_8/6ynkG!5Gt79iOO2Ep_OE-Nj|Ll`#t5hgnz8rIFjP;0^#vF6R7AP4mmO6E0R85H%#$@Jao$u{Xy0=R)GC*lttCNR={>OP`d<s)Gu1@rU01o<e8C<5Iu0w`eHI|@D<`7%ia4xca/)))OdwFo2cFyiaw^%pPw/mfq-y}a<1*7W8BEYJ7N)u1XCr~d)=%2`Vz+W=b(#R>9m75oC;<H1pO=<*=-;KhPX>A7tEBgND2fvC!|0}A<f)eYk4/35{^`9nN1{0ivbY#$utR0u)jsj$@f*GoYI+s`Gm)Y/11CJnycdfG)j$nEt*r|<&9@H^Wc;p|;N9O3UOFB|=-86W)>;^}ln<lAa%{O&C94bu8H7860|P8sar<>Dq@$E!6995KA6NKrKeH24VjB@{0P(c$Fh_AC(e*DJ{N3BL~K)%alS^f@}!==m914;z/B%q$Jt9x)aL>ycP3u`TuBA{Im~9stxY_V5qb@f8aa>dl95@#XHtxWV}J;^3$x+3ES!8s-zO>hPUP=MHKJ037)oe-q^9CiBtGCnMw(Bi|ixtL`<W;j(Ow+41D|{v74=>%(eb"
"f2u{i5!(K<Hy/1fA`KW7;BY5XA@j051OQy>O{dl0DC0`p/QaQr3#Qj500Zdi%vIDK1{0M#Cbj|5ueu=2LNe7H60Q;EB}BCL)<~5@@M3Am0-f6$o8rRH^xp=`49)T)ko)M>&Ke{SM%>saL-Y#{^1JK;SOp&gK=W)x*hL}f<^61TuOm{X+_|~y+XTVK;q#9ft5y/eSJu$Z(ptIHFWmefL#h`E^9KsmCy~q>A~QatdDX^H_^`;5#LVOi>ert`_yGC$O%vM-l//i*H!At@vJ3ke2nR=y&)~-B`3npq0lh}HA11FS`yCSW3lZ}C{L~Qm9~#8<S%2yB-1M#u@&fhV3m(z^I0xPxxeVvowJ/D45!wbW^4bN(AKNJ>LjeQ@;NYM%3NruxN=1Jn7~U1N9`5!T6X)FS5zyz/5;f!xBMSQ<AMn!|4piCJG3x~X1MVO-_^RO{2@Uk>FrroV{xt2}{xZlfIMn$yH1#kj`7As4B`+WiJooVj4dDq39{nNc=#F0__{{4w1RrSPED-fp/_xu%upay7EBxuv)3>#Z{rlDH%4huK6#Ct{%cnLo*#znN9`U#v8v!WY_Z1;>;5sZ+598}P<m/aXVdu%)2)@%L*Eap;x9<Mh2;X@^$(_0jy`~QVO!hLb0|xcM3R*Sa|0Ojd@XaB{e<EG=A1oyP4&&Rz+Sa`b`tiK#92>K{TM@W3R=w(S>eOn3)XtbE4G/DfEaC584(`tA3MKb21s</A4BrUJCMxm~1^X+n1MD&XBN_tAEExC(0^1@8nbG$X)cWll4+/1YN$ueK1o{T|(fZrh(Eacn+Z787^dS%x82<@+_74c#`7#j$FzYlOCHYtH9{&sH<<AdKxCPnQ`56!W`t0Gx<m-0z@azZb3jZ+01l-#H9`73`*Fit;3kSvhPCO#CIV&9V73$^w>BC;_IPV@C/|$N(fBEhv|NT1g*cIau&g;|F{nh(13l8;<7*ZE0psh775$Vgg@S-/Z5<rap_bnnNA4}-*3IVwitS9QptPJ(tK-;keoX!P6`u-6f-rHva0VO-{RTnTcTt>{!Q3qft*f0bA>`PclyY~p}B(_B4z}NDq4dgZN@Bi}Z1H}*JPS^`1`XnUj!{Z#+1rPHL5(@+4zasoA@J15TGZ!<+Jfn{3ZnX++yA~4u67azOH54sFdD!=RCf|82+6n9nqx}!JowvuO85Qd9{(nc~5Xcz`&OUYz67dsbJJc-c1tIqDGz}5=9>L27{08Ue5hmsw&}z^09^=vQ9>nm|Lg3#BHP9sG+}sZvBJt1l%CG+~;moCM+yNjmGC~5|`5it^rnKh/F(*VU_wLdNC+6tU5C!`f4hAbU)#x>x3l#I3{UtH_5&07N808`h/UftP)bKd&H4@bT>;xfc`Q8r$fdRzH;K^;==gVnf3`-/2^Zof2`alEV3-AQ%9$>N9=Nf}p{;fV3Ho43Z>+/n`^)%(p@XY}b3Ml{~Au$Bwx9RTN{su_**ckr>LgV!F=ej6d0}S1r2p+vh4$|%f^Cq{}<0X1Z9pw8x8%N^z88/yE3Ml!_/sHbU-yngp{3z5Ay5j}n/KL~k)acvjt=HQy7Rx/h3pwn^Mo&sJAt!>97t`RX8y4^FRv!@/9TEJ}0}xs01T7^K{SgQ(Cmaw;8zv>QFVGDFBF_UV^Ue3fH|^xb!>3v`2lMFH1_B@wCKx!x@0!l;`yB8H{){9}-#$8{>^M$u5jxg7k>|ekV#CIi8#NEk-|_e4Mg9M)4mBa~{yYjd4UOI(7Yfz~_44)&O6Bj;2tGpy{}K%K^5rH<)eZDm4(06VA_z&~;@>6RCGp@P73L2{F4`/IE{fdt)X51IF9R;o<*8vrCl0Kh){=0a<>wURAQvd&4eL83_cIY8TofYw78~_4Dk<owG$#c84As37>(M#(2LllIv*)@;=/Mbp<+HAI{yZH7lF-=3*#aOk^bOxiA{O5A73&)d(*jN#EF9bESJBH{>Cs+Y=^Kn)+!zZF1gqrx{m=H4@d+agHs&Mje<Z9E&<WS_9ykE_;qHxPBKH*/"
"O8x))>fe22$MEIo9xV$H1JM^8_7cs*==T4F96lr(9Xv0k>+g^<1!E/aAJ`Ed4qg@nJN@>{EYQppA@J|`(7>m|2Lk5L0|Wxw!mAGg&>37Q^Cjx-85ImJBC`KV/1u~C<pi2M(_^yE4&A`yF744Z7RwIW3H#XR8Vef81S$xw%PqIq7wYuBTldI784x8Dxc<AO=jwhsLgSn&*WmEW<ilqR^yDPs3kxzL2JXp$9LEjlzPzCA-yTFC-TdgzMAHA/+z0OrUM}wFCm^3N0`433;v!!&D*_7-A=RKS2@;Ty+$hWN_1eJ*)!XIU*w+Tk7V7ia=fR6F;=c$|sJR6Q<@Kc}OZ7L~&*tjy>e8ekyFws23kcNl7#7=6LFdIr_SaGj$Fju$2<xv5EgbRM@yZ0lFaXQjzfTNNb=-K-!8IXE_6H3a(!<7fEP*M-;G=K@/sYG4S^&ZCbrlK_9K{P*|Lq;94bbJmA^uJlLnv4;3K$Ur!-zNwE-w@d+x#E|$^9`f6&d~hXhqc#EDh@$`ZyZ((/+b|bh-le5$6ibLpQky*COG{`rOs^;`D81Nwr&5Ao~qq<2PbZ=bbNH-4ww9!K401GsM/QFahHP6!}lx|Nh`F1jhaE5M=EI6}}BGL>iv%=CO(|2KyZ5IYJ!V1GD>tDg$D-;Jsl3GxsZ-njPrh7)JE62-nN;-B^m`*I=gcN!lJA(h%X~2{b>g3lK9x5%1b1GEM#s_Y29=7$GbN3@X63-03$E81>KN(W-M2&E)Xi^CJHE)DkZC=OeKJA2uZg1=xHD4961c2t>lLDJcsQzds-;N<_9h/vK3oE#L&@9TNT+1pqwk{Smo281n|l1*{9h=f;C4=6!93/R#63_/<Fv9yxy-3GX-|>#T{5-y`!K;n<{1{~7k<@$A7-#_Jv&`w$KUGyM+R5Aym15#/{n1pxNz7BB`7`wGeJ2;_Q48XP7tAn=fu!1xNmF8;i{65!@gwDt2G%IE9$FbM_o`UU6NDIUlRD-0JI{30Rx+1bv>=*MW6@E7^=_s{0{=+s{r^`#p1{_hd&{O0NJx~CoJ4ibL_^d#d)8tuv_6$uW_^eH43;nbB|sPNCu4m$<6^(gK0Ccyn69H#&g-2e*_#OVP5>^C<i<j+Y)B{8ocyw)k>EdK!s8tEGU{Pipf0%Az$8uAs%`3c52pArz-`qrwzVa^~Z2F&8W1P;3VHrziBHR4TD+vO^2JY@EPDGU_T!V4KDwdC(45xg1W^P>m$Py%2b4j/*L5c}^8wPXtAP~k2@Hr)8r2}3rK^$gsOU_<q;q5Z5K^usO_E&M}8=F=q(6EC$bkXSAUw3g-q+2kHeAIj(<0SE}/;|%C|(COjK&kdu_{^iuW8ecvZLc<I/<L1EV=k$_V^}Gqj*xks+2j(d+pUe>T!`1D2{kj9^x$>Vk2Fa<mFx;(W4@uw7{xmTx7xU5yzd1eK9l;dUFd-!C5B28bJHs-8`b`k^2NdHd1J(io70LtDA}Q(^$12Y;6D}$;3k=q^8S)$1Av+`C4g4J//22&{1Kk}$=g5OFDm1YM00R^|s=8#oD7*IV)*H20+42TL{}Z%2AomGJ{JHi_NFg%A^;4tr`yJ@|NV5_=JKHiM_ngVkC+Q#Hr|<BRp5_}4Ew(NN<))`XS}O77<sMR%|JV4>##OyKDi6o%|FGf#_Dmq=G5q>k9lNw7!|8wdDCj8>1m/BjL|E3O0xM1cClToQ*H-5{y2dl=>64Z~0~z9{_!jUG4-`o;DoIA$BeEemP&ER/(NG%T`5p!cUrFI4>dIrX1r#PgE8MR{^{e8<<o;87ro}<(ECj^{F+b}sTG{!$2Komp*zWlI)&3N$w^7HlMFtSc6Efc27{tBg3Gpua@cwMl3G>9G;`3N174zEhC)@TU{n+0mDGP@L/9^1e0;r-A0lwtjzV%|&>gK2yOcMGW!#OGv1rD/)uk1V(*s=FUEeQDUAXY6T*Xh=kCm9_PIlk8w*&X#61w6;7^L5)14$&6N>cwRWx(gjT4b=NE%qA@(u`B5@D3Vkd`NFsH"
"*diL*+$!knAmbkV9Kr!d3E<Sy;K*nX>mZ|l3DPI%6%O145B//s0aE$g;mr_(9IE~3C)+Xn2gCv4{~rs_1tAv(F96s>4OIK>(<VRg<yE#n0@eWa1-Ibn2M!zrm/&ql5Z5qF-VVp>0_^oMSHm=LAj4KU97*L6^FPDe>g7=*>k5uL`vM)|0m%u=/WE%QTmd5*A^<}K9|h>cyc_QHCe-5t67CrAGWgqp^3JEH1NPl4z!LlOR5154Mj-DA^ZO*v-y)X}F;;t{ApRWR4a4=+^NtAfAtf+AIN2Wu{{02z10p&!$L0$574#bN-UYNR{1QCyviBqI$O_L669@q-;{<&u119X>+B8eyul7RvFwoi)3MmSx<``RU1~B^j4EqAn2>03aKI2BDF9H)YGYT0bC1S$M4$lJ|/RoG/^c3JZ(x$$)D$^AnLjxho3c@Wpr`;{R$NC`DP`ev6`r3k<4bJn8{0q6#7+=q|@$2LR+Z+/HAl(!pIT@Z5Q$VdcA}tj105bS42/3eWDa0%00T(7F|H3L((6K9`AQCF}!8i}e;X-Js/3CQ#2KN&V/Sw3L4-M`mHU/7e89@<@GT*(/5hfdy{5$$!1l-Tv*A@n<Ao4a4@E`|1{12e*5%NG8Wda`b1`_|#+!nFd3pVlO(e%Orp%n1d6B6GOCgB9R^aSD<2mkU9Q|TcF02KrO!dB}35Ze9|P5vB_@c{Rg/ncLY{RR*Y^eVE}+aLtvRzp7{;O>Y;6y>nrQGXxiPUS1a2@U%^JE0N$A5H)C+6yz<|0((NH{4@e-x=w$q2wUz2{h(U%=VeVy1=K`=o)55$|&5xD/4e}5vdINg0srzD(=s}`)NZ9Ipin)%-7HH>!C$FC*v_5x@2>/qYBUF<mzG`%H~V(*bDGQ2/{sUJ@ED(uIdER1V01RMbD<LD@`!{_+`<C4S&!hA)@_6-1gw;yF5+q(J|BM{o>QW`qa#4Ca2yM(+{k|;|GQv&h*m!<C=HeBD~bWI{W%m4=TL)xg#+v<>^6q_Wmsc_&50n70nOV49<M$3Ii1U/_AHK%^aH(J|^`&5(4}N1>3C_!9NlP)cxe#{_FVv6a+uv8QA*b&o|BrCm8fY_2<0nJ^&mT{w5&>0nRM>r!@rGAqe*s5f;LI9mFjW-0sxm{5T8@BgCWT((w)J_9z3@2q_jd)TawC)HE~aP~h_a3=(>U10VnS<eIoU@%/846d2dsp-B%c8T|LUFcswM^DzT5<Q|AyJKBNIDJ42E<kc)=;~j-akHG~4z0083M%4J%B0WU2^A*_)BoFf|1N!nX6S5H;<f&dv|E$=C)d4u_%J@4IH7V!!_XjB0_v_R0%puss8|ue4M<#d&<j;&q@2=kH9|9Q/5<Ytd02c%$8uax~_{b3vAn6AX=-*7v6YmN9Oy<Ad77!)Q/s@q1))pTz`#1GFHpd6<*a_PKBr^i~^ECni!u{Y0s{$e%FZBo(74PH><=+i!3i$6!)B#5nCDYUz2PG=61q{~v>fuaC#u*X@-3sy71uEX}9}xcy+8-J7J{kcMC+!k3>Hd0E4zLKd2<d$mK_{{kx(ne88vx%6i39<U=isPT_b9<=P#x;iGZ6pI7DoOY{LK0RC<>exHxBjpE6)DwED|ij1%dYFI3f)D4(i!g1RL!u79ul)%;0+D{}K7<tN8Bd1|IF)49}4R=^#*dAQ2fI<2F}LG}#s{9{VB~2p;DK%/DwF8Tr!t>aO8Wx!*i5wc`%80Z8loGP({S<iRu%<~oU7)4vA3&iC8;Le@=u`}Oe#%<KB@`uY|Xr2z#H`YjXtBkvvj$UZ0l6AZ>!3LoIcx+OvPD%thnFFq!>12DE)3)1O2(oozn>eOmED)Tqk`wI5`946u^7g@r}<IA8-`RU}rFDB&3@!z!P*c=AY7&Q|EFy}ET=Vfs&/{xR^4evh&1-$3!3dZ24E6dpK+xbfF2nX^A^I#H2Jlzi}Dk;OrJRrdu{#z9600#r|4cI/^2&UDw1||tG59;Cc&YM)y+V1KQ87DQy)-T<z<O+tf83yhwHs}%b"
"0|m$V(iiSE0RGMYRPxX@F*g0<yWa3n@*g$ZIN2NhDdXq1>a/`9/OW`j5w+(HB^JPm^~L_;j^pL(/QB8w%lpap)bZWy0inzB4<VkP*+i}=/0EjU{sdAABPR3zIPCK587vY81OFY;-W>+BC&dlL%kUeGBg!bC2f_Hh(CFyC3=V%T8~gYwe;wK6_69@569>cJ<KmYf8X@8CCMNMgWb6VmR>jF~)Xt~#{LP*p<R^(kL;kh`^b^$d9V!^>0RhE1Brmcf@#)=+@h0}<+}Hx}DCtBl<I|Bx9tarq{J13M6BA7F@W>vzQNigSE)@RN<O^E|4blPM!@M~v1J)Mg&jbJaDCGO~{tDnG@A2a$N*(|f(-;5Q3k$mi*DSNm*2do@@Ei931}r4>|K~{l/TZD-WH09I<G`a;#wZ8o{TuHSMHeK)N*p`_8|1wT/pXND=gvXiV%GdE1py!OA2lfh/MQ/%A=^$dfdtIC{{7k}|G3Q9CF~{dzW6WCH>k!KKJF}F^5gkNr(V^^wNxtrAqntc2cH-F-rN-)73w@N/t$}(nE(DlFf{`a#M>dbAou=n9qc3|MgAHC5*O>3Iwv&k{pa^L&pO@5|0NK~*DUNUC=Z(J^V|yK/t}W*2<);0{ZKnnKG-7zE&x6H@6GZJ@D;6|_ShTD6~rMZuz>iz_xd9{#vs>{Tv8S/{KNu5(G~tpRy+*&p$`1X7Ua;MJ0<*z)W!hfAo<zO0U;BQAtVbR>jH01<Ls>J1{TPz3G5f)+V(!>O6vyK=sSNy7ECxZ@(evnDjLcd&io+WDcuw}A^1B0AXCrBx7_2vxyU=Lq2~+{1@/~I/rtF7{{9/w+37a*EW6z4^t9=S=(2BiCI8eB/3T9JAL76V>LY$b=DlxW/U@;b7DMpu4fH)MJumhTE(z@E{U<Vu6&BXXA|3-K2M4nk$RG&v1P}TO;oNm(83+c}>)FTQ&h7}=-TMj&+yv+d8G-g07a#8L1@62b*7Fko`1(rq6ENQN1ST3+!5EY93lzP|DC`9X4>PLt_)FaSH_HLy-XP!=Aqw6<`q|wVRWARp`@TcO*BSur1uqZ@B<q|_BeX2O>ZpA*E-1VH89F5f>kEe=6UWW+6a((i4<_jx@i2c7CKee&6z}x&O!oW%B`Fv;!{o{#%ku;B@82709|s)=CqW>l5attL_1pE{FdqH@zVYqzFD1a#FAq8f=<WnJ7_2k)@h%j<)AnEy{Ujgc5z+1gQ3n0_wEc71<H1c`O%o6M/~erC/4ir#HvTa9K}/wC>d2jauL/w}>Gn`mqcyDo<nK/E*5DF5@5|)oIVR}J6aM269M2R$3daff+TPC/B<OJXlriH2/|$44HU8`T!|c;=*d#+M74AMS54Zm/H3$y!#vwoJA_hqJ^y9}Y>c5kC2>Gr){_p7n1Q{0^tlS{wf$XgV-cvE%0{#/-HWB6OB=(9(8T$3Z^YjiC0Kzdt)aJ;M3jz2k7#<GOcF@-80^#yZECcyH{r0~d;scR&^^4K*HsU_R9{>5%<l2cs9Ng=^-~9v!OXl}J3H>F~-W3@&HTLkf5g`jZ)foj705%yy@)rrbGW+bu;|O^@Ab;T5NhQzZ_8rU8{8}h1H4G6M;qs>^5BK=}=f//#MkKfS@$%0G!Rq|u@$~fo%d6%p>&k{s20OO0DH0Gn@WkKe7ab>y)+_-S229<A=%j&tL/(E<|K0WO;0#VY3ilkj%jzHa;+S(_57;K;1M(^j%RKM%(<QtN+2gtS<P%=~6&TSCDn}IhFYfw4/`8J2#S#>!3j_rJ7a=04K{yfND$-cuP+kl59_!);&Vlz8Nx}F5/osxU8|xMy;@0z-*c34aI{Okh```J@5*5w+`zQhR2QC2%=ggF53q<hcJ}e>2(g5B1<Ho9_/~O`1^w0kj1@JK+4%p}^mk$pu*dhnt*zxB0*!kxFQxPE^0|guJ9|RQq4%sOg;oFY`/u!QF_Qow78!QeH7!BPE_y-2t6Z5sG2=;}i/L-^N/~mfvBIzOVF8k^rB;}gX6xS#Y(lZtN0ZAVV_AT}I"
"G}_r4J_!)<<H%`Vx(>nZ!R9myJ1_V}=J#rY`SlF+81w`F0skcK>BWUT3hn*|&=Yp<(e#0`7aR8L90%*{7X1(lC@}Zn9vUh|KQHFx{PpcN>(a_u`WF)j6YOUO3/^p=_454S/~d-z5$*dDSP|qQ1lIoI+x4*_5-Ae@5AW=J;nZC{^7sbo8v+b78Tuay>(psRG#dyX@8mTPF3}zABlqm/>d=QD3/*dF>C;=559#MG1;)BS1`8Mg`sx(/`T-Rt2=j/*KL_^wJORTS%Jb&u^)MkD^(_1tC+-pC{wxLQ`XL4#4=A>t@aN;M0{a~(2_Fpu`1k+}>Ccl$-}vYm0O|({*}W+I-+}$+2q69B0~Yfj<K}Wq@i^}62MXLA`}^ne4f5OP4)6u#`uI2R_yp>H^$hw60TkdP7S<rT/P3782nGY)%=)_T6B1bXG{OZ0Aqzvn3M2R*3l0T4BQ*{9I{_ToLmV0W>hqf|F9-W0IS2I/<<UNg(KD/$79;M`/o$1f7ZWk+(CohL2Iv4T_|O&%*G3BcTEbd><Jem/0^9Zs8S*R37B%eiCKL@D/vG*IBpV762MG<k6zceM*8l}R;<+G7JtYqe8=#u*8yPmN@csM$#@y)c*ytGh`5G_A-68n-G6XG6HOU>o9q#Y(_5{8Gx(x2$=@ex;4dC)m82%=g3g5N@!!Pp-*`_lw9qAC;`2^*=_TCrZ_v+i_(*LyFn+WC-/1%o#<Hm@Q`8VsxEaN&N@8-b@HU<u#_X~kf&+5$%6+Y>_3l9}CD&p<Q3i1Wj&-o>r>DE_)=Coc}2f!}z4(JmT)4coR{17eg&e90y;k{vO7S`_E(5*Bz+V~CA!VDPc8V5KAF;jUQ7CF`oAm<723c$h)%Hh8Y7W3fa3Q7LdPbJU}zTwyM6wBEc-Wulq/Q;r_E%o9S$>D;h8y3F/4)W8hIp3@Y5D@U}7y<9Y41x0y1{@8qO7JcV6yVt$3Iyo{+~qFxLHQW|`sU/_-RlYH-6s$1#s(h$|Nh7!{q/de5%(MwS;~PZ7WVA{_%00N+ZyZ-9~jjZ*ZtBPG4w{>ImY=3*ya<a-{{&a$`L&Z3<|C--26uD119Y`_zxBW6h;Tb<Ex)T+9lrbAmkSV>E(;P^yv)Y;1Z}a+xr{^(enrU63+1Q%lW>JHv}&62=A2w4Ga4C4Y2CR7B;$X7ZW99J0-~d5aYlxe*q8H3jg^W^HRyR8Z;fp+XCwT_W<Ga=B_jt5-slE4&a=mtJ@43=NpS</S%x><egbw;O2C375`2K2*$YI`_|qSOtbCe{1M#yK_>H$fi5HHI}Z5G6Abeq9~lGw7+3lYHyE;|=Jdp6/Hug9@7er7tRLwMxXB0/5u+=x%P0<)=J`zhLmUVA6xaMv{I2Ee74A^%CHUO|Wc&pl#N=a{wCb_bOSb67`2rv%1(_Q)&D!(@;6R8g_aQGAsZGYi^AOZI8^Hk_@**2Hi@8}x^CnQVWc;D)>A#gS-Z(81nBMNwIs(fP_2mTJ2{F^r_YBV7;QgT->i=u|`wRO<Cj%u6;G3LpJnsVUM9BI7L_8Nu=/3%d</T)7730No{2gJnG`GC$5(a1n{M82bWYW718v}R$%~h!3>f^MvC)<wC%jHJJBcBuS#1qEcvoAd/mK`#ot0)qw%&CwfI/_j2d7444CL#DOxhPH~4;;FH(WwQNo+4T(X)5)v-l@PYzMJu_52$r25TUE55~!9Xbgw!uGo;7#i=g!<XeostJ*mp6psBJT/3)Q(TBt`UR/d3do}OH;J|#0D7bub=FeSbx4kH;+l@vB3iLALMHLhB!y`YgRPN)tfjiPm)5-mWe+#rCjtf$_p5w1R`@2tQrj41P{kEa;dyC)m4$113z<PW&#|Ea*JSuF%DiXdpLkEkx0EG0/%KdMQm5+aisktCd~BPNfhQlCmK2Q1Pk#/dljE+Fr$%O_N*Rjpy3$0b-T&8v%@eJY}=za|B(a41VAAgDzwa2l1aQyP^l*etP=/x2C@tu9BYH;z@gNUJ#{qMJ*pZ!IOOyDYq{gRJ#0KcI4_"
"QKs6RXDZ=Mi=BtK=XJjP`kE<AjI41OeIp+w_a3CAA*>T^%c&%(RVY0u_AlO}pD14uIVw4pb*3|`gD0^q6%_6lsTaBzK^TA-TNptYx);ISs24LBfEYg*xflW%dl*U;z8&<zW*RUYZ6CiJ@fnO302eY9p&L9FG8LT`*A+k(s};%K2pB&c{vE*^Mi{Oh5*Qg9fEAq;X&JE>+ZM7F1{OFLn-x|WF&N_&V/Qj/;rM7}b{EVT0UKi-%NCjz4/9819v8wFeHj23oEJG4suhhDKp1it2^hl{trw{lA{ZGM(-x5!Ef|Owh81TQ5Mlz>)*|;|IK1$/*jeDW;qEjJD<Ylb*DmhuPAL{76BZsPHR}J|;*`(=H397L`_}GC2CNb6%o7Px0WkjIz--10`*J1{DKZn^^Qqhr1M7h}&M4yeH}#$sCjuiCO9;}n+8qx&mewp/x#PVI-_Rph+2ZjA`l9wee>b!TEfgKaHo3F/-p1AEpbH`KRyg7G)AB=K_W$hy3Rdn-)d=_|{n@8A%or9@_xCo7G8pvBP;IIx)kNw/#uE)ayedG@>;)OG_qHlDmG(y^*FG)y-X-n{>F#2-LFJSu>BD^xyT1|;r=vhG_7D!E8P4/!Nc=0dOFQ-b@dIo7CGExH3lF%z{/f&XBsTgm4e->^yVEWE5CjCy^%E)pDLPjf(<2uWCkz-t;H17N1FQwAX&}V+ht3/mC+asn_vHEY9r*KV%LDEt/hg<~mGQc~$sq<<#t0ZX{<iXG<h_wpM>%QTvm;v$>@$r@e<rBVBKtI|4fEb!/rvzs>;+va+b1h!5w$iawDo2<#P2gi%^*qoBK-*XN&u<e)wa_2xXt|RjQFVQ7_s*ZO35k)T;b#rBNyS@KKd!gC)36c=*c@T3$|U^*iSs|*yFzLxgI_=8Q}8f!_zAQIv/W)/TUnTSquOj80sm/93SY#SV-*L$k_`;7tJIY5$N=>04N@R(cjK7$L#&zn-|`z!Av+2>(9QH{j@q#%KGFfBLv/|qAV{c)*2Y*Qw/aJOw0qP<njZXstjKU$z>Fe==~D6C4t@pvN2i&@xK-tyx;!hHU03m4jS3;68{rB%f89Gz30LTFVFv`PqktiITRNLK_kQnGZae#*y^I%=+/dW/N@ZV`W80ww+Ol3qv#nyGsytZ6Vo0ICO0`R<M6/FAkWd+yyZHxFY(p7GX2%#%g*-s3/`HJSpNJ34G;Pd;geH3;_788=ox=~vR*tvaqCo3;KQ$*zv~9!OrFT5>ile_)Cb+=3H;uA1M;hU;}|GP>fN#y_$)Eh9v~tA@2|M+-b*SaxveHN)VC%+Iug#$3=*5$5&{29^vAfV0@d912n6Ka6YVz>Q#e%T65|EkP%SPG3X#Yi0N3~A%<1>z=N9`c%LV4+-0Lh_/oaij)|UwG92gcp>i>uW3F+ek5z+jnF68a^3nTgPw(Yyo<g%@ZIR6mhFdEz>@~#cvB_!i7&srnb#Y19b9tAr))%pTB%oPm9C%=7/6#v^bDEzk9C>x#lA/HhGu-oMR+vGLz4JGRgTn+pq^!MWR!8Jt7y~f@YAh1yK2D#9n&<D5KBL%}s`s0)v|N8ai3+CR(LEITK6dD}K>dZ|hL{L8a@W!;Y>5oc8Bp@dvumgW8$`>c108Ri#%-a4c^z7`/un/Fe3pq3E>%v-bAPDEb2<^Bv|N8*|)BV8b>d&50R07Aw5bfnGrNSG%0vn(M4IfAP/6Xz$7~D`P$PwT$_#6V^9H6Yh{Rzki0r#-`=L)Y(470G)%pA_+PS+6U/XU&)I~Dfm^!UNM1WZQ^/iKjwBhgkl`Kl7<ffGB(K>~YG82rEfN(c}6@%XpE5%xb#{R$V/%;2&MOGH&T+{fz{$*BtTD-{;_6dg$Lsbewa4+Hm5&%fsW1LE!5rrh)>>)NYg=fp~y;1eDT|26zQz8f;J0SvdN/^y;;S=pM;_x_g-/H=482sf@FG8{@MzSuKzDg|Z}rx*1m6%Wq8_}bLQH20/(8PdttyB{|i4CeSax)LSY5Z<;~>-k7#Pvj2c*BiLv"
"6*m/r>%Uu=4Y5bz74Q|+kr{ujCPC~uG8Ll*HW(Jw8yVc|0`pZ4@9+NpzxWE=Em0OTvDy|H&H(%y+e6b8)(a)jvoRPIJtWaK;&F>Y>fC5GujJZB8~Gy$#{RIx`6t-Y5D`8`yaGjIG9kIQ-zO07HX/f46U)=E&Zr-`;~E8M5*1M;zW6pPH{vx3;0i}XA1>UP;<y|YA^*I`7N_b0$~6Tk*!cKT&h!7tRO7ruMEk<*H^c4D@>^-`O8Du`B*)JGFxD^eCCDAM$`=uq97Y!+BN=4XH~#SA{tv;p/N(Xd$qLZt)z}O98c5^a#TG=Lu-P#*08XSW#R~$-!V){+Nei_W/<mq9+#A{iliI~RPYV7H<IGP%3mw)4&O8bw!slQED@x(H_)Xp0Gx84g5ZmnN=&G9>K|`kPK^i$n*SrB9Cmuoi+A_PiJQv^S|L-u^9MQA7Bhv#Xt2O%=oACNXl;OeSK=g1iDahSJDX87F{d2asdiC)35c<!aA<3XP8Rj(6@fcXUCnm)QY5dCGWB&/B{0HprtyuXkv&OgW!4(DWBHxz*7fVh#&^=1^24les6u*(wunlMBWYzWk_V4^%8RW6}zn|9QLD$;Dweu4MJWQ@J%|ZoPukc0hVN1cLjUv3lE#3;7*y7~<K<=XBAQ<ZNKjdF={ieU`G#e7<^<0M5MK2-F^7<&ff5gR;E~69dxD+TD-5~F7`1v@gHTKdvHM{IvA<uNm08icAMjPkUAvOX2F$3B06$U^0-}^<62M`4uB~dN<HzE$/*E8s6088^G&fnA^((v{+^#-x>!4gC#B^gLA1}fCu7R{sCDGxmIK-Jpr+W-~^Civkb3b)I<FSgYE2O$m7H7>v5@*DIX*AO!IOf(ze@&&WI3<;6t%LwbnNk{ecGcG#&H|qRJTA9-51^1%!-xb}MCMx~=$q#<@M8p2A6yXv2!ZGn4ydypx8Ne&G6(P749HQqa@b>;g_$~(mJ;rtpE+_}mEhwV{@Dn5a7z`Zt=nH@@C^u012N@X~$MPG0z(w^CxA=Xv*y/^f3E#ON<{islIXpcp*c8I(Nx0SP3BCm-7VPle^C}J^^+4U&8{gipCflz!^C14s5$EMw&kXW1&gB8&KT102_anpOs~!{p(GDWWOgalL4H-P}CC1lOR<d041mLXD|3U_jFb5|nnJ7|Q7u)os3/-@2y4}+&&>!ewP}v{u2SVs27Rb/J*6-540U/gwSDU&NGcE|z04|v2*CH(&_T~^J/@lP26d74292Yn<(i$ooz%|Iw$^_B}6YUBjyQHEBA{tQs8Y(pu<oZQCC*8mmf70+I7x4wg^;F0F2sG=fClaEc2FRrx1von79{k@w<M(Pq;nj9W8Xq7Q=<(W9$NvLI<G#N5LR;JOJ^>%^H21$IR^GYg%rL0!Fb&eyED!7v!6i;91kVHH6cP|Vzs}MW1vn/1Un(2!@)phZ5rXFnujvcY`ZPZmUgMJ=Fe(<3Bwwn/(H-n<CCceE$m8~<3srb44>1A)|3gkVr7fw+-5Sm/5(**vprob1DK|vhKPLAP2G5+x6)4{zbKvM5AKnFy4MGjw6e!ykC<c;R%=1VH|3xY71OO=y/_w=z{__R*L>T}</{xa`r5y7}=ilPpHGlg&55r3X+`F|SYTBg1mIarhbodn15}52Q4mc@S5G*;/5)VEf1*iEj-!32rPTm|M^DFf3`5-U0#P;9Q5e!WY8O5g;7fcS`@iW8e^Bej#MCQ3r<n4d_3qDE)0ShlC8VWBW=krMm3HJ/;Cm8|*wzI+lGbRD$A}06oDCYU+>eO+CWZ=r*6X_bo8AJiy3;VcTHWv5P-0Qh64-P2<@B1l00Nxei9@xd={=LLiDE;)*vH<GX0R$!O8aD+&5Zgul2<~t6B^$rew*!I6HRt{I0^;b&|2Ysuw*)3N=LWWS8oTxX7c%+NDC`zN/S<</8Sn_RuL&YZ=(fGKzQ(%/Dn0qav`FCd>o8r!KkR{9$Ll!Q&G2JC)$0W^2H#5p4hol@4)_WRH31j-kk/!9Ivn21JrCdZ60/xp"
"8p_l&Qw7o-)G`~LBUbv%Dm6R`NHZMv2;){2A_7DG_3S>yGsEV-Ow6tZ_oqEqQTi$XoB{DbA1fvI6IU!d-n2mw=fW%aH7(D</4!hTNx>k@-0V6#|3vd0%OzPp+E*q2Z_>ucI@tuxI4c`I$>7lD+Y%GW$};-=DA`g;xySY-+&%Nb(=4+Y%P7Y~M;2js_ys-7sm>bP%>Q&U9rG#y8sW3!85Id6N&5Tr#^X-;Ao{b/3IWXP_p&Pi^CHb4RPE{utsey2H#zYB6z(`C2N6=g;Q)#wHPag`=)2NcAl>>HIS#cG&(JAnR^1plw(a<s9w`_b@+AKu;gf/;#opSr_%s~DzX;dHDy9;`tpoKQ4La!t+Z;/)(=3Dqf7}@91^V5~Kri$l*!m{c>G7-t9q8Cg4%EUJ/Ugb8%GFLL=LvajOEu/9JSzza_yWy26fE}Xp+wFa0`(~L0`FE-@jLk|HuzfZFcm`m2%7jg`8Vg}z9cpcL`Lccz{U9v_JIr^QQQXS=-ogPC1WQj*d|O51~&Ge^0`~yARf8nLmmqS&bkFp7Uupi8WiFD@GAgB@!;4A##Rs#pgRW2>`8k>_em-|1={C|(mDs@GukjX^$syiwH+nGT{Gk3/R^!T56<2V88}4#|Jx845&n%XkQdGh;Q(}6@buIA3;oOD)+5B{/t=h&;06{|=on}v|L^`dq!TL~/s62-1<1}OHR=mG`Wy`MF$DwA<_nDpJWBln;I>Kl;<^BQ-SDdw`2IIGJOvLe6B!fqCD|DaEfWIYGQ-*c<_WnmB;u(T4%Fig3^BRn1h{-;57fH;1nM/tN7MetIt;+P@8Bon@e=OHIo%@*/}09Le*g{FJK*p56xkB_=J_~s*!45wCte~AMg1g2HBbOkI;f~u#Ui%G*$Vyb=Lb4GIgm~F(f-xA8aD{OCN&XB_4}j$<m09n=@p(J/~L5<O~C@jC%7FEyc7)E%<ix68Wc>@NHM77PR+efqWR6+Lh{2@s^K3LPa*s/9o#R^8AB`1*4Y~+07a^SuEpz4;<&SP9v8vhOC$tBJm|R-&-M1!NUjY(^ClOx-6q{Sxb8~Y8_-A4RSfnkz|q>J5x(V{In%H5A<b3G{Oc9/55*|;0_^PA__p&j2gN4)3C%O+>pX(<2=t/q_xv0S79XPE*bw&-8ZHA4vp7<dSt3X>-zW0S(DCR}*&zh_qu{O1(K9de1`+Ppxd$N/1Rn_KC>)(R5cA6C2k19LUm54}4D=W0GA!`j9zf9A0vrR|pvm+v=_*o-_YpHzyA%Q|88}rJDf$H*@dZ6t>)o+f92)B&/uru=5Ay^02-oP^1UKowA3_^DL-Wmlm/44jA}8;C3o8^F=goCl1`!1e^Bcqr6v6Z-BO~$<E1et/sVmFa)esUw=HeSm72YAvxEsyYEKED*8c-!QGwR;s>Mnd6>anOb_ACY>_x$AQ_~t_f*f/*V=E{CP>iV2vJ}mt)^VIbb)z%U_5*OSi=*^/Fe;}`16Y~4u3MCoeq2BKN^g-y~-Ww!H4$|yF;s0V=V*VBn58EFo^baxp3)m+W03iMdA0XWl)dVi!8$=SKNccM(>dqTx!_w#58|umwAPKR<HtXgu3(4H0BNW9Y{/@bQJ{-aW4DHPU(EZo^=-zNy^!~W%4HEzGYapZZ-}NBX06NwX1s~`T<>Dhz(G(Ke<=gp)6a4J=8reAL(jg`a76$j;_&Mw;r2z%|76SYY<JNt90L/G~2<RY4GV-$iJuDjb=Lv#|4J#bqE!JY~2}9Kc9lG8I+4b!7`5VRL^7|;S!{zk_;l{0pH}(nj79sie(K!|G{w*8d0UHkg@+Jrl`}`E}6ZQ2MG(!}#=k#Jj>&=1j=HswWGR!B>/O_>s4<chW@ahmZ+#=1C_U^M21=OY%DiI&*_A=$5@*U(E`|jBT>c*aFboV+q>m#6h9PIP&6XNUK6GIl(EB6!tAL|GB0p/=2;`4hh&/Jnc+}s-#<h#HdFYG-8A2bEl`>LP`-vjv7|J@AM9M>bNJLCw@-@4oR2L}f;B!9=vI`j$V9@ii*"
"r~4*K!p!y#)fLhEAx0|TDC/%i=FVL|`rGgZx8K_N$>>Ml;si5R&lEA{D6t4I`Qs;</|K=63i/CjC#%&v1Qgq_PwBxG;O=Zf0S8y@#_R{}B-HTo05}ieVdVx*MjaRQ_$m-07CR}=`3<Rh5W3JONj=%_{Tes/6)Yaw<v*Jt3HIp^&PS#s4))=Y-R2vt7zy>MFR%7AJV>-;G4(ndMCcmgEyQ<<3kdbv$NuN4^EcMlFWv3s91bGi5P|m(J+;y5GyI_XN9-H*;=NWEF(o6p93K(+>ELBTs2(gg)+fal/y)c28#6c->iT_Mv++g<3L6n9(BRJ_%Q)d1q0hWK1Lqt9&k5>)79!E=$maAO*y!mO{2&(<Jj3}~^AI{1B=@80DInYD7fwRa7RNLS5&b<|8X^!l6wn68=Jjk!^aisw1/z6491}Y4Hc<xL&A}iEP}t}d$I/)%^64Mx4/%)vGs6KtJQybhH~#kxF&rWUDe3|!+V1_|5!u5C/tcZVDeEKu-my0L^3(=={@l_E&/ilJf#1{e5ZD_j5bhQcHUHvP&(}LKy(l{23_ZupI^W~qzDXYE=eK-_!Rb/WzX&DBEF2K^/moc-/@iQ*MD)zpFyXNU7S|sKLKs25HNDfbKSWjr``5AN@stk0UFA~-(mNc*y6MfcB^t>X=#4UA`0zc~Q#wf$9<JcULH+bh3D3{PCj3sq;Sb=r4kx`%/@w^_QwYbeUp2/1^1RanCG8sJ4Ep)Juq//iIJa0ykp1@l*7I1hJg)<10z{%#@vjZ_0}f@u``H<sBCxLl7<aE`ybDOu8dkjz65i>h@D9lW)ehDc)A|S3i6jcO5DHH9>8(a><J*vH8uTjrKGPm#xPRTx9_r!qAPCz91EUw74+IVAGYbyfA@ltQ/<rx*7pVOC5qzyz*uSvb_X}(cK0iag2Iu/|57Qt$>((S644hZz1pP19T`1c=GVc=2D&E8RHylF+G42<=*4#o0HN(X5;S+{IJlX0m-1/x=<dcPh@CC<@^;lFbvi=qZ8;HjdWC{KcLLTOB<EEfz)cGpY_9y4pE/QuW=JSHI;KzG|>;o)4<o#;bKNq18_sZ!aB)}qb4M6w}M32P)3os+*6+`W|FX7fN9t|7bt/+%98p|i~4h$(B`RTXm{QB0%OFg{@>CHBTF%vBD3MM%43F#N*/J^MP$|T(40l*X=$1WDjFgWNSsKPBNE3m)OD1U7lLjceb3FILl7a8/0`86ftC(jZw!sZh;*~T>6DBITh6GZGB-Rb1cLc%}sEd%{G2Q1tn{@v/N-s4ib24L$WV8Q5Q@*VFE5d8l(s_6GVrVI;vFap&6wA{u3pe!`x>6DX;JGu&dG}s#sDD*2uGjY)$1Mw{CGRE{q2L&121oIOK>GYiq`wkTI$|kk&QP{lT+3`%_88/3g=CN)dKil/0-JJB`F6%wT4GkO5{^clfAdf2{M+Y4gT`VpRI_}rcx5Vc73xN^q5*6zdSMA#n%*G<K8@@RLGS0CkuQ>M2nZg_+9j/UxL+sfqE*KnHsQfe@_To+OCjkly`^K^+B3IlXwC*i!=eUu2<mEapOXmmXxd!1a@*3+O*C/X=DY^oGMIsF_T_h3i6z|*f8!9R5)7uy=RqI3o9VF^4^t<P*_DVU$OX=C&8qe$j{{A)cCrS7;%D(2v(X#+C(Dc=EG0`Cy{e1$KDfJL8Cbv2ORpQYEC|=gGcm;c~qdWi&=bfi){KTRbPYKr)%KH/fFxD/Q-@1Yp@iYv%vYFZK>({*=9MHKW3fuV-z_z+f/VLH^BQOVl6WsVBy%E{-#Nhcn^28-L8v*=|0Lbs^4B7!L$lv0{%H}r(D(D*t2<4|KEf_21DiQz3)Hp}wG0hmvDZVk/A@TYvC@J|T+!O$X(FqSYy2ant$K_Y!9celg1|9RiRptQnCc8Se(Z~P5Q46)bBG=0DFDowvG(W@RDIMv|3d`x|_UIbG5dQ8G)DtWGB<IK=$Jadz&IKO6NYU!f3+v3^wfp&`3+*(_665=;6!PCS|Jq6L+rd6D7+=&0IOpII"
"$4RrW|04kC4df)-<P4;%>)N42{jT=h%m=@fx4&dhLKW=(&@SVx_P8+YI0CcctP&H/<p{k|W!yr<Cj8*)/^wsP^fc6p_7B}G+2*Vzwc<{fYd-eB7Sp@EeI!If{PKpb&7v#E5ERtBe+S(^=_t8(RTb=oMe+T~L)z~^;O5lwEcV7f;DLKJDDMdDxcTl3>}k*tCf#QOLkYgymDC96`^ZVl2^8!aZN}zP6Ye25/yoTLAu{Pl^X|/_@PEV(t_<t+JnA_7#T~@U=&@Qetj6Fntk}B(&IL*oCjBGb2oL@oLjxqtRL<h2<5#L#@XAp3Ij=dg|M{/d0p9mPxkL2K>)dU2w$Sz`_1iQqF*ZT>/sWWuE6pe-=e<+PxY{4>FE^/BM9kmjU<%19KLoM{Ec_eCKhfw8&/=BS<NI2r!r=d{E9>x>_}TPC*|JZsE6UN*53;z4^rh0qEz3aICchTuDBa~k@5>v=sa!+a8a%u=K()=evqL5j#+%$`uGBGn/`/-{@dNSg<)~PG%&pS#6yDw6QH`O}Ci_D^dJ+!N5%}(>JI_kZJiDXt>9@u<G5J#)=L5PQzvBm**EIq=-{cd;!0Sx(FgH0hFxW7*G1bie(6$V~KjH%5YV1Gby6n9Z/u%UbKuE)!QBun^<d0<A1m*fB{R1T0&Q&B@O20gRq~sDT*BJHRA*$TL0}78k&(YVy1N}C/Jqh*f0/J6+_trcJUD2Bp54QvUG2AB2UqQqZE&WbB6Ur(YfAam(AG#pJ5G=pks5jCH&P6<R;}e}=7w/<X9VEl|SNSii/V3RW)zwTe4/uJD*3P{WBdx(l/Vw>;TG0{E{R;UH&la<B=HgsxjR4mr(9#j!9o6d7^gPE/@++~y9l77@2jRTHJ@oG$)9K33M/qnv=0ay-*hE`W<*ON2G8DDa)K}wG4/3x+>aj~D7yR(l0m$^e*&QsQ6`bBd@25)YKJA~^>g|h6`Qtavu{@&C>)5A<<m7{K;rDna+C2^8LlYJL^eZ(TUjX<7Eg#L~=Fy2-<Ta69F~QN~+`0rV{Q&Q<$_DE6`&CF5EKMT%>XKJc!yXDVHU+yE@b>VpEnyZE3-tfqO3@SnnG@zn%RB7X%Izv)!t*sW_kSoH2N3ci1JxZR*C!>&1nCYj0mm~h47S|a-8ApjBiH*EG8G*T^#Q/dwdlkUAO6H5{^RQo-w4M*{YV`UAuhB1/ouA$(l{&/0UF60E(`A=)(r#f/06!@8VMZVr1&c7$P^9(_0{GF9Ow4j8{ZN4M*s@!-a8ET3A^my^OEDr8|wwX4fyTw7Of<lHwz5z>jHLF-_Hfd^GQG`$@0XZ>HD`X7#K9nXzvl6=e=ky;{-K3`KclN1i%*Jrts|iB^^yn8cWdBKMUjj9^ytRzArE%3bF_M&>`=)8uB/)6yh1ot0SuV4$bxi`qbhdyal#@3@GRN|0^X4N}vE6%H;&*7r6uF8|vyC2;#/jA0G;$6Ci&Y9t9!@tRFTF/1MGZ93|oq)hYev)bI`_6f`PcH`pHk10f_a2pZYx9}Ofm7wtV82/kc2)&uGF/|ulp4+-n_=aJVzIpVPQ(cR1X{~Z<5y8ZF!9PaA~9puCW|KTFvBTE|V^WE4iA`SP+8z}Dl4A{{81_|}|>fCTe^Xc*f{N^v;{{`*o@7^O6^C%;eA}ay$^5-;%`>xL_&<};>;^%)cCDk3`7el`!^/GUD8xZXJ^6;~W*~/}_&J-sKG1wc~AR+723CmvrI>CxN<Hu>m*eL^xCCm!O&nx8xCj$8HAJ{OT!UW``y#)fo{RcO_E!y+i8!*%}/<UEu{0-Y2%i@6$yg&*uAhJ5)-$&of^u`%gK{zDv*VVxxFz(mrtrG411~Do=6W`gMHl>fS`sWiHCjtv9{Zj7=^3*2n6P*&(4b=k7;u}C(DA=r}M&j7tE;XJb0{C10KN<>P^TMqa7|tCc>/6!2^biK&Jg+{);{sVF2NGo0BiS+%&FyB_`V=S4H|N(l<Jd;E1=7H#D<RLy&l|_iA/clVE4AUb#{l&r!8_#uFwzAL1H$D7"
"*%/mk*2=;|4Y^qwn)cAQsp$B}GOaGjK>~o!;j6AC4^YDR!pp@;GzSRR)!WO`U>C+y4m!cOJlW6M</9{c(^MNz;<yBU-y1~X;/xNH!x>|osXNO3E*ts4xzDEt>&td@#vlaj1u!qq2$l)S9`ya@!oo2T8bE*4c=oC<^f3bs`Uv9>2kHgT;;Ly_9S{HF(IHb2=InoS/~x7c)$8XX^C<1c^4{iA3{c<G1P~$GF7_K7GA0+%HUR-9%IM>g=OU$P%0>9;1nI/K68;O5C@IR=7uWjdIqB=+$nE/~>fN#>@joInBh~*eCKwnfA-(>NF&`xd4&u!NwYnX>Ai>ev@Y3h|CK3$p>%gf%K(88Pspt;M6ZG`f/Lip2;Ihbb^a~9a@/|a7qvIJaJIRYYLc!;UKO@ckEJfe&Bn&$#QnF+UJT3jd-`h{GQaQOu/5^0Z`3^;n(>vuY38*MkAPpBBMEL3J{zN5e@7YBt^9r=yp8&l5<+Wjs#6Bn@H-Qfg)3hRE_y3a5/u#t+y43X/|N9gOKE}|<&r2&V3KbT$FTAJc3ktu$Jt6;a-M*mBCf>NGB>_YW_y-0a&8Xt%9`PBexfUb$-a0L{QPuUjI{U}7K&l4Yzke(KufYl`1C(C5X&/|NHPNLZ9sT1TBJuMJ7c1oG6aK^VFV-p!+~5z<)wvto78l>k&lBeG/PN/V&k`3Q>f~)b`V1oS7$EK2;t`FV5C9|h6yrVq5lqkB^&jd-/4}/7^AWuZ#qQT(-r@QF0tqMu3L5{|AKd&GDCzOp-0%hR3jfjUO6u;NF&5E*7{uG!9qHWRAmR+^7t/#W9|86/0@L36CE5e_zwz|f/`Kn;Ald}g0_EG/8mJEb^Z_XTw6^{Z3PUjLRXq$G(B4Og)-$=dHv07fAw(O89tZr=wp0GP#vKm`7)>lVusX!I5oH$k5VFGI`Ct@eIS@Aa7>$@wcn+uDCpb&#^+l!f^Cf}HFuYt9hVtI3=*TtB3MmW$XZ{ek7PQ>LGIK8C<D{EW$1(d26xP5/X!uOn0o-TI9MuO)Gtto&9AHJwYsKIzuh;pnpZ5bv1)#E#${aPe<<Im-l};***67|Y>OoaB<1M9<+1e=G$w@4_okmE#`Tz3~>xGV>Jlh^8C%`Df>K$JO8!P8B1Sq^VDZCrp*9zRaJ^(1)`8i4+F+s///Z+Kq*z-9x;vkV)0|CCZ1<miF^)m9H-{l+p2{uU({xbLR6YTZmy#`P~OeMiM;n;vbMNj|iB@ox*D=3Srn!WS(^MCK6-2GTt&IPkH>*J6pUHjDjNC*B!C=#~rE7}4w$`&6R1KtiP!1DR#R~6sBKRqZWIp5xEvC+)XR{fFC`v~7M3ghMv5Y7e#&L#^H{g(SM_U-c=DilH))a2OVFeJ|s;M+<ZDB2Um<N8%95hMY~*&`|rA<lnl*DpxnCf*P7<P3IQ9M+q=^uQt1^ep>/^71h+HR}Qh_xjoy+~xov>l3zr{{$T(<;i(gG9@3t0|(&d=L1qQ(#Qw@<Nbsu-pD~X6a&Z<`Me6jHyjWo9Txd66$UlT4CWFEfo207$>pLx%<6&-Cq>wzIQ%/|B-+6wv&ypu+xhU}<J=i0_YK(o>BxvS&9=;f|FaS)yB9cNDoQX4-Vo-a&Dzx|+Ae|JN#-HF*Cgt^6dU=F4*eZBCC=#C^YcEqKL;R;#5}XV3AM;*52/4>/RoZCza0>MB>~seTLZi1=/<&}<l0km(r(Q~vI+C/X&hqu92GXyA4KHa)b=C;{YBNtkFp5<0`~GE1NQ$8K1V8f2hO>zE%YVEKix1W&F&`lDHGl<=i9R}8ps0JKj<C0zU#Y4+_3`RAfMUn>DzG;Gws=n>btH&B0#ZQ*r8}5(jZUV3Sz@X!3w+py(K#*xAda;-SrvUkYDW33Sb%&0MFhnFAVedFT&3n5C0V);va<fKFk8%Lh1YR2o@B{{S>XH`%eASGy+DZ0}$c&wcV*UwJm{9Hq5y8{Mbe#Pbqr#3H<Mg/UnWl=*V>0DB~p8{=DBB_74=+FE{)oFS{DhG6M<U8LA}|"
"Pq`-qKD~szsWUg%8JajE`tu0|v%~Tr<HuS+7VEbt!3Ge>7yR-i6j%V&OmwVN>b<-e22;HTVHW507tPn$%}vtI{OIIeEuK6Q2ULEo$@CnpX^izh-7=D%B/hVZfBh3Y;RJ$t{pS__Jhji5|2RriKi@16&bKw={Y(JT)>EJnyvMS+3;;9-8`8y4jo$3yEC*Z_8w9-vM;(kQH45ak=h1*4!MY/QKo+$A%q||!bS0a!3-9CcLjL=<PQ>QEHwUI#{NPI0OuJL&>&q`0;_%}F7N;t*A<apw0|-XH*6KUqMeHg$RP+;k4lxrZiWhSuUV8j9)T`P%zD3zB+1v4dI>-4m!CKI!F$1<`ujlqy%k}UesWdM@MW8TNBTF_eIUx(<W)a5O`d4DYDy&8lFrQ(dCIYD<8v^>d&kV5P^vCZ+^Ro3W`~+/oFM31b%H92@L%YRXwY3hF^P@_+8C3_iU)IBKCKqp6V*sxiXJ0PmPUxXXs16_i)2Gv8/|~4ycnA{u)vFs+(7037ET*UX#OTAQlE0$ZHO~s+H0bmXCgP_=y5BWj/tVaX;>tNmwB8FGHYUpUCol-@*#@rV!a1@U5-uS&);N3VK{7*90|O-y10^&i3_R!1*6rQr6tlr7=iFr(p9Up0P72NOzxVI((7WHwA}ZZFDc`i/H3d!vC-F5S5gh-|-QUa*tPutY=NVCFM$s5F!7TITI}IW(G~n(U%HiiO3K=-39vkR7+HgNp/nmRd8}7&A/Q)!$0S@sc@W#p<fk5Fp>=q<J/n&PW@8`>D(i8F~9}oXA%hK/1z3fXLGgb/q3B=h5=N1A}03F**Ebk<n<O-21;mK1Z<F{IR;@*TaqW*s^AMXol;2wEU3;6cz6)(Qq-bYdZMb=lSXxmu#`0<YRFA=Ty`+NVm;mKxr;;#yq;jrUaFJ3IxzVxiIVBY{49gzvMn3o!`JwL&wR;Y+LT{8>AKLF$kBn0h_SMcvp^u|1~1/*1r<hf}XJQCle(5VqF{H/*M2;FWZ+y()c%;kvOH_s^B3a;6wARGWj1t&NbtRYP(DP2x0*DC4E%k#-N&HmI&{^Qf$+Y8X~JsN@0#I#o&FtIF3J}D5(Aj8-IxhU9|4I9Up$3zYu0Px4y(C/npAlfm+8y(#O6X@/wycr*`0#~=V%g)%xBpFQ(8YTJKL<FJE<f1)oszUD9;EknHqxkGSOF=n*3k7*YC*t8eI%8P-I^+i^^8hprB*Et#;V*qUC-)5}E85/M*uUvjs@JC!>FZ)2&IsijMX}o+aof{j7bU>Sp2/OIui73D^Hver=k1$U95%nx21xYiCk-(E9uV9cIoSm6)cg;X+z|ooz1=YY5+f8h<ry^*JP{_XGS8*;)<ekx02>amRM*wL6|<ts(i7P52pr>{`~UUu4g(-G72reMG%P&b+}F0HD-K2;;m3Dh2Erri^gjuxQsoK{_7N=J5(d@/QuG+SD)7o3yBj&O;^A~<!}C1k%<-TH*U1b9$EZ2%1`R9h<M)g)3Cr}q3-$kj)CUFm923$Y`>LHP{tIo/5i%Gs4b+5Uz$W+V`P%7DuoFjV*9|h$Egb9R&9=k(!rcba@bd<<Rl)i<F2+ScR%;sb7E+tyGBjQIPO|SBALkm-RrMp&4/v1>_4d!y^D>$7KZ(pN$qY!*NlZc|>y)YXRSeZJ`h{8Xe8b$mM+Y0hEdcgQ<<=-VC(P3uK2*{xC+peP@96oZG4G|==M8#$XyOt=#KQUZ!U|NZI=s/~12EPafy4T#9neAIB@yrjC_2;j(GV~o-z=E_7AxYiME4KS`yso|5g-uD6AvdPTQoZ4@y6}kRDs(3-}cSK5WPnFH#Y^l*Ez)91^+VGGn28<@(&zb<pP)$Hkshj2h-Z$+(Y&c@2s_}A>NBK*WBVhy~Y*R47xP_J>6~kM^!BpITiKh/qvRzoa#ThKn=*Lt`I/JEJ(T6IMwyIBnB1|R52pJCr8aL+w(f|<Eq3zu<RoZ+45SJJ=V;p{0Y>oGS(@-=<!Pj6b2hk2BI*tDAUVG+V=0e!9V-Z7yuy5"
"+ZFkwzTOn((k2yTSPT0KD)Q>Y0>Ggo<8eIo`N{zRD`=yE8RYu>Dn}gVANR;}2|F`16!h229LxOWCC4Zn=n$bV>eF2pGX6/&+U3_g&gBakA@vjg_0l8eO$SLWOxo;{AIk3N@-ZLCIw;WJo$w;mCP&NI9g({kkm14(^(!Ub$$$3O-y;OhtlSVb!Sdk<*VQee8q@vq$2a^C4a)wo0s&Q}5A_1r>2OLg3i`An5E~E<8ZXW6PR$-O_D|ZHMG(#N80ahv!37cUzN2Hf>X;Eivj)wtI-o2jEIJYe1|i)OQ5R9<SH`-~-ycUS94|5D;LV{vQ_$Hb!N|;%&Fs=/9}em<uEEz8tHcoHARlxe2>N~0M)>aaLeAmm1Ks@AA}s&2e+9H7@DS;=EgX`cD$cI)EYITH2gDY+M$O7Tw!Bv5D4Z7>j`In^z}76NPVeud0t<|j^uPZ9spvnNBi/xYF7!I`4YS%nB@e|BFB91o5}ph%21En!)#^7n1jRsGE-Bu|2n-ms9o>!<q3gHty$mS}F5~X!T9Xz*VoN|4INI)}E<NT+JIVb8_{Hod&*BUp3i~w<$o})o2%q*J1jy<6yu#rDQ71oof%N{;EZ7Yx6S)n(C;Ny3TVd$97vH$`<-VLaMI@ow3i8$f<H1N&{sYGBs8/O~#RyatF83>-ukQIi)EPO<G|JPz^%3X_6wJ@JF)k^-C!F5d!Kn`MOabl{+9L@LI3=|H7oYS#7is$63jFaQ`nwk(&J-BK%@Ym8>KQw5yCc)ty2%wNHue!h1s4x1X5L%)BJJx68Y~I%Dfu2T`p_<o/3xe3=iPu+&KKPM<)g8U4*<P>^u{12Fd63!4XF183+=vh+~lpF^7tp=MMn>q5S`r<RPZalS40m<BJtn^H@fBdf#=M@(WdqUz4zh(DjDej<F3F~5e*aA7v|&7+U&^M(zVMG0w>hUpb+%HF40Iy#Qr}Y!dUDB3NhmvGUOi#_VVxbCihGDCGRIG>jkPW-Q^z*f7s/`(hb;U>8qt6SuHW5/UV$c7~MwY7pc|8`SuJN`}!8(>Wq|91;m8_<q>l><jPen=+v-SxgFK5)7(HG2Mj0kC_V>_C=$gM92WcI%)120D%b;%+Uoo27a2QD21~uZA=i-i_U0@F_TCfu-xTfd+a*K+_P->#(7gWY$rsqOINs^o1OM1H;|69kH6Q1{@E#KV5V8#}8tN|s$T8*n0TuH4Lgp63`4/<s;_0eUAN3*a;q2%;`WW~ZE4}du8r9U!&gk)nE+0qF*gyU94yz8t0=R>e7$W%fpB&-J9;Klm>dAm1;|yVK;/mdG>fFd_)C9|k<KDDO1J4)ZK05E-0p0-O31PVJz1ke}-Not+)yMbJH3Ug44@cA5Dc/)z_ueBSg>}G3l_Tg0**`A{5alKA;m(VC(G27A64vhn;<6Zqy9>kbUq;<R7CROB3(VFT7upj37&++e49>vn^7iTABi$7!0T4X~Bk~~-q$ft*/TRSdLWbfM9WLAHBn|P|Nf0mD=hT2i^3U<ME7Tvr{om0a%@5%1(-rGA;{tvT4b$=I/LhO/B/@r2/N-QqxgF{)+LRUwE;6tasP+8V6*|M|_Y%N24&2}#/yKsEH4NzK3mA^A(%Z<t@bDMuCpPvv{4m-02i^tm{DJTI2`JCw-Y3hxC>fvcB/e-@^D6~=BOl%H1|k{%9li+e89(OV%1<EaEasvn9~I8#)i5jq6VwheJ=Os~+fG2E-z-+|H44N|91gm{(9zkeViPN&_AMbVXv9S!U(PFu7d#OA`Saz<*$5!>HbEBt8XVm>wW;6K%iZ/2>9Q!^%Le}OItUv#E)_Wx$NSy+Dh1e&>F04VLdz<&wb!W/9wiejJyL;2CEtua5W*`n2;I0c@&N1lzx*QiBeq8<w)Z{(zc!;|VZZ9QNy*1Q`w7|}9~T;S0~jaaCzkp;1Hn!7o47>5EoC32yIz*K`TN51$WO(_^)@Wl1{dYXH~m%mAx/YzK_VI$-`h3c;X!+g+Bc}u-__BvEg0ZMt`pI{wQU2XFeV>zcU0@t"
"r|ZiH2n4n))PJ!z^W*{xGU-b<Ecz_fMcup6(JU`>K3vT<)&V&|tLb3DWE2;T*-ze05Tp6cT;Z$v2G#QvE8q/NYSO~!=%mvs+~DlV&h5(S/HO$i(fC=ROVz*#7spZ9h}0v(uq->uPFaTt)v5n3t)EQ`K1Z|<4^7Pl<p>eYy)d}TC^c&Chb/QC*)mDJ!2O;4&J5zv8^JbA6/Vb@urLkmU*Ry-Y4W)N5ittsH2*iATo>>qJSG0SzRZNp-Q11%*(SY1(yx#+|G_CJJ4{c&DXs|POE(xC<98Pi&d+Ag5Ak%cX4;ka9XQHRHXzyvOt#tH@Vx9f>ZhU5LBgHVxV!_W+RQb_+pi>Bmb(nEH!D-hEzi99|CA2X#>$Pnp=JTzX#x2mE}!B(s^>P_21!cqyL0)oy~W%$;^/9Y5(>Y29XH*pU^B-g(f4ZxUc)Iu0|6k*=+26yrAxoc9iyL;J<haA$>)@^upsf<7eH0%ULxK1^61j#)$ijFBtz6qu;#$/G#^zEFzzw8YB=D7p5Zt/yE^dpzPmg*tIOgIBQ/hX3_w7C^19j`AW<=1E6*Q1+z=wO86M=4%u`g={_H/mOfupBlhoK+q2UrkLI1uV)FZyMVYbS(87&S&A03iNtdVI&#V|-jEH*(J)JNaZu&~f3t3coJGY~<R$4IZyZ@~2A{MtV-4eH}fs1HZT>*BUW%0aKUP5R!bLEj8Aj>4eWxEmM8Q~*@YJTljz<ku#-{RZgs>k2TOv)siT95iJCHz-29><P^r6985|>@0H>#eo_X%NFCpYarw)AvP~Z5Zb=RDjGetS;K5c8p=Xz1nR{$+1((>703O>9/Vw1)~ZK4<gkb&CEnfJ8P^r+T&m^BH3KUnSuw42xuZcUqybd^2|D<Bz98bq#~aKw!x^sh86^C+*&fuwN)*%xuOdeg8khcT^)WgJGT9m=)<K2$DW<1N5ws95>FR9yk|rSEC=UMWRS4$})wkm7>kL{(F/uuswbJ(1Uou-NCmuA&6de4p%jYj@hDOV-q^4Ou$P5$RKP>>P=>%7$Fu(p8GdF+4MByJQ`TIT#B>QkE/3Or{K-2O5I1tz=<Buh=x5c9r5%0d}yQ%NuE2GT!EFL^DAu*=jv84$y><v;XAQ|HC`54a55h$qv%LmNiB<#c6%>0DhD+&Mb80qaJ#tzI5+U-*PNd^`Fze@wt8o27R7{%iP$Q~inx%z*^6Y>I}CG_O^$<KWx-8JXb7eK)x*Wl+WMztl}J3tV;%Nzj81;pe^^CiZyxY9TH@;R91N6G9dHy#`/Ozi6rE!!!zA=H{s(F-l|0^8#p/29p;7XT9J2@Vf0>aA9C56|7w>)%sD%G}-09m5/WN9-BaF9Xsh_MSc>uU|*f`xgwBsv^Ox!T>BPx98p8*Eq+`-$d)hJux*b<Mh9UaI*tLE$gJ7H@w#S%~<c(;%Y4{z_vgb9|qx(it3-m5FjV<R!vqh;^|T-xZwU53r@d8sMr4E9vDwaH5yvhdgn^Cp4r51=1N6y&i^Doj>_9j_B&if<qNZ+_R{ay7da18rL`_X/uSSzBkA*/v42PUD9c1i^cnoq#@nG(vegAJSN5<20sh|)3DU_rOl;)r96zE@y0;tn!_z4RLOtEu<t{7>#xLss(ka&00xUq{&NJt&Cl)XK`32ZHUIqarE!-9N{yQgQ#!$c6HpTY67@fo`)GHwDtwj5{WE&yXR4)ku(#E*o()-FK@mauX>A-ni5&Aj_LjpFi2D#YLz%V&q;tw)g;l`wl%Jg2pe>$-`9xME49Mb3CQbZ}|AiMlUSo~J+D$Ky|!t^%J7nC0D(=2Nls-O1<@CWtjD-pyG1DEyd#mx%i)Hf&&P4%@Q>2iXW)9Eq%^&TL~!!+~H+3Mjb%Lmcx3ntgf!a3#SE*kDLr2RkjS>Dw-3Kt3f0_`AKy+7N%<A*/01oAKw%hbiq+%65nE)xmoEgSp$^2f{G{=a@11}@V$7~lHnG#xbmF#/jP7arr#xa/^t!5Zio+Tt1++u{5PN$El#89qTj{J!H2CL<@iCEouQ"
"G3hzpJL}}s@B/AB</Pka7cU7A@Wb7Ip!f1xC;XKq+A|maCENuaJ#0lDNo&&!ukjmN-zg~LCD_zHEwS1tvq2L$w7a%t_UAVaszEBiCq3}-%)hx/`0<;Hs5Jf%Q>@oI{Rm_-7T5RnTnHGt7C=smIi%mv676HJG%y4fAIt{L*0}c;1<N8d2+8OH79b%UR7y!EQsf%$0=jDb*3BBo`vWoWO#Lv^>cTODRwD%KK@-LPC^_=SHOeG7+0_9p5e~8d(H<MAS=+)d;nB`u@C+vCTF0j1)f2rDj|lJO8t)C<{N4_-Io!xU_UuDG`xYr1DmD4T{XC)1^AFq2_ADd-HWNe<10VC1^bbJH#t`r@2Po+7@7FW/96Kid%`nQ<|MB{vQMl{FuLvvK`U)_~R<7gzLFK{+<Jw7u;rDeP5el9+*Wb<a0KGNuKt)il{>x^!<^`dKLJZW>#/!{wyB8&_cKGV@95Vf2NClSkf7Ra3Uh(NW2{;/~Mcvau-<JQ@1M(5d+4HV7xs*KX2G#P&F5c9~;(C2Lw6{v*+%6$MOVQK;@1@Q+-=g^+0w>&t&05a04JfSF=p/8G9vLd`+9uY%I2S7s@+AEcKLZF2=FY<=/yCwV$Vk;$@W9KGB;QF~%P}Oot}7ngQUf*MJ{-#O/n}qJ+akmncSOuZ/PvH3HsDLhIaVOW5XQQ()bTrJ<0dIrxvW4{*H|sHe;1rj>mGumAGQD/Thc;P9nt4NBS}V|77ok!-pd!t-{t)T<orZt*|s%6!|W=-7!|Ao/h^ZOyR!VW+z~Y+KK#oz-;icO)XO/P(kUFN/5_lqB@@^GyGYUB^GGY-$td^TP75L|@!}TzF3(0H4/(Gx{web@!a~h~{m#p`HsrP#/PA)BzbPo<U<A+gGXMYn)8@3t1_;i_F*Uvr`RM@+G2T>-Hz66(71GMB<=|(g3`p5B&b%Kcp92%<XdF2*=>a*k2l(6<Ui>1R8|e-(0ue#oKI6^o49XPd$=rhaF6-3n(x&`G${7z40ubjI/pP0;@44&15l0&jGdrdnnx+UXv>fj@GEyx*+u+vs*dV_T*(K-=7S|Q+>mx)RPaEFazxov&/>)u<uL>-@IKm6==n+aCP5Jz=KFs3WzzQq3(g!HqU;Og%H50(~|NYh|<o/Gq#}x}v>8gHJ0Q_peXF_7j*dDx^5ZobN&-d8K)tm734J_Zb7VYjd9U4erE%(40K{zhJP0P$i-!6a0$sEl-*$o<xH2^j50>86fwy6mN7uU`F*3%K+&(GkWT*Mi-67CZG=F%/T)UGf9vcf|a5kYDK!zli}<>Aa|voh!3DiaCY&M4O5Zx7>(3HT@&0o55Qzzkgg0Qw~V*GSN_C-}sfD!#-Qu`%<Fm;2!WV/w)j8v>@R+RDWu3ns;`;sq^=0`Uf4Nbp+%Ff}W*#U91P3=7+1zbWJ9&A1gS<ThLeY639>B1S}93ex/jF*sPlDcH_O*fdkT>-1oB$q^LY&JFq4IN{De(S|V>;=mej@aN|P+K}6&BC6Ga=;lH<7Z#&S)XfhMKj7OC6zJ~w8r8!-@Ej7@`|{N*^4cpiJJ-+m)2%l2`V86/vk<p|1lIgd+Bf$qVYDG3NJ=u~L;s5n4@N3#RKxl3-6Y{C{>za-7Pczv<@b_4DBA2C8_Fk2-n7%/@;<#D$JG-WNe1cz6|5uEE/j>UJ4F4eSjN&1&cE!#5)cC2GVkpc{k@/WPT;g%Ar%)K!@256-Pbo1!RXfJ$|gF-I}QlU7%I%u9>a)~*Fh@_^sUzs!0j/EAMe/P8Br4gEB^3%^Q^}y&^i;2vD5292k0R+9RAh5tlbRM{oCP1qTKP#t>~Ue1nK(XHqJ&/6irVGI}_RLBQQTrTci#l;LUnI22TV6f6^xd*yZ!R)!o@VEW$Ap!RIsg9sXb<umc1wO!C5(3!hGh4JozIGX&D&<f&sU1P&k2BNy}v-t_4T4BzqRAN|9u0SfppwITE!P4E=j$l47v1rc>wPT;Mz-r>G|`T6sX*aiX)%f/K!{2(3UCM@UnPAb>HJ<x(KG||cY"
"2qPs58r2sV7`Y)*UgId~+wTC{HTvl|um{-P+4l4o5&HwgUfDKG24f8{IUVlWEG#rw9mV}G%<O$($_EtwU;W53`3(IC3C0E9DcL1FyY#)u!4LsLt`!3~C-u/w^{*t*B{{6{ARgM(/<;nm@C)9y6+G+-ssrjJ^#&l^7YfP+AR{0=;Qn@eAsYAN$PDQeO(`_pIvUpM/rQq77aH(^3=y=y1g*=3+vz=%LS5F%S=>ecRpHqCCg0/AJU9~I3>bql9<ALfH}BlV#jGsF|M0^{!5q<qDaaQn%tHDLM7;9^D=ytWH8a`a2ud|mGt@8==+|>Dz*FPxHSq`$%0KDh^r5/GEW<1v(8/#Z+ZPod/iLOVD-q$#JJlnu7(m6=ANdc*4BFzj5d6QaEDs3S#O2-w3f&FlLC(wXJsl4**XZK/4)p-}+vv3J5Ild&Md}a90T/Q#E6f$W^fwg;zOd5=`tLH5IxwX8`54tiD($QeFwyr7wkYY|{uBQLBG*HI5ffbG#QXiaaqP@4>H9km0KH~L{WjjpHq/gkAUSf^L(a+1/65!vBosHo/*<Ec`XR%(!9fEF%+bWHHrf_PzVE$FulU=%FYG%d3bzc#K^OWFNb}9q-{SkoF$){eE$F)KvO_55G6kjRDZIYQHpL0rJ+kx9B{jG#zbY&6<Zh)/sjKD<pe10bcIfZU<g6_tKf3MHzC%L6ywDut66EpEKoizL!9EKbHAucJXUi-i/akhE7YPjyKg$jv!7*~H$qxI;8@SUgr5w+J<&eH)U=hw1+dwD`@8l&VJRXeT>eHHeK_ev`+u`xg3Fzmb+A;f>;/}LX*vudB64Ru&pVSM)MKAv<`q=T$H83B_IrGQi+sqo+U(yA@p}o<~4npnUOERpfHom&p3/9Rg>fUTI2F;M>4Nd~}9-9B{qR=aq-333bM(D-MrpL|rtP4y$(>dPhI5{t@DdHhaJQNlb;4freGdj{2CGXqhf*isD1wt*+Dykz{z#3)2*5eS~P3hb_)d|_LC(BI>4kr2#>LyuJ6jnv{6Z)M1+3P4U^$}#<J/yy83J$@v#bDJi+1s|f/Oi3{&k=~yoa!tj6(%Lr`v~CrL`*S1FdfJMtby30R_`I-5E0%Rh&%fJEg165Naf$j^tn6kO|LiKSJ}oc;Sa7O(vBwowU_SR<@VG4RPQG93(>2o0/N68<OQ<C3<|a3ECKrr7Z)S/+3+/U2^7/OH_^*0y(b&+=gDekwgpIK-1tw=3_}{z`{&$0uj9tWGs_P=C%M}3Q3*UAZb&}*8VkPfJM|vqG~^N50pBb7Ne=m-&<wr8!`j3C)Egl+1mU*zzz8uP92YDx7ppAgIV8W`@8urwLj2&fWB+2-#S`8v%^VdZ8T;dYN;z^AwZ;yS1)uRB1n%72uQwk=0)a/_z{(%#/QC6/Jq97w!uQ}L+M@FR@/~*z;0l!E{1wI{>&$;r_-6e&9z4Q!Gtw9o<_=JoOj76xGlo9(svj4Wk<-A_C(qa*x&*Dz*tkIITT&_dwM5Gp3(Fw50oLK/t1iC@=UcNOA^K}K16Z<p$Q-3lusY(iumdVtj{=8ez~eL5BN_d#HCE3P5ARsn7!{>$nwAFUZr#|^^U=A$RYl$W8x6m|7}&ziT$dXKn$chD1FFbGt}!OEDw7!5$HY+P1>TJ1Kk4h#0kFu@)Q|l{;Vn!(((F0MH^)~x9pOgq_6_87N&n^zIJ_Q0`z-9$>)3gEIiD/@1lbU<$rlr-IS1!Ix6rc56VEIt=j=imEW1N0H!ob~9}46EB_%3YH{}l-=6#%8AVl30@&6Rx($oXL4(2Z+<Go%c$@KQj$>zQ$E7bYZP1w)y8}6&o{R0NwFGUsVAokel@bw`8IxO$(FAcQt7R|eu`or1p=;9%_>foMwP0}Xv&&>$j%O54TT-(OA!tmCx{(/lh)I(18(zej#<+g$sFa*pYdMu<<zL7g9oSlp$X`zB8rlrmzOcEWWBcP`lcP3IPqNXq<5i*G`)Gw4V$TUbWk1C!kwk($>AE2Wfa48d;^B|om*Cy/NG%e#S"
"9WHw;(k;&VIWR/m$t|`kh%FK/ZZOv>Q7j59UM2M+b|-`-X(&Od#2+^-s4N~Pl^<aA<`AWOs4cQ9i!2l@ax8Q$DJ~o<NGyXY{V7c=RV_FyRwQC2Zz-KCS1h0|C@7vR-zq34";

static void init() {
    static const char ALPHA[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz!#$%&()*+-/;<=>@^_`{|}~";
    int lut[256];
    for (int i = 0; i < 256; ++i) lut[i] = -1;
    for (int i = 0; i < 85; ++i) lut[(unsigned char)ALPHA[i]] = i;
    std::vector<uint8_t> bytes;
    bytes.reserve(112104 + 4);
    uint64_t val = 0; int cnt = 0;
    for (const char* p = B85_PAYLOAD; *p; ++p) {
        int d = lut[(unsigned char)*p];
        if (d < 0) continue;
        val = val * 85ULL + (uint64_t)d;
        if (++cnt == 5) {
            bytes.push_back((uint8_t)((val >> 24) & 0xFF));
            bytes.push_back((uint8_t)((val >> 16) & 0xFF));
            bytes.push_back((uint8_t)((val >> 8) & 0xFF));
            bytes.push_back((uint8_t)(val & 0xFF));
            val = 0; cnt = 0;
        }
    }
    size_t off = 0;
    auto rf32 = [&]() -> float { float f; std::memcpy(&f, bytes.data() + off, 4); off += 4; return f; };
    auto rf16 = [&]() -> float {
        unsigned h = (unsigned)bytes[off] | ((unsigned)bytes[off + 1] << 8); off += 2;
        unsigned s = (h >> 15) & 1, e = (h >> 10) & 31, m = h & 1023;
        if (e == 31) return m ? NAN : (s ? -INFINITY : INFINITY);
        float v = (e == 0) ? std::ldexp(float(m), -24) : std::ldexp(float(m | 1024), int(e) - 25);
        return s ? -v : v;
    };
    struct Spec { const char* name; int mode, rows, cols; };
    static const Spec SPECS[] = {
        {"l0.w", 2, 192, 96},
        {"l0.b", 1, 1, 192},
        {"l1.w", 2, 192, 192},
        {"l1.b", 1, 1, 192},
        {"l2.w", 2, 192, 192},
        {"l2.b", 1, 1, 192},
        {"l3.w", 2, 90, 192},
        {"l3.b", 1, 1, 90},
    };
    ALL.clear();
    ALL.reserve(sizeof(SPECS) / sizeof(SPECS[0]));
    for (const auto& sp : SPECS) {
        Tensor t{sp.name, sp.mode, sp.rows, sp.cols, std::vector<float>((size_t)sp.rows * sp.cols)};
        if (sp.mode == 2) {
            std::vector<float> sc(sp.rows);
            for (int r = 0; r < sp.rows; ++r) sc[r] = rf16();
            for (int r = 0; r < sp.rows; ++r) {
                float s = sc[r];
                float* dst = t.data.data() + (size_t)r * sp.cols;
                for (int c = 0; c < sp.cols; ++c) dst[c] = s * float((int8_t)bytes[off++]);
            }
        } else if (sp.mode == 1) {
            for (size_t i = 0; i < t.data.size(); ++i) t.data[i] = rf16();
        } else {
            for (size_t i = 0; i < t.data.size(); ++i) t.data[i] = rf32();
        }
        ALL.push_back(std::move(t));
    }
}

static const Tensor* find(const char* name) {
    for (const auto& t : ALL) if (std::strcmp(t.name, name) == 0) return &t;
    std::fprintf(stderr, "weights: missing tensor %s\n", name);
    return nullptr;
}

static const float* get(const char* name) {
    const Tensor* t = find(name);
    return t ? t->data.data() : nullptr;
}
}  // namespace weights
// ---- 权重区结束 ----

static const float* L_W[8];
static const float* L_B[8];
static int L_NO[8], L_NI[8], L_N = 0;

static void net_init() {
    for (int l = 0; l < 8; ++l) {
        const std::string w = "l" + std::to_string(l) + ".w";
        const weights::Tensor* tw = nullptr;
        for (const auto& t : weights::ALL)
            if (w == t.name) tw = &t;
        if (!tw) break;
        L_W[l] = tw->data.data();
        L_NO[l] = tw->rows;
        L_NI[l] = tw->cols;
        L_B[l] = weights::get(("l" + std::to_string(l) + ".b").c_str());
        L_N = l + 1;
    }
}

// 一层全连接（SSE2，x86-64 标配）：y = act(W x + b)
static void linear(const float* W, const float* B, const float* x, float* y, int no, int ni, bool act) {
    for (int o = 0; o < no; ++o) {
        const float* row = W + std::size_t(o) * ni;
        __m128 s0 = _mm_setzero_ps(), s1 = _mm_setzero_ps(), s2 = _mm_setzero_ps(), s3 = _mm_setzero_ps();
        int i = 0;
        for (; i + 16 <= ni; i += 16) {
            s0 = _mm_add_ps(s0, _mm_mul_ps(_mm_loadu_ps(row + i), _mm_loadu_ps(x + i)));
            s1 = _mm_add_ps(s1, _mm_mul_ps(_mm_loadu_ps(row + i + 4), _mm_loadu_ps(x + i + 4)));
            s2 = _mm_add_ps(s2, _mm_mul_ps(_mm_loadu_ps(row + i + 8), _mm_loadu_ps(x + i + 8)));
            s3 = _mm_add_ps(s3, _mm_mul_ps(_mm_loadu_ps(row + i + 12), _mm_loadu_ps(x + i + 12)));
        }
        for (; i + 4 <= ni; i += 4) s0 = _mm_add_ps(s0, _mm_mul_ps(_mm_loadu_ps(row + i), _mm_loadu_ps(x + i)));
        __m128 s = _mm_add_ps(_mm_add_ps(s0, s1), _mm_add_ps(s2, s3));
        s = _mm_add_ps(s, _mm_movehl_ps(s, s));
        s = _mm_add_ss(s, _mm_shuffle_ps(s, s, 1));
        float v = _mm_cvtss_f32(s) + B[o];
        for (; i < ni; ++i) v += row[i] * x[i];
        y[o] = act ? std::tanh(v) : v;
    }
}

static void forward(const float* in, float* mv, float* kk) {
    float x[512], y[512];
    std::memcpy(x, in, sizeof(float) * L_NI[0]);
    for (int l = 0; l < L_N; ++l) {
        linear(L_W[l], L_B[l], x, y, L_NO[l], L_NI[l], l + 1 < L_N);
        std::memcpy(x, y, sizeof(float) * L_NO[l]);
    }
    for (int i = 0; i < feat::N_MOVE; ++i) mv[i] = x[i];
    for (int i = 0; i < feat::N_KICK; ++i) kk[i] = x[feat::N_MOVE + i];
}

// ---------------------------------------------------------------- 价值网络（只在推演搜索时用）
#ifndef SEARCH_MODE
#define SEARCH_MODE 1
#endif
#ifndef KICK_K
#define KICK_K 16
#endif
#ifndef MOVE_K
#define MOVE_K 16
#endif
static const float* V_W[8];
static const float* V_B[8];
static int V_NO[8], V_NI[8], V_N = 0;

static void vnet_init() {
    for (int l = 0; l < 8; ++l) {
        const std::string w = "v" + std::to_string(l) + ".w";
        const weights::Tensor* tw = nullptr;
        for (const auto& t : weights::ALL)
            if (w == t.name) tw = &t;
        if (!tw) break;
        V_W[l] = tw->data.data();
        V_NO[l] = tw->rows;
        V_NI[l] = tw->cols;
        V_B[l] = weights::get(("v" + std::to_string(l) + ".b").c_str());
        V_N = l + 1;
    }
}

static float veval(const float* in) {
    float x[512], y[512];
    std::memcpy(x, in, sizeof(float) * V_NI[0]);
    for (int l = 0; l < V_N; ++l) {
        linear(V_W[l], V_B[l], x, y, V_NO[l], V_NI[l], l + 1 < V_N);
        std::memcpy(x, y, sizeof(float) * V_NO[l]);
    }
    return x[0];
}

static void setup_game(soccer::Game& g, const soccer::Config& cfg, const soccer::Obs& o) {
    g.cfg = cfg;
    g.cfg.stall = 0;
    g.t = 600;
    g.over = false;
    g.kick_team = 0;
    g.score[0] = g.score[1] = 0;
    for (int i = 0; i < 4; ++i) {
        g.px[i] = o.pl[i].x;
        g.py[i] = o.pl[i].y;
        g.pvx[i] = o.pl[i].vx;
        g.pvy[i] = o.pl[i].vy;
        g.cd[i] = o.pl[i].cd;
    }
    g.bx = o.bx;
    g.by = o.by;
    g.bvx = o.bvx;
    g.bvy = o.bvy;
}

// 推演用的脚本策略：所有人追球（朝球 3 步后的位置全力加速），够得着就朝对方球门踢。
static void scripted(const soccer::Game& g, soccer::Action a[4]) {
    double tx = double(g.bx) + 3.0 * double(g.bvx), ty = double(g.by) + 3.0 * double(g.bvy);
    if (tx < 300) tx = 300;
    if (tx > 11700) tx = 11700;
    if (ty < 300) ty = 300;
    if (ty > 7700) ty = 7700;
    for (int i = 0; i < 4; ++i) {
        const double dx = tx - double(g.px[i]), dy = ty - double(g.py[i]);
        const double d = std::sqrt(dx * dx + dy * dy);
        if (d > 1.0) {
            a[i].ax = (long long)std::llround(40.0 * dx / d);
            a[i].ay = (long long)std::llround(40.0 * dy / d);
        }
        const double ex = double(g.bx) - double(g.px[i]), ey = double(g.by) - double(g.py[i]);
        if (g.cd[i] == 0 && ex * ex + ey * ey <= 500.0 * 500.0) {
            const double gx = (i < 2 ? 12000.0 : 0.0) - double(g.bx), gy = 4000.0 - double(g.by);
            const double gl = std::sqrt(gx * gx + gy * gy) + 1e-6;
            a[i].kx = (long long)std::llround(800.0 * gx / gl);
            a[i].ky = (long long)std::llround(800.0 * gy / gl);
        }
    }
}

// 第一步用候选动作，之后所有人按脚本策略走 K 步，用价值网络给终局打分（进球直接给大分数）。
static float rollout_value(const soccer::Config& cfg, const soccer::Obs& o, int im, int ik, int K) {
    soccer::Game g(cfg, 0, 0, false);
    setup_game(g, cfg, o);
    for (int s = 0; s < K; ++s) {
        soccer::Action a[4];
        scripted(g, a);
        if (s == 0) {
            a[0].ax = MV_AX[im];
            a[0].ay = MV_AY[im];
            a[0].kx = KICK_KX[ik];
            a[0].ky = KICK_KY[ik];
        }
        const int r = g.step(a);
        if (r == 0) return 6.0f + 0.02f * float(K - s);
        if (r == 1) return -6.0f - 0.02f * float(K - s);
    }
    const soccer::Obs o2 = g.observe(0);
    float f2[feat::DIM];
    feat::features(cfg, o2, f2, nullptr);
    return veval(f2);
}

// 用和裁判逐位一致的物理往前推：自己踢出这一脚，队友不动，两名对手全力追球并在能踢时把球停住。
// 球进了对方球门才算数。
static bool simulate_shot(const soccer::Config& cfg, const soccer::Obs& o, long long kx, long long ky) {
    soccer::Game g(cfg, 0, 0, false);
    setup_game(g, cfg, o);
    for (int s = 0; s < 60; ++s) {
        soccer::Action a[4];
        if (s == 0) {
            a[0].kx = kx;
            a[0].ky = ky;
        }
        for (int i = 2; i < 4; ++i) {
            const double tx = double(g.bx + 2 * g.bvx) - double(g.px[i]);
            const double ty = double(g.by + 2 * g.bvy) - double(g.py[i]);
            const double d = std::sqrt(tx * tx + ty * ty);
            if (d > 1.0) {
                a[i].ax = (long long)std::llround(40.0 * tx / d);
                a[i].ay = (long long)std::llround(40.0 * ty / d);
            }
            a[i].kx = 1;
            a[i].ky = 0;
        }
        const int r = g.step(a);
        if (r == 0) return true;
        if (r == 1) return false;
        if (g.bvx < 60) return false;
        if (g.bx < o.bx) return false;
    }
    return false;
}

// 能踢时：在 SHOT_DIRS 个方向 × SHOT_POWERS 档力度里找"推演下来必进"的射门；有就返回方向编号（>=0），按进球最快排序。
// SHOT_DIRS 可以比动作表的 24 更细：交卷时踢球向量是原样输出的，不受动作表限制（引擎只把长度限到 kick_max）。
#ifndef SHOT_POWERS
#define SHOT_POWERS 1
#endif
#ifndef SHOT_DIRS
#define SHOT_DIRS 96
#endif
#ifndef SHOT_SLACK
#define SHOT_SLACK 0.0
#endif
#ifndef SHOT_FILTER
#define SHOT_FILTER 1
#endif
static const int SHOT_N = SHOT_DIRS * SHOT_POWERS;
static const double SHOT_PI = 3.14159265358979323846;
static const double SHOT_PW[3] = {800.0, 500.0, 250.0};
static long long shot_kx(int d) {
    return (long long)std::llround(SHOT_PW[d / SHOT_DIRS] * std::cos(2.0 * SHOT_PI * (d % SHOT_DIRS) / SHOT_DIRS));
}
static long long shot_ky(int d) {
    return (long long)std::llround(SHOT_PW[d / SHOT_DIRS] * std::sin(2.0 * SHOT_PI * (d % SHOT_DIRS) / SHOT_DIRS));
}
// 对手能不能在球进门之前把它拦下：假设对手按"最优拦截点"跑（可达集 = 以 p + C_k·v 为圆心、D_k + 踢球距离 为半径的圆）。
// 推演里的脚本对手只会追球的当前位置，比真 bot 弱得多，所以不加这一层会挑出很多"其实会被拦下"的射门。
static bool can_intercept(const soccer::Config& cfg, const soccer::Obs& o, const std::vector<soccer::BallPt>& tr) {
    feat::init();
    const int n = int(tr.size());
    for (int i = 2; i < 4; ++i) {
        const soccer::PlayerView& p = o.pl[i];
        for (int s = 1; s < n; ++s) {
            if (s < int(p.cd)) continue;
            const soccer::BallPt& b = tr[s - 1];
            const double cx = double(p.x) + double(p.vx) * feat::C_TAB[s];
            const double cy = double(p.y) + double(p.vy) * feat::C_TAB[s];
            const double ex = double(b.x) - cx, ey = double(b.y) - cy;
            const double rr = double(feat::D_TAB[s]) + double(cfg.kick_reach) + SHOT_SLACK;
            if (ex * ex + ey * ey <= rr * rr) return true;
        }
    }
    return false;
}
static int find_scoring_kick(const soccer::Config& cfg, const soccer::Obs& o) {
    static thread_local std::vector<soccer::BallPt> tr;
    int cand[SHOT_N], cst[SHOT_N], nc = 0;
    for (int d = 0; d < SHOT_N; ++d) {
        const int code = soccer::predict_ball(cfg, o.bx, o.by, shot_kx(d), shot_ky(d), 60, tr);
        if (code != 1) continue;
#if SHOT_FILTER
        if (can_intercept(cfg, o, tr)) continue;
#endif
        cand[nc] = d;
        cst[nc] = int(tr.size());
        ++nc;
    }
    for (int i = 0; i < nc; ++i)
        for (int j = i + 1; j < nc; ++j)
            if (cst[j] < cst[i]) {
                const int t1 = cst[i], t2 = cand[i];
                cst[i] = cst[j];
                cand[i] = cand[j];
                cst[j] = t1;
                cand[j] = t2;
            }
    for (int i = 0; i < nc; ++i)
        if (simulate_shot(cfg, o, shot_kx(cand[i]), shot_ky(cand[i]))) return cand[i];
    return -1;
}

// 踢球搜索：网络最想踢的几个 + 24 个满力方向，各推演一遍，按价值网络打分选最好的。
static int search_kick(const soccer::Config& cfg, const soccer::Obs& o, int im, const float* kk) {
    bool use[feat::N_KICK] = {false};
    for (int t = 0; t < 4; ++t) {
        int b = -1;
        for (int i = 0; i < feat::N_KICK; ++i)
            if (!use[i] && (b < 0 || kk[i] > kk[b])) b = i;
        use[b] = true;
    }
    for (int i = 1; i <= 24; ++i) use[i] = true;
    int best = 0;
    float bv = -1e30f;
    for (int i = 0; i < feat::N_KICK; ++i) {
        if (!use[i]) continue;
        const float v = rollout_value(cfg, o, im, i, KICK_K) + 0.02f * (kk[i] - kk[0]);
        if (v > bv) {
            bv = v;
            best = i;
        }
    }
    return best;
}

// 移动搜索：17 个方向各推演一遍。
static int search_move(const soccer::Config& cfg, const soccer::Obs& o, int ik, const float* mv) {
    int best = 0;
    float bv = -1e30f;
    for (int i = 0; i < feat::N_MOVE; ++i) {
        const float v = rollout_value(cfg, o, i, ik, MOVE_K) + 0.02f * (mv[i] - mv[0]);
        if (v > bv) {
            bv = v;
            best = i;
        }
    }
    return best;
}

// ---------------------------------------------------------------- 门将 / 抢球覆盖（纯几何，不用网络）
// OVERRIDE_MODE 0 = 只用网络 + 射门检测；1 = 再加一个"门将"（离自己球门近的那名队友去门前站位、能把球踢走就踢走）；
// 2 = 在 1 的基础上，非门将的队友在"能先抢到球"时用精确拦截点去追球。
#ifndef OVERRIDE_MODE
#define OVERRIDE_MODE 0
#endif
#ifndef KEEPER_R
#define KEEPER_R 1300.0
#endif
#ifndef KEEPER_FRAC
#define KEEPER_FRAC 0.45
#endif
#ifndef KEEPER_PUSH
#define KEEPER_PUSH 0
#endif
#ifndef KEEPER_ROLE
#define KEEPER_ROLE 0
#endif
#ifndef KEEPER_HALF
#define KEEPER_HALF 0
#endif
#ifndef THREAT_MAX_STEPS
#define THREAT_MAX_STEPS 60
#endif

static int nearest_move(double ax, double ay) {
    int best = 0;
    double bd = 1e30;
    for (int i = 0; i < feat::N_MOVE; ++i) {
        const double dx = double(MV_AX[i]) - ax, dy = double(MV_AY[i]) - ay;
        const double d = dx * dx + dy * dy;
        if (d < bd) {
            bd = d;
            best = i;
        }
    }
    return best;
}

static int nearest_kick(double kx, double ky) {
    int best = 0;
    double bd = 1e30;
    for (int i = 0; i < feat::N_KICK; ++i) {
        const double dx = double(KICK_KX[i]) - kx, dy = double(KICK_KY[i]) - ky;
        const double d = dx * dx + dy * dy;
        if (d < bd) {
            bd = d;
            best = i;
        }
    }
    return best;
}

// 特征里：自己最早第几步碰到球 / 拦截点（归一化坐标）
static double t_self(const float* f) { return double(f[16 + 9]) * 60.0; }
static double t_pl(const float* f, int i) { return double(f[16 + 12 * i + 9]) * 60.0; }
static double ip_x(const float* f) { return double(f[16 + 10]) * 6000.0 + 6000.0; }
static double ip_y(const float* f) { return double(f[16 + 11]) * 4000.0 + 4000.0; }

// 两个队友里谁当门将：0 = 离自己球门中心近的那个（两边看到同一个局面，判断一致）；1 = 队内 1 号；2 = 队内 0 号。
static bool is_keeper(const soccer::Config& cfg, const soccer::Obs& o) {
#if KEEPER_ROLE == 1
    return o.idx == 1;
#elif KEEPER_ROLE == 2
    return o.idx == 0;
#else
    const double gy = double(cfg.h) / 2.0;
    const double d0 = std::hypot(double(o.pl[0].x), double(o.pl[0].y) - gy);
    const double d1 = std::hypot(double(o.pl[1].x), double(o.pl[1].y) - gy);
    return d0 <= d1;
#endif
}

static void keeper_act(const soccer::Config& cfg, const soccer::Obs& o, const float* f, int& im, int& ik) {
    const double gy = double(cfg.h) / 2.0;
    const double bx = double(o.bx), by = double(o.by);
    double ux = bx, uy = by - gy;  // 门心 → 球
    const double gd = std::sqrt(ux * ux + uy * uy) + 1e-6;
    ux /= gd;
    uy /= gd;
    double r = KEEPER_FRAC * gd;
    if (r < 400.0) r = 400.0;
    if (r > KEEPER_R) r = KEEPER_R;
    double tx = ux * r, ty = gy + uy * r;
    const double lo = double(cfg.gy0()) + 150.0, hi = double(cfg.gy1()) - 150.0;
    if (ty < lo) ty = lo;
    if (ty > hi) ty = hi;
    if (tx < 250.0) tx = 250.0;
#if KEEPER_PUSH
    if (bx > 6000.0) {
        // 球在对方半场：门将顶上去当后腰，别让进攻变成 1 打 2
        tx = 0.5 * bx;
        if (tx > 3000.0) tx = 3000.0;
        ty = 0.5 * (by + gy);
    }
#endif
    // 能先抢到球就出去抢（精确拦截点）
    const double ts = t_self(f), to = std::min(t_pl(f, 2), t_pl(f, 3));
    bool chase = ts <= to && ts <= 25.0;
    if (chase) {
        tx = ip_x(f);
        ty = ip_y(f);
    }
    const double mx = double(o.pl[0].x), my = double(o.pl[0].y);
    double dx = tx - mx, dy = ty - my;
    const double d = std::sqrt(dx * dx + dy * dy);
    if (d > 30.0) {
        const double m = d > 40.0 ? 40.0 : d;
        im = nearest_move(dx / d * m, dy / d * m);
    } else {
        im = 0;
    }
    if (f[feat::I_CAN_KICK] > 0.5f) {
        // 够得着球：一脚踢开（朝远离自己球门的方向满力踢），别让球留在门前
        double kx = ux, ky = uy;
        if (!chase && gd < 1500.0) {  // 球就在门前：往两侧踢
            ky = (by > gy) ? 1.0 : -1.0;
            kx = 0.35;
        }
        ik = nearest_kick(kx * 800.0, ky * 800.0);
    } else {
        ik = 0;
    }
}

// 对手现在能不能一脚把球踢进我的门？能的话：够得着球就直接踢走；够不着就往我能最早碰到的轨迹点冲。
// 只在"对手此刻就能踢"的时候才花时间算，平时不影响进攻。
static bool threat_block(const soccer::Config& cfg, const soccer::Obs& o, const float* f, int& im, int& ik) {
    static thread_local std::vector<soccer::BallPt> tr;
    const double px = double(o.pl[0].x), py = double(o.pl[0].y);
    const double pvx = double(o.pl[0].vx), pvy = double(o.pl[0].vy);
    const int cd = int(o.pl[0].cd);
    int best_s = 1 << 30;
    double tx = 0.0, ty = 0.0;
    bool any = false;
    for (int p = 2; p < 4; ++p) {
        const soccer::PlayerView& q = o.pl[p];
        if (q.cd != 0) continue;
        const double ddx = double(o.bx) - double(q.x), ddy = double(o.by) - double(q.y);
        if (ddx * ddx + ddy * ddy > double(cfg.kick_reach) * double(cfg.kick_reach)) continue;
        for (int i = 1; i < feat::N_KICK; ++i) {
            const int code = soccer::predict_ball(cfg, o.bx, o.by, KICK_KX[i], KICK_KY[i], 60, tr);
            if (code != -1) continue;
            if (int(tr.size()) > THREAT_MAX_STEPS) continue;  // 太远的射门不管
            any = true;
            const int n = int(tr.size());
            const double reach = cd == 0 ? double(cfg.kick_reach) : double(cfg.rp + cfg.rb);
            for (int s = 1; s <= n; ++s) {
                const double cx = px + pvx * feat::C_TAB[s], cy = py + pvy * feat::C_TAB[s];
                const double ex = double(tr[s - 1].x) - cx, ey = double(tr[s - 1].y) - cy;
                const double rr = double(feat::D_TAB[s]) + reach;
                if (ex * ex + ey * ey <= rr * rr) {
                    if (s < best_s) {
                        best_s = s;
                        tx = double(tr[s - 1].x);
                        ty = double(tr[s - 1].y);
                    }
                    break;
                }
            }
        }
    }
    if (!any) return false;
    if (f[feat::I_CAN_KICK] > 0.5f) {
        // 够得着球：一脚踢开（朝远离自己球门的方向满力踢）
        const double gy = double(cfg.h) / 2.0;
        double ux = double(o.bx), uy = double(o.by) - gy;
        const double d = std::sqrt(ux * ux + uy * uy) + 1e-6;
        ux /= d;
        uy /= d;
        ik = nearest_kick(ux * 800.0, uy * 800.0);
        return true;
    }
    if (best_s < (1 << 30)) {
        const double dx = tx - px, dy = ty - py;
        const double d = std::sqrt(dx * dx + dy * dy);
        if (d > 1.0) {
            const double m = d > 40.0 ? 40.0 : d;
            im = nearest_move(dx / d * m, dy / d * m);
        }
        ik = 0;
        return true;
    }
    return false;
}

int main() {
    std::ios::sync_with_stdio(false);
    std::string magic;
    long long ver;
    if (!(std::cin >> magic >> ver)) return 0;
    soccer::Config c;
    long long msg_max, idx, step_ms, first_ms;
    std::cin >> c.w >> c.h >> c.goal >> c.chamfer >> c.rp >> c.rb >> c.acc_max >> c.pf_n >> c.pf_d >> c.bf_n >> c.bf_d >>
        c.kick_max >> c.kick_reach >> c.kick_cooldown >> c.e_wall_n >> c.e_wall_d >> c.e_ball_n >> c.e_ball_d >> c.e_pp_n >>
        c.e_pp_d >> c.steps >> c.stall >> msg_max >> idx >> step_ms >> first_ms;
    c.msg_max = msg_max;

    weights::init();
    net_init();
    vnet_init();

    soccer::Obs o;
    o.idx = int(idx);
    float f[feat::DIM], mv[feat::N_MOVE], kk[feat::N_KICK];
    char buf[128];
    while (std::cin >> o.t >> o.left >> o.my_score >> o.opp_score >> o.mate_msg >> o.bx >> o.by >> o.bvx >> o.bvy) {
        for (auto& p : o.pl) std::cin >> p.x >> p.y >> p.vx >> p.vy >> p.cd;
        feat::features(c, o, f, nullptr);
        forward(f, mv, kk);
        int im = 0, ik = 0, sk = -1;
        long long skx = 0, sky = 0;
        for (int i = 1; i < feat::N_MOVE; ++i)
            if (mv[i] > mv[im]) im = i;
#if SEARCH_MODE != 3
        if (f[feat::I_CAN_KICK] > 0.5f) {
            for (int i = 1; i < feat::N_KICK; ++i)
                if (kk[i] > kk[ik]) ik = i;
            sk = find_scoring_kick(c, o);
            if (sk >= 0) {
                skx = shot_kx(sk);
                sky = shot_ky(sk);
            }
#if SEARCH_MODE >= 1
            else if (V_N > 0)
                ik = search_kick(c, o, im, kk);
#endif
        }
#endif
#if OVERRIDE_MODE >= 1
        if (sk < 0) {
            bool done = false;
#if OVERRIDE_MODE == 3 || OVERRIDE_MODE == 4 || OVERRIDE_MODE == 5
            done = threat_block(c, o, f, im, ik);
#endif
#if OVERRIDE_MODE == 1 || OVERRIDE_MODE == 2 || OVERRIDE_MODE == 5 || OVERRIDE_MODE == 6
            // KEEPER_HALF=1：只有球在自己半场时才留人守门，球在对方半场两人都上
            if (!done && (KEEPER_HALF == 0 || o.bx < 6000) && is_keeper(c, o)) {
                keeper_act(c, o, f, im, ik);
                done = true;
            }
#endif
#if OVERRIDE_MODE == 2 || OVERRIDE_MODE == 4
            if (!done) {
                // 能先抢到球就用精确拦截点去追（比网络自己学的追球准）
                const double ts = t_self(f), to = std::min(t_pl(f, 2), t_pl(f, 3));
                if (ts <= to && ts <= 25.0) {
                    const double dx = ip_x(f) - double(o.pl[0].x), dy = ip_y(f) - double(o.pl[0].y);
                    const double d = std::sqrt(dx * dx + dy * dy);
                    if (d > 30.0) {
                        const double m = d > 40.0 ? 40.0 : d;
                        im = nearest_move(dx / d * m, dy / d * m);
                    }
                }
            }
#endif
        }
#endif
#if SEARCH_MODE >= 2
        if (V_N > 0) im = search_move(c, o, ik, mv);
#endif
        std::snprintf(buf, sizeof buf, "%lld %lld %lld %lld 0\n", (long long)MV_AX[im], (long long)MV_AY[im],
                      sk >= 0 ? skx : (long long)KICK_KX[ik], sk >= 0 ? sky : (long long)KICK_KY[ik]);
        std::fputs(buf, stdout);
        std::fflush(stdout);
    }
    return 0;
}
