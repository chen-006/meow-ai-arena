import { spawnSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';

const cwd = fileURLToPath(new URL('../', import.meta.url));
const python = process.env.PYTHON || (process.platform === 'win32' ? 'python' : 'python3');
for (const name of ['dump_poses', 'export_stage']) {
  const result = spawnSync(python, ['-B', '-X', 'utf8', 'scripts/ep15-stage/' + name + '.py'], {
    cwd, windowsHide: true, stdio: 'inherit', env: { ...process.env, OPENBLAS_NUM_THREADS: '1' },
  });
  if (result.error) throw result.error;
  if (result.status !== 0) process.exit(result.status ?? 1);
}
