// Esegue `clang-format -i` sui file passati da lint-staged.
// Cerca clang-format nel PATH e poi nell'installazione di Visual Studio (componente LLVM).
// Se non lo trova, avvisa e non blocca il commit (design N2).
import { execFileSync, spawnSync } from 'node:child_process';
import { existsSync } from 'node:fs';
import { join } from 'node:path';

const files = process.argv.slice(2);
if (files.length === 0) process.exit(0);

function fromPath() {
  const r = spawnSync('clang-format', ['--version'], { stdio: 'ignore' });
  return r.status === 0 ? 'clang-format' : null;
}

function fromVisualStudio() {
  if (process.platform !== 'win32') return null;
  const vswhere = join(
    process.env['ProgramFiles(x86)'] ?? 'C:/Program Files (x86)',
    'Microsoft Visual Studio',
    'Installer',
    'vswhere.exe',
  );
  if (!existsSync(vswhere)) return null;
  try {
    const out = execFileSync(vswhere, ['-all', '-products', '*', '-property', 'installationPath'], {
      encoding: 'utf8',
    });
    for (const dir of out.split(/\r?\n/).filter(Boolean)) {
      const exe = join(dir, 'VC', 'Tools', 'Llvm', 'x64', 'bin', 'clang-format.exe');
      if (existsSync(exe)) return exe;
    }
  } catch {
    // vswhere non utilizzabile: si prosegue senza
  }
  return null;
}

const exe = fromPath() ?? fromVisualStudio();
if (!exe) {
  console.warn(
    'clang-format non trovato: formattazione C++ saltata. Vedi CONTRIBUTING.md per installarlo.',
  );
  process.exit(0);
}

const r = spawnSync(exe, ['-i', '--style=file', ...files], { stdio: 'inherit' });
process.exit(r.status ?? 1);
