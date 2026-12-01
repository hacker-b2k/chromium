// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPONENTS_CODE_EXECUTION_CODE_EXECUTION_CONTROLLER_H_
#define COMPONENTS_CODE_EXECUTION_CODE_EXECUTION_CONTROLLER_H_

#include <memory>
#include <string>

#include "base/functional/callback.h"
#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "components/code_execution/code_execution_result.h"

namespace content {
class BrowserContext;
}  // namespace content

namespace code_execution {

class WebSandboxBackend;

// Per-BrowserContext owner of the sandbox. Serializes runs onto one hidden
// renderer so the model cannot spawn unbounded processes.
class CodeExecutionController {
 public:
  using ResultCallback = base::OnceCallback<void(CodeExecutionResult)>;

  // Largest snippet the sandbox accepts, in bytes.
  static constexpr size_t kMaxCodeBytes = 256 * 1024;

  // Default wall-clock budget for one snippet.
  static base::TimeDelta DefaultTimeout() { return base::Seconds(5); }

  explicit CodeExecutionController(content::BrowserContext* browser_context);
  ~CodeExecutionController();

  CodeExecutionController(const CodeExecutionController&) = delete;
  CodeExecutionController& operator=(const CodeExecutionController&) = delete;

  // True while a snippet is executing.
  bool IsBusy() const;

  // Runs |code| in the sandbox and reports the result. The callback always
  // runs, asynchronously, on the UI thread.
  void RunCode(const std::string& code, ResultCallback callback);
  void RunCodeWithTimeout(const std::string& code,
                          base::TimeDelta timeout,
                          ResultCallback callback);

 private:
  raw_ptr<content::BrowserContext> browser_context_;
  std::unique_ptr<WebSandboxBackend> backend_;

  base::WeakPtrFactory<CodeExecutionController> weak_factory_{this};
};

}  // namespace code_execution

#endif  // COMPONENTS_CODE_EXECUTION_CODE_EXECUTION_CONTROLLER_H_
