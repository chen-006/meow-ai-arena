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
"<ouLrt{wdtA{sm!lp4nv&KbWP_!=PN@)/Q#5*o}JjU6-`3mnE96CH*b>/JuJ-5YruSRAz*xfxL$z8R$)a2jzL/~Uf(ffx!JXBoE{I~_qB/2LBcdmC68k{L}KHyg+qd=WM*(/LPbn/lmiYa9g}JsZLqpBft(!W=N+`xwa^_Zkfu`5DI>A00CrvKjOkxf&oEB^ps1Um77BQyG&QTNx)DiW=+U5FIQXjTj~w>itz`h8!atMjS32CLQw{0va|NG8)1g^BG>msu~p;qZ#fQyc(bx!5bVIff+6wyc&!e_8SHoEgHxhT^l+ZS{r=DEE<d9e/Yd+P#e1&Ga4ZqeH`W)E*v}<P8/4D1R91KwjARdJ{*b}78*Vr!5pF)ZyMwqiW`m^D/o_N/~5Sbr5#-xSsTq91sjDL^&2M|ejE82q8zIlF&da0%p7JJ)*9Ryc^e)aP92gP(/5jJuNfX4L=nC(^Bf5pJsIyAz8k;9k{eVTy2>Tg/RWsz)FA-&Bk<|)wI1F+uk!xao$xI4!pROI8`{m^G}#U#4#3N>;l6&9fieuv_RYlz!_oo{2KN{S`0Td/*9SBI`yR7J0QnQ`Cny~Y{NL*E{vK!ey%fd{%l/$D_s#ta^9d3%BoG})&@+J|=@n{AEg#w*KM4yCA>@0_tnd&u{~hHW2(lytggFlF_u<9S6Yc*2>-<v<(A4z$1;Cl~;2{co+U+O$xY9Ka`0DQj<<}N=$^!QZ/@al(1MTn+_7VX3^$HvT1(qd&00|QB+v(Q|`Q!}b9uN5Y_!bBe9pB6P0R8=^;>b5W^3M7E>+@;y*xeBQ665n24+H)D_YLv_0}40~KOE&44C(O_2L~MS/~)hO+!z(k)#LXO0Sxil+!+Aa;)zoq*Q!7$4A;)M_%Y>ygAg-+(<J5s1@Zm%<Ik/4SMmn%/}N2w{6qNqRx~!t_0AX_9|Z#!2OJzrWd/xtOiawo9uwLnaR=p=S>3Mp3Kh`V`1/xA(8&uP{`}}bP8feC-O=ambU^2`|Hb(I=l`2o_u%!$4i4xd<OO43Tq52K6csfa3K`Sq`4-hXI_usQHx3@RY3M(wyaen8/Wq6r6&>/e+4cVMD&-#m#QY!o=+}=A*)OmG2nHGc)I!r{I111gu/xv~&CdY{@fz^=1>LJ88{-St0saNpiv3)H4*<fI_v{1--YxyM<n)JM`34Xd_Z$Hd$L$&**)l2S{stcH`1lm#5919P;relH9RfV*`vV3D-s%9^*tWz856U709{ldmD)Zbj7VQ@p0p$P{wfZJAPBPyMs}~*B41X6bGzY-;1`pBqJkk*8%>Iq}2Rx549^~I2DdonGDKpqA3-}%m;_8;j2ha}X4&;)kxjO}DTMi24!LuVX`ZB!({yRY*()1q&G`GIX|M=GA<Y#=}^E@lqj_I%W&mD0O_U>fL$SdU#%^DGL^Di*-_ohw*!WlvPF*yLZ>IhIL_Y%0@UBd|$Hu=ISKMelI9=vGy3<it`_@3*KFc||Ofeicr#rNVKRZadoAshnqDEJ;%;l_A#8s4C~&<fg3J3qw}P1yQi_X5NrQTg8d12xDI@)q/eGZY3-;yPYa@f/Q8-W<~2`wjdH4h}@|R2CHc>(6&u2$&*;3-u<MB@*=Q5cdJx{udJc0|@s50qoY|B=Mgu77zhw_wV-)DEa{n+wTA^0vQen4h!uI;q_@(fBfs;FeLpL;`Ve}6dC&i>F{MvBNGS>>H<e3&L`^-=nY*}6RaSC1Opx=P7D0@FW5fgGV;@P{T9=BEpYY{=)+`;6%8M(^19fv1|}Wd/R7<b7VsnR{}lwz4$B$C3m4!HHOksp0|56g@$KaF7WDK203qlG3-jy}<<}o*`1srD9(aFd@Ep;7!tXOO_XhPM1nl1Y3k320>=zbt1sDnq2owDW3;&<I/Rg^B8}RxT{_Ex@/RX2F;lqYW&iwrQ>e/1V1oQs@>)UB6CEDfmwn+~g@&X(%8Z*)A-^I%NyV<Wu0aQpm>664e@dyP=DeeX6<^ym=B~t-qs=ztJC$;zh;v}d@$Rq0*${`!p"
"^dKeC8Veo(-S`*RM)0xr3A8<g`~3Ly{1^K$@x<8gFe~b|>)o7$)e8Uk@&w89(1F{N7%W2rA-6XY9p&dP#P9Re3mfaq3P9^5JQB=;CjiUI%iRz^ufie!S_|pbv/NshCifi!2/XpL6y~HA{sRsK1nkT>y8PMm/n@@RBl@84P%r)$<Ha^)`mGTBBh1d9+zInl^4#Jm<kvJ6{x/qzA~+o5e+&Hn;>#98@&ni~J>gdJH&+qs<|u6|10(F_RtEGTCj<qxI|;&(@cl6Dz40RBH0BfTEdMb1NXsuD/YGDAw/&55CJ-SzM1d^4a|$Z{>)yNhDDzif1J=RP^8Oti8wKiE!QuHF(-b$y___uf;jDyI7VYo`6y!o459$#p@!I;t*5>KiQ0V^L3*PYd*aiOnF#_4``04u__VFt76b%Ip2mSRE5P=JX^7R@9@$C#k1_t{C2>_V@_Y>Oa^X2^p{rw^ZB=en38T$Yp69()U1O)%{1<R@y`|1w%^8FVW00S1=Ne}f2=*y2s`~(yDD)tQ!%{ATZ^vE/H8|c{i{~7+/*/dwn*ze*U/m_a=*%1Qx%L)$a{O||l`~3Ic+{sM}3Hj&`|2+=mHuv}$MIQ40<o175`oiqt7ZE80^~~Vj@KqS|F(=&KAMyzn_u;>OxD9{Y4AlE5=kR@50S^d7=EgZD`2-yb/2#$w-3b~GL*=@_4)6i!<<1j*1`6&MpZiAR>i9%Q0^|1!=F^8$^*Yt$1>2YG_x=OMK<Aw&5(nr31=z#*|Lx}^/1=}2Pu|}%AMq3I8S@>!8vYFTNV|X5P}={=!}inUCKLx6{R#Oi>j!v6Sp4G~@!1d-RQcp&8s9H2I1u*l_xB$EK<Uof4cZ9YA~EIn_WKqEKLrZ;90bub>fvNbF90{`{oxNSBH/P!DGCtm2P5eB4}t2aDE%-EH0S*R6VwCTK/i4^3J2%x5a;0P1=F(=7xNJ!1^XQm>E=}w`sEP=>cfdh`vU&/<>up9CItNUIOy^A3ljh50TLMj6b%0PAKx+>05jtY2n%cme-l6sss/X#y&d5fOw#FSuAW{a%>}y_2h|J<@CG9;rtZ/3%sBQp+vXcU#Xs%&&nXA^_1w!9@b%Z!x<fB1)4nIwGvrV-/LGCr(je1N/|3Vk`{))1>HMNm|1bav<mY!T*UG>w^dkQI_XQmb-rWKaI`$Oq8t>P$`|}b1{`=F>za<gH0Sfjl+62lJ-0J-M)E>IR/1}%}^BM{KFy-q8^Zp0`{KoAz`T`6F{PzqI=L>oAIRYLd3jFBT(c</l_yPbI62b@h<RVI02`VN=AouIg0mA^$uN~I#E+_Tw$v/xG{sayO`sES(;K_Og+6>y/-4o2)CQ5+`%<q!==Gn>&7Sl)S<Kv)gf*bz+/T-ucIQ;_13l8@P;sjtb=3{ls*VoJ&`9/7z2K_7TAQCPl3GoU1=fR9u2NfbK6UP1{>j/o$CeP^r^bj5l-R$Z2@fHK-MO`t~%iP}qg9Pp7`RVZZ3fVs*)&lAd)g`@92IODjGO/7<9Q#59>fJ-45kxriyz1yI1_9X8#M<WF;`~L2Mk>kH^a9nyWA)2U7%zX}6uUVEDk%y7-0vsy{o+T</phYyANTU;Q}7)LAPdpeGvccB2JjvF5E#q~CEo`a_2=BtEcX2W-+vlm$O*&YUGw<F8yM&a-|83A2IKwn>h^h14+{_N{qV2n_ygt~4K4x%<JoCI&K3RaEc+h^_Yv;1>C}%=jRgB1A^G;6`t/`s^ywKg=;anVBoY4Y6A(261q2T~/PkyLC;r0y@<*!=<Qj<Y7S{/X(emEk6}9uLV6F~8E*I7U{{tmPEF%#19``3Y^zrBqBKigP8!*xH^zkJFE(d>yAP!0Q$p=EY4eJ@+7Pb^M9@QlA`7/3&(hA$p1G8U&9n=ET<qd}-^xGjgALZ@+I_(+`|LH$JGrG>B@Hf=C6Z;OY#o8DzisuXpHwXCj_yOv-@DbpZG~XydbLJf!D)TrG0u;Wt;r~W(4CeV90_))aDI^Q&_6*_y`zqys3j50+*cTc4`3(o^"
"=-z512;zhaFjNlf5VF(/;qhBR8|)M+)Bh6=4(1x*&hY^K<KK`j0~_BAt@t7i{;b/`ANd6I*Af))3JU%B`w=RD{Jhxt-y8xK3mEYf<kCQH9`qQ{0uUCu=^kQI<E4u-FbdF4o>F)j_X4#NH~nGv=P;uQyBr4!arW{C2t4Nf/vo*_Af10083M)b>few/R`Dpx4f*-eC*A(~|G@4403gB!F%}*kFd+l%-+=jG7!f5MFZ2{Z@8JOP/Q|o_-0%et6$kU|3/ose^5*ml8ulk5_Y%|w+|c_d2L%880SF8H5FG6bQt<iPB_;gA{|y5W@$L8M01X8bA<EhO0<x#}77SkfM%irp;;l$~_&M$yzoaZ8CE6Ph(go-CQ3VeO-@dvAB@`OLg&N%d-GM!$)jR0+0O-Kii$>3~5/NvEp!</Hw=Sd=59rGG4iWq;>)<c@Aq4&cE3y=t8sg~*;k0P}4fqp6%(&FMG92smF|h-*I0wMe>KH>p0`kZmBHZ~u-1Z43ryeP^Fp|IWD&qg@!xQt/6#)7>*%SN~3O0u*=/YsAX9n{R_XyMj0Qf2>f%e7>/Rhk(>Dfs`2ka63D)|W-%H<hI0q!3T1@`_3<*tbp3&/%T{_6et)X^X1v%K=43H9|3ECx3G>#uKk`3e0e{vRqH11%9B1N|f4E)WwC@%ZF10^a@94-pmZ_7~p!_!Ae%8VcLdv=e$Z;OcQW27g6FRrAT$2=$rM(=Mqg8}A~+/TjFfA}}B#EZ_^`)CSL(AN^>k5&`wy7zr)x76|VF{Lbv(5dcH_vi;;^&kPU!@$wDF!qO$<Bm4UKt}OEm()9C^BGn~F=/MxF+8@Sbiyz;sA1AUh^(P/-9Nz4K5{jr8nGXl(0Q>m1`ZF7~7x(TUIx|W1^9m=*#nIFPrV+~/1T=I4/Who{CoBsz6Z|STxh4l$yu{hP{Po/C2Q>la7$F85@IeX_<)<hZROnOaf%pl`6CXcw>;XoH4C4~p5A`BX$G;A-TkSd<9UkdX)Ctz/zZdbr>(!iPOwSq(0xO3SFG1Zf+0GTJA_(r@90|n;y!Rju=@gTE+}QQc`0C7E<R5x+9MLD}($Nv)*z&@G&cqo__uTa5E#eqyzx@nuwG|i4FXh+@>;eeBR^*cb7vTlzIV<|M|2Y!<(maC@(a/=(knQ}q^%OVz=(nm-nG+@&NDd4e90n8_4-Y=BH6g;De-V4~BgE>{&3n<YBn&Me0}Jue6ZI)6AkO9y/|kyaJ`p8!^(5mo6x#_7=M7PJ5~CoxUC;NHMfOR/!6EM$+4;qmLI~^X69oSC7!oK3AtM4O`VRvU^AGg~@cY{n0Dl`m{PoES+AkRK4f_T9`VbT-2MZPK8ww^7=K^>X4EqEY1qvhM9t#)+=;$zBF8}otK_nyw1pxFLxz+y~&Kvv__zmI$Ap/B!5&#$k3M%680r)BZ`TryO2p{G19vw)3ILPt<GaTdoF&7Hy;^<EZ@bfU>>_Ln@6+RB`@D<Uv1{w$r<hqeM0OH~yCGQmW3i<lNL+C<~+y&q61LFk`_V*YP5bYw}`UL#-4F(Si7Z(Zq79ZamAtn9+Aps`;Ci4INK`sOu4gwL$@B-o;(;T2C6GQ#g6};@ce+SbR^ET;z/PeI}CfedSQqA2E;O%%|B/!%iB=dU;>gbAL`t$`p3JEQxN(K@9+6(|E=+~<c3J@Rl{09Fa^cKi}1Q`wk_6qPv@gounLm1UN{Rtcv8z$lb-rMaW/tm-Z+Y06d12h`-%Iziy_Z96T82t7L93tT9+XK!A&+|DN>CbRk6a)|b0s9&bHShcV6VdVg#tTLA_21p~_uZNn%3;&gfxuM{BG~yK5)dE~-vH6=>E~@l+y(j68KoNb-w+Vs$omlgL)zQ#3iSsV6D08-+<)FF0QAjDq52UP#uEhk8t3M+9_r%@2oebpD;B#9ng_V/<^Vm7U0yGL!TA37P4Mf`7;->a=C^8%_Q|<-CG+5)rA!XQSkTV|{vbToWFg`VNF6iKCezg6`U3{K$uG^>DHA=%6+Z_mH4FSH8`~xE`s6t7"
"_zg@W{_*t;BOv@B2i`ykkl%sZq!=c_+V4g-=nQOy{1(&PMfCX`4bwU*9mxIi$j%<g0OHgS0^-&7#{&fP%|!GDC<SZhr5Vu>9T+|qC;qbo/s)_O{rB<5kjN7@+a=Dl=J$3bffBY7`WZGV`!VEY8T+me3+c@S%Ly75-T&MdEbRyI3+4La(gqRI=k#RVCoA6)+vo%u0S)Dl@c#Mq)C3bH4*}!n($7l@-1{c^3jYJl0}JNr`VAl(64NjU0qYAq+A9weBLW<jD*^*5^wH>t9Jc8qI0yd$1rXpD-Wfa<72-elffUIh+96c()yKf5{a8n@3FAio@D1k$>)2R8r6rd0=<h`>2pt|b!2#IS|LF-qwH)jGA=z|L/~T=DEgGmD)jk{1Rw/BY;h&`/%*6vjCDZui2=cWPPXGn|DDh(x9vvh3G8L}j{bomh%Hi(@jQ|2TDES2j2H5Ju&jh>JDi6fws2IA=$nEs)Eb{|C/rj^^+5!JY@AQB0Qan5y9N_EA/KK^`#_cE%{kaEK)8zsI2Q1hV=kIS~-U-ygCnO#o5h3=s5Xkqt7BA^CLHG$p_$BHB<l{Veu>w/yG9d}uUE%{s^!xr9*6TLM02}@#z#8oh>c=hg$IQ{R21F(x0eUZgCDiy8Lqn_Q0WUJ^nb;<tCGGa)`eY#%>;*M`+2-)NIbsw67Z@Z4x976R2(BpY)#caLP#Nu/vFQx~#>cV!2mA<({{iVT!UiHA{r@5q_XPYm8z0=m/^W%}%-rYQ12hH>n#_OK5ak9NI`Iza#tR)45)%(86!g&k/1VY_2J}4e)fXB+8TlXQ*aIWx6B01^(EI5s4j}mM5&{+I4-NSC86D&g=Erkg>-e92=E{I3<l{$90V4Ab4GQ#6FyHjxNiV!8009gNstxJz2@v-45#SUM4f-BP-xT)*_krr587eO=3pmWa5!l8c_dN&k2yVgv)/tsz1oa6`A^`Hb*X14{`w##b2ki$M4Hy3pA`Air=hvHE;*n#}@$WbR9RvX7>f)+XAr$rp>%@#m67T~E83W-Q@CzCn8Tb0@2<M_8|NjH-`vnFL1_$W=9RC0yAPe=$LIv#q```E${_G19{0<bU0`}zZ@CeoL@CW%G`{)@1;(bie;PahLP#p8;3jYEZ^#1u0`{nAe2>Yi>B-RoJ8`<T->Zosf1>Kkx;QV-5;@oXf9qS6q{1oH!Iqo0$N*4+u+xHU892XN10_*k%^#m{U_XPqO|LghZ9r)e(;46X75FFGfNc$A78T;(K%isp(81)Vh_X5@)93mV4_vZf#83{k~-}wX;4*2il@azEg_}vfz=hK2ku=leU6#L=S-T4h4>g9wZ>i%d@AN&I0;r=@#^dI{J1s3S=K>E5V1nCDG0TcxD1s4HACMxUy>G+s*P7xeN3Fp%kuqZ0j0Wcvt`U3#gzx)&6J=DeP2p#b41!AwU6Cx%PI@kr*`q{NV&H&PXv+o1(DI(=f;=uw/>e/I=H0SZ*>cEuH(-#ck7R)uv=N<MY&/JZQ%`W}~{#w{89~jN|Ro=3_9q7K|(i9<$1_kKP*6{Nn&MzGu-`LDU>-(1`6y)*@69D`tHS`K6@D2d{@Be}PB>#)p=&ws@F%Co@Mq>&U`_{hX4n2z;2=u)A!yXCWH}ConHSHe8w(bxh#r(jJ{pqp!T*wvQ=jLB$I*RlS48Q*5D<OvV(*Eu2/t<2k4XhOcDe)5RBjPUdS@i!A5Fo%G6iEh178Oh-H}5Jl-q8No3Apu95Ix-(^~=7O`4uw*0lXr>Eh8%Ws5TPuCFt=~=MtnN>-u^}3/NzB/O7$UwmE>gKC%J4Pxdh@(*`Zs-Q6EN|M=3d15+8f#}6Oz_8SuA0|Mv>3tA671PAlP)7#pq0}<c3koiLE3)V$g+H(eR^-#sV^%o6Z3shkrfwXH$wIJ)70a7dixfLYG;O1^z!5H}Yr_KrB8#GD;Wd{Kmp$qZb&-42r`5FV+5A6{8/{4+#<Yi{%6zm`qEBx=E;>r_S4gvG=2<MU+(*G9m=FNpx1QYxLCe!/C`vBzk@$>A!"
"1M%1Z`Tz/^`v>0B9PcOdCKc@y2<M_10{96p`VjNx%@Tj_0wxDh1~d3M=^{=W+&Y>0*GBmU^dwdR56;iA3ER*43KKE^`YYK7AJ#84y$V1c3)}4V1rYfH3MDVn#1jU*3Lz`F`raf&@a^sZG7{(eC*k8G_5J$r+4ve3_b8xF0s$9=KK<t6+2fr9_^n<+)Upu*$</Oc-zE0mi4zn+1{m`U7W*Y0&+*o_1S^3H>CvllFxub4w*|xj7>T9+7Vzr#<U27x>Fqos{nYc`=/M7;6cY0`w(mFd7v$Cd@cr<((-Z{n8{QlK4<31E(G{mo&;q#kA^htP2kh$k@#ORY9w7Jl``gVL<HmI(>eX=pE($By>hE7a1tRP75F+aw7yUpTf%!rRCEy$r$NAP1>EwefA@>Kj)EG_x{M#laBisrj/Rw_D-9v#=^)}b=^ZE<o75xt9_W#`Y/qVb6>hd`o_Z|Z>5+w)}_!|!8Aou_gEbRp``498|AtfC9*7ejA/@|cD#p@H+@y!cH9Rchj*83I$3MZKa*!a!<s5qft<KMFMH*F(b`q8yG$ecx^^bHw2pcOIyCjlr9>&Rtu{u~SI^8)DJ<iC0<v)=l-KqwfRAM5EJ@6z!Q^S3P6f&UvXt!@A;-}eUg/`s2^LNPKR>e91G@ErsTCglj)/|mEGtM}QG2tpI)ETI@T{^9<=<M>89ss|1!6E4FA7zfzff4&-HHxsw)r5!LG6dDK}$p%mmBI_L@)43sIUH/$u)AAcg4({~_R^d=qT{IH%4%izV>lb58/qmI{59%%77lHMu/0F&6#{wAAF8Ckz`9Jv%2*2;k9L@kR_ZI96^#0ll2/1)X1Nqte-U{*l81eiD`Oo_U6y_5K1Oo{rHTC)B@D%X;3h4wT*c$yC_|q5h0qF>{9r`N{{T<-T`0dJp>ic6f==BqS`05Pv9Xtr|73=lQ7s&|d8RjSc$PNh#/Pv4>0v_rA;mL;<-To8;8xaZp_Zrm#I{f4H>h5+-_wXn982c{o-S_zW=jW1z;`&uzqY&B@!v5*;$1V0(Lh!T}9ZDwR1~4V%B>;xzHwXBE&(S8F-v$W;swy^$Bp4>2+4Iuy{pKdxD;T3969fS${s|M;&Ob*03l`+;D+BWT>*SRgH_`_J73UBI{`F7rRv}#g>m*Nf4y!0Y*3nZO&=QzF/Q~4=)$H9EQ0dq6z3Sio3PT(R`4k#2@-00*e-g>m<pi^)JOTyl&IcFQ2>6r/HW2~&OY-ozFA6#{-Tt)iF&69`L)QcJ3pdx|&hGRRBqSrlejI/XL%Y&G`vvq3{^KMa@d~i&KGO%&Bk>GU7Zlb2$MoAQ-y+(+9sBCYh~fLkK#;x9_vEhg/SCz4s_zXI<=7od;m5Eg#W3g32;sQgFTK$q77!x|4Jh{v^9TG97EE6~Ozph_0VvQ9^ZzI;>i(&300v6KKdA;R0`V9av+3&|1Lo-FEcD6&)+!+kKmhsaK=#lWA4i4%0RSxy&`=A`|JeuX_6r0y+0*jk3Hbx}59kQ@E+a7{8&uB$91Ir$E#wdX=HPdC2;Sae7ZvOM_3`5H#xz_q7cHkH{7fG%^ZOFmf$|6!^aSPuIPwq-&^F/>0}7+l8$0/~Y{Ta`AI~2r_SUHgKi3fd|1!(<5Zn/w{p/e&0i)mSR{|=0`3u%RQ&r/y-6j_q2Oj_d4$COcRSg0&%$EHkG%V^0{pRTlMH&#$<>Loi2GI`rKE)j1e-9k8IUYR8=fUQ6zD6ho>)5YDD)<1X%/u/i3FqtH6Xyr#5y<P=/Nqcb/Y76yA3_TA1>J@O`}Pbb90UBi5YEWAKoSD|!O/~P^+SI}1>/jW+ZEgW#3<OV3K9;xINnqB6bk_(76;_5B=Yz8<^DiY3jXs7&<=w6Ak!-i4;isf*U8t!nZ;$H1!V^ivf&%_@6+MfCn_QS1q$B~@&y6<_38}o@&D8A@eUg0<J>/zQ}h$};Rlyh4/<bH$-5z39}Dja-1Xko9U%Vb{>O9n=*fn9_Wy6x{}1&-+bg{Y5$5SE+i%iQE`P@twAnSG14Y{W"
"{QD63KnMZX1mf<g=GR~{x$Y=)`0*720|5ve83r<r<`/lk2nqcR0>-/cqZ<Xtt^_9$4/}X;97gg882/Q2Oe7ly=fZZ70t5i%81VW|{0pBgU*|E=BPtw$6dX<hH$e0c4jfS$9R~&({NUvQx6odfctjTb-x~!+(-%Lf3g1BFCf4rL_%x*hzvU{aAH^fz6XPZi9liQ2@)QC65&TC2^AE@o6dwKVN8%D9zE`/n!AkrUo#9d-Iui&KG&B9^zV9XC`1S;v/{4=*h}Tx=3LoVl+6xC97XuRP;|7&i80ro154L{^85+VY#{dxO1nwN#DDL6q85sKn02d%;@(M3HGU+Gm^~D9cgS3IXuI^j<9ntL><(EER(JJ8XAKMet<<TuU880)}0{S`-|FhPx=mCFS3l;9m+dSs~yB6X9uJQy_O#dO@Xb#vN+9n;1/rT}p/{N*T{Ny6;2h85-^ZpCwLFWDj`>u;Y^aM80{POMV)En;0{R!j&`TOiG0r=+7/}PlC77pXz>7rFXCLj9XEc^r/^9m30/T8Df0NFw;6zdQCfA%dX-4_b`@ADC;K>@KM1P$)~^A+>1/rz)0@f_dqDMS^2{RZ~vt@z=D8#46<*dG$}5byWW-{t|}vkN}!2I0=4{}L4QRUGgG4+6)o8sRbv_5=#f1K4LGuJZc;@&WDd0{zhqzUvd*I1=2W1OGwm/2g/eqxS6J5a;Xk<v>N1IPkD7#w9e)7c<Qg1n|luA3pN!B=*co5C{7D)ztN@(<PN4</+@X-V+Md0wm}P;rV1<K/J^hivZpF)a=xl2k-L%*!TzY6%h/&5c=TN6!#|bB^4b678Tq1=VF1n/Rw_I{SpWT;r)3`{rM6O_5;t#``7=39{&~m_8{%b1pe~!*&Zni9sS<s=JIe@5B22*GxO~Z@%#t)#WfEE{{#^P>-dK^_6_0l&<Ncn2lE#L4gwAp2H^Y;7CirdE)vn@s1F|c^$HdHEeZAH9t{u~2L1-<*9A5H@EsTD2LB)d=Ej#m9rXn5@%i@a@c#D-_VMKE%=md7`w9#N67%)|(GemK1_k8+EX)HTJ=Nn$b^CcWD==yZ;jK0uvS}Z^Ue`%!h70@TQ3@RW-Y)j^Fr&l_PwHDK*b(+C@&F+W/t<mD<FdET-R8_Q5*#$&v@6gRbJZO35%Uf>3IPu0$lDJcr1JaiIWQRKA0p/E_yHCCy!HAz9Rhh_blvV+e<XN6FC!HR1m~;7_75KM;4)`s9}T||Fd/J|FcO/G-UI*$*%|8lBfJ/r0OR<NF9&vp{tgV)QR1HU@cZut0Us5~P3R{Rw&(#a-5gi$5DE_&0{!y5;{qDavRnSqyVNit)7$*Ro#W}%83v*CwciQC)9o|G2jve2^!e`w1MeLEH~<c/wjl!mz1joc<-dn</>m~z{u0=(7!4fU*XQTi/M*4Czt&jk{4WCnqzJzs4EY8GuGi0j4iz@zDgIk36W${AOUM)C(8L(J<-B<(J}1Hd-Repe{/t^a!uSOv=Gn7z)k_oT8Xnso%/W>g7576iFX$vB6ad/D_aaXj<m#z/75>oMF68{/3h^H9^Zfk$K1M3^4f^*IRTv}t@(K9p@9^pJ5Dx(gA@k+w;=dnn6V<-c`U3/v9Tw*GJ@4`j75)bW3+DC@6yksA-01iF;0Aki*8&jo{Xa{~8Waun3L3xR0}K!9*W3l}=iFao9ok6R<gLqqQ8mBS<<}id^!NzfA_(vH6ZHc%!S>gmAsEmK@)tArDjWL;>)32C3-tT|_9_M$9Onsv^cmp=2g$((5Znaq@eu1e(bozZ>D_f@`}ZmAKoKnR7YYC!_J$$P1K<nhEBXNQBqbRk0n_Wf0tEQ/<J(/m7VQ-`7!m(H4fFv9^b-LE6!#cZ0pt|;;{;{f3>Jv$IqER}f8ZPn0Qex<&I&60{wWzO0NW8H8wKL>9r^&`4-^jr@Q40^1K&vdEC1s#%^lqi/TRD0-2&wX#M|ot{}cr&-39|2^U=)mD&O;;_UZ%e8U6DY0R`&a^#2$XMg#R8BL)Wc6BO*^8}R}U>D_@t"
"{@5K3{tE/a4elQy=Gk~L=z+A*AMgX(6B-Ei|J>fqLoxsK@c$J11L+R<2nX^N_68j4;<)c}7YXU^-u3JG7WM8P`1{@y5aR=&8yxcvD&X`o1{4VT8Ti&0{v8eq#mXTD1`i148w=sr=*@Uv@xi%)5#UAwBoF2x-Rb}*F!cW59sTzO`3fK(5(K=**30G)^%nRBPVl<X*a0W}#NW#);M->S*E8++Gy2#6*7Dc(68QrU1nChV=lz{j8U*q)/0g!#9rOsr4>_=qG_YOL_s1&D-|O}z>f&stEC<T-3>0Dlh1uIS{UqoS;t*yZ-RIiQ/|;#H;Q4tie+*yw/7asR<hPL-8yyS|4g!<izC`F8=HGB#Z^$Fw3HBCG7S{tVavD0^0Qm3b>t%D)z57W4cNQo9AlwQPW#SSL8Y}-a)(Gz(=KygnatH)w5djAh!Qkie/t=Zp68#A2`2+;M-1|ZDCocOw6b;Vn5)S|PHyI2C^6>P!=jqEv1mX-BB@7e{*DEjfDFS~n6om5ZZfm(a5F$eQ8Q|yZNb<+b8pRv!LH+g#zDX7M<eg9zQwH+}1mQaK3-A3X`$-Qk3wNuk3Goi@8UY(QGSd(p;_Rh)<>uT^5fUdD1qKuH6z&8EG7/7603TL<&Fbb3IS<wd=@V8;/`HqA9RThl3lI9TNevJSH~q~T{{/EY%oG3Od+PG@8}kYM/SeMFC;I{l9rp7Kz8CTUEB*Z*Bhco<D9Ik{2q#78@7(C^2RW>(2mwDb0XHRqdiBaPh4clr)+!vvTfrGS1R>m12I3*Z*}&%r;>l+g2nyorEA0aF5AQk1EB)XP^ZV%V6S5lLMGM~y=i;JV0|7I~Ee{TgFCYQ=vi~+49`pI#2n#IX{Oi<&s}q^g&te4N|EwW939t#{{<@Ft4h}35xYIid-VW/{1}IY{-tYZRybcQ+y9)UG/Uh3B4cr&$|I(-&9wEyH0ND<}A0`JB/pFo_f%e}o^%LyZ0XXLW-w5^R7cfZiAU1zj$l3Du4anUZ&+*0R*&!q;-SXt;;Cx~i;1!iLTmTng2@&_g^A_|Z83*/@HWUE(A2A#kD5o>E=iZ)s{T9yx`w/aeBoQ9-9p@PE3(@fN|LyPOIrj>a@ZajFHbQ5A>}ywF&I/KE^#SVT|48!nNYDZcAP^ri#OLi98ay7x4IJoO/0W*rtMKvNUizKU/1CN4;R`V#(DwSvDJJ$R>ad>7^yJP(yaE07&h7g22N6Xp`a{(G9|+h0<n}_1BOo#Q_61Mn2Hy(T+2%OusqXzT9AGhjJmst9-U/g1BmVj#j>O|h2;;c9&p+JQ0_V2p$|m3^<n&ik;Le775!V|N)$va)y8a+K8!5C=-8%^#+xO!~xb-X{{0$CRF(%;Xw+j`4M>xMwMBecO1laQM4khp~APea!*7N!DCGqR+z1|e#a0wd5Bslu@AN>cT_0kU!zTe{JED;gJH3bXg@awy{Y)#qU;^8b)9r^OmFBT&8A0jCK/D0thwcpb486Lzi/ROc@)!+)>1m*zP7a/Sq0OcPMUBk0g&M*b@1>m/{00P%Yy8PVWAL/z@HXAkE_U7=khENyaEA10B4Iw89GV22#<*-B~`||7g>(ztPyvq7RC5L=>G!pqA95WUO_ybnB5DoMR04T-jEdmf4)cDQu8PtK+3hNIh^BoP`Ix+0(^w|RRDGCwPKj1vt3-k{DQwH570qWDn/~NsFFx}4%4hjMY^DztlC*~&Y2ma|/BI*M9Yu^_e*A^KL5b+KJ>ezExBEv)9^CAQB#_XB@_sAdB4-h=4`Re@d$rc$WA@3FWLHiQ<3-%on/raa=GJ)US|M42x&(6fpDdqwCiY{jb;/OJr0#QN`@9z4^$#Bts;UZc$/Ms90{R6)c68$3E3mxdq+|<#!Bsy8~!r%A;z%2|ej3VYY=b&Rm{yy$6_3q_lNe2E9!U7QYj3*WO@8l8f<m8I1zYg%`!Qt%X2G{P@JH#0g6Y^meGCqHI6bP&mMJk=)-RwNa4iYf(<gs**QQG3cA`kXZ/6dUY_R19A1VJM=04upQ"
"Sh*MkxC/y+20Yx-=;nVe4/4Qg04xCa;Nik&CEMHmANV5E(hkNI@!byS{u2oM8Grb8@aUZNP&4BF+AZD>)cxKM_W9{7>*U8+_Yc(M>F7^b;O19v5%KBT-uUG39rgYt82RiK3k~@uiybK6#=d+U1>d3_>e^vY`uq*|-~ur0@*(Cv5Zom4C<Me4W4;DRBgpzJp2!6m-pdF3Miu4%+WGVP>f)qn*8{Zn6A%VGCG86Q!S~1+G2r9@CN2{b3k)C}`3&3oBjGL)BgE~!4CV3&77GCD6!Pir@V#g`;}VES{tp1;&$j^PqUzQ}=Jkwf@5>VV_TL8uPTCjL4b;<ErMcM!%V!bS`sV@-3>=g9fgj!`@cA6}#1<0A*97X<zWv>-^X^3l0VMCb`3)Q>3Fqe#+x+7J!5Z}t8SnoK1>LDmHtP2sA~_&`9PlRs0u<HJAw@Sk2+`f&8{sA>^939h2plpAvnnVDBN/v_1mgG&77P9X>hh9a=JTE{4>VQ;(hC{v{o%/1>;VgZ+|~jN+xG$/_YpAw93}>@*B$2%<=RkUECE6V2A3Q;NI2#u@bst|9^mE)!u0z9>gsA>8YlZ5Of&4~_r%D%5+yGeKm+p/_{SgN1R*dEfAd5LC^RY#Vet7q64$pY774|<M%g+AC-0CnL+!V>y{N_W|LPRzLChddFNF=nI|bA4>)~ETf&2^i=HHe+{h_U{{|7P4;{PF96rT_m83`on7Y(@6Am9KR{1W3F&<nfx2IO25XbBbj%o_y&*c2DgC(`p2_8#`(yWb7x5#1vG{r(H`Eu=$u{==Qn9vji64-5wo>IiN>IOYIkC-L$UGZFLkAv3)x`5-bd73}o/f&KRnB>$-#`smc<3^MEH-Rtrw8V2g>{Rav9=Gaqi$qwlVAn3Hy(*+Re62A2l4*nMOOACMA@4*M^WJ$383Kj$vx%2o0FHH0f1L^@25#{{eAr$4@Ao1P=|0UxfunXS#8r|~`>*H<e9x<Dm6z}K~A`03I;N)RcCkOmhyY(CF2rc#%A_x/F9N`@41s=HZ-6!c>1@77*F*eoy9{(}rC@J$2GY9keEwuaa`P&^Fz8N3&0Rb5M5#j/r!4Cl&4G8TUBlP|A9eRQG#U}s`2ORYP_xbt^3%KH2mjNvHBIXGKH~ud)@95>3A;_jX2;y1<CmAX5S`W|N93$@{@$nrd^8^wg{X{Ef4G/O=e-Zo`Ha/&^Uf<{5`ZDMb>iNfK72pEeMkot0JMg;77Vg5s0X_ZlV&VT5;LU>mN+rn|MF=&yF8*KFM-pK8E&M5G3jX~12*ef|A@mpf^w0MMELZ=*5fBO!3keDE1K{(2CSy6|(EA_87z^e%3*9mC105j>Bi{KK013YP$O!%A4E+KJ7aR-AO#1K`AzLE=F$y_G8V%Lc3PIrb3A}8L5*dFN`y&kw3^nrP0TL_s5IGa<{dfI&Sqm2QPt6lU{O%L<2Ms6wKiu=CH}CfL=*(R-;k&#$cLJjK!V23*`r`M;IP2oH0{PkeDe2c0yf)PP@crxk2G85$W95I4=+R$k69>z#CkQp^!|Ny*=hTu+=q!+axiIU*QXS0vBOvoJ@c9k(0uKoaB@J2gG7J{o<ky<aS^>tX&&J*f8|%#VJMP{)J>ZZx{0h$s7#ke/A0GAB<>Mh_14I>/9wWpA+xvgxDb*;|9q|PF>-(ED2^R_$`sxbv^57-%>&9|0/t<r@Gy(Ve_VFCv5$E3x5bZ;P=KO;oyC3ZO@*WNt9u(N~L-_dm7Y6nu5$W^o-x|y#<;o{M6)NI7%I@0OyYC763d#BQ_TW7@&=IOo2O9$tB<rju1VSGW>y%Gi-PIfqf7ut|H}nhlAKu9r=c;Y;6&3UWyb<Q+/rIy=3K1~l;NEyr5b_Qc)A|<BEBh-W6a5Jp{n_Qm1`q}<s`F0;8ujBpGy3BR<o}nE{QBuU0vHFz3gTH3{{R^7@&()hCmJs5(Ge=F4B8ze4dFvf#1h~g3nJsW(jnpAArl12f9wGL3j*%)4CB@P%^UCZ{NNGX>|7qs>kK&|&g%sA1><A4"
"A{QAU@8$CeK;E>Z_4g(%x$g_s9~cbl7un;C<pi5i^6CHk8xcYL{w=Aq))F`A)d@Km|Jxw%uj2B{<;65f`~KUb+yw6Fwh-eBEYc1-Cx0|>75423v>%2nFJwpRv+@}V_UZl*;vJK3r_bv9GZ8S!5-BP6*YQ6i`83AT<LQ`4<IZk5;_1CJ;t^;G<Em^J04*M~U;d675DNs{2HMc}I_<=07UJUr2<f!={k86YF8~(_3j7u6<L+2e_W9oS$1>vv=iovK^$pn/=NPLV5SHcM<=qxs8w<&g/{o{w;M9acC=`lQ8z=nNZVu-K0uAn2-3k`-GWJaG8!sW(1Pn451oRx@4*w5LFdZA5(e(!6G5+Ku<L/*=2sslD3HUG!-w8Yq=mU5)*A5L2)cOI`{3iYA%;J(O4)f#$$;pv0`uqat6acE#fdb;I_vQi$1MD6)$ny{f#R3@&C<wzz&<yh+>dbISyySs9A8py}E$$^T;@UZH4h-h)2Db*}HQ(^/5z`4Y@5c7(3i0Ox`@{woMiU7M((xD&7}OWN5e61%<>4D/Bjp@P_~;O^<lRk7<F-|52=#q6C-W8183zjy6!Ze!A2=jN>EA>P-R0RR754r2+X)W<0tWv7^6EL`{SgH7`|a!W*Cpco_5A>*4h7r#9P%0l><0g6*Y~&W)(iOB!U{L+3=owf|MUam1|RDYN6fz<&+X=TV)W+hD#%ci=@#}`/pH73g^%m<1^VDD/s5s*#U3;54%7v*iUtepE*#0/;oDM--1XDifdJ@6I0srH77qR{@BX(H>pWp*vhC5$$us^3AS~P4>id3C3`}V77!3JPEesj-KPog$_;!JTDC7V5J_hR#++qFx/qC;p0saa^;S!Km>)Dz$^YY{88&KXB^c5<-5)K*w8Wjr#+y~zkAo>Np<mqxB!2/yO0MsZO^5@Ux>C<IB9wI9R8!iyq/1mlB<Nu6^7St7qJ=4|@s>GcBCG_y~IXX8R_!90L9De{M;rc~QD9;np@dz2U+aewb%L3}G76}3S;Kz_I1=@uoTowfK;pKr(>H3FDE6d*L#Vyni+#~$=9``U+;K_|n4f)zf<_kBW{OBeEa1lYszX}FY9Qq+D2JcB8o9^+;96LW5xE}eJ&&<qLQvxCnDdE!T_(I4Kw=<F=<j|@)fdnWU916w+CIJyb1^6<t^xO95Ap)tw3/@CC<%>Q6!2qVWTy9}T5P|Q*v<q*jCH42#/t~%MTMhu}-XJvZF7gI0/47QtBkcJmBKrsx#p3anHqq4x/;~#50{zain)4Rr*x~C2=fHJd4FCcn@AnZI/0qiA2k{U5/QsgB`q=fa=_WwV>h(}8!@~UP3n1p;*w+vF9p3cz01pM{D)SZe*!ca}4(}un{SX!n3g`R<vgH2b=<o$w@bU^J;P+`X;@4+G_xuC)2lf8!0Q%tz4GQw{3pxSo/`ay(>f><JJURk@I_b=!==3{J_%bR0^a3OE_v`xL4FKKy4ifwY*Ygq61UT/;0^AH7/{)/w9@yyz{`Dst66ZX<-5K)!>-}~}`t2SG<=/Xn^Zq2^@BtYm*cc5D)9l^*8{|0o=D9mr_V5_|3J4eJ4I~&SEE4qU@A(8J)fU3&F)`<@fj|@ULiPm0{stfl{}Ttb5cdY~_yr5!xEzla#2g~_UIXp%6W/my3kT<x3<Qo35ZfIURs0YY4DKiW0O{fvA&zLnDAP6<f$z2SE9)aDTR7_c9TNx;/1@v;/UbFl!W|t285lbwMepj(75cJPAru~`0SpcUFbFy0BsdZI7&8G(`79I_w&dgrMGFM}uJ}U$1r#L+1sMkpHV^qD(+#D11_2<c#~ENw4F)s$<lmM%BoZPS&E59j8~`vc{v24o>)kylffVT#HSqc`v`s>;;_7aG3Cj5Y9VpB*%;L1~6Am2DIr!qTPb~Gj`7X%b1ou-81@7S(@B`)%{Ce(O^au+T;Lu`f95wFczXc-`@eBjV/VKUP{}crmYU|PB`S}M1{`G$Z8y5cL-!&Ei)GW~Z;NP<s3HSun/P@9W{2Utl1qdht`RM5O"
"65Qw%4($fO=-_%i=/3EC{(;_m90>5s3;dPs58DakOzQk759!|T_u}p!77g>K;{J=v^uRFdDbdgX^BDsg_V@n|3kV@75fI-PA@mCXX&eL89SI8W0}%EY2-p$*3jF)qAl~il{OigU=(T2z+;)h2A`HF(-QwksB|0dO*#B>@=KFsv9Zxygrm#E!0kFrEBp5&V^B*>}3HCd)=e2qv2hj5A_9LMbwI}iNlH&OA^5qo!/=Fw!^(gcS#Rbg7_x$YF(h3U/5e5t2^>%Y<HxIVa#2g^w_2C5)!4wDM3@/fP!y*+p|MS)&@Z0~)vH{f5)AIY{M()@bDGc8d68-WO>yy_=j{yYIwk`4&*&*!W2sb>Q^8Y9q+73n-_W</~X!0ER@b3c+/(>f;79T6<7$F+z{O{2u1M~Xy0pjf~;==v>EAju}&g2p&-}DpxCfN_;3e*5C$`T(9=J9Z19|Hmx5)cXt2Gk>;-R(T&-}wRn)7udG2`~~J5fIZv-4E3l>l;H6_D}92Jt46P*8w2`=fR=oUMUJH&JHBILHPj*#v<;btpy~3Hva>*/0X035gqO0|M2}L@Ao|g3=qN=$PYyI^Dh1Q+6@#R;NXKR0RHss<I|Kg^%E5;zX9|3>CcaS(dxmy2/V8`-0lh5#^Cs3I3&Xb{{rdk_WlGy3n2d{)HXoW<;D^x2o&7%&=A!24DJ2+)G8_T$S8q49^wS~80rZo`UV*k3-u33)i3H8>kDjcG~N3UBk0<h9qjI#_bLue4haewNPor;0vY`f)8zc`1ncDW`v(%|N)/g+@+!wD6x$#h83G;A#x&;2#03QQD)/rsHEgrd-pm>44iXmu@elGD)A9Ba%RUF_`~ewZ1orp=@&M@x!9VcAF+)2`$j7`#4Mz)PG`$+wCFVom/{x~mwENS>(CNrS-t;#mA7^Gj=b>0$DECI%Kl/`$2L2}UH}MnCC=X2q*CaFeH2#6@=go#d@FMR6v/H~%1Mv7bEfEda-|_q>x#XVx8GZZIQA1BjCk6-b4GJCC=+bIt5btgH0RjUB{I=Y+|MDOkG3^EtZxRp1$uKP6DjEMDG6#QpI5W5MA0^x3%P$TxEh{;4DEuPz0PO}y<JH|s0W!V*7b{-=VCd=<+`c2u2&f0P9|Rv&83`Q__ZSpMFW5Uim>AFs@*)M}$GXqZ5>w4Xzxox@^bYLj;L3x7>ihji6zM!59Y+Kj>Cl5)/ouV(*7VaQ6c!xyBmw/s=l5Dn4hIST_$lsx0Pp<M/q)Bm2=tx(2N>+!6BGFn5<9T^9s&La@#Gf!8t>$&_!s~L8w=XO8y*JJ2nqA!7773Y{__Y9=GL4&5%cl;>GG342j~Lt;qSQ%/tvM>)jir31Sl0A_@V8A3BV=6E&L7T65l-=2MHVj9^C{0>e8K63;TdQ>E^~bBHixC6#oMT;qiVAFdFj>1n(9B;siZp`S~Ij7Uv+(2k{gW=kJr7)(G;h`QZ5$&hE|y761t#)-MUwF#b}3*5cp}jnD%0^325sJ>alQ9q$`Mwc60;@jKxU9OCx8<g_hPviS7g;>|2-6Wk8&`3Ds|$I%+}zUBA-4F(Au;K_C^<>e$w4hs+e`SlaR*CX5+*532;Nb>x%=Br`Q<qeThN&Md+^!xex{r==|<KJo`2IU$G3ETn@5##tN2=0|4JqHaA2MrDQ`~&t54BqeT<>mBqDd`FpA^rUW84&CJ;`nz~*y{TY@bMPa-w_)c5)UBx66gco#SX0!)hXQBCFc+C@)Qx-{0AisE%^}T`rZ))9_!=Q$`1Me=iE#<)%WH5)gu&7yb$yF8xr05GBUD08QACjxDojN>(HKc_#8$*ffU8>*Cpr$>+PFe!U_Gr@&GUf^MB27v>|2BG0FzK)*3f2)X*y8@&e)cDB2_K^z$+wv-b761lboF=n/w``TGRo!{8AL@d4Ht#QF1Vv(Xg**7*GHA>5J-><m7J{`K<J;_H(G|NrazssHdA(A~C6/(zZ;J}<W43h*SK=@^rT9q10}Bp52%0u1iv/0hTM)D9kzE-dTs=Lmo{K`R)r"
"wInAS9SjyIAMPI_^ZE+r%=K^h{XF33>//)uLkI{P{R<u0^TP2u9Zvp35fuj/;qpYe5-8u*9N`Dj83qbE7vn1H0xdQA_9X7&AK&Q&-v|s00n75_=)bCN@Z2oolnNOY-|hp+)+@(;@d+Uh3j^^33<-%D$ol#{_4f7*9Sr9I1=*>l_X6Sx$rINDJx(2eN3h-pKM44_<|k57(c</aA_xlPG7%XA/rs~vJn#4T8673{*XH&W+ST&OG3E{%<Kc`M5Ck8{#qbCJ1^pc&`_}~s-uv#{9Ss}jA>s7(131(_@DSDy1I6;7)%Tvk4^I&J!O~F}A|DzCEdwSF!`}Jb69f$<4&wzBf5k9gE3fgW=nIB(J_$DL=jFCuDIF0it)@#mGZzsH4cG;v<my#fJLX@iA<(z_3H}cB6zB8@`SRQv4FnG0(ZU{q*Ax)`C&~E)7yZ~FA=RH9BNq;r=)z)E1R(nP`_|v>2KeS77arX3@(K6o-2@s7^7{lA`|0S|5DFIo7$5)w_Vp7A0qph-4b~a>5#{PjI|B6)3H;Hg=o@8S/0W0dVI3G7+TAf50zkL/ERq2l@gxHJ5#r{gF$OgV+T|Sy0VWYC78U6S{O%6uAM{M>{S7x10;TOnAt$u%<=izT_ZI0EL+1vYf9@9q2odba<s4jX`XVGI{4FT&I95-8N3+rPtQ-j0bp$08Mf4Ql(fc9EJ{b)$_2vl%yBPN*94%Wv|J}ah)aoKLE9LOj=;Ja9{$H<i=j&Wd+wl!CJ18v@y!89=-sI*c_$~e@6Zs4f5+Dos{P*wY+J7N=`ues6#s2^P@&y(gAQcG*6${-S^%(Z~90=UM3-ulf93lDe0uDAB2nY5O{Tli3/SJsz>g7f`<=Z8KvgZN|^8^;A*YN`r{2A*A74PHK0`1}V{PNxn2<D^-2R9${5bf{^+ZGY}ISl~-9wrL~0Q>ij_&e+*)g;@O5di<O7Y6YY(fa`b4)O5~0QCY8>ga20A=M!P5)tDM!~5&a=GLM$8x8I0B<rsK-2bt)@ZR*!@74VU9Q+*V50{^T$LCv4+sqA(yAa(4+$!(@5Cg#P6e#aY8_BuS6*tHoL;VB(Mjj3E_!{T%JOBdGAodaX%R/u/_4`jQXx&Ee@B-~J<t24!;k~M7_~gqEMeE;({NMEQ>DFF06TTLKCH@)*FZB`sA20FvBH8Q&2MW&c{;!`0Wb)h#*4z912gO7dY#00I5a1j0+3_vs`1=I1{QUdw7xMrHK_C4M=f/99(eC<;K=Zm17yj7U(/nl@1=3j(3>K&AB|_$ZBf-hhVhGZK`Ec1V;@(kH2mT^0Hx&r}9~RL$r7Q(2<jq>x^CR<oG2hqgCfdsl69DlJEGxkJ%@HZ;_W=a(4Hv)&>db~/5GmUYVK&wYBnvec/=rW=(H`(JHyk1xHu&u3IW*YV7y|V46YuIAvF`8mA~`Ay+4#&21|8q/8u=0Qf7KugCHU;kG2Z~@0>Pr^G8F/>>BodIF8v<n{Sw+O9sElmDkvZi(H9<!*9q+!6blU76&NQ1*(1|C0{#/BxfKBw/^Gew76lI%1Molp3/_5XDfAFQ&<4ct@f7_f^7sS`!SLoE/2!)b0sPJ2_6&g~1rq}0@Ae4*{QM0S{{8VS<nD(~Ehp^y<K&Dv1QH4b8UpL|4S(}d/05RUB^3b`@BtC}-vkZ_=;Sb95DPTl@9Gm14HEDL0Vfd&0R8~|3K0DH_7wgT2/Bb38R`%0&Ex>FxaIQ@3l0$g@aNs*3lsMd<=#JK/R&)F%>-62x)JR&0OkzS5ZT}x3JV_&`tUFwP#zN!B>J@p=BST}(E|VRz7{fp<9{e<3i{vwu>7*G-2>{=`Sbb<{usgK+21zp9tRW&4cP_mn-n|m>hpGR0TBf_D&HdXAp{8m9tZy9*7~p`><2nu82A$M^CJuG79bED>)=ZX_3jxb(z`$+71|gO>+hO={{HGBAW7^5^7rHX^b4}>*fxPr)#CjBAMh**`w_zY5g-{f2Kp)X4(Ssu_8bfG{t6oIEb/i%9)Ss&A|@Up=+cB{ANw2("
"^!f;j<lc)<>fBCO>hNhr<jQG#2O|y-=mk1`6dVZQ4fXi<0pc9+@xMU^Nhk^=HVWwB*82+Q9Pr}UF$4>#+ztlu$OK=5aT-P&z5wkL5v3x562VRLN3HKM^WX6D6cPo%IrZ!S@gM#$<Go!GO62-YEzS1D=>ASTN39(N66XsI75o#&5Ux1+e%}2vD8CFW4gLSz_#gz1Ya0(84&vbz84&CM@&4@n4hQlb1*Z3b0}2874fx=R9Sjy2_W<GA`}g_p0qN#K671gU+X^503G@-_0r&w4-~jFJ+SvaE0{/{Z=@U9@AoLUyDGv(u^8)|}3LPFQz5@RC5$O}r@e()p3m+ut1l=L*Lqr7u2lfWuAmR!F0WR(xtm_pa9P9QZBkO-e`YRCcyxHOW3rHp!4s_ts>b8V^2g%0V%jMGQxF)ReE6}vQfkh8l$MOr>Ede(P/@}GK>gAc4>gAVhJQe!+;_pf*#|jSQ/1%!!=(RjZ<<cTF-Vp-e1o7|/CFw5b<)4W+f7jzL0}1f@D/6Rcwgn6W_$LGN^yJ|U&H@D@9u5ZR-Uc5h6)73kB<O(w9RdvI@*(cr<<|vj5BnnX2J/RS27mr)3Jul<3+Va-00I*D=;b|B*&_KK(h3d<%@Pv$81u~~6%Y#$`0f<AB-9Q11N0B@_2m8O2mbF0+YjjKw&@A};q!J@=ir1@3j^sB<bY0#9^=%Ry$3xALni~*p6Ijy(HoHz8cY%Q#^wz65eB%+/Qq%N>%M4N5#j|812g94=iG=x<=oSZ$R^Jy*)Z!Q*)aDk;wNiCfejH1+zjWe_Vd;72mXyQ<ko{p3/Ci34b~*}FtHN;>nbY~N}eT~Fs@v!erb|S+c57BFzf~e@(lkK7{S|bOfKK>I9A=SEFBOiPTsy1{1D*laL)1A1<RcUNI>aaGl9drN#hUgB0Asi4+7!=ybjd){PiFAx6%~w{>0ozA@cXu1b>;{0|veH;FZWM-{a~E!y^I*`48Jz$l)mDO7kcP0>iUX_uK}WzZy8|N+He~`|j8A{V^K/$C<wQ(D2{($q^&<{xup6)#ePcC;puL0nWqxyYJBH@#FW{74Z+^3N1GyCq/o20mB=&>~33J8z2hnD*f*O0kjh0@ej_}@ecJ11<ar=iSqQ#+Y#9W_6pYA4F3Hi+u`T#%@#8i6BOI(>CA37;`3<B7z+R80u1csE8!0QItN7uJrvL(5U6sc*4/V!fBuya`wIE|Gz|9QG(/6X+Xl@n5jzdiMPdniPRvFDH1J6Vu=1~H^5q331|ti/{u~>70Ph1HB>`h70uTzf0x=rg;Nf~kJ}KG>=*ws_+wsxX0N>7{;}tE158}`XvEuNd9VRK#-98i{&fo=wA`~C{-~|#Y+|VTPA^{~P9{Mcu_%HbF0^jrd|Nr95*kpn1$|mp(;@E){`rq{c@9g9rw-^Qv3+gfV/QsR;8X)<r2fF|O^dF-R/8(y8{DD#x7SGTp;L&PW;PG@|-KG`d=nJ>hw*)E+_xAMEsT}_uLk$lx@A&l)*%#U*)YtzgAoA1Z;0-cIJ^vmq-t6@7D-*{C5~l2_4;J$~h$X8j^`bc_+NMAq=KsOw;DRvoaVS3|)S_FXp{MJi6`_%&S)%HwkffBO*`x)gp(A6OIieAtBBfTGEh/Fe1f+B*vm#g|2qO`sDkMpz-yH3fy(GY(y{$!@FdkYRDI!^+x1MLAAgWWTR49w2XR1&l>j9Scnw#+>H=EilY$k*tBBdTBCnn3Niz<urKOH|N11Ml7T&SZXyQoDUxTWcwVj(S|vZH/YG^%D8t|D%p>Vkr3IUri7X)NO=7nfI|u_j)nbS!M4jij9*!WJx`qMUjWB_rb{9xS1sG^R2t1SKV-+>_Nf*B}-oa2*qr<p~Y%b{TjWf|ULyG_2H}jU+)T/iegztRgO*WvBwAaHC8np(yp48Y/V}ULaPUYbN3%bPJB98XXF!pdr/G0V4/Elcy)BFDId;/usGeNhLobkg6#h/2wl0>57f&+@<l}X`0`uCnL(8RHn40@u_bnz#@(-SEI0(LJ-#`G^8-1"
")ER/q2O7Q@6B#KQ;QbqDwHcQh+Zgs4B^xRkI2sQbQ5xVE!5YUK;{C2^!5ecKGZ|bPRUEY%AsGuAq8qjvIvKDS(HTe>Y8nI@I~tT3RvPLX*%>>FG8i2iZ5s3#p&LgT92x)|vl*EfWf|fa5gX(gXc=bTc^ZBhI~k1{w/ALcdKoGj2^lUMlp1/(ZyA#rtQw~oBpDAJ4/g|O+ZlTr6d4T~0U9zHycoe6s~a#I#2KI%&l%MlVHp7%0vWa%2^vQlQ5hr}WEsL3=lvIFycwJs+8H|/S{e<+avF/o/TdllsTn^Tlp6aPdl=*3=KYRoN*hQTo)|S51RDYypc<#(G#Ne`Oc^H`YZ<cNdKncOvl_u0N*Xg8z8X*(#~BA3;rrKUFdX|D5gGj%jT<uHXBzVwcp7^dW*h;/dl@AgksAIP)fk<_kr-+jEE@G1ZW*l{J{y)9Lm7n`-x#MCBpPEG*cc`oyclj8G8%ju0vhQV(/3;rBMs33+3htw@#Df7DG;K*@jy(*Gn4lcH2DV}2uw%;_}k>;4Gv<%=KqBw6!FC>fgJu7`_}gS>;Eonl_gQsG!`-ly~E!o56%tM%4RJK5()U@/VAkm^4<Nf*9iv*%mdc|oz)*Y;OW$E1m`X_!0r(XFw*Y9>ez=8s=SjCFc<Le#}XI&5$FIh;w3#E4+J|AAomvM*#`Q|HYPW;EavU^|N7}*2qX~_0l4({@W=PS1_|%+A{pb}3<0S9Q#D8U=MsEt9v~6Q;`c#d^BMZQ$1xA!7=4od0QuVO`WoyN*$p|w0<(hu@a`i91uOmE78>=E^-1F$$J8wh3*iSJ%`7Ri>je8FA@;w=A>qHn-{LqB__*8o`~I^DHZJw{AoAcR`aljF((TSG=/>JN0o~/}BTV|/*5Upp)k6Kz)b-#Bs>FT5{`&(N|JN(vAmsxTG64bt+$jGkbrsC|_~/a+FUH{J2Jz}T@Hgf4r#}N9w={Ys7wH%&2D|_e7u@p`K<`Ty$r%Ue6Vj_`A<tsy|4iWg+YZ|B8X5n(;2&=`EF%v38uQ<))*jaM@EG=J`|1w<)FAN8>*Rbd4KEEp7`OE#4iz5`BQ^B9>>g@TCnoOF2i5Em5a$sd&M4#RE&$jI/x8Q&IUn}>4DbXf7!!X{@f-H/OS}a9303+h3-9|l68r5|5DMex{{/mKEc`{<{=cHq^6CJ~{S)97;SrN*{MHQ7<(y@3=J8`~B`f0v>dt0DuHEr5=)HwXMkg$=9<$<a(_ZlhC;d~+K={=Z*5Uu(5G=2U%o7FtFzh^712o+T2@MW2!TH!(-!9nm0n^|RTH8G5CkYu69m_2B5hxf53k=eoAKg=E_vGa6D*UD(3JK/b8x/U0{_p_3BgEYN{35C85AFE#`(`*7&(-P|<Pd^h0q{5Q*(v>i&gjUW`72En<B>igQ2HC^HSmSjTJ-Yt3lhr)_YL31B=6;;9ngOP9BSeZ^xYoh+YHhv7akR/#$v)4BGBwO6%5ec>hH!$(I!6~86x$={V3MZ7a9_c{sQ|E4auU~9KIRy>cMAc{>@zXIq}yq3>271MlLVu/6(c(4)H7t2{#B7Brg*6>{C&;F%&%1(AB`R^BKh1!K(~z+6fx`(*N@m%D>~{)}qP/>m^}N!1uk#/U*ge2!HPmpZDDSR^}xcxc=V;<>G-XFyQ=@4$S%#0xAeN&MBxU6io{mySN@6Amch5%_IN*_dC!yG~!+z>e_ja=ImTTQ5z!<F+BUc_4nV<69o+V#nwPB8U`8L2i^l$_uvztud@N$IU5o-`r/WK^B@NJ1Ftw0^4wj>K^Va!&Ds(LmI=zYO8Z0e<CcJn3i%<J@3cGJKMwdM@%Yxd75x(;^4Iw/_zBet/r0Zs(#$/m{QBd81/82%<<TH+>HT+0n/$3z0lezI=ku7uI{oe!0o))D!~rZG=M$k`9u^-G-^t>qL^<J#{w5L4{SG55;T(cE`sGIE^75bt`vM{HB>!h92i6|h|1ZzI<PcsqEC&2A@c8%E^x5((3m!>_3i1R`<OO#_CKwAB`y2f91JLO267|0<"
"1<ThKK#$J@+_Wp-8|>N62{;YE3K2B;`|%9(JKE92we-{&+Xehs4-E4bLe1$@J}vk-^~~zD_xd$8;=Vsx>CtZXV*ozoSPM5G`y_$VH%$2y/rPYI0oWq&{j%%;7cxT=5f9%W3>=}M)AQNuHMVl+=-z&TEy~pv;pSXR;yJ<H_vszWHxCKt5dgUP776kREBs_7/n4ljBmU1S^ZCU27gZtc`PYH-;lr/}4O$f%`tiO7^ho{++86@o0s{Fm933vYpB5wV@Jkc<F5wc^-3/kF4U!8Xxb^t!1|~QM3FI6e-8nJ><L`!U(-It2>8Cwt6*Q~J!zT+w_7&&<#Nz`Yu>P770lNDR)3@pHAl4X0`28dW1z0sMU;=RS^!q)|K|l5K#oFdA_$TK2^Z*/>=n+jsGVC(gAK3Tm3DQTgG72/)`WoIq&+rx(54yxVA<$dj9@HN4r`rJ$@(t;w01^%pHwV$)-~SpI2=<z$n;oGJ@(J>dHV_/i#`n;M99#qi{Rk8E2j$rtDGR&~/QIHx-a85fI4lj*4&iFkCJy}Y(f1I_-pvS-2P^^$_5|1QK2ie~2gynU5eoqN@<6Lh`55OR/rtCA{R-S5xf0RUE/llP%&h~_`Vg}ZVI(pB*6aNw;`lZq4-FsV-IEOA;^cli/Q15c=I<*u4!hs%9|REO^z/>u_V4ZW_WAqo==V5e5AF91/L`g2CFIHAHOez5vzqk$1n~*s8Q)6Fo-*g>(m3W0<poGo+Z+Y/E>N~m;u&Ll7%M3XwFMIr7Yo)3`SR)2!N~=/0L|MN13CxOB`NU%C/#aZ2kZU@m-ZtJ2h|D=*ZcDl&hyaX1rO^5=fSy8M*8sn{`LRV>#KBDM+6)g<MNkR+9pLa3ljJT4&Tg5-wxLjAb-m)R_hw/CMl)>67-t20w_EQ9qKpi_y8IJ$}kB3{L19)0`dM11fRSF;S~@^7||qK%>D1dcE$Jc6f1C4+bjR}CNT;Y*$6|)PVr3P/^@%_V(7*HQdad5%GM6;Ks<-pz)9KQ>EA{uIN$BtLg_pa#`P@|{QV<~=C~|7-W&PYSiIQpzxV61XFv6kE)N0P^A#_;9%P^On;)Sn1_1r@e-E2d56B7L/Q5!#I0^jvvoG`>4pJQBINAQz_LB+&&ioM{*%#dYAOb_dKpHLo>AROM{~Xk9=-Q1jA1V3J*cQD)944gE>KHyn{}m893Lz@I_yyBK{0#u/3V#4D0~_!}3KJ!{5g/lR4fWOL<o9__IwivB()8^;`R&%o#R<-g_8ig9<N-`{+cV>i04ns~76}&$G{N@m95x5-5*@}65*Qx=GxQ(z6(sQ^@B9_y;q`5/t-TQC3LhXR7Url2^Aic`_u%3VL/dLs*&z8U@!1&~$}A8e+373m;pW;8KL|5iEFuRP@-orR*v<RL4mkMU-0AN8CHC;W-/ew%8YuDKz~>a64DR~{>J@ulBiQWp=/MxH^Vm2K1l{}ntn2q69O)>&>iNzA/N0Ij|MDT^`}h*v`Skn_BBJF$;HrEy^Yr}LW9#M0DC~hg2/k)j@!%fp_wfx96`1HU5)c6j0lxYPH6$10xGw#z3Gp)B8Qmia-3c@g76sxeA`cwy6fhq0/0P1r`ugJs$^GdA<>nbg-t*5K3FYA)1jJMM#su)t2oN9-<_L*J7Vjnj^BMCR#`-YbI`P-U4p/NK<{XLaALii@xnlt^MJ5ps_yrj!/_WTY6BQmm9ManL;n#9W&Dj|I@Y3ZC7tK`(EZ+yN)i>zX!OtoG3Kwg>DKjqoDlY5x>I`c+x$w&|fhHi!)hZp#F(I%Y!Nmdk600oEwGkrXFt{S`<0Y(Cs@)qT0N4H}>lL9;xdcTL6#^#NrTp~i0wjOWy%Pot/7;<u(z4#tLEAkB1@`fz(+tl9_0/3q9HSB#`2inE>D_2vVcoMW1|q}G9t9=H=n0y`G&dG6#-tnSxb*rA_Wu&u);~^X*g62w6Z{Lw>L#LDD@-0QM>eA(9Y4~=>i=d#6b1Op+V}nk1>KST3(@w!=fQ$V_!dm|Ar1_I7p&gi3RxTi/k^j^"
"=I^yT6ZsH8<=GyW*&pyLAlnH674zr#A{GMyFaPKD9K!bD4(F5V0z^#Z/^zk&Hp%S`%LEA`DB$Vx4%_|R<&2U}J@n;=4=vhQ$_(ZCB-r&T_T<W($(i=&=E;yt$d`{G${/E4)htvw^aI%4ULhsn;>6lF+3v&VKj!cI(ajR^0I2-GJsbZ0&%fo=+}!du^%C$X0bAz^PzfU!H_~1=03F<#{Se+A2>zfLB;nE;Kv`Mv&%&%VI`H=C1f7WS0gw9AH!B1j_5kMpEGdtnJmB~c7%Rp$LF6^&xU2c+2<ntSK^r0cL/mF`2Pn(^V4x43A-3mV@hO4h6n`13)Bg7mx$b-/J0#yU1HTggFd7/|#P|H}KYt$bAPei(F53;5^3&i2*68d177HW;0t(=p0_8mr)C>da{VC%4@cirl{P>;2)*Jp22o3B&|NqD08{YLh-zYQdK_Wc^^7r)%s{bky8y/5WAn_Ug4ioMG/k@4A>kwQs)eR*9vLF%W-0c9/^xr}i+WHbD@<h<y8SuC5;OOQt*8AKR/Qa~2>&R^iDm&Z&^acCbaPJy3`5+Y*4D$-$Ju@sZ$ub|+-xk&)q`u;F4=eT~8U-#P7dHzOx5sxKEFl%QSN-k=Fv`+qrPK%;PuxKL`q=K1#TV6q5);-I1<3vTF4qhfQrQ0@zp^Y|;03EtxV#`3PuLs}/Jm^g<@t|FE;-mc9mTu6B%In*YWqX}2j{g4M+-1Z)Sos&5!&-rRQ13{7xW{yEz`pAOZz11A6WjZv>Ad)`wmd>Smhu>$KK-J/YS6Q/>T>>!<fzf=>s}s1ud#>yif2Q`}7eFsPQTx>+Nq/@+jf_4AvFu9W2lW)*CDMF!e3{RQl`D3J(s)=)+Ps84(8b9tIr}3j6dD1>GSL06Znz58vwl^X%Bx3I^Ucy5a}<>At6<+ynQ)&bsgxxW*Pn8u%Lz$`tcM0pm2|ANcMP{tg`$`6~23>Y{Oh>cm%R0>ITP`PCjb>E^8a|D7l`_|75dMkDR/-@N-x(I!gS{Q2Yw+6+qz=<Nq+3/ft2/RY1t>-UjYR3YL(86yKB;l`3PCg2zgD#j8A_}&u-_x9^E=@2u7F8%Qp8W`Wr_yp}B|N9{72P3<GxHR@d0Uh*7=rTlH9TV#}1R5yLE%3k~zy8}8>M*Te4dTzg1jORO3J3k_/1jyT^iJ94+T#Ye7y|zB`V8d-{sb2C_8t}H8wYthD+&(^5F*$N%{T-88^G-z4h{8x7yl/@rtbYg%h=x5QwFpd1q~e=/R@NZCg~XbEd%8e|0+c3BJlM2=KG/y2Mbs20S8Ude=FYU<snZxJM9(p{IdfQ>gu$Q-ZdZpTI1DN7ah=l<p7|a&d~rP6Vw/_#sLXK3*/%}3J(1E_Z+!I<hrq02KE&M0wnnE7cEWQ7W~`a>C-r0BKZF-@es%db>6TP1@P4OMDa7y9S#^ZGbsSmKMelT1q<fj<oZc09oqH<;TTX);RdB8y~PRl1}NkH@U|NJ{JlIDM+z7m8}-H/Mh^z-{@m*6Mkv;w1r/~~|NjoX2@di4*vsV0=*ojB7u@UpJuf8-&+sSr`2+w86&Zim``8pE0`tQ`LH|Sk((~m65egpg4K-f&;Q*CZ@bc)/C+Zsa=gn(5_8l(@`S%Cz(Zl8lbMoIS0N%hIG5G4k@-iwL@D9NxBu7u</w~5/V;a/W7~<N~5BTp9<KBsD9wP(<3IG`aB&HPYH<rOVEz8!)6##7Y^CZ3iM8F#82p{e9{XHP-92V<rzuyM~5zZqC/>NP!*6acC;rnPbK;WbCz3&O@%0HOT{OaZd;m=kW+yNRA0SUD-`1ULC4j(WO4juiM4*UEO>DpvD`$8xc@BY/M^Vk^!/V1|h6XF}>;xTbT@/(JC59{pw`Y+<j6Z7=L&*t>6`4sct;M#O*F){unfdKjT@f0~A2D$2A_wOwM#NPuI%LxAuDhAODCj;WM*f/z8`Sbe$3jO=a@)h^}-~bdz5D53=+3W1{{14(74Kf7a0qyTB<KUl2{}}fQ;p20U5e*O3z4t5(>FSUf3ikBh"
"I2ZMs*90OX5Io2S)eX_I^Gx`p<Il^lH_7>)At$pD-Rnpz`vyLozwCj``#tmm=NoKMD%I#b_(vZO^)^9AHR|*Rvf}Ic@b@0(&Jq*J0S7eM6%y)tEVCQ*()heL`}f<r%<i5z+X*83BIxfU-X`!88;P{w>+D`5^byhS>=5-x3O6m(+YRLZ@(c{a$t5FA&/v~=*-r`x2PGgdH8A1|/;#A(X7=!sH{&f34+vGf-~=w2P#N~%^#Lgz!y3TJu=t%LA)o^yD(Jqw(hB0!uH<;1Py`$t8&vk9>fO8-(7o#**Es&lA@cJs+Sy8SmeI-R6fIcl=PGCf5)Xg/^g!4P9|q<R=}4tLDdY^|*/M|Yxf4Jr+#odm<;Xoa`ySpZ_9rpc9IYi/92)vHE-DlQ3;M4hgkrPFkoYz1^6LaH|Ni>NGX)gc6j39+NZZrvPt6n8`XnOe63pr25cBTW9cf7Z9|i6mLc_l8&H(%YYAp~482Duo1sBW`$pPmk*8mbW8(7@yB@OBj3g!/4%R2lM5B4W95&I;c^xNMIKJxk;HPr71%)IEs6Tj}=7nw7|)Ar6M#V98&S@PS}__y^X>GQc$=puDk>/#WI_!mPl8`<Tv$K;{sv=@=%{kcCgC-Bh+<K/0{%OC3EqRKZe{`(=-HSHPT/1S`#=KpOy3cvE+FaR0iCg1(6^At#@_VV*8<N<|U(SPYC^!ptc6!7HF9+u!4<l~W*FbLiS@9VA_67KF14W~Bu7cBb*)7<H>B;;lI3=*Fy@eBt52m|F77UuTJ5%2</#|-@T/|1^P7)(R=+63(YvK/F&C&<TwCHeH|1@#-mE($9e8VK}(w$&Ns=Bk@DF7M/^`UEm95eq#49u4m16f*pq66@0(HRCoP_#`zIH09kV>/Yg{%@NxV0=)Go^bElf7S#g=/sf&B^y|Fk6Xm}*-~B7=G5@XL{=}#aAQIl/<>nE0^X<mQ73m}k9~=|6@&pnB/PyBqKr83{U&#g`1Ozl6>BCiZzVMhG2M_P_+zay6<q2JS`sMEZ6#xAq)iLw/0R`_)1Tfj%0v!A*>aJ%LCItH*&oABnoG``+8V<U}67uFHJ0u+h>gZt^94)x^>%5dCBkcRz9V*+(<RE5UN+$E$2q9@I{t@`~/p+9<-yIeS4#D&u{~Hv4{zwe<$MgLf|F;XdBLV9d9Mur=@*5Vw`0f1i1SAI}{yakf{Tub-#1;jk9q;JF@Vs{B5%&@L&g9J@=tqzx=/UQ*HqRS0e;BX)5yb)<DIEqYC-W*0HwrZK!iny/%O>uVGBEW5<KCC7{IuHqALt0*1>|7>wGcrBITp#u$ob2xxu9Go@Zs0QRPGr~FibYl9TyTOa`yfe-~jpTH2oSZBnJcr_y`&l3j^#H+bQQT^SGw!)yDSk4IVQA`^c@u1=pLz21vEt9p$|R#a9|LKJly)6z4kd8@|mi035dW;^TH$2@Cu%u@WsO+6}||+ke`h$KwDD*WD2{UI00!5cdYu+B;vW3^7eiH%r;Q2KomL77+5@<(F}q1<JiT9`8Nb{Kn>e79-~Y5a0v$4-$H{6TmIJ3GnzECj9=5821R}w+b!a4gfU%>ms`k-fxD#6Y9rHssA;Y{MjW377XnY57opK;{9bZ1lJ)0)D9Wv_Wt;a9pl0UE9S$`3G2iw9XRL/U-AF|;08{iCm#Jn*zWz+6;7lj;mdA6UIjMh`v5TP9VQnQ-TDsbA)N#}8~!Qx4j<2F+3OGL_b=Op_3zO07xvTB-GTb<_z3mF3j`765cvlK8aEH`DIDkt$}|c2;nti|C+rv%{NMx>{45ReF!Sx#<Kucd<;r|-2J{Zt2Fw!t>*h$03/!Vn9T464VcM_R=*2642IA~W;tZuuCnyo=>hDcj>bOZ&BHG~y3ol&a`wj%a0vIdQ`~CPQ`{(}*9SrmC2q)a/2Kp2Kz}yV{=<x>-%lQQP/12i}/@txs;{uOv+T~XKdkELO8vrR2>lUw64EE9l2kG}D6vxKU/mP;Pxf2#7;qHNO{zM$-()/Kk`V`p|3/rb;uSXaY-v9C0"
"1{udA@f+O=1O)H%7v}@&68k0V9_`t-@d4lx{srj/DD4*R-_jj{KNR{R`WpKE@z(_I$qxY~^VjY6CpjPa8viS|HoE5P=JRAV%OAz}0RIFNE4lPJ%>H}s7#SAY(eEVa3-ROC4A@2v4fo-<<rGUZEg~7r)ZiW02M-m+Dg*Pi/0DGc)Wr=d&gS>u4!7Ag_WJYt9n{k5GBDf}Fart6+VjRz{s#In70U1X>ji}n&/S~Y>(NtW7`OW@/3!-Q0|gB=XG%0Kx*G)g0YC8!/Vl1E6bJPT<F$ei+SVEiQvJj50Yt&`C-NR78zxlz67$dI/sv<X#0K-`GF;n^>g}n7=;#e*!yg;fJ/EBTRx=N^<qTLG+Qm1~&Ac|{{};!`4=>@g^7{$`UjNQi8sFi{Ogr8ZVFNA+^fauw6ZAyj3INpc=G;gKq6)MQpWVU_5+e/C<^FXxAR6};03TZ+#1Xi})9k1Q04B=1z}5KTDLYUP@NPE7VbccA<<w68>h5q#3jFx^63)f*<oZfM<iv=_oI@t/;{9Sk5)7_7/~g``6!Qz_H*U$xJJQU3KwVHN#zdAH1Rc}u9J~)/@EZi{Gy>u1sU!77H|Vbt9j4z5&)=+^Xe8S~@vqyDBR1X^)=ZBzANdTaxf&PhMMHlmC1`x`C@TrhAs!V(E4qyyB{_lfwmKEP2lo%`Ia%!FOaubu2JK2g75f$2{t>KYN#pJ(g)`^`3CZr#3pW}AoM-6_{~tc!#M!d}4%qVzo=EC8+87VK2rvaK;eDh>oazS<9PR@f`1jX68POX{H~!%Rys_8SPqG0F%i|vm-45K`2T~z8pf310$l1pE@+Hmk1Rp&U1PBiA@-PsK_wxk`OcE^_1kmy)<ji_%-@pf3;gXCc;qxhY4leuPE%(_A76wTVB/qd6<lB<ip`fN1Nx~-lEiTeP;0kjo7U$sKC^_)EOBho-;u|P%jqCgHEaWvb>lvUY90<t%FGmsnO6SJd$Lj_eBLejb^r@<*Es7Wb@y`zc==lwGye<vM6&x@!Im/Lh)h7kz56B$eEA8V6NioQOA~ZVV=>z=W*3bawDZeWL_xDZI3kh*749`5|-v`eo<&7e_)iw^i+avt<^vd>6E$qzc/T/R`;18W5Fabyd_1R6@(IhA33HHYS_a4j)&w(2`>9cK0>i={UuMv*$4E7@VAyE$y7y=gr>%)k0Jt7S60K^M5`2NpQ-2<eA^B4j<8Xxla^DYDj_T1Dh|2Zx+3Jc8;1@XA{2s1_|3p4!9@gDHo%-jvnBNGq7>+XIe2mfyZE_N%(EF2T/9{J<b)e-6A2|!os^aA|>A=;N8;sQ<o4BzGH4bLayB-s<D^#|_(92h9-IS%x!B0<{Q-!u/&Hy7LF>%NRpG5E;QG!Nh&>%5scL;|V(D%0Z=)!gat>k317)cMyIVkz^{BnZL1@<5Ui>(+RFBR8)U=dVvc{qOYPBrW&0FjxZl=MQW*1_B{F^!@uL2J|{40sZ$jLhAm31~36+-|foa)b8ih_~F;N0_C6cASD|U6WQ@HKP1}-;L>S48)M}S&kFxs^dkKI_ZtTZ(;Ja%&r1^*3mY8qJ<Yi21UV1#M;C7FFbXXn68^#/Kr/RR%;w5VBmFnPz3}kwA|&1h{~QVt7XWbb*CYiu@Z#3|7C7ux`|C-;3#Kd}0o<^h`RXg/4m<wz5FA3!>+vy%I=*{J0yq-v>E38#-|-3n1q%N39=MGs6Es00{rB$D->bt!4$$);Ga/WS0Nn{z5$4tN_zOH8@PRoI-0L0w=f%xt*Z2Jb@bTTv<ll-t<<0~}HO(UL9qa2L#|IPU+X&dvEyx@KBMK`#fdM!y*D@sz<KLZ6CG`bA_qGE6=*M1dry=ac0%s<f*yzgA1JUyn^X}m$1P2cqLiFdqI|BX<|0eko1n;fNA2#/%90l|(-ysRK)k/7MEZqS6*UnSU;<D)~7r{9^_T35A%S9y<8tWXOIUV-)BDMw5BJ&vwM9nAQ)%xb$9NXsN<;NDL2sPbH@CNc4@)a5T3=*^f%@r&X6UM>15kY>p^BT4#"
"(#QYL_wf}z_W~8d`RoAj@iq)Gw*uoD0bpR-3^K$g8uAhd-TVaR{NnZ(/H=`_Ak#tq8TiK=4EGK(pCSeh@XDdw92pV&*tP5|`pgpd8vEi#CHm;j4Dsnm;p&G|_W27e`2-dxDGTB^4FvP^@7oJC3>~e$^DgcB6AH!%-!dBp@w(su5fC3bBlQXqG2_nO^B(O47b*$h($^Wt-xSQ^8|wYs6EN8X``IfS88S<$0tfpM(dgnL(+~&x^GYk`+7K%3>)~O5<=pK=9N5PK@$3^1{v(*<<lk~k<lmh<87bM>B!2)T/U5z4LN^RG{J#$I79ZsSBjg_L)e#f|2I&pt0_@)a_WmEq^!@Ps`4J~5Q1$#E7y{WB+y49U3M(<w<;(|f+58O-CNuLb4)@UL;0#_;^e6H79{}|M;@XZu&j}6/3+ed#_zvu!@6yu/=f`>X>i%g^6D{-yCFbb|7#iV$9o_yy6$kqz5Wv+XI6UFq4h/Gl*YNSd8OIw1`Xby3>iSAX_U`T>5(x$M4IcU(<L/SWHVgmc1>42eLnsjo)AaWK`TOks<@1D9A_E`#0T}(<+0-cs0qOA!@d5NDyvyt+R0Xns0uRHF_WR1z8|KX>_ZB>$&g%*>2<yA!&J-aC(+=aI$^a4-^dbHy0rM=5^!B~i_~/Vi5kLa%2^Z+5/pQO=Gtl1485%D33mpUm=f_)D;`&AQ8ri;-H8=Q@8x#<{`w~kkPWlKPDmK94Vcr5d0Q2Pj9PPdp&J7mW3E=Um%i$d0&i(Eo(%20%mh;lO2^sbh|I^^%4JtF*=/xn~UMUwO8vY(5^a1hrlpe7h65pe`+bKr(Vh$P<(XaJ4<f|+z1O>IKA_>m4;=w~b!cC`3H5w~w=Ao7kB^&eASV1v07HJjy+dTC1_BIKw4dd$4*5DmHCdkqUK@N}Lfz284CK}<d`vVBI7~|3_E*kk5&P/14;JT9/_xtIp5J&Yg8!SK{{3sd~4$&JR=o^1j%=b|*!wSX+H76A6p9}Z%H6+~0D-yl~5a|COxbwa6HwhQmupSuOM+p}3@dxV$/nfM;Gbaa%Sm_z@86foNG|bI^)0zqXH72rnRbAU2w=&W_KQH&qB+;I^4e|EhU@GrTG}YEpYVcOW77i!v0nSOtRy+Yi/XNKK_~pYo8W|u4(C4RP*We6O0Sqf&5Bo$S{-!$s;+U#e66Xv{E9wp`C;5-&L>t{p20|CC!Sux(&$Q7LFcQ}|*Cr$z=kl=e>DAi4G8V<I/jT9s6<3odWBft4)dNI2Z3O@2;VT+Ek|byxDBw2GC+8q5{KnaKI}zF_*Y^z|A|V0%OD5{P1g{SjB^~<T^Z*F#KLF23{Q%P|>iAeCz}z>O3$rZ;<N|zL<i5u~_1sM!681GD6UrCr2>|H/6fp%H9u-4@3j*~QQ_}wY=*D{33r5BYZR#Ba|2n>^=eb)<A{D$0Ap+0&80|X_!34tq@&za0;p;~G5BaJ93>Lfk_CEXp$MX8W$Jqez0{/ji2L{dq6(0o<R0i;Q<qfH3!m0QY<NupVzX3Q%/7;4^xbyk$7Rv_VI5y@I&/;)B|Kk*yMFisU74jSpKO|5p*dE_7ArsmL<H=tUB_0eB#ep68|HV8z*4O9h;sS(d1KYz7{|68t%ljtz7To3@5ZD6p4KFhPD*ONE-|qeU5X(61*7`sk2tcd#^2Qh&q4YN!2Ifxs_4>`%;qpCD)(7|F$<vM#1R(bawf+G7)!O0G`Q{eO{o^MK;P!Yl4HxYG0}tUY9u*h^>cpB}6V$#N_0#t<0_r#y{1xt2;4Y#p`_udfK(_xV=L4LR4)nGy>DhNkL;0K{KOW8~jW@D)2GZ;11|8ND;kAoK(7Wju@d7&W5Y}Rp``_{D)Z9Pc/<5xM1p52@`q(8fMhg}G+wC^_0uUoWJqAP(H01x||AROt|IZx>un*LM4bS2+MB~@{2@g~<4f|aT`^Ntl+^hM$E*kDElNd5P`PMBA{P;<RBhCY__bAmS7l98O3gE8<3gI`*sq/Jy!vp/u8v4%u!S-e}4-4w$(+uWL4aY4b"
"_w>{Ov;3|wA1e(BBOn#&/p!pg68Kpa/|JmQ;^&KM{QU^j-1FM@-u3_qIPe1W{o(;-A<@0#>${{9{u1~w*9biFQWr<b5bEg{%=yYo3{D~S$pRK52-_DU;FNz_1Pk=$`wk*Q9=5p/{RiqC{PQ3Q=Hvk+&fgIO^9(HQD-H$L_D%cz3h>cL@!$#w7V--6;PQ4%(gzg!=I(r4LJt8=tV0nh{Q~g/->YUY*X/<k{sY>i01}uL1>}!T<<i+iCFtES4FtaUywBSq4KgYV&#d+&F$5kt>C<i/*>~9~)BO}aLuwrH3IW6wt-c<!tq$fd+OEks%mf7t0LTqGEXvFZH|PTb8R@+D1{o=AAmLbS89N2^Mc@25!T|0mCvFx65Y4(WMh+bW9<pBu7YGyJ)<UFLJLxnF-^CNo{vP1n72y!~{Xp(2Co2TL2NMFv8we)a=-x32%DmFu5AWMT820Y02EHKn{fo&#D%h)3G2#)r&qu`)3KYfPGZ^CHLEYL!=J1vi=QuzMofNJdQ#>8OyASlN;oZn%D$mgO8WSld6A#$jAtxH`@dCTZ1o6y678myQ8vF7N9jzG#>eh{41OO<$^cwyI7YkH=4c86sCgj8P6WR3mDnaKHAmjJ$9|ib37$5Y^$kyNd@*gBP{nY|2<QsBGLk~j^E&W6s9_y;!==i=XBh@VTBk2SQ|HkLh^7AkIBJAo5^K%o<^7#EASKU0)y`)1yQSa_Q{rw6h*80y79nmk<{WSjF|JLH)^YjKT=H!D&N%ipw-Vf^X+2{fLDHq`z{~/LT@GkJ@4L$4^0`B7x{3!Jg77x>xBhV7z@*oKEAn7M7=Ba~C6(GjQ-{TPZ8yUan>idUF=^Afb`}`69>J6z#/ORsj6yFW=^!U@~6(AJpG<D)2{T)lKK-vG)J}2ZN2ldtt82jBN0M!j6>=PkM85jp8C;X1@@EgncZXgoB$Ji4tCei%+*cSi/0^i@=<GiUL5A6CL!yRb$0T}k~EtdN%D*rq081yad7}w$Z/KKmU4an*+41Zm@q~fX};n9O~P&)$$_7Cs#*89W$W9jr2@ZHQN;-ZR5J~;}z>#=1AEd<@y5A@CY^ZWx5+5|b-@k}V/8s$XSFbTlh(7Y`7DfB)FG1C9{&+@n}+wdL=CfG^3^P>&H5j5AqLip(lGXD1Uza;JJ#o^^qBqbCMv@s3~1^_-*7#/2J5Cfv}^FP@*4+=c3<;7G`0P76`/6&iYImO!r*eG&4<i&zBwhvIx-Ct8ZNZvEy-5MPQo$l=W6wB!o_}((+oBP!1DBaph^g0~T01C-JTp8slqxlT(B-acQATnF(9R$A@@*bkExCIx+/d7)|!zxC/C>l_<QsWs0{@Dh/0PP$86-^^2*l)(UFfawg8xQa1^dVjB4jljIKgtyi2;/N28!qnj`r<dV7%1A^Azk}NLnHe*{s-~}P#znyx*|YDeSfv>4-yW^E!Ov/D;IFv$mRb$z$yXZITI%H4aY&s!U5Xm(Dz998L2##`;k~6BjecK3JVI;E7i*b5$iezQ5@t8_zn8$s|E4D<JW=W#sLWpx*`>f5GnoH*795(=IzNT79CC9;kBV;6e7GPH$Y$`)!fer4g9L1cJ9VVAPw;z`ZMPLHZAt-_x~2@HTBQAD%w7O#|Z<E8P6Qs4iY/GA/9YaJmC903cCXaIxg+!#>l!Jl_m%l{{OY|))x#|<LR1&&{PsO4%/3j5%D-B=GAFO90MrJ4qDat-5DR<540J`%}xWH>Zf!$F*_8QHt_MA+BrS$VJJ{o(jD3VvjZ_cmZcWq1S/^;+w%QJM+q)I*13W9-^UcrxD7ugv*W$`xyBwxx1#ARx7soM+!QG#F00HeEg6s(C(^~!vNKDEG^-sPI1ls<0^$1e8~w2=7$()Q2DbeSI!Wyn-RlVzwg_1C3z-fus{$^@*=XNXrqw3k=HOaXlM*QdE85aqo)o_x>B}u>2NUW28xkYd0PDZ<1;c~Nz!o0eyc^j_B@+n$8~4%R)A|;p74!}e0ulKP$@2g>{0TSzfkoyYsu%k&_c%PV"
"W9ka-_T=l{{|+AkGbRPx0o_O2/{PH9>$HR!=<OnK8}t7D;_{L~<}O7o9`^nc6DRc/`Pml$5ET*N*6_RNyF)zf8VW2&4E*CJ{S@/M6hikO3Em6jHXrHv#l6WMGwAu#PpAOx_A~qH;=V7JD$G5p{P*ZgBn2PW_V+/J+%q1@M)>/7G|&Vu!uUH3xW<z3#^%Hv1|BKhAm6IX^/5;34-f3__R-tmss0WG8yWfV@e&9gA4e_n8!6}F7CXk`3_tY|<OIry=-6mpGugoo1@P(2A0MXg@Hq+qNbfPeDh49z+4Tqw(Hk>`Eh7Tl1n~f7L}v<;^%&vc$nx1A4A%5S;^>t)+WB}wh#JQ0_X_Dc{om/uA0Z(4C-DIL`N-p<AUVwg<6_`3*6#+HjUhPK6BRD{66-jl^}bs;C;No^>C}N>_x*3b3I3}nt*z$7;{awO`Q`5I`{VTD3J2)>U</a6E9t@F7~t~2GTjg3{>l6$1_Hn#z$d#bNk+`V-7@38EYutl3+o~AGV~G2=;$hH_P3)P;AEmj_6Oq@Lk{3GCqKuQJO2#$rW^R-``gGLA4v8c_TLXM8SD--+brH*I}7LZ_ZQFx0<Vwbu;Xek8^6vLvI9Bjx=)@M/{Pr*+5_JC_Ph@zSQ6wpAo|!=C)(R47sc/E>;Fbo_K74u+4=+rCCkm>lRoI>j}r6l`}G3pP4me)@C^/p7W(@|KGP@_5&iTS/jz08@WE6y6~G7v<vdN9J}%`qEEx47<@IN72o~pEd|3GDy<N%u58Kbo&Dvq$`YQMHKR2/m<Hxc/2}LR/-EA-L=4U~F<q)ABf9FUm{qi6U7WU{nMI;=dA{z0}MghqE%aizf_~U&l#s~<7DhW#YydVH00zszK`StKR6~EN*`yav~SnV+m4%90t^aUEp#@-qM59A*vFw++{GCTk@1l8*YGX(Ap2prM&yHooW@#M!3|NS%qd<TUtC_Wq-4Lsi4PbT~C{t)o;0300yAvr`W^wj;2f7b<&uj`};85ztttm^(M01xU8ISktW`W^KG*3=5S<^8dc_7V0H01V{q4ICHS0P*VP`_ba=1Sbv;%+@#fJre{7sQ@xZ_U`B`4N3R$/`#tJCIH#MA@<q7`vKnp<w$68BPb9I/n^MtDEbuQBR;savJRHYF4*ir{|_&=)GL$R%})r*_yk-Y&jaPx8ma0IJMq<qB7rLyIv5V>A^}#}1QN6oI@2Hw{oMU52r3W~Md=os)%EJ|A1)I)*9k@oCCgh!HQGGo5dQhp_3q^L2LJO*6aE$l8N|InNfpc)_$~;E/Qq}J;J;V#`UeRH1S%T}/v5YEQnBmC@m8c(GWG@%0M7a=1m6WPGdtT38!+7h=u{6@`}_a!ZZaSs8Mi_)H~7tdFc%y80{kn}`S}e+_t7dI1;=_R@6`/!NI@)O{kh!L1QHey77P=j1NIAC2n-GN^qv6r>AFdN4I=RH/suHM`}`UB`T-#C$5SOA7&qku/3~;v2^Zh&;r<akCuZXfCJ!P0C=dZR9;bmI3@7CS@AWS6IL|@_2R{V_`U}e0>D-k6A{/9l{RiaZ`SvOP&KDdi8G%5#4EPZH_80Et2>!0/xYZ%w6YSIf4D12$I}rL8#yq;UG8C4u_#))YbqK))I2;U${pZj2L=Sus(BaGhB@_)0CFafB71b+O6b0@Q9_jJ/4cx*x@AXgc@y!;L_1_xE-!mH);Jb*2_RRCf@cH)I0`u-A_x<Ix|McGY/^x#p)Z/Q983NV=X7}_G@zK5MB>t2C67%`kEAQRoSSt^K@dxn)-ZjDo6OQ}e@<f3kATR^y^!g/=&=jE;@Dlm*LLK$$A@Ugc73cXbQ|}EL+XJ|^Ee_ZO3i2RIO&wI!N6gC56yxF{6%p_i{|N67Ld>n-FwV+9^7RJlJ2TrR1O3Rm>Hnsb*B|K!G_W5p{<dyIIV6A0H$9~L<iBx8#|*LRAn)@x_tfGA_7e6WEAs*Q3^@|$B/xe|73|MS5d8w`=k<yOZO<{d!vx>0B2*UUH~SnDV<Ed676{1(7A6;+AkO|I4HF^q"
"-Lw;^9R>/37R1vf4q2<M2=tvG^{exyDqkPS2EEk*&OG%3*bCTMJ^t>3<i@}GE6LOJ7|0hA8}9oH0TAoyE)Nw47!0-r8X5KS+VL6w<1Bni)DYkb{qyD{8s7v6^71S@>a<t}+4=sp3K#AX^cM2yyAJ;2(5D$5|KacF=D<ux|K0rv@(v<V7!&sr/t~uX1_B`n6yDYBf8*~c_|e$A+ypPVANkqiLlvtG82$Lt)5ZkZ`2FSz2(S(X4/%0671QDq_YDCF0t3wA0P^weLhBd)<kogC`1k)53oa7n{_i3R_3|U}AOacS*XH#I%>um(_3zvx1QYfW)/qlh=Z3wD4%g@J{2epuJu0>D5;Cgs-B}7c9V7lTFYoK@>+XkU!T}QS*(pB93p5zFxy%4F+6o}=HU$H=FedjVxE%koKraO{GZZc7&7%_%4ifRn>;eq*4;R@g0~-_l96y;<fd=Zw*YP3d=<^IVLNq``9MvgL</ZMT81lG8`^ytn7xw2*0L$xJ>&%_@2PEvdXb|o0@65*&_~);h+R6|jCL/wc{yYiz`pF0(;p|OE`!!Vrw/$xxckCAK_zu|X`5MUo-Q(a15hf53<rP9%3lH)g<NR(z3q}z23dvXZ*5R(>@(=N&8217x_!RTz9{U(3@n9nBHp=>O3LMtNIvMB*GD9Wb>gQxW7b*T66B--X=p2o25h}9Y93Ac$8YU70M(pY32O&N1GSCWaW+x%/{TG_o+ZOr*0`DV8zytRV`x*TNr{5T*4D$6Cap#ZZs|6SfMd{b;AIi*>Eez{_1|CrC`2X>8&mS`/FC8%)H4/7F!xrw|5r(4n(bG%;>g$kmA>dk4=g~w;*Xt4&3<lQ|#W*!Kz2WH(11(>i(%GET2n^if_6*ei{Jrxv;gmB`0wvn_VAbC5#vHu$N5j9;q}}o_2hgm<$A2KYNf-kQ`Q#$r{3B}t4%zS>USby8K0*S-G87u`Fv9vP>|JYl{^@5f0!rm31P8;q@c!EV`C0`h>G5(lLGvcP%HHxTu*3E8|0VS9CJZ4C^D0onBl8LpZ1dMICgJX~{/>F*0ns}k>=g1zA>^h0/QJy41smW`4hIjT(=T}30PD{o{s!9V;vZXTe-8l/ANm#CA`}aqJo^;ODfZs)0s/5}_y+hOK=ip!%GfOe-t_t-<;fc`<^OGG>cxXm^3Aa77QH7E3j*fhF#I0|-|6545CP-!zb@L>`${1V5A{(k9|g|vAT;vj`XmDm+T`)<7yAYI5!w;0+3F><1IPfs6v-Md4FT{y`5*+fzXjer{O1qr=+Rbu&HoEE1>Aa4#kCCv-t5x!AnpJ-6$b6=_s6{R^y${z>l}6k*b)HE3JVzfwiNu+4ej0Of9nb8=HrkvIPvJ@*Vba;`}FnN|4RSLKL+Rw`>2F1>h;h<031wp{2M9(6TBGi0gk)82jlb%pz-_j9Qz*+*B1Kg/WJ9=&F&Bg_}%M35eo>8HS5_6^(zc0`3MH`{OI{Z+X&_F5CRMf*vb/=0;b(88xjin=L=Rawj4tnALJJ8K)_4Z_2tt8`bM-=MH2TX=FC!B_TA$D{qqqiBTxnOD*F!q6ZSB+$W!g}0RA8+6$A|X<I_bs5D75+RQBumqtN2a{+S6KHoh~+s`Ugo`35%OM*Yj>(z58`^IT{^=OdYgB}^shCjJHy63YYH(7@gei5TE6w!0Ni6)F|$$o1sw>fbvW&9zAp_VFSUKo$}3>ozeB`St;j&D;Le{uT)Q_$vIx1o=0Y2Ef}F0|NgP-Z2P6!_)NZ2-Yy}4crSnECS=_0NjBu;NC}!3=W&+9>&N9IT!!}/o{{f`~m3&67RP;63$cw3|t8TMJMqS8m}!C-6f8z0Q|)L=/&8q-YdKiOf@DgCp2ozFCxV=s7~j@4/}=E8WYk2AEVg$FEi}/_7s(|J6s(05jGF&B^}_(/X33F6G9@|8VnN571myOJ23&|_rv1O(ir6=4h16V<rJiX=d_iQgWDnr9~;&oD5<uWtP2;7;R9{y4uKKh-}vD-Bv%8+E8E@#_6a-)6#`Ev0V_7!"
"88POY+wAG)(INvE`>cd56aG%i2tx5j5#!;M0umVN8qoO&78l_M*%vx6vHM5>1`$r;-xLVy7XX1SVl=<44dx%bBJ@!GX9>ah)$!H;84BbZn+Vi0ItLN`l^r+/Ct)8DUSY}y^9jNm_^1gGSN/OoWEbc$`bg6X>yS}51pwdj7XJA0Ejc9_EE-TNPu%Xd(IfT&@G|26/2!$k5Y-Iq`O>(zC{_aR^7z(GC<%i&B<F(^2j@TW@e9QzG2lG|`vC*#1RwGl_w)}S2_x|<;OMtJEZFqm*aO}i@EhCD{1fr$7vCWz/vet-2r2*l3D7y^CP^9K2lC%22lXXD2k=km>e{a/<-nOW8Uz)`Bl#f/9@*^`^!C)~1`^#9E%E5vNCvya4zRR/`O)_+<)mUJ1uDi5=j4}c;xj}RK<$Je;S`T8;_h4/*dgE$*5e%^$tU>L6AKUhX*&4*^4|W/2pu){u<4BuC;QC(/SKcj0o3O9-25Xj{`R-k+B-8byNlu#%J/Yn1r$W/7s|*_8wKqjEh7552=}iP/qdb>C14Emsmbsf(B1b#&t1CG`#I`O&jKXq<QZU9rm&146HEdX%K-vM`33R=B!3cc<QQv2{T1a9/_nsrKnU|3*fj$Y^GG}r|0W6QYxWEH7W+5s(g*4G;~ut8(fkVaOy@c)4IDQY8w&{J2@x/R5)8oV^&Q/#)e|21H/~624D9+5<1dF#0v7Ds*5J+J8XXb<72fWvBp(e6{>_UOMgu2Z6X4}CJpKmuQ5e;q&<2Bc7CcBA^t$~UJMbFR3br5&BEl0N)V@sh;`mu*v(*D57w#;Q^j-G)>b_K36`/uhcO~od+6L<>(El&mCf@}RHU()LJOtd%2M_u6-@+F36F)ekAMr<3COR4w-Nnex$C<LU1mYeitqt>//`Sl-GQ}VA(aio44)fCy5{eS|6&@%&93$cE@%_^@p478TAJ{<BHYptoS>SA0>jl4I83f$i_reDeBa{r<5>})7zy%8i0u0bAGbZKY3-;*HBmVOq;MIc}1QG}~!Tclu;tzl;{~{Ld=k8`sybcf>@!TrhEX()*1otYoBNHAH`{K!y%)kfk%f#ugBLm3a{vrb||141FIX=#x7%1S|BH{S(4%RO4*&HA*RSyCh@-MI;;+t$^1l#~E{RiYJ`0C=k|MeK&%;|I(_aNCF_X923{@T5<3dH=P1<QR66%+^l0@x4p8!H=;1L}X>@D&c$iRaw}4fiPN/>gu5WOY#V#MR/c>DR97@!Iz3;=)=$HN_DD-4pE{@-gBbPJs~Dz_<3iMT!`)9mrkEz4f2/5EK_3RYNAZ1Q4_usrqmI8fK#=DITh>8SDN+;nY)4!Wq=7sp8<1%GxXX=jN_K&c`L__VTe2#IN!-75OvMS>Mt4BJc||9v|}`0qph$RNUVA8#T}5#^m$k1=H*{ApqF/+cXj!-~w+C3F*w~M!*bb70b*HJp<JCBsuvG=c__2`#lKx3!>}D8Ta}h)$YPd*4D%64nY9@OF0Cn<j$0m(Nzvu^D/c;4CurA$LF~b9^A=l_%hxlz!L%>5)}I2wfhVw^%^A1LlDCvGxdSW22I{RlnU6u98b!)u+gU|BLhGo-2ieP<>hBc==eGZG1LI;;}o}Z4jt(B{8R<H<o;Ow^!E&QIXACA;jMLU8TA{)Ir9$QKjgfx;n09yQSi$^d=Y#<_!3S(I^{*d/R`9-60-fev293/8LAX46F4I*92d3x!WRDeZ4cil1m-9E@FU$K00`k7EZr5`=nr0O0uChI>968j`~Nh=y6^u3038X|7u6j7+}Qs@`!>WcP$v8Q*7ZUq@$y>H7al;*DjfaH)Ex3p/O0FN6MwtRJJhBb4e|/b1{d}fUM@*B@c7j(0=I0>IH{aB*60N*;<!LN|MNv08ub~I(Gc;MO$8MZGzT0V!TcuE6By>Y-pmX/A_B|xuJj3B{r<_y;|rNc8a%_^7S#kI;>aOI1Xv5yLlhkUIshFML-0k<zz@Ff1lkvD;L}/(0|D{z*5=vE`6n=N<K34BJ@G8j6yfHlD%L6w"
"27wl+Rv{1K9mx3iz!eSw4E$0Bz{}$OG3qJ@_2Vxq_zf*S*f-HZ7`+wo4D28c2%hmk4GiS~=*_Qy5)eND70l@u76bPz@&)mp0P6fZR1yror$4O;{{1Hk@$dKU3CIHP*cK)T(B/_a{oo1suI~zALiqI;!0sy9!w$DK$nxv^0@NeHB@`aZecc8Xz`h_I/wKUiJ=dqO96Q;y$oK=I=lQL/4i*{;_qq<EBxnsD(*h6S1t|R+E;oJyEw%UM4K!7p^F{{~E$F)k/T7tx%l^v490Rfp-dXnV8U)-kC;Ns-wIJWC`>OOM6*=>xAI!8UAr$Hf8G1eG{{aP#QQ03UGA_&l=<3~Q8Rm%H+%(S=t0fmk^HM;P_U-oM/U5apDPKb9tqPL>e=nmn`Wiv~IU73X8x/l|{^ut=<ifB&wgCwc+a=J/_VwA8-4fHl^W6a!s}tzpDKP<${M+c/@apgO-u=;IB=fNs+$%co9_WAS`ux~2&LG_H{MOA1_Ttd;*Am$r@b38^_xcyk{Rs~q=J#(%)ZjE1{0gA>G0GVe{RIK@As7c7A3+AoDaij5-U!;G`_@Z36T}4qB<23X5cXBg{Q(fyL<3;J5#ulU>=pu#Jr+p<;{kYf+6oR8EI0-h^a<DM-}MIOH6q;5H6^uWM*k}iASuVdISn<^O8OEG69niu^!E_){^Yp=$Q}Xl#!n=c{13*=7N`nF8sj3@3E(HMEE*pIAo&Z^!l&H;`xEvgB>uJ@^TizsEbkl$1oJ5^Cz=YsC*<JN3857rG|Affufr$!(+u|=$2UjYH|h@/$pzK%^8@S71nAh*4Sx+J<{&/&)JE3l%n}9/_6YbQ>D+yK;NNq6>DQ4S3-KG>=@>33%O3t92kj6x_#H*>F4DXVLjUma=/*#*HX1_bAO/PnQoAV/KMC$iDZ<i5AT1~R5ZMw=)kwon(DU/|7DPw)0<@e03mE>F_&DthDAn5A@(AKc4x0iH>-b)5{1E^p3rqt6IsEqbLgUo|1Mcb}0skfH81FsL!Su;%w)7&T{S+fs/`3P5{O`=!2j~g+1sTZ$F600Z2o%IKtY-lQ@EW`R!x#/R*6{@}/Jq*21s&>!;q#_lrUCmeDk9$tJ=a(r5#0zAGf*`I5EUgC@zUGR809770UHPqxGwYP<Obv@VIN-V+wwor90-3<7VqKS@c#km=fOQ$6hR2a%gNsvA}rDuA_Mb15aRa}-xJpf76Jf2F8&;d-t8X/5$dxP$1O>-2p}u={K691$`v1Oq!;9l-a@>G1n>nY$}|T0#Hcp{gVg|8<>vAn6BzBsRrCX@08Q4fPYT21#$enII`s1HCFLCS;q#;E2jk`e/sxV38NmhG5#Lke4IeM^CgZox@Nkgz>cMzZyd>/V4*3NhRwWFu^)T$p=k<gm0M6G4!{!+L^f=cC<7BF2BJ2I{_%7Ki>$RF<<P3v83&G|JIScXv@FNiL09pwRC-lGR@f6kz`v(5@-ZU!_Bje%T1q%A|^ea0&>hdFiB/NPoR<5q)Ioa$1`~mjx/0Y5m93bNK^AZFe1S+J!-qI8V{Wd1x3h5*a_zXKS0TT-M0UHh=HTM)l^#RKz@E8*JCoc<@>$p)V7CRCh3K#xME@b1Q/MVWr4iDD-3(XeSFb^fq_AvVi1^np*{Pz|J>h`Jx_aF)!^AQyB*%t8qC^R7f_xLFC9^l;0BoYe@<I`q5H{kvF|LfWL_8#Rm-8Kyh=JK3g<KTxW@+~1d7$*zv9s=d*@%tI;*o@Kf|J3dEtMLve<j-_+4el5n`zZ1n+0@zn/S3+zD9kDkBs=}y1_<`M`tlUq67=iC78)KO3G*ic@9_Z%2J8>K5iTt!vlIdJ{~pQQ`4iLrDH#;GwigQT1{/9}E8812>EDcW>d/|8Artx~`wY_&ISAlbLKEQ8$q(j#1}h*NGwmw+8tU&G/psBn_ZjgV7yTsG7y9}C{;kt17QPSY8z9iy00XZ4A{r432j}ks{oe0N;/wi~+#Uxg^WsDZ*5TD64frh4(gyw#AQdC67X<~i8U`5$`^pSH@-yq#"
"0t6r^m+$QV<ES@c9l!7}-Qf}8<MvY~`Rv*O=+CQ)<<1{g{yEz2FVo02cPJeL3i1iyJn!cADk%=%2Q%K}1^)s5@}(W(|7!8S4FNF9CFb-@5(^IB{}j^z_V>ab@AC;j8!q-B<j*~W_6FytBmE5v`x^1/-zN#_+TR}|AjkrxCMr1dU;M)T^cDc>$p}aZuanck{w)#O6&gf389nh77hkLu0SLyb1>bfC4g{z20UYcJK06=a04#wB^~=H4BmmqQ=dn!p0nY3)^&AMm!ZgqhGSx2Yza0cRB/e@i;K^Ka;|W$U7YpYP{>-8XFzwqG=&R#Y11k&/-uw&{&>pn}t&IOCz%2+N{!5hKq&o7=A`nK^sUGPHDk/yz/~Ve<Fa{VbG6=f)Y$PfuR091M_w(-wL<Day%rr!H#0}}`/<&95#L(I(z$Wb-4Imm&J0udo/=xk3zLYi+=^so&IXyKT_SKV758dHL0V(SH_O%nv*e${eGWItU<EM^&F*`/2K<en@6Mw}p(Y//`5AOg}1<}X@8#NLv2OJ6a%rBpk&mye@)D0yB&D9I~L9@jo{lq9>2fFR+V-CIv_4>%#>c5}<<_S&E*$xN+5a}Yq5a$)p5W)*68jk;CN$uP2R_fpa1QpNo(CNzIB-/b`CesVr%vsPx2lM$Jm-^;q6#fzXsx1K$QW6vD_VfMWS^CoU>$9L|-vJp01@MMD4;d=u6y4|=oaGkY>b*gF5&$v#1s&Y@{ogGP^yB{aMg9BQ=;0Q5Y2*Ln78v#454{!r{uCgz{q{`>3-T<o0}tl^@XY(&=(T29)#~spK<QOZGes)w&@|fo=GTu;=+JAf^uB1_6$ba^G02tW@z&Nq1q<D*-XGf#2PpVBIl5Wu2@NU2Hy0-3!4vfe_wxYg`{WTGECDy@<=/Sb&C&-bCP(n_/NZ>#_yp!2!_U;784(B|^vC)Q6(20|w$>ZV_stR&9`D%3sSw-u4)hL910)6%3;vuD8zK(m*Af-$INcA@4j2$QfhZaSK@ub071$OV_Z!0o3-a64tE}32@)!K&5)$j#>8nCR|L7C}(gNql%>8I3>wYkF0<wVZ9r_Us&Hd&A|0D+t%pC}j5$)kI=j*eZ4*%HWPW<D_{o)+*>90WZ^h5UiFAvDs8$%hw6G9U2P~i;T3RN<;2PVkrI&PvP$@(ntt{&sm>fVqr>gZxrFc$s(=klIr@Niu<GYcR#>)xd}&l%kD6#WYjyxH*~6W7gDAt(L!{pIiQ9u6iU$<~|^3/QC{$^!k`|GMh$8F6C9!SwtC3J|@~*v1wCe-r=5Qr1TH+1vN%1mW=4;/CeEEe!_n2kh|{7x+2Z$}j<q008m@JF4R4_2=i%AqVpvKLWb`CgvXD56}1AO3Bgq^WYZv^(r/;0{-v^A^r9}+$t$Cza1DME)o3m2R1VV8T0Aj{OvRwx+yB=4Y$@bAqwsU`U=(m%`qV(_Q%*70}~qnP0aZF;JUY0@crlQ4&5j2{qX|4`voJx;>/F+3bHN8sOAUPB>vDm+XXiaHWUDX0{_cLK;e!22^R;(75mQ&&cN!_5(ov(!ut|Q3IW=k`bfDn(b3cvA`R*(KO/XD=h}X4>lwa@2wy+sL<ooasrM!n_9XofQ{49e>/-9192WL6METp)=`%%44F$c6)guD&;@DqH@+8&FzGf@X=/wlONka+GL-#K+BM1xQJ{(2cOfDWM3&h6z4okN6&fh`&;GkTD90ku~9a}3N@EX`e$`I1wH!#Y(2R<0HfuG0RUE|HgEExOx@ctK<RT%5xY`e$VD%C0_@htSP/rII%5H#BC@PZ)g8u%k8_xkM+;;jy8;U/(r1rPh@4i)c1toiZzL=KMx_#Wv-_4=p-9RLs$L=3(Gy)NbF_ayxq{~+vI<EU{X2T#/-e<*tpLMPb/zY_BG^ZBj)8~NPh$GR%r4cgl!/zuE+DM8Tx*Z$t+2O=J};`EX&_aRa%{~Yf4`3msn^(P+w`v>m=|KM2o;K+7oAVkgvxe-VL2<D+73HCBN/|xRNC*05P=p#u=>FPisB<Z~t"
"Boy*d2`0><Df9ggw*ncq7EIIx_UP}cB2N||_$%tz+T+bM*#r3K7z$7K+*j%u{0u(h`&HHZ`rywcGZPpP;pdlG8=QwMN9PbC{|)F5>$;%cQ35wDA^{iZ7v%XFybk2`4@fu(DCY_LH5=8+EDaF=<>Nz2`WO@p+JXN9/{f0;{3{U0Pv-wOGZ5$MF%aqz<o1_4A}Rm;MAYN$/WqI4Jn|(L-Zj3=_w>fq3GXY~5VHAJ>D`_|>g/Jv^zFgr8YArW-7zHND-!1p`2{H!7w6s$^D**V_t@y_2=sL{H%Gw%4jBs{#o/6D_4p1w$rvmq2t6JP(j4px/P4p6+S~B~`L`Dt9tR662nIOl)#DTnUGDb_+(HWh+UmRlCF|Yv{|p@E_x;$y0r9^63jFN)4m=~5{`lbB=DnF${w=_d`TqOg3IZ146jKTZl}Q5cBKrIiC^(M|1KtEL6$0A5>*9q_$/u9Y6Z1pf2OZ@8>c5o;=O=%!4+`Go!V4Qt#JLR<=hC`w#Jc3Drxy$H@$N|W)&A7(RU7OF<8@y!+wi9r8TJ%PP7wDJ+bH+QVjJxd`xD78;ahQe3-$sw*dHU@5K!;b{T;c|Ix-R>%qtBX2ko;{{j=tb+3kw>>(f#j*vdc`Oj_L|D(>E/=i_r%lCtspA0YBm&;!=W7}PB@MF<~rLBZ1lOZWKpAkz`-0v#ImAb&s_;l`hn*ZvCn{~E{&C>wMlrO*4U=MzSSLaoDS6T2cAC/S2L07ne60JQ)S&IA0z843jnVf)hQ1j`!ry7wjm_7CkX`6TG-_8ITmvhwT%^Ylyb0W1XX(kU3K+riuG(;kEv=G3TN9Utt}77+&o<GeE)&jO(H3qlth0aheA{MY/32_^/b77Ya7>%^~R0tqz+9S!ojEmqI+)B*;T0r0vZ6B/cc)DiUW<iw*v-vZ+c;_#Fw_a^cR0n34&Ap!&V8sRJ>>9(9t_72krC>NX`)DlIM1}Q${E4wQcA37i;v(nW5r>Ax47J2~fq}}cILe3ZK^0T`R78#}5-rXckJ{2DR+6m~uNC*SQ7sl_rL@Ko)CG5uq#OEPW@)!MEIsO{u/Q06J0u2>>5KCw_<J)Cm_6pF/tHWm#JT}z^a3r;*5Voy;=+{u1YWN}L7d|62@6`nr3E#OBPTV/rD&1-q_*!MwK@j)fC(j}5&h;M465bk@YbGJ=<=`|_@HQIFuK~69;L$*B/Mx+t/sm}u(*^%s2qW72*|E;O%gwSX9roSq<urv5&kE|D$TD=/#x^9qAK5JuHO=o@;Ldh90Tt2pH7+t1uhWxBH|0n23RKYb1V2~!6_5$9sm%1`w=Ki(wjk~x@%wNK3XN6v>AQ9}qZQHp-!lae11b/cIR4j5;vG+if#c/Z^QPw@8R+Td+hriGIzkrpTEhulX6U`2`zfhMKpM8Y`/+Vfth4JOYGStyFZd1@8zsA|=fGWcTG6k;65VnAStrV0B=DP5FzpBT`ZxD9Al1h#*Yx-DTS5*c5IiT`Djr)V9Nr)i4F3i!Aq6ZC0pQCE7BkrZ6iYna<mN;9^>{-T9N8}Y65bCw+ujT#B;vjS@ahpluIokjH2i2vEuSUVM$z!}*xnxe/}Zz%3Od~_4ei@m5eT^@2N2u~2mj3s5Uf5A^(>UQCjkn*Bls2|4osjy0T2G/Dd`X(8}`/b(ar0#<nVPk3bAk~9w_$Y4F<D@(h~tD$^/uZ_Qug094-7T<(*(C1SDY37%b1n2;YH5Gs*z#d%rh0^)siuUlU2_HmxT6>&v~6<;OTbA=G{3)FDynIsG3M^|G_P_DC>`<J^L08`JzaX7BtP4gd@7;mBT59qI1(*7o!&bw2ho>KCMpC(dy9`vU0f3nw@H*}qIEBnVW;$d3D6J/5^WLA5CU(a25b`U&s|{Ok2EGp113%>aKM@F({P/T95ss;a!}GB6r6!!!{13)>EzublivSqAAS!N=>S>>AQv_JIR76BNlW8uA11{Te0^6%Pjj{{<kZz^Vhz()2;J{K@wB`TyG1_{S*dN;RVY-v`md7~vi>5BLl9`/O!R"
"rVQ=a^${o`^ba%X78Vlt3nU8@QQ#Ziswf^3J}%AG`se@-<kqeaO6@c*>mz+n-nIK3;QXZi!`j#JAs-;nGZ6&%<L8qs6eRxZ<rFt@0rBU`4Gl8#&FKL6>dcO7(FE_e6DB|Z;KHRa^aJO``WE5xNYO0h=%f`z81=^#=g5y(b->`+9reHN(i0iwG4YfC-sZ*3PwxuK`R&y^4Fd24@DnIGy+9r0^xWeK@$vQC!W|Cd>EE-7^9C8fHtHH3_ys2Z0`(mo1Mbb)3$_FEE#uyS8rjm(Br>`IGaV!X9{$AWZ&tXw1>$)E;TViO*&j;0RUiul8fOCx61Ce1FZ=h#r3pSGz4g@eoZA$^3&{~5-vQe8zYRRv_N45X`PCB4>fMWZ=k%^B@A4EU87un91T#Xx5lj%w)x!%u^zIrA>/sw&Gyfth7Prm*X%r^nvfJMGCGy-nG4UkR0r@!o7xc=HI`/zd<Goi%Qt}4W/}b#9`WycZ-24vj/Vt*^P%GUs3h)67_6zeb6bOOG!|Cb}mopp/Rvsbt@WJ<|1ncVe!5QJa&Iut06AB*S1l9NB;Y)dG8=J=Dw(}oI&Pn;F1gaVB<;^T)66ez&@b&x;86Ze8mh}km2t(@!AJY~M8!PhN$OXPlM-1Wf{>g{/6yWLOBL&-B1A7$;>Xm~q/SNM6rvv-L)z~Ex_~#hW2MHyCs{s@e{{rl{PV5Ba9xU<%$t1N1>i<w7-81$H)CBEH*B{k=4E5DF)dAb)-0(31Av_k{YZoZ;!2BQ9<FGX_(f{tx=iS*D>Evd*%=5Yox5(;*{{`&a6dUf;<;q<fBvoB4^7GsB67=f=8a6P=I0Y9pJ&X-4&iMTk79$MtpEe}I6(0T!8X6ZN_~hOm(iYSEnf}_|!s5vKD6lRa70)6O8VC#MEz;@F{ZKF$weSnn)X(@E@$}y$1t}Nk=iGggvJmI7G$aV=EhX4K@$Q<lDFg&3`~V3c0|5uw=hb$e%mdU9&KV5#=l6GwLNv%9OA8M_%n91k&CdVs{>rWR*pn&P*Y+1c;{t;T&lCCx>%(=!_|X@{7Z*w={Q^22F!c5nBl{r;7f%<bB/q729/zD;0~7cT2J;D>+9Y1xFA*Om4(2*27b6A<9~k<Zf$H4jyyY#(+{#c1oz4gLJA~u-HYF+S#M=AIOW=(QBMhsyLFynr^vBT<@SFz=0mtfA@>jbx+Y^-S;`XDAlj#-!/7J5d{>{9^3HL0_-W~;j4N>/A3+S;d{p-4}75U`M@D/MmBuoSW^T7-!5-04>1q!4JOG^m5O%prr9~mj+M|0/BO=*eW_TvrU^6><FE#=l8t_}V)0SwdSvAqbo>g6y;<i3@Gy4lo`Ez%VmBk;|^0_r*3_!urIXSwm^5z}+q+brke4&@I7{PG42I|%Rd/=r*L|LHlr(CP&*UAg%G>7/5T0VV|t80hNJ6gKDf>-eZ#9S`**<Ku52^y<3P3)lJtAJP/Y*d0X}6gL;h2pQ>-<nDh<2oM}Q2Knaj4J6>x^zu9d2/L45`VOe!=*u*J=gene|EA~xCV%Ar55q/+9>RhdKm-ac9Tz;m+BW_Z2^sv~0R;u@@B/V@Bk$/_I{+cT>g{hn1Y;(X;KWjo<OW>ywE!WZ+wSG~^bipn%NNJ*^5qT+>eO^>/LzLf&Ibk_8Wr8<CJ-J4_4^{(|IqKs;Q6L&1QjCt@Eyh-`dI%N2nEdE-01fAApzn7`w9Z{Aok%JSOE4A/SJ=I_V<LE%O4W==M!*P4G1p/w%r{b6%z&U7WLvKDcB47`421gB>#0H591Ft6MrlU63kZX^3*z2BLTt^3mCiGJnj$#3&8UH{Vx#(@6Sir+sFyw5bO0xM(P{53/QDKH0#>273(1IN9g>B*!A<TO9lq#A`Qnc@zhNC;hmJ0N6PguRn6H9;pi8dLm%@8_}d)_)CdEAEDUT9%+L>d-Usx>G}IH~@+PerAm`XR=F*Q-8}2A73;2LC2_N;u{v)a8xiIKF5cI$ULenJ5%L(TJ_X/St&j2|>9qKZ<{^Jwi73lIK&EDcHAm/ir"
"/7{uT#0mEG5BT2^;_`cNEA|5(0Q@Eew)ySZ94P+J<=Ylr7WKe6W&g_BI}<163d{Wk8s7Q@zWeFm-u;}!*eC`E2lERD`Qh&T@a7cn==a@i3KD_n05bgm5bN9q%-/SS5EUvk_XpeEuLvFJ%N6rY@Fdnf&l2%>67=y<GZoMPx)AUZDN/K6TOzi(5!%k*0ubX99q/DA7+L-G+z0{c^ZVeh+W_PH6#>PRASvhRAqX@>O)U-O4)4=}*AW)*{=~OE8|dzI<O!Hp&K2+~4!IZo>djv/^!>}My9WEEB)r(/C=sm(-zPuY>Ee7$Aph~!D&ueU3m`Ad6VVYz02U_MjTXxz%NG*@8T/x5+w|lC^ajw+)~Xcp>5g|^2ofI-<n($t;3H#RUsCNQIWqY5@gMC9ClV1I3bM&c1}Fg73Jd`M/<Y0J57!vz*WnEc=IT*C@c{>u`0GX;`YZ&lasRW#-RQd!PVDnT{81}81q3KDBMu`(CAj3TLX8arDLFd9HAg)683!f^x(MkI*xBQ9<_4`eq3`C{HO@N<MZF~Q+Wng-tp&sy_4P0azUU_z@eTs~{~GrA7X|bg4+`5WxZm{GM@ReH%;<=0FaUA&-Q(Tp9slDIGxs+A2IBh_<q1|{G$b_Q02<4g8`#+%GW+ig2HzMm0ml0U1o}Jy*9z_n#qk^x2Ks+VHRnpzF4*q%ne-Uw=ps`>{w3}YEA!h$QpwRn|HAs;2O8xY0I>hB^f22575E;wGT{R09`p4HHX+*q2;0XE2O$_m)b0Y}5-Ioy`1b`DD<Nsk_1WV9EB){l%H$Oj8x!&}{S56%Nb^j/2o|qB4ig2/uK@8BF!>YOGs^_-{|DCxIP<{>{S6TB6yEM02qPEa6Dkr4y)f0l`wjdP>gz&q65tid`|Jt(>ByN*FWo%q)AsiZ=j>ZJ9t0hKG1(yVDETWD>%ob4_6Y3}3_-=-67v5f2i>l+EZqj+15fAg1f2*T4f)vm*)a;O@X-zZ(h}>S{RSl7=>8#M`_wey;;`~0>c@E!Bf<&n2gdNx>cn_I1@s*G@)Q/+utxCs7a8LQL-P^K>q@F@7WXCj=&g&+/q5pi3Pv#e%LBIW5b3lT8YBLy<{fN1IR@-2E&4g*3<}cPGTa=S`3KPG5#YHn#60H}><e6$|MOoawY&)eBOMhD/=z+eE$7`($+9BY2HFP/_Vol1BLmy@#ozn|3)mkt;ihK;$N!rD69+LKA1i|N3@RNJ^cVNk@-`X{67L$=!WnHOl>V*~BP}-79~L$U)D8I/_vO3i&g!@o!3!7y6UYeT%FV+W2=~WDwdKa+GLaJh!xrQd2Fd^76DHwG80!5Tf9DP9ywx5Fs|6A_%FOwCOISSY#VwWWA_CzZ`tan`LMQp)ybRk0=Eu@P*ZSBN@gW<o6C<jz0srf+7zfhquwtmwFc0YR7c$isNFev>PUM^PIujk#KmYl=4+rq$<n(fM{va3zCGH9w2-`B=7U~N>#UkwRlPm@K*P_V*4m{Ns6$2%@5eoj^QR4995GnZy6($tdUh&@V1ux/<0o69#-2f5&;0J)>w$k1q#|/1IP2=tC7r{r{84qOYzy&<1F2=s/8YJ|w3J(>a@C&*Y-K<~XLH89K4$ATKzS9<c+e*{QDG^M!4-67E7xOqV;v2_p+)x|$it_Wb62iD5mi/vC04*aF>!oM0C+{tl@z41Q/NkyAL(t1MC^-`by$UDE^$`m6zYPZvv+wft*z@e%{;kI9vR3Xm00ANn0XOR`e+K0l-uvXe_A2R6(/VMv>HLl$1P$<(*i_a1D)#B@>+G/u2g%Rw_9fv8^7j>eH3b&y0{7>SBH8un4dUSp<PmWG0SyKH4Jj`f/}!r9/VL%K`vL{+=BAWLDl{wg2H6;j_3Sh5ITac#_zd^e=hL8Df#ml5KHmZaHVP8p04gga1v=<=1L)|$Eeinb/N$4+6#(V&5bpv96CCdP0`2VjIS>}n-|+a^=HFT)/_4K{+&JtI`2#rl+uRQ95s<{T@CDuW;sS&|>$rb17VgaKGYJFC0RAo+_eAW+"
";mUSjEF/+I^p>ynz04yD9Vns}@bQY{3N{E67B&2VB@p#&$_^q0E+HB8^aSWLEJ*e)/6K3d1p)sZ`yJWg0wxM()C|q)=_7n/;MQnc|K7&}4k{2Z1KSrFD($`M=e=>P+tli`A};yn2nZ7*2RS0}$^;qs82s<i4<x!N_7pAK*y/*41^YLA4H^H>+8E_dN3/$d=iU~P`X)`>_D=<3aP8pt_2e2iy$RdyLdW^T0s$%y4;YRyF#0~;1>u(bz&Hj``R(Vs{=&dG2JQp#9Ln{-`v&=5*Xrx~1`r4L{~8-h=/QoXR=&6y<qAt%8N~>S/Uek(((mpA4Co5*<ui_D6&=CE1STy2_A=DgIychn*83XExa-F60t+PHpzZ4)=gVDDsrxSt=l+y$FTL3_@8Adq2qOIGPw+C}0Mr9xxB;H81oHhp4y-KB8Rhx|-}VT}{OuJ4Gv*rD*7^b}^anup1>TD!=e$Imyd@a%|4jVyHw^9+&koA|)72}v+Tp#@UL6tg76{`J7uCJ~AUqoM8Rs;2#j^|R=`Mz59QyXs5lQ$D/~MxA9r^wj>jt+TA58xi_4gd8`v3d(_R-<IA^g%478KmG$KJ^M@%GW~!XOO*+#l&d8~+d#1`ZM384EkK7Yr`o@&^4t5dumW;3zwJ0pdRN_6_&#0sQ6T0q^An-VyTsfg9fR1q<b-{Vt*@!sif0Fbde{90cbp1_UAY67l!=1`FXI74ky^(>3qU;qP8S1T+RUv(30J#mS!3g{mjAfiCDe`qVYl^eo-meo6`2{mKE~Gaaq*<_6fJH=B7F`b6`jZ7BaR2tOAZygE1#<nV-96$ClD+YlO797MRoE(B{(ASN0a7v#C62Iv8lAt2Q(Nd2Gu+uQ>ZG/OXdMic57Hv!21u+AU(3@Ixc{zB&kW1nph87UvEFD4Z+51d8<1mI5F2=vjrSyB@<57tEmsu>Elq2{nwOGcR6ydzNHOb+B6bK4&*@t_VO{QSo6%{#f_Cm$&FC^QWB$FsNS^Gg%0!Lbe|An*i%0t}|{4Idf*GyUfD-WU>^0rwsP3+`Lr`%a-2{Ms%=9Tg7n1(UJm@5K@spAbXZ$;938mg*tU;;<P=$FcfZ(ni2NH`V>w4Eenoy7KJ#*WUXOA-Ne;7j+Xf{i7`R9QpJ+IrtHj=-{;FJwo)o3DU^Xz7iSaK;e_)%c|!loF+X`%ppn5=fp4(%&P|+/QHhn*A~1w@NV2cO/alN03PHH>C$y#_x$1/`VTAq59#==^z%j|`~oQK2o4D$_Y4W(ANMcw9qb4L5f9zeJp|_g9o)^|>-I3tusZ4=4fiSs-0L973mYF!{}}`A+!q-}4fZ}8HIW#;+OpT=2KNOH<+PNH<j/F/{uS&cAkowH*%R*){iH@3C{8EI7AD/QJp%6BMgZyLQ2qw~8$}5MC/<u4CGqP0=|z/1%K{QA7(2Y&BP/3~82cV0-tz4Q82Fhi6XNPL/PN8zJs1}I0^;SEBGxE7$/K;-{tX!nE7}9F;KF%y{Uaaj`t0@`BO2omGX3)C*XrO1>e`Z67bF4((+=g)^&Ioo-yRzn<NdU76&L/-GW!4(02JE;<P;>@1WfA6fBX//3*iqK;_z-eqAn`h;Kg>`1Q*/9`70~-1^PDrH~i!F3/@*a(FOVo)E^Tb^Wy=pArb{1)Bq9J/~ex3B<H^KCHeao<lx9D3lGcf)c@K5A}Hzb&@J-J8v6_TA__tB{~;jiMAh!)/=G((|KRdDKjY/Y+VI908}kG#_&D>&)DGY)>fn8C(#{g_=K!BE/_(FH3sn3M&*C#JAQU6gn+gFh8y6xU7b6q=FviK=;sb&!0|May/4Kp%S>=_=FbSjxy+z=&;TLiX9SsZcK//D>AW8fF*}LD*F$dgA<^+UV(ES4S!S+rl(XD^i@I&|jLm2w}3/zu35$n(x/l%6*2;q-89Sa@W;O(YQ%NnuH(=*5U1<uq5F%tdj^CG_jN(l1-7R=Dd*(*v2NGU*^v|/a7@#fnj5B3Nc_Uhuhx47o+H{eDd``av{An)Tr^)Kq+>a9mb"
">Lqzl79$S!>am(X<p#i)2!ARw!xcWpJH!|a5~UsT)8y7L#Oy2u+5G}w`VJBh2<Cedyt>7(^e/O8_{SUr5M<1r&q>;u/@6kM5d+ZpJhR^FOcv|>6Wavn{>_+GEBq`*#}n<zJoCHW5ER&4_tP%~)dTqf_14!eI>@X`s{NfT66K4}3n~277CSD(f/Zc;(B#d}EGhfV8u9+@93mb27#5r5Jrg4YSPB*f-x9O`Gy&{3E(1m2`zg`_-Q5-RB=@cI-P7CtA>_sq0TMFF@a{>*+43I-7a`<jf!(k5peP&>2/)F*1KQRZ-wePifz/pS==*>&8f6mw;^d7$^8eQVJT)=SFAvV7FiYNC;m4kOIrR+>S=~7cPWMnD0woa5%t8$U=8#<SKKks((+vJv3g!sh&=mb2ar`y~GCbc7=>Zox%e}z#`$p/Y3;jlEH_6<NALknA*c;KpIS=UP0ryoQtO5`78Wi&==qiUl%uwny`ZEOh{@uXZ=GTu=)kzQq70J!oF2m*01MLPjGRC+B)j|jIR|4K3K-%xiEKvo;{_X_x5D5140{PtPT6gc!@xkN#!4)7C9t8^C{sQnGpgGsY7Zvyv9mp6/5h3pq3P9Zg9|N{7AK-zvE-d<_qy7L*0wg1e`0MT(D&qCQ1S/vX#P=K3=Du_b1bZ={H}5h0Ir9u16Fv=)*Ywoz>9}u(924cp^8on@(&+~(6#FcJE-D|sO9nw5@CP2hLgnxn9j+6-bRI$e+4LU~1J*Pr=(l)gwY%P~Iv4UV1^XWtMfdX(@&x@}+4cq+0`nKi`1kJk<-bNVu^aXT6e0`_K7-!g8W#ot_awT^%c/9m4I~KH0X5S8y73>m{owlhCF9-^wNCR-ASN2_A=Jt3%ia7$J@y1W_{RhM5g@t;3kfm9Lgw>>^d%w8;_YxR0N_j|>&j1V-Ua9`{>)(ZHeBD|D(lSq<oG&O%^1H5F0J@03K$(MJxDw55G*ho^57QP;>DehD%$b&*Awp)8POE8#S/e#=IC@*v{)b)1mFoI-Q>=c+V=$D(Jk!rDeUtv4m|$xE>6c5;m3qq!70Hj6z;/m!ucH0E+ttj#pFK>q3jDtZ|d>T/2Prv5#$~v5$7b)_c0VH9VGq@)Cvjjvu&pG=IM3%8#o~VV<e=>;{K8(qzqQn58B<B5kEB!1wIE/7VHCA0stY_vj*H8Kvgr%(GJ}Hl}N%LP5se1=n#9(0|coQ75769{@~0g-qhJ2C;O8gC#ItL3-9i_&cpWi^fLuitr08{sTdCvP5UF*^dl%0=#P~x-v8zY|3T&1DlYQuBK!aLt@Tm!/_lS84krr@C>Y1IF*-Fcqx&j22|3Fj7C`kQm#{JxX9x59C$ZcC1p_Ma*JB6S&;*_Il%zkwpa;|5Eh4T6*ahFX+wa%`5f$R%_AC<1%@5S)&>IF#0{|Gb=-0p(7wT{A`|mR2sroh9AoET24hz/cH0n%1+E3yfAu#P8^VQ1C^2ELmE)5WW-4O`;3-)FA01G@eBmEo@$@HG><lUKX+T1rGNyGi;&gCEN#l*f4ECDn)$0{4#2-r!Y;3`TmC>MA-ZvB>s)n*1k2M40^K-cN-`WqT1P9NnWG!+!K8$0yj@b)LuAHEpl79vD{GUeVMxdiyq#Js2<E!8)<+9=b^/s)h1|IiHB*zbWPFWlb$(&Q@1oc/Ve6~PS_GG#6z/1P<t(GdYJ^Xuxd3F!ma>ntHu>*Reh1>CVE{5ACd^z/3J2kG|$>f>>@-ALOD0~j0W`zP}J/33P(9rzIu@hAlACDRX0B`ggt``HTnA7T9Z`@aC|AN~5wE-Df}5A^FX6gBT3=mb7p/^X>O6chdUzYQiA69>NA5E~-#&K(a4bsx+cH@PUX73Lr60rA|J3j)g*0|Nx~x(47K;j&~>>HT~~;Q3D&9Z>6=zbQ)|2@tXk{Q=bAIs_L93kKT}OYjfb7XHAy6d3/TG)crP!3k*{CguShDgihL+7u1;>;ex)+Y~@K;SYo%y2r<u#2n!JAYs!69{~st7T**!5r4%B_TjJ&6Z|1y1qd;<"
"3jYuw0Tc|wV+axHINA<zEfT<>_u&2K(k0#+6UDRSCio3j=IDYJARiLn/2+igJMirF/q>r#MbYs&4GHNv3kV7f<JOj09a1yGGbRfZEATxbX68rD7T*B|5&Q^V{1^;*+WPhW%Lw@^Gwd;m>I$$Ia`7%M3G@>z5akaL&Aa}|L`x;6AHCB8`U*n>6H6K42gmE#DCH_c*UcFN2@DM_;pTRN{m1>B)B+3p-rV~V3D3m;w&*bG;>{R2`_sr91{cxY>hy%y+v)%dBm51%&{W$B3M^#>A_AXZHrfvyx<-*I+}Gz14cYeM2Nx(=G9U%(@znPe^clKAFC6RP;}DKr5!V0{01)~x`T;q(*!O;k4CxXV*y1nl4;h#5>&Q>X{Mz{WMB)F||K<OaWz_up9ta7n-3jnyryMW>8};eQ_tM>@+Vvnr>@kW&{}UP_G$j#Q^qK|g^X~d0!`u)P-o^C`>DP6P+T`CL@BGWRf!PG&0n0QAAV}CM>km^I<kXwzF7x#LC;^%EF(C{e2<p5J@bTjP9tc1@/1=cQ/SJpD`t<0)+X(j%-x&nd=JfwP6zJt$0tD0d69p|Tt{ePA(i*DE/RHmN)a@f47ts3QG!RMgIPmrfH2)Ogx+0$E4I|(9A{6->0rvyL2;{f){(s!`_skaq>F-NcNZyPhirfSI{t@l}6ax1Q^WOmbhaB`A^8X#-%o+{~8rwO<_S5$%pe7+<80PyY;k/dJLi!vk3EvUi{p9fu6c/lC7ThuSB<8=a@(sWh!v_2M2>7Pm{qglA`T+#T9Qr<@%+~EU_W/P&`S2Z^IUEZ80Se*`MGW2=MiA<@8144&^7Gx%5jO1j)5ymVHyI)m5Cj+D!TuRBFB<00FHk}M2jd(T^AP_D;QnYu{0zD$;OC|`9sdJ4+%4Dz@e>cCJ{|iC=@NGg6(~V}0__p#E+7Eh-2BD(J465M8w<y(F*fZGOAE=c0P++R6JHcB532hs+7Au|^$Rfi8Oirk@;s131qu`;E)D|a9YGiH3-GAXLhS$f9O0n=903dN<Meq^H2Dem+289L`12YI_xT9xDpUZz3g_wx>CtH|>FQZ$>iqi%5Ew<s_{jb!5eE_B>fwY_P3|%S{tE#I+`CTp8!!S3=D&!2>C!qb0TUo7@8|FE(E2&-{^s)^`sdcpy9ez7)E5j{8QB{g3<jVb/8EP@T*mw%&/l3g6Tk2+{r&t1H}kF#%Rkc8>$-bc-vS5G8x0;YIPm)c{~_5K2OZ)Q4GYlg_!8{d_7nOAKjO_K^V$r>C;)/&_~HB<4F>LU_5=&Y>F9KM{Vc<!981#3^2YJP^DWi|7~tjj*9!jy>H3qMe/qDC5$x}-@9F~x3F;5wF(bqx>*G~M5IoKX3+V^*9q`Ha5hn*78z4Qf($f(10rVf=*9sIm^!dTF>du9x69W+H^C0gCv;cKG3FqQY&F2f;5cuLL_TB08=FC<K4`4hmIOQwc^$Gs;Ha6Je4hPuw{1DOt-uVA6_*)zQS~CM93isgeT_h0R@a6f|ECc1|/Mg1t7VR9y<<|^Y747-k$Q2vxGjmDF/qA<v7!~`U>++I5^2`#h=l8jF4(0YCwFRT__arwK2^H1!u/scU6v#jW0tEQ#!Qt@_$aM`n`OOB@_vI7~`vqn3z!)=%85kho_$w6P*Y4z6>Wh~q*bdqp8yfBe`2_DZ/t2Ag!Wr/Z*ZBf4%+BU3CV%nPI>WpV^ELDHS|t50;R;(K5e0+*F7dS`R7~;H<l=7%=F479brQz($iW<;2JRx)^AE-_z5xFw%<HS=_8kWNE8zv/3NsPO=j(1!G2uZT{PF>|9>jf/C_4tb=hUKL`z^slD-h2m&L}JQ)vf3O{s;iL5C8%M>dt8}02t{H1(5yZ2QuUA;`D$-0yPO3GS%()yZ)jU;Rt&N;{AhN5(q5=`xZOb0@U^A-s{gW2`Dto6(unF^z9M`5fkJ8>gJ*=8V3#x9SH~=_~xer69OFG+oa&#`286E2+z|s_y7J9^A`W^`s>^28VTbyDP9x(/1>4w9swQa12X&QJ+tce"
"`VjMD_75H<F8-U*!vrRnC|%nQ4cGYE9U|5*@CdmDtKPKk^(Os08tGZ$1|4A+&@nIa8Q>f8oD{YEMoa<42f--)C>($=aMCow^fyHJ>erDU>KfNI2LurE@s}M1<GM0>rw-8>BiFp)O~U0E^Y{Y%0@xfP>Hnmt6@ecz3ESlwx*h%jH_!dV/|;S6;{47i+SlvOQVl5j=/k6iJm(ZC0V(B0y#fOu&D/0^`nNsf8S23==iPC7(h>r&_~pm{`Pwo0tROXA4g`!ENEQJ1{0aIj{|VaVFdBaq;(d)~Cqo(*7bOn{);DS>%q{va^z*5`|N7yqMK7}2/^#7I|Kh~nc@xwx{MpOZ/oapV4kFV(0p~2k_!1=C5)a+&3v>Ip>H~L=HRC27#R~}~Z89F=u)pmF{5R_FAOQy7AmZ`TOf3`#{1!JT-udL!vG4`}<~m(%+9@l%kGtv*I=r7UV)#YU8rRgt4(_c9TDv8@<l2Fp@B;44+{>Hk0P+(0/`$jr^%LLk0^aBR9p=2s0W<5u1`Qq6_{|Fh`}g(*Atwjf@%!c$<Kbsn3IPQ2MeG=P1SstX+b}B>7Sw>eH1_od{RAcP{k-hw59<%C{s9vb<;gB4#NYq;13mW${L&CU`0xVK{4v`g3L^=p^zA+S3ndQ;^z_{n#}gCR65;yW3<A3rE<d&&^V0mt7ZwTlDE;oH%=vjb@)rFT_7Vf_8x<;1=ht{u0`Ug;GyypF@)R8h(IDgS^E2rRy`tg!GCL6%%=EGK@zdTa>Fbk1|Mc+m5Elj^uI||DUhmBy4bBig=jJbPH7D`rL;<76Az;w^/}z!q7U|hR-r(re^DYTve<H3L3OVBx^8^bazRI%L0ov2{*T)VI1nET~-2n~b)*R{YD7w1g+zvba^XCETH%T)U>=f%e=+&@UAQDRS@Dvyi9Pl#>2G$>%B<x)i<n*hW6AJO}{`wRb_!JHe;Q3!j*GRzP7x})sH5dpD^DPF~-2k8y7q|s&)EEcv!27M/<s4uH_!njR)<U-E1E}#dDcH-^9rrgfJRtG<9VaIF/p)2@^|9bH4-dZ);rvI2Ah6)=)h^5O5d1I#*hT_K3=!HZB)vBvEvd<hzybI6+C2<t+YjXkCJ+lg8W8sn>j+~s_|(Wz6%8iy0VBrKCmbL/E86Zwe*=q_^B$fg2Mqb_^VJ#=0HzJ-E-DZ5^6==WFd7i`@h<kLJJUbt0mwxTNAM9z@#E$+>(FsKLD@v|5*`1-!Q$WiCl|5;78B13B@Yr33EkfV+vyDCBJC(83NRJ*)Ah=*3oA1+nLzUw-1quQ{Rb_|Lg(b{{2&F@ED;N_5%q>t>x5-h91ZNvAPwH5@p1_u5E&#F5HiKGITfnM7Ww4XT/K<_{r7TzeHsqj)gZP6s^S~t5V8|8_Tmj(=C^c2xzYXbCdl&}Llv{=>&c#x|K_Hm1)m4Z*}uaf1S%!#4G{eKHQ)jE7bH#A4d@o8EBWpnA|=YM{v{IU/0_`b/TS~+!`adP3kUBD^W6{Cf#(x6@Zj|^9u`yv_b{=h3@H2h4JGyY>fl&J1=*Gl<jh(*6W135^YaPW6#et!MFau}7AiCX1`OrKMGw&a|KjNW4IVS!&(aVi4h{qj7}xjxs~+>5>%z8AHvSny*$@K!JK*T>SrP{VKpfTuGC$-D1S|pZ@cuU|B=Knp/Vup26&vs|CoBZr3imVx5e4$=`po_y+0+L2i{<mdwDq8<qxFCN/@$cFM<}ys@$Cx@480c!@>/U)>-oVt2$u<_)%ha$AXOd!L$UzQ0^kJLR/$*y{K+5P(=S/<3K;3oGvLI}F8820;^NtO^EuZz/Tr1)/4kXw8T/V/#veEr!#e*SyvA<E1>CRr/|UG;IN|N|)wuo|A_*rMM(XGLx)2RE@)G|T3o0}XD+=hoBO>3F&LJ7r-QaDTp0F9;A>(vH|NSrGE(+cN9^vvlF4XJDDgNdd9{b;lO3hXTAsN~fE(I+m6xQYeH1Y5v0VH(d*Q@OlB@oss5)L5vK;x^+(aORu3F8GD1nfrH9O@1Q-MR+o6tN^i"
"=-q)~3/|sp6Z/;U@cJV3>(/>v|I/iN7r5dC2je3D1LP$6BM%G_5)tF_-PIBgCiMke>gAYl<Ix=3(b>YW5B!1X5d8!t#Rwu49OKRK)#UWy|LPqW/t1&b^5/Pu4-whl+YT_~(FeWc/1cEh+A_o1Rs!-8+1l1xE(r7_10y%t)<C@*66+883nBY3>+zvGCowZT;pK3Z5hCajFdY&h@AdTC|JlkM0LmB|B=+F^PYx/%)A|v/@cjrP0w6ij>*I5K4FKT*7&rhM9OXO+7x(S+023M<@#P9T1tR_Q64N8^-7)(S^b7eB+y>9-0r&3x#ShrY;AKh|;TvyC$Q;nW1Njcm{{Jfc4/Kye5Fs!c5zplI0}ks%3>BCb*fc@h-}AH<FAEDNvF;P%^daBx&p6<z<-Uerx!v;3^5hflLLeSC0@hEr;q50}@8sguCIcrUvgy7BzwN{Q`32hk1OHDbFfrlk6YK^56A|Cr>b{mx`nZ<0/WhgaNGTKftMKjWMA/Ax2nz<P9vV*A6CUxvCDGl!_vyyn-W=MJFySQJ^6UrWI{nnm$qeS~3h)XeHpWU33it*4MFS)T77F/+5(3(=^gGZ;8sg&H^z;nL8te26VKW^0{4nPI;RA/d@Cg^te/DrrDfkcy69(iz|IPa+KnwElDgVSOOe(qm<mN/#YGxAIs44F!BLfUA^VRFtAw3N6E71G&HOv0H*-jh@2H`T@%QVd+2ik!p8}=pS_38UP/QcfQIPnqc0rM6pyyG($@9QvKLFh-;7vKd$%kLl>{xSpW3LUcd4jQ~j4EVD@>CVJ&/t|=c`^ez`=@I{3Ech4PH4/JSPY~h_{>+`(@b)V48tm=N$&}sf7c%w-6T%$mzx}nk7}WLfycGW}-pu|9_}$$<_Wb8@%Eb%|{P`6XIqBoo0tXKK_V$4/>e^!^2^t^g`whhQEe`M-3J)//An>rJ9uWc8{TKHF1o-U*`0Mlm_}C7)EEL}l11JvF;L33t`w}Pm3/g{NC*T14>&SdD0xrS=Ap`2+#M8;K^d%7A;s%aT1R3!3_~8vC1R)p|0sRLABMk!<2ml=J&*{t%1^eY3!vX{*2LlD;4dMeI6WJvI86N%T(gXYV^X2/+9S0ER`t2kc@gN2oDIgmwD+f=W!SUki{VDX}lG+bv79Q;1;EnzF;P+XC`O6E31U%#o/vyvN@%5ZWF+&By2KnLr1q=+8BO@rn>gm*432nR-)%xK7B_a(2`xORJ(arMT92c_=%H!S!!4c3Dgy+o&NE8|U2qDG68#7-j/XEqUFj@q<2rBv@Ai&VgDKISo3h!D//sYx&mi6@L-57R%3;40@6!R+))dDW*9WfUG;F>%W>exD104x~#$t@T03=EX@Dd^VALjM6NH!bhXHvljS=P`jt54SQa*%<<p%Euf8tMd}x1{K@`_xsER2Lr<Q&*/hk`31x!BLd|D0RH78KKAUq3M=l=DEPM-(JKo8`UcG|4/(7;2M7u&S5wp<75w`(9>lRpnw-Jy=hSO3@4Fi0/S@$S*&sdi0}R3~AMo|a!x#4++}imm8-E2T7a|M>{q`#tD^5f+EC3NQ=AylM3m5@IVguFd0v#zc^8*nV65;5;0sIeRQvx0PgA5>^^CI8|7vL)^_W<t30rLaU=&qPm-s>@{5(4HY@9}}/!Po~M;ooUI<S|q=>jHXY9wQPm{tD+0UKsNO<NA(H>(-r5IJ)p2;2M<hI~v39&J8{B8O6TzI0FCwA^-Wr{WkF-J^lK{=gBDy4GazJJ`D&21oQarDB|+^6c{Sp2n+Zv>-vUd3/`DR4hI;14Dk8_6zb=A2>6Oh^u_Th_3i2wIs51&4HWF{3OO4l7~lEP=_!La4Ho|Q<O!xvDESjK/|cl~^zRBf5BLqfF/fWDEE*Z|Ko/yoGX@$9!yeZe-QPm<1TY4~`Uw!&*YF-0^bqyH2<p(q70D;E<-djj-OWJx4!`K5Od&MN7}X2b/qXk_/pH+g-+|bt@(dsR7YivE89((r3l{~z+tTa)@GSJ|<)&ytsRk4)&C4+u9SqnZ"
"{;rJ>9^lUx;v#Ax0o>u@{{I/7sw3hQ&BO2j4(/{$/Ly>K@(BU|)ZfzvA@Bz2$m;#wei|b/r1mJf-U#aU@Y=Hn3j(_3*B}lp84vKiASL=*A=#b+Efn%WPt55e$IDOg7~lpPK}0bXF8k&Xz!vG*^Y#A!7N^>x1il6@5&``7O5z/w1l-d17#|QR$0^#->e%&f91S@mUDNy)0p7J9&@=>x4zdqFUk0)k7WnD+yZ+jc*WI@83)K@==kQEJ*fs^E<mhu);x7l#Ark-/D=YHN+&~1m+_vZAv;V*E4I1(W`6&v~AlVDN{}1!>Xu$VO|L@&59URp`4;Y>M=G|HZEuz@B6a3Z/4k9-g(7VkO^<04-^xN^F*D1*R#(!YhCM5U)^%5XL>A@kT1VkPL1>u`34Ji#95CIJ5CC=<XAO0Tt)e6RJD>jw-^-8`v@B+}z;rUy3-q6Fs=eN/Y^D!R&3FQv^&NQykJ;u)kG)gfF5z!yz$Ou*A6C~mPNps^Y^FiFe24|{04h/ceD+l@*=-@Oy@eT>A1|#xM&*Agqw$L9k1ItmbjWG!TAHcV#(Dpm#6q{lkw<DEE4gLgy;q#S%AlLaiGYcm/_L{UO5YiP34J9epy%Psx8y51|>hT^Py95deFCBmT&D93f-RmPIM%m5+yiD#V$QS#z*G&J#O8Zai*1Ngo;@4ZH!ZQPE==d2@<nM1yIPC56)aLZ`2$KB9/PeX%=k=fuBEH)VK^o00&$P@V@g70_m>%PP(&~M/wf`9x9xVLBI7#mt53AVG-5~oD{i8V-Z}k%~n+DNA8ep#5/Kl0n-xn0aEetFb+4#ydAt>(6_7Dd~<G-3QAuvidM5>F^3Lz36J|HR!Fx4#A5zVj}F!u>#/<&uc`J)}^`8@*N*ts7s_78dJ1UDk{ANFtk2pbgv_fh)j%-aGj;oV!f&>PMI!0Y1A{HX{8-1^ng8#f#Q<JggB_}Je8=3_rm>*aAGKvF6Q&~NV$(YgGx$@2/8>bZtmDd!dP4FN2w-vtm1YxmML_6rT$_yGqv9=Nqts{anZ#A2r9);Wd&81W;U0Uiz#1}|VX^TGKaFZ<~e5zY1}_sa&q/Lhso%<iP`6d2Xq(_%VQ3i0A1EC=7f#X`H#1+}Q0/s3Jt!2ci49|jlq=RB-rAvzKW%><0l20*;aLvo@s$xYJ5#0A*kHW=#L&g8Jj;J74cv/u###VvO/bF|;#>dR}8!3+hnY6C9``P>OO3(wa01LWu>7>l9{FANDgm&eBa^7wPy;k<YH-2(R^2jo@//Su8T&=/B_{SPiH6Aa@T7u*pC<nY@`o(B^L@=TCDBN!42BkEQoEh13%#JunE6Z7m/68a3L>Hao255fZ-C*)S^=H`_a4B$%w<p7(|EWa5g=BTM8D%=*04Egfv=Gu-+@E<4r%kJdpStBe#w&D{rJ24wZ2m;0f1>KDB(+mIt1>0==`4G;s4&@iRAqW2U64tN/4fEM6;rDC$@V(>K2;`I5&-~s%_ryL6%;A(kBj57_ya_1R/OE@_/@IIH(*@%YOFrWw+5GDH10sl0=eve)#o#{=6E_beBv|$YG2b5rJ@Z!A*4gt5@zwk;72W~g_7DT)%lz^$Bm@lR/u;U2AL0r4)dBme`RVot=*(jy4-F=<0qOwu84V)w3j{_L^0C{`H2MPm^Y!KyArwdk<Hb=)+sqLb=-rfJ)8FC>6Wg`%(eDxjA>gg/4(YxR;~jQ7`VRns=GSCL0|hInx-9Af>eaPU_59cj`Qsuby+slQ`vUO~@XQD/z~LGuEDGQ9z6JW!2=sUr{$S1BGQ/l/)xw)i^$Elv`w__`5(pWK<}i3w0x<Bi|Na0O-yIHh`Tu4s+%Og0=E!0i-P6M1J3pZm5x=y->e+c&1_uAw8u&CI2Q%OA1{;aINg&EB;SskoE)EQ!&GEV*@)hpq5*h~=Asz((>jO`2F8Tv6(A*6c9o-tdCJ_$t()/`TQ3BQ_;U4^8`oZl2<jtzp;tOzk=d))$x#|KPCJF}zJP{AS>e5*iDU/qdGQJ<5H3$PYGt$m&"
"AsiD5_Y>jRzYzS_)8Nq(5F9Mj3>u_90{-v<5&8ND{Tmk#7X<p&)))Q~fgKqNHRb{b{3`bY1qt9KC;zS+1KIBN_~/l15(pd&>C8zq8`$Cr_zv{-0|pH+4/&{S|0MetRqYxA{}S/9{qz$D3/6#C6F&G0{{!e10|fRa<Klrs7wh}g{qy+;87Kx6{RH/o;oo3y3>AqS4K4l((h<t!8`2NpHSFQ;;{bMH/Tqob77PaO`t</!>GN7Wwj9#i$oqd8_Tv}(BLFB22f+Cx6ZrN<5CZ1b{_o`J7x<sG4lWh=)#Hj1_81HO_Z9=fD(f}t9RT{;4/l3OC=;B)>k5Q7IsEDb{Vf&xHv|^~E%Lm{{{XrGrzj@/^d$Q03d*1h@(TYK)8#_v#~CmpQ|s+V{1Oru+7!&t3f=s|{tn{w0WbU{2EaKo*T(z-&phrI(b&Zp1RNUe$Mf$e=hTH<1=5ft1{}Z=^yd^Ty-X+Q_bWsP2Mtlv/QM6Q8TtJ9Tptk3-{K8n1G@xA*zpLv_}bgkLIb2Y0!{S@tPHaafBhdc-j@^sF%C7)ZR}t2/|$Es4yN5H0}bm0<Q|nq*Y-v<DId`e9~#<z_yRch`y81Q72L}YHRmrY`o9Jg3Ht%=vKBwc81>${4ngPC3nufE03$OhPY37(IrQvQCGo%B!}s7H_2e`8_0oO^wO30S102sSG}H>o1`^{H8WiT{`@tY3^)W31@HN=5*wD$X2Lv7}+0-2%-~P>%Q_S}LK>!{p1nR$k`<+^}$070>rp>Ff(i7wH/U2098rI7nA>nlF2o&nu^5V<G(-Z_7{-oFX_f6/y8~ZK-;v|GAOZo@z/xWwj3=rB8*ZHsaGz#6p*2U@Ov)wkW`x=$$@<6lw/jQ%7wiO$~5c}LPBoR3cEG!oT@&^3W|5C8(=ly_|{QToL{Juff^40kXM4$}s>g-J(H7)@|`4AIGFA63Y4E6^EA{z(x#_jw4{>-4/`tDBu8XESy{tsTy!r6WNO!)/8`$@;9k^kY>M#<=K%;F/Q/{(FlAN9Tu<oudfehfC{8Brn(>iTm{R_6fq@GI^m85j@@94+($1m&9IGx13l>AFin@A4o3z7+2h7|8$|QS<bcL`d7=/tb={>-kr9uSo_p_%y`IEA-3Trw$bOBpSfaDs<ip{`@TZ4K(`z$shJD`snInEJXweu+j+/E*RCm+UL2}+eG<^8#fdi3*Rs;_Lw3s0^;c4+^*3<{P_*d{0iciRSrV@-#s1j<;5fS-9WHT+{{A|@ZJCf(sBs=B-=UBQshwb4-gZzH2Fj_n/cNy>mYqMI0Nqz8{pB=MW3J{7r_w$JvIwM(()VJ^}ym0>g7Rr#v#`k1nMz4`r!lk@5%-K*w/>n@EXDYyxMZfKA+k4*0D>e@D-|QG%x7u_R$R@2LTxC3>39HvbXjh6V=fTp)3P8*gg|7$jrVdzxzc>(K&w$<I{AIBJlw!gDGPH7|;@+GNs!yCn)Y|<@C<>R|lM(&M{IX8Q2D&|CHeS/`B8!Fwr|H5AWUn9W<w``7~wyC;*8^^p7d!HvXmS>dS^pG0Hd7yx-x%*z(1!zTbKvG>xMxH|s1u5#b{z1&kW<2+QDLOC%TC05|*xs`m_6!!_gj*sT#12R-T(96Q{Y4<Mx~x)h$e@d3sA<y`~$zK#;T-6ho}=>aL&BKhX;1#c(X{(l<5_SqF1HxJ$oGw2ddeAllt;1Y(T<Kk+Y{`U*%1|ta!0@<sh5eWtrMYy2)(ku@x+Ycwy6Yek;_Snqc6&WfoEl{oMDZnPj`A+<pE8!/v1JScE#{3<RH_@=S6bH)lI@RF%^xF*e</06#2qzEyGtfoO!qO%#3m^^g56S6H_~F^f3KY8tDt{ol@$MS|6s`=a/oKkf{5bjvF5wFNHvBFL^BO77-|z|JJR~0|FZ80+rUv=V7Z=h0`vbA>_E}WW2hk%BEcUb{1K|k@{2b^0@-Q_02SLtq{`;1u{S5RT*fu2Q2=|y03;vk@4aXxPI{_l_&j1JPD$2~c/_&q)sIc1#x8l9<OZ(/-tLGKC"
">eXdj>BV>{4F<rN%zqvU%OK|USVcha^XD%x7$)5zCe0Z)<;OaC0^ij&KSbBT5+VHyS^X6Y4<5<b)c6;E9}~%DuIw`e+RX&o/tmf54b@`zCh/53U+oU~;>/m$A1oUO=b)u8=Affj8vGOx;kvbFsua!e0C36EIVT(c3V|96F8K){z$PZbhu`fG7_JeZxTuup0sFb=`s*3l2`644&+hE{30g$qEA!0l;M2!f<pzd30OJ1-2hZq__sNzHDf;<_=)iPI`qTsu6e~vuE)GE%!xREeEXV=NAFN/5*dgupDG=Mc@E}vo1_$M#;1sez@7C}h8`m@oLjwN<5aBi8ML1&f;4^M&EDyf*Ln;i=@wZqK6XGMo(c}N*Al%Lo(*HEbA=#$%v/~{GAFDvD5T>yq^7ZpWLpUYf$`%Fx68Z|_GBXY&{UJB8`Yc/E^#Tnh2`~r>Kho|*Eh`$l>&ag<7Xw<QAL<mY6c*tY@zVV3;;}q=-vj9$1^p4-<IaRT-UKoA_5LUm2mdMn1K<$T)Xnq;4/;Cf^Zp`0s}(g6=d@pP%=dgO=dE=1{p0NI<YjL~`w7MV>j`c=`RNb54+R|G2MZ_+2q@_i3<Ap-<Kbv#NHYf%{=%&RAolML@&)P=&;7aq{W$t47#IZu{o>o^x0fgdB@Z/}%MR}Y!qOrUAm-QR!`0dj%-7`Z^0dwSE*-1y7v/;jHaq<D9wV^$!saySfoBjCBK!IC7O&=h0r~L&|3T^R2s0TKx$XrO8x{Tv7X1k&+8LhhRUQBI0/NvVdN}CFUF)6S;rK*qUGxnbD_cJl6mXs_SwIW~Gy3%JanAP$I#7QkAUQT*$4Ax6-t7nt>AI6yFW>E-{u4CZ&/<FlAQ<_7wJ/LByBf;O%K8SZ#n1/TGgkRL+5+qi-!Ka|{^$P~C;Pq=84d&2(EJ>w-w_Aw/}rN79q#ci=I>Gb|Mma^E(8Dl<=*Ea3Y`fi7wi-A*9i/p@bwY*BT-2r^6(+`4nboM6ix{UFa_-a^uPHEqOZ{n-~+>7mi`~`Ak56r6Z0Mj(Ed=v2Y~_c;/3V71OV*96fzO#3monV4j8um;<zq7z4`+s7UeK3&+iZA@5;dvA08L/<LYQy^5Qi14g41%_XsgH{pBqQDhT/QHq/3>yV4aG2J8q8*((p~<pH=16}0Hb_vq-ryV@4M`|}zt9ta-v!R^-l5C8-WPz&PkDdrL20t)y02hslv>#v+t`XBE`-7MoH_x%6+!y*g_zbsQi_2%Z_;qHDR0}Q9`Ez>R4#`+2K<n(ho{Ve6;+R(-Z-1i/`_VMXKGYDA-0KMHbNC^<96#ohO_U+(RB=F4YAp`#o>D8`E7Q`kA>bH*@@)~~/pSB(ML-5kVzcj~f1<9Z/zzEhM{QCPc$r1KBHOn~N_7VyP(e3%y86Nx*_5a/1B=+(dLfs|X6b`~8EV<~*+Y#2m&0NO#+yLx-!yLml2-+L_4)rG8K_v^$xANKj0|C(gH|)I0*0#0{JNy!Xr(+uN6)X;t$Mov(9O=o%zsl;RJuvs!-v!wL5)f<5X#PU_`zYDZ+w&a)Bbn#>0>FM_7aHOAi2V~a4Y#l2YtjPz!NbTS=OBOoCg2wV!0qB19U)BB_shNJ%q98#=m4fF+!FHu|4G&s59tse@bm)dC@tc-5Fg(IUKKj&1qmN36*Bl4`wcGpBn}zE(AD>W)8h*068qyH75LkK5#jpMC(/8OCnDzT1mhau*6`fnCmuiM=)I3I*3|^9QtEH~{y8Ee&Jx~0<JNIw=)9_3METPp{~GNb3&{W|8utka@CV<t;ly%E`%@gi`p=27H{i0N@$}an`WxC8Apiv)rTDB!6(R2w4b&ppG12lLDj7h@L(xCi>gKC{G2|@p+Q<~a^8ms%695~VD)!sm|G!Ao5*X_ltSArpLJ0Tg|LO$F1vsr3+z;R1NkCFz%<-D_fBpRxDMbIQyYts2Fww&32_*yT74i`875xDI7@8U000{E{1;g7G)C26@6&}_i|J(H7DpBvjC/Hye`}FxADdE5d;R|6gCI-#zTkiTr"
"{jmu3KiW3jL0Us22=b*P88EjI`SKX{!t>n#CmqE2/R6`|/}FrPy%PQc#1/iT2Ok*+GWp=g;;|QsuKFYn1t+@O0|e#N_}nj0=i/+W>FSLr/1v(t0Rk!o<pO^{CmQw<APnc|>)Cc${vOKqQV`n/2y)To8oK2)2^iZE6Z_HyIK&=s^8@(s3fB@E0VU=C#ryvS0{06Ka`DOQ@B|;pAP^uK+7lMu4DBWrI0p=Q+{elIDH-(xAPG0o;N!Fa`1WS=Mey1JE&-|8-sq%33KH;w`_C02+~N<nI4U9s05r(E^(pAP-X`q!QA6Dm0QrA9Q|`n=9li4N05TNvA|~^yEA@ZjRwexX$N>kjC*fW9w72s8*ZV~<$;W>1ITY8G%n&pb6aLr@A<T0b2;7<T>i&y$*s(JIA5Qo)+VKi7&H<ncJO}=x3P~9r-tf5b+YlOC^5O/LQ5xpN^6g0XwB{8P4jm}I$ItIfr7i93+t=u*9`p&;=/=J|-5cqf+6OPj=nRcX`71*O5gqx!1++g795W/_=KD^0^G5#O!u#7V7A*tJLlGJ9Sr{YCy+snx0^;$1)hqcWUoAc^IjMxIRHOr{8KOHaGO6Gs11RC3&@8^6+^mQgTBwk!>I-FhJ01_Ki7N=mJFSPD=8b{;)}!U1vnz(90xvzP1SVZA3#HyHEfnFY9jTiv4k>i;X&nhFNGnV$MWmvr>yZ5S!jtVQq@/x&vm~RZXs8UX6Cr~w8J7PkVx*~|FDPa#Ln%!v>xYB--x9Jb#wJ6j9++7ymLydr6sq1TZY!dyqN)ug-/Zyo9-L&US{GC+q#9@>z#@1mq#|f4X{2f=sVQNu$*ImN6eLq9i6^8ftSa/)jU<}rxhXfLfvPvGK`GlMQ!39S==tn{7$Mmx%N%zsrl~z9>JaI3sVGt@c%$wrYN)cSXr`~Gs3-FtZ=AO{6s@wPEUoyb5-VD%Wh!SWqpgvoXr((QA*Row`lC{(ji^l~a4G7h(Wc`n<>>oYJSM6Ua~+N&Y^h4BYOJj-QYb&H4khNPye&a2JSrxuNF^w!yCejxSgj_JC$2%HOB@OsZW!$wsTuhg5E`l)!W$ME8W;-TUm159R~zFQm=M-2&l&U>3mh{W^BE8tyBaDQff~#jco{Ak6c`v9Y8giwPZ|Om(HT1#Q5hB+Mj5#n^BXZ44jXbA)EGJ%@EJlG1Q~!C/}~ZeRU5$<ts2<F9~q1r$r)c5X&H7I*%<ZU@)}GT2pW_bBOBfrb{l{gGaFYK;QX/^-5W6)<NjG^r5f%S5*c6_#TW@1#~B+MM/ekDt{dDL+Zjq3SQ#E1ni#|y85uYm`5Gu0gc_0<DH`h;>HR)u)fz(@=l!o}*BN{olo=i13LR`2Y#AmQ(/C$o1R9_l(HWr`2O9Pm5gLdY%o(5;i5Wv2lNwPOofu~tWExKy6B/fWCK+fL#2Anqycy/gLK$-!oERV)02<Zd!Wfhq3K;6(<ox((+88q#sv6fAQyC^10vQq-G8w2E&KRy402`1Qju{{s5*q0kUK&dobQ/PTz!|U_&KxQlIU1lE%o(H@<+`O><i&g!{Te6l00/6H3<JX-&/#Gy{w4qh8Sf0t3+=+K3E$@i3%vvk6$uA65CP-x^5-8R<+Pi9=*4GC6b32m4EIDP@6W{lJPafP6$XJk2m;-s`9<Kv1@+HQ4e|8T5&aS6;{S|mB@E~b$oT=9`sVWz6W{Ln/V|_j`UDsd/`9j//pPFtBl`p9+t$$y{1pld>j`m0{~ZSi_yq$j0|>z2>Cu3A;<W%/Cj<hVB;lA8`{5)C-4N_597g%#-%0)=93#*B)CeKY0~r(9@f|j89pwk75K/i|Cofh|;lfZiBP!wm{5DzjFYD6T@hSc71pSb/&ByZ#>AX*R(#jv~;uoSyN&2|;+!_Mvv/86lA~Xi#1jHE8@5jp}=J;9p)f1=99^DA~=EbHo(d/g<-b@s}wFB{>`u!5~7zr14^yA#eCN4Da4Qv$$=_LCz%)S%Z!z/1#&M)Z88}aQcBhyX}&imTt#^W=56Z`2)<;=89_N3DB"
"Bpf6&Z`v9W`u;%ZVf7%dn^b|-ASmYB5Z~7B_&)j^vu*T#)KF$l$vVvIB&/|9I;X/Q5FiG$4d_k7`4ij{1S!1q$NK`$0Xby3m(2g$mm_@9zRvwkD~q^61;w@IzwiRo9k5z!O(VLuAM4!mOatKU3H%<1^6U-t/rie#B2X>2cUbP/9S/UT%oHIxbQvR#8|JVr8_f3y2l0I1#^4V^Fs4l310q5G0!j}n_zd/z5y~j-4*c3Pt|U9={0iUc{s{gM7SZAY_5TYXxW(dsBm>y5<JGuhCGx%`859Kw6)U&R0Ov9V|NZa+g%9r&`3wKc95fKz^6nP_1L!0RB_k081MMHt=^1-mK;3x+03he|t^x;*B+LZpP|_T_/6vW#^$Q_m+4}8E@*ogq;QE3S9021J0rte`v/pk7_7D/S0wF#9=7er^7aHvt>*AFq9%bm|<fedR<Hc`k;mnS0/L`Wj6b1$c7zP3%-x=(LA^zPSH{R{Y01qGumLA)n_wcvxC$t9N(&f!U5D3wo1PWa556S*p76uN)-znnG4)#bB!~o9GqaD*Iw;pOUwh`pg%Az3k5v$_u3ggM_>Zf`j0Dl1%@DA&}&DGTr#ON{p748c047A_>!0y!Hq!a}a<-=KpB`Gi^%&pZ4W(WJ|@w>pl%*EWa9!U)w00kY~D2(vx$13Xb4/DM5&s#GZ!U+AhG%Lm<LI65F7at2U|NrIp#o7Yh_dfyO^z>^Z``5;=AOFV#HQ6m9=+;I|_z>Ho>)VV%ee^ay8l=jm=_/o/5i%Ycy!v@O{~gr!=HZ;y>IiaW>rqBBAVR^b3-Iv%<;J/%A;h4+Iz2ndy4lViw&hYA!X*tZ4VeNb`4$YH_YdAA;Ou<q_b)E/6Z/e6{yS75@$&Zrxa|DAJ=muI@Gt%yIS=38Dec$_!8_dMJXk2~@D3F*2;hIu;mU>8#n}VeDS<)ie/vu}4Ny51i`U<t6Y~cg)hON|B/+;f0N(@;BPMX#5Y92T10@L+(Etwd7tQPx815h*3N8N_+1}F|y#Dzv(D3TWDgN*b1K)oO>D6D54fqle1uuvCH$@2YA_n<W^7j;-2`oA5#2hj4$PY&-{NNt54dMX8*Yhdk=8J-pKjjn{Cl=kH7&GR)-(5uN!Os-~6ZGCP%;rA<H7YL4Dqa-L&j`ctF8/Di63$}ePW}V<4z=~v{mj}{0`*Vd3>=*H@gW<6DA^l4@%$(I5(*$9{qQse<qStB(jVdT_x2GC`WMIW953sbIu-``1/rEoB=eTi1TXgaI2_=r{vgX5GRqR}EAh>g-A^&+8X>{Y9vuBK0r(sZ73|gB7#1Sy((tq70~R_g^s>AA<;_<VG<UBt>cUw{BKb2P@7T}j`|;bk9klJ*76Jsz8u/AU+zbdb9`7Xr9X1^g7A)TqB1;F>Bl+s;2-(*M1Jm8Q-vSRR$}{5l/=Nx2629vu=M8BY>E}j2Bn<@B9HsIW=H+)fMGiCKAkoVY11Z`38wU8e2r=)>*!w{A1JCs5`t0!J3<R7m`R`BuGx/L-5C;668RG^BB;Bz14h!QS>*$/I#;CRo<m-An79$l%;Q4}FAQSxk`5Ozz5a9gf;sCxe-yseNLgnw<>pOX3{_xra`w;Qo0q!&m=Ky$CYcL-1>Dr%0;@_B7@GAb<5)K{KKiu~8O8EZ&#o77}>+DNPH4Ojw6~q(nOIP~!907mT>9}u3>=7k-=n8CP-2>3HHRJ*-4Dt910M-H$3f<tU7wX_k+ob6U^I!}9@6Y@~56unqA{z180`*c5zWKQHusPcaB;!~n_ucy0`0fV&JoLlh1uiQ/*z5}V@f12U;l@-&=I>ny1s2HxB7X%o3MCxo@d)&}_xKhS4E_ir<~6vV(I5#/_~Z--D/EgguOaC=*tY)C>gr&D|J%0~_ys=^@9@(TCJ!9#-sLJMC+`wL06yy6_8jB)DzDcwOu/J&A;4tP^E@T{6*mzCoE#hgE6D-Qt>&WFtVR~F8cY@V78`P{Ftqnc@h|}c`9u6OF(42P;5ko);2qIN`Rf@dBe^RSe@6Q6FD(z<"
"N7*s@x((dl3;uW=pXtmc)b%mn<e|XkC%zi}<gAocxN*)}G}/wJ9SkzH7!^E(4hFm-CsZ-W#ZTqE`!L=aM(F1kC(+/K9}gcLo@56f3#-d0F}|laNWA#&v=sd)+AHl5rR&NF2>GuD$`E4{+c>EY3J(P!/N>ct8kRLFf*JVfH=(5$Hk1q+=o3Ib{tPez1oSPh*|8!N00<wW@(I=jAlsZ54NMUk1NDgv`><pWDJK`|AomyLe<!u(;/ov6@ygVi16DWh6B5ns/Pp@N+!NSW#sU&F-@4Vv9{sr==h(7b/SAg9DCGOaLKw}`Mj6b&D<IAh5<rhY^EUG17#!yrck)g{>;mp5SI*}G_z3dw>-kpi6$j4&uI>fy&&JpD)y&5q3o<yh;3QUg>&+oED%9mN4DtYq52hl&&k-2R72D(s=)1j*BH9x>0SLdr#}M/Q#irOP5%A~lFz@3DD%Ym*CJ4p{r3yvzIH52fHohBX3E%PlHX1I{2~+nC$ME$$B^Y!p55A%D@FC8n_A`v;4tEb5Au9y96bSzBOMe~cDKbbO3QhA3K/0)g^zP42`^=E3=)^x`CDqcs$^$z9r=Pdq$I8g}072X3<Joa(FwF1n@)1bt5b~)5=k-he{oL/Nc@Hh-8{/O!A|3ay_COf>Q2-Rd%^mx^3k1N`R|d;pt@zmn_ZI!SzUvz2M3_1tyy*t=vjQ*wnD-~aI$MO$3hjYO5c4$o0<f;Y0rv|23qbuH/s_-FDbp>7*&H(8+*B4971-|(^tvv-1q0U=1~}W*{7qipXn6-cA0h(>Aj1IeBGVDpG0^eZ|Bl;~y)F/U>gmH>;qa{{OpyEe!N(WB!^h4EtS%0pKMF4(>bGB6JTcKVN(wy}sSO;}2J5Z<vix(^RR;A2<@bN{B{9bc<k@h4`w!{L0oec_B@7R!`5@/B*(UVb5DV}M3&s<Xy4yezB;rUT`Q;4fJPPym5fCO8#NO7k_5B>t{~Ph__Vqs)*eCwxDkB%k`aJ{KG3f+M|L!f(Nhlv0%LV/P^Z>(i^B_6~3hc@4{|*Jl2-X@0=ICki66EIV^%Wly>ax#r@YC+%ds9X77B=^#+W*tm@ZsneK_KuD(<Vj{e-@;{ClyFn=-p9P@4>RX>hg+dzz7oa0Rg-m+x^=4!V*8uzak#s{O|$i;}0`L=+|*DA@KCEA1xQ;!6U=r>C*gsFzxUr3>mR1D;wA}$>wbe77Fg$;s/EIA}a(VPWuAl{R*-T@x;o!H`v;r-ulDK2rNPO!OiW=)bT(gSj6ZR)e8g/4bZGc<>)JC&cxB(_xl>5wFM6$9t9a14!IW%CND5f@IeSL-~xpiAp2nS3j`>RBorMk%=>rU0{JfV_}NFm6chd8_wqR/D/x=v$<TEhXFd<7A<4Vb3GV&g-xCc%_u=X0P5(4O@X8hV;q9Sj>%o3OAl(q_7Zd&D7xvH7Gw<Nx{^$t!`ws=%;@6aILnS-&*e@=@>h_#$2@vrW`|=K}G~_5F7XbI>+!4hbF%0`%9x=au68I(T`bHk~ARY!Y=lz&I7y}V8`2++Ve-jh~5clda*{A66wAR@W$@1{d^UEeO^Y|Aw5DnrG4+rD}{v#W%3Gn9q>H2F(C;F}}F)P^J4cQ6f1Tibim/(OF+3W)0^U>&+{niH(`t}3y/sV>p7%BkhKI`sL%;1#v$q(N(3O3Z*H25P1_v/i9(KRm+4*~4@D1QMc84<t48yXiV*-YrgGX|I@5c;y/_SESB;0J9{Bmmz%-t`j&/vwKDX7W`d1=x`i&>74E4A}i8GC=/3)Z)l8`8E0v{T1/YDH68y6aC~9vIX5{so@Ot0O3SsI@%EJnav/W>lCAH/M+0p1|{0yHYM&f7CB}B5%Dba2e$>^1~%r`*+=r4BHy+E;0{np-0srGI}-%XvmRFHNbd6_30CUM>Ihe71{(I>+A-7@)}}E`2j;}d5!X&G0}1XWCP)_W*_!(ZvD)^zB=NH`JJv;Y2/lVQuh%5s92yW2;_$g&/@|lBF`~iz3;T5NIU>xS9|52O0wVUmyCeT5N6#x5"
"HYf@D-t_7G7X{D#-zVQo@*qL``R&~KA=G9+5d!BeJ0c0~7yAS68T26NFB^Zy+V}IutP%(Vx)n=;3LG2q(*`Xg/RPWX@8/s1Qzgp;)cOzK4BFcR+TS|RLghEh1@q${x5U%s%Q_t75E|_rxhSXF``z{M/=QNy5iQ&n12Xp^`11+-*(6W)/AQ2<Ic5gqD*f~H%h+M%/2P%V`p_pX(-GUq/ZG1oLau=DDJuOB@a*r_K2bLI<f&~}qdxl8&-^|V05AB}DCg|t66D/*HzwWT7wO^gVC(r9;oB@IQT7rW@gEfm=<_l}$s5iL/qCst9~l8T1L70p5eFID(hL3f2IS%+68Q-T@6qC5`w{{M5hN`-<=zoU3@97y0temg*YRKk+zR9wfiCG00P*bT84LFh>fwuM1NsQ{5Yq_mCiV3P{y_~lAK2Ig*8}41y#fH|>!Ob!IlL432TJJq=ht#;_5|%e3Hl*L`tc^d2GsZ)_R{ar&/s_+B=wd00Qx8fyrA>4;`w(>1tb{<22vUP%-{U+IvpA/0{{O71~1gR@A>cW+xisa@$&uE``61qI_c%#^x+KiE$#sI2m&D=uGk{z13T{C5Dy|0(G/8a5F`}v@Y)bgI1>%g8}iET^a@<O6%RK5Df}Mg3i1E~9VF@K9`Oj$=k#K8/|Sv<|BVjy_rCic8vGv{SN{6~^bi6ZrDZb^GsF__5%d9+|Mxf3^b85*1|jAr=kZ2V6c92NHX|fx9_+/tFYV716n_{AZsr99DHh*QBdGKk{zT#7#`h)S#ws`884Uv)3=fwL4/MicBLUVl`v5S<|1k08KvMVu;~!l+1|s+2;-8u*4D~tQ3mWnr%;moWALljk;sb0v;/Cv}=I)M2qzWbD=;XJ1@#MqV(-oe|sevIf2o~`T<JWvV8R#+hB@zPd$tT|_B^TU0-2yb!1OVrR57>&m$Ue/3!ly0m/Uo*)1lIZW#g`n=8VUrY>AG7`%MB/i2{j(!1lktzRU_*E<>60u36}-^xc~+W+{6&HC*R5xK=Oh_;pw8G(aJ3X{mKgF`!n|f=*oAG=h0C~1R>e5@cF_y%M2Ox1QZi1J0oD)+N3EJ5(zS~HRbdNB`f^~+6@Bh4*&cZGQ0^q;<PCi7{MtZ1pDR!v;>XX#PH`81oAlC^eQXRIVkP(AqnC($>Fm5>Kndt1^+Pa-ssh{@6/mj4CD9kHphwpzf<&s*Y)p2v0dHk2/=+k7U119;1Qul8T#5758Ma&F$D|y<@b#x`WS&8O()RiAr|oU7uK^42q8Z<O7Zdp{4*yJG&R8U&/9qU0PZB*!yp3xH75cY+5rjZ6dn}@^vS^=T+G)|5&RqvCiBqu8~`@T(*fN1J^BC/QaAcW7uGDB0_DN40o=^j`3(aO7hnH=+Y1Oa3GNBm`SR)791P9{Ok55U_b;}rD%;;%{{Rxf/`T<XAOtoB^ZE!R0M7^B*BSl=2<L(#2;zheE%N*><)L6V*e9C}C@agw-T=hB{{0Tz^!)4P3~AI42-6$&8PebqP816o4/Sqi1|r-3-uSlY4hj;n2=Iz84GAqC1JeWz%nCR|9Rex85)HU6{@wHW1Mu84(;k<a;N@j}7k{M$3hm%G0{8mo-R0ZK*d8;S3Jx9((FODc*ug{Q-~RI/DEskF-pRxgD9iZW2nP1|4c83$`LzBE(D4s)J@pa%5X!##$kRn03-tjD0s9#F`{=vv+AUSmLOyl&@BQRZ^4;Y5#zgQs_ACnD65#DL=iHQE#xM6X_5ULY!^95$HPqnpCjk!T6VnsJ1`Y<D1MU=>Ed<52*%unx8SmI0@+8^<>eiY(FaZ4e!`uor1ULfxD8;0-VkFf567nU=B/qXE_=ThW2sZQV2-p7/<f3wJ3k6Qm9Onwr`4J@E=E-V*3l2i^2J^;^^}p5_Bo771@)$Eb91QFI8QRbO_gXC#O8x#W=MQmC+64m7@9+6GIKC0g1P~Js&EW05zw#6c=eVP7/ph;E>DyE^3-ApYB*eQHHBcR(4$S5(*MAifRJcY19P!TA%K%XE3Kl8p&KVol"
"7ZUdR3E<-K;mBQE`ZMO|13nV-DZ)Dx4du<p(IgVM-2%rF666N;3j^2P5dtYAQrQLJDjOUNEB^Q!HYLTf`qvQj/1MAo@)`^l6OPp49<G`(+bR_5QqL13)dw9L&M7Mg9Q+4C1p~~`MlIpD/0xlpFMR4V#`oSG>H3)%I>DMR3)txZPA|ebASL|$`{5cXIQhDN9Lm`A4HfV^+w2$e<KT`i0u1c&3L63J@kBQJ*6r9X*%0~R0`ocu@Bv6QFXcAr1N/OC{~Z;1`b6ms3=w!J>z/RiHh;xty$Z-96dUO^Boqk*-v$^A9_d&j5yBb2HYXeSBL%wP6Vf_KvLo9F`zRa)/Kuy*=-Z5L6A2}=Hs<cs2;18Fv_%f$XXgw@BK`Nf-V_1CC;XT<DMc0c&PXi_MKD$CCHnA08tUsc8ug|%@/u2D=@e8`JF>yaSF0#D/1)IVzrhUn<a(zQ_3QKtMJrbD`Xd+u2n_r`0vGi*AV3!%KhOWU0xli#<F~U|71cHS6e/oT5=)sX1Ud{F@4Y`N$==W3{skXIx6bdb5gV;6/ynVm;<+T5v-k-7$<vG~EHSay;nIMFtO@uc%01sj$Jp/l/f4wp!rbx{P!/(87scua!1RCWA;^=N;}L5;Ch{ui3gS)yOTRb%)bK4eF7Xbw8xY_4yx&7hCmd4xFh@M_KG)^u$M^sC_BtdD05;{}H)+f~0O9Wr2;g2i@z&7&3J@*p3f9v7>iU6mQL@nin0(sK8Q<Kd7=xi$>W7>J=<e%@%trSDGMf7M;=fE@kpy3i<f@lK</*FC-7VPo<E3$Di}c+N2$85y7+5ut<O!32(#{LxU@=F`9330f/|{-h*$L>K<z9LhS=*Vc_Vx9<z_{%^4J9fr5J!I+0J<p)9+0g(0p0VX<iMZcsL3MP65&p+9Fo@Y{NE^G|L6h^OLOyOz~bx*Zu1VuFDL^2/xGv_$)t~1Kf6B58KfAhRNfP&A1)T#5eq*AD;Sg}Df3>b^)UnB7C`KQ_$v73;P)&i/x-TkywV=W0|-|/_5`Wz2t!BKV8}McI_g&s-QW5T8z<6k=/2<>-47`=2r&i{E2kr_;;9#)@(Du$M+)~71s@|ot!F6sXSdwcL<`2<11LwI*6j4n4m2kysq7~c58*opQZf4+/m`lb4ePy8-h2!H`o=T8=GR@o9@Pvn1U^#>yYyqw@$c~22R``@7!K_78W0HMJ;S6j%G4#;+8hZ~OiB6+!Vd#62U86g8oBcpf89ji>cnI-6D9cx4FmBt8Tb{575Dn1|Lo#1_woen{N>%8$O%h1=lWd;#s~`s)&uJD1pF~FM!>(SU=xno%rMsG;PhU&`6(azS`+H)CJDCm/T5#e_uuUU8vpR=1OE{A(g@t=G~x#E!La;f%HPQA;rFay95x`&A@U^h_wX_Yqaq/m{2A%z$Rya<HD2%)JS@T-4fFg0+NjC!^wZ><))1`w;_!k}DhMMg+v@%Z/5jAB2Nm$Pf9fL//QH/-6aT)=3LzpZB*j4W1q|lk8WIxf@4hV9$qJ_i0{Phc9uy@+&68v#6TmMp6K(|B<oAqGxcJ@bAV>ea0{GHBw*2Z4#xo%J`zyU23<7c93=S3*0M7*u+&4P@@gg@C3jqkt2@UTVH^<7h^X#>~@yZCm+R*y^A=rur=ed%A$@bRj6ERio!tD=<=+|_2^YJng_4y_=6ZPEtF+>8n74-ba8uk_|+af9O2J!g*IN*E!1nm0a1^N~M_4@(yEdUZf7yASV=J92L|NrL/|5OqU!Bi#oECT8B9rt1*D;=-U_Veil8($0bOduEZDj5(A2@NmO_A=AZmIy}}&<%#+`TiCFWAHo|^5it78{PwOMd}R_=J0(}5;u4&`9C%PALbP^D&*J;5&eoNJ=UO;A4=<;6ejn&5+T_j3gRg9b-p6&_{1SL@apCq2pR*x$rA$dBkdRh7(V)4uGRMk*/4-V@~u7(At@5y/3w)82hIHFN}e>f%hA{$EfC!N1QTEGIn(PL9{MWs!UO^S<)^K9_yh2U$2ZOr%;H(*!q5D<z<0VK"
"0r<qq72M$e2jmj++chp4v`yFC`SrpMyfo&i8{+WBTdVyj`b75I(fAY>|JTq#9_Sm{@~P(QX$b`9F1r2*0v6<8=/EMN`Vd=b1<i5*<^p9A/>5z>=L3r((*E+{G!5Y}M+(_76xi<I^$HRFyuu990W=Jx8_=oGI>m7c761Yi+}8stLemrXA@L$b{rJ<|^xWAk`AHGn`WXKgAoot`=;;&jC)5bg6zbsm%LN-OEc&+{1M>N(`QqjA6g3d>^)D-C+pr>w`6d>)A=P{6B3$L/2mA5)9#aD$4&3${2j1@00}&oKAo@2h>;zn//N&z&2<+W54CB}5-sA8i2*=y2u/STJ(z5w30t!I{/Ud`T5lu`bA0z<05*6;I>LhV#+(it*^8)V/F3kba0`C&o^B5t41^5#+{>`}/<hEA&UDYM|/r{$L;nt6M@Ri+~2QvX${^sum{ED)-KN$%3Dd{QXB|=69yYB<U<N>x=1=+DkOztK>=Hy~M/T7/r/xGA0I2bAf8NKcf^7!5!+YIdZ^al>uK}rjsHyRG){yX#aLwjXv2o@a-GS%-YBe(cO1@id{xBn-e_vFw7-|z@X#IXYC)PeLO_wC/!A~PEZ4+;Xp4HGjZvGD8//St~2@bl_jVh%Ut840%AFzFxcmrW-7_rn+j`pgaZ!s`bnx;t=wCJp}Y*x&aM8|jki;t4$}!WYUu6jJ^j81MSt2p9_$)8$AHAo~yuHbWf-JWRXY5aj/c0Ds-r+czy+#jwZN4y$tl#aIQ}HShd1u)tU$w0uDVP4gu^F8#XEM;mwA!!Gs*Lton``Xl#KFH#s*I=!t+6s`68^dzoRt1~)B`~M0X=)}IaRoEC0=;1%h6x<2ewAetQ`wr%;ODOv2*%u!DNARQ~{}a~V6+J%%`qLx~1Rj6AL)sq<|NX+@!#WGu2MyBe4dUqH>*/S@-Rm^r9~IRU{_5lu{2mMVA|XR53(Vjj5DPl%{u80rQ`ZnV;qiu)*$xZn)C=Fi;NFQ|3EAJk-4hY;G3WUB{x^B*1px~S5%~S{+z}-D>h_&9/068s2qFCL9X9ea`uMydL%jE~;s&y{FBkdd10cfvMF$w~J_/BI{PQ/w^U}^f5F-5My$;lx007~}FaizzG4CDqI4A)O8v8K!5C9JN>)v~EH@zqZ``yj@@*py7^7+wEvo0R^/qlXAP_qG@8|5SY-v1K%8PGZ5>(_305%|+j0kR_O7pgW&R@m9b5)EHC1JC!g0xwfo70mk%^$Psr2N1mi6h!7LCJWi}+XKoI>%V$Y92Eg1<;_l}>!4+5=hJ=t9oza0tncyhF&*jYtj!$&/DIFUy}us$_9EEyEqf|n0U*df76S>p0ZQrA2PD|~1Hr^G7{@ab6uuq>_+8$=D#hzDiTEBh_c9-|&IsQB=1Fi$sxR/q3_#(~{5shGMcM`Oz~Hp}RK-90t(8N``+56J@d!%@xQN6s4X+2=Iry(8Oe`J~;~`tVzaZq<8%OE<PZ{zV-ii#;={dU48SN$%/|dq#4h7Q=Toeuv>G@(j&tL%o-w7r%9ngIhvGwt963q-B`ky5q#PKu#!WV@7!voIc9PilQKME;z2l^N_8}r*I7fTq>+%nYg*4(i8Px&hOU;L#A&mKhNDGV0k2oC)C1S}cr79a/M^coNH{o43{^S<N55bgy^*6$148V~vXI}!l-9{@zxAM5WEy9N/O6a=cf9UuEE5)${{_75Et`0niXEA9~/<K0_l4zc/{{~rVk69Vli$m{{$6!rWO2_iH@^zirE7d$Hz3LO_h>hN7x7v0Dx6ZQP(^Zdoe0Sme6>(j46oSFji(De5W*6ADn4-xba$@us25DpF+!r=U{(EzTi=lG*a0UQw30R-&*1pMp>^$!B|fhfNQ)%^r8&juI*Y!49W%N6GJ466MK5AMwh@az^N(lojl3m(nxC>E*76#4S)6bIJ{8e~QwKS2ut8$ITk>cUJJeiVx28we5gf/+(m*Weck+%pV27P8q|^5x(R^%Uy{1S>$ECJO#E=`TV*&fb#rAr+;rGw&czH39fF"
"/Oy>^1y;A~Gy*6O0{qwu%i_W9*Z&ar90Uq7(CPO}9{J}#0J#$i>HIz/{XsGW0!`y4Fa6xH0R8D1odv`T5jqmoA1Mh*=/Km~+A;TyH|_T7!uB;BD$N4a*&5LWPZoa>5(*aq=PY;`!_Yh89_-L3{_YnFB=kk){kQMS%L)|tyv+|53@I!&=kJ4I_z)q*80I1DBl-LG@9{Yu{RaRf;^9tr>)B*57ysSC4jtnn0P$`D3<-}J_DC@l;1G2x4hhB%4Icy^5/7+Q=@Z!^H8cz64c_G72lcD=2-f$-590_GB`+i@BQp8V!RzkWs0l4c1`+}E3*zYCJNe`H=mbYg;unI8`ufip8sy*}$>j#e{sQ44^Q$370PE<a785!6<d;WP_7CwT0`m6H*v#i02j%t+@b5nX9>/~-{`4vN{Nbe*4Zs+w7^0Q;6;tIGAt@LTzBbqp5oE{c^3)`^xc^SG|5Z)O4(u!Yx$g7})#R-9H1Yl{FeWt+@V2S72BOKp/;`rYzkwbo`u(*Q-P#&M;@o~CBRF&1BKpN4Dn/}z*u(HbMF=6G5<R-o{U8{&-2vrg!2U8b-_8#5_rd%mBMvv&1n)L4/q(TzC$51L*+uZZ{vypnUPRj&=Jt7o!1=lA-UDXg{uu_>DmQE`KpPM(2q$V4FF&0JOc<8p5}owyUds~7+QY=G01WXk+Qmij@%m#6UETgR($DS^=nTA(E#I6Cau^xH@d_nu<SEBmULO9^/q;<p6D0II)e9=x!QI~C5C$4WQporLp2h_5+W`g|x~enJ>B(RlDCF;CFFZDtCM5s-EZ{`-*Agkk+SxckM#UuKFYP!k<>WzV0R6WL)&RrH=lg`eNA^An@Y2w*0~s0F_SFX&/urV<-w_<lD%dL<&E_sL73M;5^5itg4OsO0&9evk(ic4$/PxgB1RvrI^4TnZ@/Wyv(;to~H2o(PCId#-ArIv)15(R9GWyOF0;rixYx!t188/pe|NR61;I>/e*$B@Ty4M=$`Uvp;7y%U(3G_D4CIkXI^yCuq{{gZ6O3o)QRr=>+2gL)XF7zeofj37E^C|NJ@/(tN=}2!PAU4kT_xkU{9pT~%64W#P10FRH0~FQi=6P$0-aPNjA`%b/KEJl@4(NXt<m-Ge+yT%8!sgl#%FQ3h2O=J%+$s3n1rYu=4&e_U&+Rb}69)g>-rfBm0x;{@4EY)^_U*~9>H{+b8us4*D/MY8IJ@jA74+=0FiRWj{zc5xL^9#&5FtM57`@BS0RGtSDFGJ^AN9H)EB4a^`td9nt}g4c+~_bFwL#1|+u!K!C<v1L2-/E3CcY980`>FU2CrW0B=|vz{{8JZ3;1|0(DblJN%$7dFnTG|9Q`c}8T!u9fi-e6!u-a*>FS(K^W@|28v-0OCN8WV86@%nrpQSG/>oDj+6bHHC++z5{wh;-F7E#x2nQJ*H_0v`v<$^E/PWk69T_A9IMpFrG7$/$@H6!~Ezjxdm/f~&o6_7+*y9taE<|2W;L>zg^{4b5>*$0G<O/4z0v5B_G`}qt0w4VI1|QMQA_~%>813xx6!r%=H3RN48rquZQY^z52(}%z*c8-ar9TG8B&G-k=f;HRlByBh;1fI+E#$oNJLR&>#QjDH1pN%@q8;6ox+4DU+YcQ8-oJnD@o81<;SP&Z`@#K7pzhc7QxDwn8js2E3@7)>1wkb$BKy8uFZkWZ@|gbs@-zI<HM}6y#wrBhwjMPr#POx8Ps#hYJufNH=dVLr!#T(wGb!lTH|5ybD*WtS{Fow1r_l4Z|Nq+Z=(c9`7~kvn_SP-p3)<_+#^|K!9@6XfRXN^Z`4-^W84CRSxo<$p>58v/|NjB`x)A0x5WU{w1w`~3<LwaYuoLtK#ijo3&7}nXCoSg{/0Gj1IQ$5^/6N+*{!hdZCKMv$;o4&&5gX|fH}1splEnv!D1R{s83_Cp5!g`B1P|#K{y7K(vH-{g1s>3z|LYUL<<k2;6x`/)@A1z84iDnq(>0Dt$OGc_8YRQ`MgG`e{s31C(cQ/I`v;qg|K|S+L-qjZ3J~`O"
"*7&j_78E}L$0$26{u/g4^gGkd/T8QAK8@qf5Pv1KohtVj(d*I_^E1)9<o9DgSKQ6d/~o9zE(#vW^)fssxAoE&#TDeSCFA_;)ehst)bjUBoG#<3{S7MV;*uI(2<ppE85uAO=dLtm67AvpGqR-r%/X6F7yJ{hx5O*+2p<u=8$uT)3@Y^Ja2ht`2kRg8644MC@8{165gHl;4zU6344f4S3(zhi+)}~Ulk*uk8Zah5EC;hRK;UXS@e2n2@PY/+/|U210ywr4+W-dX*XRQH0tXN%4g=w$6f^t&0SM4C-WnYU87KWK1g972N$nOr^%eFaFE`~Y/1Lxh@Yo9q02MmFKHbmO-3IpuLmLhw2|+9(^%wT*)&mCh>)dN|A>6|O_tvhX0t1r(-$T;V;Q@j=9mwM&8_)Fw`2#Y{9zg2@>/pL{{tOxW6v5/*AQ-bMI|TUxDg4zV^X$#*76T3|1p4>06(c87+wi#<=@nrwe;}&^)g/=b;w56v>jR^48xHXF/}QSo`Q*^}8Ri;r5Ai>)w*%7l&/9@^0}uKP=/M@m`26G48~HXD`57!E6Z`7}x821J=;$L+^Ys(Y`|A;E`zQ;_G7;hx82Ir2@!0O-2Ho!#^BWZ}@9p{)_V>V+8P>j>66DU}#wPvE_Ra0}<hG+r_e%pD`a%Zi77HNS^7c#A+ne;96CdE=E+#MD_T1hlCFT1z>B_fyzaCBH-xD;p!3+HU&=!{`3ozOI)3!JC*X/$u_7n@-0LcqB*WD8v{#zV@&9lSR6~Jd5;{YjW81wW<-|-ve=Gl#53<B-!CHX4u%=nipU=NERTHQ|d5a`~(5NEL>C-^GR&+7EmsQcsg0_*btp54SM3>yJ@@z7cBQEcDYCeK3p;0R$zSR5Af=;;DaH%0*sBiZG~%nIijSPMcfI1K|EN$A4x8bs4U3C;QDBj(=K+XBWEH>l59lNJFcV=0UI8Y)q<K/}f=^r|F0z8WzK@y#nI`_<LX-3S3V_v!TR(Gv*SC*Zg53);Qh-uw{LyG8747a96X-R2_zDL>NlBisA%0rCm!AT-+!72^&97QQzK-qF_SF)RTR@5%D+I}H5kDFO882j4a6y2SDJ/}Z}W4F4Y^AJ^01)ASnpCdl3+6DH@|{^k+})*KA}8uU2#A>4zKC/u2N@&>M--73iC{MHLb_}~%!7CjRQ`|w0D1GeuO0PY6^3rQ&a9|YqB4G/7bA;yMh9s2Mr55@ya0pbT221Et_CvEcx&hpmlRTAiv4&1`H+WjWG+!3>rHupv_AQ1Zyf2X+zN#+{kLlSVpDgFK;6+*z~C)Vi(=pbM_{nslc/@;WW-b5fm{/RAeJo5A>^2qil`!WFP`}9&bW-s$LJpcLj!#f}1IL!d^7~J+E6b#G+QP$f*BrgICS9a{r7&!RdF8Hx6=eBa2BLV/ZviLg);pk*w+v+~rurc-d{s0XGBsL%sGxaX8PTA`-$NE_6A;hvs;@`hU*AV&T6Y}da{tE#>/VRP5B`FH&Bk=*0OcK-h+OqFE_^e9yJU7#1$RsWEvO<ZOvF#M~7}OFCBMbl&<<S|@03)jxP_>`4UQD+@{yqSn5pXcn+t24`@ZEGG{JPHC^!^/h5&HcBtSR^sE/$zcEdChyrVm7;G4Jm=6u;uN>$ad!$rtay&B5P2EiOF_;{&N|2qxJoye1742Sd*5qut<<{O!Uv^BQUje;%IB6z5Pf90kuR=bw){-P9SuGT08|Hw7g$<>xGO+TZBl2-d+F{ec>~@zbyD_{i}43FPn6)ClhF8W#{51{L!q2>8wl-X!-9UJ~)pKk_K<=Hyc>@Ygu/<;op$7Z=#o_zDOZ9W*Em@&z$0;RT=i74$3a=hlC5`1a}rKL^hW@ZRnj2lmGf{RagE7x5GK1qm`B_v7^)_7UC;1L_a{D(y2F%)wkX3hD7091SxXxESc<DEaLqI5jpD6wgHd02>3O)j}TqC;EgQKQ^r!5Hr&HCiKu9AMhOW{{QAU7ivAE3*ihF_MG&z$/e0I{13nQ;+AFWPaoU202&iG%/eSwrx6Yt"
"uTIF`9Q+6P1tTc%NLnNZ#3K*cDfA08;nJNpe>JV|3&+mx{vXQN#T*+g_uIz/@5lqm65H>cBEmDn55mY0><w-<w-XlP))VN%KGZ4=E)+GpunVNL#1hg6GaUo+7Z|+tB^d%82NotS*yY*}x9h+nAs!j}4fPD)C-mm=Y&!fSsb}%l@$itcC<u@2;ns{K3;1d*1S9bRDz/NT^CLR4+P(b=z1d*&6ylm3FD}{X0Mq~R)dSn|w66vx-$=I6@8$GB;hL<p@EEzz_HxoqR1*6-/K*RnF!!&T;>G1sw0~RK0T)*A@(!$58RXFQ76kS3MV$Y(_O`X$1w{Fe=q<`E`K0<^KibEsl;ZUc(&x_&wKO3TDbDJ{J*LP_Yx~7>`q=$0thwd}3E<cD+(;b7SYaSNkJ9c95<9xw7Z~aT_$})6U){K(0^/MM8{*f{{_NA*IR+^Y)C=_IzYqHv7b^PC+FcCO8rGk)<jHqf>K{z;=G0V=sKBBU->z<@A@m#Z/QRX3-9ro^4BGS${=DfU;h8!o>Zm;`@cs4V0qpP^AoZ%->zP/&`PBRFDnr(x{0k<M{S^hm;2E1*Ef>=>YCXvDPdW_v9JCeg%n9Jz|L`Qx4&T!PF6!;+2H0mlz8Wkb+w;Al=hSRiAj|iE0vi(bTLaXm=k{Vj<rz%_%mD07H1SKtE7kqG3;E98E#db^3jYQ69LF!>_PqTE0=2js=&v06E-L&P>GNxK+4LPH*ZANGOw(U37u)s;G3eLA85zkwQz;GU%@s4^_!uoA9^B~q==$d;f&EAYNa5!7&hQ8C/rzP`#{0(61iuaA<M4@J(;liQ6BFLyM/rkE;<V{poEYopvM/dQ1ShuL{#CLRLiE@4-yzo!-|-Rq-snX7*GT^c#4IKX1QzBgfj-AM%=N4r_w!o~2QAt#rPSC9LG%)vs+9Z`AJ/fo`0lhu2nqH44h_=S3qkAY)#<m+H478O3mN|jU;@`3=Ky4na1*A^BRS#$<Oeb^BqtmM1SR`7qSiDq)&$G766c<-D/Ffm>gkbBChY_7<m+H$RszgC5FHrg<kDX_{QTkF@<ygQRp=j^D+Sr<{LcYH(fkJq1i;37P1+9kzXlsYHr>ww_1z)q3R3;pBupMeFtEMJM9SI}5%LNvEVJsyI`H`A673N><GIF64->lxFEC6L<Su($s}O>;V=2QWPCh#G8o<!N^sx`>$^0N5B`NGY8z2<t4EFvNCjs&K)/Bme@ju%d)RY1-6{zv`4@55WUM!slU>OHz98(fQN6{Jv8YbJ^*IIuI#S=Wr5=Xi<$i(IJ3kxpi4GQ*I6x_z$!T(GyuJ(Is!W8{G#Vj`t6#X1Dj|1WJ${8E+m/^woB`K2kBhUK;>*KLVE&nkp@+my()%@<z^w%ov+0g~v/pH7G7#$D^$^7qn%EKz;<=ZNr=;t{~+~w#5Nh%Ta{2*BL{R9OpwjtK`1O=+*G!Z8@D;t^dALm=e2sHHe/V0q(;oXK/H/C}w;@x5u<rz0l/uz<&Df=^s2=<lg1QGQ-0rvQK2W1H$2LIXn6y^a_Ip+cGz~#Z;3-IFF=@^t*fv@uy>JWR45A_rRDp(N@^yKsoFa!cB@BvD++bh4&EHVQW6B-il5Bak07bOiO0XzWA3H%1P_!8hK3nI>n4DkpKItq6k!219^5&|t1<)(=B/s+1I6g3dRAQ;n_F%G#O&dyQvR@M~^+ua*t3E;1{AUDVW+7uG^<*<0tz%VTV^W6hC-01EntknVn_Bk/lL;s4a7#15b9Tx/LOC;nCNCEf{F&F;L4eZu5f6w^$0`$8N<M)m`_b};s6xJ8y^Y$PW*5SPBD/LB-8NRzJ9~0Eg3DxKS13D|z_|z~88{g(1t}!CD65/dI|N9Np0{tuX_Ps#q`t}O/sUAHDzU+Y{FA@V8Ag<W/10Uo9;K_7X5m)#j`5g)R3+&+*<SVq4NdnUm5f~f~Mic<H@F+O+6d}RzEcXmJ^T7A*@#Qn~_4Mu31/Nw@z}5EY-8ld-Koco98qD6>(IZ0W3-%`qCnOo_>9}N!3jh!<"
"{TuQ(=+In0FZkRpqW{G*Hy8{HKK&jW9sNbd<@lbA#sEkN;IOwV5d_}zE&(+A3+5~92Q~aN0tGM/4dNI6<F&b|uJ9DV|Fr;)Q5+vg!#dmx1^emw{1dwm-pT3utj=qc97f(3BGVE6Ara3d;_QrR{|E)%+XE#2|2Cc^D>$a^0`&9i0zN7-DEsdc82sM|01)Tu4LJrJ-1O-{@JwOqSIai*@Cwf8^C%uG<kf6#Wb)$gQ|t5!{U7(_69ebi0{*@)0Qm+ju/$w*/lzR2aVt4N2+IF9AsR~p!PXHJ3jjULxa8dm76}XFIXwEoXvrlM3D(H-Bux+);GUgZ5X$@X1imN~>DR841I^<R{{uVd_%I6nHS@&)8PW0b6gABG+Ydhp0rvMK!#MyL`uy1e5AO=m`}qACPW1li3;(N6>I{cptN~FJ7uX<N`rYi~/O5&D;M#guA@dFK+WHC(EhW|t(Ebo(FD@lu^%x%!@9Oj(Alv-`wg%e=@%/zq@FFiU*`N{r_ZRW~0rxiRC4Vw9C%Enm<K=%71o!9b@9^c)PYU|$F9XpB7vA^L7%&3v5j`p1E!_V7@Er`nI>EvC6&LIg`wA%~@Eg|Djza>`3Evs)=5dzs^CG`O_oV3BPZSpf/u9nN70~D{&b9X)-uBuC4@v%q4z3yk^bz$nB>=m^Ar!m*GZn$N208H|0~);86Ab5;!Ts3lMCJ7z59A3X<(s-dGAcY8>)K|G_VCmG^wibs/<0GopY9jf%f;NK%k$M0ZW/jz8u0BO9xWIZ3<aVf30W5w)A{@J1+&WGe{&xWZ2LAL3R_0c^0f=R3=G*g9s=FT9QZu`|IicJ(FFGg2H5fl0rU~=^ydZ)DIw_G>eZcV5+@2X$r1JC2oCgr^eqD15cL@4@dEG|-uBH19~0@v2@yo(!YDrR#WxiD=ofV=6vz_%3>|F+_r=8z#_kgA>ack-=I%y$5+>cR;N)=!`V2VHP5}Wq9TD^>L+Com-yAgwBNPuB7eXS|@#PTL@%|Y2!qpbo/x6m<7YqUh1S%c#KF9YEAMpYS<mqTt_!%+y_W~Q_M!>O;0MG~kA/LQU<I8Z0^$H^b#^kQ@)k!bT#OS#UD#8V|_aWP>`I/j5552h7l`Q`C0t(t4=7wfX#KAQ=*(jv^X8jpGlHL3fEMR0E9y*)`5DPCV>hm/lBVh|r8r2U;56$G/;M+8a/WA8TA}}ELzrgV^BIDT%J*5n@yC^!x$B-2CqPjfS44K^_/WHi;*#8<`B7Gb;;<Fxg11%6E1yAt@-vR&ID&30)0S(su|3Dwne+L2m2w))QFD23p93a&C1p>mA@)h9S9_je721)222P59A1ojLb_|FF4>+Gw4{_C=q@81/fJ=U%v{WSjg$Kuz!|Mnjj;07=a^YslJ^ZNY%2D}p2(oX^uKnoTOE#+0%7%=+b<<bI@2khPD^Cs-w_w4z$_t*Tx2mlBN/v@jb`5hY!GBg1n&IJ_^6~NXdOK<GWB-ZrK|Mcz~&w&*K5l#^y$Tt>dMHcK$H1$YL<lBNX^Xt+B3jrBD>->hc{@3^<ApO}Z=oxE$@cQPhaW(@8sk}SxFzV6(=>s}5`vMv^)%YgL-McwE)dK=//!5TTAqB`PJM0Kj_`KP<=DDRQI4;xU6!-lWH0mR#+W;5J^lJMq{qY&=;pl4WEGLrj1o_FwtxOm4J1-=Z0Qu`1Isx+<1QYZ*_1^TX)YRGw;m1^8>Aj6e4/TBrA`Jz`0Kg~8;=i3|/{gfK7#j52)#36;G2!|^2h3X}>A/bY6y((P45-%RNC#K&-Q~~p@ci<v+qoIg$@<2T*Zwy~5$@au==>|$H2T6WHc^nfEa(31I}X4d`{wO7GtA/T@GCsD69(Pr0QDi)@@5edFE&p94ipCT@e|k+QRf!uM)3s&7}yT|14#@H-_k-z<m/hVA;y=/N/%sC@6g@h`X(YF@>;#*5i|;*-TwI-DftT`@azB1!VCX3)%^nw4e)^/Cq7#RAma8a^dI~nwj<rZ8v*$g1lj<WQwk9D2j%Q2HUGfS>-c9V`3EJ;"
"`&-<y3hL)1/{@XC&JXsrNAeZm6Adx#_x=u;>^x~ZJRcD=8U_C5{T<XX3GN3B1ib/u{qWV*_94ImLGk<4%ii@k=mJd<4g23S{RHUl0}t%t0B8/=8xsK2%<ta(<<|a_`|-/70>gnRG~4z12+_6>AmjoK<Qs5F!1*bt9S_t(-3AKd4fF9lK`#p2F-ux1{LV8G`|5$qA`!/(%nmlS6z2KQQzs-fEhru)$Jzo2%S@|M)f&trCC)bo2tK^@^DpWi@(b+P82sM;D/9t9/^-L>AmKgEK>X1Y01z+<-oXX&{}J5JH5vOI9JQ&@2oVPh{NdFGCdupXz$x1W6wVCc`Yi+190vK&_9+7o3^5KD^9=p2<>Bjh^t!qBzY*`%@-QSG3E2($@9pQ@`QZ8f{7ned0NDNY#_0S20_7A2ApZaNS`{py_0|F)-y#9o<</~/Og!BP;^A*fCil;-8|xk|!3O#R-xALv^B3Vh>-}^qFYx~s/3F&ewK32#ssqE*;udu{2>_uw1M2kVIm-MP1YZ5c2tD`y78uR${r>~#=Mk@Z)Bhpo&H5DPPgFC~5FpSX11U^5<AZWmGx@=~J|~=<D%-/4<IScVBq{m%|AGAfD&s<p57)/e91GC#>*;PM>${XZAz<%S/WWtZ5eXy~54jWyFbLrAC/A`~rv%$1;<p-DOdTv3{Sy(%>BWt6CG^%1=dz`L-S!/78U_iWy)!)$^e@/~-vs|M4+IYK<or}d0M`-~_AV/~6Bg;H/u{_#*y0unFVnOK1r7ig02Hb!7VQr49P{$_KJo-A`<wI`7}^g63KAzUe_qS!2;#dDD^Mir2n*XH>VJ4U4A=G20`@GyM)ue`=@5@$6ev9YHS8TiIU(5L/StWmwKDkrBUK/=${zAY673)v1;uGBKKSwpGE3;/$OR>$_UGy#<o#;/FZ0$4=H6;7`o}RV$qyx(&l14#5&Y-//6OC|`^*6S*8CjN>*1a/6Dh{+8+8TrSS7dFW$zpO64gK*+TYAA<;x2V8lFEb2Nm;o</J5/&@Ty)H8Bt9C-40ST`KAk85uz@0tz-A`bdE!D&P>c*w7sc>j+U#2uoNt7}wBH96&4IFZb%c6eQ!S*k~8|4F5g<EiLj4FYgZ$KQZYS_s/v)H{Sr_vEQux5Jc4AEiVbt8P6S&v+Ewv=H3-(<o$2lGsH6d4}|S0QY#270q7I}<-d+W($(7&^$0Hs3Q=nLOy@DXGSLC><qoGu6ClRfJ@+#y*5=gs-2K%0=(vJbBh(aI9LNU4)8!Yi-taL38yM0W+9mq=58A}~^$/8PH0%}7DGTxg;N6#R=D3bM{dWi+A11c=<ONO&(<yWF3NZ=IK*%KbwK&!PB0m%uL/Ug*88a/)N%S285%A/!^#RZB;ITtj1l%Wq4jKN+_2n1H-1zfAAs7>U3N-l{JLKmx4*;&=04>hb3lQu93hn$3QX%/E*c0)+9XS5o<@cIE%k(~4>foOV&+ZZ|DgN^@(DMW3KqvR6%p~Op$=%olgC5fTIPAm*^usmSG%la_2NW0}/ub0n1LHCR==l$#6$;jz%P8/N{T}X9/qK`Q6$%f3&kUpt5fu|2Ecc%m-ThwU9oAeQ`W4&C3+^oSEHFOzTKT@l5z5/#)Ic2aHv;Cr;@(!Q`8fvn>e+B-9^#r97XUL75&0$q#^6<J>DYd3{rmyI)5qH_(L((0KrR{_QvVh|IRgJL$PM=O5&K9HKOpxVT>F6}{Oa8tKH(Apq2tQ!`Y{Ol7RkylITRRy+!puRDv(k!$rHyP1<~6N(}DOh0~IGl1{m4$4B#04%}YvrzqShk;orL~D&W%5Si%mm2o=cN^;MW@$0IA82p7fz/3Rui9tj&U%|Yv3zUxLO%;>J&@HN&O!afS*6XWX-ybuAJz>%%n%KaG@{o&ZT7EAy14i@$)e<y+I`fk1e+Ak*z=X5+`eCz2l_QCwUB|;j3_u$M12HE5IU;*JQF4IIn=lN_WCq(HCF!S*$A_p89yEp4L8xIZ/(D6P556$liFzzOSG8ZB*`#R(FHzYmKz6amp"
"@88!QC-e9q&gw>L$teW>hyWYaAWRAp=&^2|8~iZHE41;o*9y!P(zGba*5voq>Hc/sw$Ih)61yJl4hYa80Nj>wT/DVH;Pa~@CnnI|8X+p{2(&#5;qanPGWR_A/pXKW`5qwW=p9mR@zyUN8TJb+D%I`u*c$KvHsBxO!cF2Xs&DNC4k-A^3<7)n)W{XZ+X_u5|GdmJ-wJ/OjtcTb*$xr};44`XlQZq*{n-}r`<3Sy91}4L_W1&l-8c*{pv&&eMGy`c%<#klEcEmB#KA1X)U7fz5s&}<6x!Gw3h@#aMhQOm7!VqcKHTZ@F>im~s6iFbZ1me64kpA8@YOyZ1`iwf3lcLCHkv%E-{q$X*f9dZ7slljIO6<u3Dp$!GWak4A^<*;<@J+Pt4;Ok>$=oBBmh;#1SS6)z#7}rE#>#lGrl7X-_5z~84Ai3$`LQ-6CB$;^CBDn-0utC87VMU-|OSR4PpZV&k6zd>hnzzzO>Qr<r`!t6fec_8TA+D86+w>(j@`c6yw}R)DAJg47TJA3B4x@*B8vg=;!aH@4dZSA@u(fw3_(5NCPao<>cr=%~~Dg;OUV!2M#a4I`Gux<za_A@DB0h%Q#!q(h&U27#RfYR`<Cz66O3l@DJq@8-eu5E)v((_3XYlH3G~D$|m3mDCQUz!z(l/^6c6S3`/q(;Kp(P8td%#!9PLR`WV$7{_zeJ7aqw7O92HEAL0+}EI@ZS5cV7oD^bqw_YD/q&Lif>>;W)h=a^qFD+VS_F90wZ/n))RCaLi+lMLG#f6YYY^xN_W^Zgve8T#JaOe)m%^$f)I;>|/sExiB=`se=N>)=vJ@m=<s;o@d|^xOJ58Mf05`t<9n<j;N|$_wkw`V%k{_XhkU6E)Qi7X{-34<)HB(IM^I;NLb>^CSNr)(|mF8xHLd7)~<Y!wDkvGvwtI>EV+y5iGd<I5ijg/_CdYX3PQt7V<cfZ~7(!{PtQIKrq+FH!Kz/=>9oJ7V#Sd(%|jEN4NM>3K|&RCDR{m=G<~O1OX-bNWUN<M71yU)%6j>(=VY^Q-3iL{Oa9b|JXSHE~}qAGUfl-0QT!Y-V8P-#;r/Y-WzD>3dsK+9rhm}_E14H+tBE!-4OZ!5$)p`+d4EgyW-pxzfcz4`$8`E<gZsty8r{(-Sa8#I0*_c3E}rPR3+jc-v9p+`Tb4()Wz529~1QMB/W`F7k|D$*(UeO<NGK>F#sv#6ASZAJa-Kd-ZJb7-~BcC{|)T)GyUWgSWVvN-u~D19Q)x3B^o#H-V|mME(jLo;O&b!;J<%LG4R>RFWC(cuNwRK*w+mV=izP-0^Q*V<K2B#7W~C/6CN<g74jGXIut_-z~U1b91!&Z=&gQ3{UNyZ1vCW%8^!-HDHF2Z3m5>f-s<Jr(enuI4FVPgN97eW-N@|<PsZKp%l/uL56l7v2G!!wA/bIFEb<PTBuV-j!~X)(^BO4K+vyl0)fx9uA%96OD;&)a/hzl`0WAb65ATN*OynF1`!>AL^F0aa*xf6|6(Gpn_^9/(AmrvC*75c#9;CNC6Zj4WAKcjF9_uscycIMK5+j-4_}8-/+ZjMuM&akV0av)(@Fy)0TgMql{1XJ>*(BvE^AX4jClmYg1H{MD-}~g=Vm}$q`2G>g/qE)FKjHfJW(FJ&f%NGw5!mqq`6~zx`Pn)F{r&f-@Ba`F_VYZ`/Xd0R8VL=|3>j)1E#M/c{}KuyF)I!$8YT2A5#{Li-WbpV@ZS|GLJ|G<^Zf|oH3st!/~p*i_8&wW5$g!>#|i<e/wuR78X*Dv``hmQ|MTfB9u^fCBLf2a`4/~Z=-hB#<oZ%g58MJDAtWB|)bJ_z2Fd&{9SsoZ@B{MG5aZzUNeKfI1oAfBIROGD>jHT}/|5&z^N`ZF`s^0d(abFS6xzsA^t#gv*(4VTDo3UcC>x{u>HTg)/uawVuL$@d_5Bws)iU;|HUJsJ5m*TucmrJxLizpv9UvbU@EjmWGZ*pF3k&#+3=7Bp`y>nJ0pKp~NG{bS4G!Ay*y__V<Oz6R)gwH)F9b_9+~o~E"
"<>*Rn&eI0&(CZXo5$K^F{SoRbDAo_kKvg66;=4>%1{>I^xf1g1^V_A<f9&kMDe0Fw9n#C><=8-0@v|;_*y<C~OA{{<1L_4$rw-Zd{~/R5DETx<Rm<A3{W9wT{ca0A5(^AO17GtI6YUY_5e7Ur{Tm4nD=VJE5JKY)=!<GU{RsxGOZ@lc/_%@b>DIK+AlJ+V6wNFa#oH2/^6kk4A{*#J*bu(a>)38M3ibR96fWKY;2Uo`COy{&3LV)8TPYX~6c`3GJVW$DPfbGZ1m5W<A-^!fJMZed*ZBhMD5fRa+Zyu^5m6WK*h<&);I=kV>/+hd6#@|V;lW^z#2NY1zW8$i>KAxbtT^}d<>enILg5he*7gqO^Zu~o9oPmQ=jK9tn)W=yGC%zh)ZRz_GPDK=M_TkH7tR=GBn<bM1oG779=Ku0/|(Gf<Drc<IQ;tlAlRxn*6J_x47wE;#LfxJqc2=;_1D$=5H{t>-3Sr_uj3^iXz}{_CFbuV`rr<N4;z{VxamB~)Xp|f=K{)e/^8>Y/UfhhALRz/<$z=O^8V8Y/W#J/fBqCj-}rLOPCo)t)#@Ec8NLVMqy$4H_5e4~n;J~>E&Ie4_qeDM1}z-m=Im~11RTaR81vc+;2Nwp`vgDw1UKNzDK7Wd5F_Tq3c)Po=_W)C6ExyG0lLp0K+-+`7!m~L8r2!^;G}sjwf_bye+w}b2;5)m-t!{}E#Vyk6=Y2R3+C>s^fY>*2p;=;67RAsDi7~Ny%5r91T)6VHsLTe`~^e9(<8My)5II-3f>=UFya&h9v&VM;stgJH%`kFGW-V(`Pm<@{|W&f9qtGP==4%tUJ&8n$P5PA`3={u{pAk)^$0Zm_y6%31R~<i7B}$O+$r>^@A&E1*EA^cD*Qh50s0g0BO)jw;ub+A^&}n_$Nt;23Dyex*tPNx{o@P<Bi|wS67T`~@Bx1y`t9Ti4BN{51KH*O|LW@mE9n3h7zrmd/UMqg1r6K+_zDLZ03i1;3/6Z{{09OF@&E;M8Xp%9>$#au@!$9XCG8IA_bn0t>(+u`1QjXwCHxm9%m(@J5O5(M0ptc1+#@0<yHpFW1~jUxCC@2J;Lwg#6+#^C{21FM!Se7})I}F;s0n7sEzY+Yof<@XCFIVf<DFThw$3T)/_UyxA/Sgt*B$Hi>MTrrHXc{/N&g$41)/6>u@&3u>ewYtx#`XI@Bi(@{O/As7wZ;~ryL3C#3>cGDNbnL4s-HVe=ChPLov_Q8xS8W9Fi3{@z~PS={AblTm/kUJ>iZB80Z}M7CsCY/qm;c+js6z`o%aZ2kGu2=<WAO4La~V&lk_R9sJGy9{^jy3mp(177!oLF7O@}=G!EU>zR-v<OzK>75DV{IK+nd8~G3`#p4kp)!EzzsuTPH-_ab>CBO/e9W@Q/=k#}dDdq0@0U##oEcN~m{l410=FLGr#_bU=Ch*N25Ze5>{>*as8XpD&<fm6aBdF)n+Z6CD5DpFKMl&CQ>BU}U902a_-{`3n9s<UtC=r>(8PwhW0Oes;ulo7n!Vd2u**x>j-17;e5C`h&6`Kp4RTcHgJp=j$*~8%GC*SfQ3JMSO)k19!74xtnAK4B8>iKyf_60O4@bB}s>{(!1)MA0^`2PI~+Q<do9R&cjJPJN5{`&yspEy4R2s9SXGClDf{VNmtD^M8bDBjK03&g3wvAcHr;Ksg<Gczhd+SU~y=kKLO1M~&x>Ka5q@2D8`vgcvb6!jP-7!VR0=l_/M7!ol#9ktcm7%tih%OoEA_%RD5N%9aeVh5@Y`oSE~7!CZ&4(8zx8vW`12rS(Y=jnAs_VEYLHuV>g`DQyJIuI!8{VxCz4HMZK^1/8>`wk!f_96<b4(JX4`8VwL|0%8`&E^gP>E(r152FJOB>;Hte;IEU`v&+V/;FP9*eUYL_}u8x_~0A}8|KtA2hqv_=mLZs{toxs)FIs3_Ynf_xf&447UB2e7!dat3;&oM4iYro6%F3^1P(ar4F%cu*b5E>1RV7K`VG$v61@rfz7Yi8*Xa5H8Z7)42JGrn5$qHa"
"92)Q@@&m{d{QVvK8t(4v2OtHH<{OSX$T$nv9ajY57uovqx!(Ty(F@)>*Z&_2Lm#FQ@/L|F_`uk*+4BJ>=katg|GVT31rGw~5#Sli@Ja0/HRLA>/s!0aJ^1koo$u8R_YDD|4JQI5FuL%(0n+og=9qB&2Q>bX<KAjC0x%d6wh}ls4+i-FXMgp_L=C;J^8~c`!1wd~C;*uo<pfnVKMmdeA/(ZJ=j~TW=g~-Ay#WR+@&N;s77+pi4&=4ZkJSSn0G{U11K9L^0RKHX{|O}l2No3#Bl-{w^c(&-`~)>h-plg6YufEsrUvW!Ece$M+bSe18XXRG11<X%z77-~86*1xLJ0}+Of2&1ML+#3${-g|5(mmw5cd7W3kxg@5hU{Z_5KJx{||gQGcye+Em8C-!|xy58G+/d6Y|oq&&p8><Ga0m/<8~R6hkQCDODU)0UO{L%t9t=*)7W-<lAp0H|FEx=L32{{pIfX79za_zcS>*)$z*j^whu#x!)Y=/}#_l_ucf>Q}+Ai^tbpA3FX%A{SwV7!WI(+;uBM7E(S6q{@48W4/lER8%6XUFbw@g#{Bn6L({&yIvwZ%3LV_{A14Fg2>QMX=)/{5@bldC3m51){{/#Z4J9Aq5eD@k^U2<zANI@h3mf7C0}cfE<koF=2YCe<e-`xq7((UY{}=GP+_)wH+xNNq0tYny=f!YmDa+~>;KQ*a|4%=;=Psyv0LP~yBi8vUE;76s{v6~9G|~`W&k$Kc(<8;lIUK;/9|a=h;onPZ;0z<^>&9JR9x=+kJOAk#8qE63>cZeS5D3!j91$7+KNlf>^A+Y2CqK6T/2HSo^z9h-{m05dBs>TW0!+pz>H24L1xYsAD4z2j6#oMl`7loJ{1P7S4FU2c`Pbk*w<5_E2>NO-wbAno0PGV$;laa!{@M/R<@b-H4ehr-AW7N-<R8XJ/M)uI+wk!52JsC1+BgN+^To>R*zn}w1t+HM-MRn9@iXA/5&G&k`snud{qDjgD+mA#N6h46<_D8+(<G`7CNJ3l{{8&ysTUs~<M^mQ4G-4HGEd$j+W7DJ5ECE;`S8`t60_S6<G4=}^oiXb6%`2F79jc}+|%=lDj^#JG95S+<;NRM+6@oo(Zd!tFB~H2|ANaY)k^^<2=}TW6)>{qL>rIy#{>`a&hrog+W/T`0QpPVf!+!J1pP>{*V-T)<Mb~G5I7mx)/U4w{S+w+-`M5|=IC`l{R;Qm3=gUr2`lUz`RMP-+U&Y2M%DE4OveH0^&{_512ftOvj8A7;1h=wz$-4l0L$A/;O&iQ4)NH_(E8jW5!B)zFZ98>1g`k+0r<V/+{z{D0v+bl{tWcr/{fH@zY7)E>J4ROFt706{vqNb@;0Rn<=GlwF6H{*{SMRw4F~rFOE%v7N/=4`A@#)-6(-jm>5ouY6eKm(#P<<WIf3vRCG1K0=j4AN`TZLi5#}<r@&2^+!Rq@k9=xFt!q5loxkr=9>j!#L-!=BjDjMtj+!xx~<knedA^!FJpxyZP/>Lo)C9*Uj9_9)h-A|;4%GR#~_beCr1Hk%e6$%9HG!iQbBHqgF94HgX{<Tv>FBl2f<SS`y1|<FD69o_@/_0If&J_5;3nUiezu>yK!N<vc3H=7F&Mn^Q1R^6F#>az95ZxE%|NS1p>(^3r>/Z8$$`}Da1vA+J8Y<fD3;K^C=kH2x#|+*<^Co}gHx(Go)X5a|H|f>bKKn8b;{#;^Arrj}(9`J<Iy=Y$<>%U@5IZdT)&uu0FYOTM5x5}5/wRBI{`l+%;~27|<+Ei~74h^C$//I6CinIS>hiHi$^ZrXCJ{Q~{00v5@Y)izAt}ERO*kLPEe0*vp(=i`0o2#dtv@Oy9xXcp;j6iEuGZfL-<Gp0@!XL6AoUBUmlNms7u9SM04`=r5)9VnKwBy$9lXyCH8K0a6%Wkt=sSfh%YnBQPsa#9<L!e+;}@Oh`p_xzxbGqi5zZIW=H8}3B^c5R4iVY<6bTdTDA>#C^b`2N_6+D475&5@3jxv>@F@8$8`s~u&+Y)nEHK^JITWlO"
"BpEO*0_(-HA|3z-47|YVGael/F&hc@0TcQn@{|ea>eaDA/pj=+AL!J`FTVfN67LN2{1)8<AygL>xgzZ&QW@9`@HhMgKLz9#+J6A^68F6tOd%UA45-TD=LCpi/O681=h0R_2<ehE3mg!v_b>d{>*-8s69UHz>B(|S@tYjh1H}8%9=XOF*7PR%Aov_u(g*7O/}ggg0{hqC2lC7QM+_1B3&8dP`49Ih_}vinB)Tvp/{ORK=<xezANV2G@)iH|3KsMt3gR~wAg3V;`Uo2667A3d^+PlZ=k<K<ME3eCGXW0p9VbKC-xK5|C1x*NnF9(48W7I|4)V+^;;6;}(k0d(i3<qqBg*D2`}Oe#LhRQU>dTUJ-qHmEf%qBs<pVb|G2Z>VHXS_c2iDrqEEFQ1<^8ZW;Sg9}1o09W68R7C1NqbP0BAdi9U2)T4/b9f0Q)1m7Ze`/=KY#{`UlqpB;K;dYs~-gC<~w/r_cn#9rono/`+|p/s*5x(h~3S{{HjF=_-qT67m-sCF&L@2le/|@FD8%5#1IH_W|$L`RUck-s}m1>IqJ92Os6x777kULgNYl1pNE~BoO2THEjL%G1}tv1MTx5%)rSJ88!Yo{00OA8}k4DC/uul=>/BI%>/`jC@KXa`pp06;O$Uk>b!12%IFUA0RA;(EED%w#UslU=Lk|Qkr+K8/Jy+w4wS/a=+u2(SM>I{Iw;G>-!0AeB=vUM%%SBe/NDDW|3k=Y2{AYx)bL6yKpO55Z1}kkBqs/R!6f|_MOWm^5XBJv5>L3V4lFt/2Ob|j;PzH6`1s~A|Nkbww+r=n)(8f/;O&>~sH)!+HoyDo1N`hg/VcE*vOMty5CSF;%sCYdNHVo`E&}*N+pfk_66pa-LGK6__Xgqf$Weg<{sl!52G02HX9ds@8RzQ{(/__W@%QuW*5>5h_rO~s<;4+!D(XHMyZ/0Gu=z~_^)m}%0}BKR8R|/k*X|Jj2;#B*DLCfp3lkl|%0mAu>e`Sg@BYj#`px=q<OgpE`zNg%/3gdM;_QM`6w&|v2O0n/F38gO`4|lx80F{-_7>Ww_X!8{1pn-}_4Vo}y48R94yWt*59UAx<gu!k4F;(m4*47jz6sO@w+kFk2PWm&{1ZI9J>|kU/sh7@Im96R`z8AIP4dJ08UgPk1qnE2`5n1R>IsogCfn))_|90l+TRiA2E;41BNW&u#Rnn{2Flqt^T8Vx*8A/f{x1pc`Y1tE;n96&{Rd7CNan=B58(p1{r2tz>l0&k0}<M/1taAP@DKnj!V@L_85Kt+{q/B)>f>%6`{vsT/O5Bi2b1~-qv`SK#=hDJ1OFt-1uMb#9S`##@bwe>6#*9w8C<c)1~ALb7Sw_N2/k7_3ho})8z=/x`t0%iwh/mL&D-xB!0kU5|NrU8@FM`c{wNyGB+1P51vU7^>m_nm`vBPq$TQX!<i(b_K;L*5<RPdjB_!Gh3_JTc<<T{62>x%YM=7iO3fjuq0qh$9+}{Z)5a|^4^P%4K_%jI>LFRu5=kH<H@yFN9^y<m1H4!bM2_^Kh#0n1!4evSlAQ0@^N%+qy5gR@L@Bz&u{=MB<1hC!0&mSBouMNf(+P~Qx2)W`h/Upre=;-HIE(PjF8{PyZ|K;_n>I!{R2oLXGtqP=nBPSL9=kSOo>b+k&5BvP~/{h`TwFj6R%n}#q^B=Ht{YU8q@&hXTI_WeO<nw@Y-#E(R6b/kY@(%FM-s4%(&hibgn/-w`7yLOC47UgQ@hK74<_v^&)(a=MM8_2k4*JI9J{!`%RS=`nw#(`fQ>d68(H-MAD>lOlLSy93Nz~Nu/S>(X@PX4XBPtQS7QrJGFX{&&PsSk&1Uo(3;^dk/64CNyk{$^76AvB-D^CLCE(QW64f^p8D);f|4F3Ml_7d3Y@bC*L$P4z~>Fabu67Ki@#1ky*2p9>)^Y|R;ANUJQ0t5vJ0=9ez;Ldn;4F1XA4>p>#_}mQl>gAVT>GpR$CkqGXA^/W&>|;*}(IxTr{q)<34&w(B@Cgh4+8qx9^5`l{1K<L~F5c-B"
"0}b)/;OnUw{0sX2I|T6z`wl`2@7Bf~@(L~h6AA$0`U(dMJvJfhBo7<7@#*_J5Y`425ANIz_AK4i3KQ_<;<^cJ=gN{H5x@J=GZ+Bm;O3Ah5F^&&%S84l^V$j^AK~`2/n6Di6CF0^AQ1!X`87HL7&*HS3JnAbug~/XPCO/xU)v`p1W)AvVgTXb$217(/WzFt89f-*4C=A4FwI#A_dE#=0D%PX)X~`b+Whs&&iE|r5(X2)&#UsV1lj<0@cAF(2p%xgBr7V/Fkb#J;O%KrJMJR+DAM#X=ii5W9!m$h)*BG`_~qQ}+X4sA{/Mny{m2Jg2KYbP3g|KGK/Z@WJkK^GxCACQz`5Zy(9G<-*#s0m#-9cj1K{)4^9Mb^66r<IAlAL/(h(&b`^2>DAK*PA+Zed+FbgZVL`y$7&=tD/3G_7}0_wxu7V_s5=fq<6JSR#O68zQ)wIR/5PZBfw8$=ij$q@=3/q>VN`{xk`N)`P$>Dg/%xx@_g(DL^Ap})QbyzwnNFcG@*A_g2W{l@;W2@os>C=Hz6s5i3w{pAG&e;&C82JZ5=@+;x3+(h!s_pZqZ;LwLy9<YQ7&lW@`Nf`BP^V!cW&Ls~H*YU+6H2W9BCffPH=fb6E/;)Jv&nyW~>BAy&>wHy6&fU{d^d;)QC+J2l!s$-RC(arZTh6S|A`;524pG|us8|aL`R_ac$K9CCBf%d!=G|zK=iJL&1<tBn!|4ngB<y$l1rQ7$*Yy{()a@h/J(2KDAQtL3CR5V4A_VyL2xs{H8Zh9x1S%Tm@dVZaQ4FdSC/2uF5*r%P++{3*ALiyS>7jXR5(F0S/@}>a;2<gh<@JkF{M/4+4g1hY{7B~J)cD/C2LKo({_Wez6d3{@AM86DD/YKb4lFh#FkYkT6Cf<d6;GD>%P<C//l$kA`oaSLCMFQ|Oz!(NBkBn9<o~Gw9J4VaH~Inbw7~`g@+lhl>nWC=@V5g`;>lQs5%}2s2-Wb~78L1A-z@wcIY/pj2/l!Jf6N#KD*q}q&)h{Q==L-<*%AHBLO2>>*$D=y0lWbJJQNM=0yj41>GXnT=Es~x2{#+=8Zh>6/UEOn>JO=-1-8NRAu=nfzy-ro&<n0fEh+/rfmkf;@Z;IY=GA{+FEtYK69&G/6{;iZ3FqLE4&VzE*Sz5l1M>9O;;!g6OXVsK%EKrb+d($lFVbNd5(M4R_0{O6=gMs%2iFVW1}EkG4LTGhP8K&=EA{XTKR4_L@h$Q3I_M7r5#jSlPt^GSmHH{|`uGXW@xCJd-#!)ED=WSa5/zF=04L!h)6n<G-u^M*{q7AE-VaB;=iO/i<EV2m1sx{v;NqJx9}f6G@FQCVArz@1C-dJj#_HfI+!EEy0_6)NCok^x;ub>5`10D%66+<z6X)jhQyI;|`o/zV2nii1%E1<t2KqAV2Z0p1=mw/OQXV1z>lI)w`@jai{`;q~4B86{2>hcl$Tk<s5(((_0K&i(*91N39%%su=L}6BBF|np0nH/1%Ihxs^9Tkn5$zG&9=w>d+2SD5&hq^rArW2*3<tAd!xant5eo|R+3y^{9Q6Yd1;ijW^Uuo{NfqPo^dk}=>CbFy6Z!o5G70JA5a%U90N@w$**yFT);MwT)B^;%+1(=bM*I5y5&HWC3I69X5-s=FFbM_R{O#cY-7N&={Q2e!E&lQd1JmU7/rJ8z^c)Cm)-fLkxzH5&PVorl{Nn@5008(S^yteL4fI##^6lj{+!*<m93K;Y$095m*YyJE2Oazr=GuI9{1w/Z@bT~z6b<^s90l/q7V-lz=*V+/6@Sh34C*gt>*rlq`rtF0;LDucH`qlfIrS(41V`ii^G^#j<v(Cv#wzD0)fv=xQsF)n3G*iXKQaC91p5rC(iA8$+S2dUBDW$A%lqc`$shv~>ez~98@V&o/piC3&&$9E0Wj({8`0>D65bQeIp56%<jt/R^+NyTK@SfgBOAv9C/mIm1~UOD3u+BO0uuq+B--4p7OVZl2NCHO^5*#%5zsNvS|9iMB`a|A&-3FdsVx#j7zx@CINHqJ"
"1r`8VOymVey$a>FHYWCg@CMWdNc<cpKd%4n2{8)5r!iwT@d^k$n=p>$;Ng%83Nj!8/Rgc~Mi&6RBRKlg91|zr{XYEU_&p=Az@xGq^B6q6=DVy#;ee$;slqg^Lr>z5>c((UD95Vt</0Oj92Gd+$T%YZ^$rr}4HzgO5hMc8R5kYR7*Ovo9wE68H#hFw66)Sq5a{FQy#Va^{@3~s_Ub|s_WcbC<0Pdr<l1{H_Di`>{}Klg6ZIYe7/6w7>-/-S^#bC_D+&7o6#>Y;{R{2z*ZnBw5YP-ZH|`VM!09Z_>l&6!@#XgTA11ynt|/k5^!x&=wX{DX-3iwKK/s5C=&Oza<t<kCDJJXY`oz)nwayG5Cm8Ym5A(;u(+Ruc*VzerAF}WzD%l72(1j@TJ`W;%JF3_5&siwv@*@Z(2>kL5AJpXF3M(Jk^2yl9sU#M+AocXlfBC`eG2-VUBJe^$_yPn05ahHM=>KO@GZ6_J1+mcaAYS_22^0A0Al=O@%`y1-85<Jcv@|U}82{Y@7Xzan9MW$L$-Xrzt@bV6q38ng#=Mr^C&dgB1MSliECdIrxH~N*mkRFt_S6{!7R4m(d-EXq%m^;1`uFxI>*l3`E+Nnmr|Jz8;1hg(L=MvFOwk|RF)m^qure*}{1p2##pCqX#{>Dfyqp*h^Uh5A7OgZQ;#gcd_~OY0EJ1-I>;e|)>G(S~F3}k+I}#Za!0+e0y->5IJPRZUB%&+~*16~lzYiqVGV@91Tj/Jj$o20Y{5jaq_ZR!t1EW6p@BEPY;MQzc8@|-0GC/jK6;!Sf06wJ|((y7S0`mMg0z~BHCnMZE#Nx/o>cDJUyE*MU7!M81>gs;`D;TUY2r<pD`uk}CFai7z2jvd`2_5b1DguG;|NZd/2mA<$6AR1y<pYO+4A}ej6V=qh82Pe4_1Y=Y(eF;c1MzJb<)B%iPAVz>;<6lL2NdKhBr^6fOwbsxKKINt<xR0+x0x/T)-oC3{FXA^G7AXW)bu>S_B/k63grPB+xisX)8fbr0sqYh0O!Xn(I~!R;QXnJ49*W0Eg5G+FC(2Q3r;}g%1rVg;TK/&<jZ;GE2IOzIP37&{{{K~2I<}W(c3!;8MizzEgu#!DG2}V<lh@!It|MJ-3hrbvo`lHEgL!rFz3+;7z^z~$s$-I&FQo~0>aHqVA~Yb0}=@@;i6X$Apb4pz^1f/G7HJ&vRrZr2)P6p1|b^^zAz<~8X@c`EE)j;A^z7&^9nT5/qDRQKjH2GF82Bn_89aX>HMO94c1R8y&4Qd0{i~FDdWW{+9oKi84mim`V2MM#H0M&0^j)IEC(aUvkBc7jvpGq-yjbbO|At9j|I{I;Pg=((;$xm^6nc3<&Jkx6%q+9@75*u2ICCmO8&nQ^grqV6$11KDF)<jI{48MCLU<Y>1Atd!_yJ(3I*H)D98Q/C7<`*6A0!h))PEJ3/XZ*&IB0q4CCS<F#!!H/n595V)K8p0lr7_HrGSN/Z_$BEfPiUJQxqw|40;)>iKeZ@DP|I&_S=I2;oLGH#/0tHz4m8N%dH%3Ix3fA_`bf*AE*K2PRv-%lkh/=|`&xJ|zXn*altpANV^P;HU6p_VOt)H2Ltkz{82<1uy/<HFh%m1ukpe3r*l^5H-*!B`G<Q>i(9ZwM6zLARNW;Ix-N^EXdUNY~p1G(xMXo2=asbD5>z5DHt0O)xrBPBo0abQQ+w!#$5N!4%!e|VG=oy`rHHj$T/S#G2a=+3hN&F*Y@k|#2g^usz3S`FyI6=>IrLJ><tcq@ds`&>xzkuDC;-A7Du7J0M$_c0ZLf<(*sx|*6RlT@R1;V4jc6N2B|L$tprpD/~`$P7~C&vUgz}h*4ppe%I(e$Ltg(p$^/Q$-zoPf;m(6YC<chS7$^KJffVr_>gIzy{1>y(VDfG0BH|KI/|L7cj2}CMwLtgtIxh(j4-69%8|xlKS2YRc@;1l<6cO$d{`t%P^49IQ-q/BL_e1-G<RfHA<rj)FF98ta4*VAA/tm8S68+fw;N87IM%L~H6b&#f(enMh$oT~o"
"0u1Z-2;HC;;Ob/QI~MED<Uw0rAmjfJ{`f!QQWg#S%;#||^VjO*4/lgC0N&d3{{/ug>fVG^;SZc3;s1GW3j-E1=ijnD2<(6yG*AWrAQ3I)9{<0l>%4JpBlraT&HlpFE(_ik7W/oU<+)W=1ndYG>errN+V=a7`zHwrqx~2iA=%I1^7#)h5D{Ag{R|I(;/NhqCkezX_x~sQ4)zAy7%0*R5Eerc{vPxk!3q!L75d-)EbmnJE+qgz1@sT^AW8xm4FmxU$iXro67&Jx_UF/$<gq$SAt+Eu95WI2F$ohB9_;1(/V2AFHWK404ihgN{RYxMLjgbB2s+/O72V$K#S{TQ#N4z/z1{oWH2D$-C<vVR+q)A3BjgDP&E^jB3J1#0RRQkHK|1XrB^(626B{h)wkiy)&h6C5+1LIW-XtC3`!wnfCnQ!bwX-_JBNy5Q%H0U{1Q75J21yC<F7fXgIRz&x#m!RbMGOQ0G7LiWQ48PDCFnO51|tpd%;}pt>5!p8DxhWF;m~$69RUJo-4sF`#|}-{4eZrdMH&|8=exZ6xK7Rb{$cGg+)d4K@AU/M1HZpa*u$f/3>idfgXcv%(y5Fw6es/FUg+5<10WG3;o5swf%sj^x+Jug`1ecx2Oa!J!S*UD5Jvfz{3RCN4dyV|@)hK{91080=I>VmD{J/L(Jvn`=r&AD_%re7{nb+ZM6JovBG>F2;H0f~{WjSDo<mUl+|cn9!u16%MD`Ns)7TFK@7;$WOW^d{4FDY/>G((!9$Es)=JIkubn2oew+99A)8fUw#_dBD8vO$Csm~v*=J-Jm;QYA%%SAe}yw~*~fyx#2)CF/<<j!78m1`f}4qp)*3_9<$r&koJ9`w)E@tqg*lJ=0V@$B@aN>`-T7WuIWEu!r&`u^tr3*J4}@X#7V&MZ#1+W3JVHW~y(`MuK|2`T&Q5a#_aGG*5H9U<D_^acs}-6k39/uqTFG$/n>78lVbJP0Q9)gaUo^c}Y_>&IMr>dto(+T-TD>%d-9$J+;~s1!LeLFYCo0`lC{)Gh_#{q^)7{S_;eCIKWQ!Z<AEKmj-^0Q;HZ2K(wy(G;^7D-i0)R`LQn6Sfu-=NOAj>)Uf|^Zh3349No)6+7bZ`X>I)0~Z1m9U-#9>Dzc$6WH_#*%$f{1_n3v0PhAp>g94/7!3FX%M9(|>fTp5_6Y10@%`b&|ML+M0R%)T=@@D}$`1Gg@ar-q8vP6!62{`^FbOF/&(jy~FCG^i0nnX33JJ~Q0dw~a>/qqPIn*Bv|0d;%_}L2W@Bl>Iy7ClD;K)&a-5l-;$OZ2KAN3//-01o|_}kI/`OWq5&kVc^<K4<M/z<bD&VLB={_h>P@E-py2h{oc{os<+B<Q~VVCmxB-q{xq`XZh=Odvn={eRH+Ecvh**99OpUJNP;w(QbS)gC740LBkcGwwjO+&DV|@vZF17_7n%;R3uX3(4E**yY{*rQjmg!&f)T8`U&N4$1T8Wh*t}0bjY<44m9AxB=(A9ZD+#2j/)o/}F#y1u6X)+XC;gKGYgG4EIj_=JvE{6W|=>(HijA3ibu(hpiLz;g-pQ3H<V|BShfO6B88+BNMFYP7L&~8zSW!=m3{Y1N4&o/=Q66<Jp&EH4gf^^u6#48u&C$Q=i1f4gW$)0Ml5v-{^-c1R%x+|Ml8C`!)X)9`QpGD`n!-8xjlb&H(Dr-Z*Yd=H+<uE)>#+_9p2AQSTxK1SH<O3O7zJ)~@DNE7%v)1OETnE5rCI7y</t>mAF4TlO^-7R2>|-7OR+9@IuX<`jT8GS<|r`Yio60xlIX2NLTW;^}E(w(^aCI2{4A5ANnC6X-b5#VrUQ%&/Ef;o8PdN$j<f8wMHYE;!sMRtwY9CG!*f{uAcr70vbz^cdC*SJ(v$4G`)aAwLHixH<72{t_1W3LN$I==z3kr4<+4*RSjV>86u31_Tk+1;>R8/LFtl>B(C+>F9Ei_W2cB_!JpH5*G^F)Di/g&inZ7{UPoV>=5sZF6$cW@bvK_A3e|q8|((b=lX3|Kgb9G</t8y^Wy_E"
"@W;ue1IO;LsQWe+/Iv!Gz2_62&VTM4<t9ja5e&r@`w!o;<{f|_7bVsk^xx/x`PB{1>J4F81SjU`1>S!L`r{iH)&cbpMDhLhA@d>Q>GFAPAo{$%|2kI!!|1d@a>mFG4Ch$b73VwE@9rx1=NCqUNI2zF%/xGS1iE4~7AN)S4f9>n-q5x#G!rl#0Vn#r0|*od^F#U0DJBgW69Ehz%SQjlx9##2C;8<S!7X1V+2{Wy3$p|K6Y1#Z=*WLC$iMDH{^%eCKf}~Gss{HD1{xab1xbHb4c7VR;odzI6/lZQ>pUt#HRl6bD#0N6VDKjg4L{zv+6f0B_4(i/{5s|B-{DHS@j}*ELh;bX5+4ffHbY}5{yjkOxbyT3x5mxw1S84G6B|7o8qm+D((N6s^8k$u%nvF</8=s5>+n~K8qPlbOc2!H*-DiJ1PXsN2l5W=OUeNY4XzCj$~wm;)zl{rzYW+Iv%%9Y#k}{+C;4tL/+qTI#$z_qC/s&m5YpAw5+wu50`f`J(EKITxBmU<VRqcl2<W*XVdm5XCB8H_@gmzUx;0u^<rQ=$!K<dj86B=4Lp$@x*jV-w5e&_=A`smb^CLsV-t$f<!&ynx5Vjr}&n;O`u;R}M/s@`UMg_+d^U&Sx9M;4O=+{|Y(%$UP6@ULH$leh>%ibji3}ZYHvNHx5C&d3J<|ubJAYs_yM&7@qmMrp|)%jvOOdHtc7Gop(8|y6&KTQ>a0Kbp6$@A3@0QDZ;&iL4fYSa>2FZwYo-$ee^`A*ya9Nx&;Huun{6ye1c@dW_()W*Ut0piFC{lEG14hy{G72*pC_~#q/^5+}-5$56}@Cg|Z+rIjL1NaEz@bWk}0SW#42ow1S6czIB1^P-F7ys4|m^=!`8RzEfMGgxW^ZgG74B{UH9^<dm8vhLr2=|#qCd>1y$^aSxwH5#U|LgY%HsdzV@dxe&5)1l40PPz=7Y6<B_z4Q*8Q<Ub_V=`)tNiuO0~z20`UxHZ#+LyU<m*043KTN^|7iQ__rCl6A_D*$_X+gp<HtxU5B&kz1qb!_7y8Q5@!SnJCK(CvqV(1K`r;PW@6;2S1S0$^Jopb#rvFR)LI&$8@c5qKG4|l}DMIM}_Vxb<Pxur-%`80Mf9&<h7BdbcM/!6B6ZZlrG(-m_/r9>w/Oy})0qGy/-wOK<`#ao4=>krp0q/l+80G6bG7ZtJElDl/+G7SM7CYJ=-2)e9H0ujGBJtBQ*XjE7$L;d/t<%&D+u`jP=iZu;G2-VK/PDhI%JC~N!~_w=00*tHEA1NjJQ4jU@dOj|z6S!1Ar=RY4j$ScCK5Ul@FPn{CrjeRPbl4(9z883E#B+u7CRa5;pLT+;QmW=63xZ)tQ/2bGvX-n!F3V{Cp6yT=f6J/z%CI)`KYhfR0j;g!`iC7y&NzW>B_DwF3J83Cbkvz%=3^$;X0/F_V2=;64|)c@5_PL!N%Rq16$9L-9a`XFbm%k93a~W3Ci/YC@Lz|Mj$x$5+64h8QRyxPjDp$wBXRF9}4{tM&2@37Z~<$%JSUo%rodx0=IxEDB}>sBrw#_@LVen;~`<x2J!O31N%h9Cki_r0w!MCItoA-{VzlS4xcX**cbmdzX%}jGvDgs^cFMu+|0M*y}$D6*7N59DAE1S)T1pGs{jP{%~(k#/01O@#|ROr82kX<<GW9D>i2^;;lP1R>bGYBDaY0Afvw531`GSl)dlD0/U5^{_(MJ~_Xp>WZ6FxnQVc`us;6-Z)kr<9;kBRy)z-}4Bn`jedDllj$>Nw&r0*L4>KjvT<LX>L9pvsLEg;^<93%Z2<m+}v=Gkv*`R^+663+QK7!O40O&smx=;kF|$*(jB95lPBMNu^YGxr7hBoHwM)#c^n^(z$l)h)=S3cwHL*YjiO^*lG+<o$O-5hwKK%_$Gq9WxaE>yB40vN81G9S<V*9{|%Y`0@_e>h^_T@a+vG@#5~lw!{1L;OD6$*6RG!7v=MK>GPyY<_u*8{~Y%ge-Gy3DfQ6LB_!w*A=SBmsqHZO;j>Rw)9=Q/`5fT#@Zs>g"
"f3HHj65/!|JQ@SiB>%Z9--@OMDD;#L1ps2{Pp8)3FW*Sq/r{u!52o28{{iRa%T=!D2NaSxC9wU{uD2#0Ju<fC5wQ_FBSW|M*jMm1>p$fX0-)j`m*2e1_u=g24$1E#llte=%^4/QOWpKiNc0X6@we*(S_d8iLHE!s);z<c/u`ELuOV5Y+P1gq*Z{<D;q{Cas96&dUDe9T&s@6DD%|}cL#+`6^9T#pCXvY&9xy;ndDO#D`m@LH!_DUm>DHb<_5k(qQWD;_kLC{$HZK10t_$`W2>9yx&)vuF_zV#v|GY)D87r_X{2dPS3<i<E_|y&g9}~y(SAXg7+VZOn^8)eU3Kh}*Jp;e!whHFhyD;;765I$g@ZST&9@/D+L;R/0<Km>)3pM`yP)y+v7~mJTC-L;c7Vq5b5X;Dx5IaQsBM;%}8|<{<4q4mXEa>IM0PGw#_^aR@2nqJ_GN)Gb0XXm9`!d8YIM)F*H~cpz^C&m;9WEXbIQjGi4dDw79snEe<&s_^`N`<m{T^rGDiQfn/_E5qtQ!00B=3vt*uT<r0Q}bM$X@^G4f*7_&8#vs*#+wL9`(K(7XK^O`4k|<;W{f/6z1zX=IfyeVd%u%1-{iN)-wI%yX_qj2;O%<%bdOjzo-ucOZ7Fa{{!=G2w5`Y0VF#h@y{U0e<M}%8ZIOL5aHXz+t$Ph0q>}=92wH~U<h1DQp8JO>C;V2+0mXW4-5DdEa3H95%SOM3@7+32_VEB2jd3JBr5R_2lgwi2j>*YC=sLGDH!$v1J@)5nbZ3b*7oZg5DWbkOy}730Q=~=%lh2e(falm*AfZ~^CA%z82%<>_6-T$`YsR#G4DDcCiqnAApH*M<l1RDy#d;N_ZSiT0q^3&<LP$t=gWXO3j!{{2iV*BAN3(A(m*}-2m->VP(UKCHz^qO66xmt<iT1)IrADA/}6l/fA{Yy1OGYl+7#vz$={9``q}t23lH|@7)%l@psG18805#e<%_dX6iDvn`z|3N97pQq2m-easwU^ds|xnqK-;wkoyr78{s|Q&/nrjR{vtW`Q5QBlUrOf+Py}Ej+%pFL>_<8azVr>0DZN4F$lC9t5$HAT>*R4g{mcpFQr8J0_9rRl%H$o@00#C74h#k6x+>o4`AHJkI2;<1LY;N5Xte<s!W;0%3*x{5HVH08dDZjOC*^%C-wo=!sP_)IqQ1;o7ZdCE2!BuI70Vb4%|m|/5bF_YGSepK1swDAGz$~{9>mEA{s-*j4J7Cn&1ll{9_8&V9m_>;JKy33Fw!UJ-rNlwCGN}h(Xsq6;L4;M/rt*nFFgR+`5`|{rMK(=FeXST`S02cC+z6d5eWYo3K1hT)#)$s2@~;0`6D#@755SL7Uv<d;Q@nU(eXCyG!fGP@F@fc_1+Nvf&azL<jrp{</QMi3Q8K=^7/E0{5<EQ4D$u=AzI83<rs%t1Gu6JIKt2p@C/b^`Zw#v@6iJi2r2*~8!!jsx##rS0tr6%*ctx<Kk5AO=DjCX1P$bw{usPQ3DfNf>IX3`<Rg4b9_05v6h-Fv8ZjX35ia$}-TOWC-6Vmu`YYH9yW#}g<fx-v*yrKtui-Zy5zaOY2{rD}LQhFBA18;A7}nvY77y*_R3i}-7Z&-=01/B=2Pq*I01yo>E+7y`A1f=iFwhD7BFG6U@y_|iJ@DqpzO1>-3-avU1pOrxAR9Wx>V!@}0UGZP{EZ|}<Q}l~>o!Yp5k1/ElJO$xVadgn95W5h-thJ1LHqlx3ppL{`Zx$Q5QyL)77El2@b=r&OXcv>20}sz`xFoD^yec/(+u)c58&$OAqh*|<laIQA@JTJ7w8vCFx@KLE{E9i(#Z%NEdwnk<fddlBoD2g(U6VO=J9mUA`&Ly3Gh52_cjqCVHha=8y)j6D<h`!HZBAJ3edh6=*&Iz1qBxNv*o``>f>+x<*u@G0Y4xClF`~7*8v(f@C)8eB^KTB6zCWW)dfl&Egs$HS<Gl}=*>eU<raus*Bl8C1FGQy{LB%@>FJ>XHsK`fe<Z6E&<5D-A2|B_/|CcWBJ=g%"
"N&Nlx^8p4L#p=kb9xD(J{>ZZ~`We#2==J`E96<-@9YQUm@Cyy$0AeaUA=9`m3{@BcH}&))D9pzaC-Um|(8Rs{2=R*D{|Ers#/pwe#~8a8@geH&84(LGAhiTU/TZWL==>WM(q^{P4As8tIq%ao7RnLV2Ls#V8VeiK1uhA!%PzRv80+f3SoX(484f5Bx&Pbe@CO6yK/Wb(-Qe<g=f-RX`Qszn5CkhA2ky/*9>KBrzPq0B+Yw0`-Tdg$Jk$T&-3IUzRxIo4CLEwL{qG(6<r`r&ECCJ^AlU*H3<p%(;R{PZ@!rA--{a-l-P/Jx8t3uc=Dm_G<Hl;{sJQ_R=JBK|NB240(dy~$>DZ$oxj-R03J1&f6cgX4IO@hm_ts1b$+g4&0rCa*DjfCN`N/*wE&;2a!cG`qZs^/)y)Pb4{RI*g%EsTcCxIlx=BAH5/RPb7PYA{DZXNs>7RwM;{qq$14A||(6!}{gQYK&~03Qhi%aJ@0Ff|$s-uNc`#{w@d5+42gX*tXb9|!dy`!E&q*C0GIXTb&i6XpZeH!ipj*dWl/_~h2@>iTnGLAp/^8TAcZ^Hb~t/lsEL/0nGEzODv3JG#~KE(h)g4f0dr2m9A54a@`V3|9+247LX=OBw/-@6-+43/G%BK1Lqf1hxL$DFI@&/MwT1H1#Q(nIq)f8C3PN1<-E/+*6L/)L+9aO4}SF(h%V13pYXu4Hq=)4e#D2FH8Cd`wYm_6B/Q52`Ig`+weCK753~G*Q{_8%-`|b@g4#A(-biH<s`BNATlce4C&kP2FMZW3_/}ODlZKby+R`/Nlq3j<pL#yDcl9>AQ1W%2LnX$1r@h68S@Fp0;H_k@aQ5L/+gL=/0j39{dw2;9Xfv;0r58>^UM!L/ve%H;MTo_{Sf--^zFh*$m|^;_7MyPHTn+S3i12_5#{^p0|oQz6)y!2{RYeI3GUZ66dNNhAMC2o!1)QmDg)g165{AbweRy9&*kv/Fa-nk`vdLTCmYNRDGVJJ{UjUv+}F/@=gVW6^A-2@^3Ce^>(*i$@TV5`{_hU#`sn5Ex~m`Q3=SX{`6K5>812m{76%N->;gS`;L(=~tntv&3p)h|_$=7GCcge28l>ge-Tn*>$=/;B@KU-e<I_z^Brvig!qqJ2GW`S!80Q)M{_`#e0Axky7V/d;^a{B)n-UP#_0+DuV#_8d1;<#H{tezXINe4KHRMlM+utW^H)QjHBnuPHx(XO6vE}n74X_{Q@Sh$mPXJ^c86CrT4*u/7tZ5MCP2x2@JK6cl14lW8_Y2~OU`Q70oBpaF^usL^I{HIP@a@R<5ih7OjbAeixSZ;$-{T%t8@<l&{0|1@;|lI|&+X/S)C{7{{o~HQ8e2dYM8zb3/tN8Q;PH@G`@{{z*Vf0!2InCqr^ppW!rJY2{J#e7yZ60m1H`TiINQ/k4pHIE{xL5o8}QK#z&$>Q9K|mbF&ZQB4e#pWH^ni5@l+4`0~6&d{n!5h7|#LLCL-n+$|TG/6EQ6{1`qb;81Wy}BRwSI3/!V;<^0=80^<b^</a39EiAPR1OyU1s=Z*oCbabN*c-W9*Xsg30ui}69`^%A__^^<L>$u1>q2@l|0U`CMzIh`Hr6g7_@mIzEbJrOpza3CqURC^FuN-U=c%VbQY-P}>=W=({@VA^##FsJEfL1<{;7r*_(~w/GyM3n9lE$7#OQzdDexi^1L{HlLRr>R11wJeDG}%S*/3/<yT=u><Cc{^1RLb6`4/dH4/M<<CrU%yB(xeiQ7{9)(N7!R`4|fcU`gO4<j7yI2ofhdF5a$1@vY=+=KgK5sK-D)FapX5D>aHjUfKP=2K@=u*YEfN(f;^uyi&`wL;tPc8ZqGB7sbEq2<XlW@BMGt3ijaJ;O$Q/8t=ZgC*Jlb0M+9oCI*WG-e*7W0;HrC1-s>ly7X+->fx&rP89ka#Wf-p3lFT*rszH$*{K|VDF*lOA6hdh(&*OcCKVwOI=6Hy+#mBA2|vOB>0ec44Ac$A>BwRRvI-wN7u6eR%quh@v>k{^CX!ba{kgXD"
")F=R=*DB}kAKD<QA/1AX1J~~q;LT+c=^deh3C;;p7ZlzH4fwCi0$KUr/^dY*9/yE6BHS|g2*(B8{3Hp_2_F#zFaFj)4Nw5;%PyeY>{Yit0@>-m3cBLx3K;vwlLPPl5z{eE+7ZO>`|A8DRKqgRA/VNZ97Wy=^g+Sj>fTj$^&JiH`UM)_2Fnb~+A!2NR|6^*9|2!E7zFDX!4~cNC(_&n5b_b}HTK(q=(QyF0ru7=z7qWLO*i*3NFDD7`t~Ev/wYRBFk;$~Cjc4V3C8**^o$Jk86`42G}svh{rm~y0UkLq#OVw25Az<P;N=fV^bj@jxcn#f%>j8M8V3R;-zFXw1tam;+cZYvvh+XsG0@W#0x1Qb<r!aV2{QTo4f+1k4h%f$K/uuKDFhQUF$^6gB4@qP4bTJ|-UsA>_YvMb)t;n(Ez}VrNCF>p5X3DxsoPEU!U7}GRJb8A{M&+_1;v(|`UJSp6Jhf3>(X3O/2{)VCEpY!KNy`BPeG$PB{32B05tY43)3PcD8MJ_`W`4N2E/B@(XuV1C<o08!7=cX;Xi7l;R!<=0|65b-VqkF3<HxkF#+HR7&{Z=E#tt_6DAs%{y6;t1l-o&*%$+`81ga`^B)O7`wpb^67x70Wd9lX1`_>&+Zedl4mR)Q((}jvrxo$o5fkGOB;2OZ^aSS|4*v5GOz9v7{uToL#Zu@34%z>|Nc|m^_5b#s/nTgh00a*a_a>g7+#=|zQb0Q*<nE+=6z9_!O@AKfOywxY2n_r/I->K!9ZLfB*bOk={vZ4DG2LHQ-5Uw*tLY!^2`<bL(f#+azQ)NC;~#5D%O2LnEfwr060s2fh_le;Cg|_(`C=i^Hry%-+S;+e=c-LPCFC+4!DMC!s|U/H=ICD_#p_S@-Ua(a2jsmUJoNY*ujT{M0XqiSLDj4VD@-K+`DD-F2Y<5YBdqg3-u&C<xHL<j-ZI+i|K/`f{>N^6CamHS+zPM6/VBHx%l6s;/;FdZCcw|TE%o(R3NjDrx*sej=/@ta{01!x_$~Jh6xS2p1<F4/6bcmp-s/29*cqY=G%4~m69@MP2jdO~zdjZP*8S$&{O|Jr7z/w;6xQ>N&N$2qBo^~S_vzXpKm-/V_$(*~0M0G@q&WlEBMI=l6c^mG8^tCM)a<XR{5%l}9<@LE(C`fB_ALq24JQ*f(WnV4&Nw#dQsMjk6CK*b03`zT;*`HS^8oxH5ggLpo<XoZ9sl*ZF&XCS`7io2<06e/L)(GQD;wHM;nOi;=OuzphPev@!O5f9OVj(-B}7NB@)p>)B@yp7{{8SU5vvd$<*8*&1F75E)CDu^%;w!9G%4x$_XH@|{pr~8&Li2w9`eaINios(>C&rw>63PJ90M8-5klYY1Q!G/8TIx|{l*p*9q9)R@cPn!67mcDP3GSf5egv8/Rot3+7<};{xtPAIm!w0+zZ$QBQE{^^*R3p!~);4s|p|;H1-A+6Yb=+;^t~q1p4kv)c/8rB+<Fw2PZ251rO2v=/2CA%oz=>-U#j11Tft0Bn|)y+8!D5JRScHCGrw6=<gk760Z!g5cJsvMk}!uy9ntA9sk<4i2>)W@%;>a@FlpyQXcOjITHrX9ZB{V_0IVGC<>q%Hxu*uFVFw$D-bKb0fF)6Iw21H4dvNc0~7Eu6CgH$&gt6H2MqS<s`vKd10>I-63veR;T<zNAQ&GN<uO)GFVGJz8~hy|4I=6Y)8yyQ8~x4u>a62Wwc|W6wBQh|0YvEmGPMmR/^4Ww>phKK(YX%3(f!r/Jk(Fo|MBwy$@5#@_5u+WpaTUK{Vf=&CGa5k#6T;q5(=+w3LxFcz9d8SE!ptnEI}i&05G{)5!2{B(oxtn>)C2ODfK(o^9}U/8!F<^6kNZ}/^rg#_~+!oF)8HC^xLuL*cT!U9553DGw3lW<z/j!/RNR}59~q$1H9(w1/*Z|DaP0C*ZEBE2n+HF^kWo8K/aZCFe<{$JR-mw{#_OF0}KD|4%0;11Etuu1S;;N5bFUg&7N7*-RtWQ7%4Qy(k$Ko=MROs7YXexH0BNR"
"2@S^p)FSUS1^~+eSoYa1Eid)u!QALt_Zu;aG1VFdCFSp|@6pGB;LuGh53}e4Bo)Vm@5lJ!lI7/-*!3>o$^ymt)$roz1DMVD4<4GU%si(d/|lBj0R2w|CnfRpJn!}G7&8+B|MeKy*CQwBEx-}T!tEZ2D8wVD0L1yZ&*|v85Fy(k8vgYnd>GK^^$keB7XjQJ-TorX4;6v>C@1zmV)YC/TF4;+%*LJc0Lh*i/Y1VgK>w@*^c2zb7%Ud<0sqB4Brvfj^XcK{>;4W&/nxB2C*>ve;n;H!C;qew|GFRG78OhJ_RKZ&O~UIPE*J#R;tN{~57!0f%Dpxx0of7Z&jbbhCgl6_0tVnI>fK&@N*(_m)f*rc4GXvi-YB`w+P~l->i<>52rnh}0Pacz/}h})Whn6L<HMv<!z2df02c2TLJ}guM/bf_80fnT<IZ7J>dZvsT-gLT0RJ2B9Xlxk=Dq4`BIu_bfe6jI0Q%o0`@YiFE9)rn!1gc7Gr1xDJ>Jc6^WpkNtYFl`xLPd!9s%-V2%a4G/M)})7v><L;qqM;l=-7kE/IrZ!q+>X82SIqB;Lt4NcbTL6Bpp_J|Z{m0Os^M%s17>0x1l~+A8ieC=r+C``ZZP/1%W$3iJ/{08=I$Io2cqD*-(E_09GS_Y}$7^V1s43&b8LuYnKs_4OV-#~jw=TvHM-`N9J~&<dMjQ#%IxsuB0d72(kKIUf|n*UJRnBmDIW02>jE93urE@gDdA/|whE0vg1y4(uD_+4DK*L+l0I>^y)y4n{ID^anUdCmGEZ(ETIfC*Be=A@o51AW_f7z2@M)zsx<UrQ`__2<y5D;^2s4|NR*r+3Yy<D8<3D_ps/R=(TZmBl^)7;{+sL9^}Ib<sf@P>BDed/35GP5I*nh4fH!MIxF}OFbnGF{U}Sv6d2vmA07cD4F|Ln)FKM`1PAyH<<b&x76b=^^7&4Y&hZA`/Qj#++ydzhAA$QC4j1n21ns/e(d!ll^7<{t8!_SW{vR4t!5ot84ja12B;lPM3_A$o_)FdVI=iCv/Tqu@Ck)_0`Pt(eTsHfw0JKKJ*B%1z0WuN=Ciwq0A-6Ze>!^G&D<fSN7ds=d>I#M-6vW8+5(M(l6Dvpw=ob21EEW$$6!Z7(O7-~!Cnpm<!Qspv#`gwI^Wh+59|j<`C`TUn7vd6P_S*T`F(Ug1!0+noEGEL)H4Z)k@EGaZ8<^Av>lT#@*Z64@04Evb4b$udPy_z<wf$|`<iAW>Nfr+O-68E2;S@D*EBrL{JxM15>%^OVu>pP9>Ge<lrZlJo=/}=D)!hy_@XX@nJ1XbX68z#19>%v;2FD2W-Q&~`A@kAYk~7}{;_yhAF9PNI!|l_<*CawG5$/7U4YvR*Fb4>oz#}#4B=_kM_2kJX^y3vL2>Gr-1Muer0~{L~tJx&!f$yvV+)6Iq1_2i`H4WwKBm(L-9QgXd_w@-G`NS+g+33jZ2M72i78)ZEc+u48|KIaaG5`5K{q(=X/vyI$^@-8+JLEjY9|0K$=hlowAl&Q{-unayPU!VL2L3@0/|>7+H}mzm5+DgY*BJv60XG/y@)`-gGyUhv;R$v;9e@25N+-_Z^&G~|`C2C|Hx3mT;`6V55A*j>=Es/!L={/K@AT6Ky6OAo@9_5j%&Flc=EQ;j13$I0Cld<f^Tgca7$Ya*)F$~F2Tt7E=%s/yNCNr@``q^E<Oxzd2=BVk$L1vX-K+Br570#+|Me/l%0KS+&^aLa*x$JN<`G~|5F5`GEK3mlFYx>A+V$b`z7`V$3j_uN9wk5AM=i4MEY4x$Ra*k`BkkV`$bs_}Q@#5C+t%X97wj1w-|2fz*c3JhGXM}f|L6A06BWz<_%8kV4mAS==gOOD22ThgKPn_1(E!&0>%*_2-WfrC_0IYf1@AZ=4cg`_jtvPl)gA-b*X!r|)AZr{Qx_#20R|oICj<4u6wxjt;@pY+/THQO^|~;`7%vYI8w<kK_6`Ws4)nR92nGDb*~;;8<NQitAMPvqE%)gvEA/rp9o/Mo%`y}I`${DT^(*xC"
"Gt|)-IuR80/O6lSvk%}T$>h~1L@D({=<E-g`1}p@5BCHJ{rf5B=FEsZ3+(/@&KuR!(DQ+}86yDVA`I=H90C&&EHV4x9T_K0NIB@>_W9^E_3Bm+_7M~f74L2Y3;vO2_4EJb<po`15$*XJR1E1P2i61L-1f8@3n=lx5AW{M<kDO|`1<Ru83GS68~Gp!>(gvPH5~#T>cp#KF4Q0FBlz#@>(8NF2ma_5>d|{B4(sGG2GkiX1ql}d`Rx(<`~nsy2=Ry(J_PswIRVEQ&GO{t_Anh5@h;%qC-V/G{V@OO^dJKu5Hc6u>&jnK|MVIs1|kgw`~3b7=+lx(-}=qo{p$({+rB6J-GTh*2Os>E0u%5b/{x^f^g8eB1_;69{Qc(h3-R0P5%34)_xU#K_Xg|K^A7n60TSdX71l-T/qdG63km|*$pjVO6BkzWGr$A}AqYpm0wee#2@wE89yJaAIt3uxKP4ag;_sa=GYI_{I1TF&=i8ii)iS5y86*Y@<Hlkh9TqU@&*Hi21L^}Q`OXpv*-8@!Sj1R<<<;H@{M_~p7V0U>6*%(mClU`D/3r8MBpC@13;>ny7w!3N*8T-a</i+1L>IOo8Lj@>7#umV@%i`p&EW6#*Wnua^Byb2+#=z<JqIvSGsPbnAnNPy`vbiGyAbE(@G#@)4BYcl8~P^i58Sc~#Vqs<*P}2vC+!s6{sZZ=0OJ>g`Q_Q*&H1$2pA6v(/27i!;lGcS06Of/FWxyH^5>$}HU<i$^ag<W$neP(6hP$;4i6nQG2!kT4)hGz(e@;s=hs(*=(%8B2fi)w6yp&Y(z^lO`wTGV$kGJk<GfyK5!372(XKW-)%yz5!VVMX83Z#1HC)/W5jWHdA>+a~4#30)#@)9F5c1vJ2uJtSR3y+0#N*ZR5zE=Y;QwPx-~$l>EcM>O&GP5)85q9/3-8phG2O8U4/1(A7XJwT34!$r1sw{wNB1WT65iMs3/yf;-RCCqJNgp;`Qzv^+v^4C-X/;2#0et({rkfr{`oyb68/_*R@UPa8vOD8_A>aW/2iW09~svd*Y>dDD)UI/ILY@|*69)d=*(Jq%Mm~g4iyF&-T+1M0V4G~_7DvN4MQdS;I5-Z+9BQW9q1MV=jDwO_w5bk;tQrU+xr*@&h!HN6xQ;b$@/|RI0Gm02l>=v5eWD93$O0V8aURb5)U3_IU~jT4&%fweg+ZQ2LSpQ@=0=X8!;ip-3jRb_W}MY=CCps6fE%G5aF8huh|M2<{Xb_/uH1~=bc(z/{f^{75h^N4aL3R`P0}HNUrGP`xo2#IwcRvfh8m7I}H2H5(@SnBpd;#7g+faJQ<q7<nqH};E`8E`rZFSt{CSMyUYX/51}sv(JT$/<@!niL=vVJ6xjVy|E<ci7wlc=C/Qj_Y5@5i#OHs~vgEtbMyTe*00JW@1%)9x&))S0++_^i@gh19rcAoM@f6WG7`F!=^(7)ggQ{Xe_$FJoY5l+^@6s0Q+(9uAl/G=wI{Cc~^5h2E5irr!`4P#|/vgo<>ja2B{to|7F9/qF->kzjN9h3VO~LpFKR*{q;@fjW/^1G~7v08r@DydQHnq6x4hv%n`P2RQbkw&98v}C&$6cV}=H9uwC)%V2&E->KEtnniz!AFF&M)LB!;s0kDk-$5O{vl(E2<1^HW{L<At1giPAQcp6ewD!o~i4h)g31%*DDLJa/fkxPom1Lgs2iLc%-|e%&8$JCa@_l(WToh*Qm~#Zzy&iAgkx6DX5$!FDY6bNvQrP9H}KKubuv`q9Ye21}6>Ev=ePKG#`edMw_9XU#!p}A+GSM{D(v/2CBFum!TP/b}jm({Gb@GpQuNwiLT+OQLXwd1t-9zsH86|<p|#YA}O7t`7G9*9jU|+g)IOr>jnG!Ua6&_Hzatfm8nUmX_$o^6Cnny9wZ*7njGydBrK&UC#w^$jUrsF2PGS+D6Vy!V;%HBZK`kzcqtjIQzo{mSSY(C9I3u5@*(W4cp*D2sVsCLU@zz#MlPJHC6LsnUa9~j2B0XZQ!QPqwJbTT0;0G<Q;6of"
"m!~>PX)NNLNv9U2@*>7`q>}lyaI2^s-y}07b|FEe=Z)m>Mydg*l_garv@f@$j47KXBrCQe<BQ7q#v=/#BNQ_jbr%sBXc&PQR~T9tY#4zTlNVPQr5J)3CK)#v#u#`O#vK$Fuo_()vmf&u%^98+zZRDj5geu#/TDD$O%`Dn02cZe2N+o#TOM5/g&4LTEg1b8*%eb4y&2sYuos0Fa~9DSAr`P1MHoL9/2G^2uoUbTbr^/i9vh1t7#I8&N)^`@CKnGFf*FDrAQ->GBo<%YdKm8)/}-)M%@<DI85mX<BNq)AOBi4msue&OA8+s0)D!f(J/3tA+ezxb;pHb9A20pd+9<@bRvr-_4h;Y9E7t(&/k-trCidt3{m;<F2eKIW&KVd~2qgjP%wfax;a#0=EHW6|_NeL){L+d+)iBWVKI@_v9R>dCL-F(a<N<zLr_LTn)7{Au=(U}j-_-L43c2n+e>|J~CJr6JIL@{R#lG3uvHK1DRXE!5&G9_6`TP3}5=@3w&J`b60NtW7#v2e/1NlUXI1}*JQ+@=-(n/z&%@7JUyevM~^CJOF@wg*1n)*H@+CeDt;skF~@d@Z*KIEGv@Zb8!vBMJ/tgojb@e=rF6w=p!O8i6gS2*+i/stB=De<qX3Kh1-{jERNAu#qd5cAk4zSt`H3/+q%`xYn$Bso(T(<BZLB@ZA%<fX(R{HhDFY9PY/j=#ZuE9NXW0O0!g7W4RB(E#ot<b-<ClJ&a9#~lT&$Oj!X0KZC7;lG7cMnB5UwIFgo@=2}>e<G#Y9Q87%2ld<o;@s0y^e{<p)haP)4y`vIuKQ_0y7e>g$s;DfECdGpPYI>t&$`v}zRURUg#fDM9;cEZPQxq-V&g{iAsFS^O9L^%AIroP^y$0g1hHP)+fF&=)8n<DwHZY^ALRGt$H^uFMksw8*%5NARR#wi5a%kt94Fz+R!!^MyVw=(63r$i5asm>04pbd&)myA%Jl`=oE_b%w^lk3;>u/H`nfhx%lG0TC;)Z@q%lA)(H/`tSr+TCOTz`A;_(8dr3YvQ%Uv_c@gMeDC4t-puq|H(@VFZ&z}y!fGWzhj7aP/)3jY&4%)HIHyz9UQEWY-zR;&UoLLMIoI~=RdIuc3#-QcF!>(o/d=E=Ph0T(*=z6HSFqU;6-E71Pb58ERRCpI-K;qS#LB+t/=zTY{vF7np3Jp0z<$/;cj2l*dFQ3w165g8Rs-n7^2;@fI6;va$7w_rg|Z17K2<-xR`z3l_&LY&2|<@jx%-38g_6#M+W2k*hI;T0ZG;oh(n`zbBhARrd}@w2w}-%utby|E!O)Uqx/E)mYh{Tcqq76kiH@6xcP|JdOD2nOim5AZt}QZiZO6XF5hN-#1P6p+ju_0{~~&-YR!/4XjL#s<o$-RUY@;lEoj)|L(J6do5v^&Bef4(Q;m7s~ggEav#}2P5|Fz3R5s>bk6fLI4usG!oSy_Nx!vCnDb`(^Vnb#yVhKCH+A+(D4E=%oh=7CBB<&6ZzIIEBCtE9U}bdBEQnNu/T3e/o=v/2qy3iUlaT&^7Gv7yfsF}yTREJAgxXD47tjl(H0xRA^^os`rnfm|MK$Z5ar#*K-e8G859%7=+93iM^Zob<E|`U>WoN2Bql2%unK<D#~MW0`AGps$;_iS^XcWzv<b*f1wJw8>B3oU9R}jQ4fYQs{QUm`%KO0N=hB^0QUS)n3+Uo5slgk<|019P4kbqW/z~(09^6tX#SY=(`W*S;9i6Je{s_hj`~0l+=M}I-4z#hy%>-roOx6_P;UZ=vIurQf_W#JW1Vly&/G*gsAJ;qt_ns8$fdV>uQ3~HY82iEfQUw;F>*+BH8Syqn^cNq|#^>|ANkLLT+|A;<$DjiHCk-7-4;bwTu4^&g4-EHH%e~>N{NL-=mdp7u>fo$p=*LZ@=Mo>c0514Fy&*CO1Q@)q;K6GrQRMQv`2Cp))T`!)2sEZ1Fd|JL!q_!-B>e#<svq(%4-d}7`P$OTF94#;AlA&(yB$Fl5#{newHheP6yeI_/~vi(Q|S@r)g7+k"
"7&Z{q=E7Z=6|YI*8uk&>k0F1lDmd&sGZmo&I2Re&A`/u/1Nd4C^6C2c#P|i=HBuKZtJfAE&jSG!+)2(A)Cwiju`>GJJSWOM/)@PX^!@STwCCDL9sV5%!~40(^f1@W3ky0/wgN(DG#a*}-6|ONHX8{06v@~G%cUT`;vENO5foZ1x$ZqKJLEeA/wZ@YDJu5K>b-dXC/Gj>6Pn}!$u$Hk+w<HU!1wvgR^Y@$ME%A%FvIK5_*Bc@NdxcDD$3IaDcCXk9>&Jb#Thl$4oM3jBNu@WGXm$|{twCt/pa=w%nR4=)z}UA9ZBuz%@05Gv)e2)0ZXne&/|z0!VNm(O#QqO=A)2{+#A^hpW(+fNB{*3;LA%r3LV%5);X/^$K_Z7CPv%9_eR~<J@*Xr3g+hW^Tr/~J4mkhK>*uQ)4cr|AQ(Rd+cUwrHyi5d{q!}~B-ydTBGd{YsxJN+toHp$t=Z7+LjA`bC%)oDD5~DH`gXd%fBNzO5%cZaBh~~c7v(X{<oeJKCn>4cXaB|JUjYdD^a;>uu2cCcug;vh#~TCo9_Eb#7)VYr$vbB$3}>d/6~L9%uL@`EVcGNl_v!px9O;(AxTe(TMAhIGz3=nJJ4~!F%t8xNuJlOrXGglMlp>#lHQo&H+2r5-N%$H5AQ}WJL*ZI&0Gzh$Iu{r0@LA%%MlvPN>fXdWf5*d@Ev66ivk@X4(/W74{Qx_sHTusuGs5s+CEn1l{#VV^M/YbA8bJa2GX~V>8V*AH/ss3K5ex_&GgUeJJsT0=;}&PN{Z/EF$JWRg$L8`i^8%jhx*A3>HyTYa{Vvee5z3j>FC8@PKh)Xs*a{m9G5F/n6}`l_C9<u>{wWR7COXv{@E!3h&k#QRPB$sg<>J{a0u%}k%mnhqOiu0sFgHZ{KkxrdUz^9|0QQ&a*&EuKFdz5-y$F9/NxcHD4%!Iwx-/$;wJk&<6SyL>5hA@E8k_7R@Ae$i_bUnoJJ#0zDj^2XDl4G@<L{bC4-O=w=M#W1Coo3)3K$s|!SfY<!$JHLzxJi`&hQIb6X3fc>Kw*lGdMLU+Y`w0NVnMI2*C*/6Y}`m@GlP*@-^Pw3f;kcD%iI*`5XDn5arue(GT@1&FBT(I!Q0)_#VXFt|%Y@&<4ETMm+~34HP!~9>juVTgArY2jr#J20#XlEd>DWnkY+K65Q/l3jQr7yX4X>(I-GhPuL{u0Yl#*7Q@R9)b-E20U#gzTcN!VIy3{/{4Si|-z763_2LsH*x(n^79>058WTD-)Ep@!yE)0y$^Fy{8R`chxv8rKAs0/mASf~p<n=25BI3gpeAMwF8tnza`Cu/S2rlXQE)%1n2g9No1wB3HA^71$=<^L#/qv;O9Tg)L;sQE9$Nd67>%G1AL0|GQIRQK%HTAe7RoAlL$u6(uC<AomG79kz$0%8U3ep4T5)BSKy3p1Y{5UB~UMU*z^%T$l7lz=ou/LKX{W3}yVBeb|I4BzCB3G@*)fV$^B)/f0%/or`16X${4m(@%_eM-Ms3ob)*df#^83-l&o294AEjB^lI3)5I|Ine$6(`{$cG&0}Al>Iw4>+gt3n|+bCI$4M&jGIZ1w;t34*M));>j~t0rLR%LML1`=Hy&)ryKM|;n&yTHGlp%6TnCO;G!~XZ_%m5mIafmclHp>4x{fX3_2`V4lq0;6c;V)0IK^h/4BvmOywaS^)T}1_Z%|4#`pjY4hl^N7r=;w5lIo*^)tZf@f`RwN9wXm>E>q13^!K{1Pd@E76&sP<n<-Y2lW3g9vT7!w647VB_{ylB_{dtC+hm;@AC39W#Q!*5AhYs6h#5t4hI@ZI2QHN-|w{~2NWs>@Bt+}{MQcTAJ)j{{K_UlDE|}`t^5WQ{{$)K8#@g_4BbQm1oO@2E+@&+y#j&AH|qZS0OJA;`ZEYewgo9M<PNfVCAjhV9WVUTDf13L-WvP`6Zi;Su>ZeY@6;(QzRS7^DLwbYwnp9Y=q*~oMfQPP#q2xR&*or0&g<s-5#vbn8VH`B75WMfH~;p(l-uqEHXY&1JQL^n46Pyf"
"6Ux/$QV!G~+%6`gB2f3wFf%#|Nj4ht{`0c|8Tv&6>est(HO1}5P|=Rb^r$~uR{1gmn*/DdA1^Hc7*!`b*}g&$/^DQXDmBl<;20$SM!`c2*zh>/{zC5^ydGOT+e{nsch%zgIp6<tG#(p6&*UZ8+Yc4V$vYG^D%Dd/tH}K$+&J^d(=D_X%rDGDN*uOh_5L-/tj/+O$^+0F9rP/#7Ur_&6B7p|NB/cu$lg-=AON(_5d6#F0kJIl{v*v8N#)`PsvQ2;IXLb04DUK04-!@o=lqZ-H{28><+#/YBH$39J`KJT$;rfiRofgqy6yMsB_|Xh>i~Rp-=wL+#>{ld^*I{Ez6ARNB&r<Ar~dyP7&`0#+#h5-&NlA%f7u}B2>6KHNG|Xp(D^Ue;`p-sAnw#x5X{RK+9M`F!p}<7-zWkgLp|5>JTv>U@BGL^2_fp|nn<eI5$+<J3hY}}{5Ah7JM~uUHy%m%29)qC^fch##Tr2oMoRMiw!P{Q>12X*QrQRG<<06aF<i|#&>->20xj=G@3UgmEhD>&OCcBq$F2ZSA=ax-C<%cJ@-P5R@7wcA$y5^=l|T%><W7T11VuJN0p>DA$~Fb%I>^O4<npwqvK<G3W/o*3;_81N6wCKe3@uFj{oN815CDrTjuz1g;r>}1@$}XC2>/CC)gs2|;`D_=/Uby>=@x1v0POuXrWGq3/r{=(1<J@LH0vgH`Wp)KFb4qB=nRSnJx2fm;I>Hm<HcWS+w89t_y9LDIs*;c5f=BlB-;DdEfNCVFvHja=LokkB;uwO4b|ii3oy6k0<#}^5!1Q;0P8msNYeevJq_LQ@!%%n@D&LGJKiP</|&+He*+BIIO6a7584#`>H0Qw+4wZ#CtM*8ME)T|D^UnkJ-P!(!XCND(G2(S;|>}9JC0BE%==W27&-mCBq|C^@c*R!/{Pw#>l33O<N`o%Pr>YhF18F2wipxD%lr`7BNa/>ODCt^Ldm*MqWZqxKl#B_s^BCZR3Qa4CFeBC6G9`&+1el{`a`XOtHAb3</4(M9t^_iO(zUUKjgI(*6{w&Rjd(4_97mr)g/e6xA#ie9=__}Py_TaxW>S`9lqn5FVe5@B+#v~3FH&x55X_#2lM6R^tJmt3CAM/4$ds&@mB+>2KE6d_WK(P86KwN+7J2+6)Xb>u{2BZRw6|(;R$gY*!1a6*B}J=qvNsD&oD3Z1qScgy#^!@1RV>MBPI4B6ZFmN2jDwDTNvW=1oJT/FEH<j96Zw80vrL|rOfj#@Iux&^9(6bxe)*=88<TBC/bB&@&`Fn>)NeU8yf8%;Qo4>5%dH83fSn~1~ciw9Y7f~Kl/vpocswpBOvS03@/rZ=E!zn4iE>w^BTzv6~^@<Dj)9<ESnz=sVvUa-W3u<=HnYk7~UJvu^rFTBTqi(8C54VFYezv>@s^D@6ase_9+J@_V(WN^yo|w*f/yT;Ld+R=l+~)IyL>;_|Nwe+0_>5782ei<;p{9e;<k{5cBZm0xcQmn%nRB`A6pB/vghY5zgvD;`>J-V*(Ef4Ba9x=kcyh4cjdc1Sa|r9~s~k*#Rfs9Zf3TOZ_t(_3)h&z1HX8AnC{x8VR(+F!16s4#(W0E)CKr0;;>NJs!jY3hvDX)B4!`<<<5w^8mT)3</qFaU!Gj/PW2Y{x{YT1RduL;_8Aw(i0Kd=/B#+75nb@8{0SK(/_Dg7X;g-`Zen)ruzo{6b1YX<JNq6|IEQ03Gjb5F!HkdKQ0^g<_Lp_5Gx$vE7W7_3PaWdAH3lN*!1l6_ZrFO^!g|R#^v+`;Ki(mHTDYe6e9Wd(K!|G{VE*c{u&Vh@Fofj|NIi~6!!HPG(r<v>Gftm>&=4h<l>VSG|Vc}-u>{@5G<qb^5+mZ*dyuC^6#+@2/c_-Boi6x^ELq1>-bw~{O#HU=fa(7cJn$d=_j6X8|m!t6yxXD5j`2vEc_JtAn6SD0p/<`;rVwf&+-cI*xDKy;k3LNC+bB2BQy)p`nCS=-3a/E_uUQE8Pz}GKiUb**Sy*P3JVWACV#=mJ@EzSAl4{1"
"ru/2R!N=Ix(/L_NB0ekOBI!8g;LBA#{n_gSu-w<C#rMYt<oq{K-5E6GEUgDM^x`Y@-wO/A2<~;qC9Bsu2ou_{PUpuO<L`fe`2;|;$M65|AJ+5j0X7!mSmy/yN*WpS`YaF}8b2r4_7BFj61mGFNj&^603km57c3dv=RcYw5&7*8%}1/p5dGTV/OH5x7Ypn8B(wE9I!4ZwDfl@bL*p6bH^p;}1`GGv(){kQ>KjxjF5mFxAr&Cu0)hD!GqUn2H~pIYNbVK(<jB4SGba|k8Y2h%;^AvSpBgJS+$zBu-#/4^94;Q_@E-sUr~FY393KTb&(6{{yGiCImCdh72HZ9MzZ=1e3^2sqx!B$`z~tBv=mm^)Lb&);02)jzIrkOfKoiK@9A8q!B(*UA5dcS^Cl(Mw1j_)w*aYDS=HD}u2et3xB@9LPL}E4%y2LB-WX;6m!nyOe_WUu`Ash/-C9d/MN+3E9O855$LMRstFWUPw*X0e%0@%V0(jEioKHxM7%B4jK-OvlX56i^&%;/#-fz/6G7}y^o9o{1LMFieu#m7fRy(B/42s_HmIq2Wq!A2bO<+gr^!ro9Hwgf53EFlp0-_Ec+>AgT3N%_pxFVwII71J65K^i^0FT2*YKtWUj_}sGT^^_6AVChl<*Ebu-z3a}iC@IEm=Z`XF{q/NKQ#nQxAh|rWJpA-d0no$9CH73e+AwCp6*9n0<h|N|Q2xiVT|dWD_rKBwB<a5d3/XxHvMN*nJi1j$kpcGo+VobnII#x50z{-%=#Yp+1P)<r_S+ToC$g*t5P<O-y$(gzC|I}<4&Lqd=/<XB(-71W*!&/ViYNlK4Gc*1@5jV1-Te#{7V;InJKi5&uzT3i9_8ZeCk4|00HYh94h0S9GYt#bA@BPF+QqK%3aIt|2!Ewo*u1^j`~zzWKs`#o1MBs/58oq0@9VJ43ZPZw1@kM}QX|wtHvSbQD&5BAKNUOxF6kc^<g~v|HO9mA-7*#KL&)>Y+4m/o;go)U1^~d/^iHxE!UZun8jmLXZUY7fJtOF7-oPsz)cYya`X<VpE/Z@c=JkWI;L3S|>;Eo2;QeYUJr|@3`pW1cC&L|Y5I*+`LXpS*4K*a`6+-d2FW}ZG9uFGZt/_%87Rw^<4hbk6_wBUk`u*0&N;O^^=*%~QF%T^73nn-02k02(-@yGO%p}>31H%/^$1WDkEH=sKti=!SE3v@QD1T)cKK{`W3gRIg6czT|_%tQqDbEux#Oe;<*~c_1DBITg5JKu4/^*YhK*m1sE&%^B11a4g0N&=O-P<yQ6k6pYTEgsP^&{~P4Eq5xuH*bSrw$FtECtu}wdcbNpeiTh=$w~}IKK#gHR2o/DETi%GiJ^s0{JrHHpTTv0|g<32J/gN=kAva^aK(3$|1w_Ox>oY-tb518#xvs<F#}jLD<{1*q!j+D)K$T4/UZQ{No^QAfGcKO86lWTO<t6Kj+NZy}|710f!Fj2@mcSQ0>Ll%*P}N9;@67G{>0Xy)X#|p}H6y8naLxJ>-8kE*TD3uKF@6<KfRSJqz;1{Jgg+{ayzvv(pJ|(AFz1+7q;UCI/-+y#vig)&tNH&N2)gD7x%lP75eTVjnR5H|gB(GCV}#^2720DfBVrFbWMq>93X^(=xp6F4YMx9nJLl3*SBeF/NgXzPb#|=aOW1(b>*>MD{cG6=}P_`P}a)AGSaUUgP5TFIwpdR^6favnK`e+t4)n+wRIIQw|0#xbPoX6y7V+2(p3j_#*z@#+}pK`wTPH7sJ/21<aK%$E(_0+$$=`Colzn57qT3z!ly8#p3Zn^}Z)J3;mGs{MGN~_uBj~#p2$^#OW/zD&!pk4(;=fG!r%MEDiR^-a19$Hpmvx9=*`&BJcPtASC}D+7bSl&I1!W#mDN`(Bf3$9cMQe`x^MlSLOWgA-O!b*wqKURSUht4%6i)FDf>$H#EuQD;SID2g~c}^6C@B0|4_7)D|uPDDNr|$;ja)&jc61M$F^P4Cu_^yYls{3-vJ86W##!6Y}Cd_0=%F*uOb7AY1N0Hst0J"
"&PcSi1S0|K7u+P;;|/C&;>;fr1G4fq#|qWZwZULbM/!D|&oJS)@VO@LH~F^Suof87=mNlBU)ndu6Y|*X-}1Zi_bk>e_6Oc1+3BbuwC7sRXF&JG6yLbVe;(sZ1MZKu$FeHO69=w@bOYEv_(VJ=Ru}QrL+tj-Lf-m3=/O`tDEP@n;D~)QGVKWJwD$1^>~6pWDd1T9J_Ebarr!(g@5@Nf3k=lTWzFzT6!IfD*h3=WEim3y^xM-1/(x{ztrPe*LEJp_xF)~9+}z#Puf^0ltlzKo!URPiDDx@V4H^a-N%kYySjG3*;9j*&2g6e7I;!/W4eG2N_2TS4wJ+}0<IsAAv&rr$0p=y;H9kY{+6C#mH^(S0@67>Pwcae^JSwcOC&kqEWg$2tNBp(/HvbC9N67FQ#{@U5/tbqZxb!CAHRK-E;;JB`(Y80KHo(ou3a!Su38B-=D8oYLDYzurB--ji<D$7|r(H;T5k$c{H>rFXvqUKyx|-T%r{FGf/|lf501V/w;Hz1F&7/)u4eHn4Rga&^G5bV3e/E_Z75MC`Kh/dbGP|Ve_s~1!FYQtz<OsJOzU<*^+b$10>&2QA$lyo-H$pus7}_(iE7HgS#JCN<K;WVBYx+Uzw&%nf-~&<SK|jZ(Q&iYE//i270pkcJ=k%c=%vLH_MaVpUrRf(r*az_8B&yZH_7;l-#nR2N5)Ue{IRW>K_nE=m@YXp3V%3%#6|eUDK-nG0W<g*nJNZ#W8NoCifAt8<9K;HP5INEsqd~>9(Mv+Y>Kvn867M)q7aqO-VD2@Z=NG4!(9%*r1RMHC&(*agCaA|u*f~}6W631f`2r45+ZwI8/tts)hX&Oy%ghtcAjjm>=`%m0_9m^i7O~gx4d%JBNCfQ~&EUSuP7&+l>PT5;-biLx-NK#+Hy^Ui%3bbP6&xr4<Elm/9rfzX0m}8d)Ey|S8kXNg^PW%XMd^^^=;ke40pv2!ra+y`@AW1</|c/D/~4_e)JO^1LKqhM_AECfTmST4D;ID0/OP|!-c}6|F1yO$/KBbh^a1p(#S7-||5{QMEKDQw>5NiWwi*RFF$%OE>d<ieGh7%O5%&SvN6-%Yl^E|%(LM3Z%kC=>z3wtM`F|lM4I1w#2G1cV-76~{2/~ko3Ar~Y6|m9P*)s6WDa`/AG#wcV_xHdau/jc5BJsW=1nBGx-T%Tn0Z1khB{!@A-rx};(KIm(02#^@FAnY`*bM~g;^&D=77rcXsP`%C$`1|(_SNVIA>f;vCEySFMg|7+-#G=L0lo0s@s{Ju8si1X5BcWr6sa5WISLf->/-gD/mrfV^G-G/&ho=f<odTQ7a26pb=|eD>A!;#>H{<B{H-JV`NACJuJP^r9UD$b8AsF9J`3aj8s;bOz$Gsm60`/R(;)H;7xFOy65|ufs~@ue4%7Mr_}Ahf#|pTA3MK6M|1Kj8O0xG8%IF{/9<QGF80hK}2;//hA0G_%6dr#T83rQ>u^%-K/Rz}bBO~Gt)+qbu*zXS{3^ONSHP#/k{~skV2pHPu9S|fo7VJ100^Hc>)B)`E/|}@x3;mD<^s!g+IO4GY(B91V`x+Q1!Ta=)9PsN0AmqaZ0puaz8b%rG^WNDj8w=Ks8Yl4k4cO891P1r<_WAMg`t0%m`Q;a<`U3Fl>%x{{@hUCoAu0*+_Utj<0<g{~&lTt;=Hq}eA=SO@7(=A!{!8s985ii}|M<R!/nDL{/0-hfEaDm6ARqqO48~ajG|lQG<jis!-y{c-E8PXm(Io2*9RT$B9^EpjzyImAy$c7)^8_lvBiQxd8!zK7;/NG$0S4k1(B^=(yg2>O7_~O+/y~ih@yi-ZJt!db+10@uDDc>ev;mMD2`e5o5A)rpHmS1a^Xw4`C/$940!aD}_u3<v5~T^%2/>I7<{L$2C*05BIOW{pD=(!g{rOw`Iw2zV_Q$^q8R8Ta/2+N;`5gT4M5s&H+br0`7#CyNCC@hq#QJX2^$0NhE8NgK-TTI~`_Cq/Gc_}|#~RDxCB7)xG_cRH!3hB=)i=`HAItms`MKNw"
"&nfcw(8t!s{jy*jn(oA}qT2GmImb2MG85Xy_1HPm7DChVz}eb4JO2XB&d|i)T_iO!8bQ3UM$pLA<iMyR)kOw8+2P|H+95^S=ckoGxC(#IpfkbnHWcu>wa</d`t$`Y#u*dt4lFjw4wDkk73&N0z`ZjQ8$f^7fBXp_@G}Dq`3U0^2IvLS;Ihd>8WH~C&>8b4<L-TM/T-xa((30W^C%7h_1^7L4pH4H1r#LKGV=cAGAI|%IROAG$=rnZ<|d_U$w(F@2kF5J7W^v6DJsd=7t#9YKI!W/#_IX=>)*2@@;SyvBhvpcC=I+kBE0_HF(D%e58%cFvA7+&Ai(Yv@6+h}ClC+t=De#vLarTVspStJ7xVVj/LHX1/m}ef@e2$X@j$aAqTd<YIL47SJh|%NIVZyWD>#Y^9Ro2dMYdrIJ|y;V/@>fQPD8yy<{Uyi{t!6h%0W0A5TqqjAru%GK=qFR3_~Jk@6;XU@)Ef=q65JP>ak&s#zrbFIED@n)VD2d0S1-Q*Ao~oyVCm@|N0IJI=^t;)<nla2pt~0GQ_Ll1O~#sIvfth/KHNVAKlI1Bm$%O`49/e%%b1$7xWslycZh!/W#h0PT2XpKLW|MN2C7N!+$9WrNIR^`I%X^XBU}8F2JHEA_d+cCiwdh88Y4G6$QHKHq$Q#%/giz(6buX5fs}c$`|76-|asd!xtVa<nLiF_68g39V+A3-YOPR76dExC+bJ|5LL(4@FLeq+%Ny_=k_mRzUa|x;=3JN4Gu5!5*7H#B/f-nE#&Lk)#(fE2K&$FTIK2cG#k-@9kAflB/>oIE8q;I9mpcjChzSy1IEtvE7Sw;y6pJV+T~2vCD/wn|KHZqA*T}r_V+CWv$F#a7fvzeOg|GN+S){l&@/IRGxYuWBS99877h5xwO9AH$0Pz2B2htft~tN95M3kw3%|(W`(+bdE)gjA7nJ5aa1XQU6E/HP=PMyM|15#jE4y45i0j*^>B%$B1||skX#Nqj9Iw|SH*PH5*~Az8yD$R^3f90#X#Ydw0NiWE8`2I>HPzK15miOkUC8AqwA=N&u<NZ`2cxZ%%^Ebd;oe9uq*Fe^/p*8t<wI0K;xD9@-s37I(n};;pG8Z${{QwC>WPq`HRv8DEXW+g@iyJK79Zd/`YyXFD#Iq#))m{iKm{V*^(j3lB{;7o/!zQz-|//u/X(}v1NXbP2-if8>;w)4+U_0h5I92)04>;J66fsgv/jjuLoU8Q-sLAMMMwqYFA>F|EHC4SqQw6L_j3E5-Th2c&/YqF@CFI!TmsbzLIwOiCmRyiF3bis)D9&U4dMhTyZHRxRR-m~I5#96G2YvMx6aAVP5F+~1{3Tr3EAWj8qFI7*DL<C_m}<W>ehK}DjP=1(%/_VBqq)j/QP<gDc2Cg;r&u69VPh4*&Q+s9nj`g(lATuC)yG2^eF%UA<#p~`O6v7^DYF`@9QxuH}V7o`}Eok-sSxt>lvbd`vn{#=g`(rG9@X*2Mpll<pfVN)W-@0/~Ngt-@!vW8V}18@w*keHWwQvAPDv@8Voqg58>(5fno+3#QXRw$NJ#-BSHAtIrKe0A<JVsyveWx*82M4/_;fy0T0*b<i&w7!nxWL`LGo(y&5)SEk/5R)C<IO#>8_&)-HkNP242A)g|S*6(9285BDQDAI1Y3@c<!xKKnht!#uCH5w*p_6R1b@-TdX0z7-eGDG)rtT=-S<^90XE;MGrc&vwX1uLAb*XeDL@9}+my7)asS-|#|0{z&7/jH(9x2k-4K0r=k4Ku9Bb1;JMtEc+>QKioDe*Xt;#Boo=+;p4L|AIApON#Q#5!RWP3*sc8B9iG(S=Gt@@IOfvr^UyQy97V2M(Vb@_)hbTa4q>YexdqDoxg|d=wf3R))Bz=ek6+`<5MT`#`^elg8~^hHBg)AV67=<f;2>fbM8^o=JNNnj1r/5}{uja60#o>aI`vDh1rFKpu-2qLu`q#BEyT_1|Jq6>QzUxr5BV6p;0j!q=g5L3G3+MP2**MV>-UF)H$49;Ft8)cH4G3q5vLs-"
"POmQbI<qFqr#L*%ADKHU`T7P6ti|#!_1oCy2ll<&#|{k6BJ<4LA5#y}N_D4H;J4dT|5U+DVlmM1FS!N$%~`{{Cl2f`JEKSP4_tq$z1Rz@UX9*K%0sBc3(Y<KbsHxq%_sFl/nF7yN2SG;-#AfVN%S)=zo`n++9&M8#$zAuw7IjZ`Qyzo`ozI0ipkE+K_6c_2qLioP&g3{MC;{!(+3=F(y#fy7WJ(V*+B@qaY2<;C)v*1EbJQRRIAq9Di@_<=iAB/P_j$V*wo3i)C)wbDx)~p7{sKUBq&zw#LY_GPxm;$P5w5%^&%<Gk0Wn0V0Z=N%B|WyzdzGA(&FiTNXJ(b#8S(rAqc{>vEcAo%IoYPt2{3_O`SAAB~UObJP!u$U;Jd*`BPxOFRe}oGoNjxB=$lv75eoU%>GpQ>#%W><C1cH1r}w/EptcO%K7}CN4C*kwY3zO<AcEpB1-|wQq{w1DkEuEUi+/dW>v`cPUNpfsTLsx)wtVk/S=t@e*+cy&8Z$#&A~L)DyOOV!q=T;pueBbGQ|MyIpO&X5!R+gw%s{f<kPF_(c~xfspTLJMKQbm89w*i%_61NxJ0HdA2}aV$x-aZHakyR@)9g3^fE&>{z%@++TYFW6wl2$+6UUdq!%A6SQ)$j!vO!~*{#yfG%(RbEZV@vO&>qIHPs$4A20I5&fB{Oq!AkK<QiXoSKJ~y$}RZmLGm=/Kk4ct%hCQl`y*Y{Ff8Ll/A%-m*~rA=C*riz+z^4q5f$hd1/NiJgjeB4>>WF+)ZfZL`~1SO%MAVyEhq/+)7bqYv+Y+UI$8iz2fF}B;T-`{_$SjtGwvqf+c6N=+w#`Z*wWT9-2>/Op!t6_De)F+-a_{H67^5uAvL$#)k9M3P2qFjZ|Ym>`st`59tglF_/d5i+}HOg=Cx=W=&R#XJ7g}%xbLX0W#tPQ5RLz`n4%<CM=)TwMXcW}VmlluL/v9cF8}F`T;+*x>Yu~/|G&mX;;/%OKM3HW&ZHeF_M;|>73Iwa-TM8T$L#0QH_Ip55x4`^Bp3cp^BzGVtRPGvC|^h`*DLGI%Iw26&jr==`0Cx+-3`(2JsE-0%d<A*EVD63Jt7g&9LD1SxF^+/4j##r%0B<e{Or%!)$l3rDBv-}9UI^O4(ROqy%!j@0ad#Y(9PM-BpXc*8zlVOOa<P2=%qw$tUvPA;EJh7sQd3YOG8z^3kP{XBje&bKwwq+KH&o<^7<9YCBxtq;VpwWCGZg*E#TiW(7yChtk$d$;Ob%|(gx)qLb2QxXyVph7bdqHpvWXQt=7LP{#Xm!<n5MK5jn!t{z=oVB>UG59~0IRFW3j>*ZBzd+Ya*Tzu!nY5+e~W<QYB~Kn^ObF~_9u)ln|)1sW~pRoB|O4YRxm&k)!2`WoQ!`u+3#0Qn&_7~ewNH!eNg-rc/VE)7Q`<-=4I1jr@l_&WlrQRM=<_7^QT8wJz)RPz+TDc{T<$QL`T<mGd1yZA<o*Y*$h&dCM@!KX6d2=d1H<=`Jc6UXqs1^xbk();ba7ZJ@E`L6#M`ypJ@A3F//62q8Rw;`_p^vBsyvj|UO))p7e7!<=/*sRw-w%zi{;MQ$aPR`=PHor;mT39_NA~K`VK{/RrPpsbp4&>^NOye%={xBxF/_SrE=={x|Er-(`!S_hcOGivC-n}`hU;%7D41rtVcj520Py/B%5A^9p/r<lfFx1lpM>%ap3EJV}1K$6k9|pY9**F;4VcH{0y~zUrw+c(HL$>$N^fS#TrPBMMAKX3HEA$2Q5-rs{#rQKG&@{9<95COyLh%aT=KVVy2p/{;6bC9CRy8Wz=%i#NRDst7*!{`F9lb=aH8lXX)I-7E0r)M>Hj;{#>*t)Q^coVXGMV1Z1;v8!*hBCQ=!hrx5bxPC$<cpYyvjDx6}dM0P2|$qNmD8)I}Hlo;MsB=q~l1rK>mXEs1`*XGex)5JJj*I8~z*|S12pCF-FEI+xtK7>Z-~=u;U{O(&t=2KG-wm{r}MWIN=PD<ms&a83!I)`@kWu7RJ|A*Y*$f!#w<f6#ya3"
"-V^wxz26e&)F<~TSqk|MDf8+V0>h&r=yN~y`_BRXDrdsI8RGf-Do7gS9{0%12{|w|6!hB69M1jcC(0!p=>;ha@Ac!#GW|/&*y!6m(dP~uA@&gg^wS{dP6kLXOy2G39LetN@-rRFIW6xOpYJ0oBSy^J8/-simE*n;^)V/m$bb0S/vpUmtKSYY#q{9|+R`kf7u5Xp$Tj{B4$1nm1OZX04)p-q>2XIc3/VPr3K9|!7%bBGNzW%S|4h-GNEp<bBi|+ovH}e0#HMAk-@3LYwgc0$DWEYZIyfN*1u4)9Sr|*|RLHi~*&RbC7dJ)o=-Q<3Rny5L#l67p(ely084B|zv&Pm8uf_)KBqebd{1VQ`Li7;YJ;`_d^w9O%E/8<7e+RfI2NCQKDHM~TBhs+#JJ#LY|H2!+Kf%OLvba/_EuIe;lJyqH#>~CGO7q~S{RphR<)3&`uH!tNAmalUIP^LI4ZPJqDi5|CJQCL)7@Pz>21fkp-tR0o6SG8EA}r#y`vD@U7u%^;p7*oqxdbp4D(Us<P==f!VLnA4I@#`{CrU=_OUVNZ^Tp~T%Hana1pPS;!us{b1)KOL0=kP|wZGl@Q7AxvgZ<p2FWnU/8nY0)90%/{Tv6M%72C7*<I$KfNi3n%4d&7J<-b)%`vtb_u2bqB#0XOlLh&u{s^b7O)Fm{>HpJ4r`vBbg7t+_lBP%Y$Dw^Wm!l@bZQ2+N9%N!R7IU~wH7oPe+1!n}{`}*f4>ZF`%#~BI5$|DBG/5xh~xFF5gx77;UKJF7m3<kSHVbfI#C-dtU8#EQ-F7gm1^WZGn@EQmS</{&p$r9oV+_^zP7xUP#0mdXUFeLL9{Hp~A5a!*i%iOr2{Rc1FN<6y%{GZesQt&d$S4k5(DEHe5IJesPf#l@v$))%Ew*un;Djxa<-^fY{2nh>&AK<@|;mSia%dpEA{4DVctPT3QHN/0v!|*{XyIJT11~TLzG2|Z(_ww)eC-_S8CFv(8;{~WL-RdF^f7#^_&<A(R;HRb{TQN4E-X-tX71=Sa7OBz2_w)-G|NR<@@2MLG1;c=/<q(f;</PVq;MTHKydl%4)Y>HK2ofmoEky+2C>O{O8W{iM%)17}GSvs<+UWh}85})M2TZ<bAm8%i`sXeN_1PBk+z#gJ+9XH*^S=t#(6RyO$Q9GDIpOHr2LIVO;tgdlHz47>>IaQU7PJgE8RR$s$Smpi{}1/1LhBR6{S^V#<m0SY8}<Ra/sk2%`4//aEW-5%9@Es(*XrzrC=<o5-aG&G2(T5${lw$iAS3nop%~rI7p(&k^yvlH<_TzN<*s2P^7}{_*9Odu=HjwU{m=HVJ~j2^0N(rH3S_nOzup`6+Q{q=+RXXTEdxj<4Mx}7CF0x)_TnHNfqok_lpyQ|-a0A{59uWH<I#wE)(q+J4cPMs=f8J#y$9YWUPS!X5k3(93eMXY7~Bm26*%hb3eV#w=-FT}AlMct`w<w-ANC=*pe8)w;sT3kM1|!P9w^<MB@OS}MGZ09=G<Nc_0jVODApdp0ou(L&JW(}+8pjN<ph5S3(x92/LqI>8|>B0/^exyy&Cc}/FK2wFFFqVsrdZc6h6i0_zuA|3f;x);vrKHGYabP1rLz0(%/M%@a`7%CNlsy`!dn=1=Obk{DJcL5hBdy-6PAuB_#gbB/x4}@+ky*B^}f81t1vz8NmVX5;BYT$V@vPCg`Ol9TV2u)+{Rt4Ad1YJ=^{|/8HrN<`lt0G6ly-83n(|#@X4ZWE3i*|12IXY|KI&UCS+o7&j0C>)mG;/RzY~G&m9b8y>>1x2^aN$l={3=Cmf_$p`<PKMEf/AS5^t!Svq#Bn0D<<KbvIM9L)(w%D!~CL|s)I7@+>AL5fe5X37q1@9Fn<mzWi!2crmA-hE=w*o&AyE34>V#4IRKF-fO`Ulw*D-{{W1QsFOB#`+!3B^qHoxes0E@=aBw_TF9^z6a$#8Jb;<07gd0vq7bF9KQx8bS*lKqDX><GZgk/$H(h)j6it)zZ$lAtK/KtOL@#yKVHOGb$Iwb4vc!"
"s^`f92l<%z!hfwe=e~$jHswz|FZ>3XN#4EB%{4J^KvLW+<m$74tK416UK1Ya/8NF5{-OcSS=_Js2G0N(GT0HRaniuu<FVW(-r(xV*zL&R=8DLi&/UsJNzc6$Alz8siqRUxxi~%+PFjWx(WwnDv7b@{K}5D114q*N<^(nnvMsmJA2n+2fh_E~/6p~pv;0D2&IRh;49YG>5<<lwv@Z$iW8p8{VE()n5i;tZD*ZE~Unvf`K^_9bz`cRc/NFi1+$6;B*s_@{6T=ApJW5TwAgvGFJuMd<+@GGn*x6&)AoOjxUf{MfH95#rFAePqNx;Ue@4e(b>#V2NJ-wpMw!jCe+s-o3<e8oYn!N>XDltRLF3-LK`jiCB(%0dtrDR^ZY6tf+Dxu&%q2yN=1xZQkxqkq!#l_V;<L@yc6${t3A35HrW/4Vg%<vHxZO$<83Hl+@=FF0)qfNiW9HgCwI@<06$L{T)u_X4|8b4s/VI;o2>dH;l/Pv7VCqUFqulOn5IUQ3GG50IDXfyM<o#{9@vO)3wxxGa|rOxLID<}am3_(PG@VnqCBvV%DJkuUL/153K6&d2{(o9p;|K~gYQZ(BFn9kr=pyd`wLHorU(j2;4VzS7u6)p}$ARCfRu8>R<zAQ~lE;8RL(of{ltgF!{tw7)GHxfSU$w/!zbHMN3`P@M/5b*6zrv^#V>EE>X%R/ZWPWs}fK//85j=`VTwjmqKRRCJZKP}Rt;oBy*1PbTy@*}xUvfsiM95ZSKI50lE=@Tmo69`s2>nm^<z<0eN&Kc=xY#/0_A2uvU3fjXTEFnX(U(m<j8p&Rs`sl;x-`^j}63O>*AEV$B)u%{5=B|h-AKc~F6WJB%UaaNEG6E_gU@@(Bx1v8Rp8i__5k39Zx*O<o!5zjrzaXpe93K0y)FjWrQXJ0%uN6uc51IdL@iRdaF3lk%)J@^uG@`$QAG!rG/|TAklO-S7FdbacS_9+<)Uw>7@Fv=-CRDjkvf2IGVmW6kEhRU@1}E^U$>P|5heO-2qMBYg(FhFMJ|G!C_AWI>FT4L9E;S&~N#r9h{_/Zz9{kA^/vpK%Ma<H<I0xV/<%uJ*y2PLq3+%}1w5#mpGNQ-&E*C&2BQl&js-qM&@hCML91-c~^C8d28!f8@%=~fpBK9B3%=(1hFbx6o8}RZU%nj2T/rCDdMgS86$Vmp(9l7kU6T{{X$|D`sviyI=5%eS7CHUq3%hTTx-#zQvBSXj^+vn^gM71I6IX(@*$P@z2`o<&s>m5A;yVf<b={9vDP0H{jHW>WyOz-g`D&{k{AmH&j&KN5B{MF|g/usm-6$1>F5ETY8@XORC1Jd2q@BiEL!`9lyA;GcWMCupWF8|gm`JXf)pkY(X{3!&Yq$9|#xerfXv*g#`&O6V<*GlBeG&VLd+6px_b+P$GDCnc3LBPfL&0ZK7=xH<7z`raXBN+9KmF%0s6eAktSUFil+W^kcwcYm{22H(1veygUC;|6dI45J!bkt6=o!i4`*;a2V*$go(kJmpr@j6XO@G41F2+#V>B|8#UqO<x8/R`!cAmjU&tba<KCCNuk<N9|az{{aayVe9EOZc%|1@g)S3E#vpL~jWl9Xy&&wY4<oxy~~KK0wme;Ve4/#6sfu#x<~)1uIS0#Xi}vIU*wb@d>j7Qw{trAl@Gb3`a9/&{xFPM7/^JD51PG%|tQZq(}L(Ya$TJTN>-X$GoxO#SOwO{awp$0@(!$AMZIAOcg>@//hrhwIxGh*e;mC;=@s+#tmMze;~6+CngMTFVE`tSVTGCDYfEFQ~X}(6T-Rgwgf%L5|An6(J#Xkp_uan{}ANb78}eC0EOPp-_Qcp/~+EqQ2ewi;ca@J+37I#{~RF3xk2~J>cLQa#}dlp2`|#bzCYjVE+X>guKGU*Q|~%16d4--{q`zMwMW&r(4oJw2KzJ}#LU3P*fb2nH5=@)AR_>n^uWdA2Eo}71T)Pw58wpiJrgPmH~tpB7aZ2fv+)B*&mZd&/o%k@#@zD{P2Wi*AV@hv^0x069~evJDeMFu"
"IOsp&OXS;s{s8OC^4/0RA~W=+{<eUUodWM&BlYqd;2f7*A;_H~KxRl1Ol`~&ulOEQ(=XQbGW6F=Ca2Rasz)0=tF5hT@#IJbs7@HYBT4J!!>Uns=*BEwp*ZmfU#}n!4F+gFCB*&oX!HlHDMxU;KAzUQ7w}f3JsJ-v6Wa=N$hhws^VNYa__F-=6%j2PTvuKlMC~Qt7`>*u*SjUY2M/scQ}j33-qEc)Q7aYuNeIO3Jwxjy9Ka_</=-=z4IsYy#4uC$Zr&{<(&kwl*9#ZrVY{By(+9E_rv~TP9r+2^3fd*BFw($F+}<;|>-wy8Gd;>i_b$BC=Jih~<`$DmJPAhv>knYz^BE;=$^+p(0xsy~=eV*{C^/|y$v45z4dnu_RK4EHt`#xO01P$ASI/}zKis|h+49CQ-wx^E0S2%/+S;x64!1V(M@&$w=fghs_#rMhH2BZP!MIKj(heZ1TJ7TrGd&7oNc*Jef7ap2Vd>ci4;;a*GvLfd*0xx_5aSlc-0QwHx0ojC70}wk5!%ee@1FVZ$GJq}>/I^2Mcvg6-K*R_/-^#;2Oj*s%U/T|5+;+X=OH^KB@Zg^+$7eyHWnlV`6~YuK>M#F^!P;9+A{fE&_&v>_QubXCf}__%`YUqtR*MiPXt8cJSWBS;J!3U*d)doe@4zl+wtp6H0VXoHc<nP4#=N+)#*27=PW5xw6r~2)=bIEej)ZZ@Hz%jBDet|SlmLZAJODJDMUk|5)RA(-p3Hk>c)Rk@gcz-*10}4!s03s7Y(cT=YL<My|neY+XOKrJO9!z;D9}P$jU;H)-w*I*hurmDG|/Ev`ov`@<q|=!Y}I3SQ8y9=)#ImH`_<p4h}W%0w@7HzDdY||HsO!JnXF_+49D}xiKcyV/3^iLHhvo%-gTM{{-O)EIzg#`{)P-I@eU|Jt`Z@5X!%(-w#hs|4Z8@&crPwnFAo-bsIZ5_%0z<4DjP4XA4HlE9V3@2>R#dIN8VN3D6VX$JyiEFz(0b*`E1G${GR-0SxCF=e%tq^|Iu<7)B%tIz*i#m7NDWvLsO/FjF%<+u+&z)*QbP+9T<_5!@5+=^{cNSsdNny!ICv;I5T@t_V%^IKT;/>;=g7Q~ds~KFQ$O!3HU{&jBXcUkXm%JP*P40{qw|=<)et$sP>)@yY%O0RC=rW;qAo*B!Z/64@bN&HLNP*_!Y46E5Sn7V+{k9u!JoD)zn~LO>gYP0z_h-79~^!yU~$+7BJ&G5#~{3&;2svZ)FY8raMG+1454&dA-GV8Rx/5$_NE=g}#O&#No|u+vBu3sH0xz$600/q|c*urlS^CL#dZ(J9mEb`RR;1>n^u0=vgNx&~MM{O</~(n!RxC/GykCe6eSvl/8)o(ePGVjncU8u!cL;kG|x5+A>@%q^fn0`V1JNbF>|F)}E$#wN>g4lO!Sza9AI&$;^J`AX<;S_wJ{9Zf-8`pW@SFg/kwCEC$P*dJ54>HJ-C&Kwur#SHV^KG@qr(u6B3>CbUv>cnkZ+@sr|DWcGU;`*c`7bBBR$/}-TLEF_66Xfvf7}~<=@){A^`SaB)^V%siLD;Uq)v7%E_!Zm`xDwU93)uTk(=(PsUbP;|MoUZ`K@9Kv4MZqvQN{Z3-zMNO_SNz)6}Kqu=LDKUE!p-Q8_YLQ/J44=>m9I<$;Y!UMhoc$6|WxEEHwhSGE4ugT*}l6&AaEr5e^FAFX-;S{<b~WP~Om*BpnwX#j@x~*4i}`#Oui3%_cR-I1m%g8!XGw9=(B-);Y)_=8/llx$7~}An>mE6ipBRDFE|-__W9=(lim|x!3GJ3E>6y2m0K*wB8HP_}Jn/r{(d>uI~Ic|LpzjHqSpv7(+`6I2+jMB`Y~dRH_Ch<jr|J1wsb|Y~3US-1PFo(BI}fF2*kkz~e6T6boM@vibxnQ0T^)4x=kt3MRkJG6B<!<gH{b2nQL<AQb<u=+;LZ2IKeS6#2xm_YV6jy&>P>N$C>U%GMV!{SsxfN#V%u;Kp4I@bdYk+7SpA)yL)3{v8|cBPQ(lP%GCELfzjWHqFoj"
"1}G=49n%*Z60{^$VB/m~+UES*HS^~@tr6AK)$a8j3IYPcU)DKK2xJ#BJst1ZEipG*Cc^eI%JbGo#{n4uR}Cr`_Ye643B(cLFxMkGwd}mc!xsfbsucw`G4{@y_Npn)DLl32A|2n(/Jw`h<mX<m7(np|wEpNL@dP2-6b8uu7$+e(/UD}fBog`O#supPNh=(oJ{QvG+WzVD7aH;`3mp~$1*y^2)#N_rJX_kyS=wbVRNL76Cf>p5HaHUB3m@Mk7qvSZIr81Y#/z~H0s6#8!W_}rBFYme$U^)NM!OU}D>2+cH9Ftk2uU>jGtwy)=GSh0zDVlwF7^rz%TDs;{iMkjGQ~>*(#f=Z+aMMo)}Z`LD-7VvI@KSr9Y4(1B=of00@=lc1^B|RED/Xa%HrJy2HXqdK-J6bHXRfw*XZZ}5A+25+vmIQ5j<m)MCA|31{t}>CCL!C^FJ06y|32/^5rs`Hz<s}_!-wqGV!eqFVOK7yD{h32o=<ND#}BD2N++{!TJTTZ0*W3=K>to0<sKb{y62+C)OMi8!vU=MA694(@HNuDhoQ#+m/aO{2/%*y*=s7%G1iQGu#zQzU/I<weQ=yE&e+z47mu*K^*)ANAb_l*y/wxD+m_OF5;cIy-F$GGz6mND!snMIK&CfHnQo;BP_f!z9<W`_l++8s/S}wqaj;Rbl~gE>8B_jH@)-UwKqb>!^;Du8twGfJ`dbTx/_FKFhj/MWzr<X^IXld68/>(MZWni%O`%V&m8*5CB5AvqY<<7/;7*pYZoZ@/XgeO_3tVsH6V<X`1lhuJ1He3&gt~n1oz~g;tQlF^yj^{/Lj+}B/c^HqTck(KPu%s=FgCCE-e>kK=@$(/l&T*Y1#wGo5S4^7C+z0NGz(ZCdI+v3<Bic<N91d^4YT<B2>}K9G=y@rr1N&^B6y<KlZBCq{-g;m/gvO(q}cyE/J/dAIl(NULp$v/8gMqE/iRDAMn`Tff=XL`#v(-DXSn@z86@/-SP+ELhj%/*8;$O9>>e#6dn5l@;QnWA6G#F5cr@2-S/IT=j`7uJI+HL4g$cp%2wAn-Qu~y;LVt8(i5c#sPZl-6)GRr=<54oJ3}uwC>L)Ntb^C6Y4acB1Qg/Noi+deDGu(@MCj$u`n)*sK)EsFOVY|N/V>AW(3B_uyq*K<<@Lh>Pw^G^2iDHz_N6b$>j|zM3<R/(FZTEz9T6b)((*mb2^iQoFv`U;x+NX@/oa*Wv/9bG*!N7#2}=2t@#EY/rQXB8Daj2%E2h`$TLC{Gbwxt{7z(-RMfD%tKHv}91>4sOP!AT{)fgzQ!PmbA$sHp*2/#r+z6d)i9vLn*6sj<gLLIl+;<!XnMFQWfa0O-D!4KXg&LJKl8S@0VQBczZw8S9F`;>V3|M<S3tUDrC27yX6z`!Z--2+9+J^=%o!SLoK*_!P8>@sK!+$9-}`VYJ<;mL-o`C|Dr7C6XmGSwRv=ml-pNl)_pEQ~nyup1ejmeU)_C(z&/y8yG*+qOC8R#7GVwnM@X0MH+<{L|y(uP4J0>SD7cC-GT3|5UQe%O#{vw<v>bvI`>klm>!nz34FBAQJtsI$zKZ682W#AQz*`oRI>IW!l@^^Vi;`Pd>@R6br;{71zSlUY{QZpwVCH_N=S~vM(mLB$*K0%g0IW0ps%5J@4z;^S98{-k$qI@J7_<)ATaVGS^Ty80tao^bPQ1LILF!Gs7G`_9^z=<kN6>EUGC*0NMq)%@_@_CJg5~zSX(O3fLSd^ZnulHNZY6JtbD^9t!CIC>qIGHscBr=7^eBCpF_3@BS0t)!qot2;9^+<Gy7m()9q*&/A|~9@GNZNzl&o7VEsz0tO1&FGU=b8ui-s^6@GGHYWG#FBG}`5YN7*>#kZn;OvH!=HZ}(M%5+!)6pa#%^oAXRo%k8$nn{^{DINk+e1e7)VSQ/=dyw&C/rYP^DCLEy&}/ishff%+NK94TAtS/M;F+-L!J1W;R{xHG@{<q#4!#psV_Y/<QOG>mnp+7AuKW}x0r(<(Jdb!4J4c_Ehwff*e%8^"
"kuGX2J})6O4lqqFb1u*;A1)UxDKY0Rd@QRiJt;El&M1v5Ybx@oX^e6#sV)K~BcVtw04~cc<`F-7l`Q@&11w)I=@P_z#V!0S3o3Xm|169wY9m@D0V*&oyeyL}rY58/*C}r(";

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
