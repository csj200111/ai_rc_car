#include <assert.h>
#include <stdio.h>
#include "WiredProtocol.h"
static void send(WiredProtocol *p, const char *s, uint32_t t)
{
    while (*s) WP_Byte(p, (unsigned char)*s++, t);
}
int main(void)
{
    WiredProtocol p;
    WP_Init(&p, 1000, 250);
    assert(p.duty == 0 && !p.armed);
    send(&p, "PWM 25\n", 0);
    assert(!p.duty && p.reason == WP_NOT_ARMED);
    send(&p, "ARM\r\nPWM 25\r\n", 10);
    assert(p.armed && p.duty == 25);
    send(&p, "PWM 50\n", 200);
    assert(p.duty == 50);
    send(&p, "STATUS\n", 1199);
    assert(p.duty == 50);
    WP_Poll(&p, 1200);
    assert(!p.duty && !p.armed && p.timeout_count == 1);
    send(&p, "PWM 50\n", 1201);
    assert(!p.duty); /* Buffered/repeated duty cannot restart after timeout. */
    send(&p, "ARM\nPWM 25\nSTOP\n", 1300);
    assert(!p.duty && !p.armed);
    send(&p, "ARM\nPWM 25\nPWM 26\n", 1400);
    assert(!p.duty && p.reason == WP_BAD_COMMAND);
    send(&p, "ARM\nPWM 50\nabcdefghijklmnopARM\nPWM 25\n", 1500);
    assert(!p.duty && !p.armed); /* Overlong suffix cannot arm. */
    send(&p, "ARM\nPWM 25\nPW", 1600);
    WP_Poll(&p, 1850);
    send(&p, "M 50\n", 1851);
    assert(!p.duty && !p.armed);
    send(&p, "ARM\nPWM 25\n", 1900);
    WP_Byte(&p, 0, 1901);
    send(&p, "ARM\nPWM 50\n", 1902);
    assert(!p.duty && !p.armed);
    send(&p, "ARM\nPWM 50\n", 2000);
    WP_Fault(&p, WP_UART_ERROR);
    send(&p, "PWM 25\n", 2001);
    assert(!p.duty && !p.armed);
    WP_Init(&p, 1000, 250);
    send(&p, "ARM\nPWM 25\n", UINT32_MAX - 499U);
    WP_Poll(&p, 499);
    assert(p.duty == 25);
    WP_Poll(&p, 500);
    assert(!p.duty && p.reason == WP_TIMEOUT);
    WP_Init(&p, 1000, 250);
    send(&p, "ARM\nPW", 1);
    send(&p, "M 25\n", 200);
    assert(p.duty == 25); /* A fragmented complete command is accepted. */
    send(&p, "PWM 25junk\n", 210);
    assert(!p.duty && !p.armed);
    send(&p, "ARM\nPWM 50\nPWM 0\n", 220);
    assert(!p.duty && !p.armed);
    WP_Init(&p, 1000, 250); /* Reboot must not retain permission or duty. */
    send(&p, "PWM 50\n", 230);
    assert(!p.duty && !p.armed);
    puts("PASS: startup, arm, duty, STOP, timeout, no auto-restart, invalid/overflow/partial/NUL/UART, tick wrap");
    return 0;
}
