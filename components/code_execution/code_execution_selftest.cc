// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "components/code_execution/code_execution_selftest.h"

#include <iterator>
#include <memory>
#include <string>

#include "base/functional/bind.h"
#include "base/logging.h"
#include "base/time/time.h"
#include "components/code_execution/code_execution_controller.h"
#include "components/code_execution/code_execution_result.h"

namespace code_execution {

namespace {

struct Case {
  const char* label;
  const char* code;
  base::TimeDelta timeout;
};

const Case kCases[] = {
    {"arithmetic", "(2 + 3) * 7", base::Seconds(5)},
    {"json", "JSON.stringify({a: 1, b: [2, 3]})", base::Seconds(5)},
    {"console", "console.log('hello'); console.warn('careful'); 42",
     base::Seconds(5)},
    {"throw", "throw new Error('boom')", base::Seconds(5)},
    {"capabilities",
     "typeof require + ',' + typeof process + ',' + typeof fetch",
     base::Seconds(5)},
    {"infinite-loop", "while (true) {}", base::Seconds(2)},
};

// Runs the cases one at a time; the controller runs a single snippet at a time,
// so each result schedules the next case.
class SelfTestRunner {
 public:
  explicit SelfTestRunner(content::BrowserContext* browser_context)
      : controller_(std::make_unique<CodeExecutionController>(browser_context)) {
  }

  void Start() {
    LOG(INFO) << "[code_execution selftest] starting";
    RunNext();
  }

 private:
  void RunNext() {
    if (index_ >= std::size(kCases)) {
      LOG(INFO) << "[code_execution selftest] done";
      return;
    }
    const Case& test_case = kCases[index_];
    controller_->RunCodeWithTimeout(
        test_case.code, test_case.timeout,
        base::BindOnce(&SelfTestRunner::OnResult, base::Unretained(this),
                       test_case.label));
  }

  void OnResult(const char* label, CodeExecutionResult result) {
    LOG(INFO) << "[code_execution selftest] " << label << " => "
              << result.ToJson();
    ++index_;
    RunNext();
    // |this| may have completed the last case above; do not touch members.
  }

  std::unique_ptr<CodeExecutionController> controller_;
  size_t index_ = 0;
};

}  // namespace

void RunSelfTestForProfile(content::BrowserContext* browser_context) {
  // Leaked on purpose: the runner lives until the last callback fires.
  SelfTestRunner* runner = new SelfTestRunner(browser_context);
  runner->Start();
}

}  // namespace code_execution
