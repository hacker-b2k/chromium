// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPONENTS_CODE_EXECUTION_CODE_EXECUTION_SELFTEST_H_
#define COMPONENTS_CODE_EXECUTION_CODE_EXECUTION_SELFTEST_H_

namespace content {
class BrowserContext;
}  // namespace content

namespace code_execution {

// Development aid: runs a few snippets through the sandbox and logs the
// results. Triggered by --code-execution-selftest. Remove once the model tool
// wiring lands.
void RunSelfTestForProfile(content::BrowserContext* browser_context);

}  // namespace code_execution

#endif  // COMPONENTS_CODE_EXECUTION_CODE_EXECUTION_SELFTEST_H_
