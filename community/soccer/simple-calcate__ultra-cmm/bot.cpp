/* Derived from meow-ai-arena's soccer-train/control/gpt-6.2-astra/player.cpp (Astra V41).
MIT License

Copyright (c) 2026 meow-ai-arena contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
*/

#include <cstdlib>
#include "soccer.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <numeric>
#include <string>
#include <vector>

namespace {

constexpr int F_DIM = 64;
constexpr int D_NEURONS = 96;
constexpr int M_HIST = 8;
constexpr int H_NLM = 12;
constexpr int D_SYNC = 96;
constexpr int N_MEM = 8;
constexpr int D_MODEL = 96;
constexpr int N_HEADS = 6;
constexpr int D_HEAD = D_MODEL / N_HEADS;
constexpr int D_FF = 256;
constexpr int H_ACT = 192;
constexpr int H_VAL = 128;
constexpr int N_MOVE = 9;
constexpr int N_KICK_DIR = 24;
constexpr int N_KICK = 1 + 2 * N_KICK_DIR;
constexpr int ACT_DIM = N_MOVE + N_KICK;  // 58
constexpr int N_TOK = 2 + N_MEM;
constexpr int N_TICKS = 2;

// Value-only CMM weights, packed as signed 5-bit values in ASCII Base85.
static const char* WEIGHTS_U19 =
    "n1Qf*04-)m5'G=mYK/:0*J4xn3,^,Xpb'pxR_u]%GEtfYiWSL(@,Ul>;=qc:H-3`bmL,;a90^.NV!w0J=5xF_Os[7KjLpWP9G6=IlX1BeZ[(@*=WOW(=hFwit._S3+UD<'2gPP.P;DB$(Q4;1/-WUuB563V/pFW`WS4<!gtf@5_@Y@L^OcNsP6f_]=7p0.C6o/;C>pv@e28Ro[.i*!Jg6E,ga3foJ0P098eH*6<T];gEHt<7jP;Zv/B!jA^V354pp2[9F3ajY&Ud0gsb`ec**KjcQCeslU/UP:@c3F$%LWMC3@'09;h##(M^_S'DRaCe2xFR=8GZ_i'BWq7P)oemA%,ZZ)cT:hgfVF/YcdR;P7[<emMkWgt<T&oZocU@ZA#jC:kppp/$^UvhvOX=UfgC@fGT]uF)Xq@YMUqc(C_!lpMFHD2f!UlHTO,*Z,Vq2sd34.4@O!xnsf;6]mvQ`@)jlcjFI>f>u1!;;vKUL_qhSbUYk@Tru*ERQu=/PQxZ>,JuOV=[gB.7oM476:iE^b2;$tNLr0DIiUnwQiB5qZYa^IHH'MwXP;0X3)QR_YdQ]$974qVg''St&=Soct-FBRjt/@:I6gu5e13deUG[)Rei6rF%$liE>c=eawEg$jRE!:V1FM7/8N*>ci_sBR<ormMxWLh[BBWqf=%MJIr1%*q%j:ElsHTT'fB!r*p`'q)[9]!90;Z-d]@[l]C]t6-r$_1B(3=C0&Q`lUP@>nH=E1#0$_816Q`&=]w0xibbC9^k1SB4H6cG_$b5uBZDE+N7cR[ZWrjQwd,n%Fm7<OJOpOU1d(Me37Pn@]G(.[7%B5KK8=0[<fS/^d'dhujJO$InZ=+q`,u9kTLQML6WflbniSSSk-:dn&nh&dQmHE^'tG*o1X_ned>*/B:&8Go%t<7<S>WoAiYmiPdsWb[T[p10A0W@Mr%cl1&e<nVq^K@4MH^o,q2uU/KxA.C*sg$t)/bYG8x*Hl%fmUd/a/BBKw;M4e#P"
    ":'1wG;KcJ5Wi#._BxUkm.o6pC@pT!mZ#H.VE:N@>>hu5/)MJCG]>`OI<R+)g2Z5$kr2Uem9=psF8L4Jw]H3^OOP(gChV7QSXtA,:e4$;d;h%giMDf&m/_A)Cd(f9okAgF/:]CIdRmWGN/#e5..SB,>^h0Z&`ZC(AM/V8`j8c:1-eLT(4n5,E;tmP%J9=er+N*D&8]l>F3Tt_0:Xu*#=4U]H*,B%'%7R2bf/>/x1>o>nHBv8aUU]U<2pbF`^T^+WgAtt@Ep3^QT;M9_sx#OTb;B8w<rXA>Jpk@7U6peE#i%uQ/OqmJ;f4qHHq3v+XSD<XnAe6$1uNdheLNfZC:1sc,)Pa(N#;])f9S_spGKU+BNR;uTufx]$,;,&aC,Gep7U4i`=#@&>a;IPO`q:7gMx8W.g>TqCGtS$<4f,7_a[C4^6b=d[J9^XJQp/CjlNt*$OHf+/eY]a0P3`p;>bX[e,bbVXu4KCi'sO$Z]dguEEc>G)7iHlis^j/2CDBAEhbPN=;BDqg!F_.$W+_W4VrWKSX#bpJmq#dD=4bv3a<l!`g[2KGo#]sM+eVC*Mav/>DhLp9QbJG04Y0>U$vE!jlS5[%ao--_[uf.<H9u@@N$QD)kDv7iC;Ru3$0Fo]-&t9@<HBU,MWa7n%l--8Lj'De>2ScS28PdT:M6Q$J=EE5W(i'1Y@@W@QH7!,M^)]/&-EH5pA(];-;E%EWamrAwLh%8t$[@]633Cgb0eX9O9$qVVoO6Xn84(a(8bP%s%s1Bk;xLhq_*<_MJ'%]5f2t;:kd6CNea1l+44[j9:5XYHtr::iBhC:Hm2Q-*p'/$5$2V.mZ1:/QTb//uT0T-[^OtE#Ji0-%8rsC`F1NJ`Rq_T!bpk.p>6N9K4n#hkwSYOc4_tE5daMSgBSC4_,FvpNg&wH4XZq,fYtJn%!1d]7WiVhPmI;Hc9k!n_LG,c371@^fCApFG:g#=#t_k<fNoVsN't[`u8PUZvngcK%<6_BA'Z[%/YOW"
    "a&L2n&Rh6x@@AioSB!NKiY&n)5p)2>qAoH7Oek3=k4qg;t&TuC5qgPFgQ!PnJjmJQS`pSD8u<L40cwxE0A85R@.IdNS^9:l@2J=07O<EJ(v_XqR;c+@VV^_v%cU3F7!+7'QNfv2P#H,bAC-IUhb[%q=nHiKF+nqeRPwDwC:0@B.q0[D4XASF='R_'Ew%MCk4wFv$-etV5]Cgiq3_N`7XjIc/v2/,cUAFh;-d_7pSM:2<b$DQR'.<_Y8p1Yf2eWpGlSUrTnF-dcFcn4IdR481(XOipe.deR;4aF0W]+e.=nk5]#O^1;k&PgR81OHCw//>48YX<0LkYaSGDBdHMcD*iS-7O$W>E(<Q9OL`!:sqJXWJ[R/Tv<#hjSC=asUr&a+7LCRs39>EXw:d5enu^;x)>nKJDnGviJ*irh!QE80:=9LWA/F9G0KF#`TnD:VmKXK[n97/bYSZx_(+>qDf1A>bCH_#&NOgTMBY:hl&WMrKwCSw;=Bo(.O>1M8jI[>VT5HC0tg/A0H!3KD)b*Ajb!YldAYU9wfh++(*fn,L6!ltJf`Y69fU@XhkVUW=,Zjc3&74s4$EF9&7pOsM76*M]Y^dJEsG[2Oc_p`haCTnALPkNl!kiC(RMY=AB(fr)%!>wc3LYHQ<ir`iuWZK&O8P8xF2_gb!k':TFWmhC7fe&-NhY`!FImG+_@XOw'idD5(vg8.xM'CJg9Ju=:<=KH@K/CQjX1%$*xq4SeOOi<8xCuK3.2wfD#8QOFW.9vS7]@3fFgx-nAsL@Eaa$roROc0]xMAtO<kM(;Q8a%q%b%5'%[J:2CK/'NVk4>$,_=rr!6/g_A;JEIeGiH:$@)aMU$liwa;AJ$Fql[PlP:uAFA[r-MrW`X*f1;QROSuPfX:JffBY_uh.Zkrfa+iEo(jce=M,:NR.Z>jCh7K'n,lwa/&a+hl9v4'-UsIPE=]x:Sf6E'E'%A4%R`'eORi(SB.pRP$:pK7sfGf-3U/q1>*M(S8%(UVB"
    "cV]+SfG[<65QEZJiQBTg=]A/`.*KR>%:d,fHQ^S&UX%B:8lT^0cTx0afa@YFJx.6OX-]m5.v<0MZenet='QH)ES7(n.>c,6nB1)nZElA/GP(7+Mo,E<UUVxF$V_RY^Kwhg2qngqO^XZ^gY;>Nd=[91c@1_br#l>FF#)VL/[Hoti4Gar<(p6fRK:$5RMse^kKC5K:-mW'[*$Y<Hk2(eHmFfI-G-FqoXa_YdXa5bgDX4VU%(1@ADSiq^l/t]34mbm;In]gEI/ophsIt2/-hF%XX/qR'lr*ZJQuBIip7V6$Psf&`hv*nr_k.kOvPwD*4j)=4:QO-Zr#f.Pp]C4Gq=L<A<+-in2ZVn7/kfF;g3=6<llJ^mH#9JNN/)S0`QChEJ>HNKDMn7B=#&g_=t'q1*1&!&-uU#H.+SWl-aSfgsC!>b2v)d&8a'fRn<Z;BCJZe=C0I*.:0-Fg*J@rMKD;s*jjwUmXkH*1xw3Df<Gh4::83nT`7hF_<7%$W9M-_&T*4fBj`D<iS56v$O6LA4l6txeO=v_@Tup)=-K^Xs[tAvaA>fnZxUJaOSmiEX4C'0n%3/jkYZ%9fR`n0H@OLRioO%s(g_Oegc6W8RxXHfM^c(5kKMPto0IS7cVW.AQww$<OVORP+M8.`cpUCi^LD+9%:E:!Qt$FmBv!ZAsr90Z;!1'^Q1(1J=7^cZjQ&,)S88cShcW8_]-+qS8%1qWB;c%Snew$U_P)^HF.$j9Jx2p2n+i*L3'X@d^O[T1>_:IMK<G+QXKN'u$5%;e/3XCa2;K.g=>p<$k:%00`3lNLcEWbufe`:cCAY_$n#K@E9+-]Y5Zd=92KhmBU6P,m,HRrU#v:].a#9m&OS%h*PP@c$-DMuo$B3dWieeuxEgF2#EW)U+B$IZaO##s$5k8CR2er:lOi.l)UtKe<d`u;RYSX*mppZ0;RGH97CrwA0T&D;9bDj;79Pk.mTqe((ou7uwY,*=72=CE-Y^Z<k<iHYCZi=v2ieC9o"
    "0enAJq$8Q>HQ=RBUt9T`*D6Fe-2u(30$@/9RPQ[)B9-rQT&C^8c[FAo2s[6#C2ZWi=`f<3cAM+#7@<gMq4-x8JK:KnoD3V,.#X1M`$7/eQ%YKcMe3-QXL9u2(sZ)Z]KwEWege*qMugA!)mr/B$ASi0/<:Jf'Cp%*=*:e8,1LUQrsWKha*4Ls<T];)guu9.A!JtK>CvW.-r2!,/*,mjF!L8xh>:3mD_0H;CLUH%<W,K^@(!biWj.a1YTfFN/g%$G])Y$+@xKF1AdE:UcGJit`n_g%[diEnDoJlFC</O83/=#Nc_t&u;<QLO5G+BJB(j<*4:-=bb%0<H<.$NnI4[tA/CL])$r.u*4gMO&r]0J7@R69P=d2LUn^:,&^HhUo'Ddg=R;dMvXmg)it;N[03B&fSDM7mnR<-x3kL+VUo0qI^=D.8]<IT!7RjBc*Xf7Fg3.oMp6Y@%QF8^hq5.p'J+k1/Q#YsI(c@OJpeK]<2::7Ajhwh2-4Nc^(1i[u011MW%RMwvc>e[+_dR;&lZZRM*P_VgnA'jioipAJ*#uXf.3:%9a;>^A%F#$5')h[HQWjg3^]/W%d[[olMZT0n)jUxkfhc(5V8QVN/pcGJYR[ZZAB%A^6/4#N,^VF;<[#`2:BwxP=hV*'+E$QJh_eVm$ZA!iMLg`<)m)sDH8n'5Wb.$J5'mJ'hH#D>v-G1/A/Q3/E_eHd0[i]%uK.liBT[.a*_M8P*YqU6!0lm:8HK(W0Bt$hXhvcY,9L`l`0P*+bCGf[]j4fc6*J0KC4Z0]FZ2&0VH>VS@,I>WAn^9g94n,%ruKD@[q>eH^;).f_]C]-[#/>!>b62>I.v!dIMU^*!&Yj+t-xWU'dtx/E%xZa-c*F!FC7]1+9A175dhP1KF7V:jk18biq&L@=IQP7;kN#b)IO[HW`p'=sq&CFQJ1<nakN#aaIOeNHa&;+.q&URdJjh]HfAr$PttfXh#3CR40xDh`K@cDKqrO8.-$vY/ei-ol%!R:v"
    "C(F83f@%)XR@q'lbMbL_F.$gEjvncSWlY_/8gfGrhaP118Acrw;hM72RG/(VUr`iT$:gpp_mw[D1iqQPTuWajGj1VmoLBwfbYMT2^6pO`EI4Sh+//4>nAw^&`jo5d12v7QRR;YjB#gvd_w3;]3.7<ke=>NT=7T4(BudC(8OX^+61(+v:j2$1Wr]GlnEcBpiY'LfbVL=HYj,BfOW+dJ@^8srXX6T=^:#+&f9HflLo>GQk+U5t*0I1D<[b0A3)i7%U6.i0g]reUsoLeL2#Xb-g6if(RmxA`*Rgp1$g9AR/eIc)ZAoT+WZF(dUA.XG91dZG0i4:41x!BKM^<I5T=4EIsU=.Jk%DB#0BPaX@MiivVOxKgiXlplbJG)NQk1^bRma(e+hm8#.0m8Cb;rcS1%Y!QE)!Z8B@/SHYq*:V:%)EO(=U2'^'jvMA@M'Q$Bm3Y3MeZ%iB=BHE7;BZ*/Z3m3=DNR3Cdq3g:1#IP7`7gWTLE'd>);q2/h7QZCRHdRfpv*,F*,g8Jr/mbV;0kprAdORc/%u+JUOJ(<'6<b[<`SZ_/14GvdwNkPEH1)39/t<YSq-1]#,[@GA@[mHV(Z/&O>*hL[:G/Gu+hJu!6C-(9mhsN8uUZW=EFsXDmFELXR=+e*EXhj@R08IAdTQAtPm@Jf#*D9jQi_*<'t4B;$=pS':qTr;qB*5YL@9FSt&7%`31Y]j`qB`fN$jh,t;jLmEoa=4=P[W*XE:aw,LTvP<s#02rT_[q699`mRtE/j36Cxrvjs*N,jgTeE3ft,EBC,4)D)6vx[)1e=(8S9ni[Zr[0Os9]`W4f7!JRX!1e4(d5fW$PR=>f6OS_0$Rs#YPr3%MpqZ_F:OWoU*>AZ2o+t;_h#4])hL;hLl:C7)qjR*Ev9s1=6i+qkcSZ0SpW7Ues5+-S)o9=JmA-ul$tgru3NE^i>:C=]UoifYrw:(>s(q]iJ:8)#LS,I<N+dK^f<4u4=.&(rV_W^ntoWi2hp^mIqYdotOt"
    "05(P=TNXt=WQ4Tq4OFc60`fgcqa7M1F3jUMjkY%Kmtv)wX@.Yg:3>/&UE(euWV92WoLSdL8Tv*IF`Q]SK.YiFY.(ZQIHNwm_Jh^J2WW:wBurfg)6/c4)kK7]cs#e5Y`=SfEI&YY-dCeY^On),8>2LbP&$T9TntVgFqO#>X(`4)f-_q/gF6x1U=nxMlGHIb36R]T_eQd'GOa/6EP.QNUSfW^iQDOR`i3n%FdI;FZ#k(:U;(tKsH:2Jb'*4UZ[$q^Hm^3QU;v[K)1A`[_g5sgFbax6JqYN`>PfmanO1VI;(`jMY)%DJF>:A[mF.O,sTIgF_cw<mZOJ;<EZ9mO@)gIahvabx<6Xa1'`7O+RJ*LZWPK*/jTvd(f0jGu(>'JaTn7f1lJ=E@)9JO$Zmd/rZx<S;OiEfDP0W]T$;Ho%0NHRdhD+HeRJu#cVqO_e8&`HC5]D4!ZO5LZLh-,5jUG+39FUk*-0wj]ev;FqP#^RjDU/im$fH4A4l`!7Eh#8@HIpvAm.$F)d/TMN<OQEP(3i&oWlZ.BjjqbYcGp%aa>5.=/rJUDM^C!;<O.W>-shMa^Mpjc1L52hK(7GCj5N&^.o%R0e2^X[1#u,YH'W>Sp:=Hb)[bkAb%`#XQ[UA@@ThlW-dIH.d5vXc1gj2B[iT`V>x59*,.f#d3/;%Z0P,Y'[M:@n<Supn*IGmg%!XbA5u@PH;gRLa=MGm*C;)Ll3Dfro9ctTP[;X^XJmqoBR(t)7t.&(ef&b29PCXS9OaVhFVTwJBnVnh'YMoKkR%N#PK+[)pA!:'&Xu5n*^cK+uR/l8#E>HlXW0]'$hwUD=coJo1/6kK'JY4:[+KGr)NHKD881t[<Z2D$iEoflQlhx%bs*L`@*Vh<'[1!(5Tk/A$-Aru;maag.6pCGtefuSuUO8)>l2rd)#v_QJ0VrxG)t.srPQKDjlfHVgi;_%w0NJv.];dm9K,$^Lq=@JA)>hn:0]4MH9xdo9MAb+pTY>5_hx!i>3:>Sj"
    "/aD=5G[:kFU7KW-sNN,<VvUAc3VGg@R8VZsR.[[N89rDX1%4%NF-+XJH;)'8Xf-AAdQo.4b2jcWouDtsEeOgpX57wmXuGCg4PCP[<s%O_Ehj<MC</4>$ef@M1/4J8$tkRpF:iQ)(u5Xwnm$i6^hEl/PPmk1UD^tsWlXZ<$s6E-bPsZ4gmdP+H#m@gR)JPG4Au-,<Rq:#GD[eFU2tRLVTCBB^smu*:kO1];W2eqFOk=fUu:UW3E5>/^EVpvf;((6X:IXoA%4MX>gwWR4[l]oZQ38MMASZH+f90].j@/.^E*=2F)YesW0hc/khaZvY9c..gG(vW^>N4lEV:+-T9_sss+-KG7.4]5;.$:sS't_#UX+8snlBEL2Apat'4DN@RQ;c9<Ka<LXDj5Y5u8U7f:Y7,WZSe#BxQ4sda3&;1dAVQ:j]uIM6lj9U90_`cID%<:$c!<Eur,UUA[4c+M1Fho6[x55qj)8rx6x2M,[:;Un=oO3ngnP4W-W/[sKxXBk*:0+-R*QiJggu5r,*d&T_k%H7aJ`l13Ms4]kXN<%Kr9rv&TAOvL)=mG'eIZ6_JSgJ<)!pbUXVC/Ws3U!-=rd`@11.1A+w3,&!ZMKiHCT%4PQnAO<3dqXceoqr!=C!:Z]@_!7C)[=I#/1oM8GajosMOvfWVmv(Ld=I4K3:0W2FU>!=Br-(Akp8;B4[x(T`)Zrr([=KwZ4m4>)MDkKd=I.b_2'Hx&G_w7@R(rtB<ENs$,O,4f2ejfEH_)DJUq;XkOR6to#JWWcV;YQej+-_ESo((kLv5aD6*c50u0<!<IGMbK'rZ-BY_t;^lDL=^32.Efe^/4TtvlrB<RLGj$@WUb%H@2QMoorBQuuWD=pP:i;%dp3@J7^O;GHeM&4T6UTY0FT%<u<bWc2M[=O[eJk@l,,e'SP$3S>^e5b.TY(T=>OSik=A@ISq*=5]idg4a=EIfveF!__9nCwHgimLpJcrdTDQ^hHVJjrSG,fPH%>RK<&2634>"
    "1iC^YEZDT+*i5#l$W>xE;!#V3Q$;)=EOamJ(.^f`*(-1n0^xZWpa5H8_nwK(VpVGpY8^V&cTo*`R#l>xOw'T3,J)'&sj/eoa/5P3'apXDUAwJUR,-2jo)GuQ5lhWl11X8fC/AQ<+N+iwmY'[h`f$NN'Rim.H8AWU,fQV:.opAw0K:^_];8:T<s8D3X0sAI/;NGFlQIk.p([HcBxY@O(ow#tnAbD#=[g:H(1]e2MOe4!Vm''Ks#IXu3'`eCeL!_DOm)SJT[4<ihi'rhbY[JqRK<<KME^:B>KNv;sLg+462jf[g*FweWS8$gk/svpilY(L4qT_2],g3@Jj<kjC#>(%)k8^8b9MV,fU6`/U,UCtVS;f:)d5md1&Q:6[.Iv>RG4l9Uv)hBd/1Ou;CQ,2QO^l$W^f&<DVo=64_e-!3,]R7dO&4^UDm5ngUxG!-kp'G_v5jxf-wg3P&ga_,kR'!j0uHD^5).b1.NLMBnwL_Vt!l%.ia_Z4SW'WqAm!;ZQ_xFR,xp2Sh^7h_X558'BPM(MkducUS0P:(fXQ6^akxX:ud!;R4rCEV7pf1^Wcol]M:hWq)%VpJ])37i8YPND;wFeTa_[Y1L511@D8/9/&I8dj!p*7bT2UB;XwafJUOA'nF_k,nNPRX_i#h&(>T)4Jc`%iSCm4U$&=eGW#PR%gq*)QR`@,JgT/x]sbr(pa+rR2/8RXSWl+WIV2!]^$Aww$cmQVF0^mkSJMga6/CZ9Y]vpmRb,:fM1]I$3H5Ou,U9@Iv]v&;OA!-g-3*9t&OJAk0+0&Da=jjVn4^ICh;./0MWb[.L+1fQU8^`.rb*Pj$eiT=I<iE3&AY649sTIJ&3V5E0P_OF[WEemF&;]S-4%5pG_b!4[<s#dfCB+rqiru__hqDpn,lXuY[vn*pJ];)lA@OOs/B7<S]L'M!dwZ`=M:GXlD5M@rsvvd!Zs;n7(MZkbE76;Sl,2:Rn,K^80cgWhF9-c$EICH10PZ@%oEO9,b'%7e"
    "Ef0,8:6;;@m(o&WnMq:%a&N=9;IJI7CH%fsjR_[<oaGaWZi$YGEgTvUOBc,SVXUN#i&PK_4XiKoYoch$Lk9nh'Ve9#=9l3N:vs;9eZsq8RfTX1hXhL!n+G+Xa%#1pRg9>PEeKN]k+g-do0&&)/gRbf/Tn5QOrv.j-FBUR_8CiC4ZD<G[;WXsEIG-q@(lw9^xeHP/I8p0&G:/xE3Wd$USga>^k@LqcS3OSFJ=-AMat8I+2au5i'kX370$b*20`L>F&C]U,d`*=du$kI78'=h;sL'MJDo@Dg_DBSc@!-$/QZ'K[ZMo_@n$<eYjl]Gc2F@o8XJ/PnxKNeDoJRq++]A&YHDwti$H<I]*Rg7EHtVYiTtIP.a1L98:3(X]V_+>Z-VUrUu>)>nA@Or83mGVFFEDk@_gD_kQDSkiR$nVX3HG!1xG1!HCrWX+KXq-ne+SJZVtt(/RE!,H_ni0Yihu#.ZF/E=tMT^PSk^)BjZm=@)``#4%l<sgJ>wwpp[G2=4MaIBxO1h)23-:YZ1rP15#rrV(YGtXhnfxjAd4k6pdJD[vKWpTq[Z4/#nQ5$BGH0,qXNo/*,J.HTEb/(3sIM$I^0Se)fQ(1@_TcELP&I>x4A;*DHOag]e]7(iMZ'^/*K#kj4eb3t<ENjA@-`Pb)S=H@X>`RfLaY%>Bn]b9j*`(@i%sLkR5r,+0$Z)d$&1=SEk6;tlETem88en#F_[n&:VscTargQP$0kH5/Kpga-.8>5tCPcS#AO1>KirESbE,ER<8C%F3*ga*2!Jf-MA#]cbm3+)@oL`PVFu]0hha&Ft5x7$0Zni9PI).LOhmgQ+au0Pw&ZHJ9Xd=hX5-/3fv,3EK]nP68JN2lJ;g@*^E2[rM<h4d)Me0A/fwU$C5`jR^NJn+EBr_B/r5D>grjP4itfli2:HD.336h`AK7Nfo'QA.fAZj6ITGs@k-g_ho19oq.oN=1i:X-J_/-TssIq/7+i,;00gl:6Slx<h-KS_FlI`3CZkc"
    ";;DIaOheA+UtDp19*7V)6ilBp.,:*8<v;sH>FL2<i&wf!<@<FkO8HGxUI-eQC>JKwit)=I<Z$1fEvF3$H*'-IAw2`H*-ogIa%CZH%IPOSeD3#`,J)06$:jL#_LNd!9TDNUF!QE>BZDmvd5vU;9M,Nf29:Z<HPS'S*NY5<*6F#@^aR,IG6NdFRQR/[-w)7dT_JOk76W[Bpo`:+:,hKE@DHu(s*9pT0xDR0%r4^%UGZ>l*NK<ti_W,:cq5j_&XDEJMEawB)mi,1n%4UbZnCi<&fV@'TUaH@is#1bdEa]w6t.7-[JgksJCwsnSx_L0_*t1t3<#BW29Z.hRg&Sq'ANs[sx8M]a$qKSH4coVK+ipt@,3k-d.csu`^q:ni/BmiHTK-x+,Z)lswVYo^hUAr(@!EBBkF.:V7.9f3uTH^A6^&F;tHc;M=XJ@EluS4sic@jcD/#q1!=i72bB6kVocu>sEt3>`gOlO&`WA+R@CpG>I@!jnImMF3'R60:^<oJC=Z0E*h(J+h>c!Z0gESYR2i[2:]ncxm/m-w$drL80K/Rh[X&r2WY]8(Rcph.)N;l5XX/Y%0&S!'M,EJ7,HFbXnN@H61xdlBop^=c:Rg14DxA#X.hG0f0lTGl1NGgDTn88D--Q[UcM[J4a',k:qE9:uEeZ!XTub:7WveKW5b;g-F8`P&@5,lUAC'e;OD9=!^OP;X&q`>QJ]8GVT[0mT)r)Qq;Fw7kS+GuXJxf[#+M<UZYARWr<FtvL0A_.3K6Ki)Vl:<p%qJ^C_[_<NftSSuM=*EPEOQGjSLfSh/g4^VZx4m0H4te)TVW0&D<'m-cCLVP1lo537a1>(n$Nr[cqonx:)k3=fS9I=OEt5&,fV<[*Y.D0];H6.Z=L#BCa+O2*hCI5@&,im5lv)6oeW^!Gil74.D/E]3o2k@b&wm;pa.S^CYUqli4<+.sT[$0dx6i$pnsS7W^[^<Ttx148X@w#28>=$$^7ALE47`v,c%^=$9bKl0k)5X"
    "qmRQ!PVq;2EmX9YO<eR#>WJ=Yhj;/UHG#]J,+=Z`s+,#L[s=R<f-0VdR]$rbl3#HboR,K./I&p]'4<;]CAYQ)iri0ps8.4O38Skdq(1HXJnBa6kVG)6dY-Z[6,2-c12I,JEFVUJB=:`1saYiKe4(WB[!*VNLuAB:V3`l,$%nwc8[s::PD-YBK$@p6S$ml%)N(!Vf68t2PQg04<ZST0U=M!rmv].Df6Mf+&Fl97='&-S*o%#j)]0w$Zs97#]JZ^:U^$VHn`>tKXvN1.3[Z$+EtC<vUDdaKU:*$3sx7pm.1L%-<<X(-C!(2tlMEKPo)m;/4TdT:'&bKJHbq&uVS3fpo=:]u4p4wP]ImBeJNB(NmHd_]mS(Ou`$m*iZ]fKtKUp+oD9!:;$POkG:iEd2fX5]nUO<OXe[+u1%vC7:5lfAZOG98_JxgE*Upw>.Cv8'T0d,JtFcVjdK+ZuZ,h2>.mgN!Cce7+H0Px0URJJ)op*$p*$W<Hx5ewI4Q@UuZWVNiC*G`N_^J,'63QR_/2,mBZMaju*U#p/#3Y(De^1BtJG*&:ZMab9H>jgceIkpx]=`5]FF+&OxEWSF&Ep=0^rsWNh2>nUWO)1AH=44t0UsZ;7*Q[/)=JtLnNX=HdTnkx2pu[cu9N7e^]RTL$gFnumTdPf9@GabfX`'eP8Z0&D'mGkiP*9BKmf%G)8mI,:1m2L=orBU7C,&$;Rx9;%i4$^C79isN1kFVk]h.ljUY$;%t03EV/3LL<PnR/_BceK7=j4--S=',s`x7h-pm04OJTj//-H&TWo0Ism>[okD&FlrvK.Zs<+Ijg+o)mNr81i+3g5os%WYrBq,H;-fd'JVT0WEVT<;>XIEOxF(VPd!-nHRp5/N/'<FR_j&RfXS!.deeSn+F<#5j]'C'`,btZFo3#QG53`Y9*IK4gB+BeYeffJ])jPmMk]</.6LfgT^X;<T/c`H;$_8AE^(@3b/lA3[hL-;u;4o<WKi++fkqFhYxI;b$s76"
    "0'k_MC,PTp)mpqpT4/':^h70<&9,^qM64^IT^bL_NN,8@3JQ>A;/>rAWl0.cADj@ws1<YUdq3VN&n`:eJ4tW$+fqDqsic>>83`cM]G[gTa&5kL+j>c-d5epf[#1H01hv#X@fRg@<M`)I43t$k^L'>Fqm4(hH*!r%ReX1e#K5Z:fKZ,MOGQGJJNZc*AA>HS7a)[,88d9G[<KcfR@>7pC=KOBswiivbAUe)10l(mEbQM3AV[OS_**clXH63hoIbpmHbiF!+dC+NXo&-483UvbQ4O70GpBQlht>KX41i,L71n2wfsc`YG^vdbk1Qsn$^Nvq_[^o3]W+1uZm!q-Bw'LUglQfNgQ=bDGR:L`MV/`).*AUm.STpo3=d2Mg+:XuE>E.rlI;0;iW.I/cro4]2.QmT@@XLhTYY[d_>UW1j0den:4Vu>K/@2C%xF%>IPX$&cX'ITGc+kMM=U9,-a]Tgt.MUp:glthf:3BVP0[09B=Ln2$^*7Z^CT<lobx@q=4UaSQEX7W/<,sR2#^^_'kcD^C6:0H,D(l!s[;w^5i>]seg%v3<W+'2WnAe!ttw_e9cfq1q4q/YZ0Yhu@`i9O$lD,<:uHn#&8Xi'Of3uE16Mu1nOXhg2'.lk;-9jm5PQstCrpD'D^ku@8XCItF<$<pHWjd]oDDTR$C&/^4Z5Y7pSk)_S(HAYD3dmf%*tw55Zi`&SJ:JiL^3Su>cfCat;;bUA'8YlgRYEeJ9/eNjjqvI3nQmu:*&9'1Lv-:M^7qmjOA2;YH2Be`gV;kfJ/u:K'Z7Zjn.!A$qbniX[>F`&ehv5H4Y6RjPoJ'HtgT65W>x8gR4d%C!Mq,A$.PG)r+8Y6r!q#EXE+aQmaB7)jP5mdK9=q2/Pa7]:h9bEF5<BCA0Z%98A'2ZW!QE'$sL:RJF^T@d3F!^V8da^FqUvSt^f+C!#-8nDhsKt=$$$CvQAXGD;YMM/D9J.(ZP`)URtL9d:FifrqaI`95dG/<I%mn:vojb%>2V"
    "0lJn!XYj]%m&IYC98h!k83V8!1#SsCJ<STMBw_^Arm4Wk^E83`Zlh)_R<1BhimfMp42#Eq29o8SgEsVtRQoe[lcnfnnNA7s1pbl<RWfHnOOhQVn'b:L$f3<M6!'#HPRuo.Ov9B:@gVN6Su`H;;%+HTfJxl,J5U=5=/%>-(h-@_^PvKb^D7Ho78wIoeFV2oY%%hYep)$A;hD:nQtW<3S$qcKo!C3O0curq'q`.fP>PtIVVXmPcx*K571.v703isCP1pN8in_erJDeaR74v(Wp7!CpJxXgPTV9mmmR$j!./]d_oI;wVEF#`_A%kg4#v'%x_x;mj1[2=FR'7rW-cDvt_7Q/(1w$u01#xO+HT%^]._^H1sZ5.25[#xWFbBAKE)=`>*lXkTndpHR/U%>iDk_cgRJP=e@`m$X$9uJH_Oc9fH$G_.:kh*LUW<,23gt'TZmv6$pbMatJGn:ljPl3/s)GVh5XZJ'2s0kaEI!NEB<xcQ>YtZd1f3(>Ya=W0MRTR)(sLp>Sb&xvdgLVX(!EvSCAtsVYL[aecxN>$e5xib]e$qi]N(Z*kN_[3dKpqJ5n;j*%WX4EJu+0pRec=*.Lc,wk%,WJ0'scqJ[x;9'=pUoi-U&UbFc.O&r.=hOiF$hir*n2n9'x:7.Rm[0&xEeH0x;`@,<VTreco.1(OI6GE+j`H1B&4XN+'>^k>r_7L!:;&9-7FJU8-o*1AMF*.P6j4dCCU:3;osKK,(_WOLUjhqE%w5xZm;&_Fii@[B.1ADdw9sG!j]5xkVHFaiv=R.%0qkf*09>axS85nJT,F*%iURQ;^uV6CCvcA`MO9ZWMN1iiY>Tjb5>TYTi*.L+&8b:)SX]s@Q2<ZoX&Aa->p.STS>b%.v:g)V0uCH8q`*-wJT*K%v`=>(pV'o(9!P&tqJ+*&kEdE:iU[5_P*&8_=:EZ[.Z,d14RNvX(cZVrIefIhI6@[Ko%*IMQw^&ae54=o>Gg6cSgM:Ut6X0mg^3Xn.Kb[KOg"
    "fU@12Z_t3-<2utjmv#WS64]Wc<o92.M<sZ3Og'!UMn/5p4tdkJ9k)$`RD9bJ'7n+xsN:o$_x.KD1[]#wOoMO6(VFTt8X0^p4Qis&&F()0@U$SahCA@fiXno0bT@jh'CJfYWV]l4XI#'2$V%IJ4l_lc;Y5-QCReF^*K0BS0#sE39emGwe;1i*CY`,`S]HaZsZ5cf_JNu.oGRPhH-lPnCThVMNFQd<YmqH4FFs0%57mh0'ti_`_ZL2PbFeqa1#)v,Rm[g_o&UNqo)mShB1_%8ZB`skOvvV1mC_r-Y@M^h/QU6^Z2jFkOb<2),FYr+n40[lep;$6R=%c2Ju.F+md^b#eU]kTdn3_lHwNcYHpWsJ/XpAa(JO!!^duoK'5]GXMHRNAkj-vO)k9gB[&3%[f<jfE@g1t>h!sxo$,9Hh7O>i@eJ9o*RjfoSAbmg/nA,L$2%<hkH3fcNRmA$rR`S;L^WQq!:uJxw;!GwsK,(wMmIRf^$%&0:YQb$RgbW4=OExL#,aV.!j$.Ci^HEb3sWTi1R`'IV-)X9Td'rY'4s(q(SYcu(Tqe0uBX]JAt-lW(Y=_ke3-5MpWL=xWir;':%LjuGX(u=]2:x+NC)/_Amivokd(*b';,3P(G`Wb&:hUldhxP`.DQA-xds1C^h4-c@X*(p:ndR;2.Mi1o8hlAoF)bdEMEVrGSB)CK>o$#BhQA%GdM9GACA`4-Bt@+l^P:TR<OO$r1wqxE@JA.ikm]'J_0s'uYtK`e(!jU$7x>DOmGr4/T,>ik4Xfs=&FrN*H[SV+X0.mbmug$G3I4)Q0CdBhU6/[gUwnei#bG%Z5bYtpQMi!rWPLq*B@!/C*=7%<9efkx:>enrO4A1;-]A=]*.am`64EH-gEE+#K<k,>XLF3Z_0r.S8L9#.Z&hITEi4I4T;Ha>mmok;7L-R%r!]UDU2k><+-Z'#.LvIM6r2qLPp^Y-JxJ_WlimsLY:1!R]ADr'PDwVrK+qf.lJrLgNU'E%[(Ui#"
    "1Laf-7Y6q2iR)qvmhev25wE3gGb/2ERN*KNW3tv)DXiM!27xE&PnZbQU6=*(VU7754sWTKaA,;:qA)oFCAhI0Sxs`on&'8%AAc$Q297,kE!9aw,c%LWmbhU2ce)g;2;j[fBgp,&+/4a[3;JsA4<%27;;a^KR92[(+dE7njYpEX7,P65HB$4MRN%YtVs0Dx#o3m)f;J`;H2FP`M,@dWUY2h:TeWV^2'@aG<IJ;(J]Wb#U>BW235sXn/J^5nHn)aPBV,d:k1^H.)x(vd3%cC.fs@-]=7c$Ojja]=i;p&Z3.+mlP^bET@8_n*ET[pNmRIhR^T5LQFq4tlE_5pdkLO_frm3a&0P9p#QO[biC(]p_mGuUf%G&D+dn^bKGS85BLrq=b)1j8Rn3<Ib7/kXkGnPc+HQTf]Bs3X^YAd:!hO_5g(lQj:=7XdSER:l..!x;Cc@KG;;:o:RK2'Nq-Fw&&/4!E$./qV<qDsraHMOmI<Kh7MTVvu+;AGjL0%`BiM=bRiBZL`s.MW1u7OOw)[.F!h@XG6e>`A!SS08GR2-aHb%u.LoOS08sjm9I'XQ2VXep6_NQ4(tkM3i`+Z1W*5mXXJi_N74,gD41-Tk4a]itYD#$GcNP7J4@;Z#ip5Ee=B:WS!LWnWN_Z`g<G]2>IC&MRqAPEj7.lD5%nq4B6`!=3O'pEvW-EVT-s%sv=Q%b=*hm%e#YaJjm'(XM7WP_7c^l9IL4OPn(B@RXRG.Z-;mf^%ZPe=@dX81L['C<wlVTn%$j>)+W<,b;MW-1v1W!Oi;HD.cl=6nI#K:0`]n(euQDZU9])mYL(S>Y3+,j0qfJ9h%^DI/A7H1A=om/iI`xP3Cj5X/oM>9CAG$U>FI!'.hH::6pdJ4r@P]MH#eFn+g(&d*Cg4f7J6_#:Mm6`U]wrb+jC;r4%!BnYOqcL=Q!D=ObXCX)jPB`=dE(S3@06!($>oWK($Sshpt:D3R%%A_P!u<;LW4nRk+F@W1B&Jn3=#364_uY"
    "pcjLrOsG`NSDavace(q,CLQ*tGRjGD@f[VLow`4Qc@!G6;.*iX]pfmNWS+[`jNI/f*(>Su4P.Lk&R&92El$lVU=@O2_*bTJ6w=<`pcEjW@N$U!W85_+if6ZH3=YXOeYJdiK9%]cB(d^b$Vr$T2#D7j&b<x+JjGd.)WGQ!X;q)K5ld/dg([jlR#KWU;iNBU$_Tx%/JMS*p`BpAO_9sWkHh<>cMo+/64A&&F8)sbR[ZMAAC-KKtQ#C1^HUOpeLFh=MZ'C9@-3kM*>=@;_P.N5ZOI2,Wl>.wA%s_1d<g$Ma;4+,g4_RP:Aa.*j0:SD/;L0K8JWpnpEE8`U@UE3kIiO&rn::1fDlB,hDThtK.h,^CuR+S3gb2m<AuXtrC0aeEel=l@(6l^)x:RF0St2P&REmmHFhs,>/RFgd6WVm7+u8xgc*$pP17fR-Z]:4@+n+b`'t[(gQA+sJd$Q[.&.C$)A;>w2#XnBf:_@nJ]JO$@xIXv>KmjHgJn2hf9f.&P4>l-R('G2cdZ;2dXo8_0lsL0@Mr=8.%BYqoEu<04UIQ&'6)TuR<:GMAWUhicH>e1cHbu;;g+OVPLx1WB!eW+$l0b51f%=eFb*--@j(^gVT,mU(u@F:fFVotGSYJv<sBMB)S7Sx.>v5la&h&4Fr,wRBgsY0Z*&/&)[=Le..:LQPSJr*=-sIY+Hw9H3RIeD[u;Mf05sA;EI&ZUU#-IMXCu6c_J]9nQ_s;l@+$RYT#D.5sNsAW]6<XNoHML$M:h8E@bD8F$;6XZ9`K:Se<&*3C!#O3VoR#`IJ%f`:&ks>fdl4&EEQ$uCT&sIC18'#`sY9_1M0XI7xHb>X4MAA.i'j(3/wp30(:J0Hn!wdg^J,cnB1Esb;DOx(Oc:jP7d4ti6(LLiIMjx+U:6PsI$fQPMX-ElhrHs)G9&T<=Jnm0$sTnEOs^0lJ'rg3Dx430i;NO[Z.@YA&oShYL&SE^P(ElaAEoJ:$g]r<sKl,jk[C!)k%>E:gajg"
    "dB1axP7rDXVoioRsqZIK32#';PF8PcJCmc6VW[0CnkaxX3:5gD'%m;8U9Rd6W4oFT$m7h7<VDXf/c2ICBn[wr>^[&)hib%%9b*W_P)v(h=;7cb&X2p!.hGKf>jhumg*HTBO)piMT!XV@rsF5Eb[G3aq^Ut!JgV/QU7LcI3(K].4XZhIev!S8M3H7q,&*3V)HR,R4s$)2'mi[8OeWbg>a/x_)3av13YjPqGQu*_:E[IQ+LFtScj1oUb*U(YHC=/>U]]kskNeC^nHTW;8TapJ%;dfbWl5*YC;qmEnO2H4W*/8&GQ%mcZPY^1-@AI+XulqxXE;@#0lKC!Jk,HBV:F&;i.IwW4s(w!Qjb4lM%F:U,HD.]O'v$T7(jOk;K6p<Wot`(Vnc,FccxQx_fsf8%IBilH;f#k,+Ap:d(PRecMw<7OGv8uZIQe!/=Gp'Y,sx!.O]0>^cMhh:9jKi.%+'!$;#@MYB<,s9S#VPRn&+w-HrKxt'Z+b5pF%Mg`n0I<S*Wv.Efa+_U/.Ye/.02qPIMrRn*Bsklv@B>K5CQ9lImlQ[xBNH'6#I=L/GdY,)+J<QCU*1v:`uEB'Zh&]MvK9*_UfbKg-5=&ZJmME)kRW4$]g@ef^$9xC8v[i6e[U/_VmgVjb2si*qwf8-o*ef1jb0HM@@VkA#i>TE1kf,*wSfdev08!.Sf,-$]rSn42,;*^lCY)nsvH4^Ei+hT-'42lUQ7Mmb`%u6H9:9aao+Nj%@cjl6$]FUvt(2v%SMEX%<ikxaiiJRFi.$&&>[<vZ#@`4+AVSFwTcxMd#a&S'vf,4RFGbLQKj8s;88^9>E36fw'2<4Md:vOQgjim0=ekAPc;+ss5O:xRMM9*!MA^U(Ern:8Z8hKDx(M/xvRU-e9B&0]CI:b8u_Tt^dg*!fNHPt[vj6Do=dDHhs0]81k[Y;kbK/'p,YL$3x_Fk$db.0;ZNtc#ZK+>pvA<r>V.Ld9rdn6E5[wb*@JQ_8Nk.9Ba.o_[Z_JWnb"
    "gD,*=HQAO6@-3SehjB.w3U$RofHv(]H'N]r*5Zhp$UkJGa0m(^%+OrhM/:):*ICN6t;sW[](fc2/pjmMP46o:A]X:'Zo=823&$vgF9'wSP*/UVi6viro(fDc;(V=vFFbhDEiBV!>n!aJ^e-(69Oti!f,,%n<t#&uVU_n)sMF[*[uA=F(@cAIM,N++*Kr$L49Mk'X[>X<G'-JXP#Z8tlgHe3.pxGAa>CQ.;hs'HEb90^l.WDescx+/5m(gH;IX]D<iQIE=e.AhSh8RF_arS*gDUO!EO]@<AB-Rond7b)=jOob2[l8BOafe]*k&/^>L:Rn71e>R2tu3<U/+jtD2/R2n$U:79KHMr1wp4pK(siDVUwQ!hop^/g1)RF[ZO+]=15lj.@X%[XItX8[4<uveiOhNM3M@9.>d#!hoqSm/Lu>>4nFnqJ<OfJlcewAJ6l.V8MkdHP)$/fP&FEsRGVxS(taEx]J,6#oe2<ECL3!^Xk6Y*_Moj5..,u6hQg9WBns,0(Yf$v.L<Y64Z7dC&_eCFWAcjlVsw[tsU+';cS3H];JpxMELSI2B[;aP*F/x^^0'B&r>d7uWe>g.@(1:s_*cc.0jg:W]-U/8Hj5O_V9b-I/:F``^agD+/anYdX:u0OU<N433RINU7.6sN;<0[pN&Fb'W6QpoX=FGQcWwH7FcxljTnElL,)Cv,:&Dvwgh7Ndd!s4/Bh%n6h6[tScMJ.S6/K>x0mBF9`3XPCB;X*P:5+@=gOLJR&aMeLS'B]VW6Wh4i5`Rn>ZeI.Fc8J]Wp0dNOPd.3oKuTc0gWST1gck:WsB7qEQF@jSSWZa;AYijPBkT^UE#^F*Q']+YH36oa,&cY%avRQHPTqbnb#o0t=3W88JMr%FU7<i:AmYP(UHh*dDmM-5w42JHBhx1OsD`WjPu@&(Y_<#/3=hf[!m_37uA9H-,N6;n:B#/8=B/8FHw1T5$H6NV6()umhRncdZ5:/(>qG^@gWMQ-+SrtiPv8&^3I1q"
    "Grx!0It;x`m)q-;)Ta3$]-uhj&84-4TuS,no%W^nnN-QD_P'r&q&E[hK(J8x,cnu,hc+/J9NG35q3_S3RftffWQ9/[3h.A84Sc>c9kvYkC6)!&YL$#JdYSQ_a#ZJkpG&9`J])R4Wp.cv2d/5E`g<fbp5k/2C%Q9c=Mh/h5)GZ+31n^Vq^W_/ML6#dnw5cRiPce]`!_((0(91k@K)`Z*HTSFspgiC0JrB,%tapBP7i'GQDi.;hi';h2&xnm'&Z-8^DYTXRBMSr$Dwl@66$wNYONKS:dYf^Z+^jUtnC+A]43Ei($,&0Z7l5(VWSL'XE]7)0^v<Yh%VD`=&@Y*.AUY5%)7*S_U(u6&ES!!RG&vX,a-/1o07^QX(>JE9_xktZ)qinE3N&=.oKI/5_)xQeNQe1Tx6[]U;eV<$3R3Tb*;2p1'C$3Bk^#cjno]TXf_lh_x7K91wRrkRJTQc@D6X<iR#7Cg9r)U&S>);O^T,rjj[%)$k*aJ]M[XSR;g(2MEACUBt;^&)Ewr=9b&H,;JiWEA2IX,Uq/Fro6]&q^S$5U;u4#g7Qje#YHH/G)*<Mu=@_n_[t@2;Ju>#wXIlTD$fXV=9Lec_oHIK[P0M;B*MSME_(iu:<;kXhDi4ueOWM1HA%tc$X.KS:`gT1XpbNn`3*Fu@n`05N)]W.(6%'L)[#<_DHcCeMs79KYNO<[t23-7U]Eub9F,k9>m,D%J%)L#n4nA]6%eo9f=#skXl.e/-sjBWZB6iAP%v%REML,jT-^@*p#Xo.E7.$aQEXBmNEe^.fl-gCR#>::Dcki@@0%:)eC/k6*kSw[9spw`ScV9;f:=t!SM3--W>eNh7oEONiX@8!1r@*oPU9eh!B],.hXDiww36X5#=*2u:M6r>!U]<2l%0`Qh5k/<9;0VY.C,BOT-KHUJ8;E;]4U6E=i$=uDEOooe0#CDI*63`1-ubD21v^1UTuN2I@(2=CsFCh=^5$QENr(kdEsIM;0RIcR3`8$w^Rop!"
    "%r/S*:ER]d+g-tA)2F't5egJY0Cd9OEP7d^jQ(Lg$^t9f81dY7Ef.DGM31:5/95beXK$176t)4b:]h,jJd(qM-Ca&/Mm&D[f-S(&1JS-/LY*Xs*3vA`nOWHT*<2Q4&m(q8C.o+=XiQ8*h['EM7HY@/[=Mv+P8(lsS[b`1$O](&736',oIcH%>t4aYC6is;o!hIr:eqR(QR0l7RM;IiB&8XSho_06`)XtZ/pO_x]R:`(Bt0$)sq3Hv8hq=c<I&3OWSBh:W3/.Vc+S+x3%XW4PCiGxRmNN<C#s%McPHowZmqe8q69wZWB@TYl+q=+iI(!]h]3i31Z3Gx:L`17,Krc(_*;b^^JJ,x<SbTQJUgeG=/)jaSLxv<29qoAZ0[=`Q_h3$k0oY**(=))0iLCN0h[WfWe1#_@II/_sNKR$3;d&3nj;0!H4T9cA`s2*XnU4P4BEP&/Er`8EL39%SEJ0qsSX3S[u71/R#qYKGeJd+BBSZO8XU)S7ph9-GRei7Om3&),g5QVWpRt<4`6PKgb/(%C/.+XAbdgE^OG[!5noFpGT*!BUV*xdhov[#%M$t;64.,:E#g9:Os5,PSZ`(l=]Rx'`xM':'_`-,Eb5@V,J5gb$,bmF_LJ@pZ2BF)HbcKP1o@BFrg]e;^9k#.FG9(Z@d!O0Y28fk)ciGW+P(]k]*rDZOLZ`akOicJs8gIH0LvvOnXXN-@@U4(Doer8s]AOg3%[/4ZME-bEoeSpjm@9MT-!['`e`gcGTN1uM=As6kiC1QiJd^d<'+D%f;'%UEf#4LjlQ2Q$mL(x.*8@SE<mDAC+suKjP./79FTpeXRj;d[KW#ZM3itwA+qWirmXdF7*v!g2<[>]C,;c-,GOW*=:LrfdoSG2;:v+x@G@@u22Nb;n*bFW]NiA$2wGG^K/@=+kj(%%=AQx#5qq$u[#BnbGloKR-&Srq)bcGY8Cftn[fU6g=!sM&Vq>trXguJi9M%fGfHHf+P>CC.T]tLZt-l#X^_n>@"
    "/Ua=07](QtCWFkV_7+R8ad&cl];5%GC<uUX.!G1$j$Dkc^e,R:]I'q8Rfbq3S%WqDn:.<f;#]&dsIKbwU,>7PAZuPTXmuBa9PP_s2Kj$&MS,&uUVG#B*Yf@45WTd%F7@r<H#R+T.a>+V=kZmkk[;'offR>w@JW^NVq4i_n9(%H[qhMa0n[@wJU_GuAwwuLs9Z$^^4p&e0`.-1@mQof(n@VXJZ1T66&IQm0k]=)JQgNZUqwC_T4Kj8b=Y5VoJ+);EV)6_<fIVicxM4/4XSfq[j#.KK()CUiN(Uei.[V=+u1:8R/qIFBumsf+KQ*5(Qx5u]KGA,OTO6LEOeu^+iSB>j$T6B[Y!UOZmV2:EOant-$wa6N6qYab%JDMRhq;hR[_WI+/4f-n[@v$;!)_51Prl5C(3YC-&V5Pcj3iF0jg@_Q2ETVX&6fAjjs&Es7ado74]>Z2wml583/N'>*DVQY8^#<ZvgtKql@m'OpdtsB$[akrJ`a+^I(Ld<V2'RJK6K.l-_6%)G]=_/3vB/q[pC!2B/;V'P#HM91PFdcB-)vpa@&uCAd>80@I$1rl@XK.Fg6VPo'aOBqHO7OQYv5s>>=281ZYQ<UcZ/Lk`#s/5uasdEMVn9Nc_J:MjNmM6LM6g^TUX=wiqdb[:sD'QuZu`2nAOiQ]UOdh]#Y4`NGJ/pa$.BuLZKS>S-j$-/RC<[hjs:hrdWRMt<iBtI=ehT3';1kDrE0T:jdCHC/8C<%m=*'L6E<T[)n&)@oiEEPp.EVPV>E$,,k3Z'nugc#6IK(:j-j-q`=cNNHY8JWKPot.GoC=U@5*P3h=>)Ja*4W1n-eh=i/R;sExkNko3#MSs/k>tddZ^SnEJ]bQ:Wko9l8lx9<b@&SDq2I'XCD]sbUr!i:mYL`,3+B)V[K,X.W-9WDY0G11ogXbN_`$31ZOJ3*A#k,*@aW>h]i%1@bAX<9(A2GVRc&%G)57U#.cb$9/h`=[<F(@R:+klt(VD:9nI3q_]%1@o"
    "o+:C[-x8,rADl`)I^I:mdXU7!OfN]w@Qe`ci8YPM<n`&CA3*s@]9OI!MVQBTC8J,gm=DXi3@@>Cg5mkABk;kmB)`4,)G8L`g3!R#Pkrt1EknAmAA7dT#weNg1w'/21ma6FC9hC:jNR.An%YA$cB&sM<cV[2WeM^^l2'5ui&dg(ZqU_f:N2$jR.bVSR$T@g_G&0c6pZ1,eM7]VZQ#15=gSDwm`]4K6suHDP)OXFK,$F^nB4r&dKpY6_b+AVG4d1:<l!d[B>)a9)OB8/cVKbl&T($#=:jV20&#X+e%`>sb7u(QpS(J@Jr5Q:QIuU<=wUvoaBx6WRJCt.BUn=PklxXDd6Exp9jU&tYPnVYTuOHFTvb;w$PrWh`qYX!0BoQ%WM([Z@(v&P.bo#7Zp5kTe-t*WJ]3VG*NVmsnV^,>:#4hS%rxlT5FXB'-'9d,X5bB84b.$i[XPd2OLRJ.<O0mTc]E'h]0vY.(0qs>@.IKeX3_<9cr<ZG4@YSa]qX9Y=-edVl3^RFSRdfv4ZZS9fI<v/R@#H@U96HJc%WI(0xRB;euw;K=-9VrlI2%eiIpV.3'[I6Z]cUROvpqu,+0BAif5mH9b>imEgj>UHC`MVU;q#:3/;908cLwgotT=1=4'5:h9%a%%1ROGcj<rYq1'[$MlVi4m]wWln,$sZ8g0xWFc/8JU91U;W3)D/^e/%(ge$Qw:[rvt^(K)fSXqRu)A`1_i$9@Wew8*d:LH1vVs//IMJR[58eD-[[t]F/PM-n#kl!]#42YbYW/El>1Avoo:/ug2j2eU!#ulM(0`Wds[KZtxH@2!mkl#h]>7%@wdcZ<C'].nBLrDA]AZ/[2)$=X#1&X$%e.d2$JY/fu.`Ed!$HiP`e+k8#Qj^beJg:X8,bsE>3t*m;<!,;&;IscF=PmE,Wh<8AdoLZd81i]CGnWXiES%43+g$SJ.Yx.;YtnC-/b@>!EaZ;3C6$b$$PtS(_cg)Se:e9wU<VkiAx(_jX`(B!YL/5>"
    "ZwpE`EZQifl-b^RiBnPbYtnBdFGf2uOv^XR(<ji0d631Q2,)_%ooA6cTGq_H,(aJQdR:`l4>19ao8HuhH8X`_UsO50n,LhM/N5NR96;TEH2*iFil8E[nGsI`^=N6gfdhj>:Z7I;VWY>&muUp15Xk,R2JoY7Lr9JIT^W7Dt<.Jn1(,H%rXt(/h+`+8+gYuAe]8FT:(>G/ei1C5<w&SfiTl_2X5<CL3)=1TP'X*OH7#eYjV-7K)^#v58feq,R>>]0EEUbH-)+(Gs]AT5b9pW5Eu-dKJGn#Mm-vs7n:Q:7^C>gR;YFSARc&E-ptb3Q8g7-%b;1=4ft4I6RN%[YAw9e.8;ka'[5[qO0otb=O^fisXmlgW4rvsle5_bvG4bQeOf%[E=*gj$_Efa92(r,H;#'76U/=,[TB>]7)[>9i:i9S&IKm2kJmX0N,fN>b%7w.Zdn+,bEMdinJmGYlo:kkt_#%t_a)]rqPc+Cs@Fn73Cp8#1Ide,h9Qg.:')Y^FP7vtNB*QoM$&)nB/3JAG<TsU=O_+3:+0n2]_L2R%83J_U[IFPaH':WHj0<ig42[`h4>'epEJXot:9a:hY._h@N[q#ggTYA(r#hFXR$,B=XL=4ZTDE<)[seoJFq7(YMV=NbY-.H[RW)s#a-><^<pCexU/_$akPLOmsT5Q58LPpK2tu.TWP,0nUuFv]s]xs<ch[R(Z=m;dJK6UNYLr2`^s#/*0LkrH;#j>aWF$vT(94B-nI!r69nBxQ&(jY+Qs59Mn%+UT^sG[6^G/!3'Q(33CSA/[@eo=uhL=S(1dS=G;tBI#Jmh+<kOZ*>da1RJc@3J92X+4$R8MIDn**bbt5b-7<[LkHr1Mr5H'6A8DRV2V%>g=2Y@>d!poam,H&cvp-)nfpc$=wXcafhb1hK!GM6`1C/:ifvc^7XM8JW,gg*uC#E-+S7lfAd(s*rCnbC$U$Q&UZaA%!d&UsP/N)wZM5b'7E7YM^a*JUC&vUU[S#98SKS^MeS("
    "E-p+%It$MQAEVG_$:fJQ0i-Qas<-sa@@BP:l+.[q/45#<_l!fHExS:R@Tq;bjR!r$o*)ko^fLS8&*14NP-%P!Sx*41NHD67hhX_R]J`r>RN/:`OKe*6so;#_5s_(6ZxScNHQ&;Ki=beB.j@vka*4Y'RM>#NHT%;/Y/ZJOd(,x#j/+J$dvBwaC/b.I,+1.chiMfD73,lB;='-wC(JdO06*s..xH!*e5xunffQk@H-KlHiU[T#hvO*,62fDC&oxaRK$[G^A]b=#*(dQx0R,r-fr'C/Gl<9BSZg4j.E;4e86v>o&qf%MOw5jpT<<>dd(+g(a4Bmc([8=`JxF&0Yeb;RY3e7T3=x6g2Z@mVOFAPZW0Qf_%!D'Z7/B0cEIM#&Txirgm+X.R8PM1b7JRdxpS(MKO_/!k>`;Ub%>VDD86o1FEu5b2R81I[Z(7.)mL7TN4Xi94fW$[dRmb@U=hKSv$;!f`b%F!FhAUkLGt<:rVnv<>)NcgB7FjXe^7=UWJ`R//lL^&bTCS-fcs3.a)>LTa0L)EOhC>*IsHs*S^ag=:&a%X8LvD7vUpvA:d6Fqme0eff1@bADRX15(X4<EonA,573Z(5TObXc(R$:)&@CT!KisoQ=_TmCm2tt#u7VAw0D8sphcMJK)cq%Cusg%m9K<kC<>fFqwiX3=l/5;p<R>eQM]x'/bE8H]R>=lLPhg/Qj2u=naR*SvinC#qbY:D0d>k-oOr@*j4G_>MV'r@w,MuE8*ZqPJW(i,APMYtaRlNFTF>aBeF5ow^GrYbx_BxUCvS]OZP#Y)Ho_arXdOp`H@J`[u+-(5Cbnrg&rb:':tQvu9cGn:_wT%<[7*.c%g`w*Z@;;aX#<p'pl)lk,;/'FmFk9NHI&UApFM,(BMT>4IdYqaeg7L6K7ZCUe!Eeh%Z/=CC$4P^C.62a`dPHkot8D_STX-Qc[s1tnT/QA2E;J&DJA1PX9lLg=8NH8dP^a[8_'7Bw`ObgQFVm(,jMPdW>E=68K"
    "%:q3mH[6bBou-^/cxt0k]Bvm;go%n9JmlgHPjqDD(uev<`i,XoQ(;X<OvV!m=d1NKt;rHV,lZt,DxOJcC(;klA^G338Q+PsbHcTROTf5=M!BJg/;jgv-rtD^9ZA*nf,cHETR/FTXm)r(.7qgr`gQLH:L6T8H;g1:U8Mpc/,cR-`u6,WqCRW+WBARlUY+!KT.a#NZs-wCHx%_#OlDMNB$j9ZnOidO^1YQO;sU5]HPt(/D9l%8*D!*8^GI/[1jlHMF#626B&/hU(`ZUJ]/G+L37Pl+P5$fYm,Jp__v/<TfMC[u&prK<OSU]nm,IPK_**63;&QcbRKYY<Gs$U)*3lM0sqjt>e!pLM(18w1P*TdkU=PU/sN'*`/D,ZiGQB^^Gm8,YmL1p`^3RhP8Qdj^]dJ^hHQb<Mj4X*XswUP(`d@mb02tZlM,:hBVt0<<i;pt9bAO1D'P^v0Eko4ADrWAW%!YWV:eav!)<;&;]g*p&@_h<x.MW,:88as*(@f,E:%@J1@^1(Adh!k._TkEpPabS0JY)m8+-HrrnUgH*dqT@e'6!,8H.0sbD5G[^)9%7h`p'Hbh&wn/]8h_thp!$_o+w!(^f_Z<EshM>Jk-Hk)3bFa_EQh;1f.KIpT<u%HFwvZ,D4MwcU/BF6rLN<PnV*YMEA)in*58Z3mL2%b@$/3%f;GIBYd;!lkPh3sd1he64A2)p7T`rR_uA/WNVAjiuTQO1dZKJHPZ=GTte,oDph3o4k(+V6uuBigohSwOv+0=kfmpFswFK/]-DpjZ[S8]RljN3+H#Tu90$MO.3)CqH!b1eP*JtVT%(+99jC,iX(kv9npfC*JR0t3Xf/Jghb6*NcSAY!F)aVb<_Y!7n#Q'ZJ!R8.f+oFTg8vOuOwCdvAB2.m_8V8`aC%LqYaWTZBk]x9U5lG:$sl7l6k5U8Z1Q)>P7V+%(Zg85rt]E6;=1I`:#o,H5#qWqB!%M]$_/xI73FB=:^6#hH8]iOh9o39^CM-]4-<on"
    "erqN&-NH;UXjL'%SFD1f=i$=iegKfsZC.l-CW8#wi^fSm^RZ,IeiS0[Wro%=j2!l5.*6iAa(=3Lpe.cj<eR_FDoiAbrXTj+76J-&hPMt#GW@Mkjnu>#hwAk62,Cl,[>Xb:P;Q6xn@Oqv8m4ks4Vfr_:Mk#hM9xY@CX;HV@&)t0dZ]>pfeY+mOe-_7AG5bccr*g`64=`RfseJNOp5xHA(GV0dZ!_pc^I-9q%,fVEEq3PkNi]'o/0jt3@NZGqEg#TH4Ji1Wj/dj3vJT,8B,Z8[LHo-MDsA6Tx/h`spwaZf+].)[dqg-RM]1]S$R36IH+Fo1i=]pG7^!HH4XDJ,)V;K$P;<xcTcK[q_N,;Tk<tfm0iFZ)+B)&_x=xADjUcOE7J;HV7k61rt[l2_Z0dkpDTSTElO3@XOhC'#w=i_`xbK@g*g'*ELFY*B;SE5oRPlE;A4QGp)ONhWa[7JjRc@O.[r6.`$WQNqBfEYPC^VsT%4fTsB;$_X@,IIqDN[VMOLE(WOGNnu2`['YQ7RYP&-^B4w>b/Vr2Vm90oWc3B2QD2.3<qLul9*WQ26-^s!>f:sO1+2JL]OWL1QVU:wpXY8[Wab&sK5fJ[UsU6%lfkO]O0iW/=e_e<e&P's_SM3:5[l0He7YOm>u5W+)+4MI8Fm&2E2<>6Fq(mSv2Y.1b%6p@]o(%j:1AK.7o2k7q2.>>)j.,iN*iv4d0<fW8Jd)m)Ene,dY^4LFDTAqjW1j:4BTh#TXU9:gnhYxGJ^L*)^q4I^TBx_5Sl,+R.sx^6_4qidaZ]I,v:>3[G@F'(4Y1G8gX6a95($LbBH1Bq-0uo56)cU-=gkcp`qD=9TRQjD=*JB1e9G$2o3@@v]oI<[TJTFkw>,n_4_G%<!_NH0B1^dWeOsZ]p,+=E^(J*nU.3Wn`1@8V0H@7*W*MWne$:/d-34xveHP)c8H>vm;mekFP2r]J'+VqRh:11^0Z_fc4CUk!.nBDR$ct8`=g8VVFK5Y8DE3vg3"
    "sT6kr:xqI`:#w)qHCZ86=..W-si;+#^`$Nh/*oOVM6qa6Bu,k+$P:Kf]%:lFG_a8ZRj9+t,HHRZnI3Z(dVPrEPolcAH@(s+V<nW^_Tq8:3%RBVGpm`PELOx2T;GHwj#N5f/I!m_PR>*<H'Qh4o(ru#Y,)X35W4Gd(@F%@JUl0Io$T=T=dDNHf/GU^[-3!IIwetTT='v-)N=5=gQ0Wu&cWG`Ws&B0A_9XTe,um9a*)NDEXDLoWi69Nm/+0*sx6hf6uh,X&*v/:Odw%%o)Vl]o0%5h7J[^S<sNQ<@DcH!XNn'U4VI2c4@cxk[L02eH;xn(khXZMiCb^O[r%x1fdFC7H8<AkW4*3QY2NC9`&UGcga<SoOs'splKhAw)]1Ubb6X%ri!TE_Ei'[0*jhctsGoE_ew*FjPohaRMAfQ.,HHbKsG#x;;=&,@Q4TM3El&+=k-=^Qi3T`-;C2M#ZBc)2M,N(^A*,S#dY-d%d]$Y)r0P+[C/]'i@*Q&Nn_.4:c[p]F0P(I9Br$IS/(:bl^W,(:dj`M22Vl+5Orv%'--N@Vi%_s;_eZp[(A2l'RX[fK(r`.D/Bo'CccJOkZ[kEHRcPX]B!%D0>*#.x2@'WLg)1Gn^K<i6na2WQn^L!u^hWLigPTA-U/PEOC]j'M%1.vwfHG$5&ET*nOvhOdme)xKn3(Tt3:R-VpktKeOi6p^md9p8n2J13a4F9sf;/NBJJ9D$*4s5A.T$U#:iGc%FUmOx@95s^UXr1j.ZYCW:(K^N&*2ucGptbg.>%$K.1`J/aA.kUS,!TLEbPhiBZIIhR[R`v79iHIg5OmN=#AZoWkp0*DQSmf2)/7;F*O_HP-AbY+cNBx$l2_Da>JR+%W.N]=#]HGC8Z)He$mSZ2*F%MQksmkHPOg@@aK'AnUDG-5ZQ=mp)I<*J`Ifg/>LGgscPh+f1$gXFpkZfM3:6VB[Ckl%gm$+/ZIP>%;>YY=1msMD:UKjma=en`n4ji(i+g5J<]WrkmURx"
    "$ew@F0Jp$Pq)I-#B[bB7j1u5BSveVs`xHV!P4,K:U9f@(B<RMc_>1LH5p##cZk@L3EHl(0ndIEKt-l%L9b@Bkhwu<<J5^CP*1ADSsi=Bh9u<3l[g-WVYf$vK*nCr<*DI<#e0j1>(@H)u@u(Q4,HGMC3ga^S88C*#OI7[!TV/7dVq;bEt=#t:dlR]S8S(t.H1^F7WNckp$&)Xw_cb_*]Ilf3@[TDIC9L<5s7plm7J_$BFsfO[GwRb4YgP3Ei4!xvVxh.WQA+TeRGuq>E5fx1_>BB)[qWXio8O3Y]R(GT,ctcrc]j%ka0qPDZLK:#P;0qJk3BM6i:X+:5w1ln'lTg@EojZrA'Zufn2oIi`n9Mp2/Mt@:EZ<W<omn4*E9SCYcVsWOomQ^::KD+TV/hGZ)81J^J;[7&oP$QC/pX+n$DLkmY9lx/E=YOrwjs'OsV13kNhOG$fE$4c1I):R.usZP4JU'X0ka<$B!,I4VxmEet[%GT^@RgkLDH5ne-iA6rUm4(LhtmF!_b-.A@3'sA98C;&w+(^TL<EOm3Z<YFqd9nOk`u^5(g@F+ILs:!:x'&YrxihE]la74s]!'A]2DQx$.K,'-`k$-.`i/8gv@]Uid*K,@ewA^PIVe3B=h9K7S1Xv-!BA.#Jf/w$c&i3hGl8CdE.E9VZ)=;BP3,K%c]IBep%]-^`11C@#BHG-bXnDgk@)+V1MYT^7>$>C5BGppKfC=eSPsd1TW9M.!(^b3w)EsEQ;B>7=n(g`'fY^bC>q(OvrRcv)d,J*M0n$eSE9Vw_ap5p8iM2>-[mJBh<8sjpm7M^4KhO6.SOhsCaUvxq't'!@8b,&mg<)hhNM^P0!-v9GM)k(578axMr&&Ai3M,sA_it_8=>YnYo0lZn`EuYH:JQlaT/Bl'i)U.Jp]F]@LGEVi[E^#/`U<fvTs0%,c8I*)7Z@Nq@=_Al9;k6T!)97[I3@90@&7!F!Wb-Z+io`0>-P6Gn3JV;(/8R]<J9374m_%!1"
    "nH/Xme.ua7(ZjxAOiJdp-aor+)9&+ObE%HS1iDl>Ma6W>jP'7SspAv0_N2^KZkQLeJq+<3hpk_!Sb'n.5Z`(N&cX#AJtocBhotHL.Gl=u2'*uPfcM0OM(il<kMw5$J!pGX3[d$B;hMqUH87BZ.+,IW`*7XGcYnWLFH+I/Rc4a#VqH#:sGH/w6sc5r4*/v@Mdn=pBujwSnxPIW7/e1d&bhk)EoRd0=2IQ1nJ(%^b4acfqC4'<_g;GSBt*`4dR*l_.2pNO:#$X3EI&NARaCJno=sALcOH_agd9ipRGKxkU96BLs8TAS[-Mm@P`JqkJ[w#mUp/9c^BZai2CWAmr1O].5X(>&Y`e@^sSiZedVevfG(=BAE6m_]k2CAPiXZSA4^hN/e3Nu^@g<-%n/9sO8XgDJe5^+8pp/4tH[$J5VT)A>hSTs9ZX_8#Zx6Lh:dCD@VpMGl/;9$'ZVs#]1$Bj)H4oZ&UZW3*I$vV;i##qJfe_2MC%Gt]-`*W(o0]^(cX]7!(A2>uJa<LTR@m&a*'%2PbWn]TQje'M9n^2T,HS'YIxqfYaAF$<0R8uLP5F8:jrHE-.79qj71V)qH%_F^K9gJ&Us^w5ite`l1nT-,fsBpZU]rQ^ioUpRs>,0Bb6aQbq4&%sU('@=E3D#dnGN(E[&ZO7'6*+MRMnr9W9.+qhFd^$1gci@[t^[;H8%v3VT0<qX_YOL66'=98b5tXUdBbj=f!jb9amcl*=wKeO`qJrH.,(PoUJvkhb#@m3%nZAPS!>(J]E&V+iQu#i.HPRgRVYpf8(*LH>:f6oA]BD$3ttS]*!R90S*l==->0nTD9(kSx719cEJw&rLxc:W-(1v)6$@lt5)uv;>jqcpnp(P@TZ5uWOE;JmX#sW1dAd(Gm^A.F&5'b-@BV%^t;j;a(G_.sHw7&TnbbeXjJn$cqneHe2Md;0n/iPOp:[r*p&/S_8jiIdZ'Po(B(*(<ZA8Zg@R5piAUHh4s-/$pp0;.bmCE>+,UYY"
    "o7*;P_N8x1RW0ewU!$f;[x7]SsiPevghbcpO+E+8OvqYd,GM4GcH*qm`i:$@og_NuR;ieEVRT7,D-gAt_,WcLs;`#FR$0;g)T6VJXY*H;ZXRGDe<sv+Z)vT>.!UhRsjhL)b[Hw3;hi!fBdKH9A>b@OmY9RA;;F/$FTMjXJ`V`b>(alj.0ZoKgfrL5g8*-`WSPl:/_4f]n$.T]5p2d_&8^;iEb'SG-DRTvsq#!+4s-!x^8*R&:^E.2Sw(vU8-<qv>u!o=<rTuAOm)_#,dZd3rOX5$djY&`)!<mQCHFCrB;`n[iQVu$3%n/D1Ne%SMV9Z&mH_tq.#WpL4ZFN@/T$5pJxxEC>>ZhB$dLCs/5QTP0ohlVP#9-+W9+nwh>Nfb3'[67'x$U<OW>IB.%(RU>hjZmY`7SG<-7wZEv`oXTXbV0hp+RQ5cu:G0QiJ*U6G%<VqHr%Y%$Z82$-]mE04x$WoU+J@)g@Q.ZkvV]11x.EV1.3P0nK$XO#Aanrd5ja9a3;f.f7R@'p7f-[go!$IL1B;%92H0Bk[8Lk>_T-xr)a3f5_#1dO!LoJ-QPM,>r:l,*;QoKa`l9gOEc]HO6sP;'w=@CWRuT%<*R4qIZJ1k2<0@tZ!r.E_%i.>P+x9bVqLR.2/E@Qe.4lO@xt_0r5@73/27:XsvE8/9D&A$219s9FLd=>@gdqx3sIRj3$<l(XI!$_Cp2`)ktPqla*kc)4[fBY]Ho$kd!M1d5R'QNm^YK.qVR)Tnmwi^@Ej0ejP<qC4^XEIG^3gx3`##Ya#X29sb-:]D(BM=*9g*MWtF=]ep(bHEIGf-'Y.M_+fU.xFW=*>)Mt9ep&C;.CpA@8hvAiUfh&Y%IRK7MtK&OF]8gZmDCfVU2MMif]4ucj4.)Z35'WEosT[T>bc:T%b0wZx[7b&'t@lJd<2]@]F,_8_=D$3=S+/D@RM,HLxV*nDs*si.#nv5n;ob111D-M^*cJn'b%EiIr#;b%7nd0l>HrMUkhs)Q_(W"
    "_6p]'[4137(L@^8WPZiU@*afnck8H5YVl'xr[sVlC%vI1T%1(h)#rV>1'!KGQ$:K;F#(To+JUJ`hi'^-3Aw8`1[^vfM&&E=,fKqh=O+cd9gZJo(k8H$7gq&8/xVI)s$M@;epW60F,6v!C5H=.,LlqUn:-_E/fk;lRKCQTSNK3KXPe$udnk@=4^qShpn#k%C,GLKjMNm73Y9b^dVq0u1Ync@2aoTHg!RB:hb[s1cCxd^f+eYdJ[ZMYBBN)L*!fh=6pJ$,Z[m7hUDqUmi6mhSt(M<[_o:l30@l/!Gsf7F-_0><$^PCV3(xK9_''t2S(V;3lePL5$^su9^4b[L(iKU8OeW[5kKDJwhErkZ4QRP'qBbqxE3;rw*1H5bmnQ(^5sP%,i>CsKOi7/KEk&VAdE+4^Vi$qHeY9iU]XU/`,1<e,dDjau4B2$`'Bm)J@<0,m-^xtO$:U#@S,-k>EvjkuM6KZQC9>q8i;]sGdog':Et=-7P&X;-T[#@Nckqdg5WE#iQlh.+H.5'hAv>!bn^NC#aBRJv]G8c1WLhC-SB#X!)HdI6_JtCI[MHuABDXPqi>!8o%TMr$ep4.mpqI,nME%Fl,bemNZETTG8N1]vfTq;RH1UKLAZ1RQ^:.^s/LXeK(NrWaGiG!RS@90*97aac7HNAOofqT%K/0.PAw:ZEgOT#if9`=_02ufUJ[abukggC@.FegC`!x)#po=@&F7([kXNsO9hF>_u__vteq_PivOZUO$kle/[dRa7=3:3<0&UI<[RTeRJm-C&T/(Jnje41^Rca0kLF#-,Eg;4nE%@[$Ee(KIh%:&!PO[#6(nBEgFiIap>fO4x9QA(j^G_Mui-DLg;$;$eb`cp6WG6J(iJ`t3C,.LDTnksRW;(n:o'QS>wR*FAR>GMM^nVHE*cRskZ:ZwGVV(_6Bnbrnb8mltO8=gK%2Lx6-K+[)sip;uEtmsfP.%Q(j2tem/C<l-'kS.++3g`k;dl=&aR9XJtRFuM)j2,/@"
    "cw#+V3X5^G[/HH5Z-id&TZ%_Wcl+HU2':WAQ_%oCM!O)0+Hw<A(n+&Va7Fu'HQa_,<iVCWF-^Wu)Oi4HfF`VREdptQJq*bZTWlAj%*<>Ca#+v0Eh!]_P0emPlkM;O$:Tg/e&#Zw:lCxCM0$mn=gSEE$3+Jbcrm/WFU=ZJTgPW(,d_Cte$ZG7co<F/''Nlp<s*O8B!u>$i3gn!A/uk#]r(n8TnXU2-$lIIo(A`+`(0)CPDvG,<edwCVmii:%[,6F3.]x$fIiM#UE:Zd&ZSK58P7G2eoqf&0BOLx=:wg->Ejm2%!kqa^1YEd%IK<A@CxeUm*aCRe9Q@wjA3Tf&7f/R@<5)^.vZ**cN;8,29h=J/Swo3P*JgxTVi-34%lx%Y=T(kf<#%WTu6euA_9aD)0q`TctJ(l/q_LGZ'7>IW.pIRiJS9/4s4CO:>!h*Gw$f3UTZD5i-hJZaA7RDeY[>LM%OBs.!]DZ#h1qg4>H<rS,:K1M:H,IRefl%/JdZ1cam1m:i=7QM=gtY>Iv:#cq^m,`$PV]Y&%r#BkNj>X/Lvdo!jGr4SRnt<;/oYGvht6AxmM&rWsV><51q$QAO`rRcYVS,K)%Tn3tVM6uP#mQ2#+t@$/rZ+,gE//_jPJ[5an8e/`76C9iA9E/u/undona,pIUP1>NSrJJklu.Z<cu*'`S[b,Bse0%aQoF:A!0Fil)k>(N(:/K-X_;Z9dsWF)Yc@EqQW8sFLT4VbQ(Ya.q'O^kYQ@Bf/$d5RK=782]V[gu>.JU8S4Tx</#hLeM*[qx*8p`haMZ4U`jjP&6fsMWEs39sRJ2!14+Os:6pli*IE>p:E[in*R.gct_%MVl]3D<=kx3L8,g7L49ipdVo,U2g<M>&gGbY+HFS[r:1;qP`)jW^RLbgZ1=]i:1u+1&dAgD=dB,MP2JR@A)*W)2kVQ4>B!R].GYMEe<q-0TvjUi&@mX3<5Zof.g@uP;5WXAw76k2cNk)6uY#j;wH:uBx,&%j2vLK"
    "o/keE4NAF'SGi&JJX8./@,GNRcxNY@`i/,!;<QJnUcO%[jlWo[3)u4Q_eHj)$j3obWS+E:SD[8ZO/jtW8GJQi<8]M@^$P%2Z-D_6s0pi'C]5K%&ax(P<p#;_WQ2F>d(>#vbE<7mFFO!bOiA6)li!MIn9'x8_],h/egJ)K9v3q@*gESK.airE_LL^l&p'@rR_UgYW5pRWi5`:M3'>iXqA*L`RG9Y]TrIJiX`tCUUe]]9Z0Z//:Eisb@_p4>rf0=WWC$Yc[g$%POefh8iT'o_doqF^ZsD$b&pM4KP;`*FmiAY_d'KDv<Ts&oF:<x$U,,9j+iUQVs1d-e7/deS0m1CF:OtqtZ-BDSCiI%Za-OpK2vU#WTQo2PS94XVtK5RA<LDSVEZ+4VRWmqxhqh3Fmv6p]78S.&GaB,!9ux&cVpUVA)[w<!ep:UO'n7%jC31inn+,4(nka*i/G8oq^(fmgEvdjAhX!4M#ngtaheGPY;uaIJHG$^pS=]&A^lkIc^Ld.*']-lnWe`ZmVo`O9rf0@n^ij9c'&uf'G_:lkS_txYs@E<i8=bdu/`XY<ZJ@[Kmd*!]nk:$J7E&&gqoGi%Gp8@3Wlcr[T$p3c^ApWpqOUFARZbOUgoWE3s[abj]11qlrN^,FPC07ATVrAu$&+;QYTsAfp:T;KRmwa`*n/Rd9%B#*[vs7fGDSnMJGM`mC;3iYIPR%J-2aHMFrM18J`:Xx+0*]e_=<6xdhu+vI/$q(F!i5:+cL%7n&Ll/`xSTqhPOT<JjU78,Fnnx)UBN_5Y#g%;Vf$'An7$QB&6VZcI2o`5i`fMR:0E'KAO0'T[-_,XJ0Zv9g2l8HMQ9lO^gDkVm0%]iQE(w`)ZmT;K]8=P4D@h-DQW&sFhj&4aw.N;<1o(JQTNBq=6Tii-hNf338G=q&CrEEoA`bT#S+cXg@&dZgE<]dcWJD^dndgA+o4'kL:>/s[N8T-pnD&^5[]UhcKXqG`NGbhpvsr3X.VY:k*[FBe*JG"
    "]WKJa00<tqdvN-)oWCiAHTg2lIPJeqEf(aDmgc]i%LT0nEEPY+jk[N`4eRT2X=%Mhhm]%7]fmauZ-S>$u*1>k/EqcFZ]8/6MHwi)WpETLM0UoK;AYvHp7SN[7aD(5F7.f%rtK)Z62j%;LMBVgsS=#u*LvNm9>];!R$bnD(g:t3X)riwkM0+Pnd]wgYS)Jo&bA=>7un>#mafYZc^I&J3G3tPEKTubRM[[[RaLKlrQR=f1vn^r$sVbCW0c-6Wo'-J(g%0Og_LHu9SIMDH4bXujmB52ig)^b`u/%X$A>4TZpc8#p!I0HswDg$_jCU;gnPeQC5vgqY9<nOJ9cZL;oFG=.tk0/OhinLREu@0.TGkU`p12gsjVe+W:JDJlhq9f*Ku+8..:X4EIA0;@D%p'ou$a:ML$WSn,$*omo[SrK(NPbBWu19iPOjMcCmg5Rkq>G:^JOxkM+]r$Avk5bAi&Af:X^WHQ4@+(Reb+>6BD8g$06Zmvl-3BDF.4)ck9!Jjm=@</VED(sYeD6.c(FUUJSfcr+RV/8n@B2LvCuM6/t)-E:r2sb9[v4]*;Z;JG_U]MU%KgSRjqiWxd'b84c^gaB-dJGwN=Bu+pD4,%L74u-5v%t<`bTu(WrW4`cXY9=Eg2(v<,;u`CRUTgki[w#2Di&wdOa9K2DiIskddi7hgj1ADb^K7RsSD_n-E:#_,E0c]]*OL^-nAN[/d]E).d9293ZXT^#&qbhb_EQo*X:>oxGm!D`@g*,Z=Lva0^_Um#2#e9vgp;Fm@NIU2hr[mn4,_ma1u=VP/p@p=UUawLD5^RLEM0FEil*^-^Df$sE,Y%tA'cXYd)C'237-n7W__Qe;fgdxc&iQu,2pI<CTNh*]=G^/'CSuMb^d-AZH!mSmnwN4[2F<jpS+@3U.8PS)6!@jWA'_&5r%5]&d#x[(j:O=od4Q^i`q1;`dH$HEv#-2Z#s[E+N$kWRd]CFe6&A>f*BqH@U`f`P.]-PrJ&Ke3[W+<o6;qA"
    "MOu4a:iZf:t;`r^072=>[]6HFOvLcXR$3YNsqGDncN!8#^b<B-7Nol+U:vl]%#pbl7387_(inrcWgv*HYM`qOmu/jr62WT:;.Jh-.&*^/F,*YAd8+9w1(Kvi1iLkSCKT$l=L!)oYdkYd0d#v3R=Dd0A+%XQ(mO(Go5i.o3.U2F2Vl++M=^eB-&7B49TRi-88`)M)HGn`E/RtmoDNqXt<+a6,sVEvGOZG*CR2^tAF`MbiS+`#7,]Yx9m`+1MAXHChXknsdnYW;bwc0SgdHVHOVu,'WS5Vh_`gd3hhHK)[9LC9>[u>rEj&V9d03G]gjCQFejoxFa&)&uWQ=X>nkJlB:w;dN%+l,Ids#t*-F.00_pgkGoO#FXY6O_>=J2c7Xmw-pi:Gu51esKK^7_M[M,shDEQ39Cn^L:aivN,01MH8oFO1sWl/EE2Yd;>A`k*Hx([5ZD<PquW=0r!k3&vP)_OsmLP&Nv[8,:7dF7mTNd[8j7<Z4@7GU4aET8M7hSDQua$C^:NXRKEKG;+NiM5oTdhv_I)ts;MU:qiV7e;MVXDL86m=2wX9mXkZu.@=sdq^3IkU(C5K*NbBbSKOvt`xZ+(O83G3JZ,^]r4)>u)^oxR5sP6x<7DI*@@C2V[gWvXC2uY)6sa1N:Q26VJc:H=#fNtoN]n7=`w/143F5i>:Kkn9Q'ZcK8Qvt)[nT:cZj3S5Wl>=_WORg-.9BZtSHY7>pbj!=P#4`Df,X/NnlQI%TG5IrX1#5N%vIpOB(CVnT#Hlir*MJX`f&`qE8xJ.R`I^6FJ-(R/,P]d*6bXS$YcZXOS_i*qmH5K21Dfba2nul;%&Q%7C.KL'1]`=74ro2'5.ZIMHjJ`,eWE/$W5s66U-*o'5.BAMHjJW,eWEq$W5s6!Y[P@';w13MHjJWg)U!pRV;)eM:&L(G*^=$cIDBj81r]!FW$ehJNU($>J(NC)*='CbZx_sg*k)p<I:S['qL<dDflYj]<nEVg`)>E=*WlMkL5c'"
    "d&X1Z4UYq;Z%X-0P1.wAWW5sSmnQp`71B]sZBdvBRQ3P=@ettK9>-):5qgd-=`/Ar@N$*h12/P]s[([rgLFTN(3&xXEb9Go.$E%$.Ld>=9W>JuR^WQ/Jx^.mRimgm9Z[j&4[eb_]K7v&H*dN&iP_hPXRKb0Bg#tx[@wB)Jn9&=m,F3=HYRE!=D'Q2PB@`SEO%VTir$)7p+;9XdqRC5E=>I#<lYMCYnvEv90gMS36huPS7u%kGf=hB@&93ncA:OK5qg7H&a-P):WhND.'&;)Y9P#wY@ZOLpa;[SELu;omd;veSTKSMX%;g:S-3(r5G/5/U7I1]IjNevccO@&0PYOD@qr[Ml-%iM^Co*7f447WqF4<8U=;[bB's&j^B2VNb(W2=Ew_JZZ3poe1TH1i.>uDXZu01c[-X`%RTvU!U>IXxXDE7Za&@f6n<td2EpOB%@)')vo1O[vWAC@!<:JAeA(AcDjYX,Bn-deD9j^f%11_WcR+:'S*3mVt3Y7`<^RmRNZNfN+BdUOol1+L!RB;9r^6iE/pqNi%K+@<(i8QERHSKmD8P,#Jg9D-lJcV^CXkC!bmY9ix1iG7R=ao4qBu_e4Tv]wJ)G_>U^J07R%wB+vESO!.)p@Kv^Bm;s4R/h/%+'Z6E3f*b's^3%^BEcea,$L0dxU$.C,A9i-d9d6.Fe1kdhgTB)8$1'8(Q(Y*8BaU8g#T;:nDu^&Sca<OsVVAAxuX+ho:!f2@'&49Ps98H8AbBkiGQ!TeZ.n0cnrmP)'O*HCW(vPM`aM-]W=FbYgZm:XSZ^<_*Z!*PP$Hsx7'w4Z`6R9OtFoWl>SrS(7#'NxawoUK%cqF-1=^`,K5$-dBaU%FjvLVv[tj1@2FKWe;+,BX)[EnN=FWa`sG1[Oq!cR8e8f3P*NSmJ=b%8eU_b=E]nh4x6kMVW&A&/P*gpcVS<p[L#!_RTMb`,`M)_c:)<;YtR/7]sJ59:]r;.UUc9N*':j27.@a-g6a=_UA:run&r&0"
    "n^&NMg:([_9n(X-<vJQSA!LtYRdSsL1i;-`($)/SRJ^)DW0T$u2k3LAa-OK#0R79xRWQPwhYT=w#hDIv9KSLIE=FtQC,&#/U>PCA=V0TOc@-*3$L+K)P3vf#nH>/asN)p4<*u.i:<7SBPOZ16V7hT6)@n(*ZsC]X9m_C7P-b@NB&@Ycs[N=4e2G[BFW,%2Z*(56UR79t4qN]X[p7w62-;c<2I2a7oX)*=nV!Qbdk'=q1g1%HK=3On._Vo.i&-H*/b(0G[<w5&M3:*T=d6$P/DTZ:4Yuh[e>!06EEUFpeC'jvSb&Eo]Ff`j%9QUDEB:4c-$o`H)xLnB3)D'XZ0.(`LsMTCUX,>#_TrB%7O>btS8hPT]gSi=>a>nI/,>^RcWrp9ZjsFvEW)nBlePCN3(&Y)drmI(SH6DbP4-TLiR0f$j$S'<5gK4fJIU=EV(u5CVtfMoi_FCK]3$Ot&)>=UBo<`VF/Db1iWf;<_S/Vg<enM+U(4XQ,Fg4**(uOv^JJ>>&+%pG@mn6nQ-Bs9>/>>^dn<ql0mh,TM6gsuX1'_#U)u,n7+X_b2:*h#Jx]_:S(9/Nce:1!cVPqI^8UFBC9LQIfnC-c^X2@Sf-U^:EgRX-X)(S5Ux[ZK_M^3Q5k,KN[B[.]3)J3<T]_9vdYAGllWuN1%XCw:H;Nd2iXAbZs8RA&5nb0o9BodsQ_YK>BXhP;=rj&IA#e>GQ13L*U/OabBX]Ze-Bc>Qdd&%KP`I4kTft1%UsJQF96Yo7<X:lTo7VR=H'>PXmwrgp_]EHI4]#.)2vb!B@Jf.EAB6Z4e,bQH2@.9gRW]>6O^Wg]jNKMMe2O&M]MIF'F:>1kJj`<EOKPg(eB%!d:h(CDR[FT!P0s!PB[P:0TNXF79wrgdoVK<ZP-Ev/ivA[e.SCT1ctGhi&*XduOT-2`=e6,Z#>9`Lg6Tdw0mgY(:EHK0>MP$v_[-Hx_ZHnRd[lmRHPT5#jLm7X)Z_+r_xOYFZl;ubHTIj%=k0Dp"
    "0@7>p9K7_[pcexDOf&A[VRM`PinQRgA;U#u[K5*]HicTK's+GGmY:=d/Q]p'#NJdNQt(OkS$slPn^&0sb%>>JYl:*KMaW+3S&^RksA7@:;:$3/&QQlHTjt4CC:B9v9!hi_a0EuEq%+R+C9qZwWOHtd>R9s/_`ET@PqR:2Mrm/hm,<Ag(m[Bt71TDbeXlW)EEJt^@DB3B_FWkU+UF.,Pb*eZRx18TWR!Ih4qMjF:xY`i;05>3M:066k.C9p%SnpV/Om92F*r_lUdGl8BUEr/d.bO$dVh0MQ5'8mWLCDZWSi`@nOEiT;10M]2Jl6uM,aO;C8LA:)9pE3f9HKTO9nsUOs1!E>eKQ9i`8wj+GSJpoqU2j@'ILxSX13&_0`VkZqUANs0'o/RDd'Cp;8h=>6-ja1sjq4=4n1<@g7=BSG856)VY7Jb[(U/P4R;0:a`d<VQWa%nUVO$`k.dl:Ir43Mo!X(mc><)>7!j*_jEx`PlGEjC0<coA%p-A$3Q^P<14w7g`sh<:!;]fD7/w5$Gd0R8J8.nY'a-ROpSQK(RsWu_#^'C6*-I/;qI24R`>:KX1nnQCvr2;4sE1u]>4*;]xvQ$AC2.K2ptU^8V_GY[.K^MCoI`5m(1s`mJxIHUx;TQ;qpeqObXPk;r!F,%ZL`bbFc`fZBBvn=S^62lhupmD:r$>hfpB[DNWIxPF7c!V8ff29SX^mf%012QAu+0Ju*m,)U6]c8_wIMaBlk$;[#Y6TO,A0+bjQkT(*vN3S&8*EZ2R.Oe.]j<0pCjHu[:Qf4>tQ0ljwROc=VIj5ZE5S6Z%=74vAr4DfR0R*P0H.Ef_==,G:G3:#AGP)O)PLgw*W.s.x^%08gi2;PAo1]Olj7Xj'2B$IZ`*hm_<cAjtKGEJCOGbhma@_'8I9]Vc_<[V+dZ^2(-Lk9`,,fAk@i3.8K5W<O!HP3mvF42p`RVth*n5#=)hVcD7=`Y3]Bq>!g>,gXJtC,IJ5^t$aos92L=7hsl)57k:"
    "S/EoGZeeevYa0V-P;Qiu)5)q[#L)R#^J2Bq2JPXu`dk7G@+^7ds3n[B2&p%7d2Y:7<m6XrC;xkMqvmhU8c_RF<dH!M]`;Vu;5$UnXR'pScMmkZ2=UjTMR_rV+-D5X=0q6GAM`jd'P^Eb@2)&KWlb_`_8l2uX7p8@1Za^XK9U*mV>[E]*SUkCa&TeIpEdniLh(mmA[goiNAFcZfFD7Kq$`$.EL][KUmXrsi_F,aZoxs[')62LHN5+cVZ6.G29Ub]4uRBVF+q'$P*8*WA]Tu'o!1YVjBk8OZ_';tEI4)U.&um2(mo$9bZ!o%^5xtWPTa%;<0<:%d6Gdk^V:5N&H%fmRCck%-,Jh7i+M;!`'ZM0%en6!T]1BBW5j]MDXj'0a>X/x]9HX5@NDlNg=mX3il4E%5_:BC]G<b%A(%OvSA1<b^C^Xw^Hr*=H2VFg@2NgVjn9Gf$d`&;[WWUfstbj=VkLCN>J!^'83P@YY[]_@f8T/>C/Al[l-kbv3fntL@4.of2f#hLK5_,ffDCevE$cxPW&TX[r%7vfCUiB'+Ml!083s@;=hwA^d_D;5MB&'0kjqbM3RZQ(g=D@B[@h*d]`Tl$Yc>#.t'#6(<%J(IT**msJg,9p.awlI#>%iaj7mNWqMmN'#48TU@&C'G/-F4C4S4-31x>1+CAGIaE/neOhb[XXbAO%53I0_$M7a3UiW[tunBD6^bAS`gPbUcx:<w[-R[>wk.(wHv4P>()=OFwA<e,P),-%&HcTL_)Z_$HT/T+#^M%TVS.Dt3:nf04X0gE4]&UJJER[vaCVUdBMn%HQe_c^Gk1i:hXCkedw)4JX!X;N79_abKDY&,*YK/6IH@_w,bsT^%Ke&W+O95i%eHKN$OV5<w9ooa+v9js1X%J=u)K5^f&*/W*'s@Wc<3I@4IsJdYOWax&3e]e_*.hncK7o//l1lC8Kh(:k^VS_P((Wc_H1>^Dn:kBbo:l>WZVRR-YsxKF*a5gtWG6&^8C![;3ABClP"
    ")N:,^dj6+7q`8`aEZ;71,'#GEs[c'J_Lk0X[:gggEb50bUUHDJcbNi]3)@<+rMaRCCaP)FC$0`]mS*OQgHN4fgDSnqGskN-'Uo,+3Cc-e4^6U#'M1_9J[S04knEk&.o_.99exejEM;X9Ew%)w@hOge3<)ZP76Wu4otP95RN.iHXlbPf)[v/,4>19xOr*BFK(S'(l-WPI@,hki^J;U_0xgQkUD[7]=*gct^P<fs=ZPA4rspS[@8,;(UsNmD3DBIbe4@5'rmm;/RmjQ8X3Ri:cO0mI<L,pj2/&2$@JrplF,o^lCd=m0W;Qce;vU2]Z#7:smLus-s1s]o4Qo0-gFBArU:XcFjfR;'$^uHN@2be,i<99/P8$.ao]6oc.Es(s7O7tIZ_L*ZF!vE<g&pil8PLUtdoSrbpHB$jMVm*Ogq=MxitvEKixXutFdkUdCHO0so*IEY*Dm3[_)Oj=(<n&M=,lZ2[HI,VmgbR+_hS<o:AL,&Bu5F4O1bt+_#8[;[q[J1'BVO)@cfCJTZ.MR_G&+QgdiK`S,dVs@CXEhk0+RQD<'>(^TFGj;dx3dR>u>XB^*x&i^=`]4=s;*r^1QD]x43%n,,1DmtcnT7*A.&=D55@GoE*lh;^Gfs1wB*4Z.^T(3:ic@[fx^+cUA@qi4::4n>1k&a%Y/OiEpLXf(KxiPPV_k<r`:e<DQoZ1M)GW7;E7$e-Y@7HYeL]XCVD=.A%6Z-9Rb^lFQ$5WKcv;W[p_Z8m[^j8.X9YG=bq85*[tgSN'AM9p`^A%&^=DuSio66.EiQ#x.[ES2Aw1TBprsEaw14s@B0;LOefU:%mIkLFbhc[uB2/=Swmh(v1kQt'nnUs]Rp%)8iO3/a+LfEMbtTgPrG,Dk`>4&9ZL4`;-jhNl=uJ`(i&UreTd9Z[i@^1=Qs1101/@[g!HhpbP=$,ql;[w%=gGp->MJgE/+S<(uP/'l*@853[P9wn@aJc-J8l)YHO%Ee!+7J6QLF820`F4*5u+G;MM"
    "t`&fEd^iSi=Ft%LMUXu0*3&M<9A_N`6s[.#Q19;]M4$$.Y'ob,e2,=A_td>&;@*')H+5VVm*[V$_S4m9b[<XVEKY'MEL38]hvl`o/:l#D4ZO:vQ>J!MBu4E3CrxPvdhI!$a<Zf=2wJBbU<@`$F,$$Hc96PR7G,5[eJ95I/r*D[p<(!aX4&O$3)60X1v7o(Ol[d<)t$NXnBV+%Tah7=1wT*FO-F-=koDFo6x1XN1&X5a;MBW)EZ$le@DEVA0)r6e9R+MQ/`O%$E*>3/QCndLobL$%^MW0k;-3ucOVc^Odag,St;rMM:i>0fp75%AJQG-SVT/3>cTL[N^^4/QTEW=!H-tB=.DtGX8CGk_8I>2NevCn7Jx]WhBXl9,cSZ44_QU%*FD8qLZ_AX,l0HkR)2k%:YGU2BP&WsMGtTTik6`j&.i(xiUN+%$q3`1;:,6,YT]%eo)]EnqbKiT'd^-bL7Q;QiS%`Rk#h0/a2Anct4!Q&EJUU$)Z'E]1#axk=9eoRL(OB'KJji6'XOWGusqHie8HwnC[N+bk=WkZk:pfL$i<=XUYe:t+QN=$<RX2OJj0R=)$%^qn_3Y1;poih`]kA-BhqRiLs*9oA2'(WJP_3XmRMiuYn[$p<$--;CUhufF)umZl<vk+iSDhu%iJf>hfDrPb(RcLk-Zr$mC;p]S$%IHH64UP$1kWXw@$OY]f<LXh)]3OpUj:tv]:<>UEEu::>,773if[Z'9lIB<<-MlGRMX[ZUvpv5Hbg.-7(]@'oW>tAJn&)8l.do8X5;LMhLkCEHN&n,M!/1sD:^=kN*g%g7OVXW'nZU'512#Bi8Q]5MVW::2#3CYZP[BQJU%SOWOC;.i9e5-4sR5S<nlO^OsLsknJ)f-SvRhIbDq$U]FDZN8(,hJj8,0P#h3!%[2`KQ/QqP!WS*SJm*jMhhvOET9hs%L;YZFQK+M)O=gcA4`B*',f+efnFn]jWF!n#),ip,ar_=VN9gSI2q'[kfWIN>^Za!Vs"
    "Da(<q83M1>]u6!*WumnWVXQ1]*/g&$7o::Rnv>Ne7U-R+@#!=uOKk]!<EIdEf-DirP)tks=IZPT`;Q*/fFF[<(w9g32hwb%(sGT-j8YlbgaN(JZ1oSjZ#xhqR!tmXs]D,>.15'd1>DCCUH&Wagslj#/5:251m-PNHhSC1H:wx0AZ1g9E239S_LcnNGB)A,Jq$qjT'Yd'-YE,qdZGrc/pEEV7+5$LXK^n54:-rl5bf.Xod^m7JxJ_L,_ZFFS66,W/HbjnHB'N]MH``x,Ds^'e-1;T;c2HQ0B+D'`Hq-aVVoKhdaix<]'(OR/*O>8JjQFX+lic*$rU1;7'FHtH50^A@[/Fp(YS&7*6GH4b1MAx(xJ;d=1!,x*6Nw&I3JhO<TRb@PQ<gFLuTL/@'OcpI];0i5]0N)%gLNnMrTq`Axpm=tn3Cw5lx@FQ$p!rM(x/Njg4Ya*(dU$7Ha.@;ZPaE@]^fTXPXQXo=^a.hmfTEeL!f0JTk$/hsKlwoF1r74N=g2^S65(65S1R,/ag()[,^H_N+]&1xlFj@_o;@%uuG]j@^IJ_^S)%h@E`3R@!IGX/J^0e;90:g6e:iqDF/R:v2eTBaKh'Y#d);g/mf6G%@Z$EDt$RiS5*Y>a-H^^VZ`TGTEZnU@r<>p$tw&muB>DVesaP)1Z,:5*F&pfwc/!S[+$`4@j#bP`vx=OibDFjSY3m$^+eBcVN`j'O+.AH54#ITWf,[/,c72^e1C.2uWaaP>Y>=YIKZ=^qafr=hbdAGS8tCM#'G1Z*ok.cHPg7:&KdCqQQQj]X^uT0jI0QDkv)+ds0hZ<sQMo2Sd,'iuIe#$,*Fh.:=1!r=JEjRn3KgnHpsR_N-4n0JpOvI=OrJP)J3r<jW:,4A=Jk3CFru[siubX#/,/A@W=5$IoM_/26c;G6l1W7x1A!SEDLb8JNWN3RxavqmPa+WP4[SkhXm3#034J3:O['OtxtI:BW[RCY<kV=HF&&er!5/2!^<p=4V,x*n7.#"
    "sToVq:d(Z#gE:K[:^E`RkM-m:SD8%K83CcqF+>j<K<ku)gx/a7s3#Q7ZVbs@1x=c-HQ/6W>D!Red/x*M3,O/p&o,CtH4pYPVm+ZQDu@x&_s$Juk2A_1[&eFrRw[,:Dpldp*R+ZbixI/r;hiHXCU*vVh@^0i29T6k$O2*I:kKvIQvJUG.*KX!e2NeV/q+W:&KM+<a&aD2q&LLRJjh`EkN5n,s[N9faC%M3q&URSJk[6PkN#b*IOgf:a&aD2q&LLRJjh]HkN6/4IOgf:c)5x4G*5'IU6BO`.wIn8DYK'.7/e,LcpJ09M@rw=Sw(o5##A[/!>E(38U<BmR*fE6@cHWWY%[O%8VvJ=C[n@Mk>rfSq##^]`E4J*kTl7lttfXpa&aCHq&LLRJk[4wkTlPtJi(3>a&aD2q&LLRJjh]HkTl7lttf_jHlBDE8:9HdUHdm:]VDwDc@#QOe0a=(&FePm3PPTZfC=u9R,I=B`gT%f[%tBjW],b^n`B3!Hu]HQa>;UsX[(jNfrNop]c<V4EmeVUne+:c2AVsZFGe#qMO5G6*j1L%dYh,^_Lb7Nffx+Zbi!$P+.<`RY9);r88m&NpG$W'@Fa'6kGtps.)iOqfNbjC(&[,!HMOkFC:.3.oMZU:gDvdL%XM+@WB-UT<U8!-(nOeg;&kL%EtC60M7(r!j9a+0)]El8;;ZLnp([xSG_V=TX0uoM)*a[H<,`J*F;12:ElF+lVpR/v3Xk@m_anCAPS+wdJO#lvi;7ricx)'M;#H!2(0((SHCVE@T#UF_Xg@>j_N>*':ua/OJQq8H,d%Xd=]wb+Z]/S,12%!)Gm+$5AXK];),H!a=XMj:&84.cM^PIoj1DVT3Y_IqdqH*(F9%`$^@X%<>GI'8t-WxWYfp1pegK4$ZTYxI>*OnC$C8*_dK,19FT)]9Ru2p#Ts8RHMQ0L[7,ND.Hl@4RE=lC2,fQYDd>*(`:(&>7GRamLESAO/CU]5d$^=iS66.8v<U&Y&HH2Un"
    "hRe^)$,`6M;#CE=<U#6(N%^@@WMaN>(<rr9_K&Co],_j.PBp7Y@epC-Nw]BjcTqTRE9G8dK9fw%k42XxhwUZ50gqI.[>bFrA1rG'.:QuU$fkbPXYNYJ'3mf^M^83cBA][R.b5e0hcN>Y1199CM06H+ho%>w(m[Z5<=7V((wvpK@CSeXX0*7viD0:Z79l2x'#bw;PFgL=Aas@je'2LZ_b-XQG6h0CWF-YNA@F#1(Qcha9ejOipqH(uZSX@iCVD/et-Xmmg3.0^''t*1MNvIooaR0hi4m=V^LLd=oTcwu@CJn*G4..17wOX732+o+04b0*M2c:0<MHO3(s3K3f-fMApp[kFI'Hc*n>UWU^PrD]]+lh^=E,`sEZe4],fNGZ$^`wsb&ng]&r2bbJGr:QAvWvkcwm%Lb>ZKgs<.OHM30Gdp;8XAnAPEw/Hu%b:0T#sEO2KQC$-'Rnrdgt62d2k1[6rkQwM[x-d:oS$VL^rA6T+G&*3KBHFGW6kf)-r904E(j;LA4=(N&d@co9vT>&WtmY'*47Ob8B=RK^$7qF)>UUP,)^UmH$5k1Atq$dTtEE^i;n(M`Wd!.JQcrso9&o4>@Ow:BCjNLRts>e1.`)K2ps-TmPCB>[tTXPCFiW02/a)orfeXfo-JK#Kn-)$Jj>S+dBcThZ_G78hkHpfup's-kKswj)Xa2J'qH]q:FJfhO]]&ItMY]Ji:71OZOfe2*AMVGTrW5]EZ42%FJ`cZv=&duEg:3/x+YM`7ms#Hf<X;aurdx*,#:RxY<%xC_[i'2r*4So7'q`E$uRJ^YjUv0XAiPbso3)(9iFHx;YBk$ceVQ`mwh0kmO_j]d;oW<VREHp=dAB4.gt-X@de2YHn(l%YQH$1v*<.YEs%*+TP0R#r_pT9HrJ`@/Q)nr,`994^<a&WCid^L4,C)'1%--IsV$]Ju5`xV@coJ05kM:4*LTvW6Qrm5-N3D048&UhI;C$tj2S_.bPuA-B.1(L8l&R!8gEka$^"
    "lfN4nn@]7idXUIwRfjx1MapWEXLJxHnAci1^Hf^PG6rwwHP]xE*OC_o%=(nT`'dfj/cG5^HG-n++4>5wiBo0U8GCnIf=4*AX>%@ni50mBnk([_^Oa=+1NB^dBV)'<ea9W&sTpP6<3C&e'3J4(H*CIqf`!n+cW8jw`)nA6(2JY<:ku6k>,`hRN7xKHct0R`P5xi3@J-/<*.s&M3`[m0YCTvw'!E&$K(W%.,GZv<d5f5:4PO/GD@ZCwGweFxkcOEX$2^#E5li+j[uX&*RtDx@iVZb#4A)q]3)(S$($v)%UKqfslcb;9i;K@p]0t:a%IHRiE0<U<T_Yin)*;Ap_lA,;P'=blH4b%;hV1%PN+:O-fIk'`0os'#Z;Y,5V]^nQ$xxou]3hJRHkq;;<iZoH,h:8MN10QQ2ADT)eh</<CAdKZ)l54,o7`iC^4r7d2,(OrJcv_&D:`a9Wq#M+YtieNFT!qnEI&]kAB']Ms3$[i6spQM1#Vcre+EOU/#c*7n9&=c^1f$D;t%(QP7MRE>C*Fs*;dY=0ewrRP_xc,<B]IM*2Cg02bnEv2C<l^ZM>wVJQU'BVXUkdo=qF08N.'L&E6e7Eb'<cCse&EY,)FFa$lB#^*X8ZOpN,mU8BRc#YO9O8SV<!&H3F_P!tVL,*]$+_0L=30d'gTG6<e6M^EtaitlZDi&Ta:a&efZHkM&JEs1^iXO'lwt5O5/66EsqEKUNO@iZO`A*xIu_Eeq=dqSlw/SV!98/Te[@*UGQs[;-c5ZStPs<-HLJGIIjY/U!xtWFTS7*B^p2@5,V:=o5c++['%)1.%J]+prHpS(OWX;Q'L+k4[[_[,olWAH/WPF2f7JUT*IUuF-ht-iaZ8cZTQ/q8ZTUHH3iUw,#a$Vq`f1d5R1<st]bUAvcwAB+<Y/s7X,`)pWN3TPmkM^T.jAD#Dl(`4[iep=SFh]LPiM3!kPU:=.!N@TW5_QY.KQ_RR@BR1I3-(=Ec%!jex;@3;g;:Pn*CdgW*"
    "*T]`VnNva2[w-Wq<eA2%C6@r*,*GRiSw2lSeqfsiP^7UmMDRr&=1etZ^V7WL5s^rrrLpjtMAkrTWkdmAn&t)Q9LaM*Q]F++JjPme+NxV,XRK`_6-XnU[Y:=;MhNHO.&([thb$5gb%_hY[wcoB@D<_@YE0LN)]X9A3VHQ1<qif4M,E0vB''n$ilZ2KYYtB6nxK#PLnrUIn%#sx^_C/Je#!_IQQd.$P#!<`-(9r)o6#0Y5pGuX];<@FHG-%O*TV)Q(sn'F=SLGUOcOcPEvN$b=1G1pdYftt],7VWH&-i'Ob/.iT[ugao*(*t0gS1PP_1DxOBc]*V<n]4)e;5lbJ=)O'&YV%HMbtU@@x,qiX!mrk<rY)q`A#3U.k&Gl+x0asiPJx9K55-''*.m=J;-J@@o)v3gbPN5i5p2^(bi!Z8=nA,.f$s)ZK4.cV;AYe<kQkM2hFNCA8FwY+Zg+cfcX^pV'V3Glxti(mJ^+nkMZ0`$Ts;Pa4qYUXds(>)Gl%n40:H;-i/jGBHqYH-qMRB>nc#S`xj(5k8U8Fpb(bJ]p,OBBQ>@oLx`b=@ZvrG)USPR1$Sg=M&H.)A9p`644rSR-0psO>Ah`U>BZ+i:k6N4BCDTGQHB8Bn,CPU;fe[hjRq9cB/T)&QWsTEoo2EA]bH5i'F#wb=/&jRXN8P>wh&^-(-DP.hm&@730uQ'l/R)@5>:2-%QSPnk:i,2AP2f%XKpxH1TZ5+0nBn^^sbv1(m.n<r8fK@X0n,l,!.FT'ZsZ`$Dq_PTpx8RX#s6nC&>k2TlNt`!PCg'(h7%TOYxU0x:/Vj2$-A3Ht>rFI;@rP1AGx.vT4;4,Jbva(/V/:Nd7_M+m8*oEt#p3KkGe5lhQt;f:WCHJHAvlK+<smnSUl4Qu8':0eK7F)uas+Htt-$mL-t_g1=X/plEXU,,j,Xs&xMn,]`k8c`Ks%GkFqUO8O9@bO>I$Ip.]GVIS+GQPvNOsQ&YYG^`ii-C3J5Xr-f[eg4.TgTJV"
    "leQNs(mJ^ccOvx=H%W&7BnsZc,g8v`j$DA%6u^qcpQBCZH7sox@_]u*NMq]Hf2RKNrwd/aJAAU2jP:Z18VHgNa/&#.Ql_:.R>qE1@)`Pt)N`aN4p#2>''H]<CA0!8+M75Mi;Kqh8LROq&;1@jP*/WkVU1IZ=k=eTd!>o!oc'LYEP7*VBYP-T$P`d'`gFa'1xF(IR7mI8ZI,%s3tb`m9IF8iH&5e'RTI(iA<(`Jc^$##)/pFC;XRFQQlj-hBXSWr)cCT^/B7f(.sCN/M/rgLT'Xf.(gL*Y]KIeR9jxdWGpSjL-EE(3)2lG-Y)6Pa;]=b`UH4v)m#s%P_b<0sW&p3nhk&+cMLS+<l1hES3Y:$1[rAenDweEQR+GAkVnbqH*=mRo,^pG;p)uE(K+[8)CtYuI_G::#hoSN,r2h@7JYGqrUv'=a_8j5@<'J!<P^@VEWOc,DBt$hT4@8XM7%.O!eJXFHJYcOv@aV<gspRxB_O[F7[vpqaMW#w5-HsYu$WfHs5W&p%ZjV!FE,bT1=d9GK/D>WJ3B$h-<IN@]MaEtx-(4!A(f3#tb(qG'Qww,SBRIvj*NI>dnjHP.;-ZX_&FtqxLucNfW309o_2lA9c^8%X]H^weWeRpxVn+g[rsDoC^ae8EFdC&[Bk&#5j88M/*'9xDf7tO.Gn+$tF#:bIinX7`c]j)U[p>`TEv*U2W!e)kQ*7I]sG5!Fj>K2=FS<il<f@,nA&ZPCmoEg9`ciZW(#]&^Wv3K9<2/]LmhT#hb,0!@'B1ubMRi+c=H_nDiBmvN3B'__]TkFWOetHhiVLq5swD4$a&MoL$x`C(HFiNXlkEPJcqZN0a&_EPh5%t$MEawsUqivxsceEc^=N<i[1!RIEp/&%(p*);swjAO]O!5:38F_5OpR*0n+,7B_*ac=8B:jW1AX<lC(O_7WYatfS)>/=1*%fe[>0eh]tTp=kO^InRe2n$3'3WW'3oV%J;JM-Wj4NIJ0l-T3)@Io<q>pG<_JC`"
    "ptRb+$-.+U3<#TLe!D-OH.(,t-cG6C$k=0N]7sc00m@TH:r*!uW2CCfc]WPV^RkA31hx>xJcDNDZ+rx2$PapZbQ19@Eg$@!C+axnX4@wv.hGa/5r'x3;fIm*ML$<6PLkqpn4-0i62o+1]f4b&HfYs:,2'9wN)aRL]18Z/]J4Br7`Gb<B$P:->h1+,2#eM%'4hd;Jg0iV.$@9&dK%KW^hEw`;/6N6KAB[;-@F/Ys>tJJ7(j*^q_tJaJD^%nn`Fuw3fZ>i4XiR!PaGLHF#$dZk0aZx4H0GL4W8i9;VmJKH#e,Z+gbh:c]1Al4W8c/Os['XMb'4skQI:FdK&Yxe0RSZd%HFhP7PvMSAwK#_)pE7Y@7CA113&!M,A3ZAC.W-i4Yid.1UDjeuQI<<iHB5V599As)YG;gCTw3(#6>Z@g*lFj8%E!*<U8d3AwKnEj.-XH$Noc+JT/_.un>AbV9QC<7c$'M^Od!/WApn8^_<E]E,p;[ZLn%E7@tS+Jakqs1,O=_NL_TqD'8NOlIG9YD;_Z)A:6T9bBYUpEE:pU(=],T;Re1XY+O)7OD3qr1to4Rwqr)+e:3ws1u[Xcak3*$i9OBCA=gCYMR_%sU(cJbFOt%rN1()HCCkrkmSES)r*bg:f*YVPa<:,S*^-0Z'F^/#v'[F2#eM=Pb(K`M/dIICUb)U#v'@xa&_,7[.q*-7gLf2h:jV&nUU>V^OIH(r075^OZe!8@c2B4X<dqp_LWijGB#7CO_'OVCw3Y:iXGo]5ql:)&G;o1LkLo/Tv`7AhN7(/]MTvI'Q)BdK<Sh^lJ0ojmn,=)b[Bo;d_dP9:&S[f,BQKM4+3TeZvjG3pDL*qMRdrkU89b2mu/4@hhb_8FdOKHJ`ms*jU-4D4994a2(mhDqR(3GH18QW09UGMt((YT5s`ex(BNI/K(-W8lNC9)$:g_-9Nh;&Z2gWp@X!'eUUY+r$efVA[r1+;1@]=!R8@R/+,[4t3n,9V/TuV:^VUsMMZ/cw"
    "WT`Qf4+jZ.:k7O#g6%KnRUJ7V,,x6f>=3gO5n__N[Y3ucUAj-TT]mgB(nNkf[w4qu<7q9F@jomP@_scJ$lix,9xRsAEvfsfOsMCAkPCFg)G_W;=XlD-&p&,lJciu>TVjJ7$_Co&2..Tc;g-^l@[^1qjV+t:%*v^U]MIF5fh3EbC)H*]+-R##iJux8X9]f;Q#q[EOsR(GAa#;0^C9PFc=l6]fX6rhK.m(H+L@!Js9#1w1ucumf,,Y5<i[5'jrKVreAjb3f&`qE=@Q1=BnMQ(A@Tos.c*b7^3499Qk)3BU/mu7)kKYj$V_V#3;lvq<sQVp=78U>)5>ML=HNO87O<E8E=7YsR8[<Bm0jPg.MVB![uGqd:j7W#='*:J,10CI.79qb`#<BJq5md(Bk^$;ldej-rl/K*0ZDC+fJ6gWRNTRVS`+Nco.Qjb*%vOR[$7&vMAFN'@^ci<iDV/D3%k^#1/v'1ObLM#QJ`%3sp@:n_ce6fQma0[Z#7;[Aa/R8i:j@r[*)[GZ_'8wU%DB<V:A8wdvOP&.1ZAcNe`lNWl4Nt,h85Q^NC*A_UL&Df:6lB/r>B@XN1wpsq1cm1dQe#&8`IpJjPG`@*T>2nd^$0.8^_Z%hI/27cc#'CX9$wdo$RSa&N1GpSM42JNLG/[a@k2s7;ds]1@C=GoG4oME$u^gpYj^#/eG&XWw%CiZA##C6^#gUUVoCRd8P[36kmNfT'<:C,JKs,GV4VI%9`W8VcbuQO0O<P-fl#l)M2mX<h94cT_Mg0Nl&hRt,;vke2<s4%mJBgJ*N):jS9HRm$genC0Oen2nXbbCX%S<9paEHTavIlho!nscdis72qSDQN=WUBnDpSna'M1.bo(i;>v+9:i<^DMEA*AhqU)*mX!/V5vg&B'O@KN<sd,mU8Jh5rK@O,.OdDYegn4UC/SJ=j/Xvht.7l3f4FpMF+9`n@=58u'=imhmuU*.<%aP@q4Oo*:Es!_ne5.F$BXt[a<bSr11`0xC(T+$"
    "W4#TH$eT<Y<X8aT0%CQcC%CP//Bh`'$P<NU1w&m7=bFNiOlwP*jod;ts##2=dsFGf2UR48C66=,B@#-@oEbvT_eT[-Q2!ViOIJ9/l/UE6.qV5p6r)-o]Gd.L@XH5pR++sP50]XS83X<L;g5]<C/7'J.Cw[YiPQTu3D)KY<9xjMS#l1(lN@cg)q]P1=CjF4[JaZQZ$!]M+e9.e3`%:f9sTEr;=PFIcKtkC,/XknnfD.5`&A#spF4@0blu,&n`H(lsT^7oUg4te;gY5aK+V-:krfO98IXJP4qgr:<b==aF!Ye-BX!^%Y3,i`djG>H:wr3UH&n%YB]wj]c]j@G^6QNc/oBa)Ee_MiiqHBK#`'*M^fLx_ehYtBJmpn/WRjhT9FiA.g]w]PRicXAH4b@^jos3pn3<+!cS*C0]9*&f@]/wwXO%Y[$kdkG9j[fh2hqtMP<1gwXf/S].w.;`_lGa%3re!WC+f4KWL%`XhvO`/2%DQ(:wKjeM%S>_k2WZ%hLOV=cQSeVg*Ilk@8qaHU9+$XNG</*0jmn7F9Q;oHFdDJ(v6ipo!iT3_hd&3&bDh+Z4HP:Aw@7cTWY&2cAxe'2WemYM07EWS$$q`*<CCY:(M]rqC0ex@fI8`WR^Ib$^u,FX4plgG&.#j7ddhs<M>Pq%$=e.`&;FwpIWaxF#1jfBYX&s(`m_n^8MF4%e$0pMV4hSk.,e_$f4K-_Jso82..^#@[XDe@%EE/n:-f566=SZQOUEWF&M%ZU6dKS.8<i581kan;v/Gb=7*]j(mHN)$BFj264Wg<&7%l/C%0D@S+cGre&-l63HZ=`gcLK;=*6GqDT=J39Re77^I&Yn;Vg3-@<!Y^f_$%.t5bC>4QW'bDi^(/U$ZJ`Y1@X)*R<Z^6rQ=jqAG4CRX$[qT^kRl*5RxT_eQvGfWpo/Es2]5VkS&`*XNW#75#D$<T'dNJnV!7)0tI4j)rE.<5%N2:#I9sU(9<)j2j/GY@sQgY[rCes+j^sKKQMZ"
    "nEc7+sjCf8/gE'PXSp_&Rcq+w.!SO3mXH]]8LDr#gNhE9EZ,unTV'YA=jfp,8`(aVfX<w8<f)ABW3s_s*Ru]q6uc<*P8/PqElW`_l/WNHn:@:fbWj-iE.F>LU/PGe+/it5^3c^13[cV>R@ZvpHSo7k.Dx[>%!XLQb*WL=[fZanF0*C'.s+CX$eg3p:eln-g5K<DHQC*)W5Y!hhc*M>26JcX($J#7JGrEG>-oajXK]2!hmv#`[==/:M%]8MU;%<f8t&XO7*N7;Q><$TWI5XV.%.P3(Y7#04[sL5:k,:5Ws=0[W7GvI_Trmn3GP5FQNmW!Tn8*Z-EN$!9>cc,3;j:cpQh(><pCL&Xh]^jrn;Ek7/ZF9rw9FBC(3BHAx*gxs*(X<dt_MQHQ@r07n3+nWOM-./Irf=4LEm>;K=0EM^BxDl/KA4XZ/8k8N2<pQ@6s`@`/OOV7+uC_!FHY=^dhv2s1xLMB/lQU:)i)h@C04`sa#4fu'F]JTgX#Y,6I9SEO4A4BEUTgV+s6WBx;0<RU+4$Omc$fKQK^pnI$XM][Id,+0&7RcFj6385Aggb53'2Z=w_lh._jiI_Qddo^(.e0vDfTcu$vX/tT1MPus:`xX&,FT)'=OvU,b@>1#LSK=-0b9lH#PnBnmH>i:3@eh;M$lVO.8gDFY/R9+fBkFM2hvx:NT&DhO7O5o+EY3+r@'o[RTxQY&CMB=0hS;gREg&SkJA%^aB%C],iC*:__g*<kg*$MaHC><GDq[k:J!$0@[5sZ]0'&rsEZDW;itSkmiI(>-4U1aQG2wvcP*+(7jmC4gcx_8PDgrjd[tf/-PSL=hWp#XKnOXQ4e5w,BPPUQIEb#nwBvl&..[_Rq@4M/<HQlEEOi7/r)mr3^*5eQ55WMns[0UFRRPqkmD6Hk'iWf($./dS+;=*KdRjG$OS]JrkXKHqX<=Cs:]eI^xHJD-NlhtXCN*RbF9k%7YgEilqOl(6=Dop(2%)na(4s-GupnPuCK,)Q:"
    "li/j's1u*b8P2P,'DaJ*R;Z`nX-Srr*0HYI<;mhbQZ2hbP3vhm+0pk:sFfls+F-5:F)8T&M=lACVnhLd#Enw=`xZVb]WIZ7JqLF=kf-YG3Stdsb'3H,odf0NH0k8S=kmPQrP^<03E<;L[0/V:HBhQ9j4a013KETT4XkJcfTKMmOf/a>l07$6$m[_J3Kq,`Pa7;w9g]p@W29'P$D,+lY[^&dQi`IUHGZu<g=tub92E)Ra&U,kfTpgUM^TS6Swg5#s92NoeuFe/f:;JdOlI2/)55;gO4tOwdW%gAr#n47Oo[,vB$X/r%bOh7j#FpD2!)2[UH+wvA=`x])8EXx305Zk8p1F9O_4uHCWMJGhvP7Ccg%Dq2;%(b@`c8=Tu`+%_MnE%2*Np/R/k6CEkx/9jRk+6N[/TU](`(gP)R!8Hpfj8XOti=$%]fKb;R4R>5ZCtP-]Vnkr%(lt&ULT`k#lFfrk]+R8[UIkhMCJ*.tAE5s6U[oq-Z.J8SV&hu1#68m3GL4Qsf5hC;q,P-Whg-^649:<g.>1f9tpgnttKG_ImS<hq*)$fmdr;(bttGSW6uCGxCs,c,Ggmg)7l/3=[HEedM]R#uKOVP[*InP8>'j-N+[1/#bL:%riEj5D_`XWVY@..*JcGnw:.JRdvFV4J2q91>'c0W0<<EY>RoHBU4xT]aTb$kQ-O/h[-pGQoukMs9q<<LfxH.b[=*[qha'E+dYEHCrVYVVl@09#Yxu2/WI1Z@Nf[:,Q6-=/f^3Xv)xoY=t]u[feKmOOr>YWRv@x.iMudct9'H;=G7HH5!`0Vn_^2MuDZP4SIckQl@<3K/ibhl.T&C_7=ui64W4d%e$3)7j<nmS:<Nt^l/rb/GEZi0Cq>CJGmn:9X&Cj)Nc8Za)nBcOd>BPML2Ae+jEC&^V9%gYEC&RFdHk8LuWokm1;5,XJDC783u)W:g/]LOp,tHR+8>Kn$.%=cOHXvp8HdgP!u$[knNM`j8Gxc5r0G]'$rr.P#'9B"
    "/[Yen3oEJ9^3Bn-;Y>i_:aw`ST#T1**!Aj]6p4^bgR:ooOi.vY**R,*iKDn,a%'Ng%VB+QGwN>O+/)c+8e<a`b=%wV2=/lhH>VG8TV#50siOTi3;sSH&o49d@mR$jA_8ZcsV1Px6rExW=&>u<H5_D)i9N:Z_Zppq;A]$F2:*.mML;8Mi6r7P^^*o59gkX.Ei07>TjkH2l,#HbCj=hR9Qdh=0jjA6U/T]V/A)NC%)$)]4UP3(<UHPXRR3`QVZ-:+_<lVdcrYsYOqSaYHGI)ijo)UVIs/RHaBgCD]K-M(U(#2t>GCHOdRaoo9L^<_''t3A7r*axA#CpfhFe:0_LEj-qN[STP*^@JVr*K`s$=(7djKgqfdd7WK6&_TT[x*@t<S2r5]F-:9lI:@Wl,@uY-2e5^OmQU4EgOd&paO0PX..XYNPEq8XAkHg4gdw10la^]Xm`T@bGGs8OX-m4DahG')75OH'-v(BU1S]%!EOm62fPWpPrs4UAe4R-)6P^.M3!67J@^iqD(r6EHjv6Uv0ij)x9xT>p#H,Rv,<@=#xt>-&=*:E9JRx0eq,Lgd`aVYp_oaCr$QB.6X92cN-t+sVe!0P#QNK.@gYc^m8M*`vOcRq%Xp1R5%;IXjS]@iX#IucO`<=pr`r@Ers/ZT!f0!s1bCf4u&`hpRRkn:LGp[B;R96*EM)B4=l`9&Ro,l@j>r.(n:!Y$UXr23;n]Q<8[<IJUp<I-afm_t4787b[8OM0b`I4Lupk%B&Ai=X5;e571pV)fJ7r5Max6LA'e$tn98c/62h0@PCh4_Jn#s:T<;Aolx!-A9xL97^EK#4@Cp7G)glCV$lUw;>:lM1G(Z`hH>[W+hQ)xT9EcpS=XDd711W1(<i#WsWh3Cts+fJ<4d6]t%X&[jGBV9v-)7Y#iBo.95tkBRf,27RRCY:.k3B=.Su_jg_`;NOft2/;J<pP$+.704)kqo5.=EsYei(l7@]+lo'[*X-tJ.uxa>kTb/(>tbP0rF*"
    "*3*om$%K_(a%,7i[[kD.Lnm2l+/BBispf]Y4Vb6f&qA@$H*_P7B@)aPiCsE686fDO:L/c$UR.]^Up+bhsUO/k.OUB1gEDO9BX_H[,aGRE$B[698OmuoQlAQfJn,Q0Vp]Fb^mo30]FEuPf-lLLP;0ZW*N[F[^Ooev/b<;$qRV&J5'/u=/$]Q)tY+&o5dIwFgF9B#SC^h*@CHS!/%swN644qfPT9(le.Q8s)l(i!$,(w&b4S/#2u<5RH-v1:0Vp;BdYQh$7C57,ZiXfhHFhevjQwZ*ckL.1bJ8k<Z@V,7JqG>Z)mlLKSiet:2<b^fpa4=H@mC.mT<4FM>)wr8]7a='p(T`QWYj.tl.L1jhi95Diu0O2:k,p)Tk&mpCTv,hc[w*fbVARsFc]PWHM^a7@_+>`j*@$h4Z<T8Q39pdU<nw[jjal#$P(s3dW*KIFdk__Lukc7jP4t+)jEd:7(s<I1&$MRRJP%[n''85ho&F9b[8[B(AX^M@JE.Flk!D]tKYu0]4>JT]H2&-MB*_=UYgnX9c@mf@6<r^0QM2WJnZim+4798dEs8sev^wc'Ol#8@JN>EgpJto82Z4V@#FbT*8JMH:^[gkjP(OWsMXhh[.i,4[/G[%=*t5Y>-d@qn^rh!6uVpg(Zp]SGpS_2jkFtUi;[;t;(e5.'EV_gM]tF8i9OJ%^e.Qs1&r$;fX<IuMRqDdWmS)YmY`wr<6W.q94/#vC)4vEldT#%)kKQ22j0Z&Zj8aCC(7W[/$^WK)cT!d7MV9Q[>WZGOeN0J[#Il<cdmIAcQQ`h1/wj%P-Jf2Uo;`c)x;bQY1aw8c_i/-M:Gk@U<W14=@D(;3%gf(P`x^gBn[FpnB<oJm(8!ca<JKa'%g$xP''7g(rW63>L`9!5vkO']dxN[OM@glVtha/n40RidW#O_'Q+hjO)F!j=j->(*!>j1c^*ag<,`A&=IQNpkM+Q'mK3;;crL3#orG^'C<X7<A%w!qsc>MR:*6's;ecd<Gf'M*"
    "/9)*Rt'I>!1w9Se(YrJRMI-x<mJL#Nn]m,pk%Ds3ev#[XELFF'Cv;U:nlS(Wdg,7DH`.2+^]4.=e]k4f/K!<i:d:H<dOpqNEeci[l,rOPnO4.-8EUt40@9rtT2tkg0VjI2)[QGTa(Ub*Zli8p:B7Y!/]5rg(a&okcAxvLQ@7L_E[%%5k0#Y8ck_T^/=g2@H3@p5P-EYb*h;RInP6F+Y%x<L<W/b^Gm46mV6.$/jA+0![qhgBopba:@cFXFXS'0qn9`J/1f)gWfWMorK$j3_B[9T-sN&I>bKfi,oY*EZEEpNxjqc:-3uV(!aA<I!;:twWJXolwCB7Aso(U9h3Yv(x>C9xKP1;/VYMj>GskHnM8g%gx13io&Lk_p)@'>tW8^_-]8BB2n[.ofFEPGXr<m:/()e:HhcQMIRoWia+Bkb9p@%VES_>0DG8'SXo;=N-IOiXOGkL4Af$;$07X8:Y>SGN$7HJ9#&,.`W6hopFxZsC%N;V!ttK+DT_++aiLnFH`;]-K3a&b=L;<F(=lT!NK$TBrKX`xNk'r[p`[GpF78kk2E3.@B!%7J8i>Z@sR+F*:$QC<'/AhwB`C/8s;qgBrhSP&xb^Aco&I)x)Li79rrlfe_l(:l4hD,DsO29b`/71&XU<Q$h_WG_nPlUWAUcXK54t7Me/^R$:ktK%)QghwiP+^rg_d9v]4)fdfX`C6x'7X4D=8h>t$I86js2qPgtfGLxh9hY&v+sG78h`$@h/:vS1dHPwd1UY!xV/-1ro>p1-'2uhXtCY9n9SH'<0iQ1'%^CF];Pnrm:HN#s/S=XXOSv@9Z615I>F7k_<WLZtA=.wvbnBDRB5i<^xQ`Dx#E<h+F=aVX8mS:E(<Tir[<Ut+7TxZhsjmCMS*<CF6_SILsZx]@__r)^I/%R;U9#6HhCJvJ><d09HF:e0RW9'@TWs-Fq769EV0lOeLBUQV!VV!s/)*Leb62hb.&rXX.MYpVIk2SI/$kv^4b'*.lf.@<_S*fsg"
    "C=^O/si*%H^RtYTEfagMGwf,o/A1J[do7hE`&I[P[>6;ZH1csQ,ID4ni:jCs_fv=I0n*(EU%Vupj3&4qt;sEbcVJ7'qD)M5MLDAL/>N[Lc@31l7L)Bc;JL4/H'iZ!Cr,M_Xh0np5owjBHwmgTWEDFu@`e!Rj@^5a/LgI:;,fhlRQ63,mbMl:_0<%E2#pR#qCY=(Eb'!('[/5Sn]YW<=Ox;=gF@$+MKwB#l00)1_#(3C2'3uGQ#N,b]gN$+Sxo.A_M]r*;!Ba$fsaM)M!%m(DXhb3.E`rJf7Jq,h3B$hTO4^iSWP[m)M$;UYl*5I[x4!9Jr,>7AEcTbTB%Wq<%YOl[1R%wRQI3+WM%qZspR_KcoDM=;sNE8Jmu]9lLa[ht'!t12&md('6Ow0H;x<+.YLI[i4G-LbQ(&P0R>7[EIG-rj9eq$$$12kbX.3h0P$T=CDX[7TqV1Ds0I:1_l7E:[Z8+GWP9a+mcAFOi(7xceI_Dp]UbqsM/e4x-.L/3%7uhv^1RoKeu*sLM)7jk.@Vlq>W0KIcZ)8Wew^Fs9uIF20]ZxC%!Yt%f,!&5:vn@[JJgps+ghQ2.Z2F-8`*:+0nT*GJt[bcVmsbq$Q-w=gq52&FQ!`WMRv=fkhGPX/:FLW6rLa)0NGO[OEo^.l5UT)i%^^k5_.iH1v3oKHG6goWj&n;s@1l!^HQ'U1[7xtBnt56X3`BT.77<+3%pf0]TrhDM,Wbdjkas[S=rOL2#eS@QBh^_OawtZQd@FJn%YSkaA.MFQNbrBZ0UG&-DSWU)[uW,7I,64p*gpeH;$*jZ)85BswCY,gL3Bdqw#m0TqV^T,J(jG^^t%Zde<(k[h;F#E1'/gVqS=%>gPrb_N2dD^6DDX7<5tknaoc2tu!,r5pSS`GnSWkM,DW-kPGvV^42Eub%7E$&7IC4RJkBw*g4q2*=7E55p7N+SRs(sM3QcJV63xa)d4CW95O:TFq;bcRn/15A@AXccq[(#8hTdCcB5iZP4WYA"
    "o$S0J)^KQ[b;R-w^9J1qCAG7Xil!vf)c0,;/JgB.QO2E^M3VkHB!'X*hv*X%4Z.Q@e=dooBr6PAkgf/Ks,46mbV01x1Koo9H;eL:SFwKxhc:u[4SI=P1$Jl6M=k]TAv^XN97b%i_edj&g(c%ZHWxBRiZwoVm=E]:f4s-,Poew.Jk,`uWP;=Dm`q;x6ugqk%IrjlH1CHXWTaT$clcik/g8N>Fp@(EMNcA!nXXJa$GwGm^H]EAgbe2>JUY1GS%bgSnrfMK;1S@AQjS%8P>uk#oAafD.iMKA]2i0[1C=m9:Ar:E0=cmx9T5/g1&ZS<qleZ'M,x=dD5V5Bek0+j^`03Dq@13+CH/FE.&'F0>p(P1gL3B)FH*jATjJ*1S`o=ksjTw)f/=b[$h;frEw)@.mHTohSaG4P738,#hk-HJH>mN@lGQa8.TI#Z_U(]gQOuS4H>s2sjn2j)sZIF30NR,jPbUaKP>h=6+L93R)G&nu4U-7g(@H3%GwA#9VU/>**DX@081df[FTqr)H#WMeVmttAsT#Rd:6&^MfG3q.EVe@wS!-uU^,sm![$X1neZrx(K+dIqV7&98_*OKO^1Ro3:wLrIMYXs;k1MV-rPoVZ5qs)Z&FG*fJU!Ks)i^Qv^lVm9cCUvE2gYYxP4EEY.ANfJdZF6VabP@U1_067Oa]q1U]F0#jGt%F8:0*j%d:<7Hm%d#-v4ox3uB;#g1ST[Ya4VIM]t:cA<-BWcx8=&/OIv7pDvCDJpx%ff+E9,)8YJD5sKGT1t%_R<vJh4Xmmg%sw2eXb*=J)fuFQRM3'tv+hV_Zn9(7O38<Bk<RJ`/JY=+EZ*_q9)kKO:bCST(:>HZ8P7rRvW1S%gXult7kYW3iRJfO_CApv^B=7>khvbg62(orh%sH<3JjG':lhp7G8:w9c4DR`Dq%viSH*UeU=hQ<g)+Sq!g6l/h1`#kEUDq&s@+OoXdEM,R^hk9/F+f/5OeN`B-DP;so)l+5`xN^Sq`Do5Geuo'"
    "D7/l4^t),i4ol/l%sZ$%Mos$@*OQCNY^Q)Xb=IB0orhDRU$_I/T9edej#Mwte5kAsGEms/ElXna=bE]Xmuh0ta0q1u&7H9uM,S'4kN*^m)O-w:5gn<h2/Me8PT$*UVXSR5hj-*J2>vv%i=Z&wF3aZAC<qr.8sWRjA1TORf8T_E/k[W5C&ZC9^lDe#2(mZvErxl0FJ!kii4>77=+w%w=B0OV;IW$PJCw*Cna2J5)Fj<aBcHN8/QkjjOhID_BA]nq#w>(u[/-VLpojRMMS1fA:YO2!3QUDF4B9+w[iTWsESJ2&VQXu^]teEuf+m56e0NlbH.+:rBXSD6dT#=F5W3t/gHKtpRJ7r>@wcRZhpb>Ve4-5R[t7h.UR@tCmcAK&S(/%2f1)d)PD-,T@`JL2@%TG:9cw-X<%6r[/oL5%<sPNb,GYV1dp+*J;;V)rhC9avOs^jbXHwqpm_j28<SJvK'$/,:ObP;#T<=IEn,]WZ];+O[f,-cuU6Er=hrY>YsN:'I.@,.mE.'9fJ[Zu&W7B-vsTnNZ]2mx/;KbAeEhS'<-eq%vdi9<P.5.7&'3v/w7]is7j5DmR3K3k-j-L,ogoHpNCB0YKA/9&%hSTuN9vesK2UYR7MHRZD-G4<JsToo>3<0q;/S2v`PpEIc-$gv5dE8dpbUwIm[=d&vGw:o.X45R@sG6bQ7898Op6:[AX0UfV@&5hU3Y_xja7[;#OqMw#<b-DcinG2_sk#&mc[goSP5/teH8.>0+bc]U8mlvHex.!V(mD1%N%]Mwkj4Rcd'oedY[fvDFEWQ/W6pLHA*tp2_=c+%8:9O^&ngV^BuCd:C;t04$&cK&^c*TK0R.:pC,4(w@-o6AhL,:B66>@Qqmwk%JU+6TAYr/wnB1Xg4QeP+<dtT2CYZAx=ewXjNcbWOZu7@;GS-PSJN/M<R#EeUsF/V7:gqkh;dxk3JQpkoi8V5*9*`sNfO2t'(]0F[R@,KQ.^Xu;s0pW0cTL(d%v*VEP7Q-%"
    ";oQpB)8W6H5W8p5gEK<oJr58dVTwJVYU2Po_b!T@qnHClJqA`BS>T<9=A_4$0esc/FG9$o5FkBWWrS*NsMFnR;>_.Y06n_FRjFSE>gsp--chekieIPnGF_dLTUoo5-al9%.*KGfg4Y)a1wx;PZ;l6P<eQE0%1AT*g1hfZ9_3v1K.r;n<P*4p83u&ff,#d1g`O_<CL0=BZ)rr5n3;=bc@Ka-Y7PoTMOI,pU;lNW.Ywj/2(k<wOq-c+F=_Ko+.;@Q(n:>mb=3ht'TQ$>Bh&;CT$*AaY&v%@3*fWaR;;'!C,KN9E4ucAiDS$S1iVr;ns7NAF&4sV+Oj_BT4L0[5qpi4PQjK,MHn;6-DIR@d`v226t.7;QMKbQWamj=V9ZA)X)T,T^1E'=FGVhPBxuRQCXA):*/g$N4^YKK'Q%R4OrlPnUu6@Qc+hiH]Ih#pP5nLoRj<tDY/bAE$:UqC38fwp'5T$dJ`6P2>H=oRd6EbgVd#Oq'):a;=&R(D-bSpe.iaZ*:)v7/g5p^uRGGUjUA:)U^m8!<0jfs5'QKDcOef6_*hK2.nd]3/0`_fi<rV)+JQAr(0!VL%)2FXicYa4S1@fo/OIp-;koI4R$O4fC]87cO&Ha`4H1P)),HL&8i_lQ23;jS9PSkf9PW:%U)q7des]Bc4`xa^xF*S%s5Le3!-H,61$^@7Q7/g*xg'k$YU]D>.)T'bn#v`)+=]->qeu$iCCB#=W(=MO8Du%GBYEWVn[g'vnC,Eu#R_]H/49s@a^hX,R&pq54JqgR3XV`^hmZ--RbWixS'EODZeT]oUgBBLJ9>>je[sW9_]rqX[H-v3NW4pSh$HXCc[+_BCOt1msM9XbtTC8&,dnWCc]6<L8ZA$J[:)RfWAB,G%8lgO*`'l!i^+%LVEHp(`kNsxt$[hk%b:,%A'`d&qEvNHe@)#`2*QL+59];;<[-xBaHWn`9Vt`k%*5wHr9jj+<Z$P-4P.30nWk`4`.>tf^3[C&k:Z[`^QvpfO"
    "l+(4us)kGN4eT38;0:BhH;t4V+gf(m*Rc8tb@%xI],C[cF!e+RUrpdf_8DHM,bY7=EVe,xWE>JoiT#6wnB27Ge4+<ZR=DbYBU0S1>I1OiN[B@udxN9nQ4NjvWIMpPVUt1q)[cc-:u5Tjg8*f%EacM6TB@lispfu!@5f.T:wakpG_MP^*i2N#sicmn2CRK7=Se)]M9Xeg)mofXsql^g^h2XPpTg2^M)*6&jgA%5tQ5L69^ki^PC:%pEElsZlfK#F#Z1>qcEJX^GcXsFCKg<VBW&<Sdo9L*6p_Yw[j%1PC26_.UZ$CQX(:afgf^ASr0/=BJU/MSX1f17.*I+o83e-tg5,:dZ@&!G(TOKA*aVS$:*,rwfTGSGH1hAYmFxt@t,g/ef6;'WG5/V4MhSBQ)S.L@mabp58eH*F%L,w1M/ZOkA^>Kgd`vNCbPaT<paai@EV``(*p&KA_#quV6pfam[[DC:=>l'!S#-h0rm3f>cmc2;Po(x:@GJ],(nC&I9$O%H_crl9[N1iw@88nXm&HSx97:W97#kGipE>W3Oi.N9WPB$/8fBU>0`faq%sHoi@j,g5V7)J1doKNPe)WjR;+s8>M:0j-Ctg1-$_Uh_=X`vT&9S3$Jn0E[BsBLW/eURpXMWaQ;:,&+<)vdrDrIs/$fWgh3B$nNFG3KiP*pN3lhhJ&n&;JmYEWiH[<6@#Ow5w:F2ZJ&nVJr:dvaWo&668dC+xMAV8cDC)k&2l6*+PbQ4&XYP1AGj,I=U'NG;$*gOEbog6Gw]<eE7kVXTJ'jM9;<0euaZu4^BXOL1x`A=!gb8t7_iZ^X3s'5U+*<^kBf>a:(BdR*i]b/bnHEXcFAM6C.mgZx_mi:FIUep$2hQ%3`.H*vC]kg^(Khq2dMZW!vA3.vu@J`fHK+*s`<n^`A&4@a#Z9`MmIEI/mW-FILShis)%Zqfgv(WB4Z=-VuQ[GK@OhKpkfb4QIIql@l>U9s[M/@B>>XL*MC4XLwZF8MqDR`@TH"
    "+.:D5=x^,Ad^Y1t/6F5.Bu9s#A>[iVgP!nG8B:>)0_0A':,Z6mm-31i2H%0R]1IO0Q%Q.4@NS4tWmME/mKEpf]12@/pd;7:J]kHi,br2c*(bPd<TjKXZ_%$LZMZx,=Hj-2o0%K1djir^:[077EvRS$iT)vr%!Eihe$Vpd=oK&fK%-khTVu^vcrcM36r0T9po`6FU9]t*kp(;M)9$An[p11@F,<!DGwO%WnfE$TmnQY%;&i`7'P`'XOvG_(U<M$,T&M%B^foTt[jRO2RfbXWm(uh,.7LIwZ[kA!F+oq8Bd^jdm,A_iY2^>v6uN+FOew>iM%2^TmJHA(s@jpcg2tn)frM68C$TYkirwhw$W*iYdeQX[1Yo14JC`nAADftan,82s4F!Hv38FY.Lup]<o%A$t$'/'D_cHoDH%BY@JXkxR)nh0M_ig5+3*hugp6^$#JNLDr*-2](oEOhc5lb%';>C=*OeS9-jlA1(r54MZ72m$hp6cj-RA$VtY0HK#Xf]Z@5nA:^Z2h@jR-WX_BAj:(*;d&P7HYL4]cQFf@8C(bl.UCK$lDu).8Kx@f,WUxBNeJ0otHt7X-38f^h;f5(2G/<:KN^w*MMgb@lE<f5Xn)ofdd8RP7,P/j8))K^kww15bm/uEf+04OpS(tmJKv1sU=.odveu4Qxc<H:VOsUUY#!/d/gm>5W4/#36a(vJa3kaRFlCG$sIfJ64SK)gEO6GU9E_V;Od#kim&dH>nFbhPnPMjOZ&biC!I4is$t&4;*-)A<H:$FH4gSo=H#w']v'*;/cTg512&)aBd*sxjNUWI9ZZFC/1v:uqA(.o8<`YVDT;9lhi)=l4XVF(P8$/CCHO@-AvH6]3a+hgV$^ZTQ`jqDHMTN/+0c8]s[)!sZZ:u`1@fAjUe0r4-YwSj3hUB*/QPwp[.H5$RX-bQ,Jg@;i,QUd]4>PipC8:6@[pfO=*c3,8XgE2_ci(%p+1/pO_0UIUo8:wnA+vFgOS_Gp9w2%Rc/f("
    "SDk(N)NtQ:b';h)(Zp29ESJTD,(!9BiD/1p`jZ08pDL)r_r.7u.@hpT$%oX;e3S]Kffx0rKH$pSUx`12(`!%e0M09NqC-<P+4O#GTs'uWnHAoQ^L,4U1#WhMUA56%mbP*T)%UuoRw1n>OG;N2K/W9CYG_Y,#L=U/;=3C4P_W;'Lu=5RSwrLRd5w1>b&j=WH2lCpM,SUtVUeJaiDAHx4B@eXH^=N)ML)NTAZui<d=#j@=TrVHq_P=(CE'!CBV.&C$VK9p^JLDt/mmKcZT'Pk-`b@g$fGU[ZsY`tf-LC:EYPi;U>6_l$PMoDe)NvoR$iT@O_8fp<gAV6nlC5O8g,0lQ3D$pE)YhW@bFHUsGY.=8g9f.<,3k)EofVWT%+M0.Erch66A>%.HV6<LrH<mDT=Q^YNi(P0^b7`poh6HBn7.bUpu+Yi`oH:f61Y*PCbWf4wh#)l/MKfmZ>])8axxh<r-R>RFoKj,+=O!)Bgpe<@<'ar!SOKX!whA,J*BH.5vfF;(Xi(&*XVOEYw@_C<gZmXsN>Khah-NF:kr$C2sC!itW3lnlTPH5lPh)Ehm6iJg@9IkhK-_sTp0c81`7'p8BN%U,M`b>)Q(EdJ3#Y71;b.Es)l&MRl^vXe<b:cxLv>>_)'dQipuC5Ix)sWNV4A$Onox>sYi/&8)0fJr'nnB;Z-_nN=L]^=NkVGBTsLLv5>O/Zbb,=UPJ&ZXbmmI1Nn7PSn']Wpb_'hFRE!1pOku&8Ob=R<)./S]Sw,$'CoL_x*@aQkVtGJmA]Emd1iPdYfGRgdtuNdw`krR8+j,*lSK83R71IaC%A6%eB&AK64b6-[Wo[36@kG5w(aG38cuA='SM;;UUBbo!1H4]1/Yxqj.hvEEq4<A#7^KXg+j&=>$;ih$eSA5;>LGD:`I^i3xiE;(l62&e)+FP)b!cR*<%0*6Wigb%Va]0O8j3E,m.iA#<H-)TsqvX[3;#g'owIBk.%tCZ!fm4,K*og1=c[Gc0lBEvVsI"
    "WR&wx*'7tpa(2![ex+_oEI=4L+3LYa3oWYd8LIb7[Y6r+Hm^=Am+XI&3bUxbdjKHXQ%v9NRCq4,B:eEpN@&=E;'!I#OSqU&C%=SpA'G^6)qnefdgJQd1ZDA-EhOO*AAHJ($,r^S;-qUHFq4lWMA]H.CuMa$_w#+[/b2ZWrZwxJS'm3c-*g'F$,t*9bV.@]'5Z,kGm<dV>EiminHB2S8HuV7Y(/Ke@>fAXpY6[kcx_cQbG5JU&r+xdS23A()i[>isU*i:7/g+8P@YOeJGM,Cm+O;ws[;^g.8Kep;rd8-Er>v+-AtD:d6Wp>g3+p92<`q7<pCN^+3CYY)1emg^3GWaEss=ZCAG^=lLU0q)Uw]I>otA,2u2W!RMo6SoCMTC.D4'M1uS5SgGGK[O^^Ichu6g's2UQZa9&4'P6_81RPevp>02tk^sZUY^8,IN:Jq.o`Z$4X+IbgirsF5Ee5ve_1]#]7P;61YldZUm.F>tmcThg5Eu].`Elb%3X57nUj>WeM-pIV;qQ-mMQtiLCkS^W3dDn(Q8QQq*qOtHgPmEK;Rc*cR36+DT1d>KTXb(>SR8rl(XoQc3j#sMR[2M_<(2X+GP_=<XCuXh=8gZ]j4s-/#eL>EV@$L(W<i,:a)N:/$9hf-toVQ<SF&r_O>cbxpmYM0Zb:%6Q;IQ2:K/HE!Vw<np9j.Z)`d-TK1wQ8tP1*.g-JZ]g3u0lk^hLaEH]P*<CS$kB)5x#]/&-*d7OXWTG+DbGZ*o0Bj4[X@.G5*/1w$nupR.(AOt6:CA^`9^#SQiJb/D:_=*1uwJX3V*Wjx0T4%lXQ8c]MkZ[N2;@QD7soZVF'8tJcO^QBLLGTFoP4c!oQT[tm&=8Ahm`jq`ZpRWA)@N6^w=ghew)2D@w5nH#GP'olc@@TJik1Gp9),Ig#^Z,W3[OO5*TuJNGlgAYrrfhH<a-QV$FdvPdH_o[_>HMT'3R[t&74jZp[;C/.:2t.#.Z)Fl/'311dqZmJ(Nk5sBud1v"
    "mG/SBnl/R;]M[q:sXJRIC%9dB>f=tank'kwZqJ07[Ls7FOs>(Q(SciN$CqOp4Z>LXq&pWgM,[xTT_V4t_8jSK3[sVqPG6oxM^PGujU7Fj^I8U'81T%^&FMtoBnsQLiPX)l*J3mJ`sOfZQ4tVRTxiA2Bu&.'nVG9O_gRH;GRbtC@]&Y6iQJVis!g2rbCAZ@o;sGqEvMYWE5(j*#w@i(8L[c/&Ro,xM6Gt&=NYR8>p;>@1niDsq@.xaJ5YEOk2Gg-h6GE:5pCRv0D8GuC=5S.,'o+(i:lUc4p.=5fc+llEbr-`m/,ENi&xV!a<QRoq^^lVOoZRFht8j+%FEaC^haXs;1'8jM6hPx>Ct1%ma*MDc@DjXfJ`PwBgoCa(;q_^4:A'4[#='WDvD.qC+oFd@BZv.s>,3ndj[VIgHpk3O^;T8A%i=uo0oT&a&a6_;X%^8JTKOBl4Wh2sSWn<76YmtZ>d0%<l_`WmGmR3.*]F/bTYT7oqT(gE:`_pC>Le)hv(v/^G&4:RL0!5C9U4vU7P-4)]X&5`cu3IY61ckM=cP[Toj*Rs>Q_p4ZOMlg*wSY@q9k/(rbD;/P,IxX>Y93Erx37K+`7hjirsvnePm7/K&eQH1cn%JgCkZS@:;GnHxGB<=O,p[$YPmZFk0Hm]7//8I!0icZ;j]]Xh7%EZ0u8j4X-Dsvd(o2C(/.Yo6koTq]%d3/^8[=c@8071M0gpabQeX#^&*jm9F!s!h*'^6FDX;tAnh@G.(;Bt.,lmw(aLY`55:3mv@HK$O'2k5!SBsbsSB`dLKJ/b9XjK%K:(-Gug5$Ae:X8G3(T=o1Ym@8_pAji$gvDfF4F4R!aipDx)dHFM;U3V7+>XEJ]5c=^`YY'cPHP)Nq`.DnQ6#ZT/;3@UCegoF(,JD@Pa*4e^e)9IBsa7u<^o6a]`GwaK1U>B^7%0NPG5owdihE!CjHTgXv>Iw]ghib#c;;bAD3I2PWELX[>+3Ti'N9'b60Z_$/q2GpwTmju8"
    "Q_Q,xJ0A,d_g-4qeLHxAHfm5(g=fQ2sGHEU-7vxgff&05@XYtG=.6JB/5c&C81T2[:@UYDPPf`'US';jneur-^aVNZEgq2KPWZ)!@bD*ii;&rP8L8a%/6h&fpp]DAME%e7>GFp9ru,B_XFu/iRfG>LR+PVf>04vVDexM+b8)3G[O-L]@a17T<3rB#HZ:w*_j%,(Z[N$ZWe-(HUsQ<:^sH`fYJrNl93<QD>t##PQg^n'IdHrj6pPj3HTgwUP.%g4-DAT<_A<YI@w$lxg)M_:_r@30)OoY/s93WudmoXg:xA%9CUhE1XOdrbe3/N2[sf$G;=DG7M6qaenEQFTreu3M1k8gG6c!fNg5$GiWRX#/g&c6:cAaxfdlIj!12*(V@J[sL=JKTnsTpb/:gL_>Zi:BmELtb=DV#)J.wDU9a-Q[m&+$7pGfV-m,.MUwHvtgI9No0_F8(+QciGF)Bu06-Bls[Ia;3p7eiV'b:HUM@Vic`J4,9@]70)Q$hSUoD:L'jbT8h(mt5<T^a<_u4g*&40<I@(<SA/u$$rC#&aH+1^^`ps-EbRCN=KF/-c%21-ep4-q;LVTWM/hSTi2Kn_h1(CS8ai8ES.&YfR8`mAU>M$J_q%NN^O_,D%uLQIR24N0,J>W[hj.P&.$,%aPQEkgU<[CN:SOc.Y7k:>j$jZtFrU;!L]R=O:V+r-8CnNx]/wb9'3N<!N:U(3@CVI>dY=n_1&i+Pp_V)-7DTFQkIS$=iP+Z-3.)VD0pBvcHnC;WT#AYlrRC*8_x,2f'5pWN`ILSp+PhhNX5a3[h[Gv^l3SA_=;/&QA$vT<ilm;Hcg7`a9_3IF8)(UjADr=e8m3wiBG4-Cf;/O6UDUti.[s!')9#8hg4u;<20Bc!P>lIKjl@3PnTsSA7@&GG]-Q;VM^2uVA*2DBnI[Q73WlNsp6c=lZ#AfmAFIlBsq#<R^I(S(R<2]0@d&4o>FOm+^IKAo4D&WOe.bHe=*Rs&kL=e4t;)oiYq)T*"
    "1x@)MJdaDH(ZVRRYGe^.7%XNG&oWJG='b7F.&f[&skHpE7.)&+2>RJMJ<BDD>1*od9)H/cbQ#t:&H1`8U9jSW+g_Xrs8fX%OH2DDEYTFsMY<WflP#GG%SH5<853ChE.#v.`U_f2mIH;'%N+Njj(52=[vp=9Jd67u-ab22D(8<jXAYVE[-v,OR8a#1laBaX)$e*g5WG`7$fV-wWP#PAjj$w6J>Gw8k;lSfrwe<_R8o%vT&4n:#oZMB3JU^f0(>br]x'+q*TJb5c@FSk6uW+<Gk,-J<f$Pd@(7swjpYpQ:dOk@:N&j9@G.f1+L:<De3AL_8i5WHQPn<)RIswXi6.B33h/RaX..cwppu94H-mFUW2xUC^e>^r74mFp1]AT.@gWdTYHEoLNi8Q$ctC3j<st,uHiO`).'DsdSEtI^a*8uG]IjU6MKaBJlIx2kcVZB^b1&$h&Eug<RK>3b[,u+a$I]&7b=Viwq6WA*RTad_VXCT*$;4B!/GcT0h'<VeP#=[RYdu7LDkv(g3@GSHQ#rs.C:md2Icta=d4qx>^e(J.nvdi=@JjE5/Aqbho5X9M5sh3v%Ih'uPTa3GXMw(U`PWN3ePKo+2v%PuJ9G`'Vsn<k3DS-Gf(D6hH5r6SC!=Ban%j##)^6-s`ebs-q^W$IRTsM8*n)`h*0Hnf6**spq('l024N:E,c*!i+2sfg0d5E1DK6_kZ[gfG't2=Y.R`S0cWwZ-EuQO_Op-LVZe$h5Y9)mA=`'`^D0W!fK!&;pBvpjv$,qk52'BF&]8Tv]P/ug]DAS>nIWDOP`)l#r1-f:LHQ+QfjlOjmTK!n9^;=Yn]uSA!4jFIb08b^Ms8.4/8JY%.S)j(:U,0*a+k&&0##V>-`gT+LeA4JI5CC`;W5e68m5L_<4U61m]IAa=G@NE`B#fw9.[qtv9W<r,r@x1]CJng'DV10eSh_'#gCo@G[1pTuK%&$Nk4:Pt3X#9#cXGL_;=EQ&GFmq0U#fw($P(okdtx;U"
    "0^d/R<m'@of>2`C4^8CK^@;kf;;a0Z:OK+R*.e=]J'0Q4e($>*2<Z=g<E^kj.Y4r._Gq8cf.#jYrhr@[U9eBi/[K5i*R*c38N-r(GG[:oOZ=S.EUb]VtEKUK/QWxTGD0fPCAL6Nj1-8WilDow`u@2@e;4<IM^FD_D3fxAiCbroYOL+o<sQ#^]u:colcp*4YP(xSb@(dCo+3dGE^R(S-e6dn)q$bLhLB,ZdmjZcJ`WPDUTs#v*7ZuS9l=%-2!T[-MLAAjlc,@g)d2uIn3`SZ0mW@NH8.nh,BDtl9aGXXbHP4>FdBB!J@[YW0>MAtT-+]L],05neY.KdEIFmBmK@O9s$<0lcYrsr0wndEbiChxjf:)<4fD`Hc556b:Z[f&PPhii+PNsTt6/Z63[o/)HA4J5K,$WIU:hqjlcu#94eR(cPbUeC=!ahF+k4lwhwhk^3;KtarMk1.K'ik1m`eC:ineG24SNS>g+bTB@FsJ*S[beb9>eD-;C67.gEio4C]h'ZhtC#h8-)tRb&x:a3.+6;RMeSAT#WUrdtVgKh,bZN%c<I2K%8#QB[:oki;LJ>9_):jq39eQC25<bAdOHZd!RV'`!Rgv]fvnlR[v-*>&u2[#pN)@0OqYAgQOa[JU3qp)7h*is@FH!g2w:(ft48IU//g<U:1t7ikx@P9P!Fbr#>1hOM)sPBqLHG.c)o>5Y-XRh&*DJM,w3qR(#ZDSal`4ZqH0c^an3EP7D3M)5HKj-s/3*bWe+7eh6>Y7Gh+tBARYVn%4V-4R$rki0_iWK8oM/.wP)4ShMAXb;5`eGc!eqRc=i`B)YW+RV#<>_Jt0.r3ZL@=0LUql([o*)x(+!dn/bAOa@:*C(<:mZHrrL49)%m^E=1+EWYEKH#>^+D8+<prt%k:1(k*Q0DSO;TA-1S,'l_CDgp8b1w2KjY^g6'79g52,-j`J#*G=DE=-,G9bQuFJn:4,)l@@L*Qm,d>lAqnhxW1&:W!;dQdAQoD;Pgx5m#QW"
    "fG79<C:RR-*Q!w:#hjVK9g2SAr62q3GLgK/oZesp$9PH8:&^>+g*$X:M316kT669g-l.C_GBKCxZ03+wF&UR3Uv9YO_M6o278LdrQiAGu@gX=boWjIFNM_3m8G9t50Qj!iN%(qcjn4s6*5@S)`d4ta^)5egW^;vn>EZ@2$V_$m^VFm,q_%=DhYgXeVRC<XtK#C$]0Lc$[sx#(OBK$&:V(X!HnsSW^B!F'%JiiQU'&Fg(VOYI^kdVq8g4j8H@ZG!<p0s8AAQ^qn-cX.1&_coe*qgGMArw+R,9bGX5d%9b2soR'5Z]CJq<_K@$lh4Y+[/^cOoWM1hWS-MH:HB-x[CZiJ/G*/3fSR)<bI*MEk0@k-DV<9N:;wZxY>9&E6X7:/T21jm8<^3Xjw6@-L%2=F=Y8Lh;@nAxpr'>vMNo5W:bP1huwWTgF^fA%wv%Y%%MV4U(m=FUdre:7&hYUw'RLWgrdxUZNdH/R3@aJ_[0v>cjsjXaQv=cJW1]eZ)vZTj^4G.Dk:EXm<]l_eg0<$i4w^RFp4LXN+'&.un*m0xYJJh)+#ibr>T'Y4`)A>R'J_21PsS'QOn^EP)J=U;mMpWcB'<a$e`9&7ePlU:fsvA`%UwsEtI.7:2JwdA&r4P*3^Kg$H-[X.L[55nL94n-&B6Jr+am-'RjtI^Ik.+q^!I<b>vpC6ZL+VUjxI90fmi8:.&RFWLh;B]&Wnna8DG#=Xaq^_to>SXne8JTt4mAA7Hp4I$9^W(HkUpQBg$@#p)a.^c9/(_SGKCjxea9P'KIEs<WHBZKBWo0;@L4few2oW>x_CALP#@f/4cm`]d6lYpt#^6px!MK[,-)kMcc/4FiX;(K33Z5E9lOrm`KG'5^Z(9N(-;+m>]eWJ!qTG4*=.FRBt>E6mm`d/r@%<.43O^krWX1eoj4;!&hYs'IY]=g:9UO*V3/tE%.t/=W33Ys]eqm6iSWe1.Z-KC*chN68c:f8UUFF=O>U`v0VTBNX(sA%YO0vs1S"
    "Ew1VhO_H*kXewmlRW+#W<Z)3UZ#EbnE-Q%,Y2#5/iR%5xb(P1SF7D:LS*TgNBWrqxt5`w$^31fqGn0T/H5!l&FlEm.NAHHlhc^S`<XE5[Mdo>4>,dB7sO+_u4an.FQ=po_O4o4$-'Sg,LoI`'cZ$n9T)<Md@`4P,oDIwh:']UK0K-fv<c[^OPP.#BgY-lES!/`LTTX)2F6$R2Be/vP<O7hoI^x1G3=jZ,.uKTUH@JkiU;&GM>DW!1+EX:&h^x38=!rdBU$^/5(tKx+8Ovot:!*/YTx1t]-#wg'36db[4Erm@fV20kO_!grW9CKJ*<U94`iFsSOS+J07Ak<BSw,A0bfjn43QU%,]Jj#PC9MGQ's$d6Wr:LSbwB-R]Uq/ZLK967k2UStdSCx=dVab*GT(<KRQIda<m4F8nH@Kk>]<w5[1S4F7Tho]UZfmi$:jh3_P!PjdLo*,Es;Lho^v/Ad)lND;;<)+'OlW;GZrtO-(%aH/-D7X'uR8X&V69%MV9QVVW^EN%1Bv1fH1Vv)/OouU+ttu0;*)[CMwwd=u+I6;wf1tMr+P(o[Qs/cOB>7/1mB!Qwg=8::O3)&99GOiBl$_f$tVSEI$hNMH@BPT<q:j_!kX6bX)ojq^5c`H*=P7X2[0@cV2iw^McNK2<axqU67xrZIs*ama=Do3/w]10`PZGEOOF@*PH3M]R`eOa=,]EF0*]#WoJ[`TZ6QdccBb4^G@#fpriL8PM%7GTbqYsE$#n&_NSr>ps/FSEYr&FWTRvS%7csP4Ctw+GOe^*Mgn1rVUqfAnxubbVf(F#;UNDf:;=WfEVGS.tJ.'xV$<Eg(iq9*EV@8,/ZPJv9iF2odxPwMFrs&4EV]!.RA`gv97Nr`f/V&e0lKK4_v4p(-d=8/mFKs1A4_uOZ5:^FJR',QTFX`dsbrc<9k'00gEr<9EBvW>kN+[Visq9L71`**]f2Q+:,Z`hWSWZ,4^'')X(BB7QDH!/K(-dRB@)`(hN%3QVeOAm"
    ";-9/^C66Ja+O&;9N+;(r5xWi:/BZ9wM,:i.n*61[%jFG9:(-@f<+OG+R5Nx=>H=gn*D3Wm^YfEk'6G&1Ob(wsXmrh@dgfYKb_HR2^TK`mMARO%W7K8<Y8JSdcE;h!S0XF00(D#0):Pcb8m!^::i4hb;fX*oW/L*t>fFsqI@sv^ge$Q`Q%Q!,OfT8;,L#_,3nxQW9Nj!(Eh><.C/7dRm0Zpx%0`P:/Qad.H$eaMS+L2CjTJJqDPM<;c@:3R'bD#2HG#tkbO`p6cTqbM7;^Zp;ZP<!HBqF<CTgKAhhXNk8I!m;.JDAPJg:NoR'%6o_)&JQ3'1XS]*O@=RTZtL,Kje@o6m^V2,K4[oquxrHQ&S*o#i]J.oqcdW9H[lHwIUFM^*&SXiY6ID55dOa#I7;P>oFhK(EYSWn3P3=NLhBWB`b+pbrv9@i`O2B^ufQX)Ab+*77ta(^%0VWaD#T=JT]3rO2rR+=u(gQkt=4R[ratS`pTp.(tjnZZ1K4[1$;(Rg,5=/=C7@nGLZ1X9n(&GliX9S'Lm_'uUAZ.p,H#chI_5qSN]SJ`E9$mIN2V$9tV'c[g]g(3lAfOMK0>SC_Dro#$_Xb=6(Hp66>wHmB8]kM%$&9x^e&jBZ$u(@!Ew@n6a(T=#1UHu&G-4s(F#(B&C^Jk6g3,_b<`440YJe2BM$PQ`0K]jjrhAA;udY#dQl=[kPCF-jleM7$:5-'9]8)O>JL3EG!PEfuQAC<Y<>j2pe8*;@!R^HJd<RJJ8f<b;WC*0Mkk_*P'R^`)J_E><k/R@&HQB#%6QmY%Ec>bX9T[guB;Ca=sC/Y(9ick7Qo7$*jYpq(HLM/50#n)0YG^e.`u4F)iQ:x4`AMP-hB&&F)6o'sE0dok]Co<]rrZCtJ/XoV.r^Guvc2'&Y!;X+RM@]+2v@AntlMm:So6/>se/ma%hJ]&#$lhmv,)$d4'4PLw+q`Dv6WY5[ei<.Xa>p(;1Yq+f4<IQ-)WID8q*3vOQ_uvFN8JYPM"
    "F7b.WBD<r@j185c$VpoCb9sC>[Y7sb:!%L*C5o3bn]G7IZvHW,pQ[f4W)VBFXfCqb=jC8F3[BxB(MUeWBm'A#>i%9RmwNUUUZTm!2WV4:Tku)BB>9]kdb_>:a>da3]GGMVR*^@W,MYu$SvACJ;C/ml]85F+Jfcl9UW=pm.7oIi5wC#a($P78Ev,m&h75dIt'ZsCc@C'_mwV.U5WPQ5;0ZXRoD6teAF]5beY44PJr'@^T=moHi^wN$d^be@PEG$BMAX'$V:Eh@IOAX,[.mfgr%k7CR-nkq*h@9@_cTrAXCG=Ni#leCc#Z_W];n`UO!14WfM`)]O9F*]51g%7Doo(`8e)vb2#>fK(!k3$MY7g3Z,Ns<i-Ui$/@ZjuZQ0KGK5;ouCZoNqdo$N-^JbC$p)*>-=0['JN49Mod.rxV3%FuW/*vs$HCsr8+/7*Icd4fo7MkW%Qj,__4m7C4<pUwJj2#Z`eqvu^dA=$W:3Baq)l:Z:*<hqccQ[3;;f<nx:T#c1WNDBf^PN3t`&BgIFp$pD2w5H1U#tQOn3((u3)=&#fL=.rZ$&rbXImO;jTu-cf-Yslq@2l.TqWNeV3n9C%xNZD^Q@ZQ^*#6`@Y10.EPG8X4[Sqkb84v$Q]hLl@.wR;X0x*u7Ss9b9P6K0:h',GK6'['W5S(*4OD&W_ws+'q'mfqZ`0WFU^2)1Y+YKY8Ek-VHP$R0H@b),R+62@/P,.x;#h=TYpO'^PmAs_Y0R]M_!k.a6uj+1;VZmJOa7#bAa7W04r<tW9n6NZpp1Ip]mW&Ukf0'i$f2es@pw#lG(c_jR9)0M=KO+m7owFd[5]9#2;g-oBo7QXPQ&ln#=jQi`tmtHiMr@2<B>u8Rb;p.s0J^l_N4bS9muqm@MhkgG-3Xd%1.xN<B3<`$iAwsOvqh[Xmp2_2GDflN%$&7<s(jTEZI;[R-!)W(XF0'gTLBbG7fN0=IDW0->JNSD)<#)mVtF`1M/[AG[.4(o),$5o(hHB72rw;"
    "2J+9uEw$KG,-o7&)wmK9<X-7GP5<oUHJ,GMjO6(T4*@e-aw6<M'5vDwHI+E^SZ`Mo>p;PY7,EimS)o;_C9M:.U>Cgx&'89C75*Qv%:oQxTxi93n&l<q$f5nE7:!u,9:5!(S-tO!,D1sjNFIj`6#Sr&;kMHXOe]IQUXuVFnJ&pJ];=Ut2/GZe<`026V7'N/dhWxh9LpZeE=Fnj@XB$*juoTji`&$(5m/7@2x=G-Of3sABW9_!Hn2v2`ei[%]Ip2*OHW7.RF$#Chw>WW]85]hQBr)S`/;ePT%/tH3)R4d_5BxrZk#6w@[guut8C0Ut.LE^S%ALefUiChDOb'YU'=NhSRg.ub@*utga1=sWZ.5>+e((.$4Y/$7*@4B2<=QR(,k`&WO2/;Y2_N%4D=m@(NM=pRFxpGUq2odsq4Qd4lh;CQNcBVEICoTSx32[_#]gkcCfeNg5PvR:Iep_Rc2mY8^M;!f/CX]&pKI)J<Tc.Pb>=>*f`QO^J9cH[f)&MJu*G[-gcV@$:Te<esX_>1#O:uJ[wJ,WNU,UJ'xO#b=%x:Wq:w9S+VLPP7Env.t#awHS&AJc[gD`egGn-GYpSN.Ei*Br'faPW=5KB:wsB5U%iubebq%5djhYw5WY.H6^(,1a&av-q&LLRJjh]DkN5n,rC5rda&aD2q&LLRKKHoFkTl7ls[N@`a&aD2q&URSJjh]HkN#b*s[PWJ_feno&Q48/WOCub.9ZB51Xf9'4XXckG4X<8c4#gGVVk/KGGi7FTe##3Xh-'JT3m^a$@P@lNN,cJ9K#4N/OQ+m&7@A+M<@gilP$easG4J+^FkGSG6l,DB`O8[T=rTg#aT(!=VbUt2/>4nH9!`ckfaaVnA>,54Ctd$1>(`3=#FpJRaJ3vd=nfi4SRiEYQ7<@K+vo!XjKsG42Ik,1dWsOGlL/>P4]%uU6[PAccA#nbFllY:^6Lr@U'88R.mZ//B%_!`xWjt2KDclKDo$ZleF3m.ZEjg7G3$KEgR+@"
    "JGhrfj0X&[^P9uibRah%&c7<`::]X_UUMj^o!1JqbRqU_1l%k@(:Vbl+/*_mdbJ1>]#7hGFeWJQK.m(HUUQ1CndJWP/SET]GG39[<sfpOX/x-e_d#g15m1BlPnR]vJm3O*>Ht-T>/e0NW%&t/[haSG^@gKv@d*]J%0sdTS<u(N&UgFkE^0e2'wL9TsA$o0^LLj%'P8_ZM39]%l3hj^#>_17b-th=R2(*uBqmt.l%ufWn,^5N7.2PUH&RTLEb>`=*4j0[4P%x+b=1=SGEsFoJ@IK`DWp>2Jh>#44>3QYh2M<v=-MU,*L)FRmh/7)`)MCopbOsIBO%9qgbfW-I-i]-d^lN=;<ZwZP7Qih*Q2V7*XL@9^FhOVf9mQOELFQRj4'b,Nj6>i4s6Z:hPH9jES)lB-cPbe)^6xNe0YHgR$e%rH@)6GYmPXio*%V6hl6,<oq,V#Tu-;JT!UnaT:6G/>W);)P&KIjOvAb0S9Kx(4BXVr9gCaN&+JX)c&Z^%A=&Qo_7>9s:2P9`;=PFUMvKk:<K'SVsG6CJkWhr10_aG*ZMCXwC8YwUitPjjaA5a613Ad4MdN!LSYx3ZdnE5-`o`cUdlc89O^h6d'!ZEocGJ7(b6=V)h[YPxGw%)e-bYS_.h4$C_pth92/dKfP*49R*P:ixitd4t3Txh7F:YBB9Y`v`W3:(f@4k/Z_hSD(gVVak@]47nX*lU%%*=_6^6MKXZ>djIWLCl'C:J1ohYBcAYB(G[HQG_;JU*DMUW3-*i;^1t^_ZXWq1'.KU]w2[UX&A@.)DRt8c9__g'fI4U/Kaxm3;:,%#a85eqpZ=PEJE;H;1nZVSFqU3uht`8G*!4[vo^1ME2x>oYU!_$9b1:4GAuMH0`5XBY(%f=KG1!.[Kj)4oexbDvKDjR@5#AV4Gp3ncY(pZqsdi&)dQDR<:.s+N,o5*gx^L4Xdg]q4-s3M9g67C=^cjnBE'_caYp31A3$jOw(Q7)ic%&neOc$<'Rm>'MXZd"
    "A$&Pm-'J[Y_cD5M<)+CHP67j@@Dc.=BWa&fY9cK#Z`UkFP_`l4KDD6wS[VQ+j#:Qa],.Ij[Mb94K9pdIX0(d*X&xL&]1==J4Dj!:Wo^V,B>k@=T2S1w^Ks9Z%Vft4<b)$ciT++TDJPi3b@1E.oe!R`W^6FRg[gL5sFAr1=W4WYFTU5=9v.t<@G#bE_$-F8g4sD%[#q5'Eo[q/k27-%/;JHS4n)fA[j)^m@X96(=2Lt($QB<,.H[&.[[#!9JR+a.TZ7YvtnUsg]4`X`%/7,cUArD/Ax/W)d(wUSV!wIe&q9u.H&&kIC:9N2$,`n`_eOe_<YBDdJ[eb<lh,An$V8]&aA<$O1Yf^tH<<[@A_9qU4+Xru@#RSv:A-RGU/_HdB=9ces+.i'c^QeS2:23BU(=_b+1d0hN#O'.Y^L]WPaZppJ`X#V@)[-94+YIh<7,++Q$d/FM,jkeAss98sNrM1b-`Pt;XtAc(W-saXf3t3j$-i-;%L80O8mb$@D8%,>2a)8_[e=FYom2YIN!^m@G@W2o^j^mtQ#t(a$sUw1/mP(MAE0b,cuje#ipoh9U<BsZO#i`A2,aBT=.Vnsit@chfogiP44r^MZ0I)G2>B)oMGr'4SN!2%tik9E,JFk/@2O`/&ens8I2gTr@V6pK+mTIkMw4o(n+[j7.'3KfV,&!HTJjnS`:<5h$5f-0i9$G]t8-8::G7<l-f+->!=6*^MgqV<)Z/6HmKo1lMM9E)@$%/f7g,edjrNNEVMP7rnN_c#b!S36p9:1F.oH+=;8.x@HMc^4OE1x4eT!&P_Ok,GpK'8)mtEb*.t<Y0W.$`Z]A+eWSG&L>FS-)spcUU]/N,0'Ou-kJrC_xhReqdY0w5>X[JuU;LLu6UYfiKR@jp)8W9DhUJq,CZkI-nPC4Ya)r@^3J7/g&_^4A!=Fls,7nOf<WhIgOh0HX9cIofU]osg_RSqk1.</0SmXk/BesZuoY&nd0BcaYvU<YP9.bZh+ZlZW;R#Q:&"
    "<o^vplcr@R^tt=fi$X,7oqrZ4>wY$'-]OfJ%Ef--_JA_sQl:8aWL/SL[''3I.>)_v4sFiN&T0X02^T2:B@!'li3xjq;BmA^FIr25Jjq%0,F`BaE8Vwe:&[2sR.oaj2-AIpkM8#/YAwjZ4g5un'vlvn8&7]VU7P.aoLToRe4-H_frKO*HJHN%Aai4YYNVdx2;QG@q_uSo:74UDW3$[$E,57R_jfj<&T+p#S$x%>+/1JUe2aW5^`!OeoF[N>FIBR$n)K_E*.=mo.OJCNR35-$^K;N^)RHAu7hTta<tex6qleW`G[EekB<Q*s3Qh:X81V+DS;c-8RQS8FS'BQdskZIab[Ox7='W/P@gJ%Gj:dv<Wbps1b(ccBQ%,AvEhO6D*opv@iXmdP`)0vposZxnJx^GR-+flO4+Y.c4qVpLh4Q@0GwE75*.^_HnePlp<TjX/Op8xx:B@,X,eF<DI,esU2':vTZ]nv8a&UHl87t<XiOK8+GrlpQh2r,v<IsDV@$^.'SRQE;'vxTEPT%61<oJwDj7<!2)NOYp.1X6$;VfaSM6'#)ip:nsYrT@;3@EN(1u#ILMV+bRZ-/3((^s;9f2eRQgG23[EpF/M,_RNFd/.q081rc#Pn3,KbaCeql(_/*/9vg(,nTxpQA3^_7Qf5/Vm8:%_e:8W8Jh46P'jS>Q_UZ]ioVnT_j4gX4s&4:gooi^A2:.k*1G(tsG5;Wa&IlGZwi[oJ+0sU+-R*r$,M^ob3#R6FFl9:C!:[LAdJsuj#MpLc[`nTq_NTQM0MtN:ovB;$jrEt3S-9G2KEouM6GC'i5-'^DD=ZMb<xhTR!RH>P;&<TU:ud89G4W45p'RpeY-DkH-pio(UU.ds#[Nl5<vf%113!xELKg-/XucZd(e^&db(TLhmsYaTn3D)B@&:(cqmADc^BW1&8j6&HG:@ZWMU-=^e-Zx1d0bK]sv.*J8Jetn)JB4)]Wa!^8F%;%pwkFHC#srUq*YXhTlUR^Pp*bDMH9'"
    "Z*-iQoApFA_0rx*XWht12Hl3GHf9Y]-(1kUnH-rla#0gGH>iDpMVBkp>+v4x^P'8d>f#-0hBCSv=4C]8fECiCXi$EN9b3v5I<9i(M-BD&,bti]rmG0(fH:=mR>nTUZ>:WiChdoY*(TO5doOD&&D`x*Rfk9.ine>a)[urQ7/rToG6D$P@gWW>-Hh+]^Ol+W6/Aqc:M#lpBaBAeZbU<;9MWXZ]8>Wg3*TEmR<$.;m,<%Q$t`wwd`TbRP76d6KJvVEWR4`en9p<.2@'>,PSFspOb%Ke-CdSfIOT,O2%!*'2:V5QTq7>9jHJ5#-rN7vg88S%(5ue`A$B>*07k[Kj1CL/76hK>.t8>5Z4q@s=/fZ'4k=!#bFg^T=(i]=Mafb-kMijX5!Tv.hl*G$9m3neCs2m[A`-Km_*+=%8i.ZjCR$OU@QCxB'm6Pb/C*gL1glJ=]G5HABr2IVXn&N2soPDE4cs&%PSFwfM3#l0,Klp9s7s&.[4*7uZMd93EE_KTi;-HdXfq^-^@]6G1w--0M=GK$inTYJSYVe2co/5[oqqm+E^LsVT!^*^sjhg>3%kinq]j#PPPHvnj22ZH$HW5Nb%HKnPnRcrJK9:#@w#.S8mGGR^38I+fpAY$E:WFMkj;@B)@]!R]4HV_1OYHZH#rDc*8Ccm49'Bm2CQk-[v&pETU<:n&u<s!9@1Tv=s%a+1WCV2:Z.@7++'/no`x<81%+&3qQ:wCP41CMln!Kg)e;k)5u&)hQC73=CGaU4jrROADCDRMc@1F72sUJ=X)[17)-c08SbMx[0htc1&9'^PK,6[fV8_`<>02,:5lN]Cq5ih@TDYjjWj(lL/WfRH<)1juNVV;0BuQcdiUXECNr/h&fI_O-r^:U,7Da1hW5](-)@n<DcQ>M1[Ir&<U6Jl_XFP/wd(S(U[w7+;1u=P*]+2q:+cWF,MlWo%8=dc-pHAr^Ee^,AUX*p%iQ1UV4=aO;eKKfrM/iR.*3$!$n+D5-`cpI41$_QZ"
    "MF'2;lh/[DisLfq6(P`:E@OJ'MO98DD8o/FoKN'4dn6^-<c9c$@MVaA+ex8m%+BaC5VvP(&*,d#M3a5,W6PhXs+@$Z2CVT@XU2#v:VkHC)N(tXn^Lu0_Oevn=B[N)JqY&S-(<+TMn-;I<%C>sr2;GIP%Dw>ACtZ`#vK!,.6ct@r1*iGOFF$-S*nI$n,9(+<4wj6fWK*&K/9u%>EYsBSv/G:f=Xhv(m3oUEM+K[)ndFA^3um9lhL@'fTKS5RjSY-Ta<d]$;IEl2$oIlr;;+aOo`[I>I*Q<ScR5J]O3aP'^s5mU=2$:XLIbN)A:2Nep$'.]6oRIS$s3Cgw6cF/'43o1wLGM;g2f8R8o1q=eqg#sjEe>YReD_Dw[jgUHLX^+*3R6n&9]iS6d8^]t4&lJmO<$kQEjX)wm5UYXB=T2K9IgRj<[X*PH6-_>fg*`(9B(/`!swMb+Kal098<$exKkVx_B)$1+$Q<ZARkm40$k.6CCE9cqJ!oIc(lW(d&T,*>cXndp/K_Ou3YfVvRNBjsPIj1=u&$PN*']KU*L[.C<1H1cpa's)+;T-G#$]J.APpDxd1HT.MK.@VhL_[,W3hg4TVQC.!%RC_3AU!AgJm`7fTb@1^oE.@^(H'-QNZ(89Nn1W/@AQ&W)Q_JXM]@4$=>fKFh>Z_)u8S<S`]r,5SJk-GVk/u#kd6E2pZi+;Yg6Cx-HG#kErX@N%i6Aiac[YAd^b<q&ELKW(j7E(r91,cG4ZDC>i05onP-W_uRbu;9t_p-53%glCJ<6nxRXRlL>,k+pOK)`Aa(@PgGS^HsWai#XDn2.s$,s:b_^ZF3[C(I2Gw:e2jlGhR$&vHM1xg_:2v6[CM3#]O/xm.o$V`._`!L-Tod9ZCH'@)YU]CtbZ(U1@7(uNLpRYZr=-9oKA%6I^sU+Tfe2E=DZ4Em7R$9up)n#C:$qbNUcGD&NZ^+6mR`0'iB;_s=^fFfMa5to2]e9C0HcIO-m)(pC)Nc9]4X`@`e0Q+Y"
    "`^''YXng+IT.)574W3xdR=MkWWv-O;Bu)O<%*;agf1,6KRLvASEBI7VU:^o<)xrrU^Rv^oF(a!o4ss#J,IE+B2qV,i]4^)EEXA`PCHu&K'tm/b%p0b.X*8</%FnD%BuC`/Wi:w#$^=9:;')1!&Gg83Ju*mtT5G>$im:rLg5*3xp8o1fTUJTnn=.sY$`I+u9]L/q0^nEW:B$K#i5(sh)d3moUh^uAEh[0gU+KQ3,gD16$:VM'YL:<lQ%QT/Rg4/5jkblsdn2,Je0_E(H5(g@HQTio+N&<S$P+0<4=o2(XRR%e8@uUi.AUg^3spkwce7eqh3%5BM(x0*(P>I&-1voka%14Y:j/`VRjO*YiUa1R$e/VSbHN*Z0@gWH]u,l1.BI@c8P&xh;&n=jQ^4YTRO&DX1qb.hR:cShf-f9`p7QlUWvAZX*hBB9^`FSQfO2Bg^G1@V@TUl6.u_N4T`:r$b4@tBdm&pP]`&1uEOQOahT3Y93[j^`p'BK4:I#l2,KoDFcr,16c^Y(Ro8HEDBxr's@bJuV/Cs+@4Z.>K0Q&ouP*bnxlMEG//-C[R24gFsiAQ,3@G.fR+Hto2tWD8s5vxX3Fb^Kq]Q4`@TDhAM^&w@#62]JVQ>ie&2S4AA*kUaBd(QE[:$rh:EH_*6W/pi)=+^K1hYPRr5p-t4gn.=C^8^bEk1Ub1Y,(=I7O`f@OVYvgU++[^.ADjI4,%dT6pPv@(0gB,RQ)=-C9Hw-)Uh(,2AOl:Q&GBfN!8._e]vM_ID:mM_jS8>[hf/ZM9p`pkQFW33.$>>5p4[npb)(I7O'pt+jGtMII_o:=P<MxP)161H>Mq,j7Bjqj![6S9NWB(RgtgfE^hb]-L>Y:$'Ba*_hqO51i%l#BNVE4BU<wJtKnOD_Qgu=39]a<:SOx#Woo/w.8=(F:ibP_&GcoBN!G;^kmd09T-!r33rp>O3f1ejEl3`^m+V5Y)O0P21gs,H;f7oL@[7KR@F+Q1i.5H]0jbJZ;sJJ."
    "MdWVo@>(-phS1%$8:78#EsrZKJQge*0W[dZt5`sWdn&ICRhKtQK=TjZCWHwI&.<9gcl6qIeYT>XC!>I-<3bR@im:A7^JA8opF@;JJ<F!7P2)9I$+G^v*[Kg0mxNUWM3R;b)k@CI4A*J]`)KQd0`oY5P5%Lp.YNAsike=R^cK1e/b5eHM,D;ZU#l[4*QJsjeuTO+;Md+W[tL9=+g&#dXX6kV3*ah4Q&o[7WHLX.=1E)cmtd4u<CjZ[1j/SLWlCHf+M5evmu1J4b=6YaFsq>=JcrcgAuB]R4%5t-/gIbi12pV;]U7*p&x[CDduHE/5r,$khC;@4>d%w2+haf0s[s7k4lPv-&dQ<$UA(YqVRT<&i^ewi4D)0kZia3[CaQN<TtppH_*sT>a9M^]:09HL@NE8mWNHoF_>B+U6q/&X/T$:BGmG7u<O0r1$BEJR3)2')qkp@;bsN>IYJ*f<*4suMYBFEqq^7q_C2w8`jkZ'9$3QaV8KAQsQ[r1CJkM'hBUC_n$:0ox`i1IL(@m'cMR=)$C@I!bnNe*x88@t4RJ@%sH'-!qWlYw>98gGF1ilj(Or,*OR'YfZ+MA9uCTil.;,41^f9])UMBA^oRbA/nSRvCY7/`$9:k-&pH>UPF*LV^CT%t!7b(P13pdY,ZElFS$,HYPBU8'K_cYw,D1NA&N@DU1s,-pGl$d(2#[w!G1Qlo1fTqJD:-,Zi`i5O`O8QDZGZ#Am&E]u&DW7CFD$^MT#66AWm1iLDf5c4W`C2T)@s@Uckf#=PKZi:@a:LHM]iQQ.Wt47iF_xFA4oK$>'M30kOkOY0Z/.$Eb,s`.JPAroTH)q[pV7j+,^WdeAa]X-(EgNeMObOHCo_!OV4A+Vk2C[%qr#fT+W:SJkBuwXf$.k,Qcam]b1Aou4Eamb)>LQ1Nsc,-da-Hi*eI,:sJ]&*#YK,)vc[c2Ub=,s<%9TNjJk5g>,0J/uj>X(V]4Qie;J!vdJQpF0hWsx5spw/j;CYp[eWu%'"
    "N0WEij/Z#Z3h.tcfIlvvgb3$S2^^ix,xDkN#ipS`8@6..[gnTDJ_f90E5uMH_ig:b/EBVPOrlnCHJ>Rs*SZ2RX/c39,rERY;f0T5E_0qo,+::g@;#COfJ%a&1$$@vX-V[SW81=HX47JCXAWLDpb/ncH*Q'WX.N23#ukq%cq,WjP_OxX@@.2ZTAFXVT3j<T64SKA1C9BbHC#jNl0F]Z.bKEJYlMDc[h'w$C$c7cnETb9$lX$LdqOVZq_LrdUY]-CjU=+09@Fua[qq`nOck<RP16gVWmL=>>o%.;_`=Sn.W.SpWl_fv*K-(e$BY$-ZlVBQ]fx)@GP2mQAFFFQ^f3+97MiF*1@9@HWOO8aRxDPP<n'1:]OKpQ<qd(ARD0r9.eLlw8fhc2a;(L903feGJJvt!B[:[,i_Fb=334DK3(sA!:/Y.xUqp`()@n#-2CQju$hldmHG>e`+fspJ*7878gHKDVoU8[ZRQ-upllIu(nkvBf9^wHO0m^QN@tlxt.'nZ=.hkp)-rj'W:j8gs`Hxs_Cq0'@nC#5]dQi;%Eu-u-::EwLq#_2Kspwd<mVdKw1/r=CMrU%(Xl++8#S>EI^4n!IfTE4v5Fp4l=gma/O6/,/^^9E8&+ERoG_QZvkhQmW8s1qsf4j8q]dKCTH1qNW(9x1TRA>[6=s'WGq$9bsF!Z/fjLasE>w+d@XE2'wq2j<sYf.'#)s&bb-r`RJ4SjAQ:L[5pMW()i*4i3():di:iBZFYqAlJBEI3u_+.:W[^&Nst6w<ode=82ZX7_,p'8f6@j[hgOjB_Yu[X!H0JcjY`X0/qOXR_G*2(t=:ZO*d3ZIvKO@(+MS/:l%^0cs])rNC$7T[n---flTt*6krObC.4Zg6EcrJQ8C#B<HHj4B1p<di)nm&_#2_ZcbV2*6[bOsEPWR:npv`&qfb)H;oO@>+pYB8_B(95WgiCqB@wIHM^xG,HE>t)w#ON7*^w6qOVPFE^wWiURsGM8_Rf:3E1UY<T[iA"
    "JXjmNS%^8-4UW#qa%0TNqP(aIJcv[UA]SpYsGJ.3Y^OO,pnu0FBr>hg+ftlF>(N%4]2b/^q[RIMM6=`]W5!I;_@n0)>nV>AprD^[It@i&UsY.=-dFQAbCbPq;0XuIJ])OTgD&0Z$57K`gRgUKR=sWnM/CkxAWKTR)GpTQ+e]Z;8qqggMv/M<j6H<!crtc/djK;83;E]aTh(Oxo%Fv'tQlcX[w+wxQApHrF#R!2BYZ7Thjga29nU-fpSqBQMHi&>VnhK+j*PR%esb@#0EqLNMgi'F'%8Qvma>V7^hG^;EblJZOLs4(W3*CLnN-9i4nH+WHKjwEJ`W+%mfglYtRLpCTG%/FPQ:'PH1%mjj:(Z4$Om0p5lNiH2fn4*ML)H3=g^la$Gw&G5sXv[QOT9`C(XN$AvBcs^C&wL9hnY+Fp<;RK+e.xRdc7,/&RGS8^=/p0D0B_C%HY:X6*>&b`GWB0bLs5QL3<^BgEV#C:<fQSS1l34BS9G0`qowEv$%pBuv7-)#qhq7MbipGlk5XR'!97ou+0YCxi-k0x[Hu$k'U0:=JO39t!s9nihE8:dFqk;Ygoo@X43dD4kO_sSjEcXJXhuN.@<O^$gr'jo'<i%!YY-bCSa7d@Hj)P&cJ<l/Hiw>D2RCf>d'O$MG2rBUdPcU!-C+o)F7Xb[:H.2GJlCJ_dj$hUQh;d79/RZsEU@[eFr'JGLmB;iSgK$`JO9b87/U;WT15P:98hAXMoqm=1sL3;Rp%P_*(3Rjf@Z,Entp>5vX@5:hV8S!pbX=#Wq0lhqN$cx:nu)!(Z_[0Si9Es764,ildI$4DH`b4WvA:AjHG;!tBVVU%)Y$m7gKaBuWcq'`l#H;A1jRb;fm.LvKk;2n=+/`S'%H7w.aYaKJC$W@@64b.DE/FA!;K+R;inB9O7)Nt<x]*S[eQ[SP1<b$rGmFnmRd.O]=cY^J$GBk=pMYYCLFJ$c%iC;$@ZnHF1H&L@8QtDdb(R$U&Tg+i`e4$TD0'>9P"
    ":>/0njO:RH$A-`mb&wmTQ$:I_Rc=x_E2HAKj8EZ81gx!dqPJa0K$V`b,df-_.DYItk7cqFPSmNjP1)1aXN7b0nkuk4cD$0d)JY=EP*=L1)O0e9ims)9c^XsNq>j&.H7t%6*IA2#mJedf3B)84g'IX@U+bm(j7ngX3/rmr9eH:U1ko:sEV,j6@F#md$PamW_l*!m%sQEvM:#(Q+2Wsje&Rq$7/^DZgcNR$C3;&H*HR!,$_Cba8L!Q4:1ucQ=;L!j,-%da97_8H5W*ZTp7*oRBu,1YXKV(A^g;'xa&lNh<+w%qP86u%*NMW]n^MeFd]08=[Loo<MdaHtoAas`e$48V8fww_R;mEXZ>k+;fB]_@/g<SxE9txfo8w@hHcdsYR&)NLj8mk][xI)Bo;'07ZPhr`+_JYK)]2GX3CY!@g7_YpWol6*YI>:0Nw]n65:Sq;2UwD7Jq^>sR`Z/I$;GhU_g-(lQkk9KUaVV7(4h5-XuH8f1h'+dPDL_R>wm;]eb,97If+xn/GIeb<91PoOTSg2-)(qTs*^4&fKhU,;th:I5@1KuC:)E.8PLUx_cV:_oX6H_@$YbgA=U(uims<T.3D+6pB@]hR@I9jXG0I+>Se%H^h;Rv/oS)PE6rBj(X.qn#vL]n5gH]R[>VPZCKt'HC6b!ci2b,NheJ*%e,vhwPM;sP)dFenimMevZqW_(<F.!uEve8lA=`#p)#K'<Ymf0[&+$ebEE^u.@/gMcCjc0ua%#>5:Agj:M:=a3js<'vs)3r+_e8Zf]9=IvU/T2f-JN<viQW3p5n>/u;=H7@ZN:e&+gwHqiVs<Kge4@sQl0WaPle>R;<hg!OK*f17MY+<Ff-1PLdJ$5WRm*u3ZJ'n8hj0/oHoGH:%YwFU$h--)VG&-Zn:0/gTA.]:aV81W4$grNNRVc735SIG4A``C6:H$XjCn3nTaxQ^QL9C]WQ,ZZ;EH1k1Xu/Rs2!h3@EZPhQaTF7jwx++gtxre,c+X9gGjn&qUm]"
    "Ur7)1SB#ax3Y_c%8JpmL[A<^qLkMU%,)T#Bhb%Af:)hZ-=be%rCAhFQ@crKK9['7;c=[5X0lrI*MEF<9V5:fIs7O3+9Lc_E0Px^nB2[>ijV.Ivsk#D+9k#8<:M>%EJ[sdwn)A6Y4%2O*dZ5.%pSH$OMS1=blNE76%ExkD5W(iAQ$l+]RwV.M'7-jE#v:)l4jCeshC7FO7RYO!R^bePn9LHSUx2Hp:M>Iq@g@H&U99[4sG];f^fccx;Jf5NE:1.BDq$][/Pvev9P+@;<Gm8iMO[6X+Hif+$ARvW6!+2igpbudRX,o8+4<rBr_coS4NC7UGF:!YJ`IOFp$5PR%7Q+S389oY39`$(H#sG,@Anl*)NbCb^Kq!HZm.&lW,uCfB<Dl1ReuP*alf=&R.&ttJ]E2M-]Q;Yi;;[lbV>!URMG[=H+:2l,K*5>*<iQ:-1!c^Ocs>h<su8wWiOHdnAbD_6bs2^Q!4,!Hpb`1Uqt,TD&dO4,lwmD/dnl_:)>rF=JO!>nkrD[_vp*_[>:;2Wv]L=UVQ=_SvQ:%4hsk6&7BYsHBrGtSFLHLOQ9gt=P#x4<Gi:dB]_Hp@+U_A_FEHFcrwxlY%VFwHmLKHU7KT0c^#Pj4UMs3FXG(pMHwAoo$S'Rd;vpqe2D^ufXcrfTgTJFg[)HcNwCJT;'%'Yr!r#&@N6*DknOkYoMGnDf5t;Yq`=,gH#e^M)4GGq^J;Dx[+N3bQ5B8-MAS@(+KHkHhTZ=a(iMAh;V6XvTnFHUj1:Yc`&E:X3:>gJq_&I#Rc_,#,jf@^)H>L*_X<$>[gQ;0Wl^e1lH<CfI:2pi<)0MB0Qo)tE=-%Hke3FPHns:.6pPj2'>Iw)H[eg7(8tf2J*+j;5ZF2v1jxx6`6MW:@``W242m+L/I2$;ge=kjU6c,kUr%%t$;#Wt^dsdmg+bOtJjd`).FbC+*`R=TdokO[gcwp2X!p._Y.[ORiB[60_S+.N'51r<@GatFkNfTl4AR(%8`Da)2-aT,"
    "M:@!elbtI8muhfv1r'O@YEf84EF5-A+0s,0s7Np.^L1%O&):eLM/r59kH`D>_bsZ$hv:46&)9+!RfpZtm'.K`dK78rk;W06NfxbnJ]3;5l,x($nWOTPf1!nxq^6idM>+VES`#W#_#_%4^4frm<--XTRQek7ScI-@j8l[Oc=[Tc;YG8+M02b#*8J[Ku#vOK9b//3ef,YEWo^X4+l07X4VIc$]=0:(E;4=bU63<8*NQ(E_F3]l<YmrV<CxNZPt-ADj6>5x2xE./:(T8rP'<O%RW`nhUu-@1hE_Ou5laur<8T&.EEFD@@''+(sM!L*8N4HP^IF2SJfq-Lke#@S<odB;4UGk1g7[hnC,4B;0:VCl3ne:a:ga]EQ1(4t7K9='Aw/UDe&SNr5r&s';[*I9RftX5BE;+r2l%[3^hQ>F1BE[D@8CKXXnq;H42n=>8<!So0`SM&OZ:#i._W*RmXlQ43@RpXPE)g#Mo(#F,gOKx9TKeP36bT&RKA7UH@l/Cll=RadnY+Pb;DiI2W@[;EauM3Aa'aCmg<#,^6i,;'o-v3OSUD3+N,Xnt<AtY_lCnX;$IeQA'a=^Vx:dJ-t4t64^]OVPRXZSH.9V-jirgv_j3>$a+kv3gahOlEI4,&*3uHJ$Vq-r2#W7#[0N]]LUc(D@(iJfHuJ;#a>k)#QMS$4C/S7Zk2K;4mhUExbTd($]c6lc:gh1k*1=%t(W=f<[qvVf;hb)g<P!k3*gFj/mtPN=8G7cmH47s[HQTtG+/qk[cV!CMZjB$brOM@dKD$K;/DJEfhLPE(c@6$)GQoR9OF*.2[&./x`&4nh;9XAq&q_=QU6SLxVPm*i^V]Fr>W$v[f9i)&C:)1%*N=2Gs0]eZ]9k11Oc0)QHT*W^Sb[6>^kciN5]F4((1TfcHF`$J/:q_p][6iN^G,c#Pol^u<llWmQdMs9s+R,6b;R!#01[D=Erj6kQi_)C)+U)/cXPXarv%>:OIfqoOm#iG=V'2!/e$CloeGhm"
    "@*nLNp$)3-)$=tGb%ZF+2!2,VC3*EL/;hTF_>E9Ff9`VgeNvrORTw/QW5%w*3R$6T2'8eZ^+;&)M^Tln+*2D=e9*S_bC5$K&U*71Lv!L'+gaMvj]!:wb'.^7;tfWgLkC_NAB<*r^V_=$a-G%HD3Tr1H#n46g<-ta.=K8Tj#@0IqO0[PGj#J=T%5g.rQ=5=hVT5*euRP.Max*MC!Bk:mgc*edcxAchls%8TN]Boj<;us_=`gr]*0a`q_Q@@OW>V-*Hbm#X<-ku76Rx[];/ud<vg=B)l52_D%coO29NBgG4Bh5:o3ui>H9D;=AII%5r!Vg0xKbG@Pc!NRYZvo(n+@D_g64`1$E))M/M))*LmRtt<B3%;#]>jeu-<wJk:Xt+,R$rn:S:da%,J]qD=19Z8>>-lhkirsEN=P;#Nnm3FQGhWS+SxB!r&6cx`$Vcq.<q1MtDDK()7+E5$F=$I$tdk*,C4(@5b)J[F)M(lRBTdbID!1#Qo-g(F/JM=cF7+i]/;-xp($^54L=e2[sGU2t[_,di,mn-OCUcS5le3t%qsEhA-aF1:i4)]18qbYL)N'5TOr:OXc_>']J23a=-,b;ObZZ[vlAK.PT/Vo#jLZ)$t.76x33j-2ouC=UI^,eN,UoZ$Ph,Xq)!pn#j<PF/5@/Sh:P3JwhIYt[6;PV/ATJg@,sWR+_BhjS3ic[TVhntuh6M3HiLi53q1d=%W(cq*-/^)@>YBk2Jllb)u>ovR188jYdffGS#@OvdaTjR]I#t/eNxds.pcfG7@Alsvh:jr`v-Xv'2t`d)1ZSH2qm9k^rHWqpSG/;LI-`lJ)ios7@&J[a&p*5[R-ret)qd]G/;'E*%RBr6IbQIx(C)>T>[^fXECr@Q/%ZQ5G[lI'dk^--94`x^!]SH/Q'Bqms%@K>sMp%PH2ZxIDaPb0s`HCwW!+gp;l(W>(Q]#5lN2IV77OLwJ[BtPq[*5.70_YeW00`H(TJxjbt*5NuJD=6o'7.225%gUQ4"
    "Mo#fNZH#frn8FJj`k%e&9m,(@R.<!5)N-DZ4@'%(b>bMS05kf@BkA)=T>vrx#X[Kp`u#q;oW>vMH*Ln^@bU7`m^Rduj-cbwr$`QSPWcxNt1U<U)97]UVeur6<T7%70/s>,n_Er3)3K[ack]mO0B'GZUKcHRBrVb1tRpb^];@pi]-X%cMZ^spV59Mk/5(E:dZ-kwgTEXmJxtNjTx6MU97O+Tds#f8EK2J:JX8,kiY&rmswDh+73#FgfKuLoTr/f&+f,MY9c>H.855[-);ox<@*x6]nv[*@.MEYFes7n]<eI1$RQRxkP1S2^.*$EDZqa^pgcsE=JXEHGlJ.e4j$DU[crx-w1Q#1'c;)[a:7<u4#F>8m;#GBR1kP5_Ob*H5U8Ka>(u.Fc5qwQi<9x,2Tk0(BV!RM/.[^^E<TG7KE:h3CRQw/8-),6M3neWT8Q:N:FD2YFTnbt)o@-mln^s@a5XJgvpUY68M)Nh_>I6&RrnN3NWBu'-1iBT>H8fp,.AFr=.YQH>3VX-2Q3c(9K$-1>U#jJaiY:xl7=#k.&)cqq@;p-hjV.Fu$n;k,2@/R6g;P4@R_P[=WprjmnrQa2bYgC.fEF>PX#)xd0#Qr4D5U)ua><Clg*h6<PX$7un!OhWnP&!XZXMiZ].rWNEOt-v@F3<vsU;2!/g04vfv:=fH'6/;ilr/;>!H.^4@UJOZ1NmC@[Ja$+.=aO*!.,i4OlDM:2kffBuLL@o)Vjr9*JxI.Af-B0lPW)TxViDA#x528Wc>G/GE;^F;_<eP&Em)WhA[An&Mr5Y](YOqP#-:HFh*2ADSwOd(f%48LW9v0nvP#M^8p^p9RQbi'ELn6pAIJ]9/4eOvOr@+Nrp28Q<iu1f!lg(]NM_JTst1C8d7EDKhFS4lO,F2.Tf[JX<)5A'W0G=sen8g3Pp^h`hwAK<pI5S(2^P)L0/ta:r5w:[t)$WhvpCTC7oPsT6pf+R'';R0Y:REEq3x)N-+kt5sc&7OF2B1@efu"
    "OZP9KA`8jWTI,]WcG2hfp_t5;M,`ijhv18c]oZX]`vvi,H&14jF@)iw+dS5Xs#ZV8_S=4O&d*kVZ-VH@Rdb*._[wbW`ck@@FTpn6El=)k*L(B9_[aB,b=:uSpQDXo=&k,,@aSuJ-%E3478H(i1i%*oM/R%tWk%jHs@ESR=aj<[YQZF)EEw27kN^E`_xNGT3'<V:oIT5:EwNO1kjD6oim:A;`jhM='2]@mOb/.FleSYESb(K_ZVrn>ZjVPfEVw*<P0V0IRx+]7lriDWoa:*mHN0PiTXKh_E>r:K_VZ74d$SZvZJ5Kfl1xHYX'HNIcT_NP[AG<ZEWIqNj7$!;rt7[h7HGWjpcAhbE_5>v*RV'IdvOO99K!mAr!pd(Op)QoTZ;0QnVGkZ_n!Mq2<4snMEETq+dK*W$d`>&<[MJb1JG`VRD):[CtVCE$%M1P1rQ^A9Qb>sC%H(5V4VsUi-gr_5l]`Ui#l['`uBvN,L]AFY$F0387<J!e#aN:M=!1B=MnM`il5cpgaS$qP&-,mJgiOU>/KEbrWOH-:&I'B[#ha0PWmqWCVQ!O)x9`-^2mO'&8a-b@J[j+SBj]pi5:6Ce1(#>RXm3NC+gX.WMeu4$lVWEdVhOwZAJpJZ#@t`,dp/nY@c.c2=Bw'^`N@mCR;dv-+b`J_>BYo8hh15RMl>@Wp5QH(VC(r)Mo-:^dhfoi^6N$ZCB8KnGQD2S/kED85>ZZ0`.X55$6[1Ds@bU.F-Ek`d0L=]K/gkLi)sio'-kWrfUUs9i2xcs.p]$MOR&Z's4f;I3KZa[0ZNY[IrN=ESk&!m'@g-S*L0v^1+87O-I/eK/VSq+JYv@)x`;1-39AR'oEVb]jZpi(L(Z,TWWY*3;jRx/G9tEEL836,+/#hs7sbT]9CRa10cG0S*Fd5>FJ!V#KZo5<<=/6Y`ixX:aR8g>[aJ4g_;iG_P%)%pk(on@CbrxSDPjn:<S]K0X^LO(@C'3^,+5oUpu7r$rRW=4Z,'4:_U`9"
    "RMjD,WliOqXC<Um4i:04QPBREF3]xwSIl=tOC;j61r%Gm1jeYfRTHC=A>Y)Ym`o>'`)msD&eEEuOQ%SMBYOt#s+S:u9gh`b[hc_3E!L=@iOY1dckp4`8J[nSg9eULMA2nXXiMx0.R>#T^M^kFZKgua@n%FbA'WGw8m5)v]2M0mH0L&<TxrndSA823)M57%f(8#Dr@tlQ]qdMHm.uUQ*hmGb88_[6otEY`H$%6+iRCjKc2d!P86fCr[$UKDP0M!,*gU=8.bneOdn!3O9PW[JCam2B+N1K5%[>-=iu-v.37O,mGU'UGmcK`Dt5NBw7X<!oPpU1iEW%L*@+>fb3uil-.6^S4pS'unK2PqBm.3Ck%#8'Fb>b:-p*:5WMDdMTSwx11)Ts+'1%1qx&F)/-MnY$;Fj&-;CNGHW3B./<117XvJA%^aT[x#%sNKcMchKi);IqEh:L5AHSD^F)#aAZ:j&J@#E<S=JJmuH:;o@iZo>-`M;(`j<<d1BrMKVJ:=/eb)oYBvvexRsPGp<WtUYj19lDuUu_[,jT5pJmSQkH:BMa.k&=2M&CNxXv+`s[d(&pobLK+:'kme1Z'$3e@W0M<uVegob5@d=/XW6^K5YH2FH8I9ccs#C!MWl+oX/'A>;DXV@vW/;Fr'4>P:P*=(r*V=4$#X]#OZd#3c[ZQv3JnD!9.@_]/),#[*5`h>vrKZ</@DG2>>b#UTiILOu5Y$90'P95:Td:82=mZOMhw13[*EbI*&pCMGOb44X/wo6497<<j^f]B^Z1O28P3_RSlfE$NC[lte-&TDr:x8,gC(K1jT_S+28&Knj9ZU/Z1hX^&U!;6Ahpp$Zhbni%cQAX0ev<P+U6jr<Y-]msj7f`Z]2kI/Gq:rT<En$FU5c,k4V!HDbJ-'k:kud0eMT]c-*iK<NwIt9a%<WnR=M^qHQY@9T[9,%m<bb&8D(NpZB6&LR+/_:S[^Donr,vA7/`B!;=J#wMLI;kTwQW9*!,-(gV/PO9ml:I"
    "C,3M[R%Dmos0qv:6xp%#0_;^&MrL/*W4#W8*g/;O1uPc2pRX$xQWZI].eV)Yd055u4@P@vYCweDE_1*,B=E*;N,9b>icsG#'C`6*MomcgVW^_jHQnh<6-gEg0lJm9bvik3/'En53Y^o$1k=da'Q-q3Jj_S@R&/6()8kj-crh8x'4ejbWHm3_TttVHNxOvl8EdEmZ&$'-J<*KAm)i9js@3Tjc^V*t=Q(Z^WLlpNmd&Pkd)1nIdW#Cbevik32EoR3+hi_6sLxnX;&tjnS<Wg&CUC)M.]Z-gd!@cs6t.=&[t8wCEF+hmT#MF)CbFGJ26H_5'$0pNBuLNhZ0,#]TJVZt_]0we&o,M!:HdwFlg5IE>=YVb^TF(FfV1X3H4c>i+/75BnsGN;4QnCn'4dfrWS%a:*kSF5XsbQUbw-!Wr.p3lM6h^wWMf#tspxST76mAp&UH)[J<G9+kMrg_)H*lj7,S('&rTSmRtH8>m*`2T.E)+=Qvi//;YG7vJxl3D=fbxn^Hi!Y:UrD:2s6G#Evo&6A<*k<8WrrQb6Epo[d+2/W0loOi;6RXccUcc:(B,0P]sJ]CE4:h@cC-H>>a2%a;6)f12IY)EI005+iS2>$lX#ca;-CI3+2PmBUVhU>Du,'jU0SVYU.(3YBol(J`NLwo^9;kCU6;KbDx&+EuQpFP#,';Dpdp:h*7xsBS@cq<81#FT]136XKXA]Cio`Qh_sV_;XmS=HGdb^VZ6G:i44:]66Q3EQkNM*Eoa#NZf#r,$HVC7gHDBwQP$o2P)JM0Dp`G`s[c.p_U+%b&9-d6OP1.EUuwcq)x'T6bAfrb:XuYcBr;,/qp]>`TGg:]Y@NwN:/audBkAAmi8IilX.'u14s+$^E0Q^QMHn0^*NRM+_Ew31/eaq&[IM:>^9w0D>C+Sx%1.F3a/<K./GXr=:=jeg>b+S(3(9++*Cm@v9m[I1^K$^UmelPbi;_Vd4h_M2EK8bAM=cl#Ur(Np#YOlP6/<OS<H^V&"
    "Oki,R@Ax6=n,8P*cSVv1($NMw=..WDWlXj<9@Dv[crjCtF*rW;C,7V:jRZD64I5VKdlW-['`2MJH7jDI>FCNO2c)h+_g5mme!OMT<sBVGmadDZ>vKRG^L2b:0nZ/>C6eD;.'j.c)xMIa-p^mbeuvcsJg,:7V7(Gk`;vCr85.YO1#NVx@+<MXER1jJSnI(n5uPKYhBnWNEm*uv,eb5(/'EI&Zi-MsH%:8ARJ/T#R)KQ8$I]Y^4s&A0og=bDMYg:,-bW9$*.a^ua&h%m0mgTFR8v]-TvSg*^,qsV5XmOv[-Qv^CAYk]T'(0JiC:c`0d'g]FH6=.EE=6HT^W[0hbmF$]2ZfTOq*nrMORC,B^wSe_GrwG9p9.(&*QI7C6IJomi34PXt]T$,n=DK&+ib9HCrWCoB].8_pDxq83QlUOp5VREeBqfAa.Xi_F3aT]O6FO&P[pdH-ph#lJokLRdp,O]1=0eGG,vTK9c15WND6,'[$k>9e]'Q1$#pGH#MVOl1w>`IlfQh8G<.5f:3M2Tk_8,A`w):i;&*L<,lAffuqL_EL=>V+1m6h$xw8dXE2FaS+jl>J`;@3T!_8wmtuIE_hdE3q_$8cHI_;EjK*S9t5v3e.1m@`DXixjH<4(bl0G^mdhm1a^HcY%=S]1!EBr'>S$w1a98A@^cG+b3PcH0oC3b82V<)m2*vMMUcX-W/_(dv#UAj$qVPjm0*6[jR4@YM3p`McY<rx%'VSDats>d:s1$r%&m_e3IX:oZ%XKQ<`_#%/_dZCW/G6oN#Ypm1;kk.1pMsq4E,vo.K%:$Ew@GAV+hSZrDnC7`W^6Qmgf7^0f=8COvB<R3CX_6P$6pS#P;;^dd@8u92f]4p3X6:[x`!f.nSsKb'EZHx^l/F`f)]j8+[sNfGEvO9)MoH.xkj5]O8tp<9a$we_YpYol@NR2YBYl=rscc(]crt%!1$Jg_ELgTg+dHevcG^N>e0@fXEW%>(J9U;;)jD[Wc9ZvB`$]/(1AK:;"
    "X!R*$l2![0ndJ#l*6xM!1x`MPEHYB'Tto`Q3m`HX^hF8/1C=>.OSD,a>Ejg3n&N8T4@sm=^U`WF:Z<6'TVp4ss>e,>0]:scPp2&dM,'h`kiL1D.KnetZlK$=^'1[`GlXM>@J=w%%M#f^2>j3h[j(+mWOB>X>dN_%(nsE'3=N`WqQRZ.ObO=tC<#s5c^J223S@RMft-X@O%oJsSa/4PN8X@ga*)54g6i<*@m9NB.']l[$I]AW_Tv`'0A2'UX*.7(+g!Eg.7%gl^HfDnfY^6OEekVo@':C6ourC7_J]@O;;^=)=7bP^>g'3&%#'(t^Mc#@pG.9IEOsww0<0sKT&iQ60iIEGhl;3`<iW+ahsT%E#p:@m;-d3sdn@n-@#;K'Axw]g%>AK_0m$LEZO$C0OSD^`@^,@N#ukV=1p<M0;]9aMH1Q(3E3BuImR[*v72]H(1vZ:@Rj]o3n&hp&_*P<wn(1n-2=/HJK@R5QS$iXfT'JN_4ZV[Vr5:68W>K7X)s*)K8_+cQ^1n[v;-Xgv6c8MLTtZYBTPhP178Ce71[QH<<=sg[m)cCEn3NK,9GZ=,&T&knJuD6UTxqBXSYinx9PW4q[WutW_n[18iN'PJ4]Z.[XTN*)fGVhYRWvub)N)c#>=GJ$b>mWk:M!`ZC+eMmT@_88_>D[K/I+s7gad(oMB^oZY-&N7$9v:O:&g^=GB(5MGbv)8=.u8Gn:>0+^hCMUeXCf0Edt]nXL9jNhw0:D<Vj9E[X%h5UO3xAB>%@U$:imA8VX7mg8I-sH*HHYj1x_DiAU7:0n>]e[Z%8[K+;&XV3SKUt;N%-7JS%7poAdaKY/Yb;1aNf>DMt=_EVIx[vnS8Mu<YH>GK7Ts>d9ga(1miqkEiMWOUDS/!pkXnN=^-4BIx&pSjTi0RvdgT#LDn9#!(G8GJ7u:$b[1TXMU!BX]A-dVTSkb=W=,3FV&.<EV4V+iHnTc^^3be5SceQP%AnHN#>PDm>I$mJwVWTPv,qnt/fU"
    "E9NTJB@RbPRbk#S.M0]s0ZFwsYxZ+'2^kJCkM)6#)+.WuYO[f([-rO-<I,A>fpdg5^<<Zw`b;:0#=mY_EEu/r)jEgG7iC]9YI:[BcB*Km2E'qOj65pphS@aBYQ-f3$hc*8<w=PB;8As@#v&e20xB3GYx/e&4_KRuQD]VESi<EF^4SqbZBx!PDxlGgSsN9F$AZBca`u2c9jD.UYb$f+OB8UYW7C,s/&QqS`r'#sSXopCbakL6W/q]J^t=MT3@Yl$&bEkq7<@a-m*dR'tQFv'4@h<o]W$sDK/W;XN9/Z-I::koc=/G6qa3W<Ybw-^f[IFIH.Y:LdjE9!eZtPm@D8b!<2w%(iX#Lw4QKT@HMrDJGsRTX's-X0.=nRN7.$[:'OG5vH##V=W4wMRsH).'8BO[8Go(*jF&#hE*N]g,i/)mn5Z^),f8sW$P4A+_W+F%U(5oUh0USbHg`snxU2SeSGfcxe/&e6i5tr=50S2/BR`+P`i;>[>XhVMj-6=fsG*'=)@[JLKVRfMpiXZ*%`$L(!PQiE]MF+_.Zf*^,T.LHn3'gGMG*+v9HlkJ8X1n$I$_1Z5<6uYHeN'rAJk:''AE_#0%!Z:k_N.//P3CFtWOkKT,L+IpsqYlA81tsk20>/cH+(IJQ0&Knhr!p_8Op;do*i`6JXo:5-(Bd(YdP4xbCM@51>'*0I5+'B*R$4r3>JK13,O$$/oqxUOhiMlS>Xm-h8*u>7JKc*gdA2+Rd'fGFMFs=3m^L3;&mPP2#Qt1DvIY9RCMa:hSxfaW%2l[[x4!9>_IYoB'7ZYsxJhqilHncQBLC8ME79Vk2XpuN*+KB^ag74H#6ieCEGvu*90_YtJi>YbCCqxFUGYL/qlkXk/04+nV8'C_sD](Ya.quM=8$PC4@#M^Ul((<HMY*h3fn9:HhMn>eWYZu2'^e^eB&+;q&1VC9rS0h;bnh*rnrq^Q-:uQ@19!:SH&r*Qwh2$%ZN!fMCnRo:XAbF4]wOnuZneiX6.x"
    "73B193Vg@98A@`O)gu6g$9t$+<T[ZoCl:wKJ588UW:)dk)q[@;5sPPtF+fhrR[Pl'iq8a6c[uvoiZ&=!p(7;nZbaXQ-`j3wX()D`djMSWJ,v)0@jn2u-ex!f*o`]/;2uZQ&6v$[W^)'kk4J_<nqqecb[%oVOdgvpBn;NMXKW$w3'YPx5i:!1PU7tZ@1rHemMum6Xap=s3L;sK;0:s0,x^/rmd3l`/-1Wp_n;s]2Xv@=A$BEd>a(+H_#J_V7J=FL(<%'qY_)5xUR64nTf'Pj6'*E&=nf.gWi;Zaho']mnjoj&a9BSgP'L]0H&v5tA&XNAI9w0f1xdxq<G=u8Jn9%!>wD$&/;]QE-66FMg8J2JJ8VjL=Hd(!iDV^04D+mi9nUbiMVZZkV:IBAT(*qgcg#'%:LR^xJ@ba+@bL<1(tL:mbJ=#v;u4P8EI8Pt@doH'#nU_g/^Ji`[dS>ZEZ@uVj2uP89+@i4b>arCEWuL8eCa1]>cR/cZKvUI^hNRrgp6J)SG4w5B>(axiCMto6poZHZQfPr7U2NDB]..hsG$T,^J4AQZ[N.FEVirqDjdk`nV$$R`k3aF;gRuV:!.,x.Dk7649M2Ki']&:qm=/`e@SBS)mvgaScdo$4U&IRZQf':EW%$1X0pO5Wc>hUYcKPDG5/;SE3f3g+hd1v#aB/T4ZF;IG3l[1P6u/r*19D_HnPRYb9e3OE-$r4MLMT=l,,A:r;1<%9jwZ+r[Fq'UE->JB$U5%5)HO69cr*5ehbEFOt6n'iS1g5[r`42^1I=DGDbDQMncf]FMU]<$_V)AdX3#@=qb8-P=l:Zl,*;I&''WN^4^'61kOhFJQQ7F+iE;e)393]4Z8%WF8ph7C^V'ck9JF//(%VHdqXD;dkBIAWYaNJn)UgOtR^;-aC5BC<87T/C=e>xmh8RlsUNr-hLD8&gdgUp`2wG-,Ex.L.bo9n7L&htS<6L'EaPV9h]Gf0mKX9B2K`xVQPN$H`<u7<UnNpsn$hF."
    "ivg3jrYB767`_huXk9v*=VBoC4Qg[+Q]>ecM:#Z^SAxF@nka1<9dGK,[KYq)Zc+VaWkrI8sxL2[7L=l0d%S#6JxfY^j2)S.$xSb$gXRe-:%.;hJcI%mB<QIxi`8@nd5*$udOEpBBS$xhZBsi9.ZXR6`*):LfIf&(U2BqtDlXWgY,:EW_q_(b0o#=6EF#`LF6u`PXv`aF0n*Qq3,p[/X=`xgjQ*jOD_LC:fH8ESGoTC!SK+UilMI)oY:1&82<p/'QQW.KEZME]UVUp<4N/5`<5Arr;:Nw)Gc6JqT(SHq#p:%,h[fi6[!K6FWlvbhXO17.iWUEl<TXod'^sC,Jx.XxlNGPMnxt>kXPpv('xoja5mfxL+oXxl./xMY7M_lU%eGiVOsi,*.'j*<rf0Omds#L<=bFN%bS;H=B>/J,dY@SmdlW-3m^G6j:V;w*SE<T'spgn9+Vj2Yg8modA$bd2B&pv&=A748b;R'lFq8r@<vfdB/#ir):Pw2F0b7UR'REV@@CJ[JBAjG(8g9Ad64Q'JQvTY-@Ue'r<N@]F4,&op^C^`5%XGAqESAlsn+$*`*nE4s_^Ip/qAs;ZRCQ@KBE6;B$-h!@[s_:bXE>@5WED*<>MC9[3nxYKYmjRrR<XZ%Jws8W,I)+0u8$LA-2gV1el/2.:9@b,+c[h;dCh-$'ZQOf'286/^AG1NA^LguJLm]ZbX$rhcEt(f@jshfSbT-C_+Cmt_Vg#CZO$H@C$Tl(s7wF9dp>%S4`f<k&7H6tCOWkV,h>bEnA=mc9U5bl;>6BQF*'2RCT!O&_wYFMcQe3TZNXsiEZ1hx+elsXcdZ@(^L07r2=U30EHxi+<L^)1%#%*;3=lpt'50C;OpEUHWT](bt4Ls[_jcqV=OEo'Lv&qASBnBLre>cNb;cNEFH54'BdSg^W29/H)Mm0rc=rpxQ$Aa+C8tn'QNucSs$L5IWC$;TE::A9EbZ3*XQF:tSwFV1X%UPOFTmQ)5Q$'7.@LIj99G!]"
    "a#7tOFom=-`>%']YfCR1SSW/M61Fu.rXha^@d=a*kVVdid<10=Uek9]%-V>PJmYLmn_UQO=U<IZb9a$VsJ:@Q<i(W2U=]r8dti$78JRCV'2'*mDrijxCs]CMhMEZx3Hk@L%<)R$HPg$YDnx.Z$Ax4ZUl@-=95N]AK3#JjTZ@NYm;%CDe#/t20B&8(U`QRFmd+,H.ZWbx/I8jF%IKxrPTS/pmJv$]Xi9aN[suWQPDQ6(P#=[U>IuLAo>@5k71O;-Q4QI`H+-b!f<Q-B/-V(hb@$:wF:4M^H;fWXB#foL>0iDm'KKA;Q2lQS=F,OCr7Uv(%*Q/jeuCt09*5CVU68+@+In>.%nN:03%O7)ZxqZO]RN/Gl/VQRSZ6pH6ot[$fXhJ2C)&mlDs:16dnX2wX=H5xO9bI*7YW>vVO1=/c^89F876)@ql@=oC:#AQUqhtV*62l,4],-i'%$G`U9f<$Aaq)8Sc/#4]%#qtgFd[,S.SXfFRLmQnWa#_>qamAqbn<>OVr0dCpL6-iDBPR66+Yp[2!$[J].1x+.DJ>'v&EAcHW4J($uvHMZ&u@g%pg'4N+n=f*5VLFS4pnC/JLcVQV]Kd'q7tdmp&RF+Dr6H9M7EWP85/=P38B9Sg(>[[@t0M3VnGjijjUNwq,ff;9q9/bS/'Hfmk9kHtkB)HPHI3D2Qx'P1w9OVq=*A@Q_v)doJVb%HF-:%M:IP0V5ZE4#IQ3f[P,er(hiRtfh_@+Oq'@*bvW3Jcx/Rp08@G)`@tU9W$=:o&%t3Xlxv`)V>'<c6J_JQl:+1W%ZdN9r=PccU;hG`.xFIqK)>)3RMqsbs6L[3h*uoGF]`WL9eiS@Ax9_#;SubHKv=Pa<lpF#5fE@%GUo%*Qw!/ZR7n[Y;>)H.#'FAuY3c_)]b%8QF@_OrlJ/UV.t'U[Jh7ie13T`)XUohPs)#N%DuiUYlU&$C917;;JDdYDr0aTnb'On>VCdnl.Ct7;gc-]WoRr#F;(w,Kn(wIIj%J"
    "8g$tp<8=u>K($:jCuMQ*$e/]Q6xxj$;rb+4K+iTiBYP-:)NNI=.*nSkZPM6OMLHbXXk$@`dK_VZZlQviR=Lf5@Tqf_T![tq_[=pp4ZEmCEjhX<Jg[3,gDw^a)kp738B@.%Q4YxYf.0;R<QlqLoZ[DZVGSB+Qks;VOj&K%kMgUgD<qie4l;`.<,Wv-Jule8DKr(..j,MkbCLqo^6Hj-R#hisDUA-q(.4t'5M#Mo[u39ih%.jQXH9Yjd62VwfKd2EF8sgdTRXELl1t(phir48-#Go,]dUsv@`cD'iS)iS.[^B]f2uFvF+a'BZ;B$ZUtLcKg]Uxr]/@an;tRD;HNHDtB'%`-ZE,/ie92qY'aJT^Gc21XEmeRU=].920iLOr&`_*kZCB#8jgF[$s+wK8`XkRXf.^:_O&=&sm>>wL3gO+><EEN(HmBwfHTJ_sUu3)5sw1E9%L0d7Q&#ri4_9#uj3.###ZU:g7.;1bgPr[PH<^l.j6JcYsTY^m5]TC#11Wl@MkhM_)O!4lI:Y%J^Hr<<g&PCFBYZBHkkw5I>Kk4EYQSev3<7_+PFOMxjjieBSM4Zv5lumn]rLJIRbo^<@`d$Z=dVuHb;BQx;KU<6JU<A6BxLT:s$d0W3;upSGo(k@Mnr[$@d2CtEOB&>+=gQN0EQCxErrL%@]wv_isN8Zb1FD<e&5O=:BfxZ[=-Wh)k'#'<MWf$1je`:CGrw9D:'ra91<*;;Dk@H@!=aA@c.*5W4%sj9MlgA1&S@Y20AvQ2I6xT/Xx4#RV#*Z5xd511&ui6K/IOg,c3:d^s$OE=EYJjPStaiJQXHY.@`uk3R5gZd[wV6'%G>6BcoC7,.jYC.#WTg`!uu$GQ*IUPf.[oXL6Mb$B3.W4Z.pY;M=84JjmG]kl_5/u9;8(4BH:Lg5,5D:SB*Q*NfhSO-q.40_*;w2wNAWBno+7+fq[P$HVZwa&TXC&+n*7@[gxj=^;>9sc+V16r.6n]W2V<Jtedno'*TWS@3`V"
    "^3+2_;I2E#El2:H)pIPCI3B@'3,JCTg)S3aTxV(kAbp@D/,c3m2,<2Rf8.xnMYT-tDWZxHnO23w9d.n+g;ONi@;cEfSHimMN++J3<VRn_/cm[`Yf2uflItQI.*ns#4SP&n<CtJY7N]l;i7]r!XQZ.e_JZBGh)*L^COk.aCsn>lt5<GH<9fC0Os=,%:;3jk.(Df;dunj:_gFtZ;sUXV@MmNfBUBR%T5;Tc;(Hmp3*6wV@tBq4*M^mH^rBMj9`*>&H%5d.GF'@0md4&Zr5Gw8;>Y]iq^Y5AK5xSIm+GE<o#5L+.'953;=MVwTnfqvn$)][)8i$1_U6A'($IriJNdA=m,E8I.F@aK1'uw=1Zcq#RfExkWfX,'4HDIG33<v#=(q$8J`@lx0qLwA#.`9=cG5)%eMY!j7Y2VTX2Sl[:-Hxi2*Xj!GltfBU,9InmF&Nkn:fD(Yo>2%ZxYDxH*0''mLFHE%MK<t4U&V.p`AcUJXp5jVl4Xc20nR9;=,AG%XjvJOC9nL(R,HYj8ZXv=Qq-`R.p53H5hWV.9m0`n3NKNX*>vSpF8s*N^^Jpl*If@*JG(P3=sLl^Ep3^JY99U@eja;Xvs-b-rYW*p_RbAJR0iLCj@N-iBIk_0xZnKGaq[.COP&vk+V]UrmG1)5`unn11_[@@pm,:nBFZkSv-5;b9inF=E6f@2Or3)Wq%g$i_jo$hI$Xbh74_o:ErmlmIM%^o*rBg8P/qS'Nsp.X08jlXj3xHrmFp)ew)Yj0`[quX#B*YS'H4<*nGMq7!6NG:A*c5CD]v3ji';@gW`-v5ZWwV:Bg_nM(VweW2xA_^W@9V=n<WE2uBl4Z@/Gr*mLYDZRB>Z4QpgvFag(jQiWnVEOHN6nHBh++SMHr:!_3*<_7_>(MntF)+TO@`eO`Np'b%PK+_MGUX$AQi-j.X@pZ[Wqbr5%C/Suo>+:O;4NdSE/Qh[q;r`2M`OAc6kM0'+)]CmY/hn.wr>.[g@Co,JY*I2Q4&'ce"
    "*XNB@rN^Y+TR<oD']!c>^_V0<f/;^6qDGKiTu]Xf,h4Y.n$fJkcVO'e[>8)gMB!)PWSc//8XRQrbY/5_PPM^YGw;nnA_HVT=k3Vu/g-Cp;MpTjZ5-&f0so'6n,]=^domhTr#FJ#Lo28#l-#NEcSYCr_.0H@0C:$hTHQ&WC9I'`^HVGB81ioqEsJ$FZSor*DqZ^^g^m/X_Jk0D),wxIR[ZXmecs@]s8TD3/EpuN.:jV5@X0_F.Du5.Sj3aOgfM_a0_;^dX&-.AkHU9@3g;A%co8*J1NB(.=C<Ij[,$!]99JENckk=NYSlE&bv'r-@(o3Q.EMjma>Z`C[M%AD<ZK%rlM7r6_cBM4fM7%a&Fmr+F)BB*lj[xliXG!j;=Lo_H^mwgU5o+smbQ+RtXJ!Ae->1/h5'QIM/d9dklxOMdR;kq9k34Kpc#meBnDX5/[`Zf^&)&D7G.-tGRYD':^A=+.>Xj1ST^DIT=G,b:BG)dO^!4p>+k;@spxRL],0NW(>L`0EsB.dBX.)VD;kT$76L7chPM;!HD7+=T[tO7cG_X2]%>S1Qwh9]Rwe,LU!w%Q>hhVq7*cmlFrNr$@gANAYJ*i25Sji6a<tNPeuJ(l<C2_8CtbeZn%XFQ_cj!!'FR7xU<we$Y/aI6(n+)7c^81^E>VfDC,%cc.Z=fG$mr#bb(c>.1ugt(Lo9=Ok.3cw:`1x/3%biWH2Ga#TY7UCAdL$xm.%b:hl5js8UZeo=8&Lpi$4[&XPQtWYI8kYo-D[;CdFaq)=bYN*!@^87He]s/WGwVJjZX=>KCMZXKn3l[.qR!'0P8.CDXa@kIf4ahYw9MivwNN%sq_JRX`qN+6)dLcV3*7]/P7F;<vfuEP*q9Y*648nk::821E'I1^dW$:L!s0B!n_r^dq)ccrv5P05('>Moalhi7^hQcr;7g^EDjS<pP9IRm[v2g$I,p_h(Rhb(s,S;Isj(XBbXJY2p(u:CPh_<XL/9p$c-)H4tON.@_g^m/b*6"
    "<VBB0fWo9(Yq,DnBr@rli5(=7anafX='-<pN!P>`B>8T_XYc*HW;'N/:B_:^=!x&Kl-p3a)2kT7Y6DdDqR099MB&3uj6RN3XK[$<^E*7/qDJb5ZjNpA-+SgjI3KDQ9gSCW0C9JUM,iTnQf5<8^e/%g4JjchDZ&aWMYBwt*I>'JSotU&f;5[%:kOEV7xd+O=0g*0$9b!Yc_jRH&*Pn6Mof6++gkiYs[s#,dxNX=p_F<)S.ShKS>M9W(.4Zi83<1'Oq1[X@j@M90Y25V=N:6=dqHheZ3PQsOhw7Jnbu/o*N&,a^:1F-$v'i/EIm7<>.L]Oh@.p/:d[1]gcN;:K(-3n3NO[bt'[889`gS>;INMGUH9f;iRDcm#i6``5qwW[s0QWfRTnqdkmclM#YOl00bER4hR[K3EM8QK-&QO;CZD-EZtdp#[$/4SWZ.]BD#]H$/Vaa+d](cXrY:LbC^4XaWm[w3.Ff/_]us2b<8@.;R#g^/+/0'e#ZjviX4gloh(8Y[E)UE`DWkv[$Qxn4Zk$N#9DUDuRmO'r+c_43.hYR44NH'X;!R1ECDTH8TYSwF3`Gd=31`q6Yo]'n<w<shnIv]M$-@0I4<'hJG6(:IBkJaT>h#xldmPh=mZ%Ka&`8nt=>AjjW474#D^<$@ga2!SGFgU5K5ObKY/cB:m-C'g3$2Jq'jp9*JgGN6Q(6CvsicqU7HGEd<V]we7Y$cY]_4ILNNwrl,sdVk(#[%CGvmIm>J!khT&AV@6/@.a=3x>SU&(>Sm(vlCIP$&g8CtG%Z^2W7R;d1i-G&ggYV&wq=G;FQ:$jd>Jg19->*=v]>bNwubAWp:;L112Ca0YCUuDjB9Mmn43%iQvQlo<uF)/E=,K'*449</8Vk98DPn&]HOvp6%oE5xXt.:1-71Jv^&nejDHWnx!Q0`(J)[x^n,gd^3<7qg)Gv[d4@e!>NndM-&dx.$+;!$u']<^n3/ushWX`sj++Z_PM'mBNPOs!a(1V:rid(wjP"
    "e4+I]1^hb9]h84qhrPWE$'19MTfh)51=,15EZM^TA+'vZ-xa&%fJO=U[vt61`Yqamkm`nl%==[#dqLqKFIG7%9UfXokL;:ad;vQAdu%W:QOUrnX3tXbUW%B@$HlDV_Qh7i$vu:20HWV+g$rw>i:Xrv`i7dV.e:V@BkXcJ[D(#u#v]Mm<)!7IgmdQOOZ9WMmHkD=#v^&9U`FHme<oLnEhp[0._Z8^o/FlZdB3O$'%mj7OZ4@qklhTA^f3u*`k,lfq^Uw#JX7k!.[nBi98,HL5]APFGA[`3Z1e0Dmks^SmDBR%1#-B]pS0rC72b3v*ipHCs#7!98hp><paZh)Jq^XYT#H`cd)WG'0+IM+;IqJ<J4O1SgT<FHjiE5k`d!h$PSsV1:ahPBXnmnl=dEE/3=CBU([c[]E^9D@-sLR[OJ6(`<*pc^0a]HdK8t!wDs>jwjjZOB3I/@)FrWvVOf&;tX/8YJc[@MF0^k,$(>QmoH8kGTBXUL)/X$WN>`ZZ]otscNU,:$2-*)*%cTLC$1&i+)s;:D14f9,<gWM9q)T`'x^JSX7<<!;!M!8kwkT/EQ.[L[UcrsW$Q$e<5Ow6:Ol0HtUrfTJl/5CF[[1#.p=@2_Pj71oOnUVh0dn6=c;s*cf=&sYBGODQ,-_P>H[w9$Pp62_B]g.vBmLx7,3JTR04jGungD0,.UO/;)h9*1[$3Qu/a(L/R;I+qvH3nftm,Aj<9O$UA+!`x_ZArIEGw(o0Bu6*QCw4qH8LKsH0'>/3EIcV&=d>uC8Oj^ja9KSHP`D0]OSV8t.CvdlsMFYZ>lZ;-Qi74nEF5Fx(o8n>TBKL=fNu6X2fehMH;-<L*I8I-)V3AfY[.WrqQA$KH*HK&DmE!a^Ae=i6&e>CGD/d37`Q2-U<QV&.Lu<#lTg/m(=Vx,ElFkRlkU.D.[&5S^8>BpR#GY^RMMoIQPXjdc^K):4Vkoi]TLtS=P>JX]B$[:hjV#62(]fv(k]FTELk6Pip9_((_S/)"
    "5loFQ&dX]YMAf5LW33E'i_EV`/g/afOXV'C8L>;UkPTNr:5;UVZjr;7%X!*sMo[=bAX:o_NS':5T9gK-HNNC1F1BtK-_rln.b[('aC8&a=$ZB7C%!ZMY.!niXnE`.<*</(OQv[WR`Ce[iVQR*4eukt8b6>9R/g`-PCC6U@c=Rd%(Cv64i7pRc570Q:4(+$,H6fh)p/aV5Vr']/o+@2B]C5'-^.9;),$N@3B+OnSV8#m@MqW>Sv:%[J=7X0dth@jYlBG`H;oNuAYBc])V3'V9`i@<qp2qK:+qF:XJa2GS0T+g6,2Ld/7e^X=[8*'*0EiudR;#&.N0v!Gfs(u<IHp:VU1bk#iJ`h/CqU+g`#%lM3D,9+1(Z/ifnWGdZ=a=g5$fuM,Mhp@*gZVrlgU1A,bC9HM%P&=Pc<Nkj6)73u.Oncq*9[e%mS_WHZs+C<qj`t%`a8VdXVcoVssdR4:,(I_Kjk%MK@w8`@+;RvoV6WZ7Q&Cwrha*4cf0e#J=8p39HVH''n6Wo3M9t&ULoa;#u='5V1XMB=:bl+x<fsGIM-bCA).Z]=s2HM*xG.`BKvmga^`[gq67GCpOt<bRc5UpqfxS7*8;@//Q4;YCa`E6iTqiS-M_D&O*Yc=i^jpd:Y2OW#E&Y>pTesq3D1cX6X!$ZRwgOF8.TTa:2S/Cc!NUb*nMfJZsPZ#at@-Cl8WTD(lHa%AIg[.SQ<7gbb:,dfx0XnC+3;ARc6(^Rp=P4am_(M`<psa3Lu85*Cjoum*;5$)/M*kZ.cX.JKQ^HmRH1!=AjGbUm>AC%DkSFBH)4Q[DB[sp+xELFCF-D^xkrs1ZJ^c3SPZx<_[OhwP1kL8)&>Y=t#^6XD5&5;rne8fq(mF3.[D<(_C9NL6]13djq]k&'7.K#FEE*Q%M.O>7i1A44_H5=A7o`iWOoM3;d^dq_q[>]1.2^<fcWp*L3e8q3SYs.&;f;MtWJt[c2jNJOUdj-_Tb&uc//TK8sBmr>]+/wV,sib7K"
    "bAaiu%T[&OLkGsFk2a_E9[OD-c]vC)q1N[,^'S9=F+04,^W-ICg6BeD:u13nTcb5i'tXV+cA*IV6r>1nZ]DJUMi%+uiU`24$2r<!_o[$*2YDZNRT[4:,b/Zji^>;B<Z05<G6&5m>mW2$@)oJ-o'rmxhjD._:kSDNWlmFp7xFEktS-AmY^FhgZ[l(WCE4wRA-[-bmab<05k1Sj;gK#2-CsDdk:*&onAtU78e]`pRMrLUJgV6MjPqgYIHu`P1f)sU''wZ,`RnxpmFs6)jEUb_62i/U<<(W[E-4+:@'x/ASSVej88jN*og^PAM%T1FU<Rdb*5@9=3CHf.Q%,q%EvaV',K'!Ei`KjI.O;rhrMc`OBmcLSmGq4u/9x0v0a#xKGS+3DK,-4qldZRhsZ[SEbRqCiq3XxO@-i(TiPVpaS='r`,WVP^euMN6Hpg=wi6.5#.bJ#8:uV,L>Nh_]BxYtB*Q#/Q*Qo-:YCKvwF9o+SBr'hsWi)ed3`[V`_e1T10n0=p@T4DkldmpP$3cXu`0JAO1mbrYW0H3,0ni)u3nQs8Vx]b/gpd!Z7XiaWXheVG)pF*P86ck:g).VJMYK4.*OEgLr:R>Ab/(27%;^P4C]H&DU7BW3D6NRRcS:+dqN=%8:=OJT*NI-u>LLkN+qmac;tmt[Gv[UJA%kZ^*)Vlk1h'DY0Od='TjuK]m*ZO3$3vohbV!s-[0*EFC(&I7+N,V2t<S2n8`F_C/o&wb9k/[YUU[c-sce+Oa(2!):Ox$PMAWduA=l^Ee@ua==p(9wpDRn`JcwVD+,Ws1$:1,r/Q96aZkeq/O&4GSiggAMi-E0PZx[Jk&Cu=nEO[nRU;lS)/Jw%AkPp3nrhB<YGwDuDnBDf7d=m<Q4Vorugnu*DWL>$8A>[PR4]k<Fe(.^J:]FomCP!$jjouH-n@p=,Wa!blQ5+:UA'S.A)JfcJXJq=[3G5raq3_%hBuDU*(uqTlW@iv4]+j+n/aAAlJTN6=AEcr>Y9cx)"
    "6&x=:Z!x*XK/e'G,J)(k)[QJNaC5;A;.Lu^C<gnJkOao<$;#n[gL<mq'aLxVHCLrM>co>-X&iG)_[v,X:k,rL7ufU,,NNY-nH0Kfdtv$T0PxQ>51f'k'7l!k#mr^o`w4GNP&I8(J94GtA>`ric^^4n[ualsR1P7`<m(X_VWY26Il]2J[sjMFh43R6Bk;`$lg/k%dCA.J0NM)Sehcu-;&[mklkFUe)8k/@b]v>nfrO!hK$W3,Sx%Qe$s#^lYtTS/q4.!)F!_o)Vm>SQp^ViK1fAv-goK0!7R*!lA%msTo/k4#cHij+2fCDMK(a75)k9Khsis5+2(UeR[w_GeW&-DZ/wpMJtln@C882.`;<[^+@.:K!-_1VbhMW4@5ibqTGjBZgWEj*n=0H0PnB2PK;')Da;:iPoC6(b^=aVMqmui;.613i+f.nk1W=b1]R)RK#.*J;]g1S08i%,>NblO]k>E)'cr_,[+[+uiw'&DWn][AjP*0:ZDd6Ymk1k&n-Y5cM'K$W#=W4j]L`C/H-g9F+@g77+&C$t`$n[i^O:'m)F8^j9_],_j4=&n-lDP$E:.Lvd/3'wNcgGYR;C+S)eXI`GV.cui=7,Rrr2v/9H@8YAT>FR8S849MX8gH$[e[gQOK+ZRF'7nL]t'Z,q2,A)]gQI#YB`O7[@bNAu(Io6)_Jf9!oev]IK+Qp/p%v6>nW)*lgE/F3EUooQTa1p=psk[[Hx,e%/eTZr$$B/DK%=5Z)pN5W)+D@f_OY9_f,2n8MOdteW8HwK)9#M$aBcpth&O_%MHj3eWnK0n.[8)3=OZ6;GbfKA=1ZC^AA5V=_>TfD]/L9OR0g(hMEANrUs^v!!r%xNYN#cgqPgEjM(msFlHWJe#xDeQ78CKL9k/kjH:iwQn%nRo)3M_-ZXu:_rX#5>F&w!w)1%Fbe+K]23LjxNO-mD+WOc:*TU1v7Xv8iP0nkdO]*v:uJU/8k.=/768mH!(+g>OfOs,2,Jd)rO/[EW2.ShTo"
    "9K2ip<9$%TX7G7GVs:]/swVI(^(xFvZxV'.7u1xLhvliviIrP_a)l0s:>!^nEb'-mkH+@_i%(Xd.HV)c<o`_hP)bH:@d&oir^LhFV$g[&P^A[jZF;9[n)EuT_/#Sw_hfDGZN8ig@nISTA[cC2/&eo']Kww!R#G-a@#;f4V6-0gnrcBa^EM>4;tC!EP'+v1=Gat@cGqOO-u`,Oe!piLBGk6g-]Uuos+Q@5Y=J)WP6cu1W3h!gjJ5r98lx>80I6iT'$p!LC9[FJ*M-#)_*;1U8:Q'!u(Y!*@;pF]-(w#acUgIIb>qnFQ/m-@ZQ,+C,Dr<Ut(b4oE#_V-12Q!XF&!Ox+g.%sn$h-G:nKER:&#JL:=jMJ0s$FkTI=DE,_+LP1]*Fq@8r!>p[fF')^&!k<@2fRP72nSO`6iFUQoeP)UhVY]0kAmP6g0TJn>/E.b/15^<'qvV)q^j[/<^-HT*6q9xr.]iPdum8.8pSqR6H@F!L#<=mO<*nBjDFcT]7@ZmwFER1g+p=.lpMTe46ha49EV=bf::GC-=mD4XJ%8Qv/Lb=/-U&+L>*ESeQX0;=mFcsTlOX=J4jGooBiEve-^0w8p<9ZI(N3]#31<V@[E`ksAe.(Msk^g:au3+:G`21$Y4S'gA&C7Wsmc[uGN2%M=qorA$fBW!E;jn)T+%/YTL36vqHQlnY!C(u^S(<TEo(ta_*2(ZHqP4vI[Jn!teow`OSY$>YYZu%RfZ@vFNRQ]JppoVdSXuG@I9ejo+R/gi*MESLJ,It^K/3fB^@uYBD(3$`JHC0k5Wp#][YrDf$1f4l#]I$L^JuAhhilxC*43&kkX=F<n]-QhQ_O)RWT]$TuT&.Qf)2np)0OU^-H`(NlD61#m$^QLA+BOnLEu5l`P&qR%>J`nun^:+B9]^np]=w^geN,$il,%`7sb'qY9W<BY:2IfvC3(qXC>Z40$lkE578>.u:@2]VE4*7=o[U0co(TL&,n,n^2XH.%La$h5/`g1s_[-2m"
    "k/x9&0D]&KU,4rL+f*1St-YIW1f7F)ZgPfCM_!lHB'$4n4&7vD7#k1Kr%r/%LnlqTlf3.J$^ro4dZ0+Yp_*/3Jj!X^@$Zc[35LF]4@_=0Q';`Q[NEJ*mZ`x;9j0mF@R30XC5mq3=F>C;o&R3=/-XC=6srob2Wg%n@A9%KjPxKci5O/+ilQhxR0e!bP;M+#W4!J>s8Tle62hUDQ#!.Q=.),/U=QWkC8tGPcVG3<QklG:Ow+s[=e-)>8OXE$7HG'C]dL@RRd#LVU;i%A.F.g7iel^;S-.JB2pf(.S-9T'cr=JQ<5!hQQw9)Y='7nn>JhiDMWC73bCQU0(LB>4N4fUWjkP/^XnUj&0XQs@gD-=u@1_x`,2$n9cUeS(^HJjW;-RPZP-S^,V8_f.t6G'/dcOMM'@ac;H#iAuX*m^X^rTW/,uHEPF8s].WEVwDqu,'Oi`KQb2%@!SeKxRG<p',eiAB'w$Adw^^Q&3vfdAuM85Dx`._Fc3dbI@Y0d9T<<eFnIMZ0nv-f))EiC;pQ<Z&*EQ[KcMQ`(J&/[a9[9!TBscX24e^o$0dP&=(JB&@b9Sw1e]ijXJC]T,8:WdhU)>FEj_n_@NFheKZZO8(prU=$l0iPSk;hi(1<7HMmCp'du%@COv5C@>)enWN^K4ZH_MpqM.T5[5%U>FQ!`sFA:m3;jM'EemX3HJi-G-)uoGe2`hB0bH^$PT:#Q]cSP/UR(T<*6X0s47N=Sqk(,WGWx=6)m&TDMm9a.5p4Vv]XD^mQ_PH1D#]N5n$gQB;;>'KF,=+B=#bjGB#bEbnV7*ccLRZKqMjaLN!g_I=EA8>W>vw_=D5`h_3m>'R@>hD+H(,)/,tjg<;pH1pQ;'g]U#0w*PCKX4W;lJZx8J#ZvNW8Oe;RV++gGmN#2S,dvP2`P`.f5HpT*hfBVrR:'I7)fM$jCEIHG]N#Tg&@%P_p.aU(.4Vxx]2fesZ@fsPlmLw80)*(nn[POT#FHWRe]cmpch:hHJ.E;63"
    "fNrrBRMH`9R<(m%XhsU-RW'.Q0elTa:k*YoJ8kFJBSh]]t'!+!b-iA=e/U]2Rj!#(*J:d-YOH&02AT0)QAO.nJTkG1Z[[pYiX3=,**ugFQLWXh:6g$9*Ko]<di9>bbYpgb'Ci9:Jxxe5*/^XHcZq$Kb8+^0]eA]YF)pG,Asl,(#>s<6co7OaQ>sEZHPx@%fvqxXXgQ:xf9gX5eZN&wMLjdx/:-[+.SAY^*EtHL<::S@X7U9Lk4t.HsLwQa6pF,20'LdIP)NF^(89+PSnI)sauMr+].)UYRQ)JtEma#XnV5!V/Jmp/FUjQ':H_V/Y,phDd=I-N]4An<egG@cBdOuXT#Rt+cd6a,Y=L:/[w_nL5_YV#(LponsxqNibCO%N2Y%_4Opa6I@E7o5jUDL,4=jU$[uVqa:W0'VCw5n$(-Rf;5pH6.QkN&QHMl2_+N'8RLqD-T3@8nv<T6uY4m@bxB[G/LsN7hcX(e)p1N#-C@xC`]*2.Da$%J;M/g/h!Q]e4wEIKv<.9bj1sx83c`#7_(h&4cgX;&A'':L9a$I^1:a&Tq;PPNgfR4Wc1@aZY-)9IB[hq=opZ[(C#K!/^lUY!%g`3Fo%<;J[7($)hZRWLc^lb*0A3JxDTb%LtQ[j#&.@n)*dWU>kh3aOxgXUo*ff0#VuHQxuw-Gq2a%8EHDcoxnls.qjj7]A>&p6q8Edgea+_fPR([=cL4OIsr$*2-)Co7<1$2>nP>fV2g&5C<1rWlP^n%b;24<E]839bPjfH@$R=U:(`^O.f`P6-tnBf,YI,MRqfliT$=b%h:AZ5`j=K9$dGP=#<Z8=.vKxu2rRA1k:ST1w-'.CReaoTW!0<=[0PE4lG^.YC2g982p9X)kBO@`'pc=@12*o2v/7cc0<tNS`$lWD)LqqV&:.:QA$<Z]j(ltU;#51*.O&o6/JrEfYYtNTTmU1TwZ[V/eD!073B7v0lOg#JtbR]=i:O^3m]Y`4hj>FZ[(mP=PP0LVn()grebNA"
    ":f,WG;Z(8%WF$8@klf<UT%>B^`'^>M&f6cBR[:VKUxa'T%bfWg[!tJ*Ei`edR+YPR*QtRSSZJs)9!l)m$hqI7K*pr&pT&8Zhhk,TfK_OMR/KP]@cji:/X-L9i_Y+76snFp<.Hj,RQDj=WlWJ,X'[[4d]-x:ZMkO*OW5B#F0<s6*hI!B2*EjoPBp_n<pCZcYe*p9.YxJc4qcI<HCk9LGwD_OZB0'Siu0tnbMXP@H3%fPE6]E%Z(:eV_@m*!/]$:[nuoGpJ'sejU!FH1oRx.f751:4OTr]jJ`EH_n+qu[)$=)'/GA2b<8$H5c0X2xS@ItQc2k>x^2xx49p4^x@9:re=bJ#ed(t]%ep(ns(=aVL^,7wbVRS0(XY*@H76hPb0`E0NCR[OTYg>(cs*9<I4VSxj&)xv`Tu2+.T<9%e_cB1.a/M:VGmkuBF-T^rkL@nNt5PB^3EY4SOS7Koh5p6Pmf$+ln9a!%aBbrK;:e*TOEjW^l-h=_nOXUo9qXBX0o!BVJJBcjk)u#vswk7,`lo*&;H6e1W09:Y)Ui%pt.^g964Q8uf8tpB`V6Y6sSYxt.7_#V:gZ<&<FpXQR5E47B!)j'sx(*Q_`R^h0Q;9DJr9bjkjHeMCc8`k9eNi%G2-mbGbGpOmMd^lX'nlk4QKNiffvJR:M1S)lh%P#$l0E>d[b^pE;1>tCNe`DA)8opXYcrfb@*i=(xGNUK2G4xC<^GE9Mk<;2Aim@e<'5T<irl&V7'BMHYQi38:H!#RMAwa>wu))UwjO)igt4G_ko!n[KxIm`/FY-VkMQO$-Qb';6:W-'Qmj4EE_C8o>%wido&!=_oXpvgbUFD<fJC7jn)Q'(ta.kXJ:]rq68>ZJT3TXSr%RBd0#&3dottxI.`KxRf<w&W9t=cSobj!^L9JfFf,)(:BE4Q<jkb;d/g[h=tVZ%odAR^7[dpb&v720s%-KSYq)aPG6OC&CHJL_ABvZ_rOit<[x^Rnor#&lH'a$!meue+)GL-_"
    "2'3=h15,:[OlaPs*J;VE.Fd].aBcwcZAgTIEhu&S/Brh>ie17]0n:-`h'_Hg7u$oL.ck6O$l1h]chR_,d2`S$P&gJY=j2n<i&wK#e&BCsp(Ta3U2b8LXPa<Knr@+HA5qMJ'm;BaOs[:-._Gqe.bI0ba;DwM]*L%^MY^M1'54[=.c:mda0b#=(#X-rK+`XJin]m3o*'WN71kGje^KwfJY&w`UnEe-)HeZ:&2.7VG(5MUBk@sQT@cu>.b%]Ea##16.:<CJEw3++Aai=^Xm<U.^[YZk;K;xvJ[a3PlJ4Fei`]cSX[,Qtdjl+vOaswsjOSCc/-Ct=dZ;C)F:e(%Ow=Xl>-X$[d.ODr8S.i];%+muK$XF[m)lSiMad)[9lcnWQ_olw:BE,p@)^6CM3xS#]-RN7qOsd;JR=jrUYmjo('Btr_LH;K],g1uR@5ji@DFd.n4g[Y]FEcl[[n3PWEQcd@,Fk>s@XT%ZqhAeOFlS5Gf!GlnFO-QT9hPN9vf3W<:&3@HN,S_@bOO$$Ww-N4UIja[L0]GWrskuG-1<i++JgY;,5sd<GE+eH*H$%ClhCX#p*gbE-bSgYnj*#O_PJ5C!Ep`N,'iM-!*Se($NT!].[u%@c3Qj./xhU9LR]Upn$DW/Oe4<A$5K8sVTqAgKoN@o,ud[MHMjVip64k/&.WVdXGY3&aFppPSQQmVl8'c48Z2.7JGM81M(5XML]V),I:-MCa^E+Vd*=V3*4gWbv[AeCAmDXT.(:%0lZ<X%IR0^K,RNaRdY'l3EmKp];_LYHk[H5ML)xtlg((IsN^%u2!+80/QooOM9^;RT%w=V/`8Cd2AtkwhT;LxRirv$mEBvXe%reN4@sURGFI/hR`UOP,H@QS4s4$'=]+'^fJ6v]@K%j;=MlDWdo`rbbCO+=DiZ5EP1.=+Cp;<A(Q.QC_cVG8&6x2v9^O)ehvia;iPvLJ[u2liZMi;w@con!A::^I#Svk:kDrI&F+B0c5'3dmjUHH5nAb.7"
    "^=cse;09j,Rcgrh.D'C`>i5=&:$['#;06J$F;2xlZ/1p5.b]G^4Xi^nQ2A)[Tub#8.$+lR$ex3+1gm0;qAGcXEhtLHgrrZ>%Ef[$f2KJ01YsaNM3`hSl,hQrNwn]<3[o.=f,XbwE-4PI.v^Huc+0I4f0w,k<bib!K%8#tT#WOc-GoYE4n0BHI#SIAO)pD0VWX&^_Dr$Q/gIuWFe<F.JUBBXUu7Nwtl]<I<B7`PQwnYFJpx46+QN#-3QhQkcfuLH1MU>_Eev6V'>Z.EoZoEKgL3g4Qwxh_:Z$kb.E`x-D<9^(6-iDK%U2xs2>KPYX4D+F^;%+j*<)8pZD!v:5@9k)XO2=bj#N4-5Y!)K;fC%:EKo#Yj7uRZ43==m0hxx^Q@e.lEe'jBm)eeo$%oAA/L`4WQ2#4+]c6KAVn)TKne*bAg8;7fpaZ_:EH^(-WlM:pSRfNi;h's9qQa`v<j.-1PK5@p.KoZLf-4gN2!W%d`3;`wWR+Q=IC!H!29h]Zp*7mdJ4osn)oLpN5L/TV`g(I.%:kQXMY_V-lMVFL>S>GxdXew4rMFD,:qsNK.C4x!i^x,f38Ogd/q/#4C&!v<T<C$!%+/$5]%P,7Pm4ieOf&5@mH!#E/ma-B5jjVY1ijdcC$p:pn@R'J=dke$3%ipurKYRhOeo$u.$H0X$&cd0`)kH`1/Dn07Q]3ZSa$uap%tOs1(,57RL-%[EL*2]mHlUfTW1d8<'=]2F7;7SBd^EYBCXB8tQY)44l7*_QM([oBj[!#U6dIv#YO9V_hLO9;Z3UpML1VC/A(C>.MD`C_s1irp5qQvP*F:Dk(+8b97(H7g;v[M]-].DP8$'i*Rc7I#6B&fS/,J`ZkD%(n'e2EleKm)4:empctPhYMwg8$WVFX]DO5J,rPosp^3:s$'6NErH#;G!VkEX:8sjE7dvIo$(!k@^:SPl(T]o#BSo;B;kWf)nFU^1ge-F`SUSc/t9Ru`u1h%8#[[m*He@)g0Up+T'-e_en"
    "X*VM^E1l=]H&_vs+h^.8ck]931w6OqfWK[>EvwUI'q4KjX-H(@b[@&Yr1n&^H4T:IUULkf)l,eg5W[R3GoS7A:S^0v+iL=K$2K*/^B+LeFr+n@Tk=DCBXt*biI&9JeSe,ZZ2g6WWv7c1l^`#$(g&Q7YN5p!Qn01XHG>U^T&*I^d!Cna6v!LQFf,OeJu/Q[nE_jd)3'9_4BN[=Pl!&h:^sY+@d)(wsU<t*0b<@WeWQY8Gx<5^-(7Q<43=o9]8,>l06$Y$KAjt7CRJvY(g8AE0osbU(lI<)>n.5qCWHwInk)j%`gQx(:]I&NK(aj-*ivJ1.Z2*d6wc$03GMS'EZ`v4,0;b^ttR,$]NviD0PI3ZCO.H)@+VdTs]xHR^Hll[(]s,lHM3pqW6VKNX`([0XE&mo;!vDDObK&_=HMhx$:Spm:w3%pmk:hbJ]Nto170N;n%YfpgPwD:'P3X@<!]BT,jqK3(fXJSfDmceJ/NTlJ9!iOXiT$:8HRL)a<fprp)FQpBuiG_+iR#`#];AXbAvH'cF-S)R1EWRo!2=ocH@+V85:7rFG1+$C'x>8hkVtC>E8U^f/Z[4r0cgW5..[g*JABOT&1_rcQO;i&rP[tEWJ'M16U'5NTvf-9g5VOFUDcqZ5:DoFiim2gP7$eg_s9tf-$a6@J$)oi;;-9X'HFLbRq7'($n/t=#A)sj36Ad.Ldk[f7rD01#PF_P<@Q^gr2GP3vI*l17m2fH'(AxR2&6&U6hi=hi;5p4sGV6D$6KdE^Hw>A(PFm%0N5L8NC,`fgaZ55Msm/l*4):jxc-v.-i*p%pq(5K/wL!j2xm(mvGM78`3_TPm^M$/nds1gA;V>)OAvW]O5f*Q]Hm*K(7-!-Z)fbXu#dN7MFQ/%<QV3C%==gnH;ta)dXY81M&JgqAH6mR7quB+Ie+xXgw1QdomNHEu(4,CK@mQk1NSXmD>sL=Mv/O&q[mtC9eMABXa%Aim9K<5d-NxpF^$7WKghOljPiIT,TqU"
    "*,hENQmYpPOW`lw*28HIi5rJ9cCQ.<PG/KaUKKN@C:A-;hN$xb:w2QZ]JaNhJ'-(.lLV7P91d[M31eVJfI;G:F*+S_B&;1))TqX@=u;^:fe4pw=*@Vh.w<wihhEdl8Vf)#^HubUbe^bq*P1YF^3AW%bX$rP]drt#N&//E)6r.=)+h-;a>b)ne>WlmN&+A!VpXu#/-UkucmZ7Biu[R8E:0a>0!S*ccG_pV/`Jv[GR_N5PX,B6ACmc=Y,r7cfF`J,0%hr7Jji1.obWi1iPPARYE;PM%+e5ZWAHf6+0wU0Yeg!f,m2sL2Jf.&RQt!e/wj[R8Xh7sb9`V81471VBnsj7=fb+f4$SPej8t`-@L3SM@8r1VB_`)/recr)5uTZ[G&R1;R8f+nTYOA3)G:,[a$pj<(MUYF/aoi&CV]1%ZA/%39G4`&3GF/p<rV/aE6RThBEtMVNd'*3_e^<3;L,9(Jn9e_DX[,$mh1hV8eItO1RpmT[>VLmO[+q#R^(*E*0#r3^O6fR(^En<H`2pOB<I3L_*QJO:iH6uf9f4*OsR3-WlRx^nl0+D4p4kK0xq_SK$I0nT[rPQd6m$(3%c*antW<SW)1MfXJ_!o),5c--pBNQi%Yd>M,S%.BwS3Q4Vooq9oi<cqOuRdBY9<](PG5Z9v>Z%<:/,4f,VO-P#Pqllgur.$HVx5`xAbIPa[CPO_Twh)4ILPDCpqe-,#WoqE@LsRFXlOCvA,RXu5CTcaUxp$Z2+-Ebd6[nFJ@xn+X)Sew*'E:ZdiY<P4d6l,q7+_@4,[f4KYnF8)1fK2')QYK$#3daVtob%J=RQ[uL2Ju8Gn>e>u=spSZDdu*/A<;]LQBu>pEhUYKL3`[QJ3&&v3G&u4,YiRTETv[#OD4Bq_3B''[QQ[.=OsQAkSabeMs]T7k4P!Zae0*$gC=mm-CAA(l$s#FYdoi>5G(k!NRJ3OMT@ls]3ga]&k;;HiH@aRlHC#Z'TWmmnY]^8>`d@f]Q]G:oMh0Z:"
    ")k)]9tCurre2BFX[Z8(/F!PCqlJp>F^;#/%/QUJ.'QOq[G^_KlC!BLM$kd:[a&]'K2w!*t:PD)-A=`7Ksw03^/o_LRQx`GdH1XmjjsEt1$eB5Q73*/[<S];bJ9!kCFP'^9)VlXe4VO$iP_V1dC62CHUt=r9$kwVm^>w'e2tntBHT3T9*jdI,3L]9h7L@_5Z'8Q*EEBlbBB]Z8nP'sg;'!a[P`pZgP,s;7jHGt9IOJ)lfM=edgrJ;5U9Re.Wj]v2(n;3xhl3-Z<r8'@EPNa:m,:(7N1Lc)4B;IJPqN@hK'LYCCo_BhSo:Krb+tT_ZmM(TJ`bN1*OP6i/Jf'C8Q.U](>S!>UB-g!ZFMc13u1/P2#K_9fH!l8<f;PvVXX6#9:($u2#e!@Q3>sHK2'PEVU1IV_bbCq3)1>p(X5JaH;RL:n++uh)VE]g4>0r;EImS#J8ju8*QkRQns0]Y4s$5/&W0VTMaaSQV8gfSt'IA09juCXEK7QDTdhIVA+!JJ/,cf!;/]KK[jIQ;HFCwOUsR>bs^5N=^1a3p1v`q>H.0u6+g!A.8mjt`=qLK8$w#EER523<k0u&w)NsU]_h_Txq^7tQWeRYvA>^q*i`p<+;*HZD:2EsOEB>0C,,3@RrP_M%^KsF^RORBL<f(gRXO*A4)!m#(d^R%Vf8uK0c3t*Wl-duE>Dj0QZu#/'fHp.6Br)O^V2[!^)xsQYesQV`ga:=tMW:BimZZ;v3Qx[o0bO9+nXdksMHMH*lderw8Hx%fcX6Vl2,FtHJU*Bw=iCe+SvudK0sYkDp'aMZOoqMYkfg;x$eC>ua*<rJ;H5$HMH:Sgl)Jp:T4It$ZZDW.pBl/hW/kv6T>i/Zho^n>8CkLVH$>dIWLrblm.!+OmmrA/1e_'Wh1RAqEo(<VkjEUKidw50bCLkvp`nQ$J5ljY/@$]=_bs[P2(tu;gbZXsM:0/8/!092i'#)I8OK5NQO50fHGMZu+e5dt35Lx4BHh_2Yn)-9=$027"
    "VsoYom`7/Kf4G%P<avb>RX4dX@F21rN7oF,cVU5`(-kc<ESWswS+Y@Et'I&u28B4FoeT4UBnVd_g%uAS$,:8%]=75Bg)rxqH',wKo&DN0@&+qS8e)j5;.Lx%<_o^mU=HNL.>s3@_TX&4p,,,kP#hqJE8OM*.)Tg^a(GReqAu)cMZ0V&WNV:Vgl=`M,u3@='_93-OVcRU-,M,PdS/ws4Z0oL<S9g:RbfHKXmlY+rs2fF_ce[q;W28vOeoHv'of)l3KFC`/csWTOd#VnJXtYUQGHE*/I_QA-r<rFYomNo=;*^OlI9(<^_26C0xa&L2;GOg@Q#)*A*)4-*D!r=fKt-v/T*h>GwI[>;l.h2.T[]'2*2k+R@XYjJxNQWVT(CO%1@d#cXGx6/qW(mPC/ZvXf>(u>)AAZZn#LOQk%sVH'$K;D9m'V$3erRcB4W=r=qqhX7g`>*7=4o)ra_=[7ER6'OfAxF-V5N)T0dRifJGb3%[ZeHj:STTxR<Y-)or4c+B./8:7%m(>Nw@ZG2P=AB1u@*=6Kpl@4Cep71XHMAAe(,dZ^V.pRSfa7nmQ1NI[2CUr!#++_4,Rk:Eve26B%euw`qRC86`,K)66#oIhjabX4m]Y0v8<_JtSk0e+UJ1Xb9;C;GQqDLKRP&FE#B[6:)j,'o'2,%Ns0(;AAWawH&(4%[Zc2ELC/@g'-'PW.P5(,1%CB1X0t-Yffb&^_ffG:%pH1=Xv*l^GS$:T466uuNngSTE8MH@ip)m='fSYV3@66>.%[!1B.JqFr9k1f2nD-wl*88f81q&',jJA%XHBvl,Fmfmho1gpY_0D1!1]n;&8Aw9f_iJ@#8]/nakR=LZbMHx5_U7HD3.ZY)hijXPNgq*u>OsZ!LB%Snf#u2ZQ_cixHfHP)FZ1s2mC'Ld.>oY1O9KF*TIM'43Zm'Y4h<L:R/5N3h@*'Fop6>^6K.iD!m,Cnm8:eEAa=1x='''4QPT2]WTohhT^r1:t^=4%f]f:Qa=#bEM"
    ">PfZdhT!v9^4t6WRKWs%U(r/MSF7,WmaR:/bAfaOe=_%-@R1qeA@M%q4:f'Pa:kZ'<UsRMEa_97Cq+IPsjinvcG>5IG4<,]G_D3;+oU>BNTNQA3L7E!>%eM,@mZPl@GgQFDQT]o3%l*T(v[mDOw-%wo'xM.hh!7BZx>jZGah#(H#2[o+(Po83n@>K33=PLH`%g;QtHU3W2<f^3abTh/b't_p8%/US(MN-)SK^l(I^-M9u3Ieos8HZH1B%-kk;Q6hwi)G4A5=<q%QPORMk)6)NsA9$,MuJ3[d)tpb'lMP1g:wTD&xC4Uj4J7FjY,YR7tpUD_2h*OJ=Zd5eo]fIk'geh>sgZ>XA2kLC&b_h',F<;iLwfJX_d@Xdnkm(#&H/`^'75xfS-]-&=OWo+1kg]UJDs[LSF<%RS3$Z>Z:]`*=eFPatl$t;7M^81-9q&bE4<fE*:m1OSE$B4U>`ewEiZK_M`A.W*!YJ-B-Sv@!kb=@!<<qZTAH;X-Oij85;.T[_7PLN_eZjO=/M/D#K,K.[-_1g0s<B3Iseg#R<Z4_=aAa%TRm`]cslHxI3[..tvOh@(7B[H:j41hmY5Nswn^6K/m@Q5N#[G[+ai^eFTieeo^<GGs-O_0Fa;Q@ZB.aiUN5ZZ^.<+o58Mab2X.wLDO%Ef,=`d4O51/vg]JqB^rrQQ!.9T5_ag6^RK&oU_]-gILE'vS,i-^I-K:)v&%YEJ&uOfFqVo],[xnk)crcOT,I(B,`5P)jDf.(X!)tgR7&a%,>D(20WhCA4bp=4>I=%0NL4a+Zb'[<-9jJxY&6CY3[vXa]F^1db@r:OYZ3E-4&RD72>J9bL2Q3@=l7RMH*=U91bdWV<_L^efw'8OgO,q3W.4WRt'jUWwfJ_L1x[5YIFI'_pUdC3$qKPJ3F/4%5^:Vu*57rXl-NBqhlfBw_pPD.2sWhLFHc'RA].Jd6ZN@@q03.ZY)f`ld=11>#/0Gt%4PA>R`GdSV^F4olN`SX)ABMA]xv"
    "UAmo^$;5JDd`Zv8q@3Q]<BQv%(7HR_)U@H^5sKMpg'CoAM/C_r*755FS*tZ'3*bB3:kEdTM$w9X-DRVN/IN*khcU'ui/%LEMEEJ5jSP3fho]dp6r,1hZ_k/oP-aJTmbMq-.(tmK^e:c!HAYZqHCi9xUqr#Ke3hLbbwFOq3qj',JuFg;Bupf1><@:WbRv':qAm#.K+[8I>Dqb8s8xje^aVHbE+m:q@;t_1*SSiOnV]!c]2dXn%VbJ6PL`WYl12>bo>-]q88J86g6kMi<s49k@CJ#+dYeSM..DX4FSx2&R5noa@]tO&i&vY74`@ibZkkNjCDgGo@$^$^d63E_YoYx-NgMj$U/+_X-Gp*o.o%pL8BMj4f.@HEJd;AYBWbw^)r*Kw5sB.^pp6TV:3CU;mc@H[s7NCQ8e7ZCrNVv)R`>w3n^`fJ3hA2`2%5sIqB`_YH;n]'mc<fU.8>JX8fuS^Pk/*fWaeW--CRJK)MHHU_^Gf;fU>-eEvMH]*nF*lnB1rW4q^@c<*[s-CO^MSAx41Ub`H`:=@kG&fUd>AElBoAmf`#'n2%4ocN!$OTnd]8Jk#]RZ+^A,_Gr`n4R)np$>:`mOlW;f*7AML3DV(nb&c<Zq'7/kK/HDX/wt`DI+U9s),.#v0]v9'Ol[H2Cr15E>!#38jBt@;r%/UVCEgVW*U>GgtX6j!^ag0dZb&;bZ>]etB&)uQ_8FGd]FCQ/HlmC!Eb:!x-%cE%$^=RD3)@*.fJYa<c&9n6Tufv%CiJqR];0@'Q2F0sP'!VLj0LVr43+*95k.tmp5Ei%K,2NKjkZ2+$dNo1[2OJO1w(&'Op@):<RceK*=84ka#O2XR/jVkOi]r3+fxB*j+li'`dCL%g76x(F:H7I)6q1_3uCv>XWk@SXSPJ,RmNMsT$;ERo*NNQ5pH#wSrwZaR_uCvZ//N'.p+Qc6pQ*x[.r/<BYeJ@E:7o%*QH_A_JZN9FJfoaJqgjBA!M#m_qIkWa;8Z+g)82>YsuBn"
    "A`(ofN#t[Adu.wO[>^t[H[es[+H!<Us]Ril/QU$>egPn/C0&]3gS34Ft!)KM2)$,XQ%46JRQ%W#/xc)8sq!ui;*V^'H44!LBkIW8@dkb)J/r%6:$n,q[XHh>Ol[^_F2xjXi`q,576H#2Pp^)UOIahFY-xfBXn0kA</hY00P31'E,ShB@GYnd#b5X%5A>T$P'D.mRJpN,W46fiTItfFa#7O:pSp2UU9VWnVYr4H3(7(t>nFi3%X'3&OeEZ[/Y!L@ilk=NaC7Y`EuK]1Ma1g<iq5!3X.LECS6GkMqO)oK5Fp%#*NJAq$W+J=32%GwDYd2$M6qI%,`Z]9s+,nO.354jQC0m8:,8`1+.9XGe,uQY5p0R6HAOXDR]$^&U<b9a)#o334ocTr0BwY.P0wT3B]9P#sj/fU]KeeO&(rTR@N@WTSDUV%SZ$ahcmdc=:$aOXK%%o7-Hp&'$,sSfb[DHN2,).'OpJ-nEMs9%^4Ekoa+bfv1%9u]RnKQ:-JSeJo6[4@^HZ4)GRcU;RJq3gSFxdFn&8n9^;aI$EJ>IO@XGkd+gjo/nAw<%bYc@1o,$jsW-;.k+g_>Ft6CGojC6:3];2(&M6UQTk4m<QgtJ+bc^@8k0AV1DP1G(XA]a&r#Z/tffOCJ5Q0a5YHC@$VkO`Wsd;vhZ^G1_!&+!!>MAg),>gsqU$O5$,lmMqwfd>Z!Ee3`v]Bi;%cGp>TbFm.$[w!A@J90>.T!O]C.[Lv8[u0I^Ei:MVJttE9lH>S/eOImX1d7VBPSnW6HFmJ9Q(v_*$P'Im8aZ#]'6t`FEi=6B,)YXm$e@gub8SCBYPmPN^.iOm*I<bC*DZ=H..$HlqAm%KEkkCOXOjW-E@YRP7Mg:Sh]KPbE:[*oXk43Y$PMnv9i>K:&8a4JH1+L5>a1+[)#8:ser-X[[f]'UHm&XR+gf7q)xrv>b&qL*1#*%r:l4huBo4ZA^V82(86nj3[<,[dJg0j.>*B7+dhYfH<[ZZ9=DhM>H5&FJ"
    ")6cnfI9e#S0STn+R2'L/Lg@+5S=^1In]m*^_jEH)p9;v!H_,scT!eecDPUck]2g%sP'Df@P&Ab%V63obN[qVn<)''kpI^o1Jwx=s>H6%M#Y>FL1(F<VIi(29@ND$+kN)T)^lWPI0p-$w04WOvJgUi1->X0ftQ0sr1f9biT8:/cC9`)/Qc[JE#QZ%*0JvdBRiFBKU(HKdl.Og_t.KotaA0KDqA*HlMA]kVA%h8s#wdx!9b:3<^*n,7MaWZ/Xi]vmnlBCX4BS&=Q3]-UP!lF$l,(*HtWCee4DC2hgb=&hP5%r&Ze3P[TPBEXZlV5_EtW]4MOUmxA`=@gi3TG:7MiX8FGBTFEZ$$smEB[obtrd&b@/9X;vNOcJtxi#.C.DTo(vUMg1b8mSU0%-Oet-mm)miJsp-vihLONbq(,oZ.5TjBlHM#3NZdP=`]9p!9n((:Gs`mmWoFV;o7<3Qk;4AtPS,FV<f-;tDm>BpnHBD*[&Px1'5U&NU6^<lEkfkS3u/G]_b+B/&c0JcP'4pPYLbI,t/-[P7E*$$P`L+4@n2@]D!b)_d(uoU/Gc`cHlh36M/Z8kUrk@#/gNnkf4f)&F:4OvJ`Dnl@ZPQ5DRjvs=VlB0<FoQ$Rg*hVWNWNN3n>eE.J<N-%vub!HQ9/OS<^=4c]hxR^f`4E;YB-6H-fp'.F]s5nqqkF]0rCJeutvC8!2Pe+e+OYsoM;>]KDtT<c4glOOw#t>axDx.#GMe76U^8ri:',C(F4Shvr>I.vNRqS/Y%'[ZLd9:9]0rC@=%kt/eQx;AGWa3-R+_:s/^8jj)E6=^u0C^MlTV;<5a1Luc$Snx9=f8^qLi4u;2XRN2a^J5+fSClrL$nk_FI9LaA.1AR_^H58G$*4gu_I:!5#`&Pu^rvsO1F#Du]-*V57h#Y*S[o_.r^(C7;@8C^9mH]hUc%Dcv9ZNY:SJ:J1RCGSUS^EIKTC#--7KrL.'_`Y%X&b!3is&S7.)1Y(5vk)h:@6,W=7hC*"
    "W8C=tc+SD-71^DVQMmW]]U:_K@#p!_YV^8J_`)BvgG3/PM%k_u)qJ[r.)W:`fC@Uv1gfY8@]4CVSuBi[hF@j4druiO'4i9_Z50Vt(W9,$$O[Hs<,KDu:[u,4OiBF%)o[iA3EGVb3=@dROs@AJRcTW,9X@K3nd^6YbRf+x=U#_5h/5<@.'i3f$lWxj`s=9k;IO)bJ`IiWBxN,Ld`vf5ctSSGOF;F9E^=Ank/&$2_1g.=3%`W6<bjC#`Y[p->eKGa$,t226kB(*q#Kh`bi8>)E8EDc$B3xO3@Rw5Q&M6EK+QqqDojFS$416,6/*C1_C>I7P*AXN.x4n(`'L'n/ccoP'OCm2MKr^ZW6N[V4G;N/`'tbR118-mC7$MDZ36GQsU*_g@ew_9:OSoMH1T&gUr&A-T3t3ac[^7t0nJ@HH:ikO-*g*h8nMC!b;:EAr!rLbEIG]Jn*Cmro0%47loB:k1m;!;JQ/YLl/=_g(g_5s5nPu7<-pd.U/!#8B:'<ht'6jr5bZ$efG]#K=T96<kQK=H*<ghZ;;D;[PS'C2Lkmc)=Gn^9gsgG938fw604=W_OWC^xlO(-Ssv,Qe7M^#/1!x!lHMu^:h:iC!sorOk9LldlE<MSd5T[`x-G/H@99!:g*]5'f$]b3e`V:LP+iI-,$_T(l3%e#'045%-WHU*-BsE_)8WD'U8<Piq^5a]XGtB9Z(SkZ7$ke._4tbNHFr*gPTqnqF.%<x+.bHX*](Z7hTFUeFYwTPT-DP;sm`KIEaAZZ(q4I`uKJUGR>j[MX$^OKj7*6MEQj<IA:B2rj*31lUnAv8P0N5qE1%=x1U^)-cgZ)=.)jF:'8e7Zl0aDb,@MZ*s,*S<,.E`Xs74dGCP5DcLR[n%jDr=[CtJfkh9eZY_R>dI1RK!#ADRVGF3/O%ZY^QrbeuO3cJ[6D1UW;j]samn&4=ur5]WR2qU]MBY*4]T<Il$5A[l`9E2VLMp5<1NF,MK:L_[s5-a+^A;0%hD0K.daV"
    "AAGDhs#Y`w^LS9]<ID^SLnBPh;q5gn.iNOQ;'GH/pp6XFP&Je2jRdNe8D)Aib;`]<pSFFTH4Jrjm.6VX/&R_182)G,gcLvwK9/m#k0mCdiDVG_]/B`Z1$$ulLO>QCU;b;!s1,SfX:&H['^G<rK($`Y*LghXnG=175p<+P;XJLh<_JQkR^_ZQ8mk7<5naWH[:@5LWgp<u)6#;t)Gplw=Ve!#f9q!@7xD)4YKk=7/l66lgN,K+ga:kK@5#YAR'uHstDEEVZg6G8[/DD/H@77&,,)5v$d(MMbE0iaf:YCFHCR1SUnEmo.Y>l&6,;r7qPJ^-@GOD[A[->&*/.u2Y^b6E2VE:qEi8k0B^.Ivi-iiH6-tU)gR5:<Jn+U$BCLr`Y+G$Q^c5kk3bvYmGp/9BW4rocs$(mHcTwuC[<T86P7>4g+N)GfnODHK/1b#tZPD&ZYtH&Ct4&qm)@o0J`gI&kg8vxt:Oi1]VRHxstIuO2c[RG$1$CFN@`9(DUsMe3oL@vSZhg)_0n-[JMS#v;@F2Du^tN_YfFQG]/HLMpR8ndcB$ZeOio4k]5Zi:RfTJr,JXSdAm^t'3.c<k>gajYPY5=*mEI!GFjn)Pq#>:U#`ej)!=]SCJM!<O()mr3U)[vd>;,N&3:2h@NRsw-6U;bAQ$^Ptk]1Dr$&ET%_OiobVR`Ou489q!,9NN.j^cW[dMLS2llI()NrsWjx9b:3T[Y^-9HC[r(*L#mU)]VBu:xww.FHto]F>[Cf.FU$Ucs1'@<;dcEGE'pHTu%(OW8;UlHXjb[0s27<1hw_$H8+((U;i7G%M6fc^FxcVfW#xq]nMe1,ID(nm=UQg]60ajpp5Cs5Tn:Y1:ea.)2F9A8E]uiEvAP:CDh7bp::wZ8-bE77.De6F,R!]K9T0W+-B;@@'0hUgMPrnp)nVTEI=pK@F)2-)$>1iYod8:.r2T#5@>A9UXmo0t;s>]5nGtupF_@POM.(bCY*_hnP#aC.Kxsf[$YYpB6R#="
    "Ut9at_837C8VhFg0&Q;TFWAA>.^_VHXa._.85#NA&onugH>qr`Wn9'Bt5t3X3%T40d_C,kEk[fK*P3lo.b75'h`0UP%GGnDTqaMkhsDwQ_)pJUdmn!P(=7sqP'Z$#-^7CVo=Mi4^1N'>%90pGU%EAY0!Yjo.7K<e^;hP9ixZMcRIo5^Wov,gr4BQ-6t)_vG_7#9Bk]lgUXwYP(W+(McG'R$^Rg8h:f-p9-CX@P3EH.ZcB3cxF88$_BxZMfkKDFA_[OnQ_hsrZ&Rj!bM]od*+0roe$VKR1c[krR&do7XOsV.bWVD[Ht60hM`$NL7Q_o=*M,I1;+e7q<nHf9s7JBuJ]<pi(]Qr8N=li!4$rgaN4=m9Y<Um;/BO)grk/q]OSYSrpkY6i;rx5>LFW)v+.`NZ>_#&Q+4Xi2pqB9eZBqL]Dna-%@3gNh@fO)TDfWS%DH>ZCZV76(5eH#e55W:neRj))SWusuZ/$Z,u.(u-fhe8TA]+t_aH-pufY+K`j(4X*j]@-UiejCtO@G@Y8Yji:`$BXYe];-sT$;jNXWS3bihT@S->Y,&0[a$-n;.pQo54`qs(5rGEnrB*!.19^5;id$lZ8+W>W25b7=^2pF`gT=L[#@M6Jk:taXJi7_9*:ILW'+_a1@Cg&MO(-U-fi.F^figE/:^p3G7WA$@nRtdW4lt=%*+;k^c6@<&o-VnOw5HO<Lee[r:>%seq`'Eh5&K@A2no6kj7xWT-GBWcoD(J[u2kpRk4b[,-qBSrl.qCYB,]vP7uFTbefi$/^3T'maQ*S_fv+crBkj[MV0;,)lr/N)j55bc[Y!BPkxOdEe>AYA%ZXqj0tAO3XH^<fedB)Jg@<#A%lr^)Uxi6Zl<(7Q2gQ4:SOOZUwn[js0%H&coJU='`/&N:v<8q*P8I@NU:Epeor@HZ[q2(C]KxXSw%^b-e`:0f6;'%(#L9jOhDe.Bt@,%.h6:*4>#nmPS)[QMO#S:A_:76n2I+Fe&eH.gpe01OlVgL"
    "iS@C%_[uK=65j&H;ImFhP>=w>W893Fmu0tp^MugJpcAFRO^.x;+m#j&tJgs>ZVeRmT)5T)OZY[&+.CCLd=6n1l=Kq_(A1.JRJFt6>,u.<.bJW&_cgavi!TP0Jg!S/+l3iJ9GZc00^dP-[uSO7H>E*>-fj>QXK5/X7/Ze;;:*s8K.q46g#@;dXsNBg8=u26RgOJ6U5t@OoxXhas@VnK_Jscxr[M,OJci5w/>:/1`J3/e6p70Iq2h1RO_8Ch++ib`.E`V_/gL5:EsIGxCH^LRpvHQxOY0,XhJmMuQ#sE`9LLrkiq9ig8m4P2a&a*P=D_C;K%OEtn,$>%/(&`83&!f@[>10^^A06TUtCQfY+IOq]J'q;H3%gGYbI_=@cGbR*)VjR_e1!_%eLsWBdF2/+/@12o(h0]5p'3O0xIS(K5lOU'Vjc'$9OtmcX+f9Oon+(<^wkciUep+i,cu(1*,/Mo8m,1M&&GvW2F]LrCJEG<T_(-S-1q=CI!/[-1`W1Y9bRk64Li-r#!@I@8=_W,i*2f(Dx8b/LVMW%V;TqK.q'v+/+]<t(O[+4qI:^Q2+.+H1K9Z0$,gL.vbcC;*Hh%P_tW)OlNElTv^+.SKPj62#c).Od8J4=&NMhjU2jhCw@GLg2q1KRfd12:),37,dSpOn,p'qb)'J#:_HZE`=ISkS^DB[$kvwa<Yfei[Xo,:P#vL@,b/l&c[xGC3L03=.VPO]Glb9@EOIWbcq7NGif%'U<r6G6WEHt/+KKNe$3*@(85(7nfH+EOJ]//jAv;#V%Nvoba$h2*;ff+lGipp=X0!.<YNC2`YW'9e]cR$&O^8%i)O!&nt'!sg`'u#+q4S8ZK($!Bn%m;nXu!*a`g^7(%r&x<P0fN-k46#G*/S<m9hh&3R0fW]H;;EWh;KwUs>,vsYtj8U28oR6EI4B*o_julnj^!03:0dO&)@9mEEluQDqZbbY@_Kv4XMQ;Nr)I+RWux[.B@6;:'nMo3*k;dnuLJJMVC-d"
    "/xT9#42!%SdgS^>'`IM$RD5_ZnB>&d>6TevRkApB:j)F-4blH.'!Q.0$e/o[0K$Yq<9.gXRQ1OCVuge/-rt>i.B#Z[]F$lGEZVpeFkP(esocSO76A&n(<m>HH&rxa/!%rS^W=BH385SKqPor=P;Z=R@(reg4Ga3s7OgZ&%vISdOP5vA+dQd_8m#$f2'^M:].C37:RtiGXTjit#>:me`&/s/Z%rS_Mh$)V+,PkY.p>Oub4L<:r<Q*]5'51^k2I*WiB[]gbV&^Cf-'ZN:<w@T>I7D+(`H.NbYc9(qPmcrOF!K`+GD@Ynl/d40i)!xg5,6nN!PWRi6x*`8^M&_5qTEOdx*1t<f-ln=-Ep@d.v'P:#)8T]e^x_Oi%<`E3F4X3g)hD4ong%NgccL^%'D6i9M52NS^CY7*MorHLg-fR@>vNUtSN:db6k&b=3tqmviN@:6x^(gtqd'%b=R:a>tBlR='KXCGO#Vn]d/;3acaMg3NqsS;9q@EPK*_<FZL*D.FCY/I1oEFs&ldH4T.WX0rDhT5=Wt/hkC6<mqM_Tn^,LT!ZtQtm;)I9Vx0=^)0*jHT=(W+QLdAtQY%H3JH&QFb`ur@mmPxpqCbf3YM/CfM0UK[#4a[R1tEoVPjbYn2ob04NSKoE,_*1Rc&`iU;-7FcG_Z(2CKcB0`qhMMi%C$/wpH6iBI<s:exS-3SD4wZIvBWVV/;3_$RDfYVY(+:Yi1LEOxZvU#l[ZhTZTKc[Y48R015dP:m_-<m6M[sqHmR1d<SVQ2!StT3!^:ZFFaZsce^B86uqZ[>1j>TqI]<@bOBG`''p`2'*i[[>]h_H5H!/fbG9B)dk^'a>S_Wp5gd!WLd-mlLL/))NP.q7.-T$PaFs.Ee+[D*i2Ys_!1jS81th9qm+TqRqb83S8IkY)$>N7_`4TA1j^d^TngbE)OqvZ^;Ie$0qt;[ZZ-BVC,.7B@E):[4AdA#ZvVZHEhkOcP1)Y]U=A^i/DSL[YcBhb;.'YXH2Hod"
    ")6rJ'I@x8o/G)C,qaV$tP:8Tkh;R&r_k`5!2AiSSr@:XOEYcgSVQgTD3SupYbJ6fci#l`1H&Ypp;6rl8%7>9.]AROL9$>e8JR9mu*lQ*Bs]-NX71P3v%J`'F55-f1@F)CM.`b3*fF<h`:08hDH8KAhR@c0T0+3v/4e*:'H@duxEm#>>*P3qbI%8iV4s4*W;-`ZiLh:pJgx(3G^kP(Z66@kFZvqVwG[2OBTvRWH>i%4t73>lQp7T*/=4Zr^j.m>Usk!dV7%Sq@PRc1WM(1ivVr2F7)wGx[3+$7='&[8MEw;LST!]n6ck&Oda>_uDHYt/RZ8GQ;kN%uo>E^=8cE3)cH3FM8H*dAGB<AHb)1>2N:$s53''wQcF:-#8@DIl]8g!`HdVo7Kr>]X+`:$)DY24.D*.=VW+ZGgIr>d8YUHH4S@vkM/*7&au8JRh2^be[hP-Aj0.)Ex..>bt;71<T'<(t&SOvBalV!H:q$&+@W7!$64&rtj2S$d>U-bYDmm`pbLcTo6uOt'Z%MHo$C>KY4vcqn3Aa6-m6fafIU:6x<gh=B-L$P9pq=QQ%0p)!DDE^:.dXM<*a4e+SC^HGs;(ZCWQN%f!G/<hP@/Op`@YqGw3&IL:'F#IJr<OHZ%J0fI>^_n&-d[El^J<*$N.@WuF(tMt1dt^lm&GL<#@*[%=AZ$9*spf-D8eJt4PRRs/@;ghY+f2IsE1Rxw<TE,]YDN%TJV#ZP-'9WMnP(!%7OP+^110>KEB'B=U8G1w_Fkmw1gaX*[/[UpP;dtXVm4[lH>3df3%q'A;J=YdGiliWAB7YY$P)^Ta(1sQ0_ul@RjSY1+5lOmX4p1X^g/E.;IQ;q@A/jBAY7HJiW/=9gJ3fvorH;3<t+iE(o*,B4e4:Z1ewNX&b4wUTo4&TG+I&RDu.bD_[eir:<VZGRCv&x=HmTl=s-.P<G!GUnI=G2Of4j[Y-']Yn3</r784sa;<T4FMLx4_lg7hD$:CiI5n9_[R<2`k:+lR8"
    "W4m0KrsE(+/K!HOrx/,`R86bD=K@V=)A)c;e2Rlo;sQ)<Z[2n;Aa'Xd(g8AI/g)3aFH&JxM]aGv-)kT=*6EK/5]QE<QR8b7GZR(FX-]Vq*QoE=4qDQ!Z64LOK2ZD/Cr6nu$.G6%7*P;i0n4jWBk2MaU4wM&s@jR&croRJ:YK0j`/T6GF9Uo^j>DQ$]2iIdHxEg]Obc=6B$F'&$^Oo*9bOdNG$O5rEv#]X>Do=5s=&-GbWc,3FFHbWWv<T/hurKQ.#G30b*Ybn/E(1@7K<wD@E6w=RsEwv3ER3O;X$T1TuJ@*CYt&Bnk(Gf_g/-P<Gk$9JR8c^jg=gJ)*cB&2'-#MpRU[7H5=gmhpj@VcH>N<1dH&WH>S$'TgG9*>IxQ]iWAoe]0vL`1BLLpR.cG5gZqRgsH<,X``j_Jg8vFjE=v=,P3*S=3DgKXYVTDSfH%^qP#/`P>bv/'tR(e49N(NJFq^^aJ2MA3m[TEB_LUl0,];a%;:C1)ES6dVBS]7SnP&SrdeX:Df,SZ0E^rQCiPY51/5:5:bO=$7Q76R8UA$BWlHAdb/I:p438HfXdM>_N=!x!:)T+9q_F0VR4^x;R>LfoTMeJiKDP/hgIkgw6a*)B&Pb7qDUD9L0-#1s-i]^Q*X*ra!:LM*4BKDv-Z.;dT8Q,,<g2pjcfe8J[OOqXdV<2d*TB9a9^Ri;q],31WM=!J<T=tk9.SfOG3[^r=%Hv0BHMuEABYO%3c^$&C'f$jqZPD(3P*2b-Uuvsm%)o#A3=_ICP*FXbKK-C')m/aS)k_cpdU812'FCx_JqPH;UpvH]nVI8rZvOw:PQEnd:VK+4+l!Q-muh00^MuaQF9%EAC(gP2UrRMei`7':gfiKTP^6!AOeF17S#ktUCZh+B2,5CcgQ!S)Z*[_K'sqS/_<[KY^3+,n&eBY<J5Ogu-,`.'YGQ%K8SFfEpno(EK$Ml((RbW$.!Qp+^1YKTp';/nZj)#sB<dS:$Uj<-5nd#e&6w`VOV_:l"
    "C#1_k$^c5J5Y/E7ZN8e+Ew@lujNEo2=dF6!1$mkb(JVhXK.cm2>']BW49:ADYYr<KFX8'4MO>C8)l65%s7rgbB544TEgEWrC:IW:k5m<;$^+*Rf)s[k:]CF)POwR*Y0HPoSRwPOf63q-F)6crM/YY!WTYwp$-S'Ef7^EaqD(AlE0^p_n'URY921DL8ff%fP2Mb3GwWvc+/xO=]io.55sY+_'`1IUP#TM6iT2h-O<G$%3@f&=qAJ,sJDa&qVS=lG8+itt7(uT$0lu^iGidUn)uW6HoYBXW7LC0wpGo/PP&8Z@kl#XKhL=7b]M[_^^7cHmCH%u*p#>cP$lChp8J_($;XxnYMY]D:+3MW;^UV+18Hh9ARt@%8P7hK.BwZ6B4Av0u9^bulQAq4GG[-_0>H;jn.7K<F[uUU@0B)TVH@E$3E7OP/91=9#bYZvk<p,]HEOx+<Bv[BD8W:O$gQ54woIZ!;H4Y-<V=vor9EtZWd`*R61]@FJOsi`c>c$YAcpDU/ULI[(:j*)<J@a#NY(ir<XC=w=3@+FLdOj43UHhRwSCe>O_$QJ_1**=Hq4v=^F)h6V'te(bd`uYN3'3j5PD&4JW)r=H+lu1iXCe&A]6'sZ0a@/M=Wbp3T[+7Fn^Lr06r2_^<9OJ>U%5g5l2,f$$_D7$_eB5I[Kw>8N!Xa2gZt/us,1c1/h`7iO6KiLEKn@RU7T[T^ewu/YQ.(Y.tb#BEhth,j2mFGn$g:jb[*qHFF)0u:Ye!*B8xbBm.Hf3W$fx$&RiM1S$PnkT#EV(+V'v,^1G>Q/oMKmBaYu(T!*,^s8iH,^HUV:'^O5>@J(O0lKj^7)j5i-<6YGNF,RI9R[d8BYI<o;spR^b`d=b0(2*r1U6OJHoA`[hI3@@Za-OL)eZ1cB!0)pc!!!!!6SEh<!!!!#!!!(,,HmHo$S`IW74'.[!!!!!#:9G&!==+%$Vv7O6T8@l!!4G,!!!!!R0@d4q$>n_M:LnE*3naPIr<pq_eQd@"
    "<ccMAM^4D8n]fBi$Afs5]L*1<R=lCNJgR!VC@S76mmrqu/htt4Q&0o9P&bc@Ws:H'XJi@67pq8DgU_#1H19Q-=mHIRSDL'Jg6W*k'51KSOSL@n>H,l1]oZm@4]5:3pobR%J;raSAD^#wd/CKI5cn>Y3U)3:RJc/xrkqJ/n[Bu`3YRs7pocL(Bjx@hB^c!;sUQF+9ZU[2]f08P]tq_Fnc#mYDJ3rxb>]V!:Y%vFHC9A!V6A9Tsw1&Sa>_ot&q;4)-94Q;o&9QiIdtExA2qw*05,R&:6XPpA%hG@)8iPp4Etk`'42G`ESaHIXM8gIY$Oj:dn4-d(Yui)Jd2HZCVSJdP$Le>b*G^11Zg>wEidWC.Z4h#_c2!ff,//o;eNrPTYNG5,.(6ZN=Y+va*4elFU>Q;K9B<[mIZLZ^xflw;#h7L[$Z#&`]Ow`.BL]C>=#YmYB<>H/Qot5ZC;Hjn(N3Q3oTw&^3RJf&*PAWUDHNxjn4v+.!.&L4W8tt:wkH<W)n1u(8D@c5Pm4#[p3NLE=A9,9ggD[GL#wDn3Omk,s`(GeMgTBHFD6D(nIPfdv)-ucX+3YZ$D`OC$OxrkMaq=DXiKncG3$Xq38UOMnl^hiq>3j_c11df)j[Loc.pv^Cjq'.BDams[t]e9mxoh0n.SoPC+9lXM-CFs#J4v.*R!R2ZeSdEl]]/U;fp&nm!5=7HgbPfVX]*Bqi<GUuD_f^x-1&e5k4f:hqShOOi^#iZ#FTi.7vv3OaHBQx]#k@.1RPV8e7QUGZP<b[&0=/q1p.=;YL7.x7&OspBN#kakxrNx&;IM<t5nS_Fe,>!@dA2+pox)>(p1R*O1+TZ;3_TkiSm5vQ#.&8:bj2Inp%kSqf:3a+n#`i>r5%qXik@TqN1T#SwH2di.KUZ6Hv;8dM&HPxq&AEYbn3Bm[igTc@N1NAYoES*!*DWq_-mnv@2f2eq0FUhlxJGs$P,Ex!M8OWW%3;YX1pkXCM`aGL$l0GdF*(dR`f-Q;Q"
    "<9SsR]XGa6BZM%8dL,),4Xg9wRZ-TcM35ARTAHj:j,8AK=`.Zq3J&VXW)6%'Y,h$pY2(3/e0Osq<GGx<MZ4iK*3p!G%%2aJcqFA_Z33jo5;e=TkU`#gT%bCX`joHke/7,V@G<Nx>H1H:E99]RcQAXJQ$JmxRScMCBvZ65)$eCb[.vB^h6ASXMLNm=lclie$V;)7`##'[0lE(OWS+Eo*J(RMY]&IWCcpVa:[PL5@D*O-,,7l7)k^VgdlTbOEh>D#:ADYg)ia-mifJ]'_K8*l1AWh-M=F$LT=o*$sjTxRg4j$R%b%hK=#b8R+3>%+$WRG#b9ewV]Jd:D'hkUFVVggIhhXN'YrgA9os3qaELOo#)PW(Jrt^719U,Pi&qaJfM+m]PW28gq#v'W4Y^>G_'$MY4H.=kfQK[Y#91vOKb;:Do'&<6gJu35](qj`u=rMe;8JGJ`o+`++M!+9kiY<Ab@,OGie(#OK:Ng(pO_uUnU;!&C/5Lf.[2Ag(m[f4;^95ZERAEr*S6I:Mcag#`[<WVB<vbAgC<hnl4FHo#8K#9MpF6f+^*rm+)N6O6dR_7oZu&wi0&YfjJY!@SAxfx8Xu3vh=V^_$evng9Jd;g#k3DfEYUGJW[qx<hrhJ4qELt:)(qr@sj1D<o6ueZB2MAHWK)&:LjU6>ndPD-*g;fw$ntx#xGsEN;SCeBDIlYCCdn$^HZ1wL7Eb61c*QuYT426_)cqA7H'3K=rRG96Ve)E4b%)Iol3YfSF[g)]@OeaV;'%0^@/:Emq3=WMA488uhZUD4&T&4VYn^_3MYCh7RY_Ix0:09k(*28VHd.;AJhok7eZ[wtGC2+T&E4sgd8Qu(Ed>-bORZZ3pEZ(!'-`'P!-s,rq^g'utGnYBM>t'SAn++3>#vqW/Z.r@nhm9wo<m`4&S<u'r.o&`N_cMM$0R8FFLh5phUTi$d$^<YG9vjD8:j9;nHIh]G-'@Hw%[-^m5cn<!GPVNb@_EfUSxZfST3E@=YWxT!"
    "%rUs_M9]eL;t]F*s1s_dic_5$9o!tYMH%$L-Ze:gnH,L/&hb$@:[u/+TqO<qna1eF9@FG/4Jr23Rie@FE6`t'kL+O*t.N.64U-2(;Y5^/W7Y#KAH4CS/;&Tg4SN3mPa[MFEhk[k@J]4$sceEW0x*JX2;#tAEI4Q4V3^OS*`=1gb@*>!0l*YdTNKA]n$5,`8]Xmb66'0d(Z_$kELB*XCY.(m#bW$:1eq3K(xM5sJdEjB<h%;s.U(3c./c_to:U]ZHC0C6*;N,Nhw0@7^f]BfQMCoIH5FWm)jCZMTU((3ZsSL6q_+LCTKqK2D8,g<cl>F@*hq9IZ]H&#HfZ,IlJw&&=qX!N=W-^90F3=$Tg3:P(V=Z1TWjhh_One/<89G`@[;WAW1Iu1nIHJ,_b$YVqk!M]=!E#)]wh*]TBo[3YV@F%fV9YdCEGc0>Ju3./:25acX0$`Q[uL8ZqGX,=-LpEYTgU]aA0KLFdL^)<TPeK+O`i=$_AZf:$wQ2qa]0wFLxiGh;T9&d6Fnn^fxtgQ[/H/H'EB7TwHhd$I^l5g3CNPFHQ9cJu*jr.`A9.sdU&XXYt3aeZl+[A$pv^+0spxY&-Isep&Pv;-xu8Wi$/sY/N+r>ZCf:=tgDSeIiV^RMx*oUZg)0T,R@Z83p9#&a%ZUJu!*.VMK=XnIZ!8_^jsOp&t^xTR<KV=0h($>16`W<EN.tF9QCfK'd>4jpqu,^4B_k[p.erR=qC=@cA9%*N^c4T:mK!2(]f]Q^1:*H*@,&.H;n.%0:gn5os5=2<<7#JJYmE*pn_lcdIha<ELV:p+1b8BnQLaT8k6*hpdio7-rZAGQn28MAAb'+JT14$P;QL5vX0$&4#<wJtOu/)7p7&/W/h7^)-2%P2GVeEP%gF,+17IO'Gb2b(s,19Q>:STwuwK--D5gsSWk7UaobcdA7JVUH`L+AFOOWNrS^m0gm8S&7dV^ObY`W)ls.Wo(Rf#[kC<sr[N1jRNA`>&A%D14+jk`=ZDmt"
    "bqC!,P&K+2,Fmb;t'n=PVxG&xpcQ(iUV2vx=fc4!7jEKe`xhxM2#wE:MB8p[T2k.rmaPq-:ghpU2[3<oObXq-)LCLS_DLQOcC]^fSH7M4UK8KcRBLdJNUi`F]MaN'RXJfa]nW&vWUK)[%F1+n/^ZLd^FcuK@Qs0mXiR]xXoIGs/8<aX1#2YCNvYUDDoZe44r=pN5WG(b2M,%ZM=c0%B%F<N%Kdv@_TtUL;1-C;@PdkSS<Oq997:U)^Z.n9G)`8+ReelY@Gkvo]oH.G^N0I);s)dI*F9o2hU9tPd(dRkb@4)lOq9+mEd][OTooVNdErxY4oj=@&pKMMZ8!@D>+*W*j!lvEcTU:W'kQQNBxXhd,Jw$=9F(Ipb%7DFG3nkV]g%>3=jBW$s1cP6`s1m]HKN1LZCg->pB1.:3gtX`2(SMOf7c:f:66qM<n.J=d@-WD2@$fsP6jYZEIOX$kgmx,98fu1:_ER2r@+;4H#VAG0<w5`#b5,1f/)uaf8OSBK+;X@jPgMimRHvb2'$Z@;j1cc:=7'*-e'keRq7V*_`&d!EXm,a5MA$-Tst;>s8ej<ixG70]HYTAC3%sGW6Q&Jd(-8K^@7$</Qj<v2ds4;@.*N7hSg^.ixKSV;:n'gGb_C_-H(rbo!VKwb'0u;fv@iQP8(7b,j(.dIe15S^df/Q],AdmJ8IoxC$$6XWe-O>7OM_UFEZioJxb/5)h+rB.8+aE<Yw(VS*]^0^ga`If@(S&iJA/Xe5kAqH[[C:K(jVN)l6>B9Etkta<v.PT(H#FMl$[`*OY>`muC:c<=14,'Q.!XE3]!mFihpm*K9T`0k91E[w7;6RMx7-BvoUN35Khg0_8Dx12m1XRCU2jB#SX*m<=%h:((P)rf<)_OlxLdT%0%!U#,d;hqER=ofi_[Ju>-3l1,o$4rT^9f*<eMPlOA7U.X9]ERmY(=O,Wp8Td(oF6h9BU(hs8Uu<hmh=6HR-fOA/Ff+KjGiuoSiTs;xne=M%_g18g"
    ":v6x%Ix&I^At_bZ9#Z%%/eGQR&+q`U@X=dx/!<Q/Yj_Wr5d2,8:u]d:HG2aA,MMGG%*bla=XDd8s$.+L5<1BeS#2R,Tmuhi6uMdBOcL:,ZJ#<^WRgRVdv<AK8X]B;[0UKl=-w;j-$a(YDQA`w8O[+o1x<HEJXAX:+,e*;/3T%t0`[$I&Bs'QEB>TRp!HZ@hTEYQ59DbYIMp2]M0IaciWE5)sqIG;0lFQ-FTs'qTmxaq+g`X/>)fUnfH6(:q3Wk[Gw(p<(ZMK-i'XFO38^Dc=o/:GH88tLn'%.ZsA7:jCqY59),I+8YZfrAiSobk.!D$@1k9;'&Fm&=]<CT;)n^f7)]Vk*2==ln(@!E/:e2TPkN$nx$^Odse0^q,2-;m.U,,-fR*@/2DD+g78aqw)Eg&'*J<.1IVQ[7*sxJMka;(X^egi*SZ;BGti7YBY*'K&P^RhOTfU=FxO_8[aXIfiBhunrR9sMeN1[0%o7a@gnS>OW0$Hj[<cQ(+FPEirj@q)S3TZ<-&4^9Ir63-#mR2hS_K2GVoQL-P^dDmeJdgQFc'&9w)0)fW-WMbjw%[@Sd5i&U+'Nm&gHf+dHm+O(E>(Xn+4GQTpXrau2Ee>fhB9nG+sHc4r_vH_4d^&;&EnvHk@`h/:s7svt5vi+h[teNxM:=!%gB2cmrX.w37E5:wZ#jK2Lx]ufj6GI7/;8.i=X1W&e$'G/JJu4&k1_P=n&M]KVp:Kx04;qp*ekQ1o:luad6Y$Vb[BJ6P`#:`OmJ=Uj6@0W(IXo&4n'Bm2erGx@fEd#@Wq-d.jf5:.4j6%f-lOQEI>Yr/A'3S_Ew`fa#4vI<V1BpX4;..oCPov)A`6w_J=sJ;e*>:JQuE8=hBX<)GrQ]`&Iu9FH4PT_qi#ER)IFR$;%7$aBY>f1!`0_=!R$`@ApA'*0mU7b2xkr2!9]h]MrY2DRI^a/<,;Zg6M]X/s4]4>t=e2/7WUDi445:8L*kH[K*v:@GP@3TrL^cd6Xb)_wj8'"
    "1ip@'OSi#<B#^vTnGraof>Z-8s,UT;R@,6U:pR37t`8m]e0D^]f;T0(JRZfh:QxZS_cAC'dtsq%Fpo!,RN3D.A*(s1.oKZIe0Fc'GbSl_I4k)YWTF`fspepcViCJ'NhbRlM363X+M,pG#((cu4Era3:_&doX!jq-TXI_Zs9!)784ceA&9K-_bvZ6,-/iT&t.;i&j%&5F10*(kK%JGXXoQpWima4@1ghS<rY_ZiYPj%&.=#uqcp.Z94NNt:q2mb&P.4*uqWq!g]M=Ch0i$ELf9hqiHJ'oiSDY'T)iRd'<Z;!/g)TL2J8SwFUmXm6%F48*9W&)C;gX%YMvB@K*NG&1t(a)*_`jm]gQ,]xU=JCH'UB(4sx]AA<[QGtG+@7eCAZRL-d48I4k;&YaAV7W<-6`5Ys3q&mJIPQ$9tV#1u7/-h'kHJJk27p.=iliY$/[g^3U)P**ja=P!NYl,K!8(tD3$Gb=-.uZvq)eBq58GYdw^(Yc%6Z`$-BtRi9NCRGP3n,K#`Fl[JW585AM0qF34TS<I<@2vBqlbtN#:1a+2wrC.>8Yie-v*P.H69*MM2-uw4r'^H5OHPWa'.,0u3$3wPIb*U4K;Kd$JS+9%%@_$cPd'pZ:680Ak:@7c/HMBgn-[J;_#b44_j4V#%F*O*5<c/4./nIbUhb$h:gajSk2=*7uMak3ATv^ofd`u>s^Oa+FFH+Oq522qDUVAX78ml]Tc@^Gg(])$aCHKL1DP&LssT[sccB)'393Ch&P&ouuowV!`*D3@57..Ae0(:j;RnJuWlicdu/&-3N3TrrK$x1SR@@<T!oCB)#$;#WL6wRH*NI5Q[M=BkwFODr*m.[/1`k(Cc'4D)3V^Nsvirj9H_$+sP4rd2W.fJLX/r9*t,^dtq)H=!Qf7iD0N.].55.&>q';7(3<Xq3b:(8DN%ed*[LuEark4(Sghv>5W4]H'dhBf^$BNv/5,LWTDD(!620^xa8o;HQ4<FfNP/u*+#hZXN1Y`AI/"
    "sskcJP#+eYj1KR($JuL/6/<Uf:iF48F7;7=BpirJC7Y$/a5i^+%Ur5,EOsFh)63&h^PqLGjBk2=[01q(LnUf2kT,jv/.$Td7Jh[!;u<NoMS5T`hXtkP)9]_%b(PP<Ql8VxBR6CC@E@YZmg;vi`xdo'EZ3TBU;_c7)lviB_7>4#a<r7>Ql^nNCRE'ZTwKlej*xUs^YsLCoq,]8M]onUBAp%8sFi,=>qxcb<dV[VR[^U:ldb0Ot48`#2pavtG7fPBM:GsUUq&)JNwpX>8VsjnnfIK9X0_,8*lP)H%M66@5l].6fW&5NC%'3cSwtpcnA=:%f*%n>pknn-Gw$h7clKD7im:^,b&na/=*,0`UAA`H*5UvI>)KQQ3U$GFFGU=aRMI[mU:;^[=dV+M9-Cj!PadqK:34*,(:.ox%b*mpTHgv.QOOa*@A+kTli`DV),%>Da;:ea;tg/nB]l>u/^xCj4APZq8GZLWf;L8;ErM$SAD_>2/BHucfFQfoQ3;!&Wl,!iDrBw[o'uIpk1Dx`=C`PcM%pBg@BN4#/l5ZK`ttD=1gCj'O)oO2V5SKn]p9x17/OSedw6YHG[7at(W'v6s7`uJgE%(`g^bg/OMJRtCt=aTS!/vH=eP9-1&0h/C(^<Ai<!/H.7o/09VlpDDY($3E/uCjXm.c!Rrdx;83FOTr/hd%`Rr1c@(u:8JMLJ]c]hraYmR<;JjMp./;%nkj$CPDW6G4POWjEEW,mcH-A3l:iC;lfXWSc1pn)FKH'#b!gB:Q#E@,>N.@D=0OV!S/]@cll(mQXC9$)I*]/65.&Tt;P`,h._15ep1NUDxN;,:@2SW:I,<WB2Q=,ErqT%cP3.MqMSpR4vmM)BbEBlY`WsdVeca(2fq9l^6fR@u[0jNM!b^lEBpcE.@X[@oE/F&>0>-&TgEiJ@Qee2:^Df;.tiMIF'oWnP[U_w43fdvG=r0E@s#H>eDKmeuHi%ZqBF^'<UgZ]:SmK5L4u(Pwx*dgxaX2@7'A"
    "'BV^@:=nq8'9``+uNfOU5`sVAr2_u2L]@xC(R$Qpcx*0OdtcioZL,6(]x8R*oE,m#^W@VN4U$>2I@avTH-^h&o%R:Tn,M'd<'8r-Hoo7Z@q5V^j/Vaj$VMN44s'wp0[<`GM/`g^B!tWMda1W_bJ8qFG6(L%M3QS7)K__M/V)To]MI^lP)+XQJU=+Hp=kbn)cV;b<B/4(F822UXE@ElCX>'6)dn%f9eX)RRg1!c2)XPBU7F&:i:VUp4l-i8RYFuUEb+7J)Om]#YV&da5WRq8]rSheMhWZe%!iLGJ5Ir!b11K>:NCL!GwO;fmgSxTDnZSlW-Cm%Orn6ADoX99ZDc+P)N<[k^6VdE_)0x:Z1R0!A!HXDDD$0@_L5H!GTe_.M6YW`ptSc$(D<bdbY>pepn!V;`OO[NWi2/2rHhj_b8CF9YqlTWJugE.YJ$kp3n>ea^Vl.Y1B$AM:E#&kj/]Km]aPvv;*_&[(2*w2Ovu2Y-*_$AY+o.T:coLTQAHJFPSUZGS`sRo^Q+km7(YaEh#RqHCI,K8TWkKMhb%C_/5CF;RZ>!YTj2t]Xn!:AmL$i/c=c$AQ&'c4M39onBE(i39@lPuccs`8<q`PlM=8%Mnxl1u^O!vf];Po+;W+G'Th#SPZ'DTx#wR@X8Le[RZ&e#vM9pGRl,-p'>g+'*Y`.LLOa%;ihQpR)CZ(^Ir,7WI^JLJNP5%`7H18ON^=c1Ju+[4Ldg.KJgS,6%F,ovW@i8swsZ5FR`k*h1<pqYd:EZUa,b/YB3o3HL;'+5UQAX9::3dL7Tx@pti5':,9n++.g76!SRMw_uOLD;c#LMY!@Uq@s%;=B6EL*qH0B6o$nBCZuhN*UJ&o,AfM,@qK=*d5V/:l>&d`8CE:Mdc`MAOPJFP%3L%M^IPbAZI%Q1VTxOvU:lUqvVDnd'!p29[wu=TJ#/P-f_'XNml*9ho4I^Onf]:2&htM%7Pl=i7NX/fI1l1gjQ:o)+PC7H@;W-aor*4H/Qsf:!F$"
    "(]PV(Lv0^6jlLSUp-GZR_hv3'[jP8'M/CTv0tdGlChUvG81fkR03hoRGihDL<n,=/EHAMhXAhGCrQ5[/C(4+[l.b^e^fFk90dA[Spd:[KMhEQ6[.b4Msoq)d4So<G'^G7TO^S^%S`')L$BFm68B<<H<9<fw<@*V`):C)G)2G_/hhP,'=(>=TH&w:@C:0ChoBcxZ35-OHZLVaq:6*3=-!;_-r,p=FbWT;-Z3Y+;@Jwd7m@3w9mv!bYc@DFp;Ji1ZWOpTvQ2^B-dJjs&XO7%j2/s3qEe8jGDR%K(dDW8DdZLVfp:(^V:/cT:*2vI+dBb'J<EWTt'49t*E^To3Z*..^dLPO:3=xDWqC-<TJtIjoA#0T`$9*a81ZpMhGmGgE:arb4kk1JD)wlv>f4TYUFr./MCAmCcXjJan.b6v50'u:7%dqVcPM)KR)K[E>^XDrj5u=,'2.YjSU<dJ3g[l8TjTc:Tb8CGg0m;1hOSr2OAv5'YrWa0)4VbOdiMi_2Bu$-xn$Di)nJ9E<3:%kh37,b4Mdr`D-'/iHn3)/J[x`X=1[&M2KHQvI)1'XqsM3#,>W2g6gcrkeTn/$;mflGFn9MQ676WUq2Z5PmCa+9l)n%Md)c/#Lc^&v@rNs[XV)[Wb.<AFM7v[/Z]>D9nTT0:1JtWdOio`rhn4AgT/5,IkOHS+h^@bS)S@3T()qnJh+SMam/`!<[@.Ip`hXkbk)8j(n8P4;p;,EP8P*B9)B;W&rhqDvq;(R!C_$mAhRt-!:S]@p..YxG@<U!NL^dH@CHX.^hTW`0gShJPl8g*&vqlTZrOEfb,VrKT%0$BkLn0S,eEJ[6C2p1cMjjc4.ShqPY^:2e51gf'7Bq:J;.f/[o-V3W:a0m3x<7GwRC2I_.S^:EQ^3PY%`'bgFh_/h(K(#_Vm..o43aQ)i.8a+3_Ec0JS'G24CWPaO=1(AtXJQw'=nf*37;da,X.9i.3PQn5dtL(%O-GMm8Kl%5Du'&,T%jV+:&Fg7"
    "RX)[VM!<tTo`_B!iCO7V81ii&op`PC]<ZZ+f[P+m#=l6A_fl^7[;W]eTR7J3V7,g/J/qx#4n=vF&D<KdJYB+/kJFF<XQlN)dxZ%]:v'VpRXS:D/>S3wt-jVna$W[U[>UtoJ58u0Z*wWKmY(!B/I9+W;=N_MHJw;a)ma2'd62rY^ag<xp9D@)N&^CAWP@b/)V3UcDlt:]FpCI=ObX+p-`vW+$3>8jbO5pf1$Bf9eQH'@+j5cG%#_e3d`5Z;Z@Oo$Wl4w,/CZ3S^X2o2dZ4;3D/:-)C!-#bOmn<]j#O)i4]5f*_4`7.EKs<F,I7hlcpCNdg@5g'd>6l8Uu`eKkK:H#nVnP`;*KA/GS.$OME7<I'7,YO3hhiob]A=Mr%)GHM2uk7/t5dfSL@^x^Q@AmYQiT0Ldo>al-o;nY+G8w;2w]%GD.S<UE66)BunONe3Ti14=s;JZ$X*/K(>N!+eoC+3QiV/c[Mt`f9w0lEooYhCqunkn^)<+77(NS<FM.QQf88O,,-_!b/M8bb=*oCF*sbn>warN@_tfo`.+)']0]p9'_9*^KrZ0gS$qh5`'N$x_Rr_mha<uWJx^Hpk6gbI8`iWRceEMN1$g'/H1G=w;mYj6JS$n=4Xd[Kf;O19M=3pMi7]v.$d:<45Xvi&/t07dOon[=TvW*AsN7Mk8hcgEpVk:sEE_*Hp%jSq$9*OeY@Ew/ofJ*0Rx@YS=ewY4dZ$X:[2^9!j!1=OR$`rm(Mfr0YH17,3=aMO;uQel<p>.M*P7If.aUWH`'i=M0wX+17@c;W,HVJl8XAh)b8+Dnqks(wA%=EHVTs+/o<kJj0NZwT(2.wYMANtGip=:;hjxe5hwvg]oU^>)A1sF>XWVY5$%[UX3TLrc1hlsoZ4pg9U3=2O(tMCAfO0nRZl_OII$%<)/)a4Js9EXCBhf>+pDx2e<pmdF>D(4:E+g]D3=PdiGOF-l5Qk>%.D-27^'@ab/1mgO'3O<^Ja)hFkR+ZwI2*&<f4c=e"
    ":wm(LC,m(X<L]n.93$[cdhlW&qkw+HM<o`NAD]';4bf5;QZ9wXR1='4MY2vIB%Q^.$Ip)$4sIZIGb1CKK<O!viOd4=*5-.bgL#fmEV17jRcCM&WmGUFo0nTA6r$tLO+3d3BNo6wDTETTkRRrWXQ%)4nKtk6PMtDED[C0s3Y'lma*->!Zx6G]RfXl^f)a+%cxrLE^ab`*e@qr*HG@<**3xg'IB.8c3OlLg:YfBsC%Kedn)=/p_82)lZg@Y-Q^[f$E2w(>)m*pat(*(,<)=]:PnLU(H1ttaiq@K<(uAS0gH^752h,DLeQ&<P+Pax%*-oGv]/8xY:JjnaHfhl.j35-[3`8Rf3VCrr''kUK7jA]]klib2nO2u2^djX5S.E18Wl9f'CoSx5@Nq,=a>r=8&IFZDj^Ea(iR2uH.wi%w/LVGoEeh#_<evmeloe)Yj+Y]B8=FZB>3vKaE-3YvU;b.qmtd2]W(OT<[XA6,U!,oKVWANn#uGN91gNKp&S_^*P-WMlm,@Tlsx&=v_L]x2'`t%4U+Y!NVs',#$I65:^HhUg12PKQ0!8,7kJJ'd49q<-^4f`+Z@sVgMB&4MADcgRt<h;D9D5kMZAhA$:+p+#Um^d&i^Q(s]0t`koF[PY7AIGUn&eTHcqIgEB:=e6fWDEUE^5#FB[:^uhSAWnd]/qT2>G/v8^6dcWk$@5$4Eh=`&Ka_[$SF[@'k[EU'AnwsbKb-4q:vIQ$>F;EB9ZeAB37A)23t44gB+IgD1;t<0vIKDP5TntYOa;hJJwl%K9KxMDf%dj9p!e^lj%E1%-6bQ^vbmRifHAGM(Ak%#^[p@t1-dgEV31Wb)uMTXV6at5uDkYe'*agd@HgP['rRioO)(iD12'+I5$Cq^8P,Oi;GghVx*,^^v8.:$rsd0RaRi@Qr=c/nFG*3Z+lF5ua'('QxXhYbAaLla>F4_@Jrwg^735Q_,0mDe069=dpaM#p<D#>`_a[^rOTTES.-6Rw`S=^exi(-v$>l"
    "GDxWWF4OtT-Bgr<Yj`dV9WgEN]UfAZJ(@Z-BAfRc3v!xF=U2lZ'5TE4]8_%pmc8]A(t8rS]4<&g1O3PtTRg!*klxXP>0DHgi)aBw'bc'=S$L<eA)3@Bc[+>w^c-9,Ig8xhZp8lk@]5=XZ(ES9_LQ/6o;MYtK<WvVDZK76$Ol[o./NmYFqaMCU=39-B<AD+T&X$D`&PpC/`.l$RX-0bSB(6d3R%q.8EQLTf8rWV2M)v+mKGMj_bNM65jso&Gmf8OCr(L2=H$9SO!1/F_vH>X&m(vRU`Z3(gqL)X)GofifO%8.%K[,TEsnM9kpA4A4B0L19J`lAg)QcMCHB-JhX+Kk$m#H479gU91@a==TnAdkU;a9f)GJ2H2(m/vNrqftQ[$47+G5Ha4rRYj.MqrE<H`gnMYptXh><KsT^gQU=PAvtPFgbkMRqiQ*I=pm9GZ0u73Qwr%UGkVC/O+GD<FZlD'_4c],0US&E2g3*wAt>9w)er*=[fFb[Va^<sPBN>w)]j=k(pQS@FM2/I;HYf8/o8B`g@r*Lm-ijNQ3W:<k(%Ya2maOv8[6AAHSC)8i:b5lS@ts:!LIGo[o'k->t/oL/S.XO>=1%!QhcC]Oi.)f05oNO4/fcb(=T_R<E*J[aXLB<LMQ$'hkp7@#wP%sZO+R`5qCWgbB;nHU4D4])tIP*a9IJ2>%,*-+deiPQJg^GB:bS8]>o]`K%mB;Q0iD(%,]a&gqY/U9rlMb3k>@f_>9mpZSO]':uw^aRFRM300_@!30ecFWW!cmkjnp_uUuR@4FtU!47>4remx_akQF(%=+QMBTPcZEVbg^W@@a62m@aG)_gJK.m6df@A7:tQ2o,coT081](aNWrEWXh[B46)]F0Kn29Q'r@0C1U<[73lJ(vV$l3P.`_!s7<GFZ(TY$L]T>uva3X!.dbA:9GXsRjGJQgHg(jvcisp-GucmZj#214'[`31t*V<xhStL(iqb>]c7r@U=$C6I2P-G+s*DWte8]-[mi"
    "gaah>Ud^sT'TrcMo(-Bk8hjh*h3@sLM:3k`+6!o<sZogUZu)bO&FGYhM]GBpp:x9IikhJHhMnt`[^018JjGMOP-iMI$_D5FcQ:%Bf+hn&5QJ)ah@p8s56Iki;dXp#g6Fp#Yidx`DSP_xi,d/nZZ@4Foqxj2WZF'IlfOO)%#(7!`&]5igcFeJH#iqfB%,FI*R*8sbC%g<)$GY(<i0YTik888.YuRF<@*'[^b:-@J`-<,CWF]bo`eTo38tH`g)SsDH8.b$<4_0l)c.wogG/Y+;tnxHR`#3c*/[L:iP+tCgr<fQ8Gq:d7_u2O@^oK)^;3j2]/PCpH$JK_C<lH(]FjN2m!M1A>]+,3q4'a<MW@)uZ)l<4cAMbt[u8b^[eo`pZ11qG&WB>b.a0@s5W81M]*[8iES$bOdbOZ69.mWJX=Cw+<Q[YERKLh_T!$[q.i:9Kb10b)&(Lb/EbU*Y@_n(Esits#YXKjCGP+VB@AR-VV=2pZmY:ZC`gkx@H[3mXPWR8U+KTNhTIeFkdZ@eC]8Z5qK,$xl)0sL]J5.:F8QOFb2T_W/JUgeWSCWmCrsXD$`x>]>H12<^E7-BiSAAt0is]^p/cYVJ]J[:ZC%''OTYTqhIB!tdlX9aodwaECF)CAu,ctPdeA2Lm2,Jb-gG*SbZT+>J@^E<VY7hf_61(EG;;Kg1@mi&ght4C-sc=JjW4E!Np^]u'Z!wL'*4%50=bq&+f'&]Z<FM-g<b@c7(UT50)0r@)Df+&^&aKApLL,w/USuJk^_S!J9.h7v<d0oFM6HA(++%r19#YcM=@QKvd]9WfOi6qXkJE>E$s[)%dvd6H<5bG.Eb>*_WR.um97OdM2AMT(QkIxbH1ce#A*uuUtafoQZxDg*H1^`s<I'<!>In9Asiu7+9qbU-R1-aqJn,;6X2_4cE@GarYHp1ZP'L0;TOLD(U:5)mj>Vm`@2c,ahOKHU^H*-pCWP)D7nw*(cSB-/1$$@.R;0'//=T0JMQ1@7Z@dN6"
    "''Rmr@U#Zep9O:YrQP(l5p;j'qD$9QF32I<<3!1-.!R`b9P0*WG(=DWMHw=pA&Y_V)Wprk7L-8Lr!r*VH;F+DSwn+k.b]dR5d@hA;JqMHJgt%MB!gwsnq&]L7OHc%G`n1(EBDp@/(k/4i.$LP;0s3)p`ipMEs-=,k.DPRhis%Z9bT`UiO,4QHBl$r@CT&lmD.el1go;.[YD>X<wTMk-[P*<nV!k`e2Ixt9Ba&G@$Td;,fAsx=s-WscHgU9G&t`5@j6;_&W+jF@&<r6T6UXpej#7JHT8PfXgj13nrg(&Yl6-T)ga1T7jWr`FihdnD,heI_LPh]Ock;n:3qF#XmTrm.8,YD4SRo^J7IghK(A5F=hKWvmS*:16w;+m<pQAjU%R!].$G48%)[RT2#MJVT*4Q3R`emGiU[b`'x2&X3.,!g&8ZHPJjVCH@aaeA>a&]F^J<Gu=2<HxE3<79)Uk5949(mF_tmK3PpAHQWS=,0iXsWLOB-qrX,,vT:<bH@HJ9J'Y1<)sY41^`0M@sO0oCKDRTrn>iQLOn=xK#C2hSJ=R!UmjK%$VMBX]G7.7&Qedx-cLG6k'!JR=8am*m]Mcd6`i<[gF!1ZC2AE&0,3UqwZ67wtpF_JxFnZx/X48,+NfDpp%Ti4H47.'jMaZ1M/cOefhKm+X1..>+`-_jLD/fe[vDGx)dU=*uR->Sx&<_eT*$E.Kt$EE/7rV8KX:s]-9uep;//&S./MJ6rbjPhC*mdFgWucQ`C,&7g@KM7#PB=kpv7rm#X979ip<G`4aNB9eR+>I1X_n]m,10n3Qb&ps!LH8WT>DQ$)<n^KdH4`=^s(/Y5<<sFHi=d5t9HnsS2/5Q;q'()%sRD+wsT%5eb)@!UHW*-9;Ng<mfEPK&$.*H#)h[J/;[vw/AQ1S]xTR3@mm)p(wrmZM[5nWP_h'DocMV>ThX42,6_AN[]2;Z!8G4[>1<EwKh-cBgPiUmX]*'D@mH@D/$@D35'h9%hW>nhUwd`@1r"
    "'mDwRRj7^PF/mSmsTHt+a#7t`q_P7hOsMN(S]VTK=$q*_/S'<ef-k4'H;F,PmfldvTJV7#^f_Y2Orj0(@G]UNn'gfD=qk^L9lR;JQ=#SDEdb1B<J-4h$9)62a%'BB:YDGdK/:N:0Z'sa)*a@;2'1^D:h$fYMS6$C-`69.g^]8+dvm1h*JQC;R*or6>FR(#s[(_P5W>x>(LhktZT_u_TZ/`X9cQWu9R&dFZC/qXOj/k9Yh7@;n]YU^4=sZT'`ZR)@.e=@'gooV_)[TM-15O9/Tm4qEv07uEldH0CLhZ9j-PJ0=+k(vF#1GOVPq_;#[$W0cpq-&<TMVgH_Z/DSB)IAc[Pa!)8)R@eIe`H<v)gG+gh_rd=o'[ZoYiK1Mkq&T`dCLk574p)q6V-1k&sUodf[ZRg_R!)QV/u#wQiZ4>#6SEg-h*F#dTiRZ4]tN=AfD^8QCkEOOMEU=]x#@F*A1cUT$a4XX1:Y_L5^Me.$p;nY]&SN/X9^1Kac0B%$PC=#dt=iH5DtE9$;7'%nU2uD#3J]Fae)Qebis8Aq4[%$O0^*WdhRg+j#h9;9No7c$3bO1&IhAY*HH#1hN]Gus[4*@Jn81i<xr$7r%TqO;IT#T=:=c>t%5r!iT%'R2=Rfp[:Tt-0W$VLC[5_OG3eWNV7UR35*,,rGVX^ekp1*%SL0DvYRWIj9@)Ueh5>SfKkgTrs=fHuE[JrV:Yj6HKg$Wu^d=qSRVq%QOcP;5J]Yk+rinr>6W4tg%Kpb&c3Gx*+on[Yrx)ixC$1(T&ER=L%hOM7IrZEMV%Y^=]Y<B*D#0B+>Y<&MhN-$s+eiBZS7ZmscjGEU&tU``2rVuglId<11leu<-&&7=]XK,-sBj3-+E.gAHN4ZWsk0k];]JUBe>B$NB=)A_FJe$pR]gRR*JEYqgU/;0/[cO.lT3%^Xf0bTdDM&8.+TZ;6[WicoT6i`Ao<`Z%ER.+,>BA`(f$nOkU665-mg8s[.J``N%ip3#MCc&8+4oY/h"
    "E7hMD@Ph6o>I'3'n+EAh<&w#9fG3MDLa-`)jMW^F.#XJQW+jjbg*g*;8D_`k-IbPeDJu7%1g[UE<Tvg,RfaYO-J^n53n,XA_LA4n'ajpJ@.[YhSx]%AnH.3[b84g91j2B6R@#8ZE#!LQcdZWe0jdtJ(Nt9fU9fB/C3L.h$^+YR`/#qbQN=cq7e)6eA(QugdE&t$e0R:bZ!87`PF.buBusxrnHgh(8@Fanr.%`dGW]5b.*4+1/f478<YrV8:='23UOBkc'Qcox55iEtZb%#7^Tts;BnIHYCx5ibTs)MjZQk!#H2vXN<hd+rX1.l34:A$PW!uO-mi7pDH9/YYXRYc]@%JZ*@t*&FYD.xRRQ-u_n+%17)[PlVeq`'^p67gJRX>!p*jmG_=l(nW2A[1F'Oe5CRqxA5A_<1%nV6C_b(q8xHCEq*Tr/r9ZG=vLmad7k[sNYJ;fBPJHf!8:<2&Nl-B@U#6&Tigf9f+a`!>XYS=[pjRmGMN]WBVvpbN8pWm(,GB9'VB7v5TB<XDrgZ3ZnmGLt]tCm_2IsxKV,;(^L@r@t-DX*$3Gk/9%2j@nAi<=7[af;^pZA<Pi*R(`qGjNAbx0M!Ih0m:He^$tdG-B^dbs[(s'co*,o%UnjjS12%JZG1J2s205s)AV#A/9jJ,OLm5YUUQC.dE:!9E,9&_(>R@W=1$BA-&`.<.cv3L[pJwe'miZT@_wgHBu&0VjMqBv[/=RV11_WRMY^1bjQZ/vcFi2p^hJi0:PoaZJq=9ED9#[p%=P/J:sZYop)OWsMV%4'iWV*qt/+xx9_$QsPB#tfS'YOs;j.uM43+C_a6)j8I$AndBuQ&'+I_<ATe>c_;-_6G[vD8&P;I/Rm*X/Y+1_ii:jl-@Z@TE'Iu4@FnC7/'$`7=`_Z5^v0Tj!!C=!p1).=,0%@#m,a1$73g)TT8MS'Zl+Nt*O8&a5e0iA,6R#IG6OoVdVj9vbS(m[:(.4cH,29w]:RD1(XkOa[ds[N6IgKxC-"
    "r06j>MYtm3lI=X-dQoKBhK1rUOGOBtU=)]ZkhZge(VL@r4lxhuR@:02RcH=!WQ1>&S7apb9_$8bPC`=*<eH(Gjm0:6*unxm^[[xW[K.[7ej=)#EQ%WJe9QoR`vdOeZ_I4pGbv(Q&_6'iitbMI9_'*n3G(5QUDU[RkiC4Jhjf'cf(M4*oreN8U$utD,`O:54+iOS4:<(4%dUI1RUT;[jKv#pNcYC;d[pZwOTGlMOae,L.B9O2nIHHo^fCN20F`&3ZJb$#QCj37(fZo,^J9oJ1j]&PX;C1)E1QVh9N&Hk3Vbe2OF[VHK9gxf*4X7AY+ITlfsxs)[N<-IC^#4vZk0@pWpT,,_hYpohO78@P&Fvd,drM_43Lbp7N))o/RD<@em_AnA;7`vY$Et;Zco'(:#@h3W6oenUQ73hI-_x*9^gYN1wr'MC%Y4AX3V>T8q_NG66']T:%pn2H#L`M+hbokrXU+8=U=jW[xWTkM3>3wiOlH./xi/AV&:Z;[Yb2lTXj%dj0E[W$OlX13%c*n<WSqbA';TF>I01Fo(AWV;=D$*q`cPtEsS.^X4Fe1o!10=75Hj.<eA+nEb9ifo':dMT%<EWZVlArR=*AD:OgJi>MHwRJF@#qa*C<XFdGMa<lBrJU##ERnO2w$^1PJrp*8M,GtXt*BD4@8i:l'/]14Q*R/dBdMaWOVl2'!6^C'&%f4KxW9`&=4OYt]1f)tFXT_]D0cmO8r=Fj5QR<@]ZS*'7Go*8OM9Jpn7G6NlkM9U3b-x)`s.EKo]9b,bJqPnr4YF]Z;mF1dUnO0w_Y@7C!;X(*/UR]f7hovNbi'WUR4d;H2$1N*5S@'3`CQS$m)s13[_g@SXOV4dmM_&]QmGd`nD;!F]6xtcd%hA9+Bn:78Xmp=G4UUUs7'Eto0C;0qR<$.9,*IlPn',uh_`4SE'6(q`U/=dKBt;h8#iIiacAv@N&prL7PWQQgk1u>n)NP,U7J1t79lD4(OBKb-pX@Ts$OGE#2%(]U"
    "e/er+M6Q7r.](LQ4,qL68=K8!q^1ALEe!='AvI;khhkUR9SF%M^9L>3U$iK(GFqRBndpaw^An7:Pn'b5OoZumYIO*iXg+/OghDfgQ2HB[E(kKDk,EK-TQNS+j*0ZqZPE=VRm;Mx.A=-#3Y:@BU[n3M(NHjXBgWUelfD&B(g:v3TI*R*9kp@NMb4,0A@IWlhjS2^crU8YGT@*+HmOnsl/<DAoc-Qo^1NFWFHO&(EeYU+)I3wxY@`h13JQ8%qOUG19g^A8oxY^d-sfh/Y=V@>1kHfGh+DT4m$gi<)rOJ#1dC[>1[e(SBAMT&Wenx_d60n_<X6=beY8Z)Ep<DAUsX(M^kQMkR#7Q@'_9,CJ]3V$gX6o9/X4cwer$FW%vObZQsdo01.c.hn3b3[7!=D:G6J8O<s/(Kilk<%i_Cp;]MjNp]9qq`C+fo*V6-.%)^#fG-c$.;;LLHhLgVSOn'nD9jTu@`a>d:N<Vg'=K.Pv6UVP><91>o(8e)pY&RpjTBuLq]1sSabj$/hS9XxCu(22k/R8@7>DYV[(9@Cl$8HcV1[X-SYOEnQ$Y,$*))w43[]*AuB0PH)jH>HN4Xst_,irWkf/e_:8R<c3BM=gv.Bv_qToLU/G:ncAqqm3JCJnZDL=o50ni&w498I)asq6]thW^E<.R,0<dS6HDh8QgCWq^b`/K/MCeh6a5aj#=Y%dx+W$r$;G=@c7@KY13%C#MT/&c@3it:[W;s2EjiPV8!Zmi`&9n@2>25or,&%UH:@,*PxmZ^<97rYcU0+]c45;C6)U,dL3Z#INc/)3;jM5;]bveH+-C;h](%O>o-AaaA#.HoqSRLZ_)gwSC`WXdZY3dfIarCOq_xIZ1jk[AdPGw(t<:827mL'^S,X&C$u0Pld[VZnC&X*3E:6_PC=GNM=*ke.w@&rrf0mSb+w33O,/.iGiY+/e`P=Z>#ft#7!3]4P)pqn:308hkoH)__od>P[qs__C'h:'J<lRmg[!2bo!BV]2mKu^"
    "]TwGDeb_2`AZ9dIootEo`&]U:p4b#1H_V>Cl/FO7c[R,!gOIlP:A.Z7MV4#s<Qf#E/JSe8<%aJTQ1/WhKDn4@<MRl%$g9<L_cD-kgSPjCRfotoX1_Bs.b6m1j0Zh6%u5>g^$49ap^He<)8Sm3a&_>O1#OmhBDKMP,eRh2XKFq&aA,Sb2HjJn7qW^6+iSqr#!R#sc5,]a<-uU):o8:gBvg[u%#qaN4Eb^in.>^>H&n/%.!Y;M_[-+#`($o1Ri:R-Gx*fplixBT#Y<H'4EwV0P&WJ&TUjNBBAh'cY,tW%/L]hiq2HCbP3nQp=j-,!`&EL03)-6C<r]hTOVqVcT%+EbJDdAwjA8E:eu,ZNa!>KJ+f-x)5Yi9,a(N4=F6x<;P0MHB)6vq->hif;XYD0,pbU-H@1rb(U>E2n$C9vS:$pUnNfIa3ZMLl)n]]A>Sve9=74o-2FeY_WWeM^Mjn/8N=k6F^Vxx0c1'$MYM,k0HT[/w*8%lS<_n*#4^d,VF:/M*h.C-3A97(vi_tXXV=58bI@8G3hCZ`jCIIT+383n(2qx8;UML71U@)$kFd`>=S6+wL4'7;e=CRa3@B!nj4%>i7`7L-v`1xlroJc`=a@fe:Dh]ckKf4Mx#Mh[N6H<FU>CX:IBnO2G,_cM`*gFh,PM!PO.,GKc@j+EIha>_p&E<*KXEIPL6(9/mJT2bqLb:.Hsq$7YNE!c;1-)sV8)UfT86;:Vgq2ClkJd5vOjjv@Y3Ro+;fHVc[1j>f1R`5*,hvU(J.ZXiBgaVxT;eh7mTNJKdVT4amCLONk^87;]f)Yh@7H9cnX/.g:YGe(/d^KO1egChgJ]32C<P%>C$kR=g8G7VYr#!xNW6t>l<P&bL8nMwV1xp^O1[NX`RG8P@SAwI_*h$OddoI#<hPNpOC,'>>A@4MR$4Cf52>ke>14SK7JkMKU'x5^1oZYF&^awjk]sma*TuW]-=JMwCDQe9sa)ffuPn0q5S$'nrknK35IANd4YS'8M"
    "H&&v^=ScU_j3TUJ=jUMD^JA,A<9x,l4TO!plbfvC^WddQbZmT`QPK<FZ)r*`>I3ksdF.]X[qaLm:N1xRH'R7ln_<_JnqpbaB[lp![0_OPH4pNl)mc9JiH4vD4Lfd_EsJTnR__Hs)oF+OYda@%=>*pLZihISGsS7mYjTrc_[+IS6RA5D[E`h:Rf=6A1r%t*>B4^j^3O]h`vSAcZ$hcQC3[5gT&#d6$Aw`cYCpsYFTJFn7+=+,MQ[S]*RNZ/`l=uR:hpQgF>QTBmxXn&Xkg-ZcOc-c0mHhKZik9jJgrEDQuB45>03NocMg1Z[Kx7MU1o,@jtwPdN+E):=n*WwRw^!7P>QEgSv9x:SS1PjloK/4&HX)LJq2[f=CXuodFU^j3TQj;-'!P-!!!!!";


inline std::vector<uint8_t> decode_weights(const char* encoded) {
    static constexpr char alphabet[] = "!#$%&'()*+,-./0123456789:;<=>@ABCDEFGHIJKLMNOPQRSTUVWXYZ[]^_`abcdefghijklmnopqrstuvwx";
    unsigned digits[128]{};
    for (unsigned i = 0; i < 85; ++i) digits[static_cast<unsigned char>(alphabet[i])] = i;
    std::vector<uint8_t> raw;
    for (size_t i = 0, n = std::strlen(encoded); i + 4 < n; i += 5) {
        uint32_t group = 0;
        for (size_t j = 0; j < 5; ++j) group = group * 85 + digits[static_cast<unsigned char>(encoded[i + j])];
        for (int j = 24; j >= 0; j -= 8) raw.push_back(uint8_t(group >> j));
    }
    return raw;
}

inline float gelu(float x) {
    return 0.5f * x * (1.0f + std::tanh(0.7978845608f * (x + 0.044715f * x * x * x)));
}

inline float sigmoid_f(float x) {
    if (x < -15.0f) x = -15.0f;
    if (x > 15.0f) x = 15.0f;
    return 1.0f / (1.0f + std::exp(-x));
}

inline float softplus_f(float x) {
    return std::log1p(std::exp(-std::fabs(x))) + (x > 0.0f ? x : 0.0f);
}

inline void layernorm(const float* __restrict in, const float* __restrict g,
                      const float* __restrict b, float* __restrict out, int n) {
    float mu = 0.0f;
    for (int i = 0; i < n; ++i) mu += in[i];
    mu /= float(n);
    float var = 0.0f;
    for (int i = 0; i < n; ++i) { float d = in[i] - mu; var += d * d; }
    float inv = 1.0f / std::sqrt(var / float(n) + 1e-5f);
    for (int i = 0; i < n; ++i) out[i] = (in[i] - mu) * inv * g[i] + b[i];
}

inline void linear(const float* __restrict in, const float* __restrict W,
                   const float* __restrict b, float* __restrict out, int in_d, int out_d) {
    for (int j = 0; j < out_d; ++j) out[j] = b[j];
    for (int i = 0; i < in_d; ++i) {
        const float xi = in[i];
        const float* __restrict Wi = W + i * out_d;
        for (int j = 0; j < out_d; ++j) out[j] += xi * Wi[j];
    }
}

// Same intercept-time estimate as the trainer, using the two official trajectory samples.
inline float estimate_tti(const soccer::PlayerView& p, long long bx, long long by,
                          const soccer::BallPt& b10, const soccer::BallPt& b25) {
    double d0 = std::hypot(double(bx - p.x), double(by - p.y));
    double d10 = std::hypot(double(b10.x - p.x), double(b10.y - p.y));
    double d25 = std::hypot(double(b25.x - p.x), double(b25.y - p.y));
    double tti = d0 <= 500.0 ? 0.0 : std::clamp((d0 - 450.0) / 340.0, 1.0, 40.0);
    if (d10 <= 3800.0) tti = std::min(tti, 10.0);
    if (d25 <= 8800.0) tti = std::min(tti, 25.0);
    return float(tti);
}

// Check if opponent blocks straight line from (bx, by) to (tx, ty)
inline float shot_blocked(long long bx, long long by, double tx, double ty,
                          const soccer::PlayerView& o0, const soccer::PlayerView& o1) {
    double vx = tx - double(bx), vy = ty - double(by);
    double len2 = vx * vx + vy * vy + 1e-6;
    auto blk = [&](const soccer::PlayerView& o) -> float {
        double wx = double(o.x - bx), wy = double(o.y - by);
        double t = (wx * vx + wy * vy) / len2;
        if (t <= 0.0 || t >= 1.0) return 0.0f;
        double px = double(bx) + t * vx - double(o.x);
        double py = double(by) + t * vy - double(o.y);
        double dist = std::hypot(px, py);
        return dist < 520.0 ? float(1.0 - dist / 520.0) : 0.0f;
    };
    return std::max(blk(o0), blk(o1));
}

// 64-dim tactical feature extractor (48 official nnfeat + 16 geometric/TTI/MSG features)
inline void extract_ultra_features(const soccer::Config& cfg, const soccer::Obs& o,
                                   float f[F_DIM], std::vector<soccer::BallPt>& tr) {
    auto X = [](long long x) { return float((x - 6000) / 6000.0); };
    auto Y = [](long long y) { return float((y - 4000) / 4000.0); };
    int k = 0;
    for (int i = 0; i < 4; ++i) {
        const auto& p = o.pl[i];
        f[k++] = X(p.x); f[k++] = Y(p.y);
        f[k++] = float(p.vx / 400.0); f[k++] = float(p.vy / 400.0);
        f[k++] = float(p.cd / 5.0);
    }
    f[k++] = X(o.bx); f[k++] = Y(o.by);
    f[k++] = float(o.bvx / 800.0); f[k++] = float(o.bvy / 800.0);
    for (int i = 0; i < 4; ++i) {
        const auto& p = o.pl[i];
        const double dx = double(o.bx - p.x), dy = double(o.by - p.y);
        const double d = std::sqrt(dx * dx + dy * dy);
        f[k++] = float(dx / 6000.0); f[k++] = float(dy / 6000.0);
        f[k++] = float(d / 6000.0);
        f[k++] = (d <= double(cfg.kick_reach) && p.cd == 0) ? 1.f : 0.f;
    }
    int pred_goal = soccer::predict_ball(cfg, o.bx, o.by, o.bvx, o.bvy, 25, tr);
    const int n = int(tr.size());
    const soccer::BallPt b10 = n == 0 ? soccer::BallPt{o.bx, o.by, 0, 0} : tr[std::min(n, 10) - 1];
    const soccer::BallPt b25 = n == 0 ? soccer::BallPt{o.bx, o.by, 0, 0} : tr[std::min(n, 25) - 1];
    f[k++] = X(b10.x); f[k++] = Y(b10.y);
    f[k++] = X(b25.x); f[k++] = Y(b25.y);
    f[k++] = o.idx == 0 ? 1.f : 0.f;
    f[k++] = o.idx == 1 ? 1.f : 0.f;
    long long sd = std::max(-5LL, std::min(5LL, o.my_score - o.opp_score));
    f[k++] = float(sd / 5.0);
    f[k++] = float(o.left / 1200.0);

    // Extra 16 tactical features (indices 48..63)
    float tti[4];
    for (int i = 0; i < 4; ++i) tti[i] = estimate_tti(o.pl[i], o.bx, o.by, b10, b25);
    for (int i = 0; i < 4; ++i) f[k++] = tti[i] / 40.0f;
    float opp_min_tti = std::min(tti[2], tti[3]);
    f[k++] = (opp_min_tti - tti[0]) / 40.0f;
    f[k++] = (tti[0] < tti[1] || (tti[0] == tti[1] && o.idx == 0)) ? 1.0f : -1.0f;
    f[k++] = float(pred_goal);
    f[k++] = shot_blocked(o.bx, o.by, 12000.0, 3200.0, o.pl[2], o.pl[3]);
    f[k++] = shot_blocked(o.bx, o.by, 12000.0, 4000.0, o.pl[2], o.pl[3]);
    f[k++] = shot_blocked(o.bx, o.by, 12000.0, 4800.0, o.pl[2], o.pl[3]);
    f[k++] = float(12000 - o.bx) / 12000.0f;
    f[k++] = float(std::abs(o.by - 4000)) / 4000.0f;
    // Decoded teammate 1-byte MSG: bit7=claiming_ball, bit6=can_kick, bit5..3=secX(0..7), bit2..0=secY(0..7)
    long long m = o.mate_msg & 255;
    f[k++] = ((m >> 7) & 1) ? 1.0f : -1.0f;
    f[k++] = ((m >> 6) & 1) ? 1.0f : 0.0f;
    f[k++] = float(2 * ((m >> 3) & 7) - 7) / 7.0f;
    f[k++] = float(2 * (m & 7) - 7) / 7.0f;
}

inline soccer::Obs mirror_obs_y(const soccer::Obs& o, long long H) {
    soccer::Obs m = o;
    m.by = H - o.by;
    m.bvy = -o.bvy;
    for (int i = 0; i < 4; ++i) {
        m.pl[i].y = H - o.pl[i].y;
        m.pl[i].vy = -o.pl[i].vy;
    }
    // Mirror teammate MSG secY (bits 2..0)
    long long msg = o.mate_msg & 255;
    long long sy = 7 - (msg & 7);
    m.mate_msg = (msg & ~7LL) | sy;
    return m;
}

struct CMMState {
    float A_hist[D_NEURONS][M_HIST]{};
    float z[D_NEURONS]{};
    float alpha[D_SYNC]{};
    float beta[D_SYNC]{};
    float L[N_MEM][D_MODEL]{};
};

struct UltraCMMNet {
    float W_obs[F_DIM * D_MODEL], b_obs[D_MODEL], ln_obs_g[D_MODEL], ln_obs_b[D_MODEL];
    float W_syn[(2 * D_MODEL + D_NEURONS) * D_NEURONS], b_syn[D_NEURONS];
    float W1_nlm[D_NEURONS * M_HIST * H_NLM], b1_nlm[D_NEURONS * H_NLM];
    float W2_nlm[D_NEURONS * H_NLM], b2_nlm[D_NEURONS];
    float sync_rho[D_SYNC], W_sync[D_SYNC * D_MODEL], b_sync[D_MODEL], ln_sync_g[D_MODEL], ln_sync_b[D_MODEL];
    float ln1_g[D_MODEL], ln1_b[D_MODEL], W_qkv[D_MODEL * 3 * D_MODEL], b_qkv[3 * D_MODEL];
    float W_o[D_MODEL * D_MODEL], b_o[D_MODEL];
    float ln2_g[D_MODEL], ln2_b[D_MODEL], W_ff1[D_MODEL * D_FF], b_ff1[D_FF], W_ff2[D_FF * D_MODEL], b_ff2[D_MODEL];
    float W_gate[(2 * D_MODEL) * D_MODEL], b_gate[D_MODEL];
    float W_val1[(2 * D_MODEL) * H_VAL], b_val1[H_VAL], W_val2[H_VAL], b_val2[1];

    float sync_decay[D_SYNC]{};
    int sync_p[D_SYNC]{};
    int sync_q[D_SYNC]{};

    bool load_weights() {
        auto raw = decode_weights(WEIGHTS_U19);
        size_t off = 0;
        auto read_t = [&](float* dst, size_t n) -> bool {
            size_t packed_size = (n * 5 + 7) / 8;
            if (off + 4 + packed_size > raw.size()) return false;
            float scale = 0.0f;
            std::memcpy(&scale, raw.data() + off, 4);
            off += 4;
            uint32_t bits = 0;
            int available = 0;
            for (size_t i = 0; i < n; ++i) {
                if (available < 5) { bits |= uint32_t(raw[off++]) << available; available += 8; }
                dst[i] = float(int(bits & 31) - 15) * scale;
                bits >>= 5; available -= 5;
            }
            return true;
        };
        bool ok = true;
        ok &= read_t(W_obs, F_DIM * D_MODEL); ok &= read_t(b_obs, D_MODEL);
        ok &= read_t(ln_obs_g, D_MODEL);      ok &= read_t(ln_obs_b, D_MODEL);
        ok &= read_t(W_syn, (2 * D_MODEL + D_NEURONS) * D_NEURONS);
        ok &= read_t(b_syn, D_NEURONS);
        ok &= read_t(W1_nlm, D_NEURONS * M_HIST * H_NLM); ok &= read_t(b1_nlm, D_NEURONS * H_NLM);
        ok &= read_t(W2_nlm, D_NEURONS * H_NLM);          ok &= read_t(b2_nlm, D_NEURONS);
        ok &= read_t(sync_rho, D_SYNC);
        ok &= read_t(W_sync, D_SYNC * D_MODEL); ok &= read_t(b_sync, D_MODEL);
        ok &= read_t(ln_sync_g, D_MODEL);       ok &= read_t(ln_sync_b, D_MODEL);
        ok &= read_t(ln1_g, D_MODEL);           ok &= read_t(ln1_b, D_MODEL);
        ok &= read_t(W_qkv, D_MODEL * 3 * D_MODEL); ok &= read_t(b_qkv, 3 * D_MODEL);
        ok &= read_t(W_o, D_MODEL * D_MODEL);   ok &= read_t(b_o, D_MODEL);
        ok &= read_t(ln2_g, D_MODEL);           ok &= read_t(ln2_b, D_MODEL);
        ok &= read_t(W_ff1, D_MODEL * D_FF);    ok &= read_t(b_ff1, D_FF);
        ok &= read_t(W_ff2, D_FF * D_MODEL);    ok &= read_t(b_ff2, D_MODEL);
        ok &= read_t(W_gate, 2 * D_MODEL * D_MODEL); ok &= read_t(b_gate, D_MODEL);
        ok &= read_t(W_val1, 2 * D_MODEL * H_VAL);   ok &= read_t(b_val1, H_VAL);
        ok &= read_t(W_val2, H_VAL);                 ok &= read_t(b_val2, 1);

        if (!ok || raw.size() - off > 3) return false;
        for (int k = 0; k < D_SYNC; ++k) {
            sync_p[k] = k % D_NEURONS;
            sync_q[k] = (k * 7 + 5) % D_NEURONS;
            sync_decay[k] = std::exp(-softplus_f(sync_rho[k]));
        }
        return true;
    }

    float step(const float obs_f[F_DIM], CMMState& st) const {
        float obs_lin[D_MODEL], obs_tok[D_MODEL];
        linear(obs_f, W_obs, b_obs, obs_lin, F_DIM, D_MODEL);
        layernorm(obs_lin, ln_obs_g, ln_obs_b, obs_tok, D_MODEL);

        float X2[N_TOK][D_MODEL];
        for (int tick = 0; tick < N_TICKS; ++tick) {
            float syn_in[2 * D_MODEL + D_NEURONS];
            for (int i = 0; i < D_MODEL; ++i) syn_in[i] = obs_tok[i];
            for (int i = 0; i < D_NEURONS; ++i) syn_in[D_MODEL + i] = st.z[i];
            for (int i = 0; i < D_MODEL; ++i) {
                float m = 0.0f;
                for (int s = 0; s < N_MEM; ++s) m += st.L[s][i];
                syn_in[D_MODEL + D_NEURONS + i] = m / float(N_MEM);
            }
            float pre_a[D_NEURONS];
            linear(syn_in, W_syn, b_syn, pre_a, 2 * D_MODEL + D_NEURONS, D_NEURONS);

            for (int d = 0; d < D_NEURONS; ++d) {
                for (int m = 0; m < M_HIST - 1; ++m) st.A_hist[d][m] = st.A_hist[d][m + 1];
                st.A_hist[d][M_HIST - 1] = pre_a[d];
                float h[H_NLM];
                const float* w1 = W1_nlm + d * M_HIST * H_NLM;
                const float* b1 = b1_nlm + d * H_NLM;
                for (int j = 0; j < H_NLM; ++j) h[j] = b1[j];
                for (int m = 0; m < M_HIST; ++m) {
                    float am = st.A_hist[d][m];
                    for (int j = 0; j < H_NLM; ++j) h[j] += am * w1[m * H_NLM + j];
                }
                float zp = b2_nlm[d];
                const float* w2 = W2_nlm + d * H_NLM;
                for (int j = 0; j < H_NLM; ++j) zp += gelu(h[j]) * w2[j];
                st.z[d] = std::tanh(zp);
            }

            float sync_raw[D_SYNC], sync_lin[D_MODEL], sync_tok[D_MODEL];
            for (int k = 0; k < D_SYNC; ++k) {
                st.alpha[k] = sync_decay[k] * st.alpha[k] + st.z[sync_p[k]] * st.z[sync_q[k]];
                st.beta[k] = sync_decay[k] * st.beta[k] + 1.0f;
                sync_raw[k] = st.alpha[k] / std::sqrt(st.beta[k] + 1e-6f);
            }
            linear(sync_raw, W_sync, b_sync, sync_lin, D_SYNC, D_MODEL);
            layernorm(sync_lin, ln_sync_g, ln_sync_b, sync_tok, D_MODEL);

            float X[N_TOK][D_MODEL], X_ln1[N_TOK][D_MODEL];
            for (int i = 0; i < D_MODEL; ++i) {
                X[0][i] = obs_tok[i];
                X[1][i] = sync_tok[i];
                for (int s = 0; s < N_MEM; ++s) X[2 + s][i] = st.L[s][i];
            }
            float Q[N_TOK][D_MODEL], K[N_TOK][D_MODEL], V[N_TOK][D_MODEL];
            for (int t = 0; t < N_TOK; ++t) {
                layernorm(X[t], ln1_g, ln1_b, X_ln1[t], D_MODEL);
                float qkv[3 * D_MODEL];
                linear(X_ln1[t], W_qkv, b_qkv, qkv, D_MODEL, 3 * D_MODEL);
                for (int i = 0; i < D_MODEL; ++i) {
                    Q[t][i] = qkv[i];
                    K[t][i] = qkv[D_MODEL + i];
                    V[t][i] = qkv[2 * D_MODEL + i];
                }
            }
            float X1[N_TOK][D_MODEL];
            const float inv_sq = 1.0f / std::sqrt(float(D_HEAD));
            for (int t = 0; t < N_TOK; ++t) {
                float ctx[D_MODEL]{};
                for (int h = 0; h < N_HEADS; ++h) {
                    int base = h * D_HEAD;
                    float sc[N_TOK], mx = -1e30f;
                    for (int u = 0; u < N_TOK; ++u) {
                        float dot = 0.0f;
                        for (int k = 0; k < D_HEAD; ++k) dot += Q[t][base + k] * K[u][base + k];
                        sc[u] = dot * inv_sq;
                        if (sc[u] > mx) mx = sc[u];
                    }
                    float sum = 0.0f;
                    for (int u = 0; u < N_TOK; ++u) { sc[u] = std::exp(sc[u] - mx); sum += sc[u]; }
                    for (int u = 0; u < N_TOK; ++u) {
                        float w = sc[u] / sum;
                        for (int k = 0; k < D_HEAD; ++k) ctx[base + k] += w * V[u][base + k];
                    }
                }
                float aout[D_MODEL];
                linear(ctx, W_o, b_o, aout, D_MODEL, D_MODEL);
                for (int i = 0; i < D_MODEL; ++i) X1[t][i] = X[t][i] + aout[i];
            }

            for (int t = 0; t < N_TOK; ++t) {
                float ln2[D_MODEL], ff1[D_FF], ff2[D_MODEL];
                layernorm(X1[t], ln2_g, ln2_b, ln2, D_MODEL);
                linear(ln2, W_ff1, b_ff1, ff1, D_MODEL, D_FF);
                for (int i = 0; i < D_FF; ++i) ff1[i] = gelu(ff1[i]);
                linear(ff1, W_ff2, b_ff2, ff2, D_FF, D_MODEL);
                for (int i = 0; i < D_MODEL; ++i) X2[t][i] = X1[t][i] + ff2[i];
            }

            for (int s = 0; s < N_MEM; ++s) {
                float gin[2 * D_MODEL], gpre[D_MODEL];
                for (int i = 0; i < D_MODEL; ++i) { gin[i] = st.L[s][i]; gin[D_MODEL + i] = X2[2 + s][i]; }
                linear(gin, W_gate, b_gate, gpre, 2 * D_MODEL, D_MODEL);
                for (int i = 0; i < D_MODEL; ++i) {
                    float gv = sigmoid_f(gpre[i]);
                    st.L[s][i] = gv * X2[2 + s][i] + (1.0f - gv) * st.L[s][i];
                }
            }
        }

        float feat[2 * D_MODEL];
        for (int i = 0; i < D_MODEL; ++i) { feat[i] = X2[0][i]; feat[D_MODEL + i] = X2[1][i]; }

        float h_val[H_VAL];
        linear(feat, W_val1, b_val1, h_val, 2 * D_MODEL, H_VAL);
        float v = b_val2[0];
        for (int i = 0; i < H_VAL; ++i) v += gelu(h_val[i]) * W_val2[i];
        return v;
    }
};

}  // namespace

// The two copies use jersey 0's view so they agree on the predicted next goal.
namespace ranked_cmm {

#ifndef CMM_WEIGHT
#define CMM_WEIGHT 0.16
#endif

constexpr double weight = CMM_WEIGHT;
constexpr int max_reranked = 3;
UltraCMMNet net;
CMMState history;
std::vector<soccer::BallPt> trajectory;

void initialize() {
    if constexpr (weight > 0) {
        if (!net.load_weights()) {
            std::cerr << "Invalid ranked Ultra-CMM weights\n";
            std::exit(1);
        }
    }
}

double value(soccer::Obs observation, CMMState& state) {
    observation.mate_msg = 0;
    float features[F_DIM];
    extract_ultra_features(soccer::Config{}, observation, features, trajectory);
    return std::tanh(net.step(features, state));
}

void observe(const soccer::Game& position, int tick, int score, int against) {
    if constexpr (weight > 0) {
        if (tick == 0) history = CMMState{};
        auto view = position.observe(0);
        view.left = 1200 - tick;
        view.my_score = score;
        view.opp_score = against;
        value(view, history);
    }
}

double continuation_value(const soccer::Game& future, int remaining, int score, int against) {
    CMMState branch = history;
    auto view = future.observe(0);
    view.left = std::max(0LL, remaining - future.t);
    view.my_score = score;
    view.opp_score = against;
    return std::exp(-future.t / 65.0) * value(view, branch);
}

}  // namespace ranked_cmm

// Two copies use the same shirt numbers and derive the same team decision.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <vector>

namespace pitch {
constexpr int W = 12000, H = 8000, MID = 4000, N = 56;
constexpr double PI = 3.14159265358979323846;
struct V {
    double x = 0, y = 0;
    V operator+(V p) const { return {x+p.x,y+p.y}; }
    V operator-(V p) const { return {x-p.x,y-p.y}; }
    V operator*(double k) const { return {x*k,y*k}; }
    double sq() const { return x*x+y*y; }
    double len() const { return std::sqrt(sq()); }
    V unit() const { double d=len(); return d>0.0001 ? *this*(1/d) : V{}; }
};
double limit(double x,double lo,double hi) { return std::max(lo,std::min(x,hi)); }
struct Player { V pos,vel; int cd; };
struct Ball {
    int x,y,vx,vy;
    V pos() const { return {double(x),double(y)}; }
};
struct Command { int ax=0,ay=0,kx=0,ky=0,msg=0; };
struct Kick { int x=0,y=0; };
Kick capped(int x,int y);
Kick vector_kick(V d,int power);
struct Reach { V center; };
struct Intercept { int t; V point; double gap; int aim; };
std::array<double,N+1> glide{},travel{};
std::array<V,360> heading{};
Kick polar[801][360];
V fullRun[360];
int rolloutFrames=0;
Reach reach[4][N+1];
Player p[4];
Player previous[4];
V lastAccel[4], anticipated[4][N+1];
bool measured[4];
bool kickoff;
Ball ball;
int idx,tick,remaining,score,against,msg;
int boardEpoch=0;
double protect,urgency;
bool deadline=false;
int simulatedTime=0;
std::array<double,45> flightSquared{};

void init() {
    for(int n=1,v=800,distance=0;n<int(flightSquared.size());n++,v=v*97/100) {
        distance+=v;
        flightSquared[n]=double(distance)*distance;
    }
    for (int t=1;t<=N;t++) {
        glide[t]=1+0.9*glide[t-1];
        travel[t]=travel[t-1]+39.0*glide[t];
    }
    for (int i=0;i<360;i++) {
        heading[i]={std::cos(i*PI/180),std::sin(i*PI/180)};
        fullRun[i]={std::round(40*heading[i].x),std::round(40*heading[i].y)};
        for(int speed : {65,135,185,205,210,230,275,315,350,400,410,420,435,458,
                         520,535,600,625,650,665,670,800})
            polar[speed][i]=vector_kick(heading[i],speed);
    }
}

void rebuild_reach() {
    ++boardEpoch;
    for(int i=0;i<4;i++) for(int t=0;t<=N;t++) {
        V c=p[i].pos+p[i].vel*glide[t];
        V next=c+lastAccel[i]*(0.75*glide[t]);
        anticipated[i][t]={limit(next.x,300,W-300),limit(next.y,300,H-300)};
        c.x=limit(c.x,300,W-300); c.y=limit(c.y,300,H-300);
        reach[i][t]={c};
    }
}
void make_reach() {
    kickoff=ball.x==6000 && ball.vx==0 && ball.vy==0 && p[0].vel.sq()+p[2].vel.sq()==0
        && p[1].pos.x==2000 && p[3].pos.x==10000 && p[2].pos.x-p[0].pos.x==2000
        && (p[0].pos.x==4500 || p[0].pos.x==5500);
    for(int i=0;i<4;i++) {
        V a=p[i].pos-previous[i].pos-previous[i].vel;
        measured[i]=!kickoff && tick>0 && a.sq()<43*43;
        lastAccel[i]=measured[i] ? a : V{};
        previous[i]=p[i];
    }
    rebuild_reach();
}

// Keep the referee's integer truncation, wall order, and centre-crossing rule.
template<int a,int b> void corner(Ball &s,int c) {
    int pen=212-(a*s.x+b*s.y-c);
    if(pen<=0) return;
    s.x+=a*((pen+1)/2); s.y+=b*((pen+1)/2);
    int dot=a*s.vx+b*s.vy;
    if(dot<0) { s.vx-=9*dot*a/10; s.vy-=9*dot*b/10; }
}
int walls(Ball& s) {
    if(s.y>=3000 && s.y<=5000) {
        if(s.x<0) return -1;
        if(s.x>W) return 1;
    } else {
        if(s.x<150) { s.x=150; if(s.vx<0) s.vx=-4*s.vx/5; }
        if(s.x>W-150) { s.x=W-150; if(s.vx>0) s.vx=-4*s.vx/5; }
    }
    if(s.y<150) { s.y=150; if(s.vy<0) s.vy=-4*s.vy/5; }
    if(s.y>H-150) { s.y=H-150; if(s.vy>0) s.vy=-4*s.vy/5; }
    if(s.x<1220 || s.x>W-1220) {
        corner<1,1>(s,1000); corner<-1,1>(s,1000-W);
        corner<1,-1>(s,1000-H); corner<-1,-1>(s,1000-W-H);
    }
    s.vx=s.vx*97/100; s.vy=s.vy*97/100;
    return 0;
}
int advance(Ball& s) { s.x+=s.vx; s.y+=s.vy; return walls(s); }

double gap(int i,int t,V q,int lag=0) {
    const Reach& r=reach[i][t];
    return (q-r.center).len()-travel[std::max(0,t-lag)]-500;
}

struct Route {
    std::array<Ball,N+1> state;
    int end=N,goal=0;
    void predict(Ball b) {
        state[0]=b; end=N; goal=0;
        for(int k=1;k<=N;k++) {
            goal=advance(b); state[k]=b;
            if(goal) { end=k; break; }
        }
    }
};

Intercept intercept(const Route& path,int i,int cd) {
    Intercept best{N+12,path.state[path.end].pos(),1e9,path.end};
    for(int t=0;t<=path.end;t++) {
        V q=path.state[t].pos();
        double d=gap(i,t,q);
        if(t>=cd && d<=0) return {t,q,d,t};
        if(d<best.gap) { best.point=q; best.gap=d; best.aim=t; }
    }
    return best;
}

V accelerate(V force) {
    double len=force.len();
    if(len>40) force=force*(40/len);
    return {std::round(force.x),std::round(force.y)};
}
V run_to(int i,V q,int t) {
    t=std::clamp(t,1,N);
    V dir=q-p[i].pos-p[i].vel*glide[t];
    return accelerate(dir);
}
V settle(int i,V q) {
    V d=q-p[i].pos;
    return accelerate(d*0.14-p[i].vel*0.95);
}
V contain_runner(const Player& defender,const Player& attacker,V source,int release,int arrival,V goal) {
    release=std::clamp(release,0,22);
    V inward=(goal-source).unit();
    V run=(source-attacker.pos-attacker.vel*glide[release]).unit();
    double friction=1-0.10*glide[release];
    V velocity=attacker.vel*friction+run*(352*(1-friction));
    V course=(inward*0.87+velocity*(0.43/350.)).unit();
    int lead=std::clamp(arrival-release-1,0,10);
    V q;int horizon=1;
    for(int k=0;k<=lead;k++) {
        q=source+inward*390+course*std::min(230.*k,0.62*(goal-source).len());
        q.x=limit(q.x,350,W-350);q.y=limit(q.y,380,H-380);
        horizon=std::clamp(release+k,1,N);
        V center=defender.pos+defender.vel*glide[horizon];
        if((q-center).len()<=travel[horizon]+430) break;
    }
    if((q-defender.pos).len()<470)
        return accelerate((q-defender.pos)*0.14-defender.vel*0.88);
    horizon=std::clamp(horizon+1,3,23);
    return accelerate(q-defender.pos-defender.vel*glide[horizon]);
}
constexpr int MODELS=18;
struct MotionHistory {
    double error[4][MODELS]{};
    int examples[4]{};
    V forecasts[MODELS];
    int role=-1;
};
MotionHistory history[2];
int preferredHome[2][2]={{9,9},{9,9}};
double homeTrust[2][2]={};
V away_home(int model,V ref) {
    double dist=W-ref.x;
    double depth=1000,yWeight=0;
    switch(model) {
        case 6: depth=450; break;
        case 7: depth=1000; break;
        case 8: depth=1800; break;
        case 9: depth=limit(0.15*dist+150,420,1950); break;
        case 10: depth=limit(0.29*dist,550,3500); break;
        case 11: depth=limit(0.47*dist,650,5300); break;
        case 12: depth=limit(0.68*dist,600,7600); break;
        case 14: depth=limit(0.52*dist+650,1500,7200); break;
        case 15: depth=limit(0.70*dist+2100,3000,9600); break;
        case 16: depth=limit(0.86*dist+1550,2500,10800); break;
        default: depth=1000;
    }
    if(model!=17) yWeight=model>=14?-0.38:depth/std::max(900.,dist);
    return {W-depth,limit(MID+(ref.y-MID)*yWeight,2100,5900)};
}
struct Opening {
    bool ours;
    double ys[3];
    V motion[2];
};
std::vector<Opening> openings;
Opening observedOpening{};
bool recordingOpening=false;

void forecast_motion(const Intercept it[4]) {
    if(recordingOpening && !kickoff) {
        for(int j=0;j<2;j++) observedOpening.motion[j]=lastAccel[j+2];
        openings.push_back(observedOpening);
    }
    recordingOpening=kickoff;
    if(kickoff) {
        observedOpening.ours=p[0].pos.x==5500;
        observedOpening.ys[0]=ball.y-MID;
        observedOpening.ys[1]=(observedOpening.ours?p[2]:p[0]).pos.y-MID;
        observedOpening.ys[2]=p[1].pos.y-MID;
    }
    int front=it[2].t<it[3].t || (it[2].t==it[3].t && it[2].gap<it[3].gap) ? 2:3;
    int friendly=it[0].t<=it[1].t?0:1;
    bool ours=it[friendly].t+1<it[front].t;
    V threat=it[friendly].point;
    for(int j=0;j<2;j++) {
        int i=2+j;
        auto& h=history[j];
        if(h.role>=0 && measured[i]) {
            int n=++h.examples[h.role];
            double rate=1./std::min(n,48);
            for(int m=0;m<MODELS;m++) {
                double e=(lastAccel[i]-h.forecasts[m]).sq();
                h.error[h.role][m]+=rate*(e-h.error[h.role][m]);
            }
        }
        h.role=(i==front ? 0:2)+(ours?1:0);
        V* f=h.forecasts;
        f[0]=lastAccel[i];
        f[1]=run_to(i,it[i].point,it[i].aim);
        f[2]=accelerate(ball.pos()-p[i].pos);
        f[3]=accelerate(ball.pos()+V{double(ball.vx),double(ball.vy)}*4-p[i].pos-p[i].vel*3);
        V press=threat+(V{W,MID}-threat).unit()*510;
        f[4]=run_to(i,press,std::clamp(it[friendly].aim+3,3,20));
        f[5]=settle(i,press);
        for(int m=6;m<MODELS;m++) f[m]=settle(i,away_home(m,ours?threat:it[front].point));
        f[13]={0,0};
        for(int context=0;context<2;context++) {
            int role=2+context, bestModel=9;
            for(int m=6;m<MODELS;m++) if(m!=13 && h.error[role][m]<h.error[role][bestModel])
                bestModel=m;
            preferredHome[j][context]=bestModel;
            homeTrust[j][context]=0.80*limit(h.examples[role]/34.,0,1)
                *limit(1.40-h.error[role][bestModel]/2800.,0.25,1);
        }
        V forecast{};
        double weight=0;
        for(int m=0;m<MODELS;m++) {
            double e=h.error[h.role][m]+105;
            double w=(m==0?1.7:1.0)/(e*e);
            forecast=forecast+f[m]*w; weight+=w;
        }
        double trust=0.84*limit(h.examples[h.role]/30.,0,1);
        V next=lastAccel[i]*(1-trust)+forecast*(trust/weight);
        if(kickoff) {
            V prior=j==0 ? accelerate(ball.pos()-p[i].pos) : settle(i,{W-950.,MID});
            V sum=prior*0.25;
            double votes=0.25;
            for(const Opening& o:openings) if(o.ours==observedOpening.ours) {
                for(int sign : {1,-1}) {
                    double d=0;
                    for(int y=0;y<3;y++) {
                        double delta=sign*o.ys[y]-observedOpening.ys[y];
                        d+=delta*delta;
                    }
                    double w=1./(1+d/150000); w*=w;
                    sum=sum+V{o.motion[j].x,sign*o.motion[j].y}*w; votes+=w;
                }
            }
            next=sum*(1./votes);
        }
        lastAccel[i]=accelerate(next);
    }
    rebuild_reach();
}
Kick vector_kick(V d,int power) {
    d=d.unit()*power;
    int x=std::lround(d.x),y=std::lround(d.y);
    if(x*x+y*y>800*800) {
        int len=int(std::sqrt(double(x*x+y*y)));
        x=x*800/len; y=y*800/len;
    }
    return {x,y};
}

double chance(double x) {
    x=limit(0.5+0.5*x,0,1);
    return x*x*(3-2*x);
}
V kick_run(int i,Kick k) {
    return accelerate(ball.pos()+V{double(k.x),double(k.y)}*4-p[i].pos-p[i].vel*3.6);
}
struct Body { int x,y,vx,vy; };
void shorten(int& x,int& y,int m);
void resolve_bodies(const Body moved[4],Body z[4]);
void push_ball(Ball& b,const Ball& before,const Body& body) {
    int dx=before.x-body.x,dy=before.y-body.y,d2=dx*dx+dy*dy;
    if(d2>=202500) return;
    if(!d2) { dy=1;d2=1; }
    int d=int(std::sqrt(double(d2))),pen=451-d;
    b.x+=pen*dx/d; b.y+=pen*dy/d;
    long long dot=(before.vx-body.vx)*dx+(before.vy-body.vy)*dy;
    if(dot<0) {
        b.vx-=int(3*dot*dx/(2*d2)); b.vy-=int(3*dot*dy/(2*d2));
    }
}
struct FirstFrame { int epoch; Body bodies[4]; };
FirstFrame frameCache[4][81][81];
void first_touch(Ball& b,int shooter,V ownA) {
    int ix=std::clamp(int(ownA.x),-40,40),iy=std::clamp(int(ownA.y),-40,40);
    FirstFrame& f=frameCache[shooter][ix+40][iy+40];
    if(f.epoch!=boardEpoch) {
        Body moved[4];
        for(int i=0;i<4;i++) {
            int ax=i==shooter?ix:int(lastAccel[i].x);
            int ay=i==shooter?iy:int(lastAccel[i].y);
            shorten(ax,ay,40);
            int vx=int(p[i].vel.x)+ax,vy=int(p[i].vel.y)+ay;
            moved[i]={int(p[i].pos.x)+vx,int(p[i].pos.y)+vy,vx,vy};
        }
        resolve_bodies(moved,f.bodies);
        f.epoch=boardEpoch;
    }
    Ball before=b;
    for(const Body& body:f.bodies) push_ball(b,before,body);
}
void outgoing_route(Route& path,Ball b,int shooter,V run) {
    path.end=N;path.goal=0;path.state[0]=b;
    for(int t=1;t<=N;t++) {
        b.x+=b.vx;b.y+=b.vy;
        if(t==1) first_touch(b,shooter,run);
        path.goal=walls(b);path.state[t]=b;
        if(path.goal) {path.end=t;break;}
    }
}
// Return the best first touch or a shot that goes all the way through.
double enemy_gap(int i,int t,V q,bool goal) {
    if(goal && q.x>W+149) return 5000;
    double radius=travel[t-1]+(goal || t<p[i].cd ? 446 : 500);
    return (q-anticipated[i][t]).len()-radius;
}
double handover(V q) {
    return -0.54+0.000038*q.x-0.10*chance((2800-q.x)/1800);
}
double time_cost(V q,int left) {
    if(!deadline) return 0;
    double dy=std::max(0.,std::abs(q.y-MID)-1000);
    double dx=W-q.x,sq=dx*dx+dy*dy;
    int steps=int(std::upper_bound(flightSquared.begin(),flightSquared.end(),sq)-flightSquared.begin());
    int slack=left-steps;
    if(slack>=5) return 0;
    if(slack<0) return (score<against?0.91:0.60)+0.018*std::min(8,-slack);
    return (score<against?0.076:0.052)*(5-slack);
}
double terminal_value() {return score<against?-0.79:0.055;}
double control_value(V q,int t,int receiver) {
    double forward=(q.x-6000)/6000;
    double behind=12000;
    for(int i=2;i<4;i++) {
        V d=anticipated[i][t]-q;
        double weighted=d.x+0.40*std::abs(d.y);
        behind=std::min(behind,weighted);
    }
    double breakaway=chance((-behind-350)/1650);
    double motion=limit((q.x-p[receiver].pos.x)/2200,-1.,1.);
    return 0.42+0.25*forward+0.13*breakaway+0.045*motion
           -0.035*std::abs(q.y-MID)/4000-time_cost(q,remaining-simulatedTime-t);
}
double exposed_transition(const Player& left,const Player& right,V next) {
    double rear=std::max(left.pos.x+3.5*left.vel.x,right.pos.x+3.5*right.vel.x);
    double advanced=limit((W-rear-1750)/4100.,0,1);
    double solo=limit((next.x-rear+150)/1900.,0,1);
    return std::max(advanced,0.82*solo);
}

struct Choice {
    Kick kick;
    double value=-1e20;
    V run{};
    int receiver=-1,delay=0;
    V receivingPoint{};
    int receivingTime=0;
};
double rate_finish(int shooter,Kick k,V a) {
    Ball s=ball;
    s.vx=k.x; s.vy=k.y;
    double margin=1e5,loss=-0.30;
    int horizon=deadline?std::min(36,remaining-simulatedTime):36;
    for(int n=1;n<=horizon;n++) {
        s.x+=s.vx; s.y+=s.vy;
        if(n==1) first_touch(s,shooter,a);
        int goal=walls(s);
        if(goal) {
            if(goal<0) break;
            double prob=chance((margin+110)/590);
            double gain=1.14;
            if(deadline && score<against) gain+=0.20*limit((23.-horizon)/17.,0,1);
            return prob*(gain-0.002*n)+(1-prob)*(loss+0.065);
        }
        V q=s.pos();
        if((p[2].cd>n)==(p[3].cd>n)) {
            double sq=std::min((q-anticipated[2][n]).sq(),(q-anticipated[3][n]).sq());
            double d=std::sqrt(sq)-travel[n-1]-(p[2].cd>n?360:500);
            if(d<margin) { margin=d; loss=handover(q); }
        } else {
            for(int i=2;i<4;i++) {
                double d=(q-anticipated[i][n]).len()-travel[n-1]-(p[i].cd>n?360:500);
                if(d<margin) {margin=d;loss=handover(q);}
            }
        }
        if(margin<-640) break;
        if(n==2 || n==3) {
            V c=reach[shooter^1][n].center;
            if((c-q).sq()<340*340) margin=std::min(margin,-180.0);
        }
    }
    return -2;
}
Choice shooting_options(int who) {
    Choice best;
    auto test=[&](Kick k,V a) {
        double s=rate_finish(who,k,a);
        if(s>best.value) best={k,s,a};
    };
    for(int power : {800,765,712,644}) for(int bank=-1;bank<=1;bank++) {
        double wall=bank<0?150:7850;
        for(int target=2470;target<=5540;target+=102) {
            double y=bank ? wall+(wall-target)/0.8 : target;
            Kick k=vector_kick({W+180.-ball.x,y-ball.y},power);
            test(k,kick_run(who,k));
        }
    }
    for(int a=0;a<360;a+=3) {
        Kick k=polar[800][a];
        test(k,kick_run(who,k));
    }
    if(best.value>-0.5) {
        double angle=std::atan2(best.kick.y,best.kick.x);
        double speed=std::sqrt(double(best.kick.x*best.kick.x+best.kick.y*best.kick.y));
        for(int j=-5;j<=5;j++) {
            double theta=angle+j*0.0055;
            V dir{std::cos(theta),std::sin(theta)};
            for(int delta : {-26,0,26}) {
                Kick k=vector_kick(dir,int(limit(speed+delta,90,800)));
                test(k,kick_run(who,k));
            }
        }
    }
    return best;
}
struct Offer {
    Kick k{};
    double base=-2, pass=-2, shot=-2, safe=0;
    V point;
    int at=0,receiver=-1;
};
// An opponent still needs to reach the clearance and then get back to our
// goal. In the closing seconds this can be worth the entire game.
Choice run_out_clock(int who) {
    Choice best;
    if(score<=against || remaining>36) return best;
    for(int i=2;i<4;i++) if(!p[i].cd && (p[i].pos-ball.pos()).sq()<=250000) return best;
    for(int speed : {800,625,410}) for(int ang=0;ang<360;ang+=5) {
        Kick k=polar[speed][ang];
        V a=kick_run(who,k);
        Ball s{ball.x,ball.y,k.x,k.y};
        double firstDanger=remaining+25,after=0;
        bool ownGoal=false;
        for(int n=1;n<=remaining;n++) {
            s.x+=s.vx; s.y+=s.vy;
            if(n==1) first_touch(s,who,a);
            int goal=walls(s);
            if(goal) {
                if(goal<0) ownGoal=true;
                break;
            }
            V q=s.pos();
            for(int i=2;i<4;i++) if(gap(i,n,q)<160) {
                double bound=n+std::max(0.,(q.x-500)/900.);
                firstDanger=std::min(firstDanger,bound);
            }
            after+=q.x/(12000.*remaining);
        }
        if(!ownGoal && firstDanger>=remaining+2.2) {
            double v=1.5+0.008*std::min(15.,firstDanger-remaining)+0.04*after;
            if(v>best.value) best={k,v,a};
        }
    }
    return best;
}
double kick_value(Kick k,int shooter,Offer& offer) {
    Ball b=ball;
    b.vx=k.x; b.vy=k.y;
    const V firstA=kick_run(shooter,k);
    double worst=1e6,best=-2,loss=-0.45;
    bool reached=false;
    int horizon=deadline?std::min(42,remaining-simulatedTime):42;
    for(int t=1;t<=horizon;t++) {
        b.x+=b.vx; b.y+=b.vy;
        if(t==1) first_touch(b,shooter,firstA);
        int goal=walls(b);
        V q=b.pos();
        double en;
        if((p[2].cd<=t && p[3].cd<=t) && !goal) {
            double d=std::min((q-anticipated[2][t]).sq(),(q-anticipated[3][t]).sq());
            en=std::sqrt(d)-travel[t-1]-500;
        } else en=std::min(enemy_gap(2,t,q,goal!=0),enemy_gap(3,t,q,goal!=0));
        worst=std::min(worst,en);
        if(en<0 && !reached) { loss=handover(q); reached=true; }
        if(goal) {
            if(goal<0) return std::max(best,-1.2);
            double prob=chance((worst+100)/640);
            double shot=prob*(1.13-0.002*t)+(1-prob)*(loss+0.08);
            offer.shot=shot;
            return std::max(best,shot);
        }
        for(int i=0;i<2;i++) {
            if(t<(i==shooter ? 6:p[i].cd)) continue;
            V center=i==shooter ? p[i].pos+(p[i].vel+firstA)*glide[t] : reach[i][t].center;
            if(i==shooter) { center.x=limit(center.x,300,W-300); center.y=limit(center.y,300,H-300); }
            double radius=travel[t-(i==shooter)]+480;
            if((q-center).sq()>radius*radius) continue;
            double prob=chance((worst+120)/650);
            double v=prob*control_value(q,t,i)+(1-prob)*handover(q)-0.003*t;
            v+=protect*(0.15*(prob-0.8)+0.0025*std::min(t,25)+0.045*chance((worst-500)/900));
            v+=urgency*(0.000018*(q.x-ball.x)-0.002*t);
            if(v>offer.pass) {
                offer.pass=v; offer.safe=prob;
                offer.point=q; offer.at=t; offer.receiver=i;
            }
            best=std::max(best,v);
        }
        if(reached) best=std::max(best,loss-0.02);
        if(deadline && t==horizon && !reached) best=std::max(best,terminal_value());
        if((worst<-950 && reached) || (worst<-580 && best>0.22)) {
            break;
        }
    }
    return best;
}

soccer::Game snapshot() {
    soccer::Game g;
    g.t=simulatedTime;
    g.cfg.stall=0;
    g.bx=ball.x; g.by=ball.y; g.bvx=ball.vx; g.bvy=ball.vy;
    for(int i=0;i<4;i++) {
        g.px[i]=int(p[i].pos.x); g.py[i]=int(p[i].pos.y);
        g.pvx[i]=int(p[i].vel.x); g.pvy[i]=int(p[i].vel.y); g.cd[i]=p[i].cd;
    }
    return g;
}
Player read_player(const soccer::Game& g,int i) {
    return {{double(g.px[i]),double(g.py[i])},{double(g.pvx[i]),double(g.pvy[i])},int(g.cd[i])};
}
template<int a,int b> void player_corner(Body& z,int c) {
    int pen=424-(a*z.x+b*z.y-c);
    if(pen<=0) return;
    z.x+=a*((pen+1)/2); z.y+=b*((pen+1)/2);
    int dot=a*z.vx+b*z.vy;
    if(dot<0) { z.vx-=dot*a/2; z.vy-=dot*b/2; }
}
void player_walls(Body& z) {
    if(z.x<300) { z.x=300; z.vx=std::max(0,z.vx); }
    if(z.x>W-300) { z.x=W-300; z.vx=std::min(0,z.vx); }
    if(z.y<300) { z.y=300; z.vy=std::max(0,z.vy); }
    if(z.y>H-300) { z.y=H-300; z.vy=std::min(0,z.vy); }
    if(z.x<1425 || z.x>W-1425) {
        player_corner<1,1>(z,1000); player_corner<-1,1>(z,1000-W);
        player_corner<1,-1>(z,1000-H); player_corner<-1,-1>(z,1000-W-H);
    }
}
void shorten(int& x,int& y,int m) {
    int s=x*x+y*y;
    if(s>m*m) { int d=int(std::sqrt(double(s))); x=x*m/d; y=y*m/d; }
}
void resolve_bodies(const Body moved[4],Body z[4]) {
    std::copy(moved,moved+4,z);
    for(int i=0;i<4;i++) for(int j=i+1;j<4;j++) {
        const Body& a=moved[i]; const Body& o=moved[j];
        int dx=o.x-a.x,dy=o.y-a.y,d2=dx*dx+dy*dy;
        if(d2>=360000) continue;
        int pen=601;
        if(!d2) {
            dx=a.vx-o.vx;dy=a.vy-o.vy;
            if(!dx && !dy) { if(i/2!=j/2) dx=1; else dy=1; }
            d2=dx*dx+dy*dy;
        } else pen-=int(std::sqrt(double(d2)));
        int d=int(std::sqrt(double(d2)));
        int sx=pen*dx/(2*d),sy=pen*dy/(2*d);
        z[i].x-=sx;z[i].y-=sy;z[j].x+=sx;z[j].y+=sy;
        long long dot=(o.vx-a.vx)*dx+(o.vy-a.vy)*dy;
        if(dot<0) {
            int jx=int(3*dot*dx/(4*d2)),jy=int(3*dot*dy/(4*d2));
            z[i].vx+=jx;z[i].vy+=jy;z[j].vx-=jx;z[j].vy-=jy;
        }
    }
    for(int i=0;i<4;i++) player_walls(z[i]);
}
// Forecast frames use the fixed competition dimensions. A goal ends the
// branch immediately, so kickoff bookkeeping is outside this inner loop.
int forecast_step(soccer::Game& g,const soccer::Action act[4]) {
    ++rolloutFrames;
    Body moved[4],z[4];
    Ball b{int(g.bx),int(g.by),int(g.bvx),int(g.bvy)};
    bool kicks=false;
    int kx=0,ky=0;
    for(int i=0;i<4;i++) {
        int x=int(g.px[i]),y=int(g.py[i]),vx=int(g.pvx[i]),vy=int(g.pvy[i]);
        int ax=int(act[i].ax),ay=int(act[i].ay),sx=int(act[i].kx),sy=int(act[i].ky);
        if(i>=2) {ax=-ax;sx=-sx;}
        int dx=b.x-x,dy=b.y-y;
        if((sx || sy) && !g.cd[i] && dx*dx+dy*dy<=250000) {
            shorten(sx,sy,800); kx+=sx;ky+=sy;kicks=true;g.cd[i]=5;
        } else if(g.cd[i]) --g.cd[i];
        shorten(ax,ay,40);
        vx+=ax;vy+=ay;
        moved[i]={x+vx,y+vy,vx,vy};
    }
    if(kicks) {shorten(kx,ky,800);b.vx=kx;b.vy=ky;}
    b.x+=b.vx;b.y+=b.vy;
    resolve_bodies(moved,z);
    Ball before=b;
    for(int i=0;i<4;i++) {
        const Body& body=z[i];
        push_ball(b,before,body);
        g.px[i]=body.x;g.py[i]=body.y;
        g.pvx[i]=body.vx*9/10;g.pvy[i]=body.vy*9/10;
    }
    int goal=walls(b);
    g.bx=b.x;g.by=b.y;g.bvx=b.vx;g.bvy=b.vy;
    ++g.t;
    return goal==0 ? -1 : goal==1 ? 0:1;
}
// Estimate the best finish available at a possible second touch.
double finish_value(const soccer::Game& g,int who) {
    V origin{double(g.bx),double(g.by)};
    V center[2][31];
    Player shooter=read_player(g,who);
    V nearShooter[3]={{},shooter.pos+shooter.vel*glide[1],shooter.pos+shooter.vel*glide[2]};
    int earliest=1+int((W-std::max(1450.,origin.x))/802.);
    double upper=1.09-0.002*std::max(1,earliest);
    for(int j=0;j<2;j++) {
        Player op=read_player(g,j+2);
        for(int n=1;n<=30;n++) {
            V c=op.pos+op.vel*glide[n];
            center[j][n]={limit(c.x,300,W-300),limit(c.y,300,H-300)};
        }
    }
    double best=-1;
    int horizon=deadline?std::min(30,remaining-int(g.t)):30;
    auto try_shot=[&](Kick k) {
        if(best>=upper) return;
        Ball s{int(g.bx),int(g.by),k.x,k.y};
        double margin=2e4;
        for(int n=1;n<=horizon;n++) {
            int goal=advance(s);
            if(goal) {
                if(goal>0) best=std::max(best,chance((margin+90)/650)*(1.09-0.002*n));
                break;
            }
            V q=s.pos();
            if(n<=2) {
                if((q-nearShooter[n]).sq()<414*414) return;
            }
            double dist=std::min((q-center[0][n]).sq(),(q-center[1][n]).sq());
            margin=std::min(margin,std::sqrt(dist)-travel[n-1]-495);
            if(margin<-720) break;
        }
    };
    for(int bank=-1;bank<=1;bank++) {
        double w=bank<0?150:7850;
        for(int y=2630;y<5400;y+=230) {
            double aim=bank ? w+(w-y)/0.8 : y;
            try_shot(vector_kick({W-origin.x,aim-origin.y},800));
        }
    }
    for(int a=0;a<360;a+=10) try_shot(polar[800][a]);
    return best;
}

// Both teams give chase until the first new kick opportunity. A free ball
// uses integer physics, including body deflections and the five dead ticks.
struct Recovery {
    soccer::Game game;
    std::array<V,4> accel{};
    int owner=-1,at=0;
    double finish=-2;
};
void install(const soccer::Game& g,const std::array<V,4>& accelerations) {
    simulatedTime=int(g.t);
    for(int i=0;i<4;i++) { p[i]=read_player(g,i); lastAccel[i]=accelerations[i]; }
    ball={int(g.bx),int(g.by),int(g.bvx),int(g.bvy)};
    rebuild_reach();
}
double continuation(const Offer& off,int shooter,const soccer::Game& initial,Recovery* recovery=nullptr,
                    bool alternate=false) {
    soccer::Game g=initial;
    const int horizon=std::min(30,off.at+7);
    Ball trace[64];
    int traceGoal[64],traceTail=-1;
    for(int step=0;step<=horizon;step++) {
        Player pl[4];
        for(int i=0;i<4;i++) pl[i]=read_player(g,i);
        V here{double(g.bx),double(g.by)};
        if(step>0) {
            if(deadline && g.t>=remaining) return terminal_value();
            int owner=-1;
            bool enemy=false;
            for(int i=0;i<4;i++) if(pl[i].cd==0 && (pl[i].pos-here).sq()<=250000) {
                if(i<2) owner=i; else enemy=true;
            }
            if(owner>=0) {
                if(recovery && !enemy) {
                    recovery->game=g; recovery->owner=owner; recovery->at=step;
                }
                double shot=finish_value(g,owner);
                if(recovery && !enemy) recovery->finish=shot;
                double positional=0.41+(here.x-6000)*0.000042-time_cost(here,remaining-int(g.t));
                double after=std::max(positional,0.10+0.85*shot);
                double prob=0.32+0.68*off.safe;
                if(enemy) prob*=0.50;
                return prob*after+(1-prob)*handover(here)-step*0.003;
            }
            if(enemy) return 0.35*off.base+0.65*handover(here);
        }
        soccer::Action act[4];
        if(step==0) {
            for(int i=0;i<4;i++) {
                V a=lastAccel[i];
                if(i==shooter) a=kick_run(i,off.k);
                else if(i==off.receiver) a=run_to(i,off.point,off.at);
                else if(alternate && i>=2) {
                    V q=p[i].pos.x>p[i^1].pos.x ? V{W-900.,MID}:here;
                    a=accelerate(a*0.45+settle(i,q)*0.55);
                }
                act[i].ax=int(i<2?a.x:-a.x); act[i].ay=int(a.y);
            }
            act[shooter].kx=off.k.x; act[shooter].ky=off.k.y;
        } else {
            Ball b{int(g.bx),int(g.by),int(g.bvx),int(g.bvy)};
            if(traceTail<step || trace[step].x!=b.x || trace[step].y!=b.y ||
               trace[step].vx!=b.vx || trace[step].vy!=b.vy) {
                trace[step]=b;traceTail=step;
            }
            int times[4]={35,35,35,35};
            V targets[4]={here,here,here,here};
            for(int n=1;n<=33;n++) {
                int k=step+n;
                if(k>traceTail) {
                    trace[k]=trace[k-1];
                    traceGoal[k]=advance(trace[k]);
                    traceTail=k;
                }
                V q=trace[k].pos();
                for(int i=0;i<4;i++) if(times[i]==35 && n>=pl[i].cd) {
                    V c=pl[i].pos+pl[i].vel*glide[n];
                    c.x=limit(c.x,300,W-300); c.y=limit(c.y,300,H-300);
                    targets[i]=q;
                    double r=travel[n]+490;
                    if((q-c).sq()<=r*r) times[i]=n;
                }
                if(traceGoal[k] || (times[0]<35 && times[1]<35 && times[2]<35 && times[3]<35)) break;
            }
            int ours=times[0]<=times[1]?0:1;
            int theirs=times[2]<=times[3]?2:3;
            V guard[2];
            for(int team=0;team<2;team++) {
                int candidate=team?theirs:ours, rival=team?ours:theirs;
                V src=targets[rival];
                double dist=team?W-src.x:src.x;
                double depth=limit(0.20*dist+200,430,2700);
                guard[team]={team?W-depth:depth,
                             limit(MID+(src.y-MID)*depth/std::max(950.,dist),2830,5170)};
                V home=guard[team];
                int deep=(pl[2*team].pos+pl[2*team].vel*4-home).len()<
                         (pl[2*team+1].pos+pl[2*team+1].vel*4-home).len()?2*team:2*team+1;
                if((!alternate || team==0) && candidate==deep && times[rival]<=times[candidate]+2 &&
                   (pl[deep^1].pos+pl[deep^1].vel*4-home).len()>1200 &&
                   (targets[deep]-home).len()>1000) {
                    if(team) theirs^=1; else ours^=1;
                }
            }
            for(int i=0;i<4;i++) {
                V a;
                int team=i/2,our=team?theirs:ours,other=team?ours:theirs;
                V theirPoint=targets[other],ownPoint=targets[our];
                if(i==ours || i==theirs) {
                    if((!alternate || team==0) && times[other]+1<times[i]) {
                        V goal{team?double(W):0.,MID};
                        if(team==0) a=contain_runner(pl[i],pl[other],theirPoint,times[other],times[i],goal);
                        else {
                            V q=theirPoint+(goal-theirPoint).unit()*440;
                            int n=std::clamp(times[other]+2,4,18);
                            a=accelerate(q-pl[i].pos-pl[i].vel*glide[n]);
                        }
                    } else a=accelerate(targets[i]-pl[i].pos-pl[i].vel*glide[times[i]]);
                } else {
                    V home=guard[team];
                    double advantage=times[other]-times[our];
                    if(team==0) {
                        double w=limit((advantage+1.)/7,0,1);
                        w*=1-0.35*exposed_transition(pl[2],pl[3],ownPoint);
                        V outlet{limit(2100+0.70*ownPoint.x,3000,9600),
                                 limit(MID-0.38*(ownPoint.y-MID),2500,5500)};
                        home=home*(1-w)+outlet*w;
                    } else {
                        int context=times[other]+1<times[our];
                        V ref=context?theirPoint:ownPoint;
                        V fitted=away_home(preferredHome[i-2][context],ref);
                        V normal=away_home(9,theirPoint);
                        double w=homeTrust[i-2][context];
                        home=normal*(1-w)+fitted*w;
                        if(alternate) {
                            double dist=W-theirPoint.x;
                            double depth=limit(0.10*dist+165,360,1350);
                            home={W-depth,MID+(theirPoint.y-MID)*depth/std::max(900.,dist)};
                        }
                    }
                    a=accelerate((home-pl[i].pos)*0.14-pl[i].vel*0.95);
                }
                act[i].ax=int(i<2?a.x:-a.x); act[i].ay=int(a.y);
            }
        }
        if(recovery) for(int i=0;i<4;i++)
            recovery->accel[i]={double(i<2?act[i].ax:-act[i].ax),double(act[i].ay)};
        int goal=forecast_step(g,act);
        if(goal>=0) return goal==0 ? 1.06-step*0.002 : -1.05;
    }
    return off.base-0.10;
}

// At the second touch there may be no shot yet. Try several different outlets
// and allow a third player-ball contact to supply the finish.
double following_play(const Recovery& rec) {
    int owner=rec.owner;
    Offer options[144];
    int count=0;
    double best=rec.finish*1.06-0.06;
    if(best>0.98) return best;
    auto sample=[&](Kick k) {
        Offer& off=options[count++];
        off.k=k; off.base=kick_value(k,owner,off);
        best=std::max(best,off.shot);
    };
    int stride=rolloutFrames>480?24:16;
    for(int power : {185,315,458,625,800}) for(int a=0;a<360;a+=stride)
        sample(polar[power][a]);
    Player mate=p[owner^1];
    for(int n : {5,11,18}) {
        V d=mate.pos+mate.vel*glide[n]-ball.pos();
        sample(vector_kick(d,int(limit(d.len()/(0.93*n),100,800))));
    }
    std::sort(options,options+count,[](const Offer& a,const Offer& b){return a.base>b.base;});
    V tested[3];
    int ntest=0;
    int limitTests=rolloutFrames>640?0:rolloutFrames>460?1:3;
    for(int j=0;j<count && ntest<limitTests;j++) {
        const Offer& off=options[j];
        if(off.receiver<0 || off.safe<0.34) continue;
        bool similar=false;
        for(int u=0;u<ntest;u++) if((tested[u]-off.point).sq()<950*950) similar=true;
        if(similar) continue;
        tested[ntest++]=off.point;
        best=std::max(best,0.28*off.base+0.72*continuation(off,owner,rec.game));
    }
    return std::max(best,0.77*options[0].base-0.04);
}

// Taking a touch without kicking leaves the foot available on the next frame.
// Search short carries, including the first-step acceleration that creates them.
void consider_carries(int who,const soccer::Game& initial,Choice& pick) {
    if(pick.value>1.015) return;
    for(int i=2;i<4;i++) if(!p[i].cd && (p[i].pos-ball.pos()).sq()<=250000) return;
    V bestRun;
    double best=pick.value;
    struct Carry { Recovery next; double rank=-2,safe=0; V move; };
    Carry cases[12];
    for(int mode=0;mode<12;mode++) {
        static constexpr int angles[]={0,28,55,90,140,180,220,270,305,332};
        soccer::Game g=initial;
        V first;
        double nearest=1e6;
        for(int n=1;n<=7;n++) {
            if(deadline && g.t>=remaining) break;
            V q{double(g.bx),double(g.by)},bv{double(g.bvx),double(g.bvy)};
            Player carrier=read_player(g,who);
            V drive;
            if(mode<10) drive=fullRun[angles[mode]];
            else if(mode==10) drive=accelerate(q+bv*2.7-carrier.pos-carrier.vel*2.7);
            else drive=accelerate(carrier.vel*(-0.8));
            if(n==1) first=drive;
            soccer::Action act[4];
            act[who].ax=int(drive.x); act[who].ay=int(drive.y);
            int front=2;
            double close=1e20;
            for(int i=2;i<4;i++) {
                Player z=read_player(g,i);
                double dist=(z.pos+z.vel*4.0-q-bv*3.0).len();
                if(dist<close) { close=dist; front=i; }
            }
            for(int i=0;i<4;i++) if(i!=who) {
                Player z=read_player(g,i);
                V a;
                if(n==1) a=lastAccel[i];
                else if(i==front) a=accelerate(q+bv*3.5-z.pos-z.vel*3.8);
                else {
                    double dist=i<2?q.x:W-q.x;
                    double x=limit(150+0.16*dist,420,1900);
                    V home{i<2?x:W-x, MID+(q.y-MID)*x/std::max(950.,dist)};
                    a=accelerate((home-z.pos)*0.14-z.vel*0.95);
                }
                act[i].ax=int(i<2?a.x:-a.x); act[i].ay=int(a.y);
            }
            int goal=forecast_step(g,act);
            if(goal>=0) {
                if(goal==0 && nearest>100 && 1.08-n*0.005>best) {
                    best=1.08-n*0.005; bestRun=first;
                }
                break;
            }
            q={double(g.bx),double(g.by)};
            bool challenged=false;
            for(int i=2;i<4;i++) {
                Player z=read_player(g,i);
                if(!z.cd && (z.pos-q).sq()<=250000) challenged=true;
                nearest=std::min(nearest,enemy_gap(i,n,q,false));
            }
            if(challenged || nearest<-400) break;
            carrier=read_player(g,who);
            if((q-carrier.pos).sq()>250000) continue;
            double s=finish_value(g,who);
            double field=0.40+(q.x-6000)*0.000042-time_cost(q,remaining-int(g.t));
            double safety=chance((nearest+150)/510);
            double future=std::max(field,0.97*s-0.035);
            double v=safety*future+(1-safety)*handover(q)-0.012*n-0.042;
            if(v>best) {best=v; bestRun=first;}
            double potential=v+0.055*limit((q.x-ball.x)/850.,-1,1);
            if(safety>0.70 && potential>cases[mode].rank) {
                auto& c=cases[mode];
                c.rank=potential;c.safe=safety;c.move=first;
                c.next.game=g;c.next.owner=who;c.next.at=n;
                c.next.finish=s;
                for(int i=0;i<4;i++) c.next.accel[i]={double(i<2?act[i].ax:-act[i].ax),double(act[i].ay)};
            }
        }
    }
    std::sort(cases,cases+12,[](const Carry& a,const Carry& b){return a.rank>b.rank;});
    std::array<V,4> original;
    std::copy(lastAccel,lastAccel+4,original.begin());
    bool opening=kickoff;
    V checked[3];int used=0;
    for(const Carry& c:cases) {
        if(used==3 || c.next.owner<0 || rolloutFrames>630) break;
        V at{double(c.next.game.bx),double(c.next.game.by)};
        bool duplicate=false;
        for(int j=0;j<used;j++) if((checked[j]-at).sq()<150*150) duplicate=true;
        if(duplicate) continue;
        checked[used++]=at; kickoff=false; install(c.next.game,c.next.accel);
        double after=following_play(c.next);
        double v=c.safe*(0.028+0.98*after)+(1-c.safe)*handover(at)-0.010*c.next.at-0.028;
        if(v>best) {best=v;bestRun=c.move;}
    }
    if(used) {kickoff=opening; install(initial,original);}
    if(best>pick.value) pick={{0,0},best,bestRun};
}
Choice select_kick(int shooter) {
    rolloutFrames=0;
    Choice flowing;
    if(ball.vx!=0 || ball.vy!=0) {
        Route flight; flight.predict(ball);
        if(flight.goal>0 && flight.end<=remaining) {
            for(int angle=0;angle<360;angle+=45) {
                V a=fullRun[angle];
                double value=rate_finish(shooter,{ball.vx,ball.vy},a)+0.004;
                if(value>flowing.value) flowing={{0,0},value,a};
            }
            if(flowing.value>1.085) return flowing;
        }
    }
    Choice clearance=run_out_clock(shooter);
    if(clearance.value>1.4) return clearance;
    Choice direct=shooting_options(shooter);
    if(direct.value>1.073) return direct;
    Choice pick;
    Offer offers[850];
    int size=0;
    auto test=[&](Kick k) {
        Offer& off=offers[size++];
        off.k=k;
        double v=kick_value(k,shooter,off);
        off.base=v;
        if(v>pick.value) pick={k,v,kick_run(shooter,k)};
    };
    for(int y=2620;y<=5380;y+=62) test(vector_kick({double(W-ball.x),double(y-ball.y)},800));
    for(int a=0;a<360;a+=2) test(polar[800][a]);
    for(int speed : {665,535,435,350,275,205,135,65}) for(int a=0;a<360;a+=8) test(polar[speed][a]);
    for(int r=0;r<2;r++) {
        V goal=(V{W,MID}-p[r].pos).unit(),across{-goal.y,goal.x};
        V near=p[(p[r].pos-p[2].pos).sq()<(p[r].pos-p[3].pos).sq()?2:3].pos;
        V away=(p[r].pos-near).unit();
        V directions[]={goal,(goal+across*0.85).unit(),(goal-across*0.85).unit(),
                        p[r].vel.unit(),(goal+away*1.2).unit()};
        for(int n : {6,9,13,18,24}) {
            double glideBall=(1-std::pow(0.97,n))/0.03;
            for(V dir:directions) {
                V q=p[r].pos+p[r].vel*glide[n]+dir*(0.81*travel[n]+330);
                q.x=limit(q.x,250,11750);q.y=limit(q.y,250,7750);
                for(int bank=0;bank<=int(n>=13);bank++) {
                    double wall=ball.y+q.y<H?150:7850;
                    double y=bank ? wall+(wall-q.y)/0.8 : q.y;
                    V delta{q.x-ball.x,y-ball.y};
                    if(delta.len()>glideBall*855) continue;
                    V v=delta*(1./glideBall)+delta.unit()*(0.31*n);
                    test(capped(int(std::round(v.x)),int(std::round(v.y))));
                }
            }
        }
    }
    if(pick.value>1.065) return direct.value>pick.value ? direct : pick;
    std::sort(offers,offers+size,[](const Offer& a,const Offer& b){return a.base>b.base;});
    int used=0;
    constexpr int WIDTH=15;
    Offer plans[WIDTH];
    Recovery leaves[WIDTH];
    double ratings[WIDTH];
    soccer::Game initial=snapshot();
    pick=direct;
    for(int j=0;j<size;j++) {
        const Offer& off=offers[j];
        if(off.shot>pick.value) pick={off.k,off.shot,kick_run(shooter,off.k)};
        if(off.receiver<0 || off.safe<0.32 || used>=WIDTH) continue;
        bool similar=false;
        for(int u=0;u<used;u++) {
            if(plans[u].receiver==off.receiver && (plans[u].point-off.point).sq()<740*740 &&
               std::abs(plans[u].at-off.at)<6) { similar=true; break; }
        }
        if(similar) continue;
        plans[used]=off;
        ratings[used]=0.22*off.base+0.78*continuation(off,shooter,initial,&leaves[used]);
        ++used;
    }
    std::array<V,4> original;
    std::copy(lastAccel,lastAccel+4,original.begin());
    bool wasKickoff=kickoff;
    int order[WIDTH];
    for(int j=0;j<used;j++) order[j]=j;
    std::sort(order,order+used,[&](int a,int b){return ratings[a]>ratings[b];});
    for(int rank=0;rank<std::min(3,used) && rolloutFrames<340;rank++) {
        int j=order[rank];
        if(leaves[j].owner<0 || ratings[j]>0.99) continue;
        V v{double(plans[j].k.x),double(plans[j].k.y)},dir=v.unit(),perp{-dir.y,dir.x};
        for(V shift : {dir*27,dir*(-27),perp*22,perp*(-22)}) {
            V trial=v+shift;
            Offer off; off.k=capped(int(std::round(trial.x)),int(std::round(trial.y)));
            off.base=kick_value(off.k,shooter,off);
            if(off.receiver<0 || off.safe<0.32 || off.base+0.17<plans[j].base) continue;
            Recovery refined;
            double rating=0.22*off.base+0.78*continuation(off,shooter,initial,&refined);
            if(rating>ratings[j]+0.004) {
                plans[j]=off; leaves[j]=refined; ratings[j]=rating;
            }
        }
    }
    std::sort(order,order+used,[&](int a,int b){return ratings[a]>ratings[b];});
    Recovery alternative[WIDTH];
    double altRating[WIDTH]{},robust[WIDTH]{};
    int shortlist=std::min(used,7);
    for(int rank=0;rank<shortlist;rank++) {
        int j=order[rank];
        const Offer& off=plans[j];
        altRating[j]=0.22*off.base+0.78*continuation(off,shooter,initial,&alternative[j],true);
        robust[j]=0.66*ratings[j]+0.34*altRating[j]-0.08*std::abs(ratings[j]-altRating[j]);
    }
    std::sort(order,order+shortlist,[&](int a,int b){return robust[a]>robust[b];});
    for(int rank=0;rank<std::min(shortlist,5);rank++) {
        int j=order[rank];
        const Offer& off=plans[j];
        const Recovery& rec=leaves[j];
        auto evaluate=[&](const Recovery& state,double v) {
            if(state.owner<0) return v;
            kickoff=false; install(state.game,state.accel);
            double after=following_play(state);
            double prob=0.32+0.68*off.safe;
            double longer=prob*(0.055+0.91*after)+(1-prob)*handover(ball.pos())-0.0035*state.at;
            v=0.34*v+0.66*longer;
            double retain=0.32+0.32*off.safe+0.006*std::min(state.at,25)+0.000006*ball.x;
            if(ball.x<2300) retain-=0.13;
            return (1-0.60*protect)*v+0.60*protect*retain;
        };
        double primary=evaluate(rec,ratings[j]);
        const auto& other=alternative[j];
        double alt=altRating[j];
        if(other.owner>=0 && rank<3) alt=evaluate(other,alt);
        else if(rec.owner>=0 && other.owner==rec.owner)
            alt+=0.70*(primary-ratings[j]);
        double v=0.68*primary+0.32*alt-0.065*std::abs(primary-alt);
        if constexpr (ranked_cmm::weight>0) {
            if(rank<ranked_cmm::max_reranked && rec.owner>=0 && v<0.99) {
                double learned=ranked_cmm::continuation_value(rec.game,remaining,score,against);
                v+=ranked_cmm::weight*off.safe*learned;
            }
        }
        if(v>pick.value) {
            int receiver=rec.owner>=0?rec.owner:off.receiver;
            int at=rec.owner>=0?rec.at:off.at;
            pick={off.k,v,{},receiver,at};
            if(receiver==(shooter^1) && off.receiver==receiver) {
                pick.receivingPoint=off.point;pick.receivingTime=off.at;
            }
        }
    }
    kickoff=wasKickoff; install(initial,original);
    pick.run=kick_run(shooter,pick.kick);
    if(pick.value<-1) pick={offers[0].k,offers[0].base,kick_run(shooter,offers[0].k)};
    consider_carries(shooter,initial,pick);
    return flowing.value>pick.value?flowing:pick;
}

struct Contest {
    Kick kick{},net{};
    V run{};
    bool two=false;
};
Kick capped(int x,int y) {
    int d=int(std::sqrt(double(x*x+y*y)));
    if(d>800) { x=x*800/d; y=y*800/d; }
    return {x,y};
}
Contest contest(int who,int opponent) {
    soccer::Game real=snapshot(),reversed=real;
    std::array<V,4> original,turn;
    for(int i=0;i<4;i++) {
        int j=i^2;
        original[i]=lastAccel[i]; turn[i]={-lastAccel[j].x,lastAccel[j].y};
        reversed.px[i]=W-real.px[j]; reversed.py[i]=real.py[j];
        reversed.pvx[i]=-real.pvx[j]; reversed.pvy[i]=real.pvy[j];
        reversed.cd[i]=real.cd[j];
    }
    reversed.bx=W-real.bx; reversed.bvx=-real.bvx;
    bool closing=deadline;deadline=false;
    install(reversed,turn);
    int theirId=opponent^2;
    Offer opts[175];
    int cnt=0;
    auto scout=[&](Kick k) {
        Offer& o=opts[cnt++]; o.k=k; o.base=kick_value(k,theirId,o);
    };
    for(int power:{230,420,600,800}) for(int ang=0;ang<360;ang+=12)
        scout(polar[power][ang]);
    for(int y=2550;y<=5480;y+=170)
        scout(vector_kick({W+140.-ball.x,y-double(ball.y)},800));
    std::sort(opts,opts+cnt,[](const Offer& a,const Offer& b){return a.base>b.base;});
    install(real,original);deadline=closing;
    struct Hypothesis { Kick k; double weight; };
    Hypothesis enemy[10];
    int hypotheses=0;
    auto add=[&](Kick k,double weight) {
        for(int n=0;n<hypotheses;n++) {
            int x=enemy[n].k.x-k.x,y=enemy[n].k.y-k.y;
            if(x*x+y*y<130*130) { enemy[n].weight+=weight; return; }
        }
        enemy[hypotheses++]={k,weight};
    };
    // Diverse high-rated kicks, plus straight clearances that are hard to lose.
    for(int j=0;j<cnt && hypotheses<4;j++) {
        Kick k{-opts[j].k.x,opts[j].k.y};
        bool fresh=true;
        for(int n=0;n<hypotheses;n++) {
            int dx=enemy[n].k.x-k.x,dy=enemy[n].k.y-k.y;
            if(dx*dx+dy*dy<210*210) fresh=false;
        }
        if(fresh) add(k,hypotheses==0?3.0:1.15);
    }
    add(vector_kick(V{0,MID}-ball.pos(),800),2.2);
    add({-800,0},1.4); add({-580,-545},0.65); add({-580,545},0.65);
    add({0,0},0.60);
    bool both=!p[who^1].cd && (p[who^1].pos-ball.pos()).sq()<=250000;
    int friendlyCount=both?2:1;
    bool twoEnemy=!p[opponent^1].cd && (p[opponent^1].pos-ball.pos()).sq()<=250000;
    int active=twoEnemy?2:1;
    double best=-1e8;
    Contest result;
    if(both) p[who^1].cd=6;
    auto test=[&](Kick own) {
        double avg=0,total=0,worst=2;
        Kick likely{};
        for(int n=0;n<hypotheses;n++) {
            Kick e=enemy[n].k;
            bool fires=e.x || e.y;
            p[opponent].cd=fires?6:0;
            if(twoEnemy) p[opponent^1].cd=fires?6:0;
            Kick net=capped(friendlyCount*own.x+active*e.x,friendlyCount*own.y+active*e.y);
            if(n==0) likely=net;
            Offer off;
            double v=kick_value(net,who,off);
            v+=0.09*net.x/800.;
            worst=std::min(worst,v); avg+=enemy[n].weight*v; total+=enemy[n].weight;
        }
        double caution=0.21+0.21*limit((6500.-ball.x)/6500.,0,1);
        double score=(1-caution)*avg/total+caution*worst;
        if(score>best) { best=score; result={own,likely,kick_run(who,likely),both}; }
    };
    for(int power:{400,650,800}) for(int ang=0;ang<360;ang+=9)
        test(polar[power][ang]);
    for(int n=0;n<hypotheses;n++) {
        Kick e=enemy[n].k;
        for(int y=2770;y<=5220;y+=310) {
            Kick want=vector_kick({W+160.-ball.x,y-double(ball.y)},800);
            test(capped((want.x-active*e.x)/friendlyCount,(want.y-active*e.y)/friendlyCount));
        }
    }
    install(real,original);
    return result;
}

struct ShotLane {
    V points[33];
    int length;
    bool bank;
    Kick initial;
};
// Cover the strongest open shots from the opponent's projected first touch.
// The waiting move is fixed until the ball leaves their foot. Every line may
// then be met with a different, maximally accelerated run.
V cover(int i,V origin,int release,V guard) {
    release=std::max(0,release);
    if(release>19 || origin.x<80) return settle(i,guard);
    ShotLane lanes[94];
    int count=0;
    auto add_lane=[&](Kick k,bool bank,bool screen) {
        if(count>=94) return;
        Ball s{int(origin.x),int(origin.y),k.x,k.y};
        ShotLane& lane=lanes[count];
        for(int n=1;n<=31;n++) {
            int goal=advance(s);
            lane.points[n-1]=s.pos();
            if(!goal) continue;
            if(goal!=-1) return;
            if(screen) for(int j=0;j<count;j++) {
                const Kick& old=lanes[j].initial;
                int dx=k.x-old.x,dy=k.y-old.y;
                if(dx*dx+dy*dy<43*43 && std::abs(n-lanes[j].length)<=1) return;
            }
            lane.bank=bank;lane.length=n;lane.initial=k;
            ++count;
            return;
        }
    };
    for(int bank=-1;bank<=1;bank++) {
        double wall=bank<0?150:7850;
        for(int target=2640;target<=5360;target+=160) {
            double y=bank ? wall+(wall-target)/0.8 : target;
            Kick k=vector_kick({-origin.x,y-origin.y},800);
            add_lane(k,bank!=0,false);
        }
    }
    if(origin.x<5100 && std::abs(origin.y-MID)>650) {
        for(int a=0;a<360;a+=6) add_lane(polar[800][a],true,true);
        for(int a=66;a<=294;a+=9) add_lane(polar[650][a],false,true);
    }
    if(!count) return settle(i,guard);
    V take=settle(i,guard);
    double best=1e20;
    auto consider=[&](V to) {
        Player z=p[i];
        V first;
        for(int u=0;u<=release;u++) {
            V a=accelerate((to-z.pos)*0.14-z.vel*0.95);
            if(u==0) first=a;
            z.vel=z.vel+a; z.pos=z.pos+z.vel;
            if(z.pos.x<300 || z.pos.x>11700) z.vel.x=0;
            if(z.pos.y<300 || z.pos.y>7700) z.vel.y=0;
            z.pos.x=limit(z.pos.x,300,11700); z.pos.y=limit(z.pos.y,300,7700);
            z.vel=z.vel*0.9;
        }
        V centers[32];
        for(int j=0;j<32;j++) {
            centers[j]=z.pos+z.vel*glide[j];
            centers[j].x=limit(centers[j].x,300,11700);
            centers[j].y=limit(centers[j].y,300,7700);
        }
        double highest=-1e20,avg=0;
        for(int l=0;l<count;l++) {
            const ShotLane& lane=lanes[l];
            double clearance=1e6;
            for(int j=0;j<lane.length;j++) {
                V q=lane.points[j];
                double radius=travel[j]+(j+1==lane.length?450:485);
                double d2=(centers[j]-q).sq();
                if(d2<=(radius-305)*(radius-305)) {clearance=-305; break;}
                double g=std::sqrt(d2)-radius;
                clearance=std::min(clearance,g);
            }
            double danger=limit(clearance+165,-140,2100);
            if(lane.bank) danger=0.92*danger-25;
            highest=std::max(highest,danger);
            avg+=danger;
        }
        double value=0.64*highest+0.36*avg/count
            +0.041*(z.pos+z.vel*3.3-guard).len()+0.045*z.vel.len();
        if(value<best) { best=value; take=first; }
    };
    consider(guard);
    for(double ratio : {0.05,0.17,0.32,0.52,0.73}) {
        double x=limit(origin.x*ratio,320,5400);
        double y=MID+(origin.y-MID)*x/std::max(350.0,origin.x);
        for(double offset : {-630.,0.,630.}) consider({x,limit(y+offset,420,7580)});
    }
    if(origin.x<5500) {
        V aim=(V{0,3000}-origin).unit()+(V{0,5000}-origin).unit();
        if(aim.x<-0.01) for(double x : {315.,660.,1180.}) {
            x=std::min(x,std::max(315.,origin.x*0.75));
            double y=origin.y+(x-origin.x)*aim.y/aim.x;
            consider({x,limit(y,950,7050)});
        }
    }
    consider(p[i].pos);
    return take;
}

// A tackle and a save happen after movement. For the last step into contact,
// compare actual leg and shoulder deflections using one exact referee step.
V contact_move(int who,V planned) {
    V nextBall=ball.pos()+V{double(ball.vx),double(ball.vy)};
    V nextBody=p[who].pos+p[who].vel;
    if((nextBall-nextBody).sq()>690*690) return planned;
    for(int i=2;i<4;i++) if(!p[i].cd && (p[i].pos-ball.pos()).sq()<=250000) return planned;
    soccer::Game initial=snapshot();
    soccer::Action act[4];
    for(int i=0;i<4;i++) {
        act[i].ax=int(i<2?lastAccel[i].x:-lastAccel[i].x);
        act[i].ay=int(lastAccel[i].y);
    }
    V bestMove=planned;
    double best=-1e9;
    auto test=[&](V a) {
        soccer::Game g=initial;
        act[who].ax=int(a.x); act[who].ay=int(a.y);
        int goal=forecast_step(g,act);
        double value=0;
        if(goal>=0) value=goal==0?8:-8;
        else {
            Ball b{int(g.bx),int(g.by),int(g.bvx),int(g.bvy)};
            Player z[4];
            double times[4]={32,32,32,32};
            V points[4]={b.pos(),b.pos(),b.pos(),b.pos()};
            for(int i=0;i<4;i++) z[i]=read_player(g,i);
            int line=0,ends=0;
            double redGap=1e5,blueGap=1e5;
            for(int j=0;j<=29;j++) {
                for(int i=0;i<4;i++) {
                    V center=z[i].pos+z[i].vel*glide[j];
                    center.x=limit(center.x,300,11700); center.y=limit(center.y,300,7700);
                    double d=(b.pos()-center).len()-travel[j]-500;
                    if(i<2) blueGap=std::min(blueGap,d); else redGap=std::min(redGap,d);
                    if(times[i]>31 && j>=z[i].cd && d<=0) {
                        times[i]=j-0.45*limit(-d/330,0,1); points[i]=b.pos();
                    }
                }
                line=advance(b); ends=j+1;
                if(line || (times[0]<31 && times[1]<31 && times[2]<31 && times[3]<31)) break;
            }
            int ours=times[0]<=times[1]?0:1;
            double us=times[ours],op=std::min(times[2],times[3]);
            double adv=limit((op-us)/5,-1,1);
            value=0.52*adv-0.027*std::min(us,20.0)
                +0.000045*points[ours].x;
            if(us<=0 && op>0) {
                value+=0.76;
                if(op>1.5) value+=0.50*std::max(0.,finish_value(g,ours));
            }
            if(op<=0 && us>0) value-=0.78;
            if(line==-1 && us>=ends) value-=2.4+0.001*limit(blueGap,0,600);
            if(line==1 && op>=ends) value+=2.4+0.001*limit(redGap,0,600);
        }
        value-=0.00175*(a-planned).len();
        if(value>best) {best=value;bestMove=a;}
    };
    test(planned);
    test({0,0});
    for(int a=0;a<360;a+=15) test(fullRun[a]);
    return bestMove;
}

struct Outgoing {
    V points[29];
    double control[29]{};
    int length=0,goal=0;
    double nominal=0;
    Kick kick;
};
using WaitingCenters=std::array<std::array<V,30>,2>;
void waiting_centers(WaitingCenters& out,int i,V a) {
    for(int n=1;n<=29;n++) {
        V c=p[i].pos+(p[i].vel+a)*glide[n];
        out[i][n]={limit(c.x,300,W-300),limit(c.y,300,H-300)};
    }
}
double danger(const Outgoing& path,const WaitingCenters& c) {
    double margin=1e5, value=-0.4;
    for(int j=0;j<path.length;j++) {
        V q=path.points[j];
        double d=std::min((q-c[0][j+1]).sq(),(q-c[1][j+1]).sq());
        margin=std::min(margin,std::sqrt(d)-travel[j]-495);
        if(path.control[j]>0) {
            double prob=chance((margin+125)/620);
            double v=prob*path.control[j]-(1-prob)*0.21;
            value=std::max(value,v);
        }
        if(margin<-790) return value;
    }
    if(path.goal==-1) {
        double prob=chance((margin+100)/590);
        value=std::max(value,prob*(1.11-0.002*path.length)-(1-prob)*0.13);
    }
    return value;
}
// Our first step must be chosen before their kick is revealed. Compare the
// two defenders' moves jointly across shots, dribbles, and passes.
void defend_release(int kicker,int chaser,V moves[2]) {
    Outgoing paths[250];
    int size=0;
    WaitingCenters c;
    for(int i=0;i<2;i++) waiting_centers(c,i,moves[i]);
    auto add=[&](Kick k) {
        Outgoing& path=paths[size++];
        path.kick=k;
        Ball s{ball.x,ball.y,k.x,k.y};
        int first=100;
        for(int n=1;n<=29;n++) {
            s.x+=s.vx; s.y+=s.vy;
            if(n==1) first_touch(s,kicker,lastAccel[kicker]);
            path.goal=walls(s);
            if(path.goal) break;
            V q=s.pos();
            path.points[path.length++]=q;
            for(int i=2;i<4;i++) {
                if(n<(i==kicker?6:p[i].cd) || n>first+3) continue;
                if(gap(i,n,q)<-25) {
                    first=std::min(first,n);
                    path.control[n-1]=0.29+0.000037*(W-q.x)-0.0025*n
                                      +0.05*chance((3000-q.x)/1600);
                }
            }
        }
        path.nominal=danger(path,c);
    };
    for(int bank=-1;bank<=1;bank++) {
        double wall=bank<0?150:7850;
        for(int y=2530;y<5500;y+=190) {
            double to=bank ? wall+(wall-y)/0.8:y;
            add(vector_kick({-double(ball.x)-160,to-ball.y},800));
        }
    }
    for(int a=0;a<360;a+=6) add(polar[800][a]);
    for(int speed:{210,350,520,670}) for(int a=0;a<360;a+=12) add(polar[speed][a]);
    int rank[250];
    for(int j=0;j<size;j++) rank[j]=j;
    std::sort(rank,rank+size,[&](int a,int b){return paths[a].nominal>paths[b].nominal;});
    int selected[30],count=0;
    for(int j=0;j<size && count<30;j++) {
        const Outgoing& row=paths[rank[j]];
        bool duplicate=false;
        for(int u=0;u<count;u++) {
            Kick k=paths[selected[u]].kick;
            int dx=k.x-row.kick.x,dy=k.y-row.kick.y;
            if(dx*dx+dy*dy<75*75) {duplicate=true;break;}
        }
        if(!duplicate) selected[count++]=rank[j];
    }
    for(int who : {chaser,chaser^1}) {
        V base=moves[who],take=base;
        double lowest=1e9;
        auto test=[&](V a) {
            waiting_centers(c,who,a);
            double maxRisk=-1e9,mean=0,normalizer=0;
            for(int u=0;u<count;u++) {
                const Outgoing& row=paths[selected[u]];
                double risk=danger(row,c);
                maxRisk=std::max(maxRisk,risk);
                double w=1./(3+u);
                mean+=w*risk; normalizer+=w;
            }
            double loss=0.61*maxRisk+0.39*mean/normalizer+0.00023*(a-base).len();
            if(loss<lowest) {lowest=loss;take=a;}
        };
        test(base); test({0,0});
        for(int d=0;d<360;d+=24) test(fullRun[d]);
        moves[who]=take;
        waiting_centers(c,who,take);
    }
}

void drift_player(Player& z,V a) {
    z.vel=z.vel+a; z.pos=z.pos+z.vel;
    if(z.pos.x<300 || z.pos.x>W-300) z.vel.x=0;
    if(z.pos.y<300 || z.pos.y>H-300) z.vel.y=0;
    z.pos.x=limit(z.pos.x,300,W-300); z.pos.y=limit(z.pos.y,300,H-300);
    z.vel=z.vel*0.9;
}
// Choose a run that the ball carrier can actually find with a pass. The
// arrival point depends on the runner's momentum and the time of the kick.
V outlet_target(int carrier,const Intercept it[4],V usual) {
    int runner=carrier^1, f=it[carrier].t;
    if(f>20 || std::min(it[2].t,it[3].t)<f+2) return usual;
    V source=it[carrier].point;
    int presser=it[2].t<=it[3].t?2:3;
    Player defenders[2]={p[2],p[3]};
    for(int j=0;j<2;j++) {
        Player& z=defenders[j];
        for(int t=0;t<f;t++) {
            V a;
            if(j+2==presser) {
                int left=std::clamp(it[presser].aim-t,2,N);
                a=accelerate(it[presser].point-z.pos-z.vel*glide[left]);
            } else {
                double dist=W-source.x;
                double depth=limit(160+0.17*dist,420,2350);
                V to{W-depth,MID+(source.y-MID)*depth/std::max(950.,dist)};
                double trust=homeTrust[j][1];
                to=to*(1-trust)+away_home(preferredHome[j][1],source)*trust;
                a=accelerate((to-z.pos)*0.14-z.vel*0.95);
            }
            drift_player(z,a);
        }
    }
    double ballTravel[22]={};
    V coverCenters[2][22];
    for(int n=1;n<=21;n++) {
        ballTravel[n]=1+0.97*ballTravel[n-1];
        for(int j=0;j<2;j++) {
            V c=defenders[j].pos+defenders[j].vel*glide[n];
            coverCenters[j][n]={limit(c.x,300,W-300),limit(c.y,300,H-300)};
        }
    }
    V chosen=usual;
    double best=-1e10;
    auto try_run=[&](V to) {
        Player z=p[runner];
        double value=-1e6;
        for(int n=1;n<=f+20;n++) {
            drift_player(z,accelerate((to-z.pos)*0.14-z.vel*0.95));
            int d=n-f;
            if(d!=5 && d!=8 && d!=11 && d!=15 && d!=20) continue;
            V delta=z.pos-source;
            double speed=delta.len()/ballTravel[d];
            if(speed<95 || speed>805) continue;
            double margin=1e4;
            for(int j=1;j<=d;j++) {
                V q=source+delta*(ballTravel[j]/ballTravel[d]);
                double dis=std::min((q-coverCenters[0][j]).sq(),(q-coverCenters[1][j]).sq());
                margin=std::min(margin,std::sqrt(dis)-travel[j-1]-488);
            }
            double safe=chance((margin+85)/760.);
            double lane=-1e6;
            for(int gy : {3080,4000,4920}) {
                V goal{W+170.,double(gy)},dir=(goal-z.pos).unit();
                double clear=3e3;
                for(int j=0;j<2;j++) {
                    V rel=coverCenters[j][d]-z.pos;
                    double along=rel.x*dir.x+rel.y*dir.y;
                    if(along<-350 || along>(goal-z.pos).len()+300) continue;
                    clear=std::min(clear,std::abs(rel.x*dir.y-rel.y*dir.x)-0.16*std::max(0.,along));
                }
                lane=std::max(lane,clear);
            }
            double attack=0.30+0.000061*z.pos.x+0.26*chance((lane-450)/1050);
            double leftBehind=std::min(z.pos.x,source.x)-0.47*source.x-830;
            double exposure=0.00014*std::max(0.,leftBehind)*(1+protect);
            double v=safe*attack-(1-safe)*0.32-exposure-0.003*d;
            value=std::max(value,v);
        }
        value-=0.000034*(to-usual).len();
        if(value>best) { best=value; chosen=to; }
    };
    try_run(usual);
    for(double off : {-2500.,-500.,1400.,3200.}) {
        double x=limit(source.x+off,1350,11100);
        for(double y : {1600.,2900.,4200.,5500.,6800.}) try_run({x,y});
    }
    return chosen;
}

V sprint(V dir) {
    double len=dir.len();
    if(len<40) return accelerate(dir);
    V ideal=dir*(40.72/len);
    int x=int(std::round(ideal.x)),y=int(std::round(ideal.y));
    if(x*x+y*y>=41*41) {
        int sx=x-(x>0?1:-1), sy=y-(y>0?1:-1);
        if(sx*sx+y*y<1681 && (x*sx==0 || std::abs(ideal.x-sx)-std::abs(ideal.x-x) <
                               std::abs(ideal.y-sy)-std::abs(ideal.y-y))) x=sx;
        else y=sy;
    }
    x=std::clamp(x,-40,40);y=std::clamp(y,-40,40);
    return {double(x),double(y)};
}
V timed_drive(const Player& z,V target,int time) {
    V center=z.pos+z.vel*glide[std::clamp(time,1,N)];
    center.x=limit(center.x,300,W-300);center.y=limit(center.y,300,H-300);
    return sprint(target-center);
}
V race_move(int who,const Route& path,const Intercept it[4],V nominal) {
    int enemy=it[2].t<=it[3].t?2:3, at=it[who].t;
    if(at<2 || at>18 || it[enemy].t+1<at) return nominal;
    int horizon=std::min(23,at+4);
    soccer::Game initial=snapshot();
    V takes=nominal;
    double best=-1e9;
    auto attempt=[&](int time,V offset,double bend,bool original) {
        V target=path.state[time].pos()+offset;
        soccer::Game g=initial;
        V first;
        double closest=1e6,scoreRun=-1e5;
        for(int n=0;n<horizon;n++) {
            soccer::Action a[4];
            V here{double(g.bx),double(g.by)};
            for(int i=0;i<4;i++) {
                Player z=read_player(g,i);
                V thrust;
                if(i==who) {
                    V q=n<=time ? target:here+V{double(g.bvx),double(g.bvy)};
                    thrust=timed_drive(z,q,time-n);
                    if(n<3 && bend!=0)
                        thrust=sprint(thrust+V{-thrust.y,thrust.x}*bend);
                    if(n==0 && original) thrust=nominal;
                    if(n==0) first=thrust;
                } else if(n==0) thrust=lastAccel[i];
                else if(i==enemy) thrust=timed_drive(z,it[i].point,it[i].aim-n);
                else {
                    bool away=i>=2;
                    double dist=away?W-here.x:here.x;
                    double depth=limit(0.16*dist+210,420,2300);
                    V to{away?W-depth:depth,MID+(here.y-MID)*depth/std::max(900.,dist)};
                    thrust=accelerate((to-z.pos)*0.14-z.vel*0.95);
                }
                a[i].ax=int(i<2?thrust.x:-thrust.x);a[i].ay=int(thrust.y);
            }
            int goal=forecast_step(g,a);
            if(goal>=0) {scoreRun=goal==0?5.5:-5.5; break;}
            here={double(g.bx),double(g.by)};
            bool blue=false,red=false;
            double opposition=1e6,distance=0;
            for(int i=0;i<4;i++) {
                Player z=read_player(g,i);
                double d=(z.pos-here).len();
                if(i==who) distance=d;
                if(i>=2) opposition=std::min(opposition,d);
                if(!z.cd && d<=500) { if(i<2) blue=true; else red=true;}
            }
            closest=std::min(closest,distance);
            if(blue || red) {
                scoreRun=blue ? (red ? 0.67:1.80) : -1.35;
                scoreRun-=0.071*(n+1);
                scoreRun+=0.000045*here.x+0.00020*limit(opposition-500,-50,1200);
                if(blue && !red && distance<=500)
                    scoreRun+=0.34*std::max(0.,finish_value(g,who));
                if(!blue) scoreRun-=0.00027*std::min(distance,2500.);
                break;
            }
        }
        if(scoreRun<-1e4) scoreRun=-2.7-0.00055*std::min(closest,2500.);
        scoreRun-=0.0018*(first-nominal).len();
        if(scoreRun>best) {best=scoreRun;takes=first;}
    };
    attempt(std::min(at,path.end),{},0,true);
    V cross=(it[who].point-p[who].pos).unit();cross={-cross.y,cross.x};
    for(int d=-1;d<=2;d++) {
        int t=std::clamp(at+d,1,path.end);
        attempt(t,{},0,false);
        attempt(t,cross*335,0,false);attempt(t,cross*(-335),0,false);
    }
    int t=std::min(at,path.end);
    attempt(t,{},0.42,false);attempt(t,{},-0.42,false);
    return takes;
}
V clear_lane(int i,const Route& path,V nominal) {
    if(path.goal!=1 || path.end>28) return nominal;
    for(int j=1;j<path.end;j++) for(int e=2;e<4;e++)
        if(gap(e,j,path.state[j].pos())<90) return nominal;
    auto clearance=[&](V a) {
        Player z=p[i];
        double margin=1e6;
        for(int n=1;n<=std::min(8,path.end);n++) {
            drift_player(z,n<=3?a:V{});
            margin=std::min(margin,(path.state[n].pos()-z.pos).len());
        }
        return margin;
    };
    double best=clearance(nominal);
    if(best>575) return nominal;
    V take=nominal;
    for(int angle=0;angle<360;angle+=24) {
        V a=fullRun[angle];
        double v=std::min(655.,clearance(a))-0.40*(a-nominal).len();
        if(v>best) {best=v;take=a;}
    }
    return take;
}

Command decide() {
    simulatedTime=0;
    deadline=remaining<=40 && score<=against;
    protect=score>against ? limit((760.-remaining)/600.+0.28*(score-against-1),0,1):0;
    urgency=score<against ? limit((390.-remaining)/320.,0,1):0;
    make_reach();
    ranked_cmm::observe(snapshot(),tick,score,against);
    Route path; path.predict(ball);
    Intercept it[4];
    for(int i=0;i<4;i++) it[i]=intercept(path,i,p[i].cd);
    forecast_motion(it);
    int shooter=-1;
    if(it[0].t==0) shooter=0;
    if(it[1].t==0 && (shooter<0 || p[1].pos.x<p[0].pos.x)) shooter=1;
    Command a;
    V plannedRun{};
    V receivingRun{};
    bool receivingNow=false;
    int receiver=-1,delay=0;
    if((msg&128) && !kickoff && p[2].cd!=5 && p[3].cd!=5) {
        receiver=(msg>>5)&1;
        delay=(msg&31)-1;
        if(delay<0) receiver=-1;
    }
    if(shooter>=0) {
        int opposing=it[2].t==0?2:it[3].t==0?3:-1;
        Choice shot;
        Kick expected;
        bool both=false;
        if(opposing>=0) {
            Contest c=contest(shooter,opposing);
            shot={c.kick,0,c.run}; expected=c.net; both=c.two;
        } else {
            shot=select_kick(shooter); expected=shot.kick;
        }
        bool kicks=shot.kick.x || shot.kick.y;
        receiver=shot.receiver;delay=shot.delay;
        if(idx!=shooter && receiver==idx && shot.receivingTime>0) {
            receivingRun=run_to(idx,shot.receivingPoint,shot.receivingTime);
            receivingNow=true;
        }
        plannedRun=shot.run;
        if(idx==shooter || both) { a.kx=shot.kick.x; a.ky=shot.kick.y; }
        if(kicks) {
            Ball out=ball; out.vx=expected.x; out.vy=expected.y;
            outgoing_route(path,out,shooter,plannedRun);
            for(int i=0;i<4;i++) {
                int cd=(i==shooter || (i<2 && both) || i==opposing)?6:p[i].cd;
                it[i]=intercept(path,i,cd);
            }
        }
    }
    int chaser=(it[0].t<it[1].t || (it[0].t==it[1].t && it[0].gap<it[1].gap)) ? 0:1;
    if(it[0].t>N && it[1].t>N) chaser=(it[0].gap<it[1].gap)?0:1;
    int opp=it[2].t<=it[3].t?2:3;
    if(path.goal==0 && receiver>=0 && it[receiver].t<=it[chaser].t+2 &&
       it[receiver].t<=it[opp].t+1 && it[receiver].t<=delay+4) chaser=receiver;
    else {
        receiver=-1;
        if(shooter<0 && !kickoff && path.goal==0 && (msg==1 || msg==2)) {
            int previous=msg-1;
            if(it[previous].t<=it[chaser].t+1 && it[previous].t<=it[opp].t+1 &&
               it[previous].t<19) chaser=previous;
        }
    }
    V threat=it[opp].point;
    double backX=limit(0.20*threat.x+200,430,2700);
    if(it[chaser].t+4<it[opp].t) backX=limit(0.37*threat.x,650,4500);
    double backY=MID+(threat.y-MID)*backX/std::max(950.0,threat.x);
    V guard{backX,limit(backY,2830,5170)};
    V support=guard;
    double advantage=it[opp].t-it[chaser].t;
    if(path.goal>=0 && it[chaser].t<=26) {
        V next=it[chaser].point;
        double attack=limit((advantage+1.0+2.1*urgency)/7.0,0,1);
        double x=limit(2100+0.70*next.x,3000,9600);
        x=x*(1-protect)+limit(900+0.50*next.x,2200,6600)*protect;
        double y=limit(MID-0.38*(next.y-MID),2500,5500);
        support=guard*(1-attack)+V{x,y}*attack;
    }
    double homeTime[2];
    for(int i=0;i<2;i++) homeTime[i]=(p[i].pos+p[i].vel*4.0-guard).len();
    int keeper=homeTime[0]<homeTime[1]?0:1;
    bool emergency=path.goal==-1 && it[opp].t>=std::min(path.end,it[chaser].t);
    if(!emergency && chaser==keeper && it[opp].t<=it[keeper].t+2
       && homeTime[keeper^1]>1200 && (it[keeper].point-guard).len()>1000)
        chaser=keeper^1;
    if(path.goal==0 && advantage>=2 && it[chaser].t<=20)
        support=outlet_target(chaser,it,support);
    double transition=exposed_transition(p[2],p[3],it[chaser].point)*(1-0.55*urgency);
    if(path.goal==0 && support.x>guard.x+600) {
        double retreat=0.38*transition;
        support=support*(1-retreat)+guard*retreat;
    }
    auto positional_move=[&](int i) {
      V move;
      if(i==chaser || (emergency && it[i].t<=path.end)) {
        V q=it[i].point;
        if(!emergency && it[opp].t+1<it[i].t) {
            move=contain_runner(p[i],p[opp],threat,it[opp].aim,it[i].t,{0,MID});
        } else move=run_to(i,q,it[i].aim);
      } else {
        double release=path.goal==0 && it[chaser].t<=16 ?
            limit((it[opp].t-it[chaser].t-2.3)/6.,0,1) : 0;
        release*=1-0.50*protect;
        release*=1-0.82*transition;
        V run=settle(i,support);
        if(release>=0.98) move=run;
        else {
            move=cover(i,threat,it[opp].t,support);
            if(release>0) move=accelerate(move*(1-release)+run*release);
        }
      }
      return move;
    };
    V move=positional_move(idx);
    if(shooter<0 && it[opp].t==0) {
        V pair[2];
        pair[idx]=move; pair[idx^1]=positional_move(idx^1);
        defend_release(opp,chaser,pair);
        move=pair[idx];
    }
    if(idx==shooter) move=plannedRun;
    else if(receivingNow && idx==chaser && !emergency) move=receivingRun;
    else if(shooter<0) {
        if(idx==chaser && it[opp].t>0) move=race_move(idx,path,it,move);
        move=contact_move(idx,move);
    }
    if(idx!=shooter) move=clear_lane(idx,path,move);
    a.ax=int(move.x); a.ay=int(move.y);
    a.msg=(receiver==chaser && delay>0)?(128|(receiver<<5)|std::clamp(delay,1,31)):chaser+1;
    return a;
}
} // namespace pitch

int main() {
    using namespace pitch;
    char line[512];
    for(int i=0;i<7;i++) {
        if(!std::fgets(line,sizeof(line),stdin)) return 0;
        if(i==6 && std::sscanf(line,"%d",&idx)!=1) return 0;
    }
    init();
    ranked_cmm::initialize();
    while(std::scanf("%d%d%d%d%d",&tick,&remaining,&score,&against,&msg)==5) {
        if(std::scanf("%d%d%d%d",&ball.x,&ball.y,&ball.vx,&ball.vy)!=4) break;
        for(int i=0;i<4;i++) {
            int x,y,vx,vy,cd;
            if(std::scanf("%d%d%d%d%d",&x,&y,&vx,&vy,&cd)!=5) return 0;
            p[i<2?(i^idx):i]={{double(x),double(y)},{double(vx),double(vy)},cd};
        }
        Command a=decide();
        std::printf("%d %d %d %d %d\n",a.ax,a.ay,a.kx,a.ky,a.msg);
        std::fflush(stdout);
    }
    return 0;
}
