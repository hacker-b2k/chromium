// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "components/code_execution/code_execution_result.h"

#include <string_view>

#include "base/json/json_writer.h"
#include "base/values.h"

namespace code_execution {

std::string CodeExecutionResult::ToJson() const {
  base::DictValue dict;
  dict.Set("ok", ok());
  if (!output.empty()) {
    dict.Set("output", output);
  }
  if (!error.empty()) {
    dict.Set("error", error);
  }
  if (timed_out) {
    dict.Set("timed_out", true);
  }
  if (crashed) {
    dict.Set("crashed", true);
  }
  std::string json;
  base::JSONWriter::Write(dict, &json);
  return json;
}

}  // namespace code_execution
