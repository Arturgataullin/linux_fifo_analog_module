obj-m += fifo_chardev.o
PWD := $(CURDIR)

LCC := /opt/mcst/lcc-1.27.23.e2k-v6.5.10-e2c3/bin/lcc
KERNEL_DIR ?= /home/vboxuser/Downloads/linux-5.10.0-3-open/modules/lib/modules/5.10.218-3-open-rt110-e2c3_gataullin/build
ARCH := e2k

all:
	make -C /lib/modules/$(shell uname -r)/build M=$(PWD) modules

clean:
	make -C /lib/modules/$(shell uname -r)/build M=$(PWD) clean

elb:
	make ARCH=$(ARCH) CC=$(LCC) -C $(KERNEL_DIR) M=$(PWD) modules

elb_clean:
	make ARCH=$(ARCH) CC=$(LCC) -C $(KERNEL_DIR) M=$(PWD) clean	
