#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "lunar.h"

static void check_subline(int y, int m, int d, const char *expected) {
    struct tm t;
    memset(&t, 0, sizeof(t));
    t.tm_year = y - 1900;
    t.tm_mon = m - 1;
    t.tm_mday = d;
    char out[64];
    lunar_clock_subline(&t, out, sizeof(out));
    if (strcmp(out, expected) != 0) {
        fprintf(stderr, "lunar %04d-%02d-%02d: got '%s', want '%s'\n", y, m, d, out, expected);
        assert(0);
    }
}

int main(void) {
    // Civil calendar helpers (0 = Sunday).
    assert(civil_weekday(1970, 1, 1) == 4);
    assert(civil_weekday(2026, 12, 23) == 3);
    assert(civil_weekday(2024, 2, 29) == 4);
    assert(civil_weekday(2100, 3, 1) == 1);
    assert(civil_days_from(1970, 1, 1) == 0);
    assert(civil_days_from(1970, 1, 2) == 1);
    assert(civil_days_in_month(2024, 2) == 29);
    assert(civil_days_in_month(2025, 2) == 28);
    assert(civil_days_in_month(2000, 2) == 29);
    assert(civil_days_in_month(1900, 2) == 28);
    assert(civil_days_in_month(2025, 13) == 0);

    // Chinese New Year, mid-autumn and leap months from the packed table.
    check_subline(2025, 1, 29, "农历 正月初一");
    check_subline(2024, 2, 10, "农历 正月初一");
    check_subline(2026, 2, 17, "农历 正月初一");
    check_subline(2025, 10, 6, "农历 八月十五");
    check_subline(2020, 5, 23, "农历 闰四月初一");
    check_subline(2023, 3, 22, "农历 闰二月初一");
    check_subline(2025, 7, 25, "农历 闰六月初一");
    check_subline(1900, 1, 31, "农历 正月初一");

    // Dates outside the table must produce an empty sub-line, not OOB reads.
    check_subline(1899, 12, 31, "");
    check_subline(2101, 1, 1, "");
    // Edge dates inside the table must still decode.
    struct tm late;
    memset(&late, 0, sizeof(late));
    late.tm_year = 2099 - 1900;
    late.tm_mon = 11;
    late.tm_mday = 31;
    char out[64];
    lunar_clock_subline(&late, out, sizeof(out));
    assert(out[0] != 0);

    printf("test_lunar: OK\n");
    return 0;
}
