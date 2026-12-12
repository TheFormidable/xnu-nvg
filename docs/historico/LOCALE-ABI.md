# Stage 27: C locale and Unicode iconv

Physical stage 26: internal 258017, legacy 586/160, guest 625/121; 20 native fixtures and 27 Python tests passed, six skipped. Adds 25 exact libc imports, including the two GLIBC_2.3 aliases. Stage 25 report predicts 26 matching relocations (wcstoul twice), guest 651/95; verify physical counts.

C/POSIX only: immutable opaque singleton locale handle, per-thread guest locale selection, no host-global locale mutation, explicit ASCII classification and stateless 8-byte Linux mbstate. Numeric _l conversions use a native C locale, not guest layout. nl_langinfo_l supports CODESET and decimal/thousands separators only. Other items return empty string and ENOTSUP. No UTF-8 locale, locale struct dereferencing, locale-aware date formatting, or gettext yet.

iconv uses native conversion for ASCII, Latin-1, UTF-8 and explicit-endian UTF-16/32 (WCHAR_T mapped to UTF-32LE). Handles are monotonic guest tokens; native conversions serialized, with error translation and stale-handle rejection. No transliteration or ignore suffixes, no arbitrary encoding modules. Native conversion details may differ. No vendor execution or GPU dispatch. reference-driver untouched.

Run bash run_abi_gate.sh and bash native/run_nvrm_vfd_probe.sh.
