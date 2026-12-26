/* SPDX-License-Identifier: GPL-2.0-only */

#include "reference.h"

#include <math.h>
#include <stdio.h>

const float REFERENCE_F0_MARGIN_HZ = 11.0f;
const float REFERENCE_TRACT_MARGIN_CM = 0.7f;

static bool is_valid(const Reference *reference)
{
    return isfinite(reference->f0) && isfinite(reference->tract_cm) &&
           reference->f0 >= DSP_F0_MIN && reference->f0 <= DSP_F0_MAX &&
           reference->tract_cm >= 10.0f && reference->tract_cm <= 25.0f;
}

bool reference_from_session(Reference *reference, const Session *session)
{
    if (session->tract_cm.total < SESSION_COMPARABLE_LENGTH)
        return false;
    *reference = (Reference){
        .f0 = histogram_median(&session->f0),
        .tract_cm = histogram_median(&session->tract_cm),
    };
    return true;
}

bool reference_load(Reference *reference, const char *path)
{
    FILE *file = fopen(path, "r");
    if (!file)
        return false;
    Reference loaded = {0};
    const int fields = fscanf(file, "f0_hz %f tract_cm %f", &loaded.f0, &loaded.tract_cm);
    fclose(file);

    if (fields != 2 || !is_valid(&loaded))
        return false;
    *reference = loaded;
    return true;
}

bool reference_save(const Reference *reference, const char *path)
{
    FILE *file = fopen(path, "w");
    if (!file)
        return false;
    const bool written =
        fprintf(file, "f0_hz %.1f\ntract_cm %.2f\n", reference->f0, reference->tract_cm) > 0;
    return fclose(file) == 0 && written;
}
