p=$1
top -l 3 -s 20 -n 8 -o cpu -stats pid,command,cpu > $p-top.txt &
for i in 1 2 3; do date +%s > $p-ioreg-$i.time; ioreg -r -c NVGAccelerator -l -w0 > $p-ioreg-$i.txt; [ $i -lt 3 ] && sleep 30; done
wait
