// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPONENTS_CODE_EXECUTION_CODE_EXECUTION_RESULT_H_
#define COMPONENTS_CODE_EXECUTION_CODE_EXECUTION_RESULT_H_

#include <string>

namespace code_execution {

// Outcome of a single sandboxed code run.
//
// Exactly one of |output| / |error| is normally populated. |timed_out| and
// |crashed| describe *why* a run produced no usable output.
struct CodeExecutionResult {
  // Console output plus the stringified return value of the user's snippet.
  std::string output;

  // Exception text, if the snippet threw.
  std::string error;

  // True if the watchdog killed the renderer because the snippet ran too long.
  bool timed_out = false;

  // True if the renderer died while running the snippet.
  bool crashed = false;

  bool ok() const { return !timed_out && !crashed && error.empty(); }

  // Serializes to a JSON object suitable for
  // on_device_model::mojom::ToolResponse::result / error_message.
  std::string ToJson() const;
};

}  // namespace code_execution

#endif  // COMPONENTS_CODE_EXECUTION_CODE_EXECUTION_RESULT_H_
