// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "components/code_execution/js_harness.h"

namespace code_execution {

// Installs `__cexRun(code)` in the isolated world. The function is synchronous
// on purpose: content's ExecuteJavaScript* APIs cannot await promises, so the
// model's snippet must be fully synchronous to produce a return value.
//
// Deliberately conservative:
//   * console.* is captured into a buffer so the model sees its own logging.
//   * the snippet runs through indirect eval, so it cannot see local bindings.
//   * errors are returned as {ok:false, error:<stack>} instead of throwing.
const char kHarnessBootstrap[] = R"JS(
(function () {
  if (self.__cexRun) return;
  var stringify = function (v) {
    if (typeof v === 'string') return v;
    try {
      var s = JSON.stringify(v);
      if (s !== undefined) return s;
    } catch (e) {}
    return String(v);
  };
  var makeLogger = function (sink) {
    return function () {
      var parts = [];
      for (var i = 0; i < arguments.length; i++) parts.push(stringify(arguments[i]));
      sink.push(parts.join(' '));
    };
  };
  self.__cexRun = function (code) {
    var logs = [];
    var saved = {};
    var names = ['log', 'info', 'warn', 'error', 'debug'];
    for (var n = 0; n < names.length; n++) {
      saved[names[n]] = console[names[n]];
      console[names[n]] = makeLogger(logs);
    }
    var out = {ok: true, logs: ''};
    try {
      var value = (0, eval)(String(code));
      if (value !== undefined) out.result = stringify(value);
    } catch (e) {
      out.ok = false;
      out.error = String((e && e.stack) || e);
    }
    for (var m = 0; m < names.length; m++) console[names[m]] = saved[names[m]];
    out.logs = logs.join('\n');
    return JSON.stringify(out);
  };
})();
)JS";

const char kHarnessEntryPoint[] = "__cexRun";

}  // namespace code_execution
