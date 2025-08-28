#include <stdio.h>
#include <stdlib.h>
#include <fcntl.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>
#define PATH "/dev/fifo_analog"

int main(void) {
    int fd = open(PATH, O_RDWR);
    if (fd < 0) {
        perror("failed to open device");
        return 1;
    }
    
    ssize_t written = write(fd, "a", 1);
    if (written < 0) {
        perror("write failed");
        close(fd);
        return 1;
    }
    printf("written: %zd bytes\n", written);
    
    char buf[4] = {0};
    ssize_t read_bytes = read(fd, buf, 1);
    if (read_bytes < 0) {
        perror("Read failed");
        close(fd);
        return 1;
    }
    printf("read: %zd bytes - '%s'\n", read_bytes, buf);
    
    close(fd);
    return 0;
}
