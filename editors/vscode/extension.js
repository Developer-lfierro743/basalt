'use strict';
/**
 * Basalt language extension — compiler diagnostics.
 *
 * Runs `basaltc --check <file>` (path from the `basalt.compiler.path`
 * setting) on open/change/save and surfaces the checker's errors as
 * squiggles in the Problems panel. Imports are file-relative, so the
 * check runs with the file's own directory as cwd.
 *
 * No build step: plain Node/VS Code API only. The parser below is pure
 * (no vscode import at module load) so it can be unit-tested with plain
 * node: `node -e "require('./extension.js').parseCheckOutput(...)"`
 */

const CHECK_DEBOUNCE_MS = 400;

/**
 * Parse `basaltc --check` output.
 * Lines look like:  /path/to/file.basalt:12:8: error: message text
 * followed by a bare summary line:  ERROR 3
 * Returns { items: [{ line, col, message }], total }.
 */
function parseCheckOutput(text) {
  const items = [];
  let total = 0;
  const errRe = /^(.+?):(\d+):(\d+):\s*error:\s+(.*)$/;
  const sumRe = /^ERROR\s+(\d+)\s*$/;
  for (const line of String(text).split('\n')) {
    const err = errRe.exec(line);
    if (err) {
      items.push({
        line: parseInt(err[2], 10),
        col: parseInt(err[3], 10),
        message: err[4].trim(),
      });
      continue;
    }
    const sum = sumRe.exec(line.trim());
    if (sum) {
      const n = parseInt(sum[1], 10);
      if (n >= items.length) total = n;
    }
  }
  if (total === 0) total = items.length;
  return { items, total };
}

function activate(context) {
  const vscode = require('vscode');
  const path = require('path');
  const { execFile } = require('child_process');

  const collection =
    vscode.languages.createDiagnosticCollection('basalt');
  context.subscriptions.push(collection);
  const timers = new Map();

  function compilerPath() {
    return vscode.workspace.getConfiguration('basalt').get('compiler.path', 'basaltc');
  }

  function diagnosticsEnabled() {
    return vscode.workspace
      .getConfiguration('basalt')
      .get('diagnostics.enable', true);
  }

  function check(document) {
    if (document.languageId !== 'basalt' || document.uri.scheme !== 'file') {
      return;
    }
    if (!diagnosticsEnabled()) {
      collection.delete(document.uri);
      return;
    }
    const fsPath = document.uri.fsPath;
    const cwd = path.dirname(fsPath);
    execFile(
      compilerPath(),
      ['--check', fsPath],
      { cwd, timeout: 5000, maxBuffer: 1024 * 1024 },
      (err, stdout, stderr) => {
        // basaltc exits non-zero on errors. Positioned errors go to STDERR,
        // the bare "ERROR <n>" summary to stdout — parse both. A spawn
        // failure (compiler not found) must not spam the Problems panel —
        // surface it once as a message instead.
        if (err && err.code === 'ENOENT') {
          if (!activate._warnedPath) {
            activate._warnedPath = true;
            vscode.window.showWarningMessage(
              `Basalt: compiler "${compilerPath()}" not found. ` +
                'Set basalt.compiler.path to your basaltc binary, or disable ' +
                'basalt.diagnostics.enable.'
            );
          }
          return;
        }
        const { items, total } = parseCheckOutput(
          `${stdout || ''}\n${stderr || ''}`
        );
        const diagnostics = items.map((it) => {
          const range = new vscode.Range(
            Math.max(0, it.line - 1),
            Math.max(0, it.col - 1),
            Math.max(0, it.line - 1),
            it.col
          );
          return new vscode.Diagnostic(
            range,
            total > items.length
              ? `${it.message} (and more — ${total} errors total)`
              : it.message,
            vscode.DiagnosticSeverity.Error
          );
        });
        collection.set(document.uri, diagnostics);
      }
    );
  }

  function schedule(document) {
    if (document.languageId !== 'basalt' || document.uri.scheme !== 'file') {
      return;
    }
    const key = document.uri.toString();
    const prev = timers.get(key);
    if (prev) clearTimeout(prev);
    timers.set(
      key,
      setTimeout(() => {
        timers.delete(key);
        check(document);
      }, CHECK_DEBOUNCE_MS)
    );
  }

  context.subscriptions.push(
    vscode.workspace.onDidOpenTextDocument(schedule),
    vscode.workspace.onDidChangeTextDocument((e) => schedule(e.document)),
    vscode.workspace.onDidSaveTextDocument(check),
    vscode.workspace.onDidCloseTextDocument((doc) => {
      collection.delete(doc.uri);
    }),
    vscode.workspace.onDidChangeConfiguration((e) => {
      if (e.affectsConfiguration('basalt')) {
        if (vscode.window.activeTextEditor) {
          check(vscode.window.activeTextEditor.document);
        }
      }
    })
  );

  // Check everything already open when the extension activates.
  for (const doc of vscode.workspace.textDocuments) {
    schedule(doc);
  }
}

function deactivate() {}

module.exports = { activate, deactivate, parseCheckOutput };
