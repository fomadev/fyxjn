// TypeScript definitions for the FyxJn WebAssembly build (build/wasm/fyxjn.js).
//
//   import FyxJn from './fyxjn.js';
//   const m = await FyxJn();
//   const ptr = m.ccall('fyxjn_wasm_format', 'number', ['string', 'number'], ['{"a":1}', 2]);
//   const res: FyxJnResult<string> = JSON.parse(m.UTF8ToString(ptr));
//   m._fyxjn_wasm_free(ptr);
//
// Every fyxjn_wasm_* function returns a pointer to a heap JSON envelope that the
// caller releases with _fyxjn_wasm_free. This surface is stable within a major
// version: functions may be added, existing signatures do not change.

export interface FyxJnError {
  code: string; // e.g. "UNEXPECTED_EOF", see fyxjn_error_name()
  message: string;
  line: number;
  column: number;
}

export type FyxJnResult<T> = { ok: true; result: T } | { ok: false; error: FyxJnError };

export type FyxJnFunction =
  | 'fyxjn_wasm_version'
  | 'fyxjn_wasm_format'      // (json: string, indent: number) -> string
  | 'fyxjn_wasm_minify'      // (json: string) -> string
  | 'fyxjn_wasm_validate'    // (json: string) -> { type, size }
  | 'fyxjn_wasm_query'       // (json: string, jsonpath: string) -> unknown[]
  | 'fyxjn_wasm_repair'      // (text: string) -> { json, report }
  | 'fyxjn_wasm_schema'      // (schema: string, data: string) -> { valid, errors }
  | 'fyxjn_wasm_diff'        // (from: string, to: string) -> JSON Patch operations
  | 'fyxjn_wasm_msgpack_size'; // (json: string) -> { json_bytes, msgpack_bytes }

export interface FyxJnModule {
  ccall(name: FyxJnFunction, returnType: 'number', argTypes: ('string' | 'number')[], args: (string | number)[]): number;
  cwrap(name: FyxJnFunction, returnType: 'number', argTypes: ('string' | 'number')[]): (...args: (string | number)[]) => number;
  UTF8ToString(ptr: number): string;
  stringToNewUTF8(s: string): number;
  _fyxjn_wasm_free(ptr: number): void;
  _malloc(size: number): number;
  _free(ptr: number): void;
}

declare function FyxJn(options?: Record<string, unknown>): Promise<FyxJnModule>;
export default FyxJn;
