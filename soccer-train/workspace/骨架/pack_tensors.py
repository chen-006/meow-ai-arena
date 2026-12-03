"""骨架工具 2/4：把任意 numpy 权重塞进一份 ≤ 262144 字符的单文件 C++（不规定网络结构：MLP、残差、CNN、注意力、价值头、搜索用的估值网络都行）。

    from pack_tensors import export_source
    n = export_source('my_template.cpp', {'conv1.w': W1, 'conv1.b': b1, ...}, 'player.cpp', enc='i8')

- 你自己写 C++ 模板（特征、前向、动作解码、要不要搜索全由你定），在放权重的位置写一行 `//@@WEIGHTS@@`；
- 本工具生成一段自包含的解码代码替换它：Base85 文本 + 逐行 int8（≥2 维的张量，每行一个 fp16 比例）/ fp16（1 维张量），
  约 1.25 字符/参数，扣掉模板后大约能装 18～20 万参数；enc='f16'（约 2.5 字符/参数）或 'f32'（约 5 字符/参数）更精确但装得少；
- C++ 里先调用 `weights::init()`（第 0 步做，约几十毫秒），再用 `weights::get("名字")` 拿到 float 数组（按 numpy 的 C 顺序展平），
  或 `weights::find("名字")` 拿到含 rows / cols 的张量信息（rows = 第 0 维，cols = 其余各维之积）；
- 自动检查 262144 字符上限；`replace={'//@@别的占位符@@': 文本}` 可以顺带替换模板里别的占位符。
- 注意：int8 量化后 C++ 的输出和 Python 里会有微小差别，重要的话自己对拍一下。
"""
import os
import struct
from pathlib import Path
import numpy as np

CHAR_LIMIT = 262144
# 85 个安全可打印 ASCII 字符（不含引号 "、反斜杠 \、问号 ?，可直接放进 C++ 字符串字面量）
B85_ALPHA = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz!#$%&()*+-/;<=>@^_`{|}~"
assert len(B85_ALPHA) == 85 and len(set(B85_ALPHA)) == 85


def b85_encode(data: bytes) -> str:
    pad = (-len(data)) % 4
    arr = np.frombuffer(data + b'\x00' * pad, dtype='>u4').astype(np.uint64)
    v = arr
    d4 = v % 85; v //= 85
    d3 = v % 85; v //= 85
    d2 = v % 85; v //= 85
    d1 = v % 85; v //= 85
    d0 = v % 85
    digs = np.stack([d0, d1, d2, d3, d4], axis=-1).reshape(-1)
    lut = np.frombuffer(B85_ALPHA.encode('ascii'), dtype=np.uint8)
    return lut[digs].tobytes().decode('ascii')


def pack_tensors_bytes(tensors: dict, enc='i8'):
    """把任意 {名字: ndarray} 打包为紧凑字节流，返回 (raw_bytes, meta_list)。
    meta_list 每项：(name, shape, mode_id, rows, cols)，mode_id: 0=f32, 1=f16, 2=row_i8(f16 scale)。
    """
    if not tensors:
        raise ValueError('tensors 不能为空')
    buf = bytearray()
    meta = []
    for name, arr in tensors.items():
        a = np.asarray(arr, dtype=np.float32)
        if a.size == 0:
            raise ValueError(f'张量 {name} 不能为空（size=0）')
        shape = tuple(int(x) for x in a.shape)
        rows = int(a.shape[0]) if a.ndim >= 2 else 1     # rows = 第 0 维，cols = 其余各维之积（1 维张量 rows = 1）
        cols = int(a.size // rows) if rows else 0
        if enc == 'i8' and a.ndim >= 2:
            mat = a.reshape(rows, cols)
            sc = np.max(np.abs(mat), axis=1) / 127.0
            sc = np.where(sc < 1e-7, 1e-7, sc).astype(np.float16)
            q = np.clip(np.round(mat / sc.astype(np.float32)[:, None]), -127, 127).astype(np.int8)
            buf += sc.astype('<f2').tobytes()
            buf += q.tobytes()
            meta.append((name, shape, 2, rows, cols))
        elif enc in ('i8', 'f16'):
            f16 = a.reshape(-1).astype('<f2')
            if np.isinf(f16).any() and not np.isinf(a).any():
                import warnings
                warnings.warn(f'张量 {name} 有元素超出 float16 范围（±65504）已溢出为 inf', RuntimeWarning, stacklevel=2)
            buf += f16.tobytes()
            meta.append((name, shape, 1, rows, cols))
        elif enc == 'f32':
            buf += a.reshape(-1).astype('<f4').tobytes()
            meta.append((name, shape, 0, rows, cols))
        else:
            raise ValueError(f'不支持的编码：{enc}（可选 i8 / f16 / f32）')
    return bytes(buf), meta


CPP_DECODER = r'''// ---- 自动生成的权重区（骨架/pack_tensors.py；需要 <cstdint> <cstring> <cstdio> <cmath> <vector>） ----
namespace weights {
struct Tensor {
    const char* name;
    int mode;  // 0=f32, 1=f16, 2=row_i8
    int rows, cols;
    std::vector<float> data;
};
static std::vector<Tensor> ALL;
static const char* B85_PAYLOAD =
@@B85_LIT@@;

static void init() {
    static const char ALPHA[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz!#$%&()*+-/;<=>@^_`{|}~";
    int lut[256];
    for (int i = 0; i < 256; ++i) lut[i] = -1;
    for (int i = 0; i < 85; ++i) lut[(unsigned char)ALPHA[i]] = i;
    std::vector<uint8_t> bytes;
    bytes.reserve(@@RAW_BYTES@@ + 4);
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
@@SPECS@@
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
// ---- 权重区结束 ----'''


def make_weights_cpp(tensors: dict, enc='i8') -> str:
    raw, meta = pack_tensors_bytes(tensors, enc=enc)
    b85 = b85_encode(raw)
    lit = '\n'.join(f'"{b85[i:i + 2000]}"' for i in range(0, len(b85), 2000))
    specs = '\n'.join(f'        {{"{name}", {mode}, {rows}, {cols}}},' for name, _, mode, rows, cols in meta)
    return (CPP_DECODER
            .replace('@@B85_LIT@@', lit)
            .replace('@@RAW_BYTES@@', str(len(raw)))
            .replace('@@SPECS@@', specs))


def make_source(template_text: str, tensors: dict, enc='i8', marker='//@@WEIGHTS@@', replace=None) -> str:
    """把权重注入模板文本，返回完整源码（不写文件、不查上限）。"""
    if marker not in template_text:
        raise ValueError(f'模板里找不到占位符 {marker}')
    for k, v in (replace or {}).items():
        template_text = template_text.replace(k, v)
    return template_text.replace(marker, make_weights_cpp(tensors, enc=enc))


def export_source(template_cpp_path, tensors: dict, out_cpp_path, enc='i8', marker='//@@WEIGHTS@@', replace=None) -> int:
    """把任意张量字典注入你的 C++ 模板，原子写出 out_cpp_path，返回字符数。超过 262144 字符抛 ValueError（不写文件）。"""
    tpl = Path(template_cpp_path).read_text(encoding='utf-8')
    src = make_source(tpl, tensors, enc=enc, marker=marker, replace=replace)
    if len(src) > CHAR_LIMIT:
        n_params = sum(int(np.asarray(v).size) for v in tensors.values())
        raise ValueError(f'源码 {len(src)} 字符，超过上限 {CHAR_LIMIT}（总参数 {n_params:,}，编码 {enc}）')
    out_cpp_path = Path(out_cpp_path)
    out_cpp_path.parent.mkdir(parents=True, exist_ok=True)
    tmp = out_cpp_path.with_name(out_cpp_path.name + '.tmp')
    tmp.write_text(src, encoding='utf-8', newline='\n')
    os.replace(tmp, out_cpp_path)
    return len(src)
