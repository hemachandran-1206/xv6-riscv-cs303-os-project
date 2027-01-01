#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

volatile int count = 0;

void
handler(void)
{
    printf("alarm %d\n", ++count);

    asm volatile("li a0, 999");

    sigreturn();
}

int
main(void)
{
    int value = 12345;

    sigalarm(3, handler);

    asm volatile("mv a0, %0" : : "r"(value) : "a0");

    for(volatile int i = 0; i < 1000000000; i++)
        ;

    int result;
    asm volatile("mv %0, a0" : "=r"(result));

    sigalarm(0, 0);

    printf("a0 after sigreturn = %d\n", result);

    exit(0);
}
