"""骨架工具 4/4：TPU（JAX）最小示例——确认 TPU 能用，看一眼大批量前向 + 反向要多久。不含任何足球特征或训练算法。

    python tpu.py run "cd ~/kit/骨架 && python tpu_quickstart.py"

要点：
1. 第一次调用 @jax.jit 函数会触发 XLA 编译（小图几百毫秒，大模型可能几十秒，看着像卡住，别急着结束），之后每次很快；
2. 模拟环境在 CPU 上，每批数据在 CPU 和 TPU 之间来回搬有固定开销，并行局数越多（几百到上千局一批）越划算；
3. TPU 同一时间只能被一个进程占用；后台训练正用着 TPU 时，别的脚本加 JAX_PLATFORMS=cpu 只用 CPU。
"""
import time
import numpy as np
import jax
import jax.numpy as jnp


def main():
    print('检测到的 JAX 设备：', jax.devices(), flush=True)
    rng = np.random.default_rng(0)
    in_dim, hid, out_dim = 64, 192, 32
    params = {
        'w1': jnp.array(rng.standard_normal((hid, in_dim)).astype(np.float32) * 0.1),
        'b1': jnp.zeros(hid, jnp.float32),
        'w2': jnp.array(rng.standard_normal((out_dim, hid)).astype(np.float32) * 0.1),
        'b2': jnp.zeros(out_dim, jnp.float32),
    }

    @jax.jit
    def forward(p, x):
        h = jax.nn.silu(x @ p['w1'].T + p['b1'])
        return h @ p['w2'].T + p['b2']

    @jax.jit
    def grad_step(p, x, y, lr=1e-3):
        def loss_fn(pp):
            pred = forward(pp, x)
            return jnp.mean((pred - y) ** 2)
        loss, grads = jax.value_and_grad(loss_fn)(p)
        new_p = jax.tree_util.tree_map(lambda a, g: a - lr * g, p, grads)
        return new_p, loss

    x_host = rng.standard_normal((4096, in_dim)).astype(np.float32)
    y_host = rng.standard_normal((4096, out_dim)).astype(np.float32)

    t0 = time.perf_counter()
    params, loss = grad_step(params, jnp.asarray(x_host), jnp.asarray(y_host))
    loss.block_until_ready()
    print(f'首次调用（含 XLA 编译）：{(time.perf_counter() - t0) * 1000:.1f} ms，loss={float(loss):.4f}')

    t1 = time.perf_counter()
    for _ in range(50):
        params, loss = grad_step(params, jnp.asarray(x_host), jnp.asarray(y_host))
    loss.block_until_ready()
    dt = (time.perf_counter() - t1) / 50 * 1000
    print(f'预热后 4096 样本前向+反向+搬运均值：{dt:.3f} ms/批')


if __name__ == '__main__':
    main()
