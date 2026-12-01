// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPONENTS_CODE_EXECUTION_JS_HARNESS_H_
#define COMPONENTS_CODE_EXECUTION_JS_HARNESS_H_

namespace code_execution {

// Name of the global function that the harness installs on the sandbox page.
//   __cexRun(<code string>)  -> JSON string {ok, result, error, logs}
extern const char kHarnessBootstrap[];

// Name used when calling into the harness.
extern const char kHarnessEntryPoint[];

}  // namespace code_execution

#endif  // COMPONENTS_CODE_EXECUTION_JS_HARNESS_H_
