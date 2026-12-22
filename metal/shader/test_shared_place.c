/* threadgroup arrays' records after the layout rules: offset (word 29) and element stride (head word 31) */
#include <stdio.h>
#include "nvg_shared_place.h"

static int fails;
#define CHECK(x) do { if (!(x)) { printf("test_shared_place: line %d: %s\n", __LINE__, #x); fails++; } } while (0)

static void shared(uint32_t *r, uint32_t count, uint32_t size) {   /* head + element, as the rules leave them */
    r[1] = 2; r[2] = 0x520000; r[22] = count * size; r[31] = 4;
    r[66 + 2] = 0x420000; r[66 + 22] = size; r[66 + 26] = 4;
}

int main(void) {
    static uint32_t rec[7 * 66];
    shared(rec, 1152, 1);
    shared(rec + 2 * 66, 10, 2);
    shared(rec + 4 * 66, 8, 4);
    CHECK(nvg_place_shared(rec, 7) == 1152 + 32 + 32);
    CHECK(rec[31] == 1); CHECK(rec[2 * 66 + 31] == 2); CHECK(rec[4 * 66 + 31] == 4);
    CHECK(rec[66 + 29] == 0); CHECK(rec[3 * 66 + 29] == 1152); CHECK(rec[5 * 66 + 29] == 1184);
    CHECK(rec[66 + 26] == 4);
    printf("test_shared_place: %d failures\n", fails);
    return fails != 0;
}
