#include <assert.h>
#include <stdio.h>
#include "../inproc/nvg_span.h"

int main(void)
{
    const uint64_t span = 0x10000, max = UINT64_MAX;
    assert(nvg_in_span(0, span, span) && nvg_in_span(span - 8, 8, span) && nvg_in_span(span, 0, span));
    assert(!nvg_in_span(span - 7, 8, span) && !nvg_in_span(0, span + 1, span) && !nvg_in_span(span + 1, 0, span));
    assert(!nvg_in_span(max - 7, 8, span) && !nvg_in_span(0x1000, max - 0xfff, span) && !nvg_in_span(max, max, span));
    puts("PASS test_manifest_span");
    return 0;
}
