// DS Medic - the unit tests, on the PC.
//
//   unittest            all of them, one after the other
//   unittest WORD       those with this word in their name, or their suite's
//   unittest --list     the names; --case NAME runs exactly one
//
// run.py runs several at once.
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
    const bool list = argc == 2 && strcmp(argv[1], "--list") == 0;
    const char *one = argc == 3 && strcmp(argv[1], "--case") == 0 ? argv[2] : NULL;
    const char *only = argc == 2 && !list ? argv[1] : NULL;
    int ncases = 0;
    for (size_t i = 0; i < sizeof(suites) / sizeof(suites[0]); i++)
    {
        for (const tt_case *c = suites[i].cases; c->name; c++)
        {
            if (list)
            {
                printf("%s\n", c->name);
                continue;
            }
            if ((only && !strstr(c->name, only) && !strstr(suites[i].name, only)) || (one && strcmp(c->name, one) != 0))
                continue;
            tt_current = c->name;
            int before = tt_failures;
            c->fn();
            ncases++;
            printf("%-34s %s\n", c->name, tt_failures == before ? "ok" : "FAILED");
        }
    }
    if (list)
        return 0;
    printf("\n%d test cases, %d checks, %d failures\n", ncases, tt_checks, tt_failures);
    return tt_failures || !ncases ? 1 : 0;
}
