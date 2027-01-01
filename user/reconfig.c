#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

volatile int count1 = 0;
volatile int count2 = 0;

void
handler1(void)
{
    count1++;
    sigreturn();
}

void
handler2(void)
{
    count2++;
    sigreturn();
}

int
main(void)
{
    sigalarm(2, handler1);

    while(count1 < 3)
        ;

    int old_count = count1;

    sigalarm(4, handler2);

    while(count2 < 3)
        ;

    sigalarm(0, handler2);

    printf("Handler 1 count = %d\n", count1);
    printf("Handler 2 count = %d\n", count2);

    if(count1 == old_count && count2 >= 3)
        printf("TEST PASSED\n");
    else
        printf("TEST FAILED\n");

    exit(0);
}
