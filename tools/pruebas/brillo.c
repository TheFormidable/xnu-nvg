/* Brillo del monitor por DDC/CI (VCP 0x10) con la API pública IOI2C: lo lee, lo cambia 4 s y lo restaura.
 *   brillo ver : solo mira si macOS ve el bus (no envía nada al monitor)
 *   brillo     : la prueba
 * SPDX-License-Identifier: GPL-3.0-only */
#include <IOKit/IOKitLib.h>
#include <IOKit/graphics/IOGraphicsLib.h>
#include <IOKit/i2c/IOI2CInterface.h>
#include <mach/mach_time.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

static IOI2CConnectRef bus;

static int send_request(UInt8 *tx, int txlen, UInt8 *rx, int rxlen)
{
    IOI2CRequest r;
    memset(&r, 0, sizeof r);
    r.sendAddress = 0x6E; r.sendTransactionType = kIOI2CSimpleTransactionType;
    r.sendBuffer = (vm_address_t)tx; r.sendBytes = txlen;
    if (rx) {
        mach_timebase_info_data_t tb; mach_timebase_info(&tb);
        r.replyTransactionType = kIOI2CDDCciReplyTransactionType;
        r.replyAddress = 0x6F; r.replySubAddress = 0x51;
        r.replyBuffer = (vm_address_t)rx; r.replyBytes = rxlen;
        r.minReplyDelay = 50000000ull * tb.denom / tb.numer;
    }
    kern_return_t k = IOI2CSendRequest(bus, kNilOptions, &r);
    if (k != KERN_SUCCESS || r.result != kIOReturnSuccess) {
        fprintf(stderr, "petición I2C: 0x%x / 0x%x\n", k, r.result);
        return 0;
    }
    return 1;
}

static int get_brightness(int *cur, int *max)
{
    UInt8 tx[5] = { 0x51, 0x82, 0x01, 0x10, 0x6E ^ 0x51 ^ 0x82 ^ 0x01 ^ 0x10 }, rx[11] = { 0 };
    usleep(100000);
    if (!send_request(tx, 5, rx, 11)) return 0;
    UInt8 x = 0x50;
    for (int i = 0; i < 10; i++) x ^= rx[i];
    if (rx[2] != 0x02 || rx[3] != 0 || rx[4] != 0x10 || x != rx[10]) {
        fprintf(stderr, "respuesta no válida:");
        for (int i = 0; i < 11; i++) fprintf(stderr, " %02x", rx[i]);
        fprintf(stderr, "\n");
        return 0;
    }
    *max = rx[6] << 8 | rx[7]; *cur = rx[8] << 8 | rx[9];
    return *max > 0 && *cur <= *max;
}

static int set_brightness(int v)
{
    UInt8 tx[7] = { 0x51, 0x84, 0x03, 0x10, (UInt8)(v >> 8), (UInt8)v, 0 };
    tx[6] = 0x6E;
    for (int i = 0; i < 6; i++) tx[6] ^= tx[i];
    usleep(100000);
    return send_request(tx, 7, NULL, 0);
}

int main(int argc, char **argv)
{
    io_iterator_t it = 0;
    io_service_t s;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (IOServiceGetMatchingServices(MACH_PORT_NULL, IOServiceMatching("IOFramebuffer"), &it)) return 1;
    while ((s = IOIteratorNext(it))) {
        IOItemCount n = 0;
        io_service_t i2c = 0;
        if (IOFBGetI2CInterfaceCount(s, &n) == KERN_SUCCESS && n && IOFBCopyI2CInterfaceForBus(s, 0, &i2c) == KERN_SUCCESS) {
            if (argc > 1) { printf("bus DDC/CI: sí\n"); return 0; }
            if (IOI2CInterfaceOpen(i2c, kNilOptions, &bus) == KERN_SUCCESS) break;
        }
        IOObjectRelease(s);
    }
    if (!bus) { printf("FALLO: macOS no ve el bus DDC/CI. No se cambió nada.\n"); return 1; }
    int cur, max, now, m;
    if (!get_brightness(&cur, &max)) { printf("FALLO: no pude leer el brillo. No se cambió nada.\n"); return 1; }
    int low = cur > max * 3 / 10 ? max / 10 : max * 8 / 10;
    printf("Brillo actual: %d de %d. Lo pongo en %d durante 4 segundos: mira la pantalla.\n", cur, max, low);
    signal(SIGINT, SIG_IGN); signal(SIGTERM, SIG_IGN); signal(SIGHUP, SIG_IGN);
    int ok = set_brightness(low);
    /* 22-dic: el monitor cambió a la vista pero una lectura al segundo dio el valor viejo; se relee varias veces */
    if (ok) for (int i = 1; i <= 4; i++) { sleep(1); if (get_brightness(&now, &m)) printf("Leído a los %d s: %d\n", i, now); }
    int back = set_brightness(cur) && (sleep(1), get_brightness(&now, &m)) && now == cur;
    if (back) printf("Restaurado a %d.\n", cur);
    else printf("AVISO: no confirmo la restauración. Pon el brillo en %d con los botones del monitor.\n", cur);
    return ok && back ? 0 : 1;
}
