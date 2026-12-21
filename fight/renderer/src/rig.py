# -*- coding: utf-8 -*-
"""侧视格斗用的体素小人装配（Blender）。造型沿用 voxchars\\（第 12 集正式形象 v2），只改装配：
  * 层级：root（脚底）→ body（枢轴挪到胯）→ head / 手臂 / 尾巴；root → 两条腿；head → 后发 / 双马尾 / 表情。
  * 手脚的方向在"格斗平面"里给（前 / 上 / 靠镜头），先换算到上身的局部坐标再转，所以身体朝镜头转了 30 度，
    出拳仍然是沿着画面横着打出去的。
  * 姿势字段见 moves.py。ghost=True 建一份半透明自发光的残影（没有描边和表情）。
"""
import math

import bpy
import numpy as np
from mathutils import Matrix, Vector, Quaternion

import voxchars
import voxkit as VK
from geom import MeshBuilder
from scene_lib import hexc, NB, _MATS, _objcol

CHAR_SCALE = 1.4            # 格斗身材（voxfight，M.fighter）：一个方块 0.07 × 1.5 ≈ 10.5 厘米，小人（17 格）连头约 1.8 米
OLD_SCALE = 1.85            # 第 12 集原身材（大头，13 格高）还按原来的 1.85
HEAD_CAM = 14.0             # 头在身体之外再往镜头多转几度（侧视时脸看得清）；moves 的 head[1] 照样叠加
OUTLINE_W = 0.0125
OUTLINE_COL = np.array(hexc("#2E2238"))
VOX_EMIT = 0.16
D2R = math.pi / 180.0
FIST_K_NEW = 0.3           # 格斗身材出拳最远时拳头再放大多少
LEAN_K = 0.5               # 大头小人前倾一点头就甩得很远：姿势表里的前倾 / 弯腰统一打对折


def mat_vox():
    if 'vox' in _MATS:
        return _MATS['vox']
    m = bpy.data.materials.new("M_vox")
    nb = NB(m)
    col = _objcol(nb, nb.out(nb.attr('col'), 'Color'))
    p = nb.principled(col, rough=0.92, spec=0.04, emission=col, emis_strength=VOX_EMIT)
    nb.output(p)
    _MATS['vox'] = m
    return m


def mat_outline():
    if 'outline' in _MATS:
        return _MATS['outline']
    m = bpy.data.materials.new("M_outline")
    nb = NB(m)
    col = _objcol(nb, nb.out(nb.attr('col'), 'Color'))
    em = nb.node("ShaderNodeEmission")
    nb.link(col, em.inputs['Color'])
    em.inputs['Strength'].default_value = 1.0
    nb.output(em)
    m.use_backface_culling = True
    try:
        m.use_backface_culling_shadow = True
    except Exception:
        pass
    _MATS['outline'] = m
    return m


def mat_ghost():
    """残影：物体颜色 = 发光色，物体颜色 alpha = 不透明度。"""
    if 'ghost' in _MATS:
        return _MATS['ghost']
    m = bpy.data.materials.new("M_ghost")
    nb = NB(m)
    oi = nb.node("ShaderNodeObjectInfo")
    a = nb.attr('col')
    col = nb.mix(0.55, nb.out(a, 'Color'), nb.out(oi, 'Color'))
    em = nb.node("ShaderNodeEmission")
    nb.link(col, em.inputs['Color'])
    em.inputs['Strength'].default_value = 1.6
    tr = nb.node("ShaderNodeBsdfTransparent")
    mx = nb.node("ShaderNodeMixShader")
    nb.link(nb.out(oi, 'Alpha'), mx.inputs['Factor'])
    nb.link(tr.outputs[0], mx.inputs[1])
    nb.link(em.outputs[0], mx.inputs[2])
    o = nb.node("ShaderNodeOutputMaterial")
    nb.link(mx.outputs[0], o.inputs['Surface'])
    m.surface_render_method = 'BLENDED'
    m.use_backface_culling = True
    _MATS['ghost'] = m
    return m


def mat_blob():
    if 'blob13' in _MATS:
        return _MATS['blob13']
    m = bpy.data.materials.new("M_blob13")
    nb = NB(m)
    tc = nb.node("ShaderNodeTexCoord")
    sp = nb.sep(nb.out(tc, 'Generated'))
    dx = nb.math('SUBTRACT', sp.outputs['X'], 0.5)
    dy = nb.math('SUBTRACT', sp.outputs['Y'], 0.5)
    d = nb.math('SQRT', nb.math('ADD', nb.math('MULTIPLY', dx, dx), nb.math('MULTIPLY', dy, dy)))
    oi = nb.node("ShaderNodeObjectInfo")
    a = nb.math('MULTIPLY', nb.math('MULTIPLY', nb.smooth(d, 0.5, 0.1), 0.55), nb.out(oi, 'Alpha'))
    df = nb.node("ShaderNodeBsdfDiffuse")
    df.inputs['Color'].default_value = hexc("#22301F")
    tr = nb.node("ShaderNodeBsdfTransparent")
    mx = nb.node("ShaderNodeMixShader")
    nb.link(a, mx.inputs['Factor'])
    nb.link(tr.outputs[0], mx.inputs[1])
    nb.link(df.outputs[0], mx.inputs[2])
    o = nb.node("ShaderNodeOutputMaterial")
    nb.link(mx.outputs[0], o.inputs['Surface'])
    m.surface_render_method = 'BLENDED'
    _MATS['blob13'] = m
    return m


def make_blob(coll, name):
    me = bpy.data.meshes.new(name)
    me.from_pydata([(-0.5, -0.5, 0), (0.5, -0.5, 0), (0.5, 0.5, 0), (-0.5, 0.5, 0)], [], [(0, 1, 2, 3)])
    me.materials.append(mat_blob())
    ob = bpy.data.objects.new(name, me)
    coll.objects.link(ob)
    ob.visible_shadow = False
    return ob


def build_part(part, coll, name, ghost=False):
    d = part.mesh(outline_w=(OUTLINE_W if (part.outline and not ghost) else 0.0))
    mb = MeshBuilder()
    mb.add(d["V"], d["F"], 0, vcolors=d["C"], smooth=False)
    if "OV" in d:
        oc = d["OC"] * 0.2 + OUTLINE_COL * 0.8
        oc[:, 3] = 1.0
        mb.add(d["OV"], d["OF"], 1, vcolors=oc, smooth=False)
    mats = [mat_ghost()] if ghost else [mat_vox(), mat_outline()]
    ob = mb.build(name, mats, coll)
    if ghost:
        ob.visible_shadow = False
    return ob


def arm_n(part):
    zs = [k[2] for k in part.vox]
    return float(max(zs) + 1 - min(zs))


HEAD_KIDS = ("hairback", "tailL", "tailR", "face_open", "face_tight", "face_happy", "face_fierce")
BODY_KIDS = ("armA", "armB", "tail", "head", "prop")       # prop（12-18）：背在身上的长道具（听雨楼主的伞），斜着挂，跟身体走
LEGS = ("footA", "footB")


class Fighter:
    def __init__(self, key, coll, name, ghost=False):
        self.key = key
        self.ghost = ghost
        M = self.model = voxchars.build(key)
        self.color = voxchars.color(key)
        self.fighter = bool(getattr(M, "fighter", False))
        self.s = (CHAR_SCALE if self.fighter else OLD_SCALE) * float(getattr(M, "scale", 1.0))
        self.arm_k = float(getattr(M, "arm_stretch", 1.0))
        self.leg_k = float(getattr(M, "leg_stretch", 1.0))
        self.leg_h = float(M.parts["footA"].pivot[2])
        # 身体的枢轴挪到胯（原来在脚底），弯腰绕胯转
        M.parts["body"].pivot = (0.0, 0.5, self.leg_h)
        zs = [k[2] for k in M.parts["head"].vox]
        self.height = (max(zs) + 1) * VK.U * self.s
        self.root = bpy.data.objects.new(name, None)
        coll.objects.link(self.root)
        self.root.rotation_mode = 'QUATERNION'
        self.parts, self.piv = {}, {}
        for nm, part in M.parts.items():
            if ghost and nm.startswith("face_"):
                continue
            ob = build_part(part, coll, name + "_" + nm, ghost)
            self.parts[nm] = ob
            self.piv[nm] = Vector(part.pivot) * VK.U
        P = self.parts
        for nm, ob in P.items():
            if nm in HEAD_KIDS:
                par = "head"
            elif nm in BODY_KIDS:
                par = "body"
            else:
                par = None
            ob.parent = P[par] if par else self.root
            ob.rotation_mode = 'QUATERNION' if nm in ("armA", "armB", "footA", "footB") else 'XYZ'
            ob.location = self.piv[nm] - (self.piv[par] if par else Vector((0, 0, 0)))
        self.rest_loc = {nm: ob.location.copy() for nm, ob in P.items()}
        # 出拳时手上冒出一个大一号的拳头（只在手臂伸长的那几帧；大头小人的细手臂在侧面很难看清）
        # 格斗身材：拳头本来就有 2 × 2 × 2，只在出拳最远那几帧再放大一点（FIST_K_NEW）；拳头 = 手臂最下面 hand_h 排里
        # 落在肩膀那一列的方块（不带手里拿的东西）
        self.fists = {}
        hh = int(getattr(M, "hand_h", 1))
        for nm in ("armA", "armB"):
            arm = M.parts[nm]
            lo = min(k[2] for k in arm.vox)
            px, py = arm.pivot[0], arm.pivot[1]
            fp = VK.VPart("fist", (px, py, lo + hh / 2.0))
            for (x, y, z), c in arm.vox.items():
                if z < lo + hh and abs(x + 0.5 - px) < hh / 2.0 + 0.01 and abs(y + 0.5 - py) < hh / 2.0 + 0.01:
                    fp.vox[(x, y, z)] = c
                    for d in range(6):
                        if (x, y, z, d) in arm.paint:
                            fp.paint[(x, y, z, d)] = arm.paint[(x, y, z, d)]
            fo = build_part(fp, coll, name + "_fist" + nm[-1], ghost)
            fo.parent = P[nm]
            fo.location = (Vector(fp.pivot) - Vector(arm.pivot)) * VK.U
            fo.hide_render = True
            self.fists[nm] = fo
        self.arm_len = M.arm_len
        self.objs = list(P.values())
        self.vis = True
        self.blob = None if ghost else make_blob(coll, name + "_blob")
        self.hand = {}
        self.foot = {}

    def objs_all(self):
        """第四轮：这个人身上所有网格（身体部件 + 出拳拳头），给人物专用灯光链接用。"""
        return list(self.parts.values()) + list(self.fists.values())

    def set_visible(self, v):
        if v == self.vis:
            return
        self.vis = v
        for ob in self.objs:
            ob.hide_render = not v
        if not v:
            for fo in self.fists.values():
                fo.hide_render = True
            if self.blob is not None:
                self.blob.hide_render = True

    # ------------------------------------------------------------------ 摆姿势
    def apply(self, p, st, surface_z=0.0, color=None, alpha=1.0, wind=(0.0, 0.0)):
        """p：moves.pose() 的结果；st：match.at() 的样子（位置、朝向、速度、转身进度）。"""
        if not st.get("vis", True) or p["sz"] < 0.05:
            self.set_visible(False)
            return
        self.set_visible(True)
        face = st["face"]
        yaw = p["yaw"]
        phi_new = face * (90.0 - yaw)
        tu = st.get("turn")
        if tu is not None:
            phi_old = -face * (90.0 - yaw)
            u = tu * tu * (3 - 2 * tu)
            phi = phi_old + (phi_new - phi_old) * u
            side_face = face if tu >= 0.5 else -face
        else:
            phi = phi_new
            side_face = face
        near_arm, far_arm = ("armB", "armA") if side_face > 0 else ("armA", "armB")
        near_leg, far_leg = ("footB", "footA") if side_face > 0 else ("footA", "footB")
        s = self.s
        U = VK.U
        # 脚踩地：两条腿里竖得更直的那条正好碰到地面
        ln, lf = p["ln"], p["lf"]
        drop = 0.0
        if p["plant"]:
            a = min(abs(ln[0]), abs(lf[0])) * D2R
            drop = self.leg_h * (1.0 - math.cos(min(a, 1.4)))
        pos = Vector((st["x"] + face * p["dx"], st.get("y", 0.0), st["z"] + p["dz"]))     # y：第三轮按座位前后错开一点
        cz = 0.42 * self.height
        R_root = (Matrix.Rotation(-p["spin"] * face * D2R, 4, 'Y') @ Matrix.Rotation(phi * D2R, 4, 'Z') @
                  Matrix.Rotation(p["lean"] * LEAN_K * D2R, 4, 'X'))
        piv = Vector((0, 0, cz))
        # 绕腰转：先把腰挪到原点，转完再放回去
        M_root = (Matrix.Translation(pos) @ Matrix.Translation(piv) @ Matrix.Rotation(-p["spin"] * face * D2R, 4, 'Y') @
                  Matrix.Translation(-piv) @ Matrix.Rotation(phi * D2R, 4, 'Z') @ Matrix.Rotation(p["lean"] * LEAN_K * D2R, 4, 'X'))
        sx, sz = p["sx"], p["sz"]
        S = Matrix.Diagonal((s * sx, s * sx, s * sz, 1.0))
        M_full = M_root @ S
        R_rot = R_root.to_3x3()
        self._apply_parts(p, face, side_face, drop, near_arm, far_arm, near_leg, far_leg, R_rot, wind, st)
        # 躺倒 / 翻滚：按包围盒把最低点抬到地面
        if p["clamp"]:
            zmin = self._lowest(M_full)
            if zmin < surface_z:
                M_full = Matrix.Translation((0, 0, surface_z - zmin)) @ M_full
        loc, rot, sc = M_full.decompose()
        self.root.location = loc
        self.root.rotation_quaternion = rot
        self.root.scale = (s * sx, s * sx, s * sz)
        self._M_full = M_full
        # 颜色 / 闪白 / 残影
        if self.ghost:
            col = tuple(color[:3]) + (alpha,)
        else:
            f = p["flash"]
            col = (1.0, 1.0, 1.0, 1.0 - f)
        for ob in self.objs:
            ob.color = col
        for ob in self.fists.values():
            ob.color = col
        if not self.ghost:
            fo = p["face"]
            if fo == "fierce" and "face_fierce" not in self.parts:
                fo = "tight"
            for nm in ("open", "tight", "happy", "fierce"):
                ob = self.parts.get("face_" + nm)
                if ob is not None:
                    h = (nm != fo)
                    if ob.hide_render != h:
                        ob.hide_render = h
        self._hands(near_arm, far_arm)
        self._feet(near_leg, far_leg)
        rc = p.get("reach")
        if rc and not self.ghost:
            self._reach(rc, st, face, dict(an=near_arm, af=far_arm, ln=near_leg, lf=far_leg))
            self._hands(near_arm, far_arm)
            self._feet(near_leg, far_leg)

    def _reach(self, rc, st, face, names):
        """第三轮：出招那几帧把打出去的那只手 / 脚的长度调到"尖端正好到判定框最远处"。
        rc = (肢体 an/af/ln/lf, 目标距离（米，从身体中线往前）, 权重 0..1)。每个角色手脚长短不同，这样都对得上引擎。"""
        key, D, w = rc
        nm = names.get(key)
        ob = self.parts.get(nm)
        if ob is None or w <= 0.01:
            return
        arm = key in ("an", "af")
        n = ((self.arm_len - 0.3) if arm else (self.leg_h - 0.3)) * VK.U
        W = self._chain(ob, self._M_full)
        base = W @ Vector((0, 0, 0))
        tip = W @ Vector((0, 0, -n))
        x0 = st["x"]
        f0, f1 = face * (base.x - x0), face * (tip.x - x0)
        if f1 - f0 < 0.12:
            return
        want = f1 + (D - f1) * w
        k = max(0.7, min(1.9 if arm else 2.2, (want - f0) / (f1 - f0)))
        sz = ob.scale[2] * k
        ob.scale = (1.0, 1.0, sz)
        fist = self.fists.get(nm)
        if fist is not None and self.fighter:
            kk = 1.0 + FIST_K_NEW * max(0.0, min(1.0, (sz - 1.08) / 0.2))
            fist.hide_render = kk < 1.04 or not self.vis
            fist.scale = (kk, kk, kk / sz)

    def _feet(self, near_leg, far_leg):
        """脚尖（第三轮：量踢腿伸到多远，和判定框对照）。"""
        n = (self.leg_h - 0.3) * VK.U
        out = {}
        for k, nm in (("near", near_leg), ("far", far_leg)):
            ob = self.parts[nm]
            W = self._chain(ob, self._M_full)
            out[k] = W @ Vector((0, 0, -n))
        self.foot = out

    def _apply_parts(self, p, face, side_face, drop, near_arm, far_arm, near_leg, far_leg, R_rot, wind, st):
        P, L, U = self.parts, self.rest_loc, VK.U
        bdz = p["bdz"] * U
        hip = Vector((0, 0, -drop * U))
        body = P["body"]
        body.location = L["body"] + hip + Vector((0, 0, bdz))
        tw = p["tw"] * side_face
        body.rotation_euler = (p["bend"] * LEAN_K * D2R, -p["broll"] * side_face * D2R, tw * D2R)
        R_body = R_rot @ body.rotation_euler.to_matrix()
        hp, hy, hr = p["head"]
        if "head" in P:
            hc = HEAD_CAM if self.fighter else 0.0
            P["head"].rotation_euler = (hp * D2R, hr * side_face * D2R, (hy * side_face - tw * 0.85 - hc * side_face) * D2R)
        # 手臂
        for nm, key, near in ((near_arm, "an", True), (far_arm, "af", False)):
            a, sp, st_ = p[key]
            st_ = 1.0 + (st_ - 1.0) * self.arm_k
            ar, sr = a * D2R, sp * D2R
            fwd, up, side = math.sin(ar) * math.cos(sr), -math.cos(ar) * math.cos(sr), math.sin(sr)
            dw = Vector((face * fwd, -(side if near else -side), up))
            dl = R_body.inverted() @ dw
            ob = P[nm]
            ob.rotation_quaternion = Vector((0, 0, -1)).rotation_difference(dl.normalized())
            ob.scale = (1.0, 1.0, st_)
            fist = self.fists.get(nm)
            if fist is not None:
                if self.fighter:
                    k = 1.0 + FIST_K_NEW * max(0.0, min(1.0, (st_ - 1.08) / 0.2))
                else:
                    k = 1.0 + 0.55 * max(0.0, min(1.0, (st_ - 1.15) / 0.4))
                fist.hide_render = k < 1.04 or not self.vis
                fist.scale = (k, k, k / st_)
        # 腿
        for nm, key, near in ((near_leg, "ln", True), (far_leg, "lf", False)):
            a, sp, st_ = p[key]
            st_ = 1.0 + (st_ - 1.0) * self.leg_k
            ar, sr = a * D2R, sp * D2R
            fwd, up, side = math.sin(ar) * math.cos(sr), -math.cos(ar) * math.cos(sr), math.sin(sr)
            dw = Vector((face * fwd, -(side if near else -side), up))
            dl = R_rot.inverted() @ dw
            ob = P[nm]
            ob.rotation_quaternion = Vector((0, 0, -1)).rotation_difference(dl.normalized())
            ob.scale = (1.0, 1.0, st_)
            ob.location = L[nm] + hip
        # 头发、尾巴：速度带来的甩动 + 姿势自带的
        vf = st.get("vx", 0.0) * face
        vz = st.get("vz", 0.0)
        hb = max(-0.9, min(1.1, p["hb"] + vf * 2.2 - vz * 1.6 + wind[0]))
        hs = p["hs"] + wind[1]
        M = self.model
        if "hairback" in P:
            P["hairback"].rotation_euler = (-hb * 0.55 * M.hair_swing, 0, hs * 0.5)
        for nm, sg in (("tailL", 1), ("tailR", -1)):
            if nm in P:
                P[nm].rotation_euler = (-hb * 0.7, sg * (0.04 + max(0, hb) * 0.25), hs * 0.4)
        if "prop" in P:                                  # 12-18：静止角度由角色文件给（弧度 xyz），跑跳时轻轻晃
            r = getattr(M, "prop_rest", (0.0, 0.0, 0.0))
            P["prop"].rotation_euler = (r[0] - hb * 0.10, r[1] + hs * 0.10, r[2])
        if "tail" in P:
            P["tail"].rotation_euler = (M.tail_rest - hb * 0.35, 0, 0.25 * math.sin(st.get("x", 0) * 3.0) * 0.3 + hs * 0.4)

    def _chain(self, ob, M_full):
        m = ob.matrix_basis.copy()
        par = ob.parent
        while par is not None and par != self.root:
            m = par.matrix_basis @ m
            par = par.parent
        return M_full @ m

    def _lowest(self, M_full):
        zmin = 1e9
        for nm, ob in self.parts.items():
            if nm.startswith("face_") or nm == "prop":   # 背后的伞不参与"最低点抬到地面"（躺倒时人贴地，不被伞垫起来）
                continue
            W = self._chain(ob, M_full)
            for c in ob.bound_box:
                z = (W @ Vector(c)).z
                if z < zmin:
                    zmin = z
        return zmin

    def _hands(self, near_arm, far_arm):
        n = (self.arm_len - 0.3) * VK.U
        out = {}
        for k, nm in (("near", near_arm), ("far", far_arm)):
            ob = self.parts[nm]
            W = self._chain(ob, self._M_full)
            out[k] = W @ Vector((0, 0, -n))
        self.hand = out

    def set_blob(self, x, surf, height_above, vis=True):
        if self.blob is None:
            return
        if not vis:
            self.blob.hide_render = True
            return
        self.blob.hide_render = False
        k = max(0.35, 1.0 - height_above * 0.22)
        self.blob.location = (x, 0.05, surf + 0.012)
        self.blob.scale = (1.25 * k, 0.9 * k, 1.0)
        self.blob.color = (1, 1, 1, max(0.15, 1.0 - height_above * 0.25))
