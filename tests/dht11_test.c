#include <sys/types.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdio.h>
#include <string.h>
#include <poll.h>
#include <signal.h>
#include <unistd.h>

int main(int argc, char* argv[])
{
    int fd = open("/dev/mydht11", O_RDWR);
    if(fd < 0)
    {
        printf("open failed\n");
        return -1;
    }

    while(1)
    {
        unsigned char buf[4] = {0};
        int ret = read(fd, buf, 4);
        if(ret != 4)
        {
            printf("read failed\n");
            return -1;
        }
        printf("humidity: %d.%d%%, temperature: %d.%dC\n", buf[0], buf[1], buf[2], buf[3]);
        sleep(2);
    }
    close(fd);
    return 0;
}