// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "components/code_execution/code_execution_controller.h"

#include <utility>

#include "base/functional/bind.h"
#include "base/task/sequenced_task_runner.h"
#include "components/code_execution/web_sandbox_backend.h"
#include "content/public/browser/browser_context.h"

namespace code_execution {

namespace {

CodeExecutionResult TooLargeResult() {
  CodeExecutionResult result;
  result.error = "code snippet exceeds the sandbox size limit";
  return result;
}

CodeExecutionResult EmptyResult() {
  CodeExecutionResult result;
  result.error = "code snippet is empty";
  return result;
}

}  // namespace

CodeExecutionController::CodeExecutionController(
    content::BrowserContext* browser_context)
    : browser_context_(browser_context) {}

CodeExecutionController::~CodeExecutionController() = default;

bool CodeExecutionController::IsBusy() const {
  return backend_ && backend_->IsBusy();
}

void CodeExecutionController::RunCode(const std::string& code,
                                      ResultCallback callback) {
  RunCodeWithTimeout(code, DefaultTimeout(), std::move(callback));
}

void CodeExecutionController::RunCodeWithTimeout(
    const std::string& code,
    base::TimeDelta timeout,
    ResultCallback callback) {
  if (code.empty()) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(std::move(callback), EmptyResult()));
    return;
  }
  if (code.size() > kMaxCodeBytes) {
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE,
        base::BindOnce(std::move(callback), TooLargeResult()));
    return;
  }
  if (!backend_) {
    backend_ = std::make_unique<WebSandboxBackend>(browser_context_);
  }
  backend_->Run(code, timeout, std::move(callback));
}

}  // namespace code_execution
