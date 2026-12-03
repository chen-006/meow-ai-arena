"""操作你自己那台 TPU 机器（Google Cloud TPU v5e-1，Ubuntu 22.04）的命令行工具。在本目录运行：

    python tpu.py run "<命令>" [--timeout 秒]   在 TPU 机器上执行一条命令，等它结束，原样显示输出和退出码。
                                               工作目录是 ~/work；最多等 --timeout 秒（默认 600），超时会被结束。
    python tpu.py train <名字> "<命令>"         在后台运行（断线、本地命令结束都不影响），立刻返回。
                                               输出写进 ~/work/logs/<名字>.log。训练等长任务都用它。
    python tpu.py logs <名字> [-n 行数]          看后台任务日志的最后几行（默认 40 行）
    python tpu.py wait <名字> [--seconds 秒]     等这个后台任务结束，最多等 --seconds 秒（默认 300，最多 600），然后显示日志最后几行
    python tpu.py jobs                          后台任务列表：运行中 / 已结束（退出码）、用了多久
    python tpu.py stop <名字>                   结束这个后台任务（连同它启动的子进程）
    python tpu.py put <本地文件或文件夹> [远端目录]  上传，默认放进 ~/work/
    python tpu.py get <远端文件或文件夹> [本地目录]  下载，默认放进本地当前目录
    python tpu.py status                        机器概况：CPU、内存、磁盘、TPU 正被哪个进程占用、后台任务

远端路径不以 / 或 ~ 开头时，按 ~/work 下的相对路径算。TPU 机器上的 python 是装好 numpy、PyTorch（CPU）、
JAX（TPU）的那一份，选手包（含骨架）在 ~/kit/。机器的地址、钥匙在本目录的 tpu.json 和 tpu_key 里，只能连到你自己那台。
"""
import argparse
import base64
import io
import json
import os
import shlex
import shutil
import socket
import subprocess
import sys
import tarfile
import tempfile
import threading
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
CONFIG = HERE / 'tpu.json'
REMOTE_ENV = ('export PATH="$HOME/kit/.venv/bin:$PATH" PYTHONUTF8=1 PYTHONUNBUFFERED=1; '
              'mkdir -p "$HOME/work/logs" "$HOME/work/.jobs" "$HOME/work/snapshots"; cd "$HOME/work"; ')
NAME_OK = set('abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.')


def out(text, err=False):
    stream = sys.stderr if err else sys.stdout
    stream.buffer.write((text + '\n').encode('utf-8'))
    stream.flush()


def fail(text, code=2):
    out(text, err=True)
    sys.exit(code)


def load_config():
    if not CONFIG.is_file():
        fail(f'没找到 {CONFIG.name}：主办方开赛前会放进本目录。')
    return json.loads(CONFIG.read_text(encoding='utf-8-sig'))


def find_bash():
    for c in [os.environ.get('TPU_TEST_BASH'), shutil.which('bash'), r'C:\Program Files\Git\bin\bash.exe']:
        if c and 'system32' not in c.lower() and Path(c).exists():
            return c
    fail('本地模式找不到 bash')


def transport(cfg):
    """返回"在远端执行一段 shell 脚本"的命令行前缀（脚本本身另外传）和环境变量。"""
    env = dict(os.environ)
    if cfg.get('backend') == 'local':          # 只给主办方自测、演练用：把本机一个目录当成 TPU 机器的家目录
        env['HOME'] = env['USERPROFILE'] = cfg['local_home']     # Windows 的 Python 按 USERPROFILE 展开 ~
        return [find_bash(), '-c'], env
    ssh = r'C:\Windows\System32\OpenSSH\ssh.exe' if os.name == 'nt' and Path(r'C:\Windows\System32\OpenSSH\ssh.exe').exists() else 'ssh'
    key = HERE / cfg.get('key', 'tpu_key')
    known = Path(cfg.get('known_hosts') or HERE / '.tpu_known_hosts')
    args = [ssh, '-i', str(key), '-o', 'IdentitiesOnly=yes', '-o', 'BatchMode=yes', '-o', 'StrictHostKeyChecking=accept-new',
            '-o', f'UserKnownHostsFile="{known}"', '-o', 'ConnectTimeout=25', '-o', 'ServerAliveInterval=30',
            '-o', 'ServerAliveCountMax=6', '-o', 'LogLevel=ERROR']
    if cfg.get('proxy'):
        env['HTTPS_PROXY'] = cfg['proxy']
        args += ['-o', f'ProxyCommand="{sys.executable}" "{Path(__file__).resolve()}" _proxy %h %p']
    args += [f'{cfg["user"]}@{cfg["host"]}']
    return args, env


def remote(cfg, script, stdin=None, stdin_path=None, stdout_path=None, capture=False, stream=False, timeout=None):
    """在远端用 bash 执行 script。脚本用 base64 传过去，中文、引号都不用转义。
    没有要传的数据时 stdin 一律给空（12-01 真机：隐藏窗口里的主办方监视程序继承了控制台 stdin，ssh 卡住 47 分钟没返回）。
    stdin_path / stdout_path：大文件传输直接读写磁盘，避免把整个归档缓冲进内存。
    timeout（秒）：超时结束 ssh 并返回退出码 255。"""
    b64 = base64.b64encode((REMOTE_ENV + script).encode('utf-8')).decode('ascii')
    wrapped = f'bash -c "$(echo {b64} | base64 -d)"'
    prefix, env = transport(cfg)
    cmd = prefix + [wrapped]
    if stream:
        p = subprocess.Popen(cmd, env=env, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
        pump = [threading.Thread(target=_copy, args=(p.stdout, sys.stdout)), threading.Thread(target=_copy, args=(p.stderr, sys.stderr))]
        for t in pump:
            t.start()
        try:
            p.wait(timeout=timeout)
        except subprocess.TimeoutExpired:
            p.kill()
            p.wait()
            for t in pump:
                t.join(2)
            out(f'[tpu.py] 连接超过 {timeout} 秒没有返回，已结束这次连接', err=True)
            return 255, b'', b''
        for t in pump:
            t.join()
        return p.returncode, b'', b''
    fin = open(stdin_path, 'rb') if stdin_path else None
    fout = open(stdout_path, 'wb') if stdout_path else None
    try:
        r = subprocess.run(cmd, env=env, input=(stdin if fin is None else None),
                           stdin=(fin if fin is not None else (subprocess.DEVNULL if stdin is None else None)),
                           stdout=(fout if fout is not None else subprocess.PIPE),
                           stderr=subprocess.PIPE, timeout=timeout)
    except subprocess.TimeoutExpired as e:
        return 255, (e.stdout or b'') if fout is None else b'', (e.stderr or b'') + f'\n[tpu.py] 超过 {timeout} 秒没有返回，已结束这次连接'.encode('utf-8')
    finally:
        if fin:
            fin.close()
        if fout:
            fout.close()
    return r.returncode, (b'' if fout else r.stdout), r.stderr


def _copy(src, dst):
    for chunk in iter(lambda: src.read1(65536) if hasattr(src, 'read1') else src.read(65536), b''):
        dst.buffer.write(chunk)
        dst.flush()


def retry(cfg, script, **kw):
    """不改变状态的操作（查看、下载）连不上时重试两次。"""
    for i in range(3):
        code, so, se = remote(cfg, script, **kw)
        if code != 255:
            return code, so, se
        time.sleep(3 * (i + 1))
    return code, so, se


def show(so, se):
    if so:
        sys.stdout.buffer.write(so); sys.stdout.flush()
    if se:
        sys.stderr.buffer.write(se); sys.stderr.flush()


def check_conn(code, se):
    if code == 255:
        fail('连不上 TPU 机器（ssh 退出码 255）：' + se.decode('utf-8', 'replace').strip()[-400:] +
             '\n过一会儿再试；一直连不上就在 notes.md 里记下时间。', 255)


def rpath(p):
    """远端路径 → 可放进 shell 的写法（~ 展开为 $HOME，相对路径以 ~/work 为准）。"""
    p = p.replace('\\', '/')
    if p == '~' or p.startswith('~/'):
        return '"$HOME"' + shlex.quote(p[1:]) if len(p) > 1 else '"$HOME"'
    if p.startswith('/'):
        return shlex.quote(p)
    return '"$HOME/work/"' + shlex.quote(p)


def job_name(n):
    if not n or not set(n) <= NAME_OK or n.startswith('.'):
        fail('任务名只能用英文字母、数字、下划线、减号、点，例如 ppo1')
    return n


# ---------------------------------------------------------------- 各命令

def cmd_run(cfg, a):
    secs = max(1, int(a.timeout))
    script = f'timeout -k 10 {secs} bash -c {shlex.quote(a.command)}\nrc=$?\n' \
             f'if [ $rc -eq 124 ] || [ $rc -eq 137 ]; then echo "[tpu.py] 超过 {secs} 秒，命令已被结束。长任务请用 python tpu.py train" >&2; fi\nexit $rc'
    code, _, _ = remote(cfg, script, stream=True, timeout=secs + 180)
    if code == 255:
        out('[tpu.py] ssh 退出码 255：可能是连接断了，命令不一定执行过。先用 jobs/status 看看机器状态再决定要不要重跑。', err=True)
    sys.exit(code)


def cmd_train(cfg, a):
    n = job_name(a.name)
    j = f'"$HOME/work/.jobs/{n}'
    script = f'''
if [ -f {j}.pid" ] && [ ! -f {j}.exit" ] && kill -0 "$(cat {j}.pid")" 2>/dev/null; then
  echo "已有同名任务 {n} 在运行（进程 $(cat {j}.pid")）。换个名字，或先 python tpu.py stop {n}" >&2; exit 3
fi
rm -f {j}.exit" {j}.pid"
cat > {j}.cmd" <<'__TPU_CMD_EOF__'
{a.command}
__TPU_CMD_EOF__
cat > {j}.run" <<'__TPU_RUN_EOF__'
echo $$ > "$HOME/work/.jobs/{n}.pid"
date +%s > "$HOME/work/.jobs/{n}.start"
echo "[tpu.py] $(date '+%F %T') 开始：$(cat "$HOME/work/.jobs/{n}.cmd")"
cd "$HOME/work"
bash "$HOME/work/.jobs/{n}.cmd"
rc=$?
echo "[tpu.py] $(date '+%F %T') 结束，退出码 $rc"
echo $rc > "$HOME/work/.jobs/{n}.exit"
__TPU_RUN_EOF__
S=; command -v setsid >/dev/null && S=setsid
nohup $S bash {j}.run" >> "$HOME/work/logs/{n}.log" 2>&1 < /dev/null &
for i in 1 2 3 4 5 6 7 8 9 10; do [ -f {j}.pid" ] && break; sleep 0.3; done
sleep 1
if [ -f {j}.exit" ]; then
  ec=$(cat {j}.exit")
  if [ "$ec" = "0" ]; then
    echo "任务 {n} 已快速完成（退出码 0）。日志最后几行："; tail -n 15 "$HOME/work/logs/{n}.log"; exit 0
  fi
  echo "任务 {n} 已经结束了，退出码 $ec。日志最后几行：" >&2; tail -n 15 "$HOME/work/logs/{n}.log" >&2; exit 4
fi
echo "后台任务 {n} 已启动（进程 $(cat {j}.pid" 2>/dev/null)），日志 ~/work/logs/{n}.log"
echo "看进度：python tpu.py logs {n}    看状态：python tpu.py jobs    结束：python tpu.py stop {n}"
'''
    if '__TPU_CMD_EOF__' in a.command:
        fail('命令里不能含 __TPU_CMD_EOF__')
    code, so, se = remote(cfg, script, timeout=120)
    check_conn(code, se)
    show(so, se)
    sys.exit(code)


def cmd_wait(cfg, a):
    """等后台任务：任务结束或等满 --seconds 秒（最多 600）就返回，再显示日志最后几行。比反复 logs 省事。"""
    n = job_name(a.name)
    secs = max(1, min(int(a.seconds), 600))
    j = f'"$HOME/work/.jobs/{n}'
    script = f'''
[ -f {j}.cmd" ] || {{ echo "没有任务 {n}（python tpu.py jobs 看列表）" >&2; exit 1; }}
running() {{ [ ! -f {j}.exit" ] && [ -f {j}.pid" ] && kill -0 "$(cat {j}.pid")" 2>/dev/null; }}
t0=$(date +%s); end=$((t0 + {secs}))
while running && [ "$(date +%s)" -lt $end ]; do sleep 3; done
w=$(( $(date +%s) - t0 ))
if [ -f {j}.exit" ]; then echo "任务 {n} 已结束，退出码 $(cat {j}.exit")（等了 $w 秒）"
elif running; then echo "任务 {n} 还在运行（等了 $w 秒）"
else echo "任务 {n} 已停止（没有正常结束）"; fi
echo "---- 日志最后 {int(a.n)} 行 ----"
tail -n {int(a.n)} "$HOME/work/logs/{n}.log" 2>/dev/null
'''
    code, so, se = remote(cfg, script, timeout=secs + 180)
    check_conn(code, se)
    show(so, se)
    sys.exit(code)


def cmd_logs(cfg, a):
    n = job_name(a.name)
    code, so, se = retry(cfg, f'f="$HOME/work/logs/{n}.log"; if [ -f "$f" ]; then tail -n {int(a.n)} "$f"; '
                              f'else echo "没有日志 ~/work/logs/{n}.log（任务名对吗？python tpu.py jobs 看列表）" >&2; exit 1; fi')
    check_conn(code, se)
    show(so, se)
    sys.exit(code)


JOBS_SCRIPT = r'''
now=$(date +%s); any=0
for p in "$HOME"/work/.jobs/*.cmd; do
  [ -e "$p" ] || continue; any=1
  n=$(basename "$p" .cmd); d="$HOME/work/.jobs/$n"
  st=$(cat "$d.start" 2>/dev/null || echo $now)
  if [ -f "$d.exit" ]; then
    e=$(cat "$d.exit"); if [ "$e" = stopped ]; then s="已被 tpu.py stop 结束"; else s="已结束，退出码 $e"; fi; end=$(stat -c %Y "$d.exit")
  elif [ -f "$d.pid" ] && kill -0 "$(cat "$d.pid")" 2>/dev/null; then
    s="运行中（进程 $(cat "$d.pid")）"; end=$now
  else
    s="已停止（没有正常结束：被结束或机器重启过）"; end=$(stat -c %Y "$HOME/work/logs/$n.log" 2>/dev/null || echo $now)
  fi
  sz=$(stat -c %s "$HOME/work/logs/$n.log" 2>/dev/null || echo 0)
  printf '%-16s %s，已运行 %d 分钟，日志 %d 字节\n' "$n" "$s" $(( (end - st) / 60 )) "$sz"
  printf '    命令：%s\n' "$(head -c 300 "$p" | tr '\n' ' ')"
done
[ $any = 1 ] || echo "还没有后台任务。用 python tpu.py train <名字> \"<命令>\" 启动。"
'''


def cmd_jobs(cfg, a):
    code, so, se = retry(cfg, JOBS_SCRIPT)
    check_conn(code, se)
    show(so, se)
    sys.exit(code)


def cmd_stop(cfg, a):
    n = job_name(a.name)
    j = f'"$HOME/work/.jobs/{n}'
    script = f'''
[ -f {j}.pid" ] || {{ echo "没有任务 {n}" >&2; exit 1; }}
pid=$(cat {j}.pid")
if [ -f {j}.exit" ] || ! kill -0 "$pid" 2>/dev/null; then echo "任务 {n} 已经不在运行了"; exit 0; fi
kill -TERM -- -"$pid" 2>/dev/null || kill -TERM "$pid"
for i in $(seq 1 20); do kill -0 "$pid" 2>/dev/null || break; sleep 0.5; done
kill -0 "$pid" 2>/dev/null && {{ kill -KILL -- -"$pid" 2>/dev/null || kill -KILL "$pid"; }}
pkill -KILL -s "$pid" 2>/dev/null
echo stopped > {j}.exit"
echo "[tpu.py] $(date '+%F %T') 被 tpu.py stop 结束" >> "$HOME/work/logs/{n}.log"
echo "任务 {n} 已结束"
'''
    code, so, se = remote(cfg, script, timeout=120)
    check_conn(code, se)
    show(so, se)
    sys.exit(code)


def cmd_put(cfg, a):
    src = Path(a.local)
    if not src.exists():
        fail(f'本地没有 {src}')
    fd, tmp_name = tempfile.mkstemp(prefix='tpu_put_', suffix='.tgz')
    os.close(fd)
    tmp_path = Path(tmp_name)
    try:
        with tarfile.open(tmp_path, mode='w:gz') as t:
            t.add(str(src), arcname=src.resolve().name, filter=lambda ti: None if ti.name.endswith(('__pycache__', '.pyc')) else ti)
        size = tmp_path.stat().st_size
        dest = rpath(a.remote or '.')
        code, so, se = remote(cfg, f'mkdir -p {dest} && tar xzf - -C {dest} && echo "已上传到 $(cd {dest} && pwd)/{shlex.quote(src.resolve().name)}"',
                              stdin_path=tmp_path)
    finally:
        tmp_path.unlink(missing_ok=True)
    check_conn(code, se)
    show(so, se)
    if code == 0:
        out(f'（压缩后 {size / 1e6:.2f} MB）')
    sys.exit(code)


def cmd_get(cfg, a):
    p = a.remote.replace('\\', '/').rstrip('/') or '/'
    base = p.rsplit('/', 1)[-1] if p not in ('~', '/') else ''
    if not base or base in ('.', '..'):
        fail('请给出要下载的具体文件或文件夹，例如 snapshots 或 logs/ppo1.log')
    fd, tmp_name = tempfile.mkstemp(prefix='tpu_get_', suffix='.tgz')
    os.close(fd)
    tmp_path = Path(tmp_name)
    try:
        code, _, se = retry(cfg, f'p={rpath(p)}; if [ ! -e "$p" ]; then echo "远端没有 {p}（相对路径按 ~/work 算）" >&2; exit 1; fi; '
                                 f'cd "$(dirname "$p")" && tar czf - "$(basename "$p")"', stdout_path=tmp_path)
        check_conn(code, se)
        if code != 0:
            show(b'', se)
            sys.exit(code)
        size = tmp_path.stat().st_size
        dst = Path(a.local or '.')
        dst.mkdir(parents=True, exist_ok=True)
        with tarfile.open(tmp_path, mode='r:gz') as t:
            names = t.getnames()
            try:
                t.extractall(dst, filter='data')
            except TypeError:
                t.extractall(dst)
    finally:
        tmp_path.unlink(missing_ok=True)
    out(f'已下载到 {(dst / base).resolve()}（{len(names)} 个文件/文件夹，压缩后 {size / 1e6:.2f} MB）')


STATUS_SCRIPT = r'''
echo "机器：$(hostname)，$(nproc) 个 CPU 线程；$(uptime | sed 's/.*load average/负载（1、5、15 分钟平均）/')"
free -h | awk 'NR==2{print "内存：总 "$2"，已用 "$3"，可用 "$7}'
df -h "$HOME" | awk 'NR==2{print "磁盘：总 "$2"，已用 "$3"，剩 "$4}'
users=""
for f in /dev/vfio/[0-9]* /dev/accel* /tmp/libtpu_lockfile; do
  [ -e "$f" ] || continue
  u=$(fuser "$f" 2>/dev/null | tr -s ' ' '\n' | grep -E '^[0-9]+$')
  users="$users $u"
done
users=$(echo $users | tr ' ' '\n' | sort -u | tr '\n' ' ')
if [ -n "${users// /}" ]; then
  echo "TPU：正被占用，进程 $users"
  for p in $users; do ps -o pid=,etime=,args= -p "$p" | cut -c1-160 | sed 's/^/    /'; done
else
  echo "TPU：空闲"
fi
echo "后台任务："
'''


def cmd_status(cfg, a):
    code, so, se = retry(cfg, STATUS_SCRIPT + JOBS_SCRIPT)
    check_conn(code, se)
    show(so, se)
    sys.exit(code)


def proxy_main(host, port):
    """ssh 的 ProxyCommand：经本机 HTTP 代理（tpu.json 里的 proxy）的 CONNECT 隧道连到 TPU 机器。"""
    from urllib.parse import urlsplit
    if os.name == 'nt':
        import msvcrt
        for s in (sys.stdin, sys.stdout):
            msvcrt.setmode(s.fileno(), os.O_BINARY)
    proxy = urlsplit(os.environ['HTTPS_PROXY'])
    target = f'{host}:{int(port)}'
    conn = socket.create_connection((proxy.hostname, proxy.port), timeout=20)
    conn.sendall(f'CONNECT {target} HTTP/1.1\r\nHost: {target}\r\n\r\n'.encode('ascii'))
    resp = bytearray()
    while b'\r\n\r\n' not in resp:
        data = conn.recv(4096)
        if not data or len(resp) > 65536:
            raise ConnectionError('代理返回了无效的 HTTP 响应')
        resp.extend(data)
    head, _, rest = bytes(resp).partition(b'\r\n\r\n')
    if head.split(b'\r\n')[0].split()[1:2] != [b'200']:
        raise ConnectionError('代理没有建立隧道：' + head.split(b'\r\n')[0].decode('latin-1'))
    conn.settimeout(None)

    def up():
        try:
            while True:
                d = os.read(sys.stdin.fileno(), 65536)
                if not d:
                    break
                conn.sendall(d)
            conn.shutdown(socket.SHUT_WR)
        except OSError:
            pass
    threading.Thread(target=up, daemon=True).start()
    try:
        if rest:
            sys.stdout.buffer.write(rest); sys.stdout.buffer.flush()
        while True:
            d = conn.recv(65536)
            if not d:
                break
            sys.stdout.buffer.write(d); sys.stdout.buffer.flush()
    finally:
        conn.close()


def main():
    if len(sys.argv) >= 2 and sys.argv[1] == '_proxy':
        proxy_main(sys.argv[2], sys.argv[3])
        return
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = ap.add_subparsers(dest='cmd', required=True)
    p = sub.add_parser('run', help='执行一条命令并等它结束'); p.add_argument('command'); p.add_argument('--timeout', type=float, default=600)
    p = sub.add_parser('train', help='后台运行'); p.add_argument('name'); p.add_argument('command')
    p = sub.add_parser('logs', help='看后台任务日志'); p.add_argument('name'); p.add_argument('-n', type=int, default=40)
    p = sub.add_parser('wait', help='等后台任务结束或等满若干秒'); p.add_argument('name'); p.add_argument('--seconds', type=float, default=300)
    p.add_argument('-n', type=int, default=20)
    sub.add_parser('jobs', help='后台任务列表')
    p = sub.add_parser('stop', help='结束后台任务'); p.add_argument('name')
    p = sub.add_parser('put', help='上传'); p.add_argument('local'); p.add_argument('remote', nargs='?')
    p = sub.add_parser('get', help='下载'); p.add_argument('remote'); p.add_argument('local', nargs='?')
    sub.add_parser('status', help='机器概况')
    a = ap.parse_args()
    cfg = load_config()
    {'run': cmd_run, 'train': cmd_train, 'logs': cmd_logs, 'wait': cmd_wait, 'jobs': cmd_jobs, 'stop': cmd_stop,
     'put': cmd_put, 'get': cmd_get, 'status': cmd_status}[a.cmd](cfg, a)


if __name__ == '__main__':
    main()
