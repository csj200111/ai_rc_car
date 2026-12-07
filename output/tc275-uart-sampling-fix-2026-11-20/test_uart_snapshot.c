#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include "WiredProtocol.h"
typedef uint32_t uint32;
#define TRUE 1
typedef struct _Ifx_ASCLIN_FLAGS_Bits
{
    unsigned int TH:1;                      /**< \brief [0:0] Transmit Header End Flag (rh) */
    unsigned int TR:1;                      /**< \brief [1:1] Transmit Response End Flag (rh) */
    unsigned int RH:1;                      /**< \brief [2:2] Receive Header End Flag (rh) */
    unsigned int RR:1;                      /**< \brief [3:3] Receive Response End Flag (rh) */
    unsigned int reserved_4:1;              /**< \brief \internal Reserved */
    unsigned int FED:1;                     /**< \brief [5:5] Falling Edge from Level 1 to Level 0 Detected (rh) */
    unsigned int RED:1;                     /**< \brief [6:6] Rising Edge from Level 0 to Level 1 Detected (rh) */
    unsigned int reserved_7:6;              /**< \brief \internal Reserved */
    unsigned int TWRQ:1;                    /**< \brief [13:13] Transmit Wake Request Flag (rh) */
    unsigned int THRQ:1;                    /**< \brief [14:14] Transmit Header Request Flag (rh) */
    unsigned int TRRQ:1;                    /**< \brief [15:15] Transmit Response Request Flag (rh) */
    unsigned int PE:1;                      /**< \brief [16:16] Parity Error Flag (rh) */
    unsigned int TC:1;                      /**< \brief [17:17] Transmission Completed Flag (rh) */
    unsigned int FE:1;                      /**< \brief [18:18] Framing Error Flag (rh) */
    unsigned int HT:1;                      /**< \brief [19:19] Header Timeout Flag (rh) */
    unsigned int RT:1;                      /**< \brief [20:20] Response Timeout Flag (rh) */
    unsigned int BD:1;                      /**< \brief [21:21] Break Detected Flag (rh) */
    unsigned int LP:1;                      /**< \brief [22:22] LIN Parity Error Flag (rh) */
    unsigned int LA:1;                      /**< \brief [23:23] LIN Autobaud Detection Error Flag (rh) */
    unsigned int LC:1;                      /**< \brief [24:24] LIN Checksum Error Flag (rh) */
    unsigned int CE:1;                      /**< \brief [25:25] Collision Detection Error Flag (rh) */
    unsigned int RFO:1;                     /**< \brief [26:26] Receive FIFO Overflow Flag (rh) */
    unsigned int RFU:1;                     /**< \brief [27:27] Receive FIFO Underflow Flag (rh) */
    unsigned int RFL:1;                     /**< \brief [28:28] Receive FIFO Level Flag (rh) */
    unsigned int reserved_29:1;             /**< \brief \internal Reserved */
    unsigned int TFO:1;                     /**< \brief [30:30] Transmit FIFO Overflow Flag (rh) */
    unsigned int TFL:1;                     /**< \brief [31:31] Transmit FIFO Level Flag (rh) */
} Ifx_ASCLIN_FLAGS_Bits;
typedef union
{
    unsigned int U;                         /**< \brief Unsigned access */
    signed int I;                           /**< \brief Signed access */
    Ifx_ASCLIN_FLAGS_Bits B;                /**< \brief Bitfield access */
} Ifx_ASCLIN_FLAGS;
volatile uint32 wired_ready = 0;
volatile uint32 wired_baud_hz = 0;
volatile uint32 wired_rx_bytes = 0;
volatile uint32 wired_valid_count = 0;
volatile uint32 wired_invalid_count = 0;
volatile uint32 wired_timeout_count = 0;
volatile uint32 wired_uart_errors = 0;
volatile uint32 wired_frame_errors = 0;
volatile uint32 wired_parity_errors = 0;
volatile uint32 wired_rx_overflows = 0;
volatile uint32 wired_first_error_flags = 0;
volatile uint32 wired_last_error_flags = 0;
volatile uint32 wired_tx_dropped = 0;
volatile uint32 wired_armed = 0;
volatile uint32 wired_reason = 0;
typedef struct { volatile Ifx_ASCLIN_FLAGS FLAGS; } Ifx_ASCLIN;
static Ifx_ASCLIN MODULE_ASCLIN0;
static uint32 MODULE_STM0 = 20;
static WiredProtocol wiredProtocol;
static int wiredReady = 1, wiredReplyPending;
static unsigned flushes, clears;
static uint32 IfxStm_getLower(uint32 *s) { return *s; }
static void IfxAsclin_flushRxFifo(Ifx_ASCLIN *u) {
    assert(wired_first_error_flags != 0);
    assert(wired_last_error_flags == u->FLAGS.U);
    assert(wiredProtocol.duty == 0 && wiredProtocol.armed == 0);
    ++flushes;
    /* A later hardware event must not alter the already recorded snapshot. */
    u->FLAGS.B.RFO = 1;
}
static void IfxAsclin_clearAllFlags(Ifx_ASCLIN *u) { ++clears; u->FLAGS.U = 0; }
static uint32 IfxAsclin_getRxFifoFillLevel(Ifx_ASCLIN *u) { (void)u; return 0; }
static uint32 IfxAsclin_readRxData(Ifx_ASCLIN *u) { (void)u; assert(0); return 0; }
static void Wired_Service(void)
{
    uint32 budget = 32;
    Ifx_ASCLIN_FLAGS flags;
    Ifx_ASCLIN *uart = &MODULE_ASCLIN0;
    if (!wiredReady) return;
    if (WP_Poll(&wiredProtocol, IfxStm_getLower(&MODULE_STM0))) wiredReplyPending = TRUE;
    /* One hardware read: all error decisions/diagnostics use this snapshot. */
    flags.U = uart->FLAGS.U;
    if (flags.B.FE || flags.B.PE || flags.B.RFO)
    {
        if (wired_first_error_flags == 0U) wired_first_error_flags = flags.U;
        wired_last_error_flags = flags.U;
        if (flags.B.FE) ++wired_frame_errors;
        if (flags.B.PE) ++wired_parity_errors;
        if (flags.B.RFO) ++wired_rx_overflows;
        WP_Fault(&wiredProtocol, WP_UART_ERROR);
        IfxAsclin_flushRxFifo(uart);
        IfxAsclin_clearAllFlags(uart);
        ++wired_uart_errors;
        wiredReplyPending = TRUE;
        return;
    }
    while (budget-- && IfxAsclin_getRxFifoFillLevel(uart))
    {
        unsigned char byte = (unsigned char)IfxAsclin_readRxData(uart);
        ++wired_rx_bytes;
        if (WP_Byte(&wiredProtocol, byte, IfxStm_getLower(&MODULE_STM0)))
            wiredReplyPending = TRUE;
    }
}


static void send(const char *s) { while (*s) WP_Byte(&wiredProtocol, (unsigned char)*s++, MODULE_STM0); }
int main(void) {
    uint32 first;
    assert(sizeof(Ifx_ASCLIN_FLAGS) == 4);
    WP_Init(&wiredProtocol, 1000, 250);
    send("ARM\nPWM 25\n");
    assert(wiredProtocol.duty == 25);
    MODULE_ASCLIN0.FLAGS.B.FE = 1;
    first = MODULE_ASCLIN0.FLAGS.U;
    Wired_Service();
    assert(wired_frame_errors == 1 && wired_parity_errors == 0 && wired_rx_overflows == 0);
    assert(wired_uart_errors == 1 && wiredReplyPending);
    assert(wired_first_error_flags == first && wired_last_error_flags == first);
    assert(wiredProtocol.reason == WP_UART_ERROR && wiredProtocol.discard);
    send("\nPWM 25\n");
    assert(wiredProtocol.reason == WP_NOT_ARMED && wiredProtocol.duty == 0);
    MODULE_ASCLIN0.FLAGS.B.PE = 1;
    MODULE_ASCLIN0.FLAGS.B.RFO = 1;
    Wired_Service();
    assert(wired_first_error_flags == first && wired_last_error_flags != first);
    assert(wired_frame_errors == 1 && wired_parity_errors == 1 && wired_rx_overflows == 1);
    assert(wired_uart_errors == 2 && flushes == 2 && clears == 2);
    Wired_Service();
    assert(wired_uart_errors == 2 && wired_first_error_flags == first);
    send("\nARM\nPWM 25\n");
    assert(wiredProtocol.duty == 25);
    puts("PASS: first snapshot preserved, simultaneous errors, late flag excluded, stop/disarm, explicit rearm");
    return 0;
}
