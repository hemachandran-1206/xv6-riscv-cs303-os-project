#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

volatile int active = 0;
volatile int max_active = 0;
volatile int count = 0;

void
handler(void)
{
    active++;

    if(active > max_active)
        max_active = active;

    // Keep the handler busy.
    for(volatile int i = 0; i < 1000000000; i++)
        ;

    active--;
    count++;

    sigreturn();
}

int
main(void)
{
    sigalarm(1, handler);

    while(count < 3)
        ;

    sigalarm(0, handler);

    printf("Handler executions = %d\n", count);
    printf("Maximum simultaneous handlers = %d\n", max_active);

    if(max_active == 1)
        printf("TEST PASSED: No nested alarms\n");
    else
        printf("TEST FAILED: Nested alarm detected\n");

    exit(0);
}
