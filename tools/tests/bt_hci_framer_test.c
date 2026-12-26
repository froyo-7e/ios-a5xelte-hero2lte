#define ARM64_BOARD_CONFIG_HEROLTE 1
#include "framer_host.c"
#include <stdio.h>
static int fails;
#define CHECK(c) do{ if(!(c)){ printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } }while(0)

/* feed a buffer; return how many complete packets, record lengths */
static int feed_all(struct herolte_bt_hci_framer *f, const uint8_t *b, int n, int *lens, int max) {
    int pk = 0;
    for (int i = 0; i < n; i++) {
        if (herolte_bt_hci_framer_feed(f, b[i])) {
            if (pk < max) lens[pk] = f->have;
            pk++;
            herolte_bt_hci_framer_reset(f);
        }
    }
    return pk;
}
int main(void) {
    struct herolte_bt_hci_framer f; int lens[8];
    herolte_bt_hci_framer_init(&f);

    /* HCI_Reset command: 01 03 0c 00 */
    uint8_t reset[] = {0x01,0x03,0x0c,0x00};
    CHECK(feed_all(&f, reset, 4, lens, 8) == 1 && lens[0] == 4);

    /* Command Complete event for it: 04 0e 04 01 03 0c 00 */
    uint8_t cc[] = {0x04,0x0e,0x04,0x01,0x03,0x0c,0x00};
    CHECK(feed_all(&f, cc, 7, lens, 8) == 1 && lens[0] == 7);

    /* ACL, handle 0x0040, 5 data bytes: 02 40 00 05 00 a b c d e */
    uint8_t acl[] = {0x02,0x40,0x00,0x05,0x00,1,2,3,4,5};
    CHECK(feed_all(&f, acl, 10, lens, 8) == 1 && lens[0] == 10);

    /* ACL with 2-byte length > 255: 300 bytes */
    uint8_t big[5 + 300]; big[0]=2; big[1]=0x40; big[2]=0; big[3]=300&0xff; big[4]=300>>8;
    memset(big+5, 0xAB, 300);
    CHECK(feed_all(&f, big, 305, lens, 8) == 1 && lens[0] == 305);

    /* SCO, 3 data bytes: 03 01 00 03 x y z */
    uint8_t sco[] = {0x03,0x01,0x00,0x03,9,9,9};
    CHECK(feed_all(&f, sco, 7, lens, 8) == 1 && lens[0] == 7);

    /* zero-length ACL: 02 40 00 00 00 */
    uint8_t z[] = {0x02,0x40,0x00,0x00,0x00};
    CHECK(feed_all(&f, z, 5, lens, 8) == 1 && lens[0] == 5);

    /* back-to-back packets in one stream, with leading noise (0xff, 0x00) */
    uint8_t stream[] = {0xff,0x00, 0x01,0x03,0x0c,0x00, 0x04,0x0e,0x04,0x01,0x03,0x0c,0x00};
    CHECK(feed_all(&f, stream, sizeof stream, lens, 8) == 2 && lens[0] == 4 && lens[1] == 7);

    /* oversize: ACL claiming 2000 bytes must be dropped, not overflow */
    uint8_t os[] = {0x02,0x40,0x00,0xd0,0x07};
    int pk = feed_all(&f, os, 5, lens, 8);
    CHECK(pk == 0);
    /* and the framer must still work right after */
    CHECK(feed_all(&f, reset, 4, lens, 8) == 1 && lens[0] == 4);

    /* a caller that does not call reset(): the next packet must still parse */
    for (int round = 0; round < 3; round++) {
        int got = 0;
        for (int i = 0; i < 4; i++) got += herolte_bt_hci_framer_feed(&f, reset[i]);
        CHECK(got == 1 && f.have == 4);
    }
    for (int round = 0; round < 2; round++) {       /* zero-length body too */
        int got = 0;
        for (int i = 0; i < 5; i++) got += herolte_bt_hci_framer_feed(&f, z[i]);
        CHECK(got == 1 && f.have == 5);
    }
    /* largest ACL payload the buffer is meant to hold: 1024 bytes */
    static uint8_t top[5 + 1024] = {2, 0x40, 0, 0x00, 0x04};
    herolte_bt_hci_framer_reset(&f);
    CHECK(feed_all(&f, top, sizeof top, lens, 8) == 1 && lens[0] == 1029);

    printf(fails ? "%d FAILED\n" : "ALL PASSED\n", fails);
    return fails != 0;
}
