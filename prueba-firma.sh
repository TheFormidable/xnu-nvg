export PATH=/usr/bin:/bin:/usr/sbin:/sbin
R=$PWD; W=$(mktemp -d /tmp/pf.XXXXXX); clang -O1 tools/nvg_machowrap.c -o $W/wrap; printf '\177ELF%05000d' 7 > $W/e
cat > $W/probar.sh <<'IN'
export PATH=/usr/bin:/bin:/usr/sbin:/sbin
R=$1; W=$2; V=$3; KD=$W/$V
bash $R/tools/make_amfi_anchor.sh --keydir $KD 2>&1 | grep -E "^Done|rror"
KC=$KD/signing.keychain-db; H=$(openssl x509 -in $KD/leaf.cert.pem -noout -fingerprint -sha1 | sed 's/.*=//; s/://g')
echo "uid=$(id -u) HOME=$HOME"; echo "lista:"; security list-keychains -d user
security unlock-keychain -p "$(cat $KD/keychain.pass)" $KC
if [ $V = certs ]; then
  for c in intermediate root; do security add-certificates -k /Library/Keychains/System.keychain $KD/$c.cert.pem; echo "add $c rc=$?"; done
fi
if [ $V = system ]; then
  security import $KD/leaf.p12 -k /Library/Keychains/System.keychain -P x -T /usr/bin/codesign 2>&1
fi
old=$(security list-keychains -d user | tr -d '"')
security list-keychains -d user -s $old $KC
echo "lista despues:"; security list-keychains -d user
security find-identity -p codesigning $KC
$W/wrap $W/e $W/$V.nvgx
codesign -s $H --force --timestamp=none --keychain $KC $W/$V.nvgx; echo "rc=$?"
codesign --verify --strict -v $W/$V.nvgx; codesign -dvv $W/$V.nvgx 2>&1 | grep Authority
security list-keychains -d user -s $old
IN
echo "=== E sudo certs en System"; sudo -H bash $W/probar.sh $R $W certs
echo "=== F sudo -u usuario desde root"; sudo -H sh -c "sudo -u runner -H bash $W/probar.sh $R $W back"
true
