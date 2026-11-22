/*
 * Hamlib Icom USB serial speed tests
 * Copyright (c) 2026 by Hamlib Team
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 */

/*
 * The IC-9700's and IC-705's USB ports take 115200 baud.  The IC-9700's
 * CI-V USB Baud Rate item (MENU > SET > Connectors > CI-V, Basic Manual)
 * offers up to 115200, and its CI-V reference guide sends the scope data
 * over USB only at 115200, with CI-V USB Port unlinked from [REMOTE].  The
 * IC-705's USB port is a virtual serial port with no baud rate item.
 *
 * Each model's range goes up to 115200, and a port opened without a speed
 * is opened at it, the model's highest, as on the IC-7300 and IC-7610.
 */

#include <stdio.h>

#include "hamlib/rig.h"
#include "hamlib/port.h"
#include "hamlib/rig_state.h"

static int check_model(rig_model_t model, const char *name)
{
    RIG *rig = rig_init(model);
    int fail = 0;

    if (rig == NULL)
    {
        fprintf(stderr, "%s: rig_init failed\n", name);
        return 1;
    }

    if (rig->caps->serial_rate_min != 4800
            || rig->caps->serial_rate_max != 115200)
    {
        fprintf(stderr, "%s: expected serial speeds 4800..115200, got %d..%d\n",
                name, rig->caps->serial_rate_min, rig->caps->serial_rate_max);
        fail = 1;
    }

    if (RIGPORT(rig)->parm.serial.rate != 115200)
    {
        fprintf(stderr, "%s: expected the port opened at 115200, got %d\n",
                name, RIGPORT(rig)->parm.serial.rate);
        fail = 1;
    }

    rig_cleanup(rig);
    return fail;
}

int main(void)
{
    int fail = 0;

    rig_set_debug(RIG_DEBUG_NONE);

    fail |= check_model(RIG_MODEL_IC9700, "IC-9700");
    fail |= check_model(RIG_MODEL_IC705, "IC-705");

    return fail;
}
