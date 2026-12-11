#ifndef E1000_H
#define E1000_H
/* Intel 8254x (e1000) wired Ethernet, polled (e1000.c, 21.2.0). Same shape as rtl8139.h. */
int e1000_init(void);                                    /* 1 once a card is reset and its rings are up, 0 when none */
void e1000_get_mac(unsigned char mac[6]);
int e1000_send(const void *data, unsigned int len);      /* 1 once the card reports the frame sent */
unsigned int e1000_receive(void *buf, unsigned int maxlen);   /* never blocks: a frame's length, or 0 */
#endif
