# HTTP redirect credential boundary — regression and fix

Scope: `ultra::net::ExecuteRequest`, not a claim of full Fetch/CORS compliance.

## Reproduced defect
The original client copied request headers unchanged when following a redirect. A second real loopback HTTP server (different port), changed hostname, and HTTPS origin received Authorization/Cookie/Cookie2/Proxy-Authorization. The original parser also allowed a redirect to inject URL userinfo or switch to ws:// because the common URL parser supports WebSockets.

Adding real-server tests before the fix produced **68 checks, 5 failures, 0 skips**. No real tokens/accounts were used; test sentinels only. Evidence: `testing/evidence/2026-12-01/redirect-security-before.log`.

## Fix
- Compare normalized scheme, host and effective port for each hop.
- Strip sensitive credential/cookie headers when any origin component changes; retain them on same-origin redirects and retain non-sensitive headers.
- Reject redirect URL userinfo and non-HTTP(S) protocols before connecting to the redirect target.
- Preserve OpenSSL verification, redirect limit and existing response/method behavior.
- A missing entire network fixture returns77, not successful zero-check execution.

## Validation
`python3 tools/uboot/uboot.py --jobs 2 test net_tests webrt_tests`:
**net 68 checks,0 failures,0 skips; webrt 95 checks,0 failures**. Positive TLS, wrong-CA/hostname negatives, WebSocket and existing CORS/storage tests remain exercised. Only changed HTTP TU compiled; link consumers were rebuilt from actual changed archive inputs.

## Remaining risk
CORS still checks only the final response, cookies are not a complete browser jar/PSL implementation, DNS/URL behavior is a subset, WebSocket handshake path has separate policy boundaries, and process sandboxing is absent. A per-hop Fetch policy hook and standards tests are still required. This fix does not certify the network stack or make third-party scripts safe to run without permissions/isolation.
