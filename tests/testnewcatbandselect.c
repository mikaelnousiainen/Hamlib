/*
 * Hamlib Yaesu NewCAT band select tests
 * Copyright (c) 2026 by Hamlib Team
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 */

/*
 * The Yaesu BS command (BAND SELECT) has a Set format and no Read or Answer
 * format (FTDX5000 Series CAT Operation Reference, BS: "Set BS P1 P1;"),
 * and newcat_get_level() has no case for RIG_LEVEL_BAND_SELECT.  Every rig
 * read through newcat_get_level() may therefore set the band, but must not
 * give the level as one it can read: a program that reads every level the
 * caps give got "unknown level" and -RIG_EINVAL each time.
 */

#include <stdio.h>

#include "hamlib/rig.h"
#include "newcat.h"

struct band_select_check
{
    int newcat_rigs;
    int failures;
};

static int check_rig(const struct rig_caps *caps, rig_ptr_t data)
{
    struct band_select_check *check = data;

    if (caps->get_level != newcat_get_level)
    {
        return 1;
    }

    check->newcat_rigs++;

    if (caps->has_get_level & RIG_LEVEL_BAND_SELECT)
    {
        fprintf(stderr, "%s %s: BAND_SELECT given as a level it can read\n",
                caps->mfg_name, caps->model_name);
        check->failures++;
    }

    /* the band is still set: the FTDX-5000 stands for the rigs that set it */
    if (caps->rig_model == RIG_MODEL_FTDX5000
            && !(caps->has_set_level & RIG_LEVEL_BAND_SELECT))
    {
        fprintf(stderr, "%s %s: BAND_SELECT no longer a level it can set\n",
                caps->mfg_name, caps->model_name);
        check->failures++;
    }

    return 1;
}

int main(void)
{
    struct band_select_check check = { 0, 0 };

    rig_set_debug(RIG_DEBUG_NONE);
    rig_load_all_backends();
    rig_list_foreach(check_rig, &check);

    if (check.newcat_rigs == 0)
    {
        fprintf(stderr, "no rig reads its levels with newcat_get_level()\n");
        return 1;
    }

    return check.failures == 0 ? 0 : 1;
}
