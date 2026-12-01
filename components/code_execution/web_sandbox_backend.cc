// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "components/code_execution/web_sandbox_backend.h"

#include <optional>
#include <utility>

#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/location.h"
#include "base/logging.h"
#include "base/strings/utf_string_conversions.h"
#include "base/task/sequenced_task_runner.h"
#include "base/values.h"
#include "components/code_execution/js_harness.h"
#include "content/public/browser/media_stream_request.h"
#include "content/public/browser/navigation_controller.h"
#include "content/public/browser/navigation_handle.h"
#include "content/public/browser/render_frame_host.h"
#include "content/public/browser/render_process_host.h"
#include "content/public/browser/web_contents.h"
#include "content/public/common/isolated_world_ids.h"
#include "content/public/common/referrer.h"
#include "third_party/blink/public/mojom/mediastream/media_stream.mojom.h"
#include "ui/base/page_transition_types.h"
#include "url/gurl.h"

namespace code_execution {

namespace {

// Isolated world for sandbox snippets. content reserves
// ISOLATED_WORLD_ID_CONTENT_END and chrome reserves +1..+5 (see
// chrome/common/chrome_isolated_world_ids.h); the sandbox document is a bare
// data: URL with no extensions, so a high id is safe and cannot collide with an
// extension world in this frame.
constexpr int32_t kSandboxWorldId =
    content::ISOLATED_WORLD_ID_CONTENT_END + 9;

// Empty page; all real work happens through `__cexRun`. `about:blank` commits
// synchronously and needs no network stack, unlike a data: URL.
constexpr char kSandboxUrl[] = "about:blank";

std::string QuoteAsJsString(const std::string& text) {
  std::string quoted;
  base::JSONWriter::Write(base::Value(text), &quoted);
  return quoted;
}

CodeExecutionResult ResultFromHarnessResponse(const base::Value& value) {
  CodeExecutionResult result;
  if (!value.is_string()) {
    result.error = "sandbox returned no result";
    return result;
  }
  std::optional<base::Value> parsed =
      base::JSONReader::Read(value.GetString(), base::JSON_PARSE_RFC);
  if (!parsed || !parsed->is_dict()) {
    result.error = "sandbox returned malformed result";
    return result;
  }
  const base::DictValue& dict = parsed->GetDict();
  const std::string* err = dict.FindString("error");
  if (err && !err->empty()) {
    result.error = *err;
    return result;
  }
  std::string output;
  if (const std::string* logs = dict.FindString("logs"); logs && !logs->empty()) {
    output = *logs;
  }
  if (const std::string* ret = dict.FindString("result")) {
    if (!output.empty()) {
      output.push_back('\n');
    }
    output += *ret;
  }
  result.output = output;
  return result;
}

}  // namespace

WebSandboxBackend::WebSandboxBackend(content::BrowserContext* browser_context)
    : browser_context_(browser_context) {
  CreateContents();
}

WebSandboxBackend::~WebSandboxBackend() {
  watchdog_.Stop();
  harness_poll_.Stop();
  DestroyContents();
}

void WebSandboxBackend::CreateContents() {
  content::WebContents::CreateParams create_params(browser_context_);
  // Never composited => no window, no GPU surface, no throttling surprises.
  create_params.is_never_composited = true;
  web_contents_ = content::WebContents::Create(create_params);
  web_contents_->SetOwnerLocationForDebug(FROM_HERE);
  web_contents_->SetAudioMuted(true);
  web_contents_->SetDelegate(this);
  Observe(web_contents_.get());

  initializing_ = true;
  web_contents_->GetController().LoadURL(GURL(kSandboxUrl), content::Referrer(),
                                         ui::PAGE_TRANSITION_AUTO_TOPLEVEL,
                                         std::string());
}

void WebSandboxBackend::DestroyContents() {
  harness_ready_ = false;
  initializing_ = false;
  harness_poll_.Stop();
  if (!web_contents_) {
    return;
  }
  Observe(nullptr);
  web_contents_->SetDelegate(nullptr);
  web_contents_.reset();
}

void WebSandboxBackend::Run(const std::string& code,
                            base::TimeDelta timeout,
                            ResultCallback callback) {
  if (IsBusy()) {
    CodeExecutionResult busy;
    busy.error = "sandbox busy: a snippet is already running";
    std::move(callback).Run(std::move(busy));
    return;
  }
  pending_code_ = code;
  pending_timeout_ = timeout;
  pending_callback_ = std::move(callback);

  if (!web_contents_) {
    CreateContents();
  }
  if (harness_ready_) {
    StartPendingRun();
    return;
  }
  // Kick off installation directly instead of waiting for a navigation
  // callback: retries cover the case where the document is not ready yet.
  InstallHarness();
}

void WebSandboxBackend::DidStartNavigation(
    content::NavigationHandle* navigation_handle) {
  if (!navigation_handle->IsInPrimaryMainFrame()) {
    return;
  }
  // A new document is coming; whatever harness existed is gone.
  harness_ready_ = false;
  harness_install_attempts_ = 0;
}

void WebSandboxBackend::DidFinishNavigation(
    content::NavigationHandle* navigation_handle) {
  if (!navigation_handle->IsInPrimaryMainFrame() ||
      !navigation_handle->HasCommitted()) {
    return;
  }
  InstallHarness();
}

void WebSandboxBackend::DocumentOnLoadCompletedInPrimaryMainFrame() {
  InstallHarness();
}

namespace {
// The renderer may not have a document ready the instant the WebContents is
// created, and the execute-JavaScript callback is not guaranteed to arrive when
// the script cannot run. Poll instead of trusting a single callback.
constexpr int kMaxHarnessInstallAttempts = 60;
constexpr base::TimeDelta kHarnessPollInterval = base::Milliseconds(300);
}  // namespace

void WebSandboxBackend::InstallHarness() {
  if (!web_contents_ || harness_ready_) {
    return;
  }
  content::RenderFrameHost* frame = web_contents_->GetPrimaryMainFrame();
  VLOG(1) << "[code_execution] InstallHarness frame=" << frame
          << " attempts=" << harness_install_attempts_;
  if (!frame) {
    return;
  }
  // Reinstalling is harmless: the bootstrap simply overwrites the entry point.
  // `harness_poll_` verifies afterwards; no callback is needed here.
  frame->ExecuteJavaScriptInIsolatedWorld(
      base::UTF8ToUTF16(kHarnessBootstrap), base::NullCallback(),
      kSandboxWorldId);

  // Start the independent poll loop once. It retries until the entry point
  // actually exists, regardless of whether any callback ever arrives.
  if (!harness_poll_.IsRunning()) {
    harness_poll_.Start(FROM_HERE, kHarnessPollInterval,
                        base::BindRepeating(&WebSandboxBackend::ProbeHarness,
                                            weak_factory_.GetWeakPtr()));
  }
}

void WebSandboxBackend::ProbeHarness() {
  if (!web_contents_ || harness_ready_) {
    return;
  }
  content::RenderFrameHost* frame = web_contents_->GetPrimaryMainFrame();
  if (!frame) {
    return;
  }

  ++harness_install_attempts_;
  if (harness_install_attempts_ > kMaxHarnessInstallAttempts) {
    VLOG(1) << "[code_execution] harness never installed";
    harness_poll_.Stop();
    if (!pending_callback_.is_null()) {
      CodeExecutionResult result;
      result.error = "sandbox harness failed to initialize";
      Finish(std::move(result));
    }
    return;
  }

  const std::string probe = std::string("typeof self.") + kHarnessEntryPoint;
  frame->ExecuteJavaScriptInIsolatedWorld(
      base::UTF8ToUTF16(probe),
      base::BindOnce(
          [](base::WeakPtr<WebSandboxBackend> self, base::Value value) {
            // Many probes can be in flight at once; once one succeeds the rest
            // must be ignored, otherwise each late reply re-arms the loop.
            if (!self || self->harness_ready_) {
              return;
            }
            const std::string* type =
                value.is_string() ? value.GetIfString() : nullptr;
            VLOG(1) << "[code_execution] probe attempt "
                    << self->harness_install_attempts_ << " -> "
                    << (type ? *type : std::string("<not a string>"));
            if (type && *type == "function") {
              self->harness_ready_ = true;
              self->harness_poll_.Stop();
              if (!self->pending_callback_.is_null()) {
                self->StartPendingRun();
              }
              return;
            }
            // Not there yet: reinstall and poll again.
            self->InstallHarness();
          },
          weak_factory_.GetWeakPtr()),
      kSandboxWorldId);
}

void WebSandboxBackend::StartPendingRun() {
  if (!web_contents_ || pending_callback_.is_null()) {
    return;
  }
  content::RenderFrameHost* frame = web_contents_->GetPrimaryMainFrame();
  if (!frame) {
    CodeExecutionResult result;
    result.error = "sandbox frame unavailable";
    Finish(std::move(result));
    return;
  }

  watchdog_fired_ = false;
  if (pending_timeout_.is_positive()) {
    watchdog_.Start(FROM_HERE, pending_timeout_,
                    base::BindOnce(&WebSandboxBackend::OnWatchdogFired,
                                   weak_factory_.GetWeakPtr()));
  }

  const std::string script =
      std::string(kHarnessEntryPoint) + "(" + QuoteAsJsString(pending_code_) +
      ")";
  frame->ExecuteJavaScriptInIsolatedWorld(
      base::UTF8ToUTF16(script),
      base::BindOnce(&WebSandboxBackend::OnRunFinished,
                     weak_factory_.GetWeakPtr()),
      kSandboxWorldId);
}

void WebSandboxBackend::OnRunFinished(base::Value value) {
  if (pending_callback_.is_null()) {
    return;  // Already finished by the watchdog.
  }
  watchdog_.Stop();
  Finish(ResultFromHarnessResponse(value));
}

void WebSandboxBackend::OnWatchdogFired() {
  if (pending_callback_.is_null()) {
    return;
  }
  watchdog_fired_ = true;
  // The snippet is spinning on the renderer main thread, so a polite close is
  // not enough; kill the process that hosts our hidden contents.
  if (web_contents_) {
    if (content::RenderFrameHost* frame = web_contents_->GetPrimaryMainFrame()) {
      frame->GetProcess()->ShutdownForBadMessage(
          content::RenderProcessHost::CrashReportMode::NO_CRASH_DUMP);
    }
  }
  CodeExecutionResult result;
  result.timed_out = true;
  result.error = "execution timed out";
  Finish(std::move(result));
}

void WebSandboxBackend::Finish(CodeExecutionResult result) {
  watchdog_.Stop();
  pending_code_.clear();
  // The renderer may be dead after a timeout; rebuild it for the next run.
  if (watchdog_fired_) {
    DestroyContents();
  }
  watchdog_fired_ = false;
  ResultCallback callback = std::move(pending_callback_);
  pending_callback_.Reset();
  if (callback) {
    // Post so callers never re-enter the sandbox from inside a WebContents or
    // renderer callback.
    base::SequencedTaskRunner::GetCurrentDefault()->PostTask(
        FROM_HERE, base::BindOnce(std::move(callback), std::move(result)));
  }
}

void WebSandboxBackend::PrimaryMainFrameRenderProcessGone(
    base::TerminationStatus status) {
  harness_ready_ = false;
  if (pending_callback_.is_null()) {
    // Nothing running: recreate the sandbox so the next Run() works.
    DestroyContents();
    return;
  }
  watchdog_.Stop();
  CodeExecutionResult result;
  result.crashed = true;
  result.error = "sandbox renderer terminated";
  DestroyContents();
  Finish(std::move(result));
}

void WebSandboxBackend::WebContentsDestroyed() {
  Observe(nullptr);
  harness_ready_ = false;
  if (!pending_callback_.is_null()) {
    watchdog_.Stop();
    CodeExecutionResult result;
    result.crashed = true;
    result.error = "sandbox closed";
    Finish(std::move(result));
  }
}

void WebSandboxBackend::CloseContents(content::WebContents* source) {
  // Sandbox pages must not close themselves.
}

bool WebSandboxBackend::ShouldSuppressDialogs(content::WebContents* source) {
  return true;
}

bool WebSandboxBackend::ShouldFocusPageAfterCrash(
    content::WebContents* source) {
  return false;
}

void WebSandboxBackend::CanDownload(
    const GURL& url,
    const std::string& request_method,
    base::OnceCallback<void(bool)> callback) {
  std::move(callback).Run(false);
}

bool WebSandboxBackend::IsWebContentsCreationOverridden(
    content::RenderFrameHost* opener,
    content::SiteInstance* source_site_instance,
    content::mojom::WindowContainerType window_container_type,
    const GURL& opener_url,
    const std::string& frame_name,
    const GURL& target_url) {
  return true;
}

content::WebContents* WebSandboxBackend::AddNewContents(
    content::WebContents* source,
    std::unique_ptr<content::WebContents> new_contents,
    const GURL& target_url,
    WindowOpenDisposition disposition,
    const blink::mojom::WindowFeatures& window_features,
    bool user_gesture,
    bool* was_blocked) {
  if (was_blocked) {
    *was_blocked = true;
  }
  return nullptr;
}

void WebSandboxBackend::RequestMediaAccessPermission(
    content::WebContents* contents,
    const content::MediaStreamRequest& request,
    content::MediaResponseCallback callback) {
  std::move(callback).Run(
      blink::mojom::StreamDevicesSet(),
      blink::mojom::MediaStreamRequestResult::PERMISSION_DISMISSED,
      std::unique_ptr<content::MediaStreamUI>());
}

bool WebSandboxBackend::CheckMediaAccessPermission(
    content::RenderFrameHost* render_frame_host,
    const url::Origin& security_origin,
    blink::mojom::MediaStreamType type) {
  return false;
}

bool WebSandboxBackend::ShouldAllowLazyLoad() {
  return false;
}

}  // namespace code_execution
