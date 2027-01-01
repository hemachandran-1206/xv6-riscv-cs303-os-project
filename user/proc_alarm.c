#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

void
handler(void)
{
    printf("Alarm in process %d\n", getpid());
    sigreturn();
}

int
main(void)
{
    int pid = fork();

    if(pid == 0) {
        // Child process
        sigalarm(2, handler);

        for(volatile int i = 0; i < 1000000000; i++)
            ;

        sigalarm(0, handler);
        exit(0);
    }
    else if(pid > 0) {
        // Parent process
        sigalarm(3, handler);

        for(volatile int i = 0; i < 1000000000; i++)
            ;

        sigalarm(0, handler);
        wait(0);
    }

    printf("Both processes completed\n");
    exit(0);
}
