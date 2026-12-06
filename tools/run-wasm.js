#!/usr/bin/env node
// run-wasm.js — tiny Node runner for Phase A (plain wasm32 MVP) Basalt modules.
// Usage: node tools/run-wasm.js <file.wasm>
//
// Host ABI (module "basalt"), satisfied by basaltc --wasm generated C:
//   print_i32(i32)            -> signed decimal + "\n" on stdout
//   print_i64(i64)            -> signed decimal (JS BigInt) + "\n"
//   print_f32(f32)            -> JS String(f32-as-number) + "\n" (host-defined formatting)
//   print_f64(f64)            -> JS String(value) + "\n" (host-defined formatting)
//   print_bool(i32)           -> "true" if non-zero else "false", + "\n"
//   print_str(ptr i32, len i32) -> UTF-8 bytes at ptr..ptr+len in the exported
//                                linear memory ("memory"), written verbatim (no added newline)
// Entrypoint: first exported function among basalt_main, __main_argc_argv
// (clang's wasm32 name for int main(int, char**)), main, _start; called with no
// args (missing i32 args become 0, which the generated set_args stub ignores).
// Phase A modules must not call print_* from a wasm start section: JS cannot reach
// the instance (and its exported memory) until instantiation has returned.
'use strict';

const fs = require('fs');

const ENTRYPOINTS = ['basalt_main', '__main_argc_argv', 'main', '_start'];
const HOST_FUNCS = ['print_i32', 'print_i64', 'print_f32', 'print_f64', 'print_bool', 'print_str'];

function fail(message) {
  process.stderr.write(`run-wasm: ${message}\n`);
  process.exit(1);
}

async function main() {
  const path = process.argv[2];
  if (!path) {
    process.stderr.write('usage: node tools/run-wasm.js <file.wasm>\n');
    process.exit(2);
  }

  let bytes;
  try {
    bytes = fs.readFileSync(path);
  } catch (err) {
    fail(`cannot read '${path}': ${err.message}`);
  }

  let module;
  try {
    module = new WebAssembly.Module(bytes);
  } catch (err) {
    fail(`cannot compile '${path}': ${err.message}\n` +
      'hint: the module may be invalid or use a feature this engine rejects ' +
      '(e.g. WASM-GC on a pre-GC engine); check with WebAssembly.validate()');
  }

  // Preflight imports so a missing/wrong host module fails with a clear message
  // instead of a bare LinkError from deep inside instantiate().
  for (const imp of WebAssembly.Module.imports(module)) {
    if (imp.module !== 'basalt' || !HOST_FUNCS.includes(imp.name) || imp.kind !== 'function') {
      fail(`unsupported import ${imp.module}.${imp.name} (${imp.kind}); ` +
        `this runner provides only: ${HOST_FUNCS.map((n) => `basalt.${n}`).join(', ')}`);
    }
  }

  let instance = null;
  function exportedMemory() {
    const mem = instance && instance.exports.memory;
    if (!mem || typeof mem !== 'object' || typeof mem.grow !== 'function') {
      throw new Error('print_str called but the module exports no linear memory named "memory" ' +
        '(add -Wl,--export-memory when linking)');
    }
    return mem;
  }

  const imports = {
    basalt: {
      print_i32: (v) => process.stdout.write(`${v | 0}\n`),
      print_i64: (v) => process.stdout.write(`${v}\n`),
      print_f32: (v) => process.stdout.write(`${v}\n`),
      print_f64: (v) => process.stdout.write(`${v}\n`),
      print_bool: (v) => process.stdout.write(`${v !== 0 ? 'true' : 'false'}\n`),
      print_str: (ptr, len) => {
        ptr |= 0; len |= 0;
        const mem = exportedMemory();
        if (ptr < 0 || len < 0 || ptr + len > mem.buffer.byteLength) {
          throw new RangeError(`print_str(ptr=${ptr}, len=${len}) is outside linear memory ` +
            `(size ${mem.buffer.byteLength} bytes)`);
        }
        // Fresh view every call: memory.grow() detaches the old ArrayBuffer.
        const text = new TextDecoder('utf-8').decode(new Uint8Array(mem.buffer, ptr, len));
        process.stdout.write(text);
      },
    },
  };

  try {
    // instantiate(Module) resolves to the Instance itself; instantiate(bytes)
    // resolves to {module, instance}. Handle the Module form we use here.
    const instantiated = await WebAssembly.instantiate(module, imports);
    instance = instantiated instanceof WebAssembly.Instance ? instantiated : instantiated.instance;
  } catch (err) {
    fail(`cannot instantiate '${path}': ${err.message}`);
  }

  const entryName = ENTRYPOINTS.find((name) => typeof instance.exports[name] === 'function');
  if (!entryName) {
    const exported = WebAssembly.Module.exports(module).map((e) => `${e.name} (${e.kind})`).join(', ');
    fail(`no entrypoint found (looked for: ${ENTRYPOINTS.join(', ')}); ` +
      `module exports: ${exported || '(none)'}`);
  }

  try {
    const result = instance.exports[entryName]();
    if (result && typeof result.then === 'function') await result;
    if (typeof result === 'number') process.exitCode = result;
  } catch (err) {
    fail(`entrypoint '${entryName}' in '${path}' threw/trapped: ${err.message}`);
  }
}

main().catch((err) => fail(err && err.message ? err.message : String(err)));
