#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

namespace pitch {
constexpr int H = 44;
constexpr int F = 96;
constexpr int M = 20;
struct V {
    double x, y;
    V operator+(V b) const {return {x+b.x,y+b.y};}
    V operator-(V b) const {return {x-b.x,y-b.y};}
    V operator*(double k) const {return {x*k,y*k};}
    double dot(V b) const {return x*b.x+y*b.y;}
    double norm() const {return std::sqrt(dot(*this));}
};
inline double clip(double x, double a, double b) {return std::max(a,std::min(b,x));}
inline V bounded(V v,double len) {double d=v.norm(); return d>len ? v*(len/d):v;}
inline V unit(V v) {return v*(1.0/std::max(.001,v.norm()));}
struct Ball {
    int x,y,vx,vy;
    V pos() const {return {double(x),double(y)};}
    V vel() const {return {double(vx),double(vy)};}
};
inline int advance(Ball& b) {
    b.x+=b.vx; b.y+=b.vy;
    if(b.y>=3000 && b.y<=5000) {
        if(b.x<0) return -1;
        if(b.x>12000) return 1;
    } else {
        if(b.x<150) {b.x=150; if(b.vx<0) b.vx-=9*b.vx/5;}
        if(b.x>11850) {b.x=11850; if(b.vx>0) b.vx-=9*b.vx/5;}
    }
    if(b.y<150) {b.y=150; if(b.vy<0) b.vy-=9*b.vy/5;}
    if(b.y>7850) {b.y=7850; if(b.vy>0) b.vy-=9*b.vy/5;}
    if(b.x<1300 || b.x>10700) {
        const int sx=b.x<6000?1:-1,sy=b.y<4000?1:-1;
        const int pen=1212-(sx==1?b.x:12000-b.x)-(sy==1?b.y:8000-b.y);
        if(pen>0) {
            b.x+=sx*((pen+1)/2); b.y+=sy*((pen+1)/2);
            int dot=sx*b.vx+sy*b.vy;
            if(dot<0) {b.vx-=sx*(9*dot/10); b.vy-=sy*(9*dot/10);}
        }
    }
    b.vx=b.vx*97/100; b.vy=b.vy*97/100;
    return 0;
}
struct Man {V p,v; int cd;};
struct Tables {
    double coast[H+1], radius[H+1];
    V dirs[64];
    Tables() {
        double f=1,sum=0;
        for(int t=0;t<=H;t++) {
            coast[t]=sum; radius[t]=39.3*(10*t-9*sum);
            sum+=f; f*=.9;
        }
        for(int i=0;i<64;i++) {
            double a=i*6.283185307179586/64;
            dirs[i]={std::cos(a),std::sin(a)};
        }
    }
};
const Tables tab;
struct Race {int t; double eta; V p;};
struct State {
    Ball ball;
    Man pl[4];
    V centers[4][H+1];
    Ball path[H+1];
    Race race[4];
    int n,goal,flip,idx;
    bool kick,first;
    V chase,guard,support,press,base;

    void load(const int64_t* r) {
        flip=r[6]>4000?-1:1; idx=int(r[29]);
        ball={int(r[5]),int(4000+flip*(r[6]-4000)),int(r[7]),int(flip*r[8])};
        for(int j=0;j<4;j++) {
            const int64_t* a=r+9+5*j;
            pl[j]={{double(a[0]),double(4000+flip*(a[1]-4000))},
                   {double(a[2]),double(flip*a[3])},int(a[4])};
        }
    }
    V aim(V target,double time) const {
        int t=int(clip(time,1,H));
        V delta=target-(pl[0].p+pl[0].v*tab.coast[t]);
        return unit(delta)*40;
    }
    V steer(V target,double damping=4.2) const {
        return bounded((target-pl[0].p)*(1.0/damping)-pl[0].v,40);
    }
    void setup() {
        path[0]=ball; n=H; goal=0;
        for(int t=1;t<=H;t++) {
            path[t]=path[t-1];
            goal=advance(path[t]);
            if(goal) {n=t; break;}
        }
        for(int p=0;p<4;p++) {
            double last=0,best=1e20; int nearest=0; bool found=false;
            for(int t=0;t<=H;t++) {
                V c=pl[p].p+pl[p].v*tab.coast[t];
                centers[p][t]={clip(c.x,300,11700),clip(c.y,300,7700)};
                if(found || t>n) continue;
                V delta=path[t].pos()-centers[p][t];
                double d=delta.norm()-tab.radius[t]-495;
                if(d<best){best=d; nearest=t;}
                if(d<=0 && t>=pl[p].cd) {
                    double fraction=t>0 && last>0 ? last/std::max(1.,last-d):1.;
                    race[p]={t, t? t-1+fraction+.00003*d: d*.0004, path[t].pos()};
                    found=true;
                }
                last=d;
            }
            if(!found) race[p]={nearest,n+std::max(0.,best)/350.,path[nearest].pos()};
        }
        kick=pl[0].cd==0 && (pl[0].p-ball.pos()).dot(pl[0].p-ball.pos())<=250000;
        const auto& ours=race[0];
        const auto& opp=race[race[2].eta<race[3].eta?2:3];
        first=ours.eta<race[1].eta || (ours.eta==race[1].eta && idx==0);
        chase=aim(ours.p,std::max(1,ours.t));
        V threat=opp.p;
        double gx=clip(threat.x*.28,420,2650);
        V anchor={gx,4000+(threat.y-4000)*gx/std::max(650.,threat.x)};
        guard=steer(anchor);
        V line=unit(V{150.,4000}-threat);
        press=steer(threat+line*740,3.0);
        V up={clip(race[1].p.x+2600,2600,10700),
              clip(4000-(race[1].p.y-4000)*.65,1600,6400)};
        support=steer(up);
        if(first) base=chase;
        else if(ours.eta<opp.eta-.8 && ours.eta<race[1].eta+3 && ours.p.x<4200) base=chase;
        else base=guard;
    }
    V move(int a) const {
        switch(a) {
            case 0:return base;
            case 1:return chase;
            case 2:return guard;
            case 3:return press;
            case 4:return support;
            case 5:return steer({500,4000+(ball.y-4000)*.12});
            case 6:return steer({clip(race[1].p.x-1800,750,10000),clip(4000-(race[1].p.y-4000)*.55,1600,6400)});
            case 7:return steer(pl[0].p);
            default: {double a0=(a-8)*6.283185307179586/12; return {40*std::cos(a0),40*std::sin(a0)};}
        }
    }
    void features(float* out) const {
        int k=0;
        auto add=[&](double v){out[k++]=float(clip(v,-5.,5.));};
        auto xy=[&](V v,double sx,double sy){add(v.x/sx);add(v.y/sy);};
        auto pos=[&](V v){xy(v-V{6000,4000},6000,4000);};
        pos(ball.pos()); xy(ball.vel(),800,800);
        for(int j=0;j<4;j++) {
            const auto& m=pl[j]; const auto& r=race[j];
            pos(m.p); xy(m.v,400,400); add(m.cd*.2);
            xy(ball.pos()-m.p,4000,4000);
            add((ball.pos()-m.p).norm()/6000);
            add(r.eta/20); pos(r.p);
            xy(r.p-centers[j][r.t],3000,3000);
        }
        for(int t:{4,9,16,26}) pos(path[std::min(t,n)].pos());
        for(V v:{chase,guard,press,support,base}) xy(v,40,40);
        add(first);add(kick);add(goal);add(idx);
        for(int j=1;j<4;j++) {
            xy(pl[j].p-pl[0].p,4000,4000); add((race[j].eta-race[0].eta)/10);
        }
        add((race[2].eta-race[3].eta)/10);
        add((race[1].eta-std::min(race[2].eta,race[3].eta))/10);
        while(k<F) out[k++]=0;
    }
};

struct Shot {V kick; double value;};
inline double field(V p) {
    double a=(p.x-6000)/6000;
    return .51*a + .15*a*(1-std::abs(p.y-4000)/4000);
}
double shot_value(const State& s,V v) {
    Ball b=s.ball; b.vx=int(std::lround(v.x)); b.vy=int(std::lround(v.y));
    double oppgap=6000,ourgap=6000; int us=H+1,them=H+1,scored=0,last=0;
    V receive=b.pos(),enemy=b.pos();
    for(int t=1;t<=H;t++) {
        scored=advance(b); last=t;
        V bp=b.pos();
        double opp=1e8,own=1e8;
        for(int p=0;p<4;p++) {
            double radius=tab.radius[t]+(p<2?482:480);
            if(p>=2) radius-=std::min(260.,double(t*18));
            if(p==0 && t<6) {
                if(t>2) continue;
                radius=420;
            } else if(t<s.pl[p].cd) radius=405;
            V d=bp-s.centers[p][t]; double d2=d.dot(d);
            if(d2>(radius+2300)*(radius+2300)) continue;
            double gap=std::sqrt(d2)-radius;
            if(p<2) {
                if(p==0 && t<6) {
                    if(gap<0) return -1.3+gap*.0005;
                } else own=std::min(own,gap);
            } else opp=std::min(opp,gap);
        }
        oppgap=std::min(oppgap,opp);
        ourgap=std::min(ourgap,own);
        if(us>H && own<=0) {us=t;receive=bp;}
        if(them>H && opp<=0) {them=t;enemy=bp;}
        if(scored || (them<=H && us<=H && t>std::min(them,us)+3)) break;
        if(them<=H && t>them+4) break;
        if(us<=H && t>us+5) break;
    }
    if(scored<0 && them>=last && us>=last) return -2;
    double score;
    if(us<=H && us<them) {
        double margin=clip((them-us)*.20+oppgap/1400.,0,1);
        score=.38+field(receive)+.25*margin-.007*us;
    } else if(them<=H) {
        score=-.38+field(enemy)-.12*clip((us-them)*.20,0,1)+.002*them;
    } else score=field(b.pos())-.10;
    if(scored>0) {
        double p=clip(.72+oppgap/1400, .03,1);
        if(them==last) p=std::max(.57,p);
        score=score*(1-p)+(2.65-.012*last)*p;
    }
    return score;
}
Shot best_kick(const State& s) {
    Shot best{{800,0},-1e10};
    auto try_it=[&](V k){
        double q=shot_value(s,k);
        if(q>best.value) best={k,q};
    };
    V bp=s.ball.pos();
    for(int j=0;j<9;j++) {
        double y=3060+235*j;
        try_it(unit(V{12070,y}-bp)*799.7);
    }
    for(int side=0;side<2;side++) {
        double wall=side?7850:150;
        for(int j=0;j<3;j++)
            try_it(unit(V{12040,wall+(wall-(3100+j*900))/.80}-bp)*799.7);
    }
    for(int i=0;i<64;i+=2) {
        try_it(tab.dirs[i]*799.7);
        try_it(tab.dirs[i]*435);
        if(i%4==0) try_it(tab.dirs[i]*245);
    }
    return best;
}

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
"/*F=+y)AOAh$i!=(IVTWqa4Gj5Ts};8K`2W<_Q3LS*s7JO(;@rh>>oBdoWj>jh&1vOsa/QcO$hKJguOpzAd=XHK}c@$(}Q+5-3+J`Ybmlwxq@>3b2-@/u|EV0;htwp(bb&B(761ou-$hv7}Bf)rP#2@t(k<WTBuS@+F-tN+)3`P^9x5DI</Z_9lj^{VdS1%&ZM36QW2ZTB(hrEUP{vB#aTE*D0x=cO<v(<_Wa*4J!t%IGLlJy{zmcUMGpDR/p^PNhj8)Vyjgosje0x4y-jSxGfMMaVYhpZy}tcAFJ%Gk{>j49w!T@Q!T3}e68-LCM+!|f~zU2NGmp|0;AGB!zKWzswd2*Y^4JrIVTt>L!*T$87/x2hp6>Xe;j~2=K|w)*D#-;-6lFEilzyi8zmyFhO4b6-K7dBeX9>vaU`B1g`9XTz^Z8|8L8!{v=/U_tgBHfxTcCEXe_g-SSPcpPAUebhMo~9z@T0lW2j9bE}/i1kSVY&/waN7e;$doWT!x_=L$sjY9p|qZz<_^^{e%)LK}dtx+vl$e;1H5UMlD/D5plPeI^a2z7-NA6e!lGrl%gP5~Ri~xvB$^5h(W|gsf>-f*``At|_&tFsi{QNvXA@a4DLs-=lvx;s_D/f+}yNN3R>wg{$%}XeawAm7=nEXQzfEm>7&RfhZv>EGRavJf/$)2B=r~L#%TrpDP8f6dA*+{H%x|!=Q{jKqrJMD<IB0#Vo=~QY|AazozgUWhGcBMJOnth@!$a94ZhV#vYQPLnf<9vnp=e5SlQn8>Xndh^We}o28#7imv>@s-KP|XfYQaE;sB;Ml/YT5UE`p=8#bdFSo+CRJVAyd$+K*;hED0u(mO`F1H!Cof}LV!W>oNq8jZQuNyoZa~vcb78>8-)*RXzvKyHiRT^~~uo@g3q#8^dk{q@hdK!8l{~E&_;Qp/@k{hBM^BZp(DjWYA_!^lTFC1tajvT}qyc!f8==G|9yBpsdWgGYz>HfQGhZ@EkQyjz_LK}e^{2K`zmK(GhCL1do0~_fXj~uKVNF2i(IULOzP8>DioE~T(VjUnG@*7MXLmhG(3=/+~sT;ZB6&#NopdGv#fEqL!avK2~92x@~FZ@8ZHTlKw1L`Cm6Xyi$Q3=C#@f1xOD+)gcOX;e{MC-}%/pYJ^n;^da>JC&(CO8lAIIaTq97Y5RJPQr!(ADhr_e;I%&_pTw{@&pT1Mt<O0UXiIF%ttV9NatPHy-Ht1nvYH>I7a-<NBwt2rm$s#(y~jCiVK>_600y_as`u^6DV`/_X04M/E=B/x4~9Dlajz7yt+Y`liG@H~i+|+BgqLBPG(/@cGvn2sYUoA`=12(-qY7_(zj9#>Cz8=i)v#o6M^p9s9utBk1BOG=$^H>9IRz@bBmXQoDf/TqV&A<F^}0umKC&-5nG9Lk0-=54|(Z8Nma{z#in`=;Z2Y{GUAW%h&A!Eg|VVAv_uu^w|g@F!cVe4c+Vu0|1Q&HV*jt`zRF&i;87I)8E==L}vo`w;#;6<RNll)4&1*1>>#3AqO@GH}1+50T~km-VNReAPFlb<nCc6BLpEC<;*lc4h$(9A222u_v$tRuO2n56Z/_v4;~<@L)gsN=/xV4NcIpe-3J8)65AaW^xy2`I0y;u^%^;l9FP*z*#ii-90<yo=HZuJ-YxC+1^&D%1s2l|M*mDd{`5yp>%^B`YRdr&!ul`l@+0-|M+)=3|Jg_hy/l&Jz3L7HF8AOT4Ko$k3)CGQ7Z~s#;bV4x><jT)4*eVV9pGN`F3;TR6cz*#F;uH6t=Ez$)GsnKwhrtUH2(}SS^LW/3%&*Q>rli~@eSk$^awlY1_SgDE5HNL`zk6(02K!6DlrQg@#6rxw%$6s7a_X-6Z8XK@CX3m62j#F4ekKrK<%a2=J$J56AVix7X}T<6*<DO@zcrs2<)p-@)#4o=C*@7|M>Fc4D87*6W1m7QvxIuf%*9D81o!^<l|dM;m2)X$X3%aK_2up3h@qOTp98fND3L%vd|mnC+!;2(e3EB^1v7~{W~%)=lX$j"
"D+D0c6<l~B;QdT-uFl_72BcE0%)<cJ7#YtIs7DRP#my5U)A;J6Gz`xzAPF+u+7k^^4GZ5a_ZOxS5&sA$L/2;b&Sdc+&g|#zR#6BD4hk(iIFBmNsCFsJUBIH<-1D{$@AmMg(**vLbvoB4puWBz`RgP8JHXk);M@Qe9uM$H3h4XoH5DfE6*Mge*8$mE+PCyO<3xV>=%+Ls*7Gq4yV8N|JmkdE#aG+$M-T|j0Rr-_*APYUKG5Ps;0BN!*7fWc`JegR1N+j_5D4H6{_89q`y{0f-wp5&S<!~t3IhAtsO3Dk;VInq((PqUo8j^qwF$c%Gqv^Q%b<9Q`y%t~)#3z6/7(Ed00{W55$t2W%;KT`7A)Gy6c)Nv)4V<({L~~Sfd%kK*R=o5K-#<m(J>dS#^&IGykRfF@D/5VtC!Qo{O9!_{6Y=CFenQ6wC}-K5ADmmME{oxFg^3j_dD-6&ATE94A#B-Bmn_g$G_zO{Q*aC7~k*uLl!aJ@cr}pGDI@u4hs$NMh({I3itGZ5bYQS`~=m!<;w}G;FVl29xD;P3Lfn*<r~dM*5mKG@caAA_7;r*^XV8M;`BK=`}7$a4-CHt3ES8D)btwR|MMHJ3nvsJGwav5EdA~f|I*JwK_u}s1uWVA%0fy&J_!2a7S6!-KHWpz*zWbl;{i2%{Lcdw>$ZY%Kj;b3_U-xO2o^cr9Q_Lc;1ii6D)Thy|32pY!ngcFHrmS3+5LYF+`8u(<=-7h6&3{h==L_5=IB{<R~/1YG!8)8G3wwIKqnaO2^7/9=kRJs!tx#D8|vWiK@S4y0|x<@/`$OY;sb/$6zvKwGAI7w6xAI1Do`fjCiD;F3=6LdvKsXR9@PF32mcBRI4~d#^Z7pcD$gMgHV)np3*QwW|5*qO^e_uM@9!GBA6qTy7NhwHM=ECd|Ef0qO2|483lru9|1AnY{OtQGCNtOV70(6/4/%p/9s%07Kg#YC*%c53=R0*WxZ`XE93=4Ca}^CK/{)Tz3L3<c73CG{`6cotCnX=178ZXF^6)VY/rrIdDBrgZ)-+&094^TC&GP%-9UC3U0;i%g_6iXK+4mSN#SA6%8Tb;|/v3Nj20Rh&{SLM4=jnEo3CZF@Huo^dPZ2^H0r/f#NZ#K8*38gJzQGCU7uDby&e<vJ4l5)05*p;JQXJ4e_7KV_Wat*u@an_QUjxPM-4Xfuz5DAJZ~`HJ=E^{d8}0P(Eb<!8BqP%$82u&>9r*wxNFM~t6L3Y`1fA;o=QDv<7!LKT4CWOLL<VO-Kqu$>BLeF~PE#DD%t`GR=Lo-F5(fzB!d4!u{->Fs1{MbxG{N}v#p&hYp$rP=3<SU*3O@}c+dIz|;CIL_-FYJy;ntEV3KUx~^7$+H2)oHJ!tV(G(n}Zx{{br-963xfH1`f@7U}V-!1yd0DgE)f6Cl=dFZU(f3LZQB<RRvtf1fb_/U3@BKMe2;^#~sP#^FTV1NSld4!rs@-uOXTYTgesBi^m&&&&)bPUx%Hm_RW2T2O}Dx#K;&NYxb`Iv4{x>C;VXAHW>y8TAG7&~7jgD<_US56k<-5IN`C>)*/yAOHYs=)0vp`{fQ03H3k/@/3_g2YlSc7jGHs4fO-w76c0u@CMr%-vZ4J8y>Z#4GQoG^Ts9@P6+_f/~^8d=+l3H/uQ`He-P)^-~t2N*8vzCrP(LS/Mxxd0pQ*R/}cRI=N>=G1~C6OCN&i4%n<hM&eQ_sA2UJs!UOsR`VL>&$p0J5Y$q8h6tE@B>Y0Q/O4lMLH1XsZ+~g4q;P$9i^uhB%FoC%p^(DhP=;%J1^Y/Mo&lj!L2gTbb!v)_S=H*37!8HBzLDLiz$>yG2^2H==5zxaD+#;^c89oah/QA^dCGYS4<p!hj!@~M9AV3AS^Y8-+7E9NR`Px)n4gC`T/J@1fJpL62P2~_7EJOh5@irnG6Zj;L_!krZ<KxZ#3)l_*V+t0<DHF#-3O)lM1JMcOUlZ!Q#jv^c0TK(`IJaH%9y$C0B_OOX5kB!31@!U|)9e7O/^yzszu@3F*cmf601=e7"
"w)zFo1M~XX<py2w*BH_x/vM@H((da48|hZc4jS4W4HXab9}f5I=I&2L8|vWMQV-fF8T|>7(eoN0{qi1m#39BjfvqME;2VS@|NR>Svmgrn<k^)))9=imA0QPV==TC>_}2aaHVG!g!^Zm/JmwGW^!QgNFqi%J657lY;jkh*>z7AO$2SQaDl1zvRp<!R92)ZuA+r9;A3N=<0TQ3Toy+E;0Qc>Hq#M<A4*##$A1gcw1w{R(1wq{eznT^PMJo9G_QfO(3K99p$K<<d^wK>l5h3rtAMo`J912qi-^x5H%=51P;Kma%TI7pb-sKR!LB}N7B/wZ6s|m#m^qJEl@7WGa{OQOHFgWuW`>0%7Gr}W9;~/ZG2~lMC^9~S61p5!v`lGkJ^UuKFwe~jRE5!s7!bD3cDHJ6GNX/lP)*h}h2cZ83-XhB;1Gi!#&m0b><=<5-zZ@0Y6c88Z9QO}@=nIBXCF&gl3BmFV695$gA;-zU9!Un=7{TQ>AP=dK+7BEB{m%3O_3jeF1d<%R2L9CbC!vwiAUt#4&>D/v@*geLy7*DxGvNLKKKUZ|#h;matq~/W<d%$WEE{G&N!J|t&i4uQ{s;BV&Ce_;_5=Dz-G}-HEgc_1-4;5t^#<R}F}dCI4h7h*KPyQyAPBrE&<rT(=A(aA819;vV+8Fm7zjAd5E3Uk=gwz97wz*1Sn^Kp@XNLlAo2a^%02fNOc>m_1JeuV9^TIDC@%u@`2`I{2nr{>&i~Xz<;A8o(+&6J%Z;(U<Iq|71-/$g_v8dQ0`dgu2RQ2|_5dL+FT)Dj-88%Bi0#cJ^ANUw5++O`4EPe&>78#5*!Ugm4h#BA=%Ba|0q^PULq+#N*%&6aMa@L&2Gacf2`A7U4D#hE5Y#Fp=L{eZ!m8ur+bR>5Iraht=bKaIy~rci@HhSa<=a4q9l_ikD*3Vs4)`3=TNF2I%-Re2;Csbr`TZ%_3M(k_9pno25;AB7#cx6nCH4v=_$(F&LMk)vEh*aMF8dim2l2_#Avzs0#qlXYE7l`M7b+tq1<R-b92O$n4HE;x#kE#584LRP{N>Wy{Nd#I@d5%jy@4Mf5vBay59to^ss1kI82cpyDEt~0^50w9+#vjo<FLd{4)P5>6Z0+EKHo>V@+k/I4I%^yAT$*2=k#+p3r+L34N8H^<;gS{Gt%e!)eZgjCL$zI0shVS$dtIt5!V;mhuGa25bwzAa3dKP(EIDN-vI&bMX2BZ7X/cCBOznT3^5*AYc^(78!<u4>lTbz_X!B;7&S<w+&Bg61QGPQ0U%gAtLfqDD9}$I5(6Oa_s+mH7}P{92/S6/-74$(P5<k)Arl!C&)nD`EAmJ^^714K2;f~l)7{_X7Y/Y<7cB1FED`Vg{1^zx2t45uJO=!MMVDzm-^b^x`raNB4Ng80B;#WI$@bDV3!5$i+nqjkCOieaA0rkG2Z0aqJf{k)wig2u$on%t)BXjy*C#X^JmvTZOa{ms9N!W2XQ>0gEd<WB/|3Y<R}d{b{q^(q/u-|q8WBP93D*b;;sa3`8o>79RN)-36$L0b<DT7RA{xRG;Spp}+vp(h5Fzy8{`$uN^XujE#pMnP{qslcHxL/O;qYcSGJgu~$PzKp/XU(Z5~eX/8cL`dI5phzDYXDMA_6Pu(7~~~/Xt|;_c{441p+DI_umEa6x;T^1O`nD8utY1Let_F>&sSW>)b{oASMVO4G/>h)$i0k2J8p@@8kRb>/{1~+a(A#JP8Id_Cp@x0kt9o{TmB63E25T`UDqB@!#d<3o-Q>D-O-vcL4+D@4Xoo0{7fDJQwli!xbDp_#(y{6Vdebkpb%7Gu)9dKkf+v5#J2/+wK+a-MvE|D-Iqs56LO#85j5Z%s3nd/~d`N{0IS8I}!TsFb3rhEYc_j9TFGt^2`qS>eu8R^a6n^^-4;@<+oB={xK<f8V+Uext-%L*}6yg6ebe(-RBrW%HHw$r||C5)))uZ4$Y`fI8q5ejLGYA(/_t5@5%`+*TyAEMiRK}D<7N!Eb{(&#H%$8xarvXPyg)dAr|CO"
"7Vz!Y@$x3jP6M5|&#x!P1@ygOPX1F_>di1I!oEI%$PE/n>lnyxA`9-&Rp<BLw%OwC=>1<)G#Bx^!|^6y2iM(B#`)^8E$$BI6$|+F8-W1/<K=!B3j6s0{wyFE)DGGK|NQs;^ZerI0Phmv5c~xJ@%aY#|NZy/{R!/<{r~e7Aq4RL5*GLP2oE9^4+P^0HrxI37Z3Lz@CghL3;m-!7|reR^#TzC2J`s&`uN@W^&dGh_6P*<_2UH)1m9V_2KPD#^$hm=Ap7(A@D}y-0TKZa_xb`G0qYC~/`{/Z4)*o`2T$t9qSw|10Ls;WqVo71Gw%u(9{MET778J%DF6}@pYtIqKI_Z^5#B<cBN)*f;mB`w$S~m1/2|3uyf6tAR-EZ&x4Xr)LoxaeBJ<lE#4_9R5G64A$^{-23hm&n2H7pL`6B)4#XH;Q{#Qr%=)8nd!AOSVAR+r)6Tb{A^ZNQB%pDNU=Ka;)f6LU*sTj5U`RgI|2r1$p^dU(x`1srY5q}6V-3&1y#V72_5fJJI583|v^~%*7D)AE+<E>L84B/6E{SeXh)ixyuF8<Wl;LC(W2qo>CEg0|m/soOB*bx`Z@^A3#1<|M8EB*QA-O@Y|8T#w`0pjE7F#HzbB@GcH7sd(w```WY;q8Y~`RxZ33`7~+=ITmMEkpPV4lNe@+TH#C_X_nD4Dspw<miYj@&^a%H1P@HC=!hRGvYP%#t1M8_bCTF*YP(Qoagcj9mGuaE)4_uE$Rx{_6x<A1NAowxBJW/7!ok_fe/QM57-0(Gz9bO(f9/so(~Vy_tO&)p8Vdn9tPGq9RvU&;^{L_EQi=u9V`jtCG8`z{2_-Y<X5AcC;8Mu`xqw`#WgnKQ3eSF4KgGK&$=;Xtl!8K0oB>rDDuhP74|#%BET!wA_WKdH9-C)AI0w*GwtgM<yNjp&G6C=Oa1Qn*4_gC8qyIv7CreA|JdpT3oeuz@Z=`/^$*;T/S;UU^ba!o=J(n~3h*5!Fy{Bg1Zf0M/P4myWeeYd`4$i^*V7C99p_akA}0GfVZ-|61I_aA*&7}k|GFan5dh@^{U;6E|J~p2/XDrv1Mn6PDDW5Z&Mg4$;O%uq0mR>W`)BG0_!jvE78*bKM)0/a@B97_3L2`n>h@|~8rOeXHsJm(#~TIK2OY)k&ISG{KGyN/JPqzn-tPoCIW`_o2M#6o7!3UG4I$;I^9dO75*+_b0_p`jH8Jn!{y+=3*YigcFaF*b`&QZc&`#{6n&9WOw/UJpCnyL/BI`8A=KWC#!{1/d1Sd$)CCKR+<>qH#&KK78A2rulBnD92Cj1-`7wqld*u1eONe#@=^e5i|>jAoH{NMQ!|2gBy>g|{Z8<Ch#3iHDmXae`(8~7%y*8<w7Ocm2c``z3d*9HH7999xMEIJh5$hp@o5knC3@eT*(3M1Ul>C~w)=JKmP-o5u9MF0Y%+xiPi9tQB~0|WfR*(26vTmAnu$1m{x7asV;`wK%c;<xd8KPArTN+2Bo;nG8-$v-N|1Rez6_>yBI8~5A<E!Pb8N(TEd6h!wN4Yw8{3=hE|(3HqsA2cU31F#ndIY0j)QkeCu52yhw;|GedBA@bEJr)Dr5z@5t/L+IX4hlB-4jA|^<N0<Q=*mo5>fU=E9!dcj0wW~jXV~on6$b$b8YBH4;`Ebf91arA6sHNbJJ~7W5C|mB4=EBpPptDX9O)JG0wICUM-&A6A6GChqa+gh<J6@X_s1xt@*gA@0|eF}>sW*%-6byO_6hD)*BAR7JH6!r|0y`2D*xdS|M}+Q{^zL;CQjos+3#Z|>GiX7Iqx;~1w~jtz|8VX+w&Rv15xG#G0>jG77G-vfdst=ChG+s/2jnX8{H-s/TIMtzwq>o5A(qd!Yn%+*Vy!Dcq-E!RWTXr56d(p^Y|DVy(~!~H}D|kwiEqM;Zt{BI_=Dd8P)4F`|<VMBk}6+0><T+4D~cUGSuNJ)z3W!8$vw&&F%EZ1^3k^6IK5Q(l|pF(YhKX{cik2!V{(W0Td>-57`>Y|Jgb~9iY/+^#3mp^5+06IX>C*"
"@mInV%eny$<=W(SDnkPW1Hc9~A3S5&@YG%@D%9A-fjrGYC{Z^p>IS)hZcaS~5hVJ{tkT<yKPfTW1NxO<%ePT3;RmxF$M7Ej2K@vq{S3Pm$^9oH-poVK2<bxv0ooC3H38^s8w3dcA;};}gC55!xZLfB4nXeg-=3ly_YNr;gOq8<3DpM=TwM87^6N(1%)}ZM)%oY!B@_iE9Q@(MAo0@)8wTh`2hZ@s-%tpkJj*Kq&m9}o<nKmq4D`AmA*h;{*2vQk&CmrXFd;7;8Xye<&Gg#u;TJAi(-pns5gR%dyA%%*r|t;W_xO7y8yWsO_SF;C3o0e}A_Bx>AvV${3=_cg>H$Pe0VDqo*{J$d@AVe*0{Yr0&/-sDE%6dU76Akwu/RVe+5$Vm3mGK/8m<H5_k+gs2OkYk;RLK@A>JYr1><kN2dmm8`MmKv0L$^;6cQN_2-98jBLP7V{oDoK!UoIJ$l=$$$RfQKygwnu7OuAF*7O!P9;m!B7&jpV@x9RY3IRRUu-g#Q1LPp;$r3}~2o(7&2@VJo8Qi<b-@!KN5Zm1fE*k42HXz1P@/~;q9;Cg}C(M%nJ_%MN$GG0<%jy!cI|43H{`v#bbsi)h_t6y^AF|xr7O_t0=*dht7tb6b^Yu5oGC2uQ4iy0-CdC~l|LqqX^7i/KW&8Uqe/y|c|1jI#B/dH_LkS^4A;sqP3L4uO4BgGbE!pod-_-=43K2Ka`Q8<P@I59A!&f~!X3Z7}Ee7xG=$x-!FW<N3pyt!s`|%Rz{XEb-6!t{b`Vq4UM>mxCB_Sm$BrNsI0~){ZNdLYh8#ehf2pAFa>BPfx4*3Sn%`)`+;|^|X^g%Az{0;!mfyplcC-np37``n69tamD3LWLk`Rpj/*1WqC98laS4FeH7`{ot;/ui1u7Xv26^Z4xh<`Qs03-!p~Bg*g|9@s4!8^|``$Q;(~2k1ar{sQvj|1swH9^&yK3+4jl2+YkbLEcL}NDs~L$oOgCC-5)>1r=oX)FB`bI12W=vGoP|%t!kXPYEr|8Sd@*67Uc9_9Gx97cmqL^%K_mA@1qo6GAI9xA/=5*gYf}BmEB/GZriZ_6MIz8TRZc6cZWs<Tj=lC&eB#!UFCQ/S1mB_44EF_zf<;0Lcgt+ZPl-+6ln%*6/x&_U{_p/qB}M_W0VnDH9R~EhfR<``#%J1MTAr`}qD01M(^3@z3!UzY*!{4*wMf5B~<B3nKuo(a;*A1}z!h6x{j%_YLa%9NhiGF5C6/4j%Y9<m*mz3hoT/5Dg66l{5kW85M!jDHuYp0|4*v^7GNo%+@=u@TBYDI`sVO{`V6k4|^BgyGT0;0rE{q1^E#I`qr25_uU)=1IHEU;n~Vx0W0#t=m>-jyxrza4&&(z;o49&xa$SQ4CwLt!@%;!4evYT3/^MQt{XB19iq;H4$TK11@alS{P-{Y>-1n25y;`{9wF}Z>&kpS>GY*cGh*NwO*7iGyfE<U_0$tR-_zar><9qN+9(71tU4pD=J9Auycyyr1>veDE#VR@<t=~EHX`*l*VSDZ1RNOR3I-PX!xa(x$n)&B3&$jn5b2bg1pM7x(&ys(<NS9HCoB*g3b5;wBP#L+@-))X{L%>zTmkv<;O=cdxVY}a`X|#A+an`B@Afbm!57S_MC9<P$bTc51M9yM-WU+V!~9>QCF/@K;=*T}5WMys-vj%mQ~$f)(cGv56(#K-KC$*IQPJB)/rPhy1^3bQ%<XnH2ln9lL/oAf86XAS/~IY/0sHX$>h@tr4&oU8y%PrB0`}tyHQ)*`4l6;h5-RLZ6$2LF902CZuk{8IM*_Vj7xMrU`6tXwJ=2iwC@J$C+zK#81NrnCI0^Fo{3{aE(m)3|0st2Z68rc(tNAU}4Ava!{qpK1HS8h^Kl~@*7uYZL`V|WC1oRN{FYZar>efql5)&5@FU$Dn>;n^L^y48A-UH)4`1t8V-7LusG10^q^~=ed4)qG~G}Y-R=ggQYCff4Ef8-$H@&^n4{OtX1`AX~)*4XeoF#kU9DM0F>{qo@X2k0p8!z%s-"
"{T}%26e9YY{R_D6=geO{{N)2602BD3%Lla(Gzux~Hze{#GBpRmuL=DJ)4~As9T^o${6A3YDf{~T%<z})>idUP*FEpoAnE_^5Do|M8r2lauLU9q1_|=T@e>c+(7r0`1{M+^^Ybpq&fV1a)LRhx70(OWAqU+n`QPdT2g<6Y;@MLm=j&5V1N+|s=%Q>Q;L~bgBqJgGI0ySi)%q>V0`T|Z1</8H)iTQw{sRslDHk8hr27UE7yKgdI_v!jBLV{S`0N`df9@gQ1`7Np6At>A02B!f8Tk+o!{6rN{msC|PUr#=3IW*$pwbzk1NY>eC*j%f<m`!IWismxEfEpF1NBk`7w|/L_c^<cH3jbw9pwzH=/vZk;lg2%9thh6z#%O0XXP0U2H4C1%-sVO@)h0n0`J}/y7Acm&J57^2=Lbi66DhY>)Wqv;jJ_@/7IKW<|c!D6E6A!59ILg#>m<8q6iBq*Wp=@z#Rnz3+vzU9|#<af#;AD(e@iJGZpKt{vb<vGwK/3wl3W9<@vc%/kF1w2lLqszEaoG;jEB5BrN-Z5*7m5E4w/8>xfn}!hZPo{O/J@`~vPr^V$srw/%(2<)v9e$m8ZA@&`RsS|/u1(jGp/3g`^>56Fy58}-2gHSqgRBKqX)/}PpR>a&JH<^)h=I55Se{p0>z1ui`Hr~<#(@Gb<(4d^vM4DGT!*XSnZT_Y=eJ3$<RIql#!&i%&$(%{!V9LW=D6xE^}`1S)EGThxt59_rS2ND%0Ko0r;3mDE04#6M#+o6s090/x_+8P4!AKpMBD+A{l{edh7<<4qg&(<Wk@A&P-ViF#|=gLo2>(;_@6}ishCl<5v@j~Jg*VqI1/uZJ7>#!(OE%g-4&=JrR0p~O)2NWj_`1Us&=oXGdkT}rX{s6<M;p%U9@y7P^=1YSs_v{8X+6TP=#BdcbE)3ldBmk%BiYc>$(/*uF=/w;#PCv#|)(;k|^z7*$+8HerQS0#l_h/J)H4=xD10zKs/T9upxl-vCBJ)%u%NtM*^Y78xkqiSLDogh0_)39P+5a5S(fHuU4c!_t6Swsa54sA${vZp}6UpQ7C={X7pGp`V0mT/X3K#(~F2d*l{~I9q;Fy*`^Ze!x-!KWS/={B$D)k4-I4jB/5k2;o2qOl!I}Z`;^w0hF=DLDt@f8jTDbArR{{$!Y{Ce^k0_XAVGw;yi#wrEw*y80P{4MJiA=IrR!|nG1>)xC|x)|QV5!=h2|LObeDf+Zn-u)f|=Gte7e-chYBMtN<Al4lVOy&/+-4|N^0sJQKITAM&%<+FgH9HUKM#~;;w<pB>+73qeaQEuPM%~Qf@zni8!x+X81|0R}S5+Yz26GYmfBY2pA;a3<(6|E!`y~G>Bi+=i$>6FV/r0#D<Q|}1V/bNS4G#qK6VBe#BJ9`9BEISoPTAusWDFi15Bo5$`11i81N|im0mTpP#==;%2>ir8C=I1Px!z9==/gvN<sG_B{S-0zJ^|BAxUe;J^abAa@B9M|3eh0q)F!A4HWa_O2GHp5m%JXf$ki_l-o@|4Ko0!;FVcAZw9Qh=Lcru29L`7M/s+87t55tE9IFlECbXy`Bl(a6^S~Fc2crv<@AAk3JOUxy=hJmq<(gbs5Ec$20M7S1G4UY)CpFjyP&XRyzxv%3/Z3Xk1r`%s@FPRj/T#p&SRoeqAtCSsQSR/cf1@;wQ8yY835hu|$@s7KHc2En*)YQc&)O2@{p/Z3{xuc%9`DX2$wl&B3<~El(*zzkZ`{NC&ig3p`Uw9X`xWgB-xk5ar{(_$8X_~}598Z7%kb&_BmT>lu>!ay%MIld02/Ok;^AH{>Ib19NAg+G3IyczG9iHo_YKqY8S3x@D/YS;`0*j~I|~y5;!A0HA_NHmT=#7b{vhJ-<nKXF@+B)2F+V#D%K8f}<lw9wB*50{/3od^x-$Fn/r#XT;|_/g!{7-`8u9>{|Ms-tBi{wq{0$L*/Pp!i3I-H5`co_K<KIbVFXQv{CCS~!$=rD&MY`ABCD$A62^=NT@!{/X_~-%&6vX7*`qjY#"
"`P$0w_v8EyH53*E4c*t~eE<mvBnUQ69wQU%/X>Z&Ef^2f<TYeo<@Q{1<e7J(_xUNj_wqg{$nXO#>e)mxH!%YP5*6D0A!h^{>ZW`}4JPi|BFz}=BN*D+1{5b4EEgr{/s_C|LhsVEvL}}w`3Riv#~b{pAOZ&(9x5Ug2>_@X&h11T@FxZt>k@Sh1WMN5MZ>D*3f1xofA3cD*!e^qBPL8b>Fs4xIScC4+XMHl$JGPvF5~0}{wxH`<*/rt9tkuJ9^2*94Hvl<9}wXpLH_0aD+lP__!c4^6BF$c3M38O7ybu86AiZ;028#X(/^1;`<9F@/zmI#2O3Ji_yHINH9QYB))gZ*Ao*L$Edb5z_Yvc|2JON2-a0e*^X56l!Fwp)9t-4uAlMt}Asq!NH4+gS)YJw_@ZlvB_}BgO9NPW@^7J>IB;8@=4H)Ml5BNI6xI9Wh`t&O}#p@p-apSY@Ve<#9<Gj5R4JO#q>>mv/BRtmh;>^sj@fG{}=I)=*;191v^tK_+7`^!Sv^wa>kNhJiEeDs*@c7v${TTAH9YgmwG_9<f2elOSPdo7&>JPIEq|fv38ph!meZnL>E*MQ8IM6f7$1I-b+zjd^1+D`*A0;cAw&5i$^Xv!T2=JKx*dlY2C+p|n5gFv~G8PnB5(+skQ&tx$9{u9^G8+{NCF%a*{QQ6a<J+4~C;hMX-2%d^DJtOU67%%}0njJ_0<MZ8D/YNvz}wI<^br^=3hvIq=CZqn7d#XG-!Bd7;sbtJoC%{C{P91)3<JkJ3JU`J7Y+!~-3{{xI>vkW^4T6I$/bM0{m1ng_2=ZV*yb_=)G!U/E#w&R>%nO#;M{ReCLSLgA|U|l(C-oN_XEP_<qDy62vsD|Mg/=|/{giYG#c>9=|OZ`V`qQ$`0OImB@MzK6$L!c`eFSc_bL$j/}af5*&+kb<_u|O%GA*5=dF--0qiWp7zhg~_!!~@{^qj=JsS54GspqFvG2-89`WELM&9fk+y>8k-2Y$Z@Cg51>d%W<L-Zo!4YM570RHgI3;LHJ8TAyqC=|d70v7A;)&DZq6Z|gN{mnuc5#Si`A=;kY2N>&xe-`Za2p{|Mvhd5r;^1U>{4B2L9><2w^zhA7HM)N;quvhK_Ygqx{P-ma)7tas$PX|R*bd^nPooXS0~9Cf^7<tHKh!h!$QK0$Ag9gm*V`Jj72z8f!5hQd((4T)3JBou=G$Jbogx7g7~IAr!Uh2/;na6qRu}BPFT@z#`X3!g1;>4<9XcK;7XuWz9>{YvWWDhr02>aoE*ilh1mN^`5YwII-8}CqF;2n<{qOh7<in|P`8h}P`Ssk^2-&t$uz>9eD*h-C_zEWY#u=@a1*zd/WZWeN9>xAL{M)KA/OH6PQLNy@0XgI9|J4BbD%unoFY+NHJvhtG;LWiW^4iAr&@jw0FbUw+3jPp|@vP|^_{{$Hxnd9O`vVckBMcks4&M$a>9!F$``Yf(`}!=r#~r<u*c<WuK>lI*yEgSL)9U&W=j&(+|NXwA%COEj54Z&R2jH_e4e7}0/TlWy5m(RtuR%N9!x8WE+0{Go{4w7U+Z6}U$`J$7%)vT6(hyDo+POZzsM!;fbJ&<omi-p^`O5|n{0#K+@gNM!yY<%O=JcCTHSXo%{nGT_@9/j_^(r8>A{p/GL8-{>/TG-}&*Ti)oUkhpQ6nrGCGkK}0^Nb>/}M_@-roy6!eH(}LG))w)C2qq{3Y$^EiMqT(BT0BWc`5(E!;Ek3oa)1^)>*E9PlZn_UgwB^zi<Pi^3ZHxG7Bdt^pkF1Nt1k%d$1596|FB+`{7k{21s(D&r{=<lrneU@iA9*bVpE`!e&*6+}xS3PkBH4++Iu0T1)f3nMYl0`U|2J^2aG$KWOi9r4ev5%cyX-Q<A5^U2;|`X|H3C-UJR1~9xlBUM%J&g8B^;0H+v@I=(9>duL3689hcG~yga0kHl8N&Wfds{IV<#Rxtv0T0q7ob=oC4%}E2()~&l`S/Kf;@Myf_Cq%a63^osp($D3R17%~y5lsjD)hDEf$$6V-`WTz"
"<ov5gCji6`/l#%5iy-v3)eXYb1j1Xf^aK&%7V-Th83GX}BR}Nfq6ska-A>lC;;+3`H}}*Z0xswiC9n|Wb{hk17}f9H#4/%N^3NG9MA_D|5Ju1j3=gg>/A0l&^Rqht#`N7aQViy!{tX!tOHc)@>^!M7119r-$L-nk2R=ra#|`gaD7md6*QQq12SmjWA`~qOKiKNo%Q8Ah0M-lE;ueta8p2EG6wY4#^bpbj=ihi)F|pY^_!rkgLj~~|8#%@8nQ`As5F=3)^V`k>=>aT/A<^aJ2W-cu{49ST&c6%k`1akKFVz|p==Kps4+HAv9N`r<GaJ>+<_@iG7zuy)0xsJ6Dz7c;CNBsq0PQjzCkyw|2G`CTK<ls691;J-<K$8e/@uPG83PCt90(2B62Ru$F(VKAJ=>H8x&}Eh7Yy4BAuzVz%L@r7Aodpk{s|ubRJa_+^HVL_6ASo9yAb_D90T#@0*vy#75o;W@ewTm^X<&4(EA1$KKDS^=niUf<$Z<Zz`3Q<_y|Yy><sXTCfEMt8p<!~3LYWtH0A+9&b3qP7Rn~)P$t(G{ptWJKl;k/>Bz(h8xJiVNC-p_5%Mew3O5lUG89j!H|60CR~</+EU^9q)FC%32P!iE7U${_^7inp{ssV32jLOV>*bd;KjW$<1KsI<{teno`y@U;I2}6)h!Wd^72FTY&/c3/0Tvb7<oj@F*Ded%=h=Z5GSKV}8<3>1`J>a50q{ZGyb#azsRJk<H5);$3xDDQ(e)GN_^~$Q6W7za=>Yg#/U&%G4%YtZ-QxrS3*h}Y-vB4={;9L>0PhjL^~MDT1=HKP8`AXV3f}&&DH8Vg1nblp#T``jCE+)+9mT)BAT/_VF#r(^!Pf6G8&}`@Ki3Hv-Ps)_y#(D3{7D@2;oyN%1mqd``}_aQ7RVjH=/}P|q%8pmK>=>rH2MYMB@HJ|apdng+;`je3DXwPW98Yc9OnW)1tGo<2Jh4G2@oEI{rEI63)L9}#u4`L8u/`b80}5w6#wKq0ViDD#<{`rMgw9z<PE8GGwF~;)yJvsW+=bC3)2-O^6TK<4z=A04n3(`/us`2&-r-XAl}{s4`TDz-_G=T@8$v`0nYjc-4ryZ%qjsM)*<BG;K@%TxC8m~`4r~p1Q8<RH!H=N{2<qv4iMeqEfy3mJ|*lZ^}P+x0Sox+2reNC4-@_%9>s_)4IKzQFZU>w8}0AqJ`O7|xh8>>`I-X{-XPlY@9{6^F)/Ms=M!x;6jZbM9u7;F`|no}{tDXS=;;zM)%_$M90&sNl|Str70d+R>)d~J`2Zq|)D{{n|02-)/`sO_x(@6!%cnj5-QMu>T`54}EB*)<{`0*G3SIvF{~B2iX3l{O56B_^F)a`X+souMj7}8}D)l+t@diJ/`SRll_67=_4D!m64itId82AnT1<pf8-Qsg7-_7;D;>deSEeQ$C4-Vk_rWq5>H1@yl9{UCb&8G+$|0b0t-z4b;Q28UjEV&o_C;-^C#P$KGIqeOw^Wy>B<-;7_%flwu8X^>_LJR@{;iGj<6Z-)Ca3Jr+3f<nc9s@ci>fUv0_eJp!$=84|#_<%L@fH8~E63jd@*)jPCEqLC4+rjn2Qw+/A_X@8#zn*RBmE<cH`59K5>sb800s+D+5`yr0r=|1y!/deA<Tr_Q1}rm%U%B(y$~kn%QEZ86cO@3z+6r559^{H-}WZX&Lr=x@&^n<%m^dI7S$09<Rp)ZyfydyM(sti4m#<#2pg{s9{U/`tqcA2pWzTYMe5G=%pn#Zy7@x(KLq9K(/6-36uuhtJ_JEr/z1C>ra/^~4K+6xE&2r$78Md(#Trv9`{V5!LM9A5I{2X=DjGcn*F!YtG%!*NLk%M8u<yQySNR$n`V-YR5G8X3>7!~e-ho3I9pO(Z>EU9Z1@PP@=h3EV5CQOh>kYkX9^zzN{}ngu^X3B<6M^&F`Vk2x;LM&{DGe6o`O@nX>DXpM_36_L0SECC9RKq50092!`mz)-t`6u5@*nRE-vTky73cUI+szI7)%Ef62H^tS2rc*v2oL`2"
"8u}6fHKgVA)cyMk_R;N}{pzsX1@u)N0S5sL{Pgnx;{T9h8u/od)dLMF=IUW$92f4z{R9sN80z<*8V2zBARHL@3oZ6C5c%i+_{{7xz96#+57|KR|NO!2Bj;ky7CRXF/Q<@kG!P^d(COm^^2+J(>&t6b3JNU{6AtY32l^QU7~B^I<n*ItH!|w~-}xQ%{vy=J{R%Mw3iBf!@$mW33kMcF{5dD`9i|oZ2ma2}_v7vE;Kh3;@CzmL`Ovlt2kQ+79|rU<@gC0&_7>*E_z)29;`vZeB>|oK0qfn|3HAd=C/%N49OF7aoh;vz4*f@D5){DJmuKc<wZsDaqoqzZ6g2t+#}q2&8Qw(e+}/5A1l@n{>Th9E=d@Qk4DCY$;Mu@Z05|I&@9g01{1g%o/{*x)C>X%)BjMud6Z6j-12z=0%&{P*+S}yQ9xX97-X8zz*W>`N@xmYE5hBCl3FYVq1MSS~)8+C8Q|sl^+F{264)QSe^$oBt-P*oT`4j+w2RTRy2IkZ/#2`8A8@B=2JVQ3&AJxCJ<@R|mA;yvl4L@)&>Jx%!@$v%n!tOo51O@{D=Jh3qgC6nvTFCTK80/xQ0KoI@6y5nh5M>&f5X0Zz1Qh%o_TsL;#t}V1{R|Yo49y%47zIe%=+vke67J3g<+FWZ4iy8~(b5aA*g63G@$2>sDgY<N2lC71$Z!f0>-M5tyX@ZN+8fHp%qsOMIq)bW/T-uv{<XTpD@NGw^l#J$^$r=>GZca5IzUDr7Z3j-`_8@k5G>G|7c8&(B-9S`o9H+b8azKQ1|s_/DE8O%G2Hg}9W43eDCr/4+2/+y@Fc^=;p=(v6W-MgPv8v7IQH1Y1vSwVP%Pon1r}OD/<T&t7ZCLk=ND$B@do}R2=$rs|Lais|4{M#)c*g*{_+H4*cl@S|F/U^_8i6XF2e/AFa`ev;q!AAIKwm^>g6>3{qpG;5H!pT=Feq>2Piic-R%bxF%B3G;N69L+~6erE%_VD/thf0@c9kg3lRy-*gqBw79|_&!_xEdA|Djz0|)*PGvO!b2`;jZ-L4StEDP!Ux&7S(9}P0_O5^6~TQs=K5+D-h_S_vT`S<av1ETW_``{4oEhFCN6y4Jo/~m%)!sZR/{lPC6_9_$m!rCNTe;tBv`oq}gA2k2|mCNq@8U9Y{5Fi>+^zIcS9r^PGrObgG<<KuQ2DLj38q!3f=h>G/(m2-`Cif949Pa%v2+<C%62>Ot62Upn(zz52=9zd*`n|USMG7oCy!-+r^VbQ;$=%`iI}Z2*-~JFL@G}4Q3>}sW0q_FjD/O3p#J&e5^!EnwDiR#/2nFEW4c6xLzT3#T6`vjnMgcVA=jgX~^YRGW>d87KU<{f58fMyD9Y511B<aPHwD$)M*bG-WDEQ&|3f!$O#`gLLa5ea}E%oCl;qiM0(k49T3;|#w`T9j+<=/bTEfW=r5#iqP+WhVA63hA674/nQ0O%wj$uAN4{n<8{0S+KG=Cq6}z5p5L|K|bT4*UBYBLWBBAr$iv2IvAJBLLko{Ji<53GV6ERs!}b{v6/101qSW{@z|H4>i9*(Z>0wvhWrm4)7f)5%lWb9|$Qn;QMz*_TCy4>+pJGEfDVn^GgQu|0TBdLk0WNIY$y*F!B`}>fUKcAub-s82Sks-U7Wf`P}f){U/L-&q4Dc=-_L;4BtTeBtPajK@m{l_bLW0@a!z&$PVTn3JeX*@cs+A+;%$z{j~<1H!$G;;=1z{(lYxv94B1-N6h5fD%lbhyXE2i0{0yax7G~<|K0iE_1fdD@AC{C93sgT4JUye{1Y4m7qD0wIhg$b@DNxj_zw5yBB+ZK1wIx;J2em5^AQ#%8z2kv<@|OwCC%Iy><U(Sz3<|W!xaoUw&yYDtPsuu{Ja+7ClK}>57Fxr>K1b~7q/gs_a`Cyi0afiP7vlVPyk!*HuV4n2p-S~=iQY!@3rCU;-gF+2l0Oqz&-vs`1I7;EF%XD{yYaA@$=sB{{`jl>ji**^x)eM+5{B*;O4w5$2bh}MepGP`SunXA3+4TC<3e+/T<BJ"
"FxChU`T`0QQzP-Q`sgO=!3En}^w$vU3D_+b#4jkL!2R65*e=SYH{8>#ZBzNLE8GtAp~A!U{P>*E-UJ`U-oOYo-Zt~|17rI}x%!^|`RIq=xen;RG~62%_Z!m8F{TA6)dD5~1I7i~3hCr(SN%E82<(y^9UCMdH|qZB-t1{O<nEI~{Obt*1</z@$i7DH2<WukCK=k}0O&CB`496J5$_ca>+jWxtu5iZ4EX)R+t%W{/V&S)=*DmqAUpsv>ByUL8ay93_cZH81=8FMf#%W|MA`<t{a63FCK1RB7b&{BML6KjsMNL5AI|vO!XPIW1qcKN4eLP>6VW!zN6|9Mpb6gV(g7{;>EmVuCxIpc@VLM(3&Ga=z~}qy70wPO_>s32#S9Ya7R<|(@WC>eA`LDCG%M%@`wa^b+Xd3@2jC9~@6>(x&f^|8T)Ygm)xY%+;RsbD9xC1r-RcGk0TEmwQ~tmdxfTS^>+6*_G&~I2+$!o5k;sq;09{J/rL5-pMLk*02F@ToWA;p`8qYo%Cj$E)w*ll3C&>NW^%U/&2MPKi`tU0i177mg2Xjg31K~2_G}i~d2ooSh02T)y^6xth`}z)_{P*>q@-^A`*w-O0)iB%k^cUUdwfNW%8tfGeG#KXS@CFz80!aS_0Wcduf$0nn=DKQh69Nz5{`d**</G}P-3!m~B=)Z2#_RUgb@3}5@!<%gw+VmQ=lxuUB8T!C1~JR<1sJCK6C&^n3J2-{>=^`I94Orp&j;_P01p@@4HDwp2@T{9t4c|$OEm`*`d/V+1Nia|5!KVs6GSHoGCBVA^dlSzxAgh10=~aWF{$0(^d;%5#@z*)Jj9Z$74bSwHuJu/0yE;e2Mb&`%+0v>#TkR~_$db~JgxsF4N&X/2<34F{Vq783N|RxyR6AgoPi<-78m6W`Y#K})yMC/Q04x`>%EJL4dTWs3Gprb|JWSC_6jH210xaK>NuxIHSQ4*&L{i6R1&<O<hqA%-WE~d2lD&^3_dO(4g3ZH5&Yig<eo}$+d2~G>F$7l8|MP_;hs)A^t{L648bBiNbwCd8SzaE67ecS+}zVD&j%dJ!P*Gl=HELJ{3k&I<*jTt{QTz^C<ek$63GJ%bPWyC4=AWC_Vb>$Y2Fg`5c1/jNh$sLEzSN-)(^oq)%VKp^E~^z<tus)d)>>4p!WIu@&5w+H4EGcG7|es`V!R(KqVYG2@Ue)!xR|(<l{/^4(kgs<OaU(B=S!y3ePYS;`)V!7R(jHAtkQ$1rs3355oTz_5l}7*e@#rHy1JXxBChw0UIn7=L<b465##df#~>^/>u1y>E^O)L=;8W5w#<={Te9W;haq^Hs0mw{0<7M6j0#!<p-<|8P^*o(iGv*=C4qT7D@R3#bPGNKhgNlB_ccG8r6X@^5aS!&<DZo1=Qi@S|S4``V0740>x+sMDr~Z<I/v*UFI&`BGnT0PMIIP9M}>0$/1Kc68Rwt4Fetl(`e25FA3l!rXC#+@j>&/z#0Py_Vdb4O5GyVXZP4o{23JT1^e!#{O<X*6wBHn=--`c8Nn6(<PnRH^gZ<E`Pm4~-3U;#+zbB}!z%pR9|i#6=Cf9DQTX5=_4*6{_`&KKyc*W<8}+;G8zk`ICHgrB<|ec|+%Wt38-MY^%J>c0Lml;B6!0(Z/4uFN`t}3W3#t;OEgL-m06FFuCGg7!_Cmq{IQ8%9K-CQK3=MY;1R)_R0op!A@D9(>L-_pG;nR0$9x(VB4)y-p-$4xx4^a&m2=}h$@Eb-Yn/QMbA`c7n4lKePJuDZ~NTcw`6B*{~*$LvgAMO15==v5~M#<jXBOdhw0|>{56TKJo7AngLPXQ;&MC1+q4hH140t5Ov8W/&p8`)#{vim|19wivv+4B$)=-`t^)Ajn_x5WDTDn/_^=&EaGHb/RAE#=t/GU^T/EZHzK@YE3P4Clra1ik3x>q7lB1LrZx*4EYr4Z|DQ1O_MR#Tz^u5)=D9%;2N@<ojxu<O6C&2mdY&$kqd4@%p(48_N~gN%qoY{Qn(0BK_Mp(;IXm65}@6GwI0b"
"{r&ay;0~NH+8EzC+TF+$G25jBMKTubz8k9yUDP<I$ixrwDIO>cP~s&XE$xZ&0mjqoHtfwA-pxx02y5gV/UU5dSNSa!+T1T74J7Bu7<Hs5J=kyd_pkEi^&G&~J{;Bn;@7c_<`bJW4h!BT{`ArFF!kRh9U%`d*8M_15G>TuAL|tJ*9l7s(h<$/<|TG06uCX_Dk$p{*!8RD75UH0HQG(aA2S8J!CDVPQu_N9Ywr~|2~YbB1|iw(6D1boG2q(r7w7`^{mI$r1m^M`HoFu4_$<v87ZMc#;`Pby9w->gEgH@l#2RE8ni^#rAQ{sbCK*Z{I~sQx`x&|!m=K39*BCh&G#e-z2ppanH5=*RdKqUL{u;pF#2Muoof-KW)En*@&l#i{*BTxgjvUb#RUEt/n/5kk@)@NV{1{XkeHd^Vr5cPGcpJ7H92%w>/2X9XTO1G>Xd1=F!y5$~h8gu6q#5rTha1rvVjBD!kr+f9&=Gen*BKfc3=(}SsT#u=Ul|7(Q5lLFuo/FL)fg8UuNfyA$r!jBrW#Tku^ILmSsSewsu}(qFB+s7(HUnM4jN7w<oqpXBO7KJhZ>XM5E-o-TO5iR%o<>e(HU+U7aesO>iu(Q%NjBoAsM$CuN&_fMjYlDwHXE*iW;5Zp&2U~&Kidr2pSw2v=D>Wh#Kq|LK>Fe;{7ma<@@_+(i#dHMi~Ga;QrZZJ<X#f8}j4$/bsFKDK~1}/vez=^tIk8RXtUw<_C8=n7Z688xqVPOYkc9CzcBh7UjwKwF*K)=-y/n6A/M|BE|+9*c{*52@=G{%j!4&55CaP1t1Ub&hy=}fjCwlD*(R`K1~+fDfKAt@Ie-v62R<+H0cEN1lsD*_zLo`OeFjJ1Na9q0T^80K^v+b(8cui76I%6(mT8mCjFBS2G^M_3;d%p*Dd!M*a/Euko3&=6DI&7ve5es{1EQ{Gw1/pu;{KB%@6+*>&=p!<uor)8UhUZ5&Q5dJLww>2l(pV9^J;r1{5gq+ZaUV=boMp/3>Tfr`X}%-SPCu-0G(*<>bzEK;f9e2j<_V`}Ft%IMB`DF%z*P_aG$hD-bsl=hjea3x6a@>FSjo{<UiMTnI|{SUo;/0zJ/;*i90u!2ShB+M=eI=FBxZ/_eqg{2uTZDk01|-NE4n<6*-c`3CwYoyGS7&KDFZu_Fb|K|1{*1QY$/1{OmQ/R|Qk8R_-~F6Alc^&$i6hUg;C=FeqZCgf559r~8-_~0zo<N7=e{LlujB;uHDyAo2t^Uc@;0|X&|+wu)c_bWr=<-&g$_SOtI_ZBhO3ntGMsrDb!3=^I#+Ae$s&E6~@@(UnD9OMcI{w4_T;=(d_f9b/WI|mB{G9U&0=HY1v0ukHl6H*Z!9Q7_7+vo%^^#mgKB=DFK3=Vkt(f}MeQZC{62Kmwl(clO<4/DlWA=ttK_6jfg0O%Su<m+5HD;k/(%*Gfi)+81e{52!_Htc-E4HDHF4hhiA@c#i3{~8&{/sXI0Ggu$|3-#{`1@I$u6&V3|$=P<S//|Ug6z<!|91_+7F9$ul<Or5dZ}S2M2>R+K^(hYOz~DyeQ4Gj|PWAZ8q_pV{-v+_z>*}#R@aD(G67m`>Hv0@N%pt%P$i4j!CGFS|>f3<o6WA{h{n88Z3l/m{F-b`F=+nD65TGjT*hxnP/XOho*WB6%;1Z7Z>+o%8Fa6H={^vf%0ag9S8T95@Nl5KB%Ki<1mNmEcC=zS&4jUeo@ek(o>Ee%5CEx26^3)dX<=7K1QBcPr2IvOpx&tqraN-d61yJ;S)ebENF0T9L5%dE%``iHJ)Br2XQ$BwV*Az>!%;Vf0Ml#(m^(xsHo%&725@!d_3J|}@1v=5f<&tkh;Ln|C3&7DF*irrE$N&KL58xaDBlPR<{nZ%!1@rd^H0RmJ^$g(P00HwY<1k!&yAB`H_Q)q2$RW(`58d1F9tTbNx~_jK`ZV>I@;hBG$LiYeP3K}4%hW>6C&TVY+XZkY#y02}5U<(rJRSQbFcbV5XwPpr79<3n9qkxQ9S|4s3+x@*^#32z>nm(o"
"=+;&&AMK|b/`|R!0nHmb1^CbU6XX5y;~zX}o7l^a_2l&f)e{dM()KbTAOGsnyc*jy<o|~j%OS!3AKAqb<UL+N3F)f@-rxK(1pfLT2F#ce94f*VD7>-ABinik+sWG-OBMmtPUsHu>rSouIU4H57zzUS-4omL#_|XXC/vgKBBv_z)$tVh>m!sO4m;mBr|Z}/*s/;x@Va8h*3)q{L$&R$*ai~D02lbn^{X1f#n`(4f$kg8;3s#FXGiTp`|_Iv<HAiCE)Wc/J@_O3J>!qtL/DG3ued>~uGPBG!P^Tj1LnE78S6^~BKO)M|L6<G/n^SkyzK!6MNJgO4iMQX``mBy/^!ma&hrQ6e>$G!`133KH6hLII`(u5+S@7m<Pee{5am(<9R*zW)^y*uLa*B~+~oonr$z+}^#9GP%c3nx@HkYgF4^HGH1r_63K||MOX494P8/m=+xt50oH9P!2<M6gM8yd!3gYhY/@s{9-+tKOC7=ft=hKT<0Q39nAVK3190T&~0|/6GCjs3G3Gmz&<HlQd`V1ur`rrN$_Tl3ZCItBO3l%WM3lszx@8~c5_TQub{RHL=>fK~s-xKx`_|W(G@6`14DFNXO^a2m&1Rv`c<nwnv0^|<3|JCB`<LrQt0uSx_5Bn1m>-DNt<ja3S@&D!99R>Tz{p2F!-G3S4(Mkdz5#tR7<MMu82ownQDcbt%AIcx;%ux^AF75f}#3%gv*t-7Ryw$9>H6;GON4ojm@+j%-aTB%<)BF*+$/S)EO8ht-E$8>t=I5J==&&Uwe+XXe^~EIn`O}LD<HKS`LN3}M_7o>i-wozB85Hdzz*6rBL-6fV*<0rq0#5z^XY#(=&;q6D`}QIjf9V1X4bne74G#G)!lwer5bsRh;p/pn1~3&s$QKRz6YV$uv0e73<o0b_{U-n*B0dP{tMsi7(eL#4LJh|le@!Xy&=Gqc5(^Ja1o1Mu9xpESD(mt4+r{M-5ESP0@BA>HQ!^2t6wMwnAt%gj{{`GD;tF1QIq>MRQXB<^&obo#y9^-D_VqZ}<K)kJN72Ps2jK+WIt=~p4bceyI!3zo1LyhN_x}3=3Q^Jj|Mw#P_e1JO<k5)~8T#V~ETl78_R&|P_51>+^9<9@_%yy`&ILBy6A238G_j&D)barjA4TWZ`rruF9ugTg_t_~N%t`|0+Twq|A00Hu(EdO!2l5i;{{/2;yz&6q9OBvs`coc0MZ5hXIy4bDD5~;@6cP/@/v|_6>!wz6&RQBT$XO@TBON~r#{w7r$P~F2$Hd0*`}^qnIkLJR<>(K71ThpDyH^DJ&Iu0/%EmL>Lm>ve=*q$gO$j/{91{ET5b9Jb/T99&Atw^%|1+pFegNFOsqf$Y1s&hTCJf`uP)QUxDHhqw)A~6r$@9+x_2=XqGW{|Fw9)ZK@C+{|FXT%s4lg4K>>j*I*%vhCHW69tNj1*#-XJ0Z20L2yP4%hG2NC;~5ytvB6$=Nw5!=!LP2l}9+3E$R/s1Z!*b^k<#sIzz8Tah`*C{z8{lmvTB_Rpz%{mev1lNDVDkulx>gR%0@a_GDF%0MV!p_++7qCndD)s#D^f&w+LgNio`NaSS6&LL=II}@eGZM}k/>><vz#7=72J/r;Jp8qm5Irs7DdOr2Q#XPg5-h7AlL_Uf>o${i65d+i>Pt9)MkEUJ3diH-R}(>v90S0q;tQ7|CRNiP;;#BE`J*GSOV$Fz2qE$WECI_2/>5Qc65%BP(Zvnr3cMT)U<b}83;deY1peX9>EmoK5a9#y0ub0cD+JXg0wyT)/vWbR6X(nk5*^DB9_Swx0qP660PYdv9>|=^1tl<(>dV$R_!%t)Eavj(xEJW->c3w<&jbPC@8Ap|^)V#!5B%{Y^Zq6eD/Dq(8psL`_ao@&=lzdA5P<fk|LOQH+a>S;92_bC3nwn&{0RBu^Ypn#(Z9+Xq00LUuHy7K_hGpuNb#gPyDs+U+uujK0U^K;F9IOPNz4Hez4*%c`4+AK/mb;}Zw&6O/QkCsBi`EW/V=)p6Cyvb%V{7l/0gZj1svE_"
"xGYi<aa9G!{Q2rkKwcy0{ob$dwFnC6Log6(+)(@{&ppPn_~G_E)Z*R>B)AcQ)Tyo$CkN6<8S8dL&IQ$/=^/i;&Laqw%mObNP!}8z`K;gg^bN~QGUhBf5$)dAe+flQMg#ZF=l8qT$q=)$3KGW)>E%v8=*W(P6w3(g!(8IH<TG()^&/c(DDvn>^4|O!Hs&qxAkD8e*v>{~5alr#%l6nnOe^^275xpryiHtJ2uLI/^7cY37REg<-CGy>t0(y13Ck$G/m#1b<-$Bs6)jxWG9nwo<KU~1wh{mT/^!jJJpn4s@)W@e5BV1r>7IvhrvTaC)&e=e/PVFLz2NUA>g-`I`{ElF-UtEZ_8%DI8O5#$`V!6_E9blH681FDE%FQ7;m~$I@fP-h_bK(f>K%D2(GnyiJ1`{32qNV3zy{h5`vwu>9P<XtG2#py1k=Oi`v4o-4g}yH2q!HZDhWUN`4#~~4UP!/_xJ<VApGY16FKJq-}5ZQJL$ptPAnJzE3_<iKHpg65H#S|0q-a7^e)EPIO+io2lLME1t0;8^xU*N^DF212+8*~BR}ld1_Igh-1Q4o3kKKW(i-MG59Bx`_%;X<>IaQj9}fQN_YN5f>I`x|C-&|a>A-Ak3)lVs(kbUP03sG1R^@^088ssi$Ivt#()/;;@*oE{1vcsV*S+21(g`W%(IhqL;KICGAp}AC2H4`-5bx==%J<i{92QINw-C2N+640d)GGDj/Pe&m@$~Nw2`UTg;OD)n0sp;/>a$c(7d|D%1`P<g*$BTD/|VC>+4S+*1+3`O0vsG0@(aZFC@(rB>L5c=B`V(UAP)TZ(!=wu5CR^%2={=Q;JaX&KOW-H{2TZH1hxtiN$o2B>7/vF_U`#E@PX6l=g@&g(+c_f!|<-z>CDAo-2vhShgAvj$j%fm=<F;276*a&vhy7&@6{9X8S(Mz1`yRM>)Tve5!+C=9oha0HmeF;tO)DA0|XW9)Gx=fCe-YsB(V7W<_L#W1_lPoTf7^)#PRoG^UwQeFV6Y&+2SQ3@gwWy3Huf6J`5V@>*qvsuTdJM5dRz)31r|{6Ic-6{S~|qEBDZ~>86jELf^GDOcf35oY%>R/Q!(PE(cXC(E/%c69p+5*Z$Uj&nOxw=g)dNTJG%sD(W<+3Mm@L4HWGg8R7ld2LsIP3EK*#*4)zK/@{2=AL#Vb0uKEt4(a_E6j{=/3**-J^8FO>3Lv`G8{pgI0_Z0=3O=a8L-z*&_6k(y_6z{}=>J%3/U^Cb73kOf5fvur{1p25*dz+=1;eWP2z@WV6fqnO|L!agF98Dg1{mioy5#sI@!S&7=%bPz+2Qs;)7{>jBOtW~wbLjN1pGDA/3M+)ANAqvCcCWJ2;_MT/xo-%8MP!s86yhM6*g1D>dKC&TgkhD;Olj38`-b1LHY6!>Dod~5Z;*EL&6@F1QrX$D{cBd5M>k@5|-Pq2k#ySwe|Y7;Oq@z9U$T5BmMCR#y85xNS4g_saoCn(=2<vFt8{1aQZ91%25kNyY~^k)AI5N2Mr$=`~p1_I`iuKs=Ig/5bZPe`Z}*o=B~DTP)/I~9uzbt+9Q`BRS5y43v|sJCL;3gfd}s{>kdI>ASYM|HaY>2Cs;D68r4YsuR+i<%F/=z$RQmvA%j5k2-#&kS^>SrH4/NF4-D-Oq{%DM>cZ+mS`Ogm_9*R7Aze`$!{W<X/}B%^5<b}B{XygF>gtxEAukRM!X6|uz{vUz0|e>F&MnLdE&av!ARx@nDeZsrk0Bo<Au9C}3-j(M{}>6l&b{mfc;dMb>nx*RF!bZ=8UyIK/soW=!X6Xw{4~VntSs91^A#cku@U$oIlB@NAH6*jBLw/;IR8fI_8|`89|H#8o6`0ewm>nQFY*-/8#DS6/1%4{G|lS`KJdKn_CxIwM$ZU2T`uxU-~|B@`UIF8)Br0HE8`p@CI8(Z{1(VI5P1bC=H_)(Dh}v2zRe*N(hpDLJQ1caw<<x{0{;!R/qd1C=g2)|)xRYL<i$`aA~4YX+N<=3Demv$F385^*!^Dp69^=/LErEr"
"JZ<+J>*1SBL%#M1Re#nJ;kH3sz#ilY{|p6IC(iH@7Zx($+SR<=3ft}d+XMCNq(Kb}DmoP``y6v3*9#C$`5P_m;I>Nc7~KjTy5#N!I5qhbIMN-~>cAS94@=6T)Tbf=%JKpaLsGjizXRp&8n^cU8AC7l+~xP}2R#_lB0KfRvBNnR<)vmwT;y6+zQ8V~+GLuQ^b-/VC/6fN^{+NGO#u8pA>8lB3I{LWB(#Cm3_}bJF5SqBy)w!H>nTk|39TVB#2_LqQz1J3zaFIv`6S*P&mBa3yc^v2*EsIq(&MADEVwOw/imkQ5A*iY_}1+X;O1*t$H~p}wct>P;lf&h_X@BIF(u#i>Hcs=Gbs!}F&U8w9Qx>7zB9;~S/V3A^bUy177mKn@$nLYuO0C-NzcR!Fdf!aKS9tr2@V7x2+JM-2pc!U`r-Qa%U9)M52)r3{y{D`>&2<_8T2e383zzQ-#`96p!#IsNf{1v/QlVK_WZXe4iW_CA{!^$%J(|o@(ldvWDO$v-9oEImAX^50`l>VBhAu1ROadr@hbJn&=/!/4lx3~(CZWY_yJ)R5;vP6/;8on;L<2aw)_F+9L5kjIG`HoBiGst2qWwRAQ0#8=MjdYR@6MeB^d}H^9>*K03#as7X-&0CEYm=z4*obmJmGs#Jmga_zfB(<n#SP=#4cU^bSY%%16`1x$QnPG8za9-6l`@Ki}=c^ab6bm^0|yF#6@`FB`DZ;_bvE>C~>>5%W6B*3<$/3^FSc4*EI(`tl7KSRMBA>!#H9{sIt9JmAOqy}PYw6Z;#<<pd#T6|fpj2Lt<w79!Cz_8ZC/HYOh%3+MqO7V^s5ygTs0*1{~^1K`&>8&V+r|GF0H8Wy(%A5^~wKKtJo7D)aFhScsmxW@>xGU7%18{91N3xNw=%j(V=_v0+_>)=7*3hnb0;WLC(&J-T|vknl=;m3+yF$WF=^Y<yp2-t!B4*wPM*C*Bi/=GILE!G1ZGUrL)8VvWq0wVeD=JS=d@B$;TuO<!K0|6#U^xN^V7&7wqCD/<k3J~Z7&#L;D+XMX<)AcO#_bll!Df!mt#tJ3m$qCmF#63jt3)|<g5&QQUEFc045%BK>B<7zU&<(!-qV)=#0QL+u=<4rl_^KM*@+jx|A}B%y0317A{0$QG)bQF7%NGN%{4>7T@CNS=yBZYX>d<UJ1rPDe0}sss&IJJb7*nX({s/^99kJjYpB3x!H@!LaF3esF9TxQPA>Z!p6D#uv1/z#X|JvjOsO)hG719eyIWq9=6#C<n3fR/MA`SbT6aDZJ4dm>xe;uw--1jC4<MtD5-w)y(x5e1w5#R<Ix$de_5ZD7X^#I-xRPcWdvDO|lCkXS`*;14P=EP>_5/N)Z8UfV!n(+Yo*3n4@P~;e{)UPil7}>JQ&JzUSC>E$4^|#O!m<)k1@~|Tg<cPst#N8#l6a6>x_b}Ed#k3AC;+V4`!VF&m5$U`DT|WX22oMY/{^$n1LD2DpFmd!ZT-g^IPYbtTzZ3oe&(OUP(F6>73@`2v8b9qC`Z&$<9Ut#01GnYgy-BJS&e/{>Dm5>0x!1w@`10on$}kmHm>aAj2jB~)0S6QYI@S^D6&dL8>iIrtBoNR*;^K=x1Od@S0n9z^!v_8RMokh9|3&%`=aZ6z^}!7B@E{L<<`7B}=/e2W$|pD6<Oqaf5c1l/5/o1rISV1J`(qr6^92qMCZ!q/BJ2$q9qvUX2l~9{A~0XzLGcRc7S`Yl2r}^h)WrZD2Pf>8+xF-~H$)LKBQojU;t5{27%SNV>gTO1;$oy<11b==;gE;}yAagP$o=sc77#r7_6Ymp@w2p4`6etdGcOAWO#9a^=-9gw9OvN&B=svgtm@n~>ljOIKll6THp%wu>*b1L-lfy*qwV|2DA*eRthvh14@VOcAszG!;^Es!=+SPC{}Zj&M<tQJ>>Dp&KK>`x=<PCF0w^8nttk@49TDc!fynI#-{K(&@D(XK^WgjeNcJt+M+rno1M%$Z_vXPh4<x1$I~n699;(*}J4_AN03|Ai6$~!c(O29H"
"{1e0Q``!i=!tA*r=/WbYEieG`LF6LY4KBJP>gJ0;(ZLxt7Z~N@BqtgF6ahgCBhu#^vnLA%t-`9gIMx6Y@f#D)5C;%}q#^R&^cV^a_0K068~7XX&c#6PK@~dI9wNj9C*k__#svk>DiR`1_yNT-{Ql|!jP)T9@g6EBDGIw42@ovtP!3/a3/S0TNCg%Fe+QuZo73+a;Sp0l0Shbk-qiBN<^hI5^5y7XUE2N)G|BGl!5AZA`9t&2>HTqRFYVMnuKX!YLi/`n0_)6D9s~8|4W`KqI%*#%tGG4s+Z5L{2ontzywfNU5VH^MAo;$x{0i{v<PerD+xi#p4&v1=3/PS`<{Y9B=%Z^$5zreg2op8/F5=Wk3pE><{/dW04F%Q!AOGh99YYGz@%0(~{_+PBG4<@q4e$OO/r;s1A@tY*=nQ%|CD#4m*XIW(^ZfkK4GJdl0pSn^A_DgU76}O/7d-g{7VHKf`^o;1_zd3<Ed0yGArJEB<oA&SDv~@GOsf0-%IW9~8R^a-=1*uv@$L8>BM<Vm^HkFg*azc6uu)*#z1G;Y`WQ+7=G4GM1NIo=BE/A3*#GA5^7-=43^UEt##00E&+{G_;TC=b*5&sQoiO;2PNie>p&ke#6QtbHLOmlG3C9l@%`O5a{eKe/G!>YrH|*pc>&a>J2==$n1@6`!A@=Ak1`-h;M<LJ;t|SiZJ`V(F;PP`%#wG6%3N^;5;O2094Kelk69y9m3eEfm>C9SV74Q4)+czKA%-|^O2lo5>&GYT(75V+~;L3{TCllTP|H#MZ038Yz7W)(Z%^)QH>IYIv^YqUZ5aARy+t%|q6x$2-3KS/gBP0j){1fUV`Wp`O@*o5m%nck8=sRtR7Xk$fDirO@-+uxI@D=^c3m_-(+W`st9QN1d9`);}^c4m&^CP(r59|v2/>mLa0ow^5|FHqz4/%mQv;w~u0o5BL1@<S-IPv7;@FBY4DB;Dy_6)%szbPjA1q|r}/=aZ8G@<0UfBPOJ(*M/h^2PZuFZRQ`4/m5x<O);>(f|q8CkVbW0p/cY>-xW11mY1!{^iZ<EGFg*McgP8;TEl2|E)GOxE3<!{o^GX3lRP&I4t;$2K*b#0tG%E@USG+5zOQJ>D^2<+z%7avoqDzECVZ/zySCqnBq^};0u5s*z*^nuITL/@7^UgyMG%7Iq=knFAEuu+Pi__57VO~L;1NpI112Nx!cqm599C53ez3i@vSuP=BMXu(/+Dd)i1O#|J-E&*}xj<;S{e/`snWYBPiR!MT+}<>jP+MLry~ZDDMC@TG//rMi@l)P8mNl2/0F3#ceO/fe{!3zTotI2FuV2@6_4<(c#neR`D6m^6ElK8v))E{SC$y#q<2j)+_Ak{pA%8qc14V;Hz3b2M^n@7ak7@*$D~/&RFQ(B`M_0=h$ypza1JW0Hx=*{^Bp`3i2Eb=HSX%<^+R^D6O^W-VD7oqaa4v`Q*+<{#)hj@%$VKIOxdXB/Ws=4ay(nFPyyeGCThcxDE0M{phzE;|-rlC/STV>/I!`<_l&){v-hP{^nTZ3P<~gxZ>y3yV>L=4-V}C2Dd9az~vg$7@X}P>+i)E9Q8N$;@^s1>m))$whh`)A`I650~FQ2_uRt/_vu4&4&E*O10oey71$xo>I}JfZx>|F#QxV1$|OPx76R1~&//!*-5U((<)jBV&F9xB1MS)K9NgOn8QaR}U>1-7!4n%Qv-aU^(;KAst~w&H|5q9z)v^5UFdxIp68b>n`qIoD$o<hP>@&0>;zgV$_t68;*$@aM=mmBwmR1xsEn3PC_t@&KvE=ui;Vfujf8IW~o%XpI5b_H&h$dl4&b31}Cjb}kb-uLAO44}-KN^yz4C4kW^#AZ{{x(^#6$mCW5n9$VjfNY-;b>/BCFUj^0Q92#4bU#M@k7p28U/K!+P(_<1ji^8HtYHzFX}qaS^*au$@>ly8Q#X(@#*H}^z9SmD+v{#iS{os5%f>~4-EPr%Qo}<A;`o}CD%Xj1jpq_r4RlJ8VsuM_00cI*W3URJNWMlU&g(@xhk)L"
";x{OL{1BlyD/DR&OBWxm=|_4+)a=bAFr&@m5#bvR_xUS2T}2Sc@(ec)wBV3K(>S#O#`*)iy}P`|`Y%%l^EoEf^!<~7{OKR>>&;&J5H;kyv=6l|CI#W&775h}_{<{E)*&*!8ModACK1T^7ToL;qW<@>5DwuJ<<}xk)b;Vi0TIs+;p}I2BmV9f@#TRukht$I3hCO*HR74{`4Z^E=>AcrGU>Ut=ju#s;6yHL`qu%|7C094#st&|9RC+M+~fN{01XsD-6$~c;pUea1G@Jf^~L|TPxa>JJMI7!4a^1dHMI!iF9/1dzxN94+3gJj`0FA71h!rH+zu!y5HC3)WrM@tyZ0gy^mns6#o4bO3QzLpfxzC_8u%q7p2Zp}(KrU_&hd%(^ey%$Q20|!KJ5_97NHRsDcB$^^$69zDAX-Kr`71Q(agRgv-#i3ty%;6C-fpPa32T+A{F}@2o2OJP(TR84Z88_3N0;^!V4j6^G^)yF6JpEtM&o%/t~(j=nRZV0Pq0KOXr/p@bwc/`WEQl`@#@+LMG%%3K/|s)utcR=--lTOD^#J1AZb)2l=*|<+Z0r84lqT#wnUYIbjLB&jii{DXReW6!Qv265b*B9@Pi+N2g*X6W>wg=rKhy^g$R9;1I8=/m{cbH$-d&-8L4&n+xdX4~LyGAJ@DF6qmpD3*-FyDKg<)wd(~&NZo/IljT&<-2(RG@x~n={u%ZW61Z2=3r/%;4**OlArc)JE(Z4T)7~N>4/|D50uMA4^#v*V;<hGS/PdC@0}=tF8|dX4<r0rY-x2ct80^FL|JMQ^`px>Q1@lGT3IitR($5A>1UA|1_66og5g!7%>eh4Z-8noN^6c(B4<lVA2Uj00|Lxe;TJQ-42Y;#C=/d-^38v-xPUR@H@#W{>=n8p__1M)1ANxcdOH/~G3G5^E_0cKvM+|`v59TI8QX/190{^Md&Hd=Y6~yT6J@&dG5)L8YCld4X$_ND5;jWw9mEef)Del;m>zZmOE&Vwl`t$SiDeN)!;RAs`61NTr6W%TR9UT<F7rhF&t3&_+4i6MI7v7^V(cTf;s^$gFF&aZ&5*Xgg;ODL_G7c6UAsuA@{0<Y`1g!%b2pRVL-_JwlFhAf6/|{p+5BX8v5i8>DLKo`*$@Uo${S^V)64%b;/OG>F@i7wz0~jLY23N@u<iKP~8SI;x|6YL=`uY$&2ORPCo&*jL/RV(/5d8`1&+Y&p-I5F)`qCf!1nC>hP4E0C(K6/G-V^!);0ULl`aVNA))D}x{{YSB|KJbv@cjS5=%rpf$`c9tK<J|azzZEj0vpE_@wUkx00#8p>DqQ/=K5|x74d<f/}PEz;rEyy8UFc01NG$z_ciu6`!5p$=+~TEAN}q^1PlV_^#Kyf0|nm=1@Qh5>*i%r`w`@></`tE3-lEy`~d(C9wF<qH4^~wBklD12n*l+@$VJ~Eidx^;L<#A3/*<v{v7fD2Qu*w{}BuGJNond8Ytii3w0y6@z4YO-6jnMxZmFd8SeEJDegM|kpMyT&;_oE;HCU`<G)dH^A6b;DF8e1^$$~DB<76<`2+0`unyjh7!B>I>*}6t)*Kn#^DFER/t#B`>fw@13I7k}*e2Yj;PQt)`V{FKjv+J^Bg-}x8t6FD`@$S1PWU$N9v|uoy&5he8|K0m@VG$X<HwMrK1Lbd6xH7Z|MJ!c;@*c4*q+%FH2$7EV=9Xc<L|(M-z363(P<Z*PU~Dl|Jv^P{WBRF>+AbT!sx6l/u+=/8k~IS+9@K_&c(9|@%i%mCjd/$3GBn`8_LNc>bam<4E+T7{t3rI<&|h}U>{LL6rIf8$MMoXQVss$Vm0Ib7!;<BHy{<7=JaZ>1wSd%@&F6d{_Y@=ANZ(mEL+$15695r)c@)2`P<0MTc-d261wi!#rnlQ`uIS^3nA$f^B_AgBpu}!<;dwm9`V<I`ts2P5E+3K#`Y`<7ajW`D!&x{y51H5%`yt^E7HmSJMtaX+z$H^1`HGo7!pE0{MS;W$rC^O4$<k)E*>7O$<$}^3*^QF7$W/S*wzjX"
"GY1d+4amLf1Vk3x%oXSb``^*+^yuqOB^3hc1|;db_Zcku^9czT=kj;j9~0UL^XI$/-W=PO=LAn@*d!AB%NzOd%mH5J^-j$6`@ic#2lEUdIi;P`fdCgh(kJrb&(8z>-weTDxp(8{+8`|N<EUSW5cfY5@&NDn>JoTIBmT<A/Q#*$74!71{nzf>Rpc=/{Uyr46-g2k1kTe88S>)m;j~Ou)bYv9(hV/HRS5dO_W&0+CEOX$A_25KAJywQ*wl6nBLCSOM/JH$oFPYaCg|T9KpE8W*ec@J<j7G(yE$m;^zrCG9SbAp&<bw`84C0g*5vFH4IT//sjnjp^fDR)D+;*5+wl|g=-G^0G2#*B5GLUb;lF$=4aV&O#oi3l&cxLNM*_g<*b3R%(+2w=Bkub*M*}!S4Cn|X@CXR}/^_YJ3soWO1QOKc*(&4~(&PORCG7($0PWKm%KaM~3fbiQe/fe%5DeM#4Hq8_0Ss9L;L~1OIQH))3N9n;%mMMD^YsN($=Pol{{/C9wdG^5=%j)zICc^@E6NDT_x41;PVX}z;l^-15+ODy2<@5D+wA%d_vjGm76H;oe<11&k_-st@BADB`Xk5!3I*T!z}D~k%Pu$c/EWRI_bMCoR^|#n8P#hvCMDAG&>`Xi#NX%%E<TJm;TV!wC+Gg)(oFH=Ay6JW886!7L@uHoDB&U$+x!f{`wJg6GPw+UX5Qo+&h-HVzwGV=6!_lAF~h{&JK!+/D$`!B0{XZS6zHV+^EMdVu-!8$<-7eoxcLhj&H>W00XZlt`@`7{-2Lp)<FK^8-QENu8y5ZaWAqml1_uxU>hXJQ6$tYJ%@g)W1^ylPoEjDy{0igW$sXb^R5<Xu@yzn~1VWSM8V6;3zTyw0;xJ<}`^q`K+T$ca`6~DW9U%24mnY@L;O}=KB-zU#*%75T7S;*fLkIxh>)E8B@-YYwA5HD@3Lfe62`&TH&F%=wngq@8_w@WW-1h_dzb_FH-uUax5<SKS{LtnV%u&iR$0qL/8`1g99J>;iRPOKr0J=b$A`c$=DGvC{1M$y)=gP`9<r0jR_d_1;^zHr9^UVbZ>I6F_^oA7X7U;~%BTo)Fjr$Jj>C{I#$O0$%Hsi;R_1-oF`}$zRFZ}`V4*KI5!!rNr$K$`$`Sit4F82);;lPtj-sIsW7Y7&ZKNT4rEaM/L6B-*EzSKPz>HdgFAMES(KPSA@81WR*2O2OA8*KOo4))Ou1RM9@<)<qyD+9$E{2KJ>0suDT_{zfaFa{Y4^S|20)7c!!-}BVp>hVj74}Z%!<@3Eu*tz*QHtNZ/_u><d>gkP15<G>Ef#(G10`TkmHR0eZ*!2nX_$AlX/ROfkA_%b(3kK-}=h2IG$oLcYO$`b92GI2A1SS06)-oU(x*6xT9QFM5De2NB2@Ci33LyXf>Ew>l3k=BL0jc-N2@vNi6DRl0<MC5wHxUK<68JC&^$Q0F8v5k&<lA0G_CxyN|JNoM=E+D%Dirq;>gi`t%;S^E-paW4E86)M8MY-70Wbye2h<k4JN6^o^SA)sAyMyC_7yGc9xAxy%>slvG!YsS_XW~Gf$i%uPUtT$9t%U{N-vuE16~&U+YI&S(KgoL7!f7xEFoMR4f*Hq6%hRT/pzUm{0+SJCEB{;x(c1U=M$FkKK-UE6Z;SWG7l5N-Vq@OFu4~F;i}U*EGHK&Py`!1I*|RkGxhC^$nxUg2_hO45ymR&4_yck<nDt&9uXib<KQ4>7#rXW@DT=>H1iM&(D@oI8X*;X5e3l&`t;d!1^x~c5cTOo*bxu#5w7PA^ZozP0Syuh1mDoa02cD_1q~>H_1@hsAPx54AffXkBG@%MHSGoWFBmu6@;tyB-sd&;t^@W!(+nmt_5vL}DSr*<8TRZ3^3vJ!4DlSs{i^Ed2ItioO-%b7%@)}=A>2>h0vXi%F5V6c<;oB<`VB)b9{dMNCq=yO2OTF8t2^zX2|MN-5%}~1!6PW^DW<~Q7#uPF7W_m3547XGH!lkj+yA}D-|ez>9sdCCs8Hhkw7m<aDca*ES{}Ip"
"9mBor>>BZ5vb>AS1Rc)#<JON(&BE}+Bq/C-C/bWiEC12zAZF9t9~idme/5lcRB00!EcO1^DbN-47_2x8xZvMX5at0R$N>S>3&YGC7v}i-52GIl{r3kPTK*/g;R#Wm!UFIS6$<C8_R<9E(FH3)91G*gy67hc0w41()ls42K>2c%6cO($^a=3H>_e0&7S/9)^$i{!{@~R*7x4b#6%yD3^zI_xzs2DJ3mfbaB=3Xy02ER<>-0Hi8A2@S748-VL-H07=n#rJ{5uTk8VCO~Clt{O1L7t87Pjil5C7UV!228Q{mAt!)H>pm6Y<g3/Y7Xv4<8`}!3_B+>&H%5_Zsa<|M@oI/nWBv{SE0Cy#+t}HQxf@8uSF&{{9E-6cgXx=HGf/9~ds@9I>+V+4cn`8m;2fD(E2@Hs|/e-tI@<{tW023)}AX_^Rm%yc$O9>/z1I^l1|0_uC`-_yfnf3%|JE@4xCTEaMmDCg}<Z<m74(1_rAP3=-Tc6tNK5Iw%(l+S<{}*%Kz|F$C)h4gMM+{{b8G9Vid=1p)an0q5`i^29R{1wISz1ELiy_3GXD-|G49*d_)2_8AYy$n@U/;/v#FDKq!V4)y-P2f-06O9Aln`#ak!6(9`#LjVX40o^7i3Di<<*8J`j{^TG0{Qu_b%LUFD1QZU_4l=QqC*<ky0DtpY2;_bPAQ0h1tRVIcKLXCiaO3$a/|ZVC>honM0p&UW%q8u{(g>)d3c;(m-{(8m2IB$B5FoBCIZgZU>H4d8IN$Uk=BQ/p{rwaABn${56AjGg|M|xJ)YJ&#&DiDbR^7|f34HMf8cUh{5mVFurU=xpy&nL==p<qs3MvN7HW0G<-chFF|HlaXP#fpv`55Zh+ye((^%uqBzQyVL>twN965J0C-ZDw`Qz_3)9uWuG@a-!S@8}~P{rfr4E+_{3q`&+q93Sx268`Jv+WsIjIK1gL28-wf5+O1U=A>osDi*-iQ5zNg-RwsZK/#M(&H3;5J^l6X9o7NuJMn>nBnb%k@)_pq{AB3*-s0ot1o{}Y4eST!5a|Qu;{sYx`wa2S_yq#t{@3{U)$z#I87nX&1t6Ru+pGft/t$=Zd(N)}u@vtG3=*8%#l0ZXtp@r0BhS1f3^Cje/=z(FV(rzH>94SIm%zj>;ItZoFirW11>K3vfAj@1$JFRNy%HVZxD4U#9QdK#tv9&%H*5X=+R^OsMGy8+;3Gd*/K-Znm$uv82@6U9HB0*/5U(iwHa!p(pPkYX-{T(R>`!cr*aR8f{AUOdLiYF67v>wV*8TO`xWxb<Isot%U}_`*bmxlj6rJ;X92WTR9MV(uFAFR%6&!&c)WsiA$RWoC65AB`5*qpe9VhRk;MaFL87S+~$G<bK{4MhQFzgsd)4xNn!Py1z#N_hdD-Hy|&$|E{@Z;pd03`GrIL/#Or32kBNfz>=D&iR-xdjm9>BD(C4DAh0@%aM3N#f^qQ{*Kv69(tP&ffv_GWyH=+Sjns2jS@r|0XsS;XP7V8Zrkr<;R(Kzy1*wFb^vn=(tEW_tW>D909!Z5g6DSGT!oK/l=m<@A(HX(CpqPq!(CB9V#oU*Xr<~Hv!GK2lxvJM9}*3/oA`q/sxsh6ZZ>b8wNDwwh1Z+CCuP15D^agD!&L7*YphgBgp&;+5gld9<Yw|#M2rBuJ22yk#4HtyUQ{x2IKb_BJx4*yd(BZB0)d}DKq=L(wQ47F&7EP(epKd{2Ck*{q*D<O%mHG/|cim2Gl*(`5YQLMC=O4=Id_=5h2w0+VStnHRL7W6!3u%1PuTjLlf}Vx(!ST%+dw/-s}MtL`xww3a|hW3/5&m2*dhHE8W_wB^)gK$/$`+HvcgBFzFi+923R+^$YyoGYA/h_Xyh#=katss<yr&$<MJ4{P)Y//qN~F1@G>HQ62p0-Av=U(%T0M%F*}!|NIjTB-/KD+wTbm1r&h|0_hPN1`HS2_1+d64DYx01vSVx+2!@t&eq}s<i=lfNhb9(I3V*g6df>~{^~3y+VRruSN#|B@lMwP@G0T/3@a5<Ln-1U"
"5wA8E9SjQm_w50^<@i`DAtN*C0s0wO&C4XrA@B9m%/F#c;u$+JILs6k;P^fiw}{tH2F~y799-HO#P$0WtNg+(6$gGKzxp5j-U;vZ_5Fbf)!h6HE7%Ga1|kIE7rPEV;OKQA9}>dh@B}Hh2_yjUA@dRux)}uh-RSKt`|;Lu/0600_wN57E*cK-0sZMG5!@39y9gm7=D2`ZLBugo(((5lP21}b`sTkM0kFsVG2rPQ&)sPDtpD&88cG<f@&F7d*z6h)`OOE}+au}tDNW_dQU@>01P1%`;q51I%K#L-;@P2J9@7O8_|DZ7#_;&X1Lg}m@K@&c/qg2p<;F8jD;#p<(tj8p7}wQQ=f;9A|2hLJ4*3k(v/*r0=rewNzT590H{Lo0>FBUA&iC2Q3jr+(>cVA4$>@d)!`JZo/L_>v5(UxaJNusZ6afSA7VZw}/pG9-ANMEs(+d#v7C##Z=(urm-`ErW>yfuM)8Q9F4H7Q<KKU^Z{O;hn3q$}iOJ)QW_t#>pBjo;j*gn>l`tsg0K@&#kKQrSQ7#&0JH18cj2e~Ok)jsnUEd~cN-^}y&K7Tnk2qO#p5Z4Cz>$#9p+s^^m5x)IEB-Zc)77Z`H1~3Z_4(VYXq&MX>`UkKc<MnoyBK7y`*Jc73O4nz$=EEF4%940kC-dUo^5y>S_5b@T!vGuc0q7X^5C;S2AFVD1@C^c30tW/*{DBVb^&;BkCLrJ{-s;%gO!3;nxcxoR{TwI=A;^jv4guEoD-oLG-qqp)DEY7A-naSd009XQ|DO8#7{k=UENQp}*4Paw$@37`2Kn3X9r&mYR|V@R9|Z~xRQ&|Z{uB80^8Ay^<T0OS8V)S;1rpj19Q/HP`vvUG&e94CJpU`;{(trxEF/!G`tD0Q*&+|e@DK=)&^Fk#8b03XQ@ixv&nM{&<E%+CHZ}UZ9rXYc4+Hh%D+RBhyYdk0_RRwHzz`0|M/HOnRVz^1N^Zdn7$O(-2;i&5GG6aN1_W8r@L++p2M+MyL1^y+@&^3)#oDUjE9UI$;Shr=/RqAtB@;5rw7N6P^(4~YF*phc6!{nO9LwztD$p7B{3YuZKKI$l4aN1m<>luxA/Z=2`l$lk&`BLp&iloS1P%QK8|^d*t`qC-G`j2^{Q)-j)lbL{H~RtX<kFl#BiBCv2(KZT>/NqI;;/Q%+$KNa_2c=+uI$b)&fX`x<+^beFZlZxCHuog2Mq!WtUAU!912(W_YWkM2>xJ95-O;e+_DPeGSu2Z@9g=6A^!r=Cm6uSJ|yGhm<*T8fe0Gi0udeG!c!3U9H8as<EPYd-5>Pm*BfCI6%N-x@rp|2{}jnG{7xO_T>I5O`0KnUG!P#rO(-eW5FFn<*5ZLE7z+E|F2v9eIV12H^&PAt{~kWjBssI}+x6`B3C{rJ3g_Do_y0ErA`A<$9TEN>6&uPA1Joz*P29}>Ph}h7P7E{M)F(9ePzLn|D*|m3{^QrZ1~~B#$mqBL3``Z{vl{HN4E+B5;s>TPEYGz2=g8!J@np/iF{d3<_s<fq!B8IJO4DbmCq2Z~0Zo<R;mXbK<Lq)_8mHA*3z@bi=iij)^$Lp4^3JOB>IfbgNeAUldFsmi!_xvTzSflY2QBpW1@s&lV%qHD3c%YKEW*mLpd&KnI|v19BH$#Z=)X20qUB0~<m+RxDGRz#FwwH|5o8h6E#dLu`^^aq;M<B%<H;Q8(f|rjat`wS-}KuV7}K{x6u1`u0nC9k*J9x*vi&AS1;&|c6#^p@`0_n3$`dl-1mn2t^U}-AC-)(u=hj9|0^_UNzlQk$D(w#0xCj4i)5GroRuSvz>ce;aqx9MH1=oN&4-eNNBH#(~3I*QhLFz0O{vz;&)9~!}+bIU+E$k@;0{_}L5C`Vr%q9l}<qRxS7t/6_+}H&&MlZEI2hv*^Jrw5!DLT$i^ZE_rItm3rw%0J@Ez%~sF$DSNO!pNa)qNlO@_`t*<IP!)HPkH{u+%Hp&JW2YPwOf{B;A`nH5~<rl20Q~|NZ#J$M(JFE*R*`n^D(8^zcsLI2nH<Lpa+>"
"6Azsh_Xl^fWXinx%pD;;;0r`QLI5W8JHzMh6aYCAy2bkUu0s=d2FU+7E&>YK9r&=B)YJU@)UzJ+5521-GVt|O{4*E=>Bx_A8|=`q(mDeB3JFH~Kj^COC;vcE*6UK%ni@9~($>iL=*|382q#hx+w9Ef75c/c@x=nB=*&>rBJ-nB2hX`Q6DP^/0Sx%<+X)3yA>5|y2gum;EGgM6/lMvk*10J610gpTEae$kGz}KH=MH^!%oQi<Brgf&@g>@v/`IOT8s`-eqzn}uDHhB5>/d&&L)X{`NhlBOOXQ&ou5#!WA/RrD5KT1<qykd+ksjLh!3YE#<MmOB!xHQOHWITz#4ytRLj5WJ)Ak|1&<;55%em72M-3C+1=7Sx5$XcR$o;wDTk9X#H2U+ujp*C!UCKN8H!C>MjOh*j6#n4<H26KrC4ukJ6#M|oq0>Fjo|z^D8WH3!j>DNgp<1BrGZoAg<;n1u*{=rsLCGNlD-k=oCK>>BH8m8s^bif@)+yis9u5BVs15b/qU`>W_2j+xHx|>=#>mnf/Q81rMiXcGo#/9b+b9ZT=)GJe&*{bnT/S}9>-$ABRrU@c*6bb#(dZ1GAWPfzC;*r~*d-!<@IK%i58n(c-e4~J;`NC}Y#=PI`QN)AJxKUUE@3L=N)O-^F((<$_5$$a48!9N(bp/t4qpT`B1j9+q^0~ujs`-+3+apA|7h^QD)/`$BO@I=_6Xht*(K+lvoX`^%nktn=<NWC@+LzDBj*|S/2|350HXlzIXMm=MhofUOZ`Is4gcyh13oAW-rG_8_u=uYe^d6;0c@8%^&jC3%;tDA2;>yY=huxo1+)67{psZMJ=C*KJm9CaA4A*^9OWG=8OK7c5Ax&p*CYS%{nQ*6>cM&~z53$f;O1KZ^7Ilt03baS2=jvs4bcGtCKmna!by@f2ND(t0QdI+K9m^_/>OIrE@j#30QS%YLJ%XH$-%w(KkfSB9R4dHui{-T$Pfow/M5EP75fMNF6/Q^_9X@_P9)AtHOZmsy!QPj{_qVG78wWCKW6d;`4te*0~s(v69iy^D9``(;VHdQ>6V=r)vwJv1*!Gd;Kwve_RKZE7CQ=nEg2*E@F@59#1MX~^+@C@2lfl&/i*bV2D;kC3>VD&5%|aD+T/r{R)44p=meBf@Y~@a*5V);D(f8&vr^96EEy%t^(r9j!3;N^@(1bU2p03iGBC#J5ZxTO/TUE<Av`4/-q1E46z`Vwc^my1y-DOXCnqJR`Svp-J}v~e|0Ly06w(YoFAgy5`J&dn<Vdn5)By8z0_{2F`Pp9(F3%eVCfnjI<wxy/3(zb9EJ6Gh-2T)F7e-+DQZ5E66aE4p>D69WDI(YELY>dO;mt1)DMR4l@a!eD2@bYV<-C_`48-Eq${Vf-<*ScxA|UDg+v+0e*Tn3)O8goD+295N4d=A-=-kRq9OEAf4gCk_=I=j_`u^~j^%y!h79xK@8VU#t@B{&`<92mu0p>TG`Xm;zC>6N;01xZ{^8p7I`Rma~6PLCl5zRLX)dle*-&oh~+5Hm&@B-yM2yyN<%daHVyd^3&3Fom8qypmR9kB!5<ltdDJ=0iB<DRlP=dqG0+%^wBz{B4EJ6rr44dCqZpZOaD5iaHkO8LI}D)s~/`UWQGAKBLc`es;b)(C/$1jr)R`{MTQ7A4=7+Y25Cj2QH|4g}aF9||qW#!4hH;17ddCG/xa3;~VQDlpvV9s%p@<j{m|J{0B>/urVX@F5-`9u<GkD/(7&^bQ2!^d;Qs9s%_%!s^x(`|1lE2PY8!3Gvwi-0M5$4)wU{0Xxqa)BQ94D<^yh0Oq^+1^4mI4e;HXCHqOm3K`i4@-q$-CHoTNFa74%;M{dI1mS-J0NMN&4*n_N<Jx#D/|u%J9QXRx{<_Nz%qTqr@dNe&^XoI)4F1L=@9@t-IpX=8)ZHRwP3Qv{-V&)ZBR78%``6R}E-vv{4/4J@4Dne6|I>q>E+PBkGVjgzrs>>!#H_fo)aL{Q7z)+7El<$n;-y+B3LDoXZs}O{@dy$E;/g1yRLub-"
"Jy|mT@!}-$Kod+b=/o6^_VWq|(-7zP<SWaE_$(f7BP#*q7{=Yk*AVjzEIR4wyY46XI4aItb0l8$zaGyL1<sBk/}XOJ!RzBt<H<8i0u|aB7tuM{Klc|PDfIgn(&Gy33J)pXJM9Vx9}^n;+&T;L<LbEytmV|>76vK++~zFa<>(Jc1ElXTN@KM99U9*5%iVAcsr2s~1GC!R2;u(s)1@R-Uyai8-zoJ&5)<5g#athwxGo+y+q<^Y{#rEW+bqrGIW@ZqA}kEN&41Yq4>X+kAM6hk)+iIvHyev17`7qY(jC_$<I0{RECJ~19Tp|^{7ohpEF<yI<H=+D8c+7=R^#~K(KrnA</z`7JPYdp`Oe`MBHIbP8-Fa{^xxRD*5lm)06^FJFb5DB*z`8v0LT^18u#$==AK1r{|i+49O&Tk20kD%=FFcf3fdp$=F@mUFVx)a1s>v@<<s$W@)/2oBrE~;8E5k@7bXDL@X*c<1<q&p3F^N<Z%hRDCx6uM0Pr<<;O2^6`^5%Zrvgk(%>rL~IRORnkp|K+_Yed4*zg;+=lMr*-yg~x5ikP;4MpVcyVm0=2}Z$({tr/}570Z@2ovla{tDyS4yz{c^*S#&p8DiS`VbbH!xHl7J0_{1WeCee6Ei-n`nJn5P2yM94xkS8v>kKx@&5@XG8RT(-{Z~}D+fJ|vZfBgbRk6wzW)/%3Qr^5A<3yQg$x1b_8aN*JLyjx3FaL(@Kezn3g/s>0}vShGy$0H@ALis;RvvE=L2k3E%2{$<m`Qj6zb=90tSHv/osW(OcA{!=mthR*69hL>=iW*<=iA;VnHY/6BtGkJqpt&JzL%l>DC*N!`uVI807w13H2`w`1SGW=h9~@CCK*47ZlYH6zHZ2`sD!J;=B7|BS-uBF8lP_Ca=1V@AMhl69>_/5){z!)e|)t;^S^(10E9c3=Nb(8PWal^!O;V<@R((^&%JS0vz`b2<(Rq)eY$j1{wAQ4J8NtBrzol0QVXZ2k/OOCM4YY7B&6|>Ah)M86^_LDhCo1<oS#`4E7x1;rv5_`u_R~`7sqL@fG|84EiJs5D4%5_w^IX-U{IA<7IC~@a/DU`bh!O)ei/p(Hs/6^wi%e%<J0!1r0DH0{HCB1<~Ne;QMt>A_DgJ9_6DG0v56=)(9o)5ccLG7yU39HX!cpnHLE9%nU~G7t{^m+vNl#GN}~ZDhb)k9QvT-;>9#yu-@L{4&E~46Cxc#o94^>=;KUq{22FN`3^G0EnT#m$OKUe;_ie;4odtJCOPCE0q7;0OVUR60YdN0IuPlyKJ)RySb_KK79l;d_Z{uP9PbDSG8Zws%o*S;G+BQ`_WdC}4yTzS0y_N;EF42J`voZHqa5_^2SW!V8|cpTbsw8k9s#%%i3ar`;Z9IZsKV|YF8m_Cr^*-c/}<%%aQ5c!>>~&=Aylhb4I3rd+vn{*BiJ~@%;<mz;ucFQP}Hd&B~=T)HKz0d_xS<IIRXd~{WmvP3+ckZ<tcr6)D#d8UH`-<9QhRE_Zgq-76/UwwlO7F%Gb^V2J3+cD-t*_8}&6Pq6N40G(qMN`Puo!DkI|F`Z;=jKpFhx94t94Wwz8{$O{qvt@#}8Bo^o9%Of$t/^5fFJ4hh4;`h65/pH0)7}oju^!(zeIq>><InA/Y+Tub24dVJJ4J8i2JQof|Aqe~{MGfe;mjpK@lO6H&Cc~*9Co&TJS4;T`(-p}(@c;JS^%VIh9^vd1|6kDzvHU9{6PgPY/`@Q*BtpkK`qYWy5eG6m=+01e_ty0F8Vv(u*(yfD3>;O}vmz@XOZ1n-8Wt_;PxG|}!ynrb2^0R<&d=Vt/0E%`FzO#ZDCQT&GQqwg(aZM|7~JtTHakfv1M0yD6jA+K#RM+Z+$Rau+vxN-P~ZwE82JMX;UQ@`Jy`{N0M!Hi@ZHJaGT-~~OU{qw3WzZ{xh4Sa>F/-gDoaEkf6V~k8V%;y_c9$J`TZXl6|;|c4Flck1ufw0^yugW0QkFBn8+R(j;vP!nKa1;(&G0t80zQo>ZEIc`0*9uQ9bw)6a7E0"
"<>%kX1|Rw`9Sj8aRtN{ZmDeaU#NYYt7eMqs<@vc&`^XB|4YT+7A^`L)5&b{Q;E`esFF^T1-Y75`)HnA>7Cz-m2HKhK`!NSN)Fa{c>L__~xbZ=UA-<z=9fJ(NMm/Ou7np45mAE53a5^Rv3>o(wA6)9Z8tkgX_xld@Kno4@LiOM30rWNW0EhnqKpomG`ts)^AKifv;__Kf=lEMH3>%6<%liNLS=`DXMr7|NDg=y=Br_5{6B_BK^Bf`jEcHo2H|I9{$KUhv$R9t`%j*/)_0y%sKnnWpCpZlM4;o(SVf6j^U-QwR#P2vW0tN3EH5Lh-r7Z/1`tk{&OcOuV53VBb@*`rR{N)1F;w@f7UpW^ST;ItZ5Be7A1N+$}#_!-q2MgUAao^zzBO6@j7q<kf^fasMu1)J1umd6W!wDi`Qol{y&b%DR8cIdV2I<1M$MgDu=)Vqw<GZ~){6*t22WiyiIyfvi=^!z9+2Q%$8rARK3_;7d_of}px$q>C(YMe05G>|mvL)^i5<pAeKGxJ{A^/4}-B`NU`>l#j@kQ1^^#DBX670J&>d8t18NABw_&MPQ0@&~+KNivTJS+vuA>E}t#rhc3(KFH!7OgbgZT6TFAMo-!w|V&Q=q`MLE;Ie_-O~)L7``g{me%3nyaZ722@I`A{3`BqXBjp9t`i6@<F%Ute@F<b_0c2*p#~M_)EO`B3JU<H!mS7*@(m0A000=L^xfv`$lyc7K/YsD@Yw;3qCyb^M)%`H-RUqL3M<IV3g/BFATYt=3`7D>8QT5^`4kPl%lHpCIw3mJ7WLNp&=sxs|Ln9n=;}N`_Q~`C;}B_R)&B4a{{HRX82|Gm4IVYB-w}cI1P10F1~vg97s40(;o_2GANd44#h&rN_{ggZ@!CP{9Qq0BCR0Zyu_^Ug3b!3>{{E<&@#%r)s7d-UM(xGkxZ&$l@IOoN1P-PP{0!F*)92I(+5|h>v@-PU009mC)cg;V4$=Dr;FW0mQW(TOG1emHxcu%V(^m65KFhWP>/rae9|o-;9`kkLG+*<;HTJ{G>Dq&11@0gW(X!GG3<Ier0<wBO;VC=sVpJE#!}{nOJO>J*HYFz/%HTW#UiA>O^F2@wkLNWg^S~xd>gN}6E9Tk@^RgNfEG^&u1JeH>7%$_{8t}aJ@hASS^++ZY7!nlzf$iql%>Aei{~+4K1{T/PD%||G{Wsmz{^&&d)EN{6(Ma|n7LOPn@B$(V;;b_}AqhwS)*bf^O8zg*<O(KC#4%jsEa(pU^c4F2;oy8~)*1}(4c;V{+@|9Q<H2GmUt{;f(GdUo2<=6|68Ikd6Cl_I`4GGB_TCc=z|0B-92n~E{M#4>0SE~d=PA@$59IIvI34ue0N~{%{NDTz2Jiax2/v4456=(G`pEPl>f<&d-oE1P(j&h+&;g(REe7cUzXLC~{Py0$7VqZ03Rdj@>+p$R3xNRhHu>JQFLLKF;PG{3JN)GcCG#uq/{w*J/LIP=2o~huFR=Q`2=MGK7%1Q3)He$b6cfi!`hnqE`rhZ7$@lWy5#|#l@ZGWmFb(rX(+Dg0!R/0=/xacixl-&e;p*Iy8VJen1qk`&m8u2S@anQy^#1SE77)-f<HCMH@<FBU|Gf/xANsQTHq*DpEE>n1_$JeS>cvP#<k+%f2um0r%)0aU*y#cL%~<oZ6Abv{V%PWTDgdkb1r-hhvAru0+S/CL@7EdJ^WweYOBGY^=^!s%7#R`REeYbZ6(&L|FfKAF2goJR-uc-LQRDB{_cQ$y^w{t35)c9&+w~3d3o`*BM(QUR2R8{76&B7X{|@*9F7)Lc6&(NZvJ5To+6gEcSquu)<RZ0w/X#4p1_=!T;{i-@E$R5&=JS$85K%tD66B@#I3^H62$lo@@c{AXA;^kL1wa5(@&MQ1+7#O0<eob^|Nr+H;;b`r6881}BirS{5GvLTKpp%9*6SJ>{_-9T@(}UxA}i(</RGxn_V@4V2l^%R;>|05;R0n1_un882^{T6`2G48<@lK^_B|E({l+~^I0^dU5jGU*Bnb-lfeQJ!"
"=@WM}3<jbLx#9U0(aHoC_WC2$H|h4*9NX^z<I09a</{j|8s7{Q>KnUb+Yspc{uvMj&hRPZ{3o^`J~kNJ1T8E37{Z;iqyHoC;J}`QC9Lv+CIqzc2g~X/5A{F|w/muYt@Z8GQ1t=1@yALQLkGoRH!JD2<TkJ`P|f_v-wH6${vrnQ=-+oS@-YSgDg7xW7T^36(A^/@0nzi>3(F>p7vA$Y@g@)/FXHh{{wX#Y3iHY7xa}JGxhS&^4/IKH-y{Y/7>08z`qzgW0)$Q5Dkd%gE<=Au/r8GbTiN=M-r7JZ^nuPGCCoDk%P{Fb9VR~UKtA8)L&h628wE%C78zFO3-q%r7_ZLEF#!MB)cgzt)aumR$;zQ5B<qsU<@KMY&#4n7DhA6l_0ifK1_u2CM(ooNJ=bnHBE#(ZOFG/Q8xsux/Wh&+/3y~61@}U#*Z=p;brA>Z*c;}v@x|*K/uM/<I@b/lxJn5K3@_zP_Xs4f<I7Jp@h6-N*+j-4A3gkm_eBUiF8RnqGt3d_3O5SU-Nm)x{MXqBJ1)lk-tghb<s@}Q5K#&j7%CseDKg{(5zyr83<zuszwssGBSaM!==c$Jm*7(OJ1XD{)&)M=_OVSd8!9E}DhnOp{^B|r+8W/7{^}Pw6y^8>_wG3p7X3UH8Br1T`w9Hq1>2D(=O<0>$NTrt3nK&wLF&^S{wzmX{SEInMj!bIhZ_Y02=kFv>++@yOWeK|*6AiP6l52)%pBSgAlUIPG7Tcs@((QS#TBej9X09(uN^hiuJ5k~4lwW6-tSY&=<z=D-|Z;B92YC{IXm/&+`=2u9kN2<H3&1<D#`oD`m9pMF%;I_R{XIW)C12pI`R@380-25_(mUN9hn8l6)^4es3/uM|Jg$JA^$Q0e`WY>%IRY)J>8K7wYVJ-;iKJKyxHLV{L2yZ=-+`k!szoR{nHSf6-LDH+VLzt=H75y4`B8}H~|=2_M9@f$0q9M+vh9#49m|I>dsms+Zw{-Aod9{S1J434EYKk/Pxs86cqgS#pePg^$07u<FKDFLI~*)`|jGw9P#@X_1f1L=rdGfH}n8P3D&5At|jda{R8zGA}bI667UT^@H<554Iwu%0X;gc2p|6A{N>`<@5=qt_Tm}~_vg9!;oF-vD)IjH9pV<d+VBJ8-Wui*7a0NkA_xNN|KZRc58xTm>C$O<{{/yIFCG&LCF<ag_5djU`0G6o#Ul(F)Eoom@d4on*aH6A=lOkC^%M)<{O~jB3jhqyA>pz$6XGAQ1LW2#74Zom6XFT}1PlBN{@@EF>19YR`}E535-cD06$88i_x;(z_ZU3#3;D>{=^w`/3(+RFA-wVx4f6{;sQKdv+2r5n5S!FoA0_;w&F5NClaIwBEDuTZF8Mz&Mkm+c*6+U`F$vd+j!)$gQjiqm-YD_1Mi=+n!5>23-5BBSE+)&#`qM3;<CuhZ^tZ$)`vmyo4cqZE<OW>t|9U1QE6W73rT^_0BepnlCl3+k;$)8j3M2LW6cOVl0-UzfFqk71uj~~XE7;oE9SQx*MF;`n9MMS#I6>Ok)7H8&FCFal2;Qmx8Mo5*9s$rjDLvI41qBBDP0jlx/WPz4_7)NID$wvE%oOAy*5(%O5b`7i_dOTbEb0c+1z$P!xDf!>74YrB*dgsA1>3_t(_Z8P5=idLAK`%m-0;p6{_y`5D(4(MP7omzwk!iT@yrnU6|t4`p~_h*FDummB~vlsJUpT)7uq~MDrUq0H=K|cn%Ptx^4%o&|MIQp&ko}BA>|7H2G1Sf1t8}_4i@MHk_7ed^(_qv#`jPj3jCx78WX`0Bp3$p-qGF@0PqEK5(^pZDGu`U)%hjr^Eu}Cs1qv(;I3y!QtcT2BOKdSAXd-UJN)~9$LJN$61vmm%|F-nGY=r#nf(;!|Mofn^7Q8g+0XL<DgOjB;32LRC=FZb>byIg4E@L;%T4bZvg;i59~0s1;*n!(81WMW0s$fBzTopFCkp200{|`fz76jB>eDbSrso|2A>Y!>FYY5xSNID5=MHCu5bN6b^w8S%BOa)!/iKId"
"FzYSc!vf9;KmiWz75Qx-8B`$n4FwML/u/DO>gQoq<`k1N8VLyp&>=aR8|c#91Aj{qybKfsE#Umi%G~>_;2$(s_Z-j!6i^*q3eNf#HVEn5`2i*985^-G<Lr>n$DT^^0=3xmIQHHtt;2#y>)&k$-RIieF#6~N@50gj*&X``Io>nwnj6eA81(rB=fRj}6#DDg^9LjKQYF~*Hs{;&5e)>85W36s/Reel%iMwQm(=scF%0SL*}CA+GWrA~x#9ZX6WOKxEEp*MtRLF^{3$f~>e{A@D9{>pEF;6-<HnFX8s!D%Fcn|So9){6F%&i7R^|^8WKS1j9Xbl<H5TP4)3=GU;;|<&xH$O<Qr_y$>=Ndt*1qW;>*ypX15(Br|K7Y)OJKar{TKc1q0DF)9_SO%NA=GC>dnAH(#C%d^8oY3ClB8EzE90y^%zCr2Mi}QTTWoqrvt@;-XY!({*TH6ExiQeq~M{>87A^zy8j~V7u&8|57o6n9=m{A93nmN_3*0!4!R)X3kD$zA}<f21N{O672ekP{5Cnm`sjiD=-6^r0Q%9}/onja7bxrIu=D^G>*;6!=P_z({_Wx9Gb0KKyz2T0;=@d6(F-/m2L$l>2kh-C2K@@@0R%lc@ix0S*38Kc`26wk{r1ik6&VZ@I^yOB1ltlW$NBp6>l(5i5$D_!Iu`H@/~gIt(f;)5A2A*Q2lMI9S/#y%8xqN`3Of`B=kL^d{M_2h)fc@A1MMEX@fR<iv4Pq~7zFd;@Acx@-1boWdill>=/^{CDJatZ8vDUBFzWdf0|E9cAn`OG5DxSHY$5%@F(%Re6DXcG=*5gY{u;pFDe@lb*BB7a*a1laQdzbu6Bi6T=9+/^{~q%c4*T=S93d>%&^a8`&JD~!$Ikg75%cT=/3fm@EBV9bJHrAf>c((!(f{zN0OJeG8~^g>fnMOzrS|@-5m5$0CB@Af-9G&U)BF+R<N{f2aUk#y$_Fch$Q}6r;j3=~%igK*Q91i1tQZ45l+fY{1@<b37yq^L0!+vNzaHHm&yDj>+d}PH!y}=D^CJe&Laga4#P#4(MY12j3C#kiHY(jFXe1yO#MKwb)*QAOoVqG19MSRockLG`Cg~0v4Ho$j^62OG>_}H>(;BA06vxW!2i65T83Hr8@-p(}>BUcl<Oy9}_{b*9+TgAi0<WXr^w$~sE)gaG(GwU4>%nqI5dQlP`sx1v1/-xf0/BN/9tjcR5gz^!SQ*wIEFTzu>(+@|-SGa@@BKfT`z!DfDi7caBK_8*>cf/YyXO87DA>KZ>FBsj`3$!cBJe5@HW<~@/0E(60xAUy=>%(N#Lyh}{~-nu754P@rn43x4hr4#IvNZ$DF+25{1fdTC9)9k{ooGq3i039$=H`BI3E7kydt~w^ECL_&Jnxi2O;FH/vLET+32>-)f5BY`J~VK/^8ju7v3k;<j;uh/0p51I1|*`8^Y};*4F{8_Xf%+**ym|)&wof4h#zG=E40p3bFPl7wcBTHX9@Yy8apgJJ#>8{MtL&v@}T##uN>uW-C$Z/O7u188jMv7iI$>0-R)J/w2G(BOtv7wc0!t%LXDKY6;(z-Ym)E7Vf{%$tds^5kBDChPu)aN%Z6%_35FQwL@OI5K~Q4ZrczYQ2Dn_TiW+jx5YId{~->fGIYKtzBms6/4ly7BxFL!f;i/`tl1O_GSUA=D=g+4+1l;G8Tc9A0vr9>/=Pa}PxtmkoGjtQ6b2Cc5&-N4{n*6XAPV<<EjH!y9v0/ju^!^k1V04zK_cg_&NC|dD(CPBDELt83mPXa6W1rp><R%!</I3n&k6VUECloq5&Bfc_YD/K`4}DN1O(J3(-#Oa{`Ee}(ZLt#DMHu(^cW}szzzT+5a#yc6Wz@+V/=44BFoeb3M;7aG7l}@9S/kC`sybU;l^`*`Q9Z48S=-r{2d$s><a=81p#s+|JWA9G!dpB+2Z{(&qKcY(I^Wc_4d{RN-fIHo-hLttuW*)N)-;a#3vWh^6J>~!_piF/Ti/~*+LWpA-E#s/^O}-4+#Y8#s@(%9||Yr"
"DhC_$0_e-$`}X-7=cb}V(Dk6z=(;IR7O5l7CL~wz6BipnuDBBV7uM/U-7oD5C9<op1pOB7J3|/u!2Q|+4}l*txC;W_JmNn1;OL)3yeJGSEeqzW7&SBZJLTj;{cQWv<se{g5CKB9>y2cg2jTJO/pEQ(HZa/V<^p&{!YcL#{4NdY@+JWh^S9OU+xYkC3hoWw94qkKopMa-f7/IB_zn^`2m`~|EEVzq&lDyiCHu4{(aIFTLi|Yx_W%m&>OZq4EC4Rv))xptIH3!}{3;2%52yy@MJ@0n-}2o*=D;W>6BHmFu+SI+@EzjLMLD$g#~sk|CAK*+;O5P3*ykh@=G<O2>+p;b+0NnS81<zP+B@&z;H91i-0bQRHTcXGlF`5gL`(z9=r)T8t(D10;^Ls59_|qh=e|-86#Z1)7W)eXW`F)UAj7)Nw&V3B)lN0*IbJpx;p1H$>$ZkV&(^2={r3aVEbr7ac)acvNhTiY+ZXU6^TO^F=s1^Bye$0O/X|<AAWrcdFA46Twt)*CBK_X)I63z@HRK5P|G*^s4kP^/@B3~T^Ktg*;=~|9>&cb_6RJDM8kO9#7WFv9-{bl!7V9GB4;6hupXe6)k%-Y1ARF2G|Mt#IHq0A1*y7-8C^GOY=CUMX93>=z;`&b/vPw>y^eh%W+y*ui@b9eT!9EQcN9!*41r-VxVBGoZGrS4z<KSFu`4-Rb9QxwW2-XAjIN;a1=q7ms=j>$k/2YT94fWs/<<$jPFys##-~R|y5(5|mD/^$WBqjdZRMyir@hRZJ6aP/$_rplm9u9xcA@45#FZn+S>*&gf`vm_R-3B!F=^{^X1R@=pAN&gYG!X^-<<;aw;pt#F73BTT2mfC43qu_96Y3Z33ZBH};rw-O$Kbp`{0IgC2^abB>)Vb&4|xy^5WX82|K|w~>BlHI3eOWb<o/(wA{QF/88_n#9wiI7_yzm_;0IAM0tprx^*9owQ!>}}-xM41>imXd{sS}*Oe6UE*nu$yD=dZ6/UD}`0`5H(!|whT59$8iFVs<f=+jOn8PVMe4H^JQ/;W$K1=XlJ^fxIn!wpW$1oBk~;x<r16V~za/_cb{{#OAR*~UJL<nl^b;rf|kLgg/{#w_CI4I&5lGp;Ga58(Xmq~QX~6*Jxj)6U})4eksk=@h9p=-!BU9oyKm^afEOE&c`;%e=C^82k~U7!(Q5{OSK1;}DBA1#1%CG1op9!39;<+92Zq8Z8~u&-$V2&+*~9yA(G#BLB<VBpUW2<h/x+03a1OBnKAFG!|vxf$iM{5G4=0^EDLN=kIbW2ih_h=@MsN))Gw92=wp$^Dc(uAq>{FOhYd4`49<@A-z5oF!ZnN1o_=%-xC26LntmS>Eeiu8}ZQbGx!bh*e2^)H97SLG4TN6H80oMsosk*HpsXBDwQ223I)*g=g(0u/bd3#4&fPD(c|Os(*`aaA2Bo!&d^rd04dre_z;@2=N4V07z7{C=P/`(xBK1|%rOQ8^3p=X8yE`y$0q#w/{^bL{TclL9xN{BND2}1LhToS>JCLf{0`~g_w)2W9}C(680aMH;t7y2J^9%EFctr()%x<t3=MMs(bg0l747W)_qX<y`5P<O<*1KU()%FIM%gj;O-RV<*8=FP{}i<PCkotC<-lhR@Cg+40|4&#5CPf}5hC8~NBRUU$k{CA2esP^81*vz0Ur4h>PAo#<NR+@tPMlR>H$w2ARh1OApsu7FQo(zM$*~+$R*nv<-Uh5HX+UpF!N&>_|pQ|+P@s*sL;3*T;QSX9o`xY!^gxeAokGaxY0>tD@fq-9nk@ONxu;D+AR-(Bog`-J@DEv;Kh26P%ZrX/n>IAGuH>K6kqFJ5HsIe>WbxF$;`Jm@$%vW4in%68qyQJ`;yB/_4<vFNdy4m;k|!R^W(uO2s9q|(%;j<^5zJs_2#wtJm@e2`~B+k7veL#&cP<mJNoGR*B%PU>Co=E=D#vTAlTFZ4Dt2{<rOzB2;`^WE9gxc{T>C^*6_9}6$m5-#_16D*p}@Z!{g}L#ApEhKmi2/BPiP2"
">eO6#0Rjr`/vwN35kU_H`~}GsBTOg/f8w+=4F&Pn0nQl>{TtjU1@;QmMLg^*/N|`A`wHO$!R7P;Fh}$o9s>KwH}L1wKNsxUHu%3wF((IX/PmsJ7A_I&1H+FmAU_xY8Rr&)pB(109vt%YU_%8A#oo_I9Jsvg+6W/g@BR3-!2udO59s(H){rUJ=i0*><*QYpV%6Cz;v<de3jWFxJR/i5>k(C6-zW{)#tukQG5/>m2jc>t6M@c39RCgHJAv|x_AKqf)H}*ULI3c~CEE!gH0I_R1r!_h=J/m}|2X^Ls`2P5{mR)U{r}M-=L><-0_ivCRPzTE=kS|KLh>1;#R<u^>kDUG`!@U3zT3|(fzQ=uuF)zA0sQ&q(9zaX6ZQfQ;U|i02kiF;0}$/|#uVrPKHv5L+6YqH)V<}yLp2&7EL~Y8<L|H&%G2*f/tYM)<kVDx99!GI^#e2(uLaBF{rmgw*dAC6KLE2rH6s@pz5w(I3M#qf>(gu>xVQrR0^ptDBM/QRC<Boem/dViLL3X@&7$W2qdC401~o4r97r>xDUH-/R`&!Z/LPjiu-hiCCoBxHPy`ab4lU08jn-i(3<e3LHtVj;3ML^X$mbaE<A|w~`2xH7<>4G7%Er{SSG1VO@V4+F+E!B;@9ORD98JUxD9|$b%jvr<2D!wa!}3ahM)(=BKTHx)`J@@U)B3Zl3JkUpq`di1/jt4}1uwQHD(|BZ!~5*yVjVv)^xXnK{1>_80rvAD^)c|;-2^xSKLpd&p4;e$6Alvw97o<$8Qsz(3I5&n5;}O`1>}h/G}|/M)C)2q3hnm@PskRh85Gzf`Xl-G4*A{--US}0`Q#Tuu0D9+/OEX6_zwu+BK8RV+0x{w@gw(v;L49|;LLq6Q&1t~sOU-|=d6h~wGm|hN;S>=-zM$eG$l~_4)_obB}3xfyxtcDLkUmL5#Ylf+wm0*Owk5m<@L)_4Gkaw68Rw-{uKw@`xMY(5>s&LNaIWY<gr$D_9FogAqE8)9P#s>1RLJ_Dme%wCV$&C1RB)~8VU_703s0nATtCH_1e<35G72zx6T~x1qia|GT<h<P$d3iI_57S2j<bmwbS*&7w^yLu+Q8e7BRXx=L~}#11uZk4-2`0KkYi/DN`Bu0qwoj`aHEmyVl|iDh3<Q`YhTM#0DJ<EpSex1qCQZ9X9zB4E2g8@BU8Y/}W>1EYAGp;r5^S%_wWa|6=va4ieK679r*MM9}TeP0#Db6G_6huR`xyP{}qt84M2u%oV`BALt{X+dA=e9TNaGFbn(q+E~5n3<&xs&lw0dJ/(Iw6Wm*$j^s8}9o^^K/2Ib7LbkxUb*Ino$KVtaRv8QUuH7Xt6fX}0Ci~a+%tIX-3Pi*|Eblxz&`td5>hN56/{FW>!c8T&>HdOE92*JI>jafT@D>}eoIzCoNzE4t-qj5K+R-5%B7p%AmhSZGXZZjgI@jzQDKbvM&jHUaEh5;v`XvRx)$`aV8~Rig>BWhjV(ay)EHS|z_&hD-BP8Y_88130HUK&ykSW{jZuJW1xc8ql$-Eo-$N/^pAI%h1*#GqM5klhT+6^;g2MZ6o9|+$Q5JUp_6$m!}lGh#x+VIK{01vSHGu{pd#Omxn=Kx<H8zl7%^$P/h2weUcFx|%-@K6o~@Xq7-4JgqX_6pHZ4H@X!{C~a>mFq4C8UM8}D%d|L4dwkM*ToCS9jO-h;02CE*ERw/0x~`E2mTf504Xcz=(<HV<KCbjxc@=g=*|5;1PR{+|J>)@wvq<Ly8-++5bgi(P!2ZY(E-*C<Gou`v(_K!LHXOx66_-o=c}Jg!qD+00Pfud-uLtSQ76$T5L4zDIt&d5/`b^I$Rh{>{#B#iDLNYW7w8eZzW^<@{R6>g^6R$xNFe&!2hIrMAk6>28Ak2q^%l;x+dBx&JKH4X4Mw@~=<W1Qe;L0p`Xv3r8woh$/P1)z0^0Wh<>&Qb9|r}_Bn3bH)J7mZ^S|w9HwXC>3_1`QMj|jM&jlCp/1abh>HL_U&Gl3%7QH12`Ru~)A^Gkp3=5>s8hS41"
"%tYhTV__WG>;c(qEeh%>*$Ndw@9i8Q8LzeQI35)H&5PF88|%LVwF5b29UJ<c`O+8e+AKxqg`f$xE;MRu6%Q6M7O>ONOWRHp78&LHLjZUV2{#Sz)12-Dt^EJT0}u4h3iTcU&KMN@0VeAY(K!b8E5j`|So`%cvkd^t83eUT<NzL8Fc8Zf@cPIh6ByZ|As5op3Iq`V<uQFv!RN#t>l=+UBm;r2TkaMD5Gw!~&=`OuI_JwQ9`Pt2_;`/n{3qxIIPCZu1xOBE6T$bs(nk^MuCNr>HP_}f<@=)^7%k`EPQVoi>>=#%2/(B_CfxQ41mb}f)Bn&GBdZV9+Wj*25XZ;#0s#Z^^%YG25Eo6aedFI`+|nlK2hPr4`^L!&DA&XA`>jW8*5T{Z@9*LsLopQOE<9a3Bs#YW86FNS+2zDG9VF@t)8fSn/sOODJpjK46+/3M+`H`t_W0foBk<e#DH7x!!w&7=/4uJWk>A7a74r!MHXbVKANC/I$>w_=9=xMS+~}6m_!h{-B;}R-DHd`ZtO5H5B_{9$It4$d/}$gD0`9Q#0jnDA*)1p/^ala-8yEi13=gpm(-svkHrDPV;Ow7n2gn-t!5Y=A29OgG&AnkFD(UUu65<Z1E-}ai^WrPX`q<Sj/|o#s^XCp0V;Ny2+UxSzsNe0<EeGL&DAh{U8uJks7d0174ap_d8`!+%;MkNuU=BJd`x9=#CKlTj%M|bwx)v)G`xUAbTow`&Zxt&Q&lQst@)qtBaTQw=I27I#_Y_wZ=J``&%M~dUwHB)u2p3Zpeibzo7#0Q/WE30~#1&E%^AklCa2HM!q!XkO(iXlGaTxs/=<gqRXcZ|HAQiV2krd4okrU|@q!hCh`4wgr5f=2^Ar*@i>iK+Rr4$er$Q1Py0Tv(>=J%ar;rWGQNfk=Glo!>&0~8GvtP`LV&lZvuixGJi=lU98kQDzE`4lA))fIafgcW5J7#2wsq!s8DRup6sm<doOC=8P({T8DXArrI`FBLBq*%PQ1j}(=_OBG2J)f4U#SQI<Ia}_)l!WAtReGzgMdKT0X0~4(k850l`TokYqW)__lKNg7/TN1nzkQ8$h%M{TRO%-kxp%V-g92LA2M}N033eU=eLj=*i=eJB7/{oLs9VJvrlj8r>f!Mh483HH`Bk}dGx#k$bRu!-}VqrH47xYZj<%UwuCFi|MA{!al^C;ra{xT<YfyB@~8qn|$Kj=)o5r6#hyw1$V^JoAZ#nuDVFz+fHJQ#lt2GP^j;^w2h_`u&U4J0i1tJ4*K5g#!P75mkUxq(yQ4;IcR#}e!vPZ0|_7atxC=VGc%(!2M;_w()E/}9VKCFkwJ1|aT8D4Hz;5H9)nQ><UKumK!@e`nwP3D4l;v)ak}(%Z-S_~`ofq%Gnj)4M;i85ID%fdcg{dU9)0xXdVj^GpH>q01ETPc/qU2LI3Tr`Fm<e(*B^UsoZ28v7rhk>lcUfxrE@K+8xTR$yZCD(esv<KLj75LC~BHu2pKQ3^&3&=05j)v*vCz<7Zl`UyW0X;kDY1I^V2Cmj(|5W(XZ6)rwUy{lFH4;e-}<0)Ctz6R&~=HP`>*6YL=5KTV(e+}~RB-QK6e+v@J<<nN%bQ|FNlA+wlfrH@75G4*KNd{LcDnvg!6dx%ZGT9&6OMM3s#PeG(VEy5|mVv^h>TUY+yk@2Y%+C<S5I6o>DJ<;{5|gYEf6PzOK0;JFBLuy$3`*ElOevjszKpQ9>)2Kk_`Sy;e_J;D;=lAV*ZnN`#pJQh-vJ>ietbnPuOY`6HPZ+(6CHJbK0XfCr=gH)oq<8M-%{i6FeO*|Wm{D4#NgB#)q(dS&LjdDCejAc;0t|XTYFF^gs1/6N7sMrJ2p=S/#S!!/868d^Z&E~RHq{Jb7<bd@!1^1zdmJuJtjog;0uc;i>;^TEcWgL(9FPr^5+VmI1;(5{4Y0lTYvl5vYXxGe^dz)*%jHj!pqp`^Y-`N1=)qdRt*mky3hOSt=KlUu8{0yb$<>(e+VKy-Qv^e7w|#>7o@|T!|d`K5HQ{-uA1u^"
"1KWY1n5jZNa!gZH/(uNyzRapTGFtbEGfvU%(ZaWxIV)DgfoG!WnD*KK-!arb%b@17e/d=o8Oizv*3GyG(7W/e/1C<e+A`2XI<fN<aX0SlpxeXS/Y)vS#IL~nFaRj@I3*9~Eg~}u@hKF4ZYV^5-Q)7(;NMs7>3Jz_+RxAuEVp9t`G5JNjIH3q;1F|O2FShU;Pj>Jt4s&cpsY+2W/8n*^R%FWf5b-R^rtrn/TNzE3#8J-{h0tV9=6QR8GrK(!SF7-NYX01s`l^<t8OoUsVE24)~X^Q^E=CdW$nr8V}F)80mRziNCgbr&&kr%@9^^p+nPYSCvhJ<wf!i@NPl;Ls`t/TA@qOvzBJp_%GJ/8#@Y<J9UAPj(bn>jG4mrEO-p~|@&xbo@&Mx{5EOqMti/sJv*Fka>F1PiI03tx6BrL8sqf~^p4Gnf=i8%Pe=cq4`|P>kY#%9qMqBIH%DL3{kKJHm@#C!x1hq87av(bc;nYnvOn)ROf7;QJ4/))Xwdu~Ox|**a7gIqg8yzwbfdJaj$JG(~{OTPJG}zwI4^#gw$/+ha@6^si+4|WhfA1mFe;/~PInw//uhz/7z1Y|1#1ZuOK<jvH&J5nj;@xW&/SD0eZ1I6T`RM4q_YUmpEipwIe=mfl$P5f4e`^ES&9oq>-pZUB#O06}Ga*8>/Y5LDO5!fzOY<5D8Ogc$qfbLj5@3nwve@nJ3gw2Ht;61ce<9LQCiFS))(y_z$>S-})C2;_e-jhF829N4/^+_E^3|fk)ye-oe=`jnxPbvbF#I>v;X1oX*A(a+90Cmv#py{bf9x=m_#}B>4@42iiHN4qfuj*Z5dHl^AP7PvB`qu-6$|;24jLl+)Yb$a+}63v+rR1;e>A%YB{oj263_on9Qdghxsw{^CV>Loe=XA@y`$mb>XEZsGrX+W3H<wc=i9_RyGi2=l-<6R6&(sy7Zc`z@_*8q^A-E@>&jmW#pvtpbu9h~yR6h_*^LQ27)gjC^gC)3<Q;pJQuaeA!6xt8&ANfeo0u2(WN0MwK!3@cw(kqD;of&`4G|LAKE&0T)cv$X0XH_@^A&06^dMNs`{04(;<4x9%lgFpc`&FBGzc&G@+~1hFMq%-^wi|iCj|-I%hBQ7-|Po43oYH/1_Pn{f0cBD^/-1}=JR;r7^W7;DSy!G=gOgrUP~0Sv6bK0#IaO>TVN^<118BdUM)pL3D%D4=GS$HC^Gs083#u$E+q)XfvMsba(}xE3dqpS>EBQ^(B0J2{rV6Co&QR)3VBKC)Z@DG*IVp4`+oxE@bB{a=wgII${_ayAs7Ga<C1&<5xIZHQUdhNX81BnMF!@bqn0f2RDZT447mH(NdM9P)!h}Ey6Oxt*nvOE2}Kk9/_(0#C=#+SB0K@_)b;JPXaFo2RyKd^/STx7#H;BnS@Re_^%0~aPJvwTEXLf=|E9UT`Z)L%49ge>A=`aK>Y6%*%ISY7zuevT3xD(D=o-gxI|M@0%IL@fe_;0dr_/v7#pDv$;o@O|y2jnGfr0)^3MbeHK;yqYB0v<=Qc@lqIx5FRiooItDmBfqh2sbme{2)qrGYQ;>;yz<{wpUAIu%hLA<wY-(zU^V8oTHa%>`RG1>m(bDk4c%^2zhcJ|xRH@_+FH|GH}t$~6rR&I<3~CMpLR>gKU!Ef@_2f${v))_<b^zTo~60SeRa;^}vM2NNO/FM-S80qz+q;;}DN66R77Ri#U70(2zV/S}<mfvy=vA{-(P`4i2nf8Ia*6^sNH)VAdDE&vcCm$wka*!#B=y9eRx1`FZJ(Elb`e|{eatiIvUL<Q9;SUrF67YW$l>e!=FNkrxByy@|~ve&ET;ITB3e*_%Hs%V+PRlh/de`qp8_H/_y!~3kjNqDYM0^dZn&){P/le&!aFfD;|b88l^8}Y{Vf29%d=R`{_#<HsbGJmT#+Q$C+H8mgn;;-^Q;f{D&=<|R8AG72-7moA6-bLLLLrc;sj)7a_12h{e%MCCnDJU!`6AKRWtAX1EPR=4UDOpY6HwYmY(&rs_q2}A{6;bCo"
"*!O<N2rjBV7*8)iffT~s98d*GLjO5kRAg$)p0V+)tbzaAEecpQ`Z0g`EkXzT*Y@yqfh6P)3<tSMUF-<uQAZK/3GUnTi31qb`8Y5u`yC4<*&g5z7Jm&8nSn#+2T39qwF>|0FA_Z_D*+tj/%_HF2d&<}f6@~m=<@j>->7ye7<J4DrSZ%1+2pp@*eUr8<@Ag*&NL!Ikjln30q4Pi*S_*Zc~@CFB_F=w#7@J^yxQ3Me=C7!&-c5BQ)eJDp9Bu7fsN3/w<2-/N@>kkMGt|=/P2(`;TezTJ_l/;F5B/nK@blW3E%qow)+C>TNER*f!>AbR$1a$&6_Rv*>/61nVO{B3GFKm2!H/_osadZAno(<*4^zjY{<^guv7is67}ot7X@D50Rw8v0fD0l;K8t@NbUSL+#PWwM/ju!fs(ld+6yJ{;|^/y%@pnJ-hUYV4%p18_`aqN#$@#}(fT}rJoOp#2i$S;cz>|+4aV-$<H|HN+sN1C-Npwe`P>NK#3%dhuHVnq)&vB9A!IYh`uRhD^UUw-LjFz#HQ^x*gX8rP>0*rdmNniP=~E11Cjlfhki#bLL*p%h/~FFu%/^g4<^)8290BU!fyNY|9UvA@<0yDiPB~auQeDvk2cN{0F%n<CV1G0#Dz@9pr6nX~Uc-Ox<C|+/$<t%x6xBT^5%aCs{>UYlWOg$wT}prTUA^_G&eiuffrC&41Un`p(i90O7b7(zA0id<fzeye_C*5y0tFc!EkG(M8_((b(Dc9~P4F5JPfsOqNonDnf%n)bf$dYqJ|zlT7zRBNy&V>jNA~Uif9a4~XOAxk+Z3J2v&Yxn3`Zm*>tjv%2e)GcYStqwzsl/~L)=U86M;J85xL#<7H-VL!7UFT^c5#Bn8OXhUPA2@Y8X*m6$*cvvC$ec{q5Zp4Kn!cz~DIuR8LR<ih-0o3SYpVD$(u%e{(w+lC{C/lsH=!e`~oG3&$Mc/|R$E``Fdjx!L(C*MaH%H&75NB<|F9GzHQm!t_29(rgYWv)C9U7*i~v+USA9!Y5/36<V7hyBp!9x2`zr(<A^Q9VEAbe<GP;^dJDhzrOtl|DntD9rnhM{N*t{fy)6X)tlHV>=_`D9Am@G";

static void init() {
    static const char ALPHA[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz!#$%&()*+-/;<=>@^_`{|}~";
    int lut[256];
    for (int i = 0; i < 256; ++i) lut[i] = -1;
    for (int i = 0; i < 85; ++i) lut[(unsigned char)ALPHA[i]] = i;
    std::vector<uint8_t> bytes;
    bytes.reserve(45672 + 4);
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
        {"b1", 1, 1, 160},
        {"b2", 1, 1, 160},
        {"bp", 1, 1, 20},
        {"w1", 2, 96, 160},
        {"w2", 2, 160, 160},
        {"wp", 2, 160, 20},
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
constexpr int WIDTH=160, OUTPUT=20;
struct Network {
    const float *w1,*w2,*wp,*b1,*b2,*bp;
    Network() {
        weights::init();
        w1=weights::get("w1"); w2=weights::get("w2"); wp=weights::get("wp");
        b1=weights::get("b1"); b2=weights::get("b2"); bp=weights::get("bp");
    }
};
template<int I,int O>
inline void dense(const float* x,const float* w,const float* b,float* y) {
    std::copy(b,b+O,y);
    for(int i=0;i<I;i++) for(int j=0;j<O;j++) y[j]+=x[i]*w[i*O+j];
}
inline int policy(const State& s) {
    static const Network net;
    float x[F],h1[WIDTH],h2[WIDTH],p[OUTPUT];
    s.features(x);
    dense<F,WIDTH>(x,net.w1,net.b1,h1);
    for(float& v:h1) v=std::tanh(v);
    dense<WIDTH,WIDTH>(h1,net.w2,net.b2,h2);
    for(float& v:h2) v=std::tanh(v);
    dense<WIDTH,OUTPUT>(h2,net.wp,net.bp,p);
    return int(std::max_element(p,p+OUTPUT)-p);
}


void act(const int64_t* r,int64_t* a) {
    State s; s.load(r); s.setup();
    V mv=s.move(policy(s));
    V k=s.kick?best_kick(s).kick:V{0,0};
    a[0]=std::lround(mv.x); a[1]=s.flip*std::lround(mv.y);
    a[2]=std::lround(k.x); a[3]=s.flip*std::lround(k.y); a[4]=0;
}
}

#ifndef TRAINING
int main() {
    char header[512];
    for(int i=0;i<7;i++) if(!std::fgets(header,sizeof(header),stdin)) return 0;
    int idx=0; std::sscanf(header,"%d",&idx);
    long long in[29]; int64_t r[30],a[5]; r[29]=idx;
    while(std::scanf("%lld",in)==1) {
        for(int i=1;i<29;i++) if(std::scanf("%lld",in+i)!=1) return 0;
        for(int i=0;i<29;i++) r[i]=in[i];
        pitch::act(r,a);
        std::printf("%d %d %d %d %d\n",int(a[0]),int(a[1]),int(a[2]),int(a[3]),int(a[4]));
        std::fflush(stdout);
    }
    return 0;
}
#endif
