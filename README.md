test (bash scripts and c-lang progs) fill buffer with symbols
	(bash fills with 4 bytes parallel)
	

to test fifo analog run this functions so many times as you want

buf size is 10 b, so you can put 10 symbs without reading, after that write process sleep until buf is full

if process is sleep, you can end it by Ctrl+z -> jobs (get id of stopped proc) -> kill %id 

P.S. you can read fifo bufer file (/proc/fifo_buf), for example cat /proc/fifo_buf
after insmod, change file access roots by sudo chmod 666 /dev/fifo_analog
