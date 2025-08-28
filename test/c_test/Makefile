
LCC := /opt/mcst/lcc-1.27.23.e2k-v6.5.10-e2c3/bin/lcc
TARGET := rw_test r_test w_test
ELB_TARGET := elb_rw_test elb_r_test elb_w_test
all: $(TARGET) 

rw_test: rw_test.c
	gcc $< -o $@

r_test: r_test.c
	gcc $< -o $@

w_test: w_test.c
	gcc $< -o $@

clean:
	rm -f $(TARGET)


elb: $(ELB_TARGET) 

elb_rw_test: rw_test.c
	$(LCC) $< -o $@

elb_r_test: r_test.c
	$(LCC) $< -o $@

elb_w_test: w_test.c
	$(LCC) $< -o $@

elb_clean:
	rm -f $(ELB_TARGET)
	

