#!/bin/bash
# TESTCASE GENERATOR (producer) in the parallel-comparison harness: emits a
# testcase state vector per chain into the queue, then terminates. Each
# reimplementation-side consumer pulls one, renders via the shared renderer's
# memory channel, compares, and terminates.
QUEUE=$HOME/dep/queue
mkdir -p $QUEUE
for CH in "$@"; do
  echo "chain=$CH speed=16.7 light=7 time=49000" > $QUEUE/tc_${CH}.state
  echo "generated testcase $CH"
done
echo "pending: $(ls $QUEUE/*.state 2>/dev/null | wc -l)"
