// DS Medic - tests with broken data: picks the part to test (FUZZ=name). fuzz.h explains what they are.
// SPDX-License-Identifier: MIT
#include "fuzz.h"

typedef struct
{
    const char *name;
    void (*fn)(const uint8_t *data, size_t n);
} part;

static const part k_parts[] = {
    { "card", fuzz_card },         { "nand", fuzz_nand },       { "settings", fuzz_settings }, { "logs", fuzz_logs },
    { "help", fuzz_help },         { "tools", fuzz_tools },     { "answers", fuzz_answers },   { "http", fuzz_http },
    { "seal", fuzz_seal },         { "private", fuzz_private }, { "firmware", fuzz_firmware },
    { "programs", fuzz_programs }, { "packed", fuzz_packed },
};

static void (*g_part)(const uint8_t *data, size_t n);

int LLVMFuzzerInitialize(int *argc, char ***argv);
int LLVMFuzzerInitialize(int *argc, char ***argv)
{
    (void)argc, (void)argv;
    const char *want = getenv("FUZZ");
    for (size_t i = 0; i < sizeof(k_parts) / sizeof(k_parts[0]); i++)
        if (want && !strcmp(want, k_parts[i].name))
            g_part = k_parts[i].fn;
    if (g_part)
        return 0;
    fprintf(stderr, "FUZZ=name, one of:");
    for (size_t i = 0; i < sizeof(k_parts) / sizeof(k_parts[0]); i++)
        fprintf(stderr, " %s", k_parts[i].name);
    fprintf(stderr, "\n");
    exit(2);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t n);
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t n)
{
    g_part(data, n);
    return 0;
}

void look_at_section(dm_section *s)
{
    sec_finish(s);
    MUST(s->status >= ST_NONE && s->status <= ST_SKIP);
    MUST(memchr(s->summary, 0, sizeof(s->summary)));
    for (int i = 0; i < s->nlines; i++)
        MUST(s->lines[i].text && strlen(s->lines[i].text) < 400);
    sec_free(s);
}
