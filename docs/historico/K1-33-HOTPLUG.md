# K1-33: prevent a transient HPD from destroying published modes

K1-32 (2026-12-06, boot directory 20261206T134023Z): NVGFB lit at
08:40:57.780 local; NVGA registered the pipe before Metal at 08:40:57.891.
At 08:40:59.298, hotplug changed=0x7 and active index was lost.
CoreDisplay got bad-argument for modes 1..7, then asserted
IOFBGetPixelInformation / 0xe00002c2 in MPRebuildDevice.
The same mode relit at 08:41:00.580 (1.282 s later).

Reference: reference-driver docs/NVRMFB-HOTPLUG-LIFECYCLE.md (known handle queried
directly; no offline transition based on a failed query; retains scanout).
This is an independent adaptation using the xnu-nvg core, not a source
import. Two-second confirmation is a new policy chosen from the observed
bounce. Guarded enumeration stages changes, holds last real metadata
while pending, confirms explicit offline before removing the display, and
reprobes asynchronously without sleeping under the gate. A recovered
ordinary scanout can relight the previous mode. New flips are refused
while pending. No fake EDID, fake modes, or new private offsets.
A mode-0 pixel-information query can use the already programmed mode;
setDisplayMode still rejects 0.

Host tests cover short loss, failed direct query, recovery, sustained
loss. Timing, hotplug lifecycle, CoreDisplay association and physical
presentation still need a Mac test. The staged table is not a complete
solution for arbitrary concurrent mode-list changes.

K1-32 also shows no Xid69 or opcode 0x897 refusals in its captured
experimental boot, three successful sampled tiled snapshots, four
Standin attempts with one 33,177,600-byte allocation refusal, and a
33,423,360-byte image allocation failure. Other remaining issues:
IOPresentment AGDC open/no entries, section kind 16 in fragment NVuc,
linked private functions, AIR static constant, BGR10A2 pitch, system
memory mappings. This commit does not pretend to resolve these.
