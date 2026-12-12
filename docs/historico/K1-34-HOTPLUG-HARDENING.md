# K1-34 — framebuffer hotplug hardening

Based on K1-33 f511bd0. No diagnosis of APFS corruption is claimed.
- First uncertainty opens one 2-second window; repeated events do not extend it.
- Unknown state after that is DEGRADED, at most three 5-second automatic reprobes per unresolved episode (STALE/DEGRADED transitions do not reset the budget), then waits for HPD/explicit probe. Does not invent a disconnected monitor or submit flips without evidence. A permanent KAPI failure can still prevent presentation; the deadline is no longer the reason and retries are bounded.
- STALE: KAPI confirms the active timing and compatible head/connector, but the complete list differs. Keep real published IDs and scanout; allow external flips through normal KAPI validation, refuse new modesets until a coherent list returns. A same-membership list is reordered to old IDs. True disappearance is confirmed by a direct offline answer after debounce.
- Separate per-instance scratch allocated once; core checks capacity and pointer; only populated/changed entries copied. Size printed at start and in host tests.
- Mode, pixel, timing, aperture and connection readers use the controller gate. Connection callback outside gate, target retained during invocation; pending notification retained until enabled. An already dispatched callback may finish after unregister; no guarantee for external opaque context lifetime.
- Fix target no_kernel_map assignment after nvgfb_open zeros core; fLit only after successful aperture. 
- No new private offsets, no GPU/EFI/auxKC changes in this commit. Host tests are not macOS or hardware validation. Counts and mode list are separate IOFramebuffer API calls; cross-call enumeration changes at a confirmed disconnect remain possible. A permanently changed mode set is retained in STALE until reconnection or explicit redesign; not a full arbitrary mode-ID registry.
