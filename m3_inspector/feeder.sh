#!/bin/bash
F=${1:-F101}; N=${2:-4}
for i in $(seq 1 $N); do
  p=/tmp/atc_${F}_leg$i.log
  for j in $(seq 1 50); do echo "$F leg$i radar record $j"; done > $p
  h=$(sha256sum $p | cut -d' ' -f1)
  echo "$F $((i-1)) $p $h $N" > /tmp/atc_legdone
  sleep ${3:-0}
done
