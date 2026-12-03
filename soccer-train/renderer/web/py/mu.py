# -*- coding: utf-8 -*-
"""最小 mathutils（纯 Python）：只实现足球导演层（rig.py / rig_soccer.py / render_s.py / stage_pitch.py）用到的部分，
语义按 Blender mathutils（旋转约定、rotation_difference 的退化情况、4×4 @ 3 维向量按 w = 1）照抄，
这样 src 里的代码不改一行就能在普通 Python 里跑，算出来的变换和 Blender 里逐帧一致（float64，Blender 是 float32）。"""
import math


def _f(v):
    return [float(x) for x in v]


class Vector:
    __slots__ = ("_v",)

    def __init__(self, v=(0.0, 0.0, 0.0)):
        self._v = _f(v)

    # 访问
    def __len__(self):
        return len(self._v)

    def __iter__(self):
        return iter(self._v)

    def __getitem__(self, i):
        return self._v[i]

    def __setitem__(self, i, x):
        self._v[i] = float(x)

    def _g(i):
        return property(lambda s: s._v[i], lambda s, x: s._v.__setitem__(i, float(x)))
    x, y, z, w = _g(0), _g(1), _g(2), _g(3)
    del _g

    def __repr__(self):
        return "Vector(%s)" % (tuple(self._v),)

    def copy(self):
        return Vector(self._v)

    def to_tuple(self, *a):
        return tuple(self._v)

    # 运算
    def __add__(self, o):
        return Vector([a + b for a, b in zip(self._v, o)])

    __radd__ = __add__

    def __sub__(self, o):
        return Vector([a - b for a, b in zip(self._v, o)])

    def __rsub__(self, o):
        return Vector([b - a for a, b in zip(self._v, o)])

    def __mul__(self, k):
        if isinstance(k, (int, float)):
            return Vector([a * k for a in self._v])
        return Vector([a * b for a, b in zip(self._v, k)])

    __rmul__ = __mul__

    def __truediv__(self, k):
        return Vector([a / k for a in self._v])

    def __neg__(self):
        return Vector([-a for a in self._v])

    def __matmul__(self, o):          # Vector @ Vector = 点积
        return sum(a * b for a, b in zip(self._v, o))

    def dot(self, o):
        return sum(a * b for a, b in zip(self._v, o))

    def cross(self, o):
        a, b = self._v, list(o)
        return Vector((a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]))

    @property
    def length(self):
        return math.sqrt(sum(a * a for a in self._v))

    @property
    def length_squared(self):
        return sum(a * a for a in self._v)

    def normalized(self):
        L = self.length
        return Vector([a / L for a in self._v]) if L > 0 else Vector(self._v)

    def normalize(self):
        L = self.length
        if L > 0:
            self._v = [a / L for a in self._v]

    def rotation_difference(self, o):
        """Blender：rotation_between_vecs_to_quat（含共线的两种退化）。"""
        a = self.normalized()
        b = Vector(o).normalized()
        ax = a.cross(b)
        n = ax.length
        if n > 1.1920929e-07:
            ax = ax / n
            d = max(-1.0, min(1.0, a.dot(b)))
            ang = math.acos(d)
            return Quaternion(ax, ang)
        if a.dot(b) > 0:
            return Quaternion()
        v = a._v
        i = max(range(3), key=lambda k: abs(v[k]))
        if i == 0:
            o3 = (-v[1] - v[2], v[0], v[0])
        elif i == 1:
            o3 = (v[1], -v[0] - v[2], v[1])
        else:
            o3 = (v[2], v[2], -v[0] - v[1])
        return Quaternion(Vector(o3).normalized(), math.pi)

    def to_track_quat(self, track='-Z', up='Y'):
        """只给相机用（-Z 对准、Y 朝上，世界上方 +Z）。"""
        f = self.normalized()
        if track == '-Z':
            zc = -f
        else:
            zc = f
        upw = Vector((0, 0, 1))
        xc = upw.cross(zc)
        if xc.length < 1e-9:
            xc = Vector((1, 0, 0))
        xc = xc.normalized()
        yc = zc.cross(xc)
        M = Matrix([[xc[0], yc[0], zc[0]], [xc[1], yc[1], zc[1]], [xc[2], yc[2], zc[2]]])
        return M.to_quaternion()


class Quaternion:
    __slots__ = ("_q",)

    def __init__(self, a=None, ang=None):
        if a is None:
            self._q = [1.0, 0.0, 0.0, 0.0]
        elif ang is not None:
            ax = Vector(a)
            L = ax.length
            if L > 0:
                ax = ax / L
            s = math.sin(ang / 2.0)
            self._q = [math.cos(ang / 2.0), ax[0] * s, ax[1] * s, ax[2] * s]
        else:
            self._q = _f(a)

    def __iter__(self):
        return iter(self._q)

    def __len__(self):
        return 4

    def __getitem__(self, i):
        return self._q[i]

    def _g(i):
        return property(lambda s: s._q[i])
    w, x, y, z = _g(0), _g(1), _g(2), _g(3)
    del _g

    def __repr__(self):
        return "Quaternion(%s)" % (tuple(self._q),)

    def copy(self):
        return Quaternion(self._q)

    def normalized(self):
        L = math.sqrt(sum(a * a for a in self._q))
        return Quaternion([a / L for a in self._q]) if L > 0 else Quaternion()

    def __matmul__(self, o):
        if isinstance(o, Quaternion):
            w1, x1, y1, z1 = self._q
            w2, x2, y2, z2 = o._q
            return Quaternion((w1 * w2 - x1 * x2 - y1 * y2 - z1 * z2, w1 * x2 + x1 * w2 + y1 * z2 - z1 * y2,
                               w1 * y2 - x1 * z2 + y1 * w2 + z1 * x2, w1 * z2 + x1 * y2 - y1 * x2 + z1 * w2))
        return self.to_matrix() @ Vector(o)

    def to_matrix(self):
        """Blender quat_to_mat3（不先归一化，和 mathutils 一样）。"""
        q0, q1, q2, q3 = [a * math.sqrt(2.0) for a in self._q]
        qda, qdb, qdc = q0 * q1, q0 * q2, q0 * q3
        qaa, qab, qac = q1 * q1, q1 * q2, q1 * q3
        qbb, qbc, qcc = q2 * q2, q2 * q3, q3 * q3
        # mat[col][row]（Blender 列主序）→ 这里换成行
        m00, m01, m02 = 1.0 - qbb - qcc, qdc + qab, -qdb + qac
        m10, m11, m12 = -qdc + qab, 1.0 - qaa - qcc, qda + qbc
        m20, m21, m22 = qdb + qac, -qda + qbc, 1.0 - qaa - qbb
        return Matrix([[m00, m10, m20], [m01, m11, m21], [m02, m12, m22]])

    def to_euler(self, *a):
        return Euler((0.0, 0.0, 0.0))


class Euler:
    __slots__ = ("_e", "order")

    def __init__(self, e=(0.0, 0.0, 0.0), order='XYZ'):
        self._e = _f(e)
        self.order = order

    def __iter__(self):
        return iter(self._e)

    def __getitem__(self, i):
        return self._e[i]

    def __len__(self):
        return 3

    def _g(i):
        return property(lambda s: s._e[i], lambda s, x: s._e.__setitem__(i, float(x)))
    x, y, z = _g(0), _g(1), _g(2)
    del _g

    def copy(self):
        return Euler(self._e)

    def to_matrix(self):
        rx, ry, rz = self._e
        cx, sx = math.cos(rx), math.sin(rx)
        cy, sy = math.cos(ry), math.sin(ry)
        cz, sz = math.cos(rz), math.sin(rz)
        Rx = Matrix([[1, 0, 0], [0, cx, -sx], [0, sx, cx]])
        Ry = Matrix([[cy, 0, sy], [0, 1, 0], [-sy, 0, cy]])
        Rz = Matrix([[cz, -sz, 0], [sz, cz, 0], [0, 0, 1]])
        return Rz @ Ry @ Rx


class Matrix:
    __slots__ = ("_m",)

    def __init__(self, rows=None):
        if rows is None:
            rows = [[1.0 if i == j else 0.0 for j in range(4)] for i in range(4)]
        self._m = [_f(r) for r in rows]

    def __getitem__(self, i):
        return self._m[i]

    def __len__(self):
        return len(self._m)

    def __repr__(self):
        return "Matrix(%s)" % (self._m,)

    def copy(self):
        return Matrix(self._m)

    @property
    def n(self):
        return len(self._m)

    @staticmethod
    def Identity(n):
        return Matrix([[1.0 if i == j else 0.0 for j in range(n)] for i in range(n)])

    @staticmethod
    def Translation(v):
        v = list(v)
        M = Matrix.Identity(4)
        for i in range(3):
            M._m[i][3] = float(v[i])
        return M

    @staticmethod
    def Diagonal(v):
        v = list(v)
        n = len(v)
        return Matrix([[float(v[i]) if i == j else 0.0 for j in range(n)] for i in range(n)])

    @staticmethod
    def Rotation(ang, size, axis):
        c, s = math.cos(ang), math.sin(ang)
        if axis == 'X':
            R = [[1, 0, 0], [0, c, -s], [0, s, c]]
        elif axis == 'Y':
            R = [[c, 0, s], [0, 1, 0], [-s, 0, c]]
        elif axis == 'Z':
            R = [[c, -s, 0], [s, c, 0], [0, 0, 1]]
        else:
            R = Quaternion(axis, ang).to_matrix()._m
        M = Matrix(R)
        return M.to_4x4() if size == 4 else M

    def to_4x4(self):
        if self.n == 4:
            return self.copy()
        M = Matrix.Identity(4)
        for i in range(3):
            for j in range(3):
                M._m[i][j] = self._m[i][j]
        return M

    def to_3x3(self):
        return Matrix([r[:3] for r in self._m[:3]])

    def __matmul__(self, o):
        A = self._m
        if isinstance(o, Matrix):
            B = o._m
            n, k, p = len(A), len(B), len(B[0])
            return Matrix([[sum(A[i][t] * B[t][j] for t in range(k)) for j in range(p)] for i in range(n)])
        v = list(o)
        if len(A[0]) == 4 and len(v) == 3:
            v = v + [1.0]
            r = [sum(A[i][t] * v[t] for t in range(4)) for i in range(3)]
            return Vector(r)
        return Vector([sum(A[i][t] * v[t] for t in range(len(v))) for i in range(len(A))])

    def transposed(self):
        return Matrix([list(r) for r in zip(*self._m)])

    def determinant(self):
        m = self._m
        if self.n == 3:
            return (m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
                    m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]))
        raise NotImplementedError

    def inverted(self):
        n = self.n
        A = [r[:] + [1.0 if i == j else 0.0 for j in range(n)] for i, r in enumerate(self._m)]
        for c in range(n):
            p = max(range(c, n), key=lambda r: abs(A[r][c]))
            A[c], A[p] = A[p], A[c]
            pv = A[c][c]
            if abs(pv) < 1e-15:
                raise ValueError("matrix does not have an inverse")
            A[c] = [x / pv for x in A[c]]
            for r in range(n):
                if r != c and A[r][c] != 0.0:
                    f = A[r][c]
                    A[r] = [x - f * y for x, y in zip(A[r], A[c])]
        return Matrix([r[n:] for r in A])

    def to_quaternion(self):
        m = self.to_3x3()._m
        # 先把各列归一化
        cols = [[m[0][j], m[1][j], m[2][j]] for j in range(3)]
        for c in cols:
            L = math.sqrt(sum(x * x for x in c)) or 1.0
            for i in range(3):
                c[i] /= L
        R = [[cols[j][i] for j in range(3)] for i in range(3)]
        tr = R[0][0] + R[1][1] + R[2][2]
        if tr > 0:
            s = math.sqrt(tr + 1.0) * 2
            w, x, y, z = 0.25 * s, (R[2][1] - R[1][2]) / s, (R[0][2] - R[2][0]) / s, (R[1][0] - R[0][1]) / s
        elif R[0][0] > R[1][1] and R[0][0] > R[2][2]:
            s = math.sqrt(1.0 + R[0][0] - R[1][1] - R[2][2]) * 2
            w, x, y, z = (R[2][1] - R[1][2]) / s, 0.25 * s, (R[0][1] + R[1][0]) / s, (R[0][2] + R[2][0]) / s
        elif R[1][1] > R[2][2]:
            s = math.sqrt(1.0 + R[1][1] - R[0][0] - R[2][2]) * 2
            w, x, y, z = (R[0][2] - R[2][0]) / s, (R[0][1] + R[1][0]) / s, 0.25 * s, (R[1][2] + R[2][1]) / s
        else:
            s = math.sqrt(1.0 + R[2][2] - R[0][0] - R[1][1]) * 2
            w, x, y, z = (R[1][0] - R[0][1]) / s, (R[0][2] + R[2][0]) / s, (R[1][2] + R[2][1]) / s, 0.25 * s
        q = Quaternion((w, x, y, z))
        if q.w < 0:
            q = Quaternion([-a for a in q])
        return q

    def decompose(self):
        m = self._m
        loc = Vector((m[0][3], m[1][3], m[2][3]))
        cols = [[m[0][j], m[1][j], m[2][j]] for j in range(3)]
        sc = [math.sqrt(sum(x * x for x in c)) for c in cols]
        if self.to_3x3().determinant() < 0:
            sc = [-s for s in sc]
        return loc, self.to_quaternion(), Vector(sc)

    def flat12(self):
        """前三行（3×4，行主序），给 three.js 用。"""
        m = self._m
        return m[0][:4] + m[1][:4] + m[2][:4]
