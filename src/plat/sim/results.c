// DS Medic in the simulator - the end of a run: the results of all checks as
// text, for the scenario runner.
// SPDX-License-Identifier: MIT
#include "sim.h"
#include "app.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void finish(int code, const char *why)
{
    char path[1100];
    snprintf(path, sizeof(path), "%s/results.tsv", O.out);
    FILE *f = fopen(path, "w");
    if (f)
    {
        fprintf(f, "# exit=%d %s\n", code, why);
        fprintf(f, "# basic=%d dsi_mode=%d frames=%lu model=%s\n", A.basic, A.hw.dsi_mode,
                (unsigned long)plat_frames(), A.con.short_name);
        for (int i = 0; i < SEC_COUNT; i++)
        {
            const dm_section *s = &A.sec[i];
            fprintf(f, "%s\t%d\t%d\t%d\t%s\t%d\t%d\t%d\t%s\n", s->id, s->ran, s->scored, s->score,
                    dm_status_tag(s->status), s->n_pass, s->n_warn, s->n_fail, s->summary);
        }
        int fails = 0;
        fprintf(f, "overall\t1\t1\t%d\t-\t0\t0\t%d\t-\n", app_overall(&fails), fails);
        fclose(f);
    }
    // full text of every section that ran, in report format
    snprintf(path, sizeof(path), "%s/sections.txt", O.out);
    f = fopen(path, "w");
    if (f)
    {
        dm_section *list[SEC_COUNT + INFO_COUNT + 1];
        int n = 0;
        for (int i = 0; i < SEC_COUNT; i++)
            if (A.sec[i].ran)
                list[n++] = &A.sec[i];
        for (int i = 0; i < INFO_COUNT; i++)
            if (A.info[i].ran)
                list[n++] = &A.info[i];
        if (A.repairs.ran && A.repairs.nlines)
            list[n++] = &A.repairs;
        dm_report_meta m;
        memset(&m, 0, sizeof(m));
        m.edition = DM_EDITION_NAME;
        m.console = A.con.name;
        m.mode = A.hw.dsi_mode ? "DSi mode" : "DS mode";
        m.datetime = "simulator";
        m.boot = "simulator";
        m.privacy = A.privacy;
        dm_report_write(f, &m, list, n);
        fclose(f);
    }
    net_finish();
    save_shot(code == 0 ? "final" : "aborted");
    fflush(stdout);
    exit(code);
}
