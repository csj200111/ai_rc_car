#ifndef RADIO_PROTOCOL_H
#define RADIO_PROTOCOL_H
#include "WiredProtocol.h"
#include <stdio.h>

/* HC-12 transport: @EEEEEEEE:SSSS:payload*CCCC\n.
 * CRC-16/CCITT-FALSE covers EEEEEEEE:SSSS:payload (without @ or *).
 * Session and sequence prevent old/repeated commands from renewing the lease.
 * This detects accidental errors; it is not authentication/encryption. */
static unsigned RP_Crc(const char *s, unsigned n)
{
    unsigned crc=0xFFFFU, i;
    while (n--) {
        crc ^= (unsigned)(unsigned char)*s++ << 8;
        for (i=0;i<8;++i) crc=(crc & 0x8000U) ? ((crc<<1)^0x1021U)&0xFFFFU : (crc<<1)&0xFFFFU;
    }
    return crc;
}
static int RP_Hex(const char *s, unsigned n, uint32_t *value)
{
    uint32_t v=0; unsigned c;
    while(n--) {
        c=(unsigned char)*s++;
        if(c>='0' && c<='9') c-='0';
        else if(c>='A' && c<='F') c=c-'A'+10U;
        else return 0;
        v=(v<<4)|c;
    }
    *value=v;return 1;
}
static int RP_Encode(char out[40], uint32_t session, unsigned seq, const char *payload)
{
    int n;
    if (!*payload || strlen(payload)>15U || seq>65535U) return 0;
    n=snprintf(out,40,"@%08lX:%04X:%s",(unsigned long)session,seq,payload);
    if(n<0 || n>30) return 0;
    return n+snprintf(out+n,40U-(unsigned)n,"*%04X\n",RP_Crc(out+1,(unsigned)n-1U));
}
static int RP_Decode(char *line, uint32_t *session, unsigned *seq, char **payload)
{
    unsigned n=(unsigned)strlen(line), i; uint32_t s, crc;
    if(n<21U || n>35U || line[0]!='@' || line[9]!=':' || line[14]!=':' || line[n-5U]!='*') return 0;
    if(!RP_Hex(line+1,8,session) || !RP_Hex(line+10,4,&s) || !RP_Hex(line+n-4U,4,&crc)) return 0;
    if(RP_Crc(line+1,n-6U)!=crc) return 0;
    for(i=15;i<n-5U;++i) if(line[i]<32 || line[i]>126 || line[i]=='*') return 0;
    *seq=(unsigned)s;line[n-5U]=0;*payload=line+15;return 1;
}

typedef struct {
    unsigned owner, active, sequence, reply_sequence, ready_reply;
    unsigned usb_length, radio_length, usb_discard, radio_discard;
    uint32_t epoch, usb_started, radio_started, reply_count, link_count, rejected;
    char usb_line[16], radio_line[40];
} ControlRouter;
static void CR_Init(ControlRouter *r) { memset(r,0,sizeof(*r)); }
static void CR_Execute(WiredProtocol *p, const char *s, uint32_t now)
{
    p->length=0;p->discard=0;
    while(*s) WP_Byte(p,(unsigned char)*s++,now);
    WP_Byte(p,'\n',now);
}
static void CR_Fault(ControlRouter *r, WiredProtocol *p, unsigned reason)
{
    WP_Stop(p,reason);r->active=0;r->ready_reply=0;++r->reply_count;
}
static void CR_Observe(ControlRouter *r, WiredProtocol *p)
{
    if(r->owner && r->active && p->reason!=WP_OK) CR_Fault(r,p,p->reason);
}
static void CR_Poll(ControlRouter *r, WiredProtocol *p, uint32_t now)
{
    WP_Poll(p,now);CR_Observe(r,p);
    if(r->usb_length && (uint32_t)(now-r->usb_started)>=p->partial_ticks) {
        r->usb_length=0;r->usb_discard=1;
        if(!r->owner) CR_Fault(r,p,WP_BAD_COMMAND);
    }
    if(r->radio_length && (uint32_t)(now-r->radio_started)>=p->partial_ticks) {
        r->radio_length=0;r->radio_discard=1;
        if(r->owner) CR_Fault(r,p,WP_BAD_COMMAND);
    }
}
static void CR_UsbLine(ControlRouter *r, WiredProtocol *p, uint32_t now, unsigned radioReady)
{
    const char *s=r->usb_line;
    if(!strcmp(s,"LINK USB")) {
        CR_Fault(r,p,WP_OK);r->owner=0;p->bench_enabled=0;p->auto_mode=0;++r->link_count;
    } else if(!strcmp(s,"LINK RADIO")) {
        if(p->armed || p->duty || !radioReady) CR_Fault(r,p,WP_BAD_COMMAND);
        else { CR_Fault(r,p,WP_OK);r->owner=1;p->bench_enabled=0;p->auto_mode=0; }
        ++r->link_count;
    } else if(!strcmp(s,"LINK")) { ++r->link_count; }
    else if(!strcmp(s,"STOP") || !strcmp(s,"PWM 0") || !strcmp(s,"BENCH OFF")) {
        CR_Execute(p,s,now);r->active=0;
    } else if(!r->owner || !strcmp(s,"STATUS") || !strcmp(s,"SENSORS") ||
              !strcmp(s,"OBSTACLE") || !strcmp(s,"DRIVE") || !strcmp(s,"CAL") || !strcmp(s,"NVM")) CR_Execute(p,s,now);
    else ++r->rejected; /* A non-owner cannot ARM, change settings, or refresh a lease. */
}
static void CR_RadioLine(ControlRouter *r, WiredProtocol *p, uint32_t now)
{
    uint32_t session;unsigned seq;char *payload;
    if(!strcmp(r->radio_line,"STOP")) { CR_Fault(r,p,WP_OK);return; }
    /* Explicit cable-free claim is allowed only from an idle USB owner.
     * Never steal an armed/running or bench-enabled wired session.
     * For the existing radio owner it has HELLO's stop-and-new-session semantics. */
    if(!strcmp(r->radio_line,"HELLO RADIO")) {
        if(!r->owner && (p->armed || p->duty || p->bench_enabled)) { ++r->rejected;return; }
        r->owner=1;++r->link_count;
    }
    if(!r->owner) { ++r->rejected;return; }
    if(!strcmp(r->radio_line,"HELLO") || !strcmp(r->radio_line,"HELLO RADIO")) {
        WP_Stop(p,WP_OK);p->bench_enabled=0;p->auto_mode=0;
        p->motor=WP_MOTOR_ALL;
        r->epoch += now | 1U; if(!r->epoch) ++r->epoch;
        r->sequence=0;r->reply_sequence=0;r->active=1;r->ready_reply=1;++r->reply_count;return;
    }
    r->ready_reply=0;
    if(!RP_Decode(r->radio_line,&session,&seq,&payload)) {
        ++r->rejected;CR_Fault(r,p,WP_BAD_COMMAND);return;
    }
    /* A correlated STOP remains valid after a fault/raw STOP revoked motion.
     * Retransmitting this same STOP is harmless; it never grants control or
     * renews a command lease. Other commands still require an active session. */
    if(session==r->epoch && seq && !strcmp(payload,"STOP CHECK") &&
       (seq>r->sequence || (!r->active && seq==r->sequence))) {
        r->sequence=seq;r->reply_sequence=seq;CR_Fault(r,p,WP_OK);return;
    }
    if(!r->active || session!=r->epoch || !seq || seq<=r->sequence) {
        ++r->rejected;CR_Fault(r,p,WP_BAD_COMMAND);return;
    }
    r->sequence=seq;r->reply_sequence=seq;
    /* Radio uses the same drive/STOP/bench parser. Settings are maintained over USB. */
    if(strcmp(payload,"STOP") && strcmp(payload,"ARM") && strcmp(payload,"STATUS") &&
       strcmp(payload,"BENCH ON") && strcmp(payload,"BENCH OFF") && strcmp(payload,"MOTOR ALL") &&
       strcmp(payload,"DRIVE F 50") && strcmp(payload,"DRIVE L 50") && strcmp(payload,"DRIVE R 50") &&
       strcmp(payload,"DRIVE F 60") && strcmp(payload,"DRIVE L 60") && strcmp(payload,"DRIVE R 60") &&
       strcmp(payload,"AUTO ON") && strcmp(payload,"AUTO OFF") &&
       strcmp(payload,"AUTO START") && strcmp(payload,"AUTO KEEP")) {
        CR_Fault(r,p,WP_BAD_COMMAND);return;
    }
    CR_Execute(p,payload,now);CR_Observe(r,p);++r->reply_count;
}
static void CR_Byte(ControlRouter *r, WiredProtocol *p, unsigned radio, unsigned char byte,
                    uint32_t now, unsigned radioReady)
{
    unsigned *length=radio?&r->radio_length:&r->usb_length;
    unsigned *discard=radio?&r->radio_discard:&r->usb_discard;
    char *line=radio?r->radio_line:r->usb_line;
    unsigned capacity=radio?sizeof(r->radio_line):sizeof(r->usb_line);
    if(radio && !radioReady) return;
    CR_Poll(r,p,now);
    if(*discard) { if(byte=='\n' || byte=='\r') *discard=0;return; }
    if(byte=='\n' || byte=='\r') {
        if(!*length) return;
        line[*length]=0;*length=0;
        if(radio) CR_RadioLine(r,p,now);else CR_UsbLine(r,p,now,radioReady);
        return;
    }
    if(byte<32 || byte>126 || *length>=capacity-1U) {
        *length=0;*discard=1;
        if((radio && r->owner) || (!radio && !r->owner)) CR_Fault(r,p,WP_BAD_COMMAND);
        return;
    }
    if(!*length) { if(radio) r->radio_started=now;else r->usb_started=now; }
    line[(*length)++]=(char)byte;
}
/* Format applied state, not merely the accepted request. Fits the radio payload. */
static int RP_Status(char *out, unsigned int size, const WiredProtocol *p,
                     unsigned int duty, unsigned int action)
{
    static const char actions[]="SFLR";
    if(p->auto_mode)
        return snprintf(out,size,"A%c D%u A%u E%u",actions[action<=DRIVE_RIGHT?action:0],
                        duty,p->armed,p->reason);
    return snprintf(out,size,"M%s D%u A%u E%u",
        p->motor==WP_MOTOR_ALL?"ALL":p->motor==WP_MOTOR_RB?"RB":
        p->motor==WP_MOTOR_RL?"RL":p->motor==WP_MOTOR_RR?"RR":
        p->motor==WP_MOTOR_AB?"AB":p->motor==WP_MOTOR_B?"B":"A",duty,p->armed,p->reason);
}
#endif
