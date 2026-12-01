// Copyright 2026 The Chromium Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#ifndef COMPONENTS_CODE_EXECUTION_WEB_SANDBOX_BACKEND_H_
#define COMPONENTS_CODE_EXECUTION_WEB_SANDBOX_BACKEND_H_

#include <memory>
#include <string>

#include "base/memory/raw_ptr.h"
#include "base/memory/weak_ptr.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "base/values.h"
#include "components/code_execution/code_execution_result.h"
#include "content/public/browser/web_contents_delegate.h"
#include "content/public/browser/web_contents_observer.h"
#include "url/origin.h"

namespace content {
class BrowserContext;
class NavigationHandle;
class WebContents;
}  // namespace content

namespace code_execution {

// Runs untrusted JavaScript in a hidden, never-composited WebContents.
//
// The renderer process supplies the isolation: the document is loaded from a
// `data:` URL (opaque origin), so the snippet has no filesystem access, no
// network access, and no reach into the browser process. A watchdog timer
// terminates the renderer if the snippet runs past its deadline.
//
// The snippet must be synchronous: content's ExecuteJavaScript* APIs have no
// promise resolution, so an async function's return value is not observable.
class WebSandboxBackend : public content::WebContentsDelegate,
                          public content::WebContentsObserver {
 public:
  using ResultCallback = base::OnceCallback<void(CodeExecutionResult)>;

  explicit WebSandboxBackend(content::BrowserContext* browser_context);
  ~WebSandboxBackend() override;

  WebSandboxBackend(const WebSandboxBackend&) = delete;
  WebSandboxBackend& operator=(const WebSandboxBackend&) = delete;

  // True once the harness page has loaded and the entry point is installed.
  bool IsReady() const { return harness_ready_; }

  // True while a snippet is executing.
  bool IsBusy() const { return !pending_callback_.is_null(); }

  // Runs |code| and reports the result through |callback|. If a run is already
  // in flight the callback is invoked immediately with an error.
  void Run(const std::string& code,
           base::TimeDelta timeout,
           ResultCallback callback);

  // content::WebContentsDelegate:
  void CloseContents(content::WebContents* source) override;
  bool ShouldSuppressDialogs(content::WebContents* source) override;
  bool ShouldFocusPageAfterCrash(content::WebContents* source) override;
  void CanDownload(const GURL& url,
                   const std::string& request_method,
                   base::OnceCallback<void(bool)> callback) override;
  bool IsWebContentsCreationOverridden(
      content::RenderFrameHost* opener,
      content::SiteInstance* source_site_instance,
      content::mojom::WindowContainerType window_container_type,
      const GURL& opener_url,
      const std::string& frame_name,
      const GURL& target_url) override;
  content::WebContents* AddNewContents(
      content::WebContents* source,
      std::unique_ptr<content::WebContents> new_contents,
      const GURL& target_url,
      WindowOpenDisposition disposition,
      const blink::mojom::WindowFeatures& window_features,
      bool user_gesture,
      bool* was_blocked) override;
  void RequestMediaAccessPermission(
      content::WebContents* contents,
      const content::MediaStreamRequest& request,
      content::MediaResponseCallback callback) override;
  bool CheckMediaAccessPermission(content::RenderFrameHost* render_frame_host,
                                  const url::Origin& security_origin,
                                  blink::mojom::MediaStreamType type) override;
  bool ShouldAllowLazyLoad() override;

  // content::WebContentsObserver:
  void DidStartNavigation(content::NavigationHandle* navigation_handle) override;
  void DidFinishNavigation(content::NavigationHandle* navigation_handle) override;
  void DocumentOnLoadCompletedInPrimaryMainFrame() override;
  void PrimaryMainFrameRenderProcessGone(
      base::TerminationStatus status) override;
  void WebContentsDestroyed() override;

 private:
  void CreateContents();
  void DestroyContents();
  void InstallHarness();
  void ProbeHarness();
  void StartPendingRun();
  void OnRunFinished(base::Value result);
  void OnWatchdogFired();
  void Finish(CodeExecutionResult result);

  raw_ptr<content::BrowserContext> browser_context_;
  std::unique_ptr<content::WebContents> web_contents_;
  bool harness_ready_ = false;
  int harness_install_attempts_ = 0;
  bool initializing_ = false;
  bool watchdog_fired_ = false;

  // Polls until the harness entry point exists. Independent of any callback,
  // because the renderer may silently drop execute-JS requests before its
  // document is ready.
  base::RepeatingTimer harness_poll_;

  // Queued run (code is stored until the harness is ready).
  std::string pending_code_;
  base::TimeDelta pending_timeout_;
  ResultCallback pending_callback_;

  base::OneShotTimer watchdog_;

  base::WeakPtrFactory<WebSandboxBackend> weak_factory_{this};
};

}  // namespace code_execution

#endif  // COMPONENTS_CODE_EXECUTION_WEB_SANDBOX_BACKEND_H_
