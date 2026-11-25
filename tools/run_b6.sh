#!/bin/bash
# B6 clash test: near-miss traffic + fake TV rewriting tone every 10 s for
# 10 minutes, with remote holds along the way. Needs serlog.py running for
# all three boards (logs/nano_a.log, logs/nano_b.log, logs/mega.log).
cd "$(dirname "$0")/../logs"
mark(){ for f in nano_a nano_b mega; do echo "~~~ $1 $(date +%T)" >> $f.log; done; }
mark "B6 start"
echo 3 > mega.log.in; sleep 1; echo f > mega.log.in
for i in 1 2 3 4; do
  sleep 120
  mark "B6 hold $i"; echo h > mega.log.in
done
sleep 120
mark "B6 end"
echo s > mega.log.in; echo s > nano_b.log.in; sleep 2
echo f > mega.log.in; sleep 1; echo 1 > mega.log.in
