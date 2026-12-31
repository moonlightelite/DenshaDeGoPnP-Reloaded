#!/bin/bash
# The parallel-comparison harness (the user's producer/consumer directive):
#   gen_testcases.sh  - TESTCASE GENERATOR: emits a <chain,speed> state vector
#                       per chain into the queue, then terminates.
#   consumer.sh       - CONSUMER (one per parallel comparison): claims a
#                       testcase, writes its state DIRECTLY INTO the shared
#                       renderer's memory (write_state.py), waits for that
#                       mark's screenshot, reports, terminates for the mark.
#   spawn_renderer.sh - ONE long-lived impl armed with the multi-mark capture;
#                       the consumers race it via the memory-write channel.
# Finding: the RPi's single software GL cannot run two impl instances
# concurrently (SIGSEGV-class on the 2nd). The shared-renderer design keeps
# the COMPARISONS parallel (consumers + memory writes) while one renderer
# serves them serially.
QUEUE=$HOME/dep/queue
pkill -9 -x dgf_cr.new 2>/dev/null; sleep 2
[ -d "$QUEUE" ] || mkdir -p "$QUEUE"
# seed 3 testcases for a demo comparison cycle
for CH in 7000 9500 11800; do
  echo "chain=$CH speed=16.7 light=7 time=49000" > $QUEUE/tc_${CH}.state
done
bash /tmp/spawn_renderer.sh "7000,9500,11800" > /tmp/r.out 2>&1
bash /tmp/consumer.sh 0 > /tmp/cc0.out 2>&1 &
bash /tmp/consumer.sh 1 > /tmp/cc1.out 2>&1 &
wait
echo "consumers:"; cat /tmp/cc0.out /tmp/cc1.out
echo "captured comparisons: $(ls $HOME/dep/cmp_*.ppm 2>/dev/null | wc -l)"
