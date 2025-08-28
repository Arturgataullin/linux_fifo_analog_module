#!/bin/bash

for i in {1..4}; do
	(head -c 1 /dev/fifo_analog) &
done

wait
