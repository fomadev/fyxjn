// Node.js smoke test for the WebAssembly build: node examples/wasm/smoke.cjs
const path = require('path');
const FyxJn = require(path.join(__dirname, '..', '..', 'build', 'wasm', 'fyxjn.js'));

FyxJn().then((m) => {
  const call = (name, ...args) => {
    const types = args.map((a) => (typeof a === 'number' ? 'number' : 'string'));
    const ptr = m.ccall(name, 'number', types, args);
    const text = m.UTF8ToString(ptr);
    m._fyxjn_wasm_free(ptr);
    return JSON.parse(text);
  };
  const assert = (cond, what) => {
    if (!cond) { console.error('FAIL', what); process.exit(1); }
    console.log('ok  ', what);
  };

  console.log('FyxJn WebAssembly', m.UTF8ToString(m.ccall('fyxjn_wasm_version', 'number', [], [])));
  assert(call('fyxjn_wasm_format', '{"a":[1,2]}', 0).result === '{"a":[1,2]}', 'format');
  assert(call('fyxjn_wasm_validate', '{"a":').error.code === 'UNEXPECTED_EOF', 'validate reports errors');
  assert(call('fyxjn_wasm_query', '{"a":[{"p":1},{"p":5}]}', '$.a[?(@.p > 2)].p').result[0] === 5, 'query');
  assert(call('fyxjn_wasm_repair', "{a: 'x',}").result.json === '{"a":"x"}', 'repair');
  assert(call('fyxjn_wasm_schema', '{"type":"string"}', '1').result.valid === false, 'schema');
  assert(call('fyxjn_wasm_diff', '{"a":1}', '{"a":2}').result[0].op === 'replace', 'diff');
  assert(call('fyxjn_wasm_msgpack_size', '{"hello":"world"}').result.msgpack_bytes < 17, 'msgpack');
  console.log('wasm smoke test passed');
});
