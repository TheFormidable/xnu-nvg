# Stage 28: calendar ABI and regression correction

Physical stage 27: internal 258017, legacy 612/134, guest 651/95. All 21 native fixtures passed, 27 Python passed, one failed and six skipped. The failing assertion expected __strtod_l to remain unbound after stage 27 intentionally implemented it. Updated assertion requires exact libc GLIBC_2.2.5 resolution and rejects wrong provider/version.

Adds localtime/localtime_r/strftime (GLIBC_2.2.5), __strftime_l/__wcsftime_l (GLIBC_2.3). Linux tm is 56 bytes; explicit field conversion, real host timezone and native C locale, TLS result for localtime. Timezone abbreviation pointer belongs to native libc; TZ changes must be externally serialized. Formatting limited to reviewed portable specifiers; GNU modifiers and epoch formatting refused. Native C locale formatting is not guaranteed byte-identical to glibc for every date or timezone. No proprietary execution or GPU commands. No reference-driver changes.

Forecast from prior inventory: seven relocations, guest 658/88, legacy 619/127. Confirm with new report. Run bash run_abi_gate.sh and bash native/run_nvrm_vfd_probe.sh.
