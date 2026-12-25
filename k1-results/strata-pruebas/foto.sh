# foto NAME: captura y por mil de negro
S=/private/tmp/claude-501/s/609274332029/scratchpad/sp
screencapture -x $S/$1.png; sips -Z 320 -s format bmp $S/$1.png --out $S/x.bmp >/dev/null; n=$(python3 -I $S/neg.py $S/x.bmp); echo "$(date +%T) $1 negro=$n" | tee -a $S/pasos.txt; sips -Z 640 $S/$1.png --out $S/th_$1.png >/dev/null
