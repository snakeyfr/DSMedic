// DS Medic - host unit test runner.
// SPDX-License-Identifier: MIT
#include <stdlib.h>

#include "tt.h"

#define SUITE(name) extern const tt_case name[];
#include "suites.inc"
#undef SUITE

static const struct
{
    const char *name;
    const tt_case *cases;
} suites[] = {
#define SUITE(name) { #name, name },
#include "suites.inc"
#undef SUITE
};

int main(int argc, char **argv)
{
    const char *only = argc > 1 ? argv[1] : NULL;
    int ncases = 0;
    for (size_t i = 0; i < sizeof(suites) / sizeof(suites[0]); i++)
    {
        for (const tt_case *c = suites[i].cases; c->name; c++)
        {
            if (only && !strstr(c->name, only) && !strstr(suites[i].name, only))
                continue;
            tt_current = c->name;
            int before = tt_failures;
            c->fn();
            ncases++;
            printf("%-34s %s\n", c->name, tt_failures == before ? "ok" : "FAILED");
        }
    }
    printf("\n%d test cases, %d checks, %d failures\n", ncases, tt_checks, tt_failures);
    return tt_failures ? 1 : 0;
}
