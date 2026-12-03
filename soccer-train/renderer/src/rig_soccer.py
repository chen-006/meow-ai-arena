# -*- coding: utf-8 -*-
"""足球用的体素小人装配：造型、部件层级、材质全部沿用第 13 集 rig.Fighter（格斗身材），只换摆姿势的方式——
格斗是"侧视平面里的前 / 近"，足球是在地面上任意朝向跑，所以手脚方向改成在角色自己的坐标里给（spose.py）。
角色局部坐标：面朝 -Y，+X 是角色的左手边（armA / footA 在 +X）。世界朝向 heading（弧度，0 = +X）→ 绕 Z 转 heading + 90°。"""
import math

from mathutils import Matrix, Quaternion, Vector

import rig as RG
import voxkit as VK

D2R = math.pi / 180.0
LEAN_K = 0.6


class Player(RG.Fighter):
    def __init__(self, key, coll, name, team=None):
        # team：队伍色围脖（voxchars 的 build(team)）。Fighter.__init__ 只认 key，这里先把 build 包一层。
        import voxchars
        if team:
            orig = voxchars.build
            voxchars.build = lambda k, t=None: orig(k, team)
            try:
                super().__init__(key, coll, name)
            finally:
                voxchars.build = orig
        else:
            super().__init__(key, coll, name)
        self.hip_h = self.leg_h
        # 每条腿的"触球点"（腿物体局部坐标，未乘 s）：鞋底往上半格、鞋尖往后 0.3 格、左右居中
        self.toe = {}
        for nm in ("footA", "footB"):
            vs = [v.co for v in self.parts[nm].data.vertices]
            zmin = min(v.z for v in vs)
            low = [v for v in vs if v.z < zmin + 0.6 * VK.U]
            ymin = min(v.y for v in low)
            xs = [v.x for v in low]
            self.toe[nm] = Vector(((min(xs) + max(xs)) / 2.0, ymin + 0.3 * VK.U, zmin + 0.5 * VK.U))
        self.toe_world = {}
        self.reach_err = {}
        self.kc = RG.CHAR_SCALE / 1.4          # 第三轮：人物比例（相对第二轮）；跳起高度、送胯这些绝对长度跟着缩

    def place(self, x, y, heading, p, surface_z=0.0, flash=0.0):
        P, L, U = self.parts, self.rest_loc, VK.U
        s = self.s
        phi = heading + math.pi / 2.0
        lean = p["lean"] * LEAN_K * D2R
        # 脚踩地：竖得更直的那条腿正好碰到地面
        a = min(abs(p["lL"][0]), abs(p["lR"][0])) * D2R
        drop = self.leg_h * (1.0 - math.cos(min(a, 1.4)))
        R_root = Matrix.Rotation(phi, 4, 'Z') @ Matrix.Rotation(lean, 4, 'X')
        sx, sz = p.get("sx", 1.0), p.get("sz", 1.0)
        M_full = Matrix.Translation(Vector((x, y, surface_z + p["dz"] * self.kc))) @ R_root @ Matrix.Diagonal((s * sx, s * sx, s * sz, 1.0))
        self._M_full = M_full
        loc, rot, sc = M_full.decompose()
        self.set_visible(True)
        self.root.location = loc
        self.root.rotation_quaternion = rot
        self.root.scale = (s * sx, s * sx, s * sz)
        hip = Vector((0, 0, -drop * U))
        body = P["body"]
        body.location = L["body"] + hip
        body.rotation_euler = (p["bend"] * LEAN_K * D2R, -p["broll"] * D2R, p["tw"] * D2R)
        R_body = body.rotation_euler.to_matrix()
        hp, hy, hr = p["head"]
        P["head"].rotation_euler = (hp * D2R, hr * D2R, (hy - p["tw"] * 0.7) * D2R)
        for nm, key, side in (("armA", "aL", 1.0), ("armB", "aR", -1.0)):
            ang, sp, st_ = p[key]
            st_ = 1.0 + (st_ - 1.0) * self.arm_k
            ar, sr = ang * D2R, sp * D2R
            fwd, up, out = math.sin(ar) * math.cos(sr), -math.cos(ar) * math.cos(sr), math.sin(sr)
            dw = Vector((side * out, -fwd, up))
            dl = R_body.inverted() @ dw
            ob = P[nm]
            ob.rotation_quaternion = Vector((0, 0, -1)).rotation_difference(dl.normalized())
            ob.scale = (1.0, 1.0, st_)
        reach = {r["leg"]: r for r in p.get("reach", []) if r.get("w", 0.0) > 1e-3}
        Minv = None
        Z = Vector((0, 0, -1))
        for nm, key, side in (("footA", "lL", 1.0), ("footB", "lR", -1.0)):
            ang, sp, st_ = p[key]
            ar, sr = ang * D2R, sp * D2R
            fwd, up, out = math.sin(ar) * math.cos(sr), -math.cos(ar) * math.cos(sr), math.sin(sr)
            dw = Vector((side * out, -fwd, up)).normalized()
            hipL = L[nm] + hip
            c = self.toe[nm]
            k, yaw, d = 1.0, 0.0, dw
            r = reach.get(nm)
            if r is not None:
                # IK：让触球点落到目标（根节点局部坐标里解；方向用不动点迭代，够不着时腿最多拉长 20%）
                if Minv is None:
                    Minv = M_full.inverted()
                tl = Minv @ Vector(r["tgt"])
                w = max(0.0, min(1.0, r["w"]))
                # 送胯：踢球腿那侧的胯往目标方向最多送 6 厘米（转胯），脚才够得着贴身 450～500 的球
                hx = Vector((tl.x - hipL.x, tl.y - hipL.y, 0.0))
                if hx.length > 1e-6:
                    hipL = hipL + hx.normalized() * (0.06 * self.kc / self.s) * w
                yw = side * r.get("yaw", 0.0) * D2R
                qy = Quaternion((0, 0, 1), yw)
                kk = 1.0
                a = tl.copy()
                di = (a - hipL).normalized()
                for it in range(12):
                    di = (a - hipL).normalized()
                    q = Z.rotation_difference(di) @ qy
                    toe = hipL + q @ Vector((c.x, c.y, c.z * kk))
                    a = a + (tl - toe)
                    if it in (3, 7):
                        D = (tl - hipL).length
                        kk = max(0.85, min(1.25, math.sqrt(max(D * D - c.x * c.x - c.y * c.y, 1e-6)) / abs(c.z)))
                d = (dw * (1.0 - w) + di * w).normalized()
                k = 1.0 + (kk - 1.0) * w
                yaw = yw * w
            ob = P[nm]
            q = Z.rotation_difference(d) @ Quaternion((0, 0, 1), yaw)
            ob.rotation_quaternion = q
            ob.scale = (1.0, 1.0, k)
            ob.location = hipL
            tw_ = M_full @ (hipL + q @ Vector((c.x, c.y, c.z * k)))
            self.toe_world[nm] = tuple(tw_)
            if r is not None:
                self.reach_err[nm] = ((tw_ - Vector(r["tgt"])).length, r.get("exact", False), r["w"])
            else:
                self.reach_err.pop(nm, None)
        M = self.model
        hb = max(-0.9, min(1.1, p["hb"]))
        if "hairback" in P:
            P["hairback"].rotation_euler = (-hb * 0.55 * M.hair_swing, 0, 0)
        for nm, sg in (("tailL", 1), ("tailR", -1)):
            if nm in P:
                P[nm].rotation_euler = (-hb * 0.7, sg * (0.04 + max(0, hb) * 0.25), 0)
        if "tail" in P:
            P["tail"].rotation_euler = (M.tail_rest - hb * 0.35, 0, 0.0)
        col = (1.0, 1.0, 1.0, 1.0 - flash)
        for ob in self.objs:
            ob.color = col
        fo = p["face"]
        if fo == "fierce" and "face_fierce" not in P:
            fo = "tight"
        for nm in ("open", "tight", "happy", "fierce"):
            ob = P.get("face_" + nm)
            if ob is not None:
                h = (nm != fo)
                if ob.hide_render != h:
                    ob.hide_render = h
        for fo_ in self.fists.values():
            fo_.hide_render = True
        if self.blob is not None:
            self.blob.hide_render = False
            k = max(0.4, 1.0 - p["dz"] * 1.2)
            self.blob.location = (x, y, surface_z + 0.012)
            self.blob.scale = (1.15 * k * self.kc, 1.15 * k * self.kc, 1.0)
            self.blob.color = (1, 1, 1, max(0.25, 1.0 - p["dz"] * 1.5))

    def head_top(self):
        """头顶（世界坐标），信息栏的名牌挂在这里。"""
        return self._M_full @ Vector((0, 0, self.height / self.s + 0.6 * VK.U))
