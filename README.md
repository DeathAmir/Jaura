# Jaura

Jaura is an experimental native Windows web browser built with Jau and Chromium Embedded Framework (libcef). The original Jau module in `src/policy.jau` is compiled ahead of time into a COFF object and linked into Jaura (x86 uses Jau assembly and MASM /safeseh to retain Windows SafeSEH validation): it implements address/search routing, URL encoding classification, tab limits, tab switching and selection policy. The C++ layer is the CEF/Win32 ABI bridge; CEF renders actual web pages, rather than displaying a simulated browser. The browser chrome and new-tab interface use isolated embedded HTML/CSS with original Lucide SVG artwork.

- Tabs, back/forward, refresh/stop, home, editable address bar, keyboard shortcuts, popup-to-tab routing and download save dialogs.
- Google search from the address bar and home page.
- Live GitHub release and announcement feeds from this repository. Announcements are open issues labeled `announcement`. Release/issue content is untrusted text, not embedded HTML.
- Sandbox-enabled multiprocess CEF using the official bootstrap executable (CEF 138+). Does not disable web security or certificate checks.
- Native Windows x86 and x64 builds, plus compressed per-user Inno Setup installers and SHA-256 files.
- One shared CEF runtime, no Node.js/Electron framework, no debug libraries or symbols in the installer. CEF itself is large and required for rendering.

## Build on Windows

Install Visual Studio 2022 with Desktop development with C++, CMake, Python 3.12+, and Inno Setup 6. Build Jau-lang at commit `e486939742f71162b1312e215e7ae93e40fdd5ff` first (the CI does this automatically). Run:

```powershell
.\tools\build.ps1 -Arch x64 -Jauc "C:\Jau\build\Release\jauc.exe"
.\tools\build.ps1 -Arch x86 -Jauc "C:\Jau\build\Release\jauc.exe"
```

The build also creates a small online installer, `Jaura-Setup-Online-x64.exe` or `Jaura-Setup-Online-x86.exe`. It includes the application and bootstrap, downloads the exact official CEF archive at installation time, verifies its embedded SHA-256, and uses Windows tar.exe to extract it. The offline installer includes the runtime and requires no download. The online installer is for Windows 10/11 with tar.exe.

The build selects a common stable CEF version for both architectures from the official CEF distribution index, verifies its published SHA-1 and size, stages release binaries, tests the Jau object and runs a real CEF smoke page before producing `artifacts/Jaura-Setup-x64.exe` or `Jaura-Setup-x86.exe`. To reproduce a particular engine build, use `-CefVersion` with the recorded version in `dist/<arch>/cef-version.txt`. Do not distribute unsigned development builds as trusted production binaries. A small app DLL does not imply a small offline CEF runtime; the CI records actual installer and installed sizes.

## Google search

The default is ordinary Google search navigation and does not require credentials. Existing authorized Google Custom Search JSON API customers can optionally set `JAURA_GOOGLE_API_KEY` and `JAURA_GOOGLE_CX` in the environment **before** launching Jaura. Address-bar searches then request the API asynchronously, send the key in an HTTP header, render sanitized results in the browser, and fall back to ordinary Google when credentials or API access are unavailable. The home search always uses ordinary Google search. The API is closed to new customers and scheduled to stop January 1, 2027, according to [Google's documentation](https://developers.google.com/custom-search/v1/overview); do not rely on it for new deployments. No credential is embedded in binaries, pages, logs, or the repository.

## Limitations

This is an early browser, not a fully hardened or audited Chrome replacement. It uses CEF's sandbox but lacks a comprehensive privacy/settings UI, password manager, full browser extension support, accessibility audit, persisted tab restore, signed automatic updater, and advanced permission prompts. GitHub updates are informational and link to releases; they do not automatically download or execute updates. Test actual websites and keep the CEF engine current before wider distribution. The project is licensed GPL-3.0; CEF has its own included license and third-party notices.



### Browser chrome and site security

- Jaura hosts the sandboxed CEF view in a separate clipped native viewport; the address field and toolbar are rendered in a separate trusted HTML browser.
- Search results use the configured Google Programmable Search API; otherwise searches open Google directly. API credentials are never placed in the generated page.
- The shield uses Chromium's committed certificate and mixed-content state. Click it for the domain, issuer, and certificate expiry when available. It cannot determine registration expiry, a site's reputation, or the physical location of a server from TLS.
- Certificate errors are always blocked; DNS, offline, timeout, TLS and other network failures have their own explanation and retry link. Real HTTP server error responses are preserved.
- Jaura asks for permissions surfaced by CEF for the active HTTPS tab, identifies the requesting origin, and denies unknown/background requests. Chromium and OS restrictions still apply.
- Jaura.exe is explicitly used for subprocesses. Unsigned CEF bootstrap binaries receive Jaura version metadata; signed originals are left unchanged to preserve their signatures. The update includes only Jaura binaries and fonts, and accepts a matching original bootstrap.
- Run the Windows build with `-Diagnostics` for the renderer smoke diagnostic. The diagnostic checks HTML UI interaction; real-world certificate validation and permissions also need runtime checks on Windows.

### History, downloads and privacy

- Ctrl+H opens browsing history, Ctrl+J opens downloads, and Ctrl+Shift+N opens an isolated private tab. These actions are also available in the toolbar menu.
- Normal history and download records are stored in JSON files inside the local profile; clear them independently from their pages. Download files are never deleted when history is cleared. Download rows display their progress, allow pause/resume/cancel while in progress, and show completed files in Explorer. A Save As dialog lets the user choose the destination.
- Normal cookies are persisted by Chromium and can be allowed or blocked by default or for the current site; use the menu to clear the current profile's cookies. Cookie settings may be overridden by Chromium's other privacy policies.
- Private tabs share a separate CEF request context with an empty cache path, and their history and download records are never written to disk by Jaura. The in-memory private context and records are discarded after the last private tab closes. Explicitly saved download files remain. Private mode does not hide activity from websites, networks, or the operating system.
- Embedded SVGs are the original Lucide 0.456.0 icons (ISC license included with the installer), not hotlinked resources.
- Windows Actions publishes three distinct artifacts per architecture: Jaura-Setup-Offline, Jaura-Setup-Online, and Jaura-Update.

### HTML browser chrome

Jaura now uses an isolated, memory-only CEF browser for its full HTML toolbar, tab strip, address field, menu, TLS certificate inspector, history, downloads, cookies, permission prompts and download confirmation. Only that browser receives the native V8 bridge and its client rejects navigation outside the embedded document; regular web tabs have no privileged bridge. The real page view remains a separate sandboxed CEF browser. All toolbar buttons and page shortcuts invoke browser-process commands. Download confirmation saves to a unique file in Downloads or offers the system Save As dialog for choosing a location.

Windows CI runs a best-effort GUI diagnostic that clicks the actual HTML address form, home, add-tab, history, downloads, security and close-tab controls and records a marker only after their state changes are observed through the bridge. Hosted Windows runner limitations may prevent GUI diagnostics; the build log distinguishes this from compile/test success.


### Local setup and account
- The first launch offers English, Persian and German. Jaura's local dictionaries are in `ui/locales` and embedded at build time; its language selection is stored in the user's profile. Built-in UI and home page update immediately; Chromium DevTools' own language follows the locale selected at the next browser start. Websites retain their own languages.
- Panels overlay the right-hand area; the webpage remains visible and interactive outside the panel. Downloads offers a recent-items flyout and a full list. DevTools uses a right-hand native host with a close control.
- Tab creation and account calls are asynchronous; UI updates are coalesced and profile persistence is batched. These changes reduce avoidable UI stalls, but do not guarantee that all websites or GPU drivers cannot stall.
- Optional Google sign-in uses a system browser and the account broker at `https://irautox.ir:5676`. The client accepts trusted TLS only, retains its own session with Windows DPAPI, and receives name, verified email and optional avatar. No Google secrets or backend implementation are in this repository. Google credentials, deployment, and real network authorization must be configured by the operator. Google mail content and browsing-data synchronization are not requested.
