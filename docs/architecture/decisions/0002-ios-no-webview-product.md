# ADR 0002 — Current no-WebView requirement supersedes old iOS wrapper decision

- Date: 2026-12-01
- Status: Accepted constraint; iOS engine/distribution solution remains OPEN
- Supersedes: `docs/adr/ADR-006-ios-wkwebview.md` only in its mandate to use WKWebView as the Ultra product's web runtime.

## Conflict
The older ADR says Ultra must follow a WKWebView model on iOS. The owner's present instructions explicitly prohibit a final Electron/CEF/WebView wrapper. Silently retaining the old mandate would violate the task; silently promising Blink distribution on every iOS device would be equally unjustified.

## Decision
- Do not implement or select WKWebView as the final Ultra product under this task.
- Preserve the old ADR as historical evidence and annotate its supersession.
- Treat iOS web-engine feasibility and distribution policy as open. A separately tested native-only profile may precede web compatibility, but is not proof of either today.
- No SUPPORTED/MSV/platform claim without actual build/run tests on that platform. No changes to repository platform policy beyond this explicit resolution of the owner's current constraint.

## Consequences
There is no automatic cross-platform web parity claim. Legal/store constraints and target distribution region require a later verified decision. Nothing in this ADR removes current working Linux code or changes upstream dependencies.
