#!/bin/bash

for i in {1..4}; do
	(echo -n "$i" > /dev/fifo_analog) &
done

wait
