#!/bin/bash
# make_amfi_anchor.sh (xnu-nvg B2, from the fork's tool of the same name): create, on this machine only, a private code-signing chain and the matching codeless AMFIAnchor
# provider kext, so that graphics payloads signed with this chain can load into Apple platform processes (WindowServer)
# with AMFI enabled, instead of needing amfi_get_out_of_my_way=0x1 amfi=0x80 in boot-args.
#
#   bash tools/make_amfi_anchor.sh --amfianchor <AMFIAnchor checkout> [options]
#
# What it does, following https://github.com/b00t0x/AMFIAnchor/blob/main/Docs/Signing.md :
#   1. Generates a dedicated RSA chain (4096-bit root and intermediate, 2048-bit leaf), each carrying the Code Signing
#      EKU and the platform marker 1.2.840.113635.100.6.22, exactly the tested AMFIAnchor profile.
#   2. Runs the AMFIAnchor project's own tools/make_injector.py (from the checkout you pass) against the PUBLIC root
#      certificate to build a codeless anchor kext for OpenCore.
#   3. Makes a keychain of its own with the leaf, for metal/install/nvgmetal_elfsign.sh, and prints its fingerprint.
#
# It NEVER writes a private key inside a git working tree, never uploads anything, and never reuses another project's
# signing identity. The keys stay in a local directory you control (default ~/xnu-nvg-signing). Only the public root
# certificate and the generated anchor kext are meant to leave this machine.
set -eu
umask 077

KEYDIR="${XNVG_SIGNING_DIR:-$HOME/xnu-nvg-signing}"
AMFIANCHOR=""
BUNDLE_ID="org.theformidable.xnu-nvg.AnchorInjector"
ANCHOR_ID="org.theformidable.xnu-nvg-signing"
ROOT_CN="xnu-nvg Root CA"
IM_CN="xnu-nvg Code Signing CA"
LEAF_CN="xnu-nvg Software Signing"
FORCE=0

die() { echo "make_amfi_anchor: $*" >&2; exit 1; }

while [ $# -gt 0 ]; do
  case "$1" in
    --amfianchor) AMFIANCHOR=${2:?}; shift 2;;
    --keydir) KEYDIR=${2:?}; shift 2;;
    --bundle-id) BUNDLE_ID=${2:?}; shift 2;;
    --anchor-id) ANCHOR_ID=${2:?}; shift 2;;
    --force) FORCE=1; shift;;
    -h|--help) sed -n '2,33p' "$0"; exit 0;;
    *) die "unknown option: $1";;
  esac
done

command -v openssl >/dev/null || die "openssl not found"
# Without --amfianchor (a user's Mac: no Python) the codeless provider is written here, in the format of AMFIAnchor
# 0.1.2's tools/make_injector.py (SPDX BSD-3-Clause, Copyright (c) 2026 b00t0x).
MKINJ=${AMFIANCHOR:+$AMFIANCHOR/tools/make_injector.py}
[ -z "$MKINJ" ] || [ -f "$MKINJ" ] || die "$MKINJ not found (clone https://github.com/b00t0x/AMFIAnchor)"

# Refuse to drop private keys inside any git repository: keys must never be committed or pushed.
abs() { ( cd "$(dirname "$1")" 2>/dev/null && printf '%s/%s\n' "$(pwd -P)" "$(basename "$1")" ); }
probe=$KEYDIR
while :; do
  parent=$(dirname "$probe")
  [ -e "$probe/.git" ] && die "refusing to create keys inside a git repository ($probe/.git exists); choose a --keydir outside any checkout"
  [ "$parent" = "$probe" ] && break
  probe=$parent
done

if [ -e "$KEYDIR" ] && [ "$FORCE" != 1 ]; then
  [ -z "$(ls -A "$KEYDIR" 2>/dev/null)" ] || die "$KEYDIR is not empty; move it aside or pass --force to add to it"
fi
mkdir -p "$KEYDIR"
chmod 700 "$KEYDIR"

CNF="$KEYDIR/amfi-signing-ca.cnf"
cat > "$CNF" <<'PROFILE'
# AMFIAnchor-compatible code-signing profile (public, carries no key material).
[req]
prompt = no
distinguished_name = subject
[subject]
CN = @CN@
[root_ca]
basicConstraints = critical,CA:TRUE
subjectKeyIdentifier = hash
authorityKeyIdentifier = keyid:always
keyUsage = critical,keyCertSign,cRLSign
[intermediate_ca]
basicConstraints = critical,CA:TRUE,pathlen:0
subjectKeyIdentifier = hash
authorityKeyIdentifier = keyid:always
keyUsage = critical,digitalSignature,keyCertSign,cRLSign
extendedKeyUsage = critical,codeSigning
1.2.840.113635.100.6.22 = DER:05:00
[code_signing]
basicConstraints = critical,CA:FALSE
subjectKeyIdentifier = hash
authorityKeyIdentifier = keyid:always
keyUsage = critical,digitalSignature
extendedKeyUsage = critical,codeSigning
1.2.840.113635.100.6.22 = DER:05:00
PROFILE

cd "$KEYDIR"
# LibreSSL (macOS's openssl) refuses an empty subject section and then ignores -subj: one config per name
cnf() { sed "s/@CN@/$1/" "$CNF" > "$KEYDIR/req.cnf"; printf '%s' "$KEYDIR/req.cnf"; }

gen() {  # make a key only if it is not there, so --force can resume without discarding a chain already in use
  [ -s "$1" ] || openssl genpkey -algorithm RSA -pkeyopt "rsa_keygen_bits:$2" -out "$1" 2>/dev/null
}

echo "== generating the signing chain in $KEYDIR (private; keep it off GitHub)"
gen root.key.pem 4096
[ -s root.cert.pem ] || openssl req -new -x509 -sha256 -days 3650 -key root.key.pem \
  -config "$(cnf "$ROOT_CN")" -extensions root_ca -out root.cert.pem

gen intermediate.key.pem 4096
openssl req -new -sha256 -key intermediate.key.pem -config "$(cnf "$IM_CN")" -out intermediate.csr.pem
openssl x509 -req -sha256 -days 1825 -in intermediate.csr.pem -CA root.cert.pem -CAkey root.key.pem \
  -CAcreateserial -extfile "$CNF" -extensions intermediate_ca -out intermediate.cert.pem 2>/dev/null

gen leaf.key.pem 2048
openssl req -new -sha256 -key leaf.key.pem -config "$(cnf "$LEAF_CN")" -out leaf.csr.pem
openssl x509 -req -sha256 -days 365 -in leaf.csr.pem -CA intermediate.cert.pem -CAkey intermediate.key.pem \
  -CAcreateserial -extfile "$CNF" -extensions code_signing -out leaf.cert.pem 2>/dev/null

openssl verify -CAfile root.cert.pem -untrusted intermediate.cert.pem leaf.cert.pem >/dev/null \
  || die "the generated chain does not verify"

# The whole chain, root last, for rcodesign --pem-file inputs.
cat leaf.cert.pem intermediate.cert.pem root.cert.pem > chain.cert.pem
chmod 600 ./*.key.pem

ANCHOR_KEXT="$KEYDIR/${BUNDLE_ID##*.}.kext"
rm -rf "$ANCHOR_KEXT"
echo "== building the codeless anchor kext with AMFIAnchor's own tool"
if [ -n "$MKINJ" ]; then
  python3 "$MKINJ" --certificate "$KEYDIR/root.cert.pem" \
    --bundle "$ANCHOR_KEXT" --bundle-id "$BUNDLE_ID" --anchor-id "$ANCHOR_ID" >/dev/null
else
  SPKI=$(openssl x509 -in root.cert.pem -pubkey -noout | openssl pkey -pubin -outform DER | openssl base64 -A)
  SKID=$(openssl x509 -in root.cert.pem -noout -text | awk '/Subject Key Identifier/ { getline; gsub(/[[:space:]:]/, ""); print; exit }')
  [ ${#SKID} = 40 ] && [ -n "$SPKI" ] || die "cannot read the root certificate's key"
  SKID=$(printf "$(printf '%s' "$SKID" | sed 's/../\\x&/g')" | openssl base64 -A)
  mkdir -p "$ANCHOR_KEXT/Contents"
  cat > "$ANCHOR_KEXT/Contents/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleIdentifier</key><string>$BUNDLE_ID</string>
<key>CFBundleName</key><string>${BUNDLE_ID##*.}</string>
<key>CFBundleVersion</key><string>1.0.0</string>
<key>CFBundleShortVersionString</key><string>1.0.0</string>
<key>CFBundlePackageType</key><string>KEXT</string>
<key>OSBundleRequired</key><string>Root</string>
<key>OSBundleLibraries</key><dict><key>org.b00t0x.AMFIAnchor</key><string>0.1.0</string></dict>
<key>IOKitPersonalities</key><dict><key>$BUNDLE_ID</key><dict>
  <key>CFBundleIdentifier</key><string>org.b00t0x.AMFIAnchor</string>
  <key>IOClass</key><string>AMFIAnchorProvider</string>
  <key>IOProviderClass</key><string>IOResources</string>
  <key>IOResourceMatch</key><string>IOKit</string>
  <key>IOMatchCategory</key><string>$BUNDLE_ID</string>
  <key>AMFIAnchorProviderID</key><string>$BUNDLE_ID</string>
  <key>AMFIAnchorConfig</key><dict><key>SchemaVersion</key><integer>1</integer>
    <key>Anchors</key><dict><key>$ANCHOR_ID</key><dict>
      <key>Enabled</key><true/><key>SPKI</key><data>$SPKI</data><key>SKID</key><data>$SKID</data>
    </dict></dict></dict>
</dict></dict>
</dict></plist>
PLIST
fi

LEAF_FP=$(openssl x509 -in leaf.cert.pem -noout -fingerprint -sha1 | sed 's/.*=//; s/://g' | tr 'A-F' 'a-f')

# A keychain of its own for Apple's codesign (metal/install/nvgmetal_elfsign.sh): the leaf and its chain, unlocked with a
# random password kept next to the keys, and codesign allowed to use the key without asking.
KC="$KEYDIR/signing.keychain-db"
if [ ! -f "$KC" ]; then
  openssl rand -hex 24 > keychain.pass; chmod 600 keychain.pass
  P12PW=$(openssl rand -hex 16)
  openssl pkcs12 -export -legacy -inkey leaf.key.pem -in leaf.cert.pem -certfile intermediate.cert.pem \
    -passout "pass:$P12PW" -out leaf.p12 2>/dev/null \
    || openssl pkcs12 -export -inkey leaf.key.pem -in leaf.cert.pem -certfile intermediate.cert.pem -passout "pass:$P12PW" -out leaf.p12
  chmod 600 leaf.p12
  security create-keychain -p "$(cat keychain.pass)" "$KC"
  security set-keychain-settings "$KC"   # no auto-lock timeout
  security unlock-keychain -p "$(cat keychain.pass)" "$KC"
  security import leaf.p12 -k "$KC" -P "$P12PW" -T /usr/bin/codesign >/dev/null
  # leaf.p12 already carries the intermediate: a duplicate import is fine, any other error is not.
  kc_import() { out=$(security import "$1" -k "$KC" 2>&1) || case "$out" in *"already exists"*) ;; *) echo "$out" >&2; return 1;; esac; }
  kc_import intermediate.cert.pem
  kc_import root.cert.pem
  security set-key-partition-list -S apple-tool:,apple:,codesign: -s -k "$(cat keychain.pass)" "$KC" >/dev/null
fi

cat <<EOF

Done. Private keys and the chain live in:
  $KEYDIR        (do NOT commit, push, or copy to GitHub)

Public material to use:
  root certificate (public): $KEYDIR/root.cert.pem
  anchor kext for OpenCore:  $ANCHOR_KEXT
  leaf fingerprint (sha1):   $LEAF_FP
  signing keychain:          $KC (password in $KEYDIR/keychain.pass)

Next:
  1) OpenCore: Lilu.kext, AMFIAnchor.kext (b00t0x/AMFIAnchor releases) and the anchor kext above, in that order.
  2) metal/install/nvgmetal_elfsign.sh BUNDLE $LEAF_FP $KC
EOF
