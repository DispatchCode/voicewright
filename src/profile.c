/* SPDX-License-Identifier: GPL-2.0-only */

#include "profile.h"

/* Averages of 8 men and 8 women (TIMIT sample, American English, 10 sentences
 * each) measured with this very program, which is what makes them comparable.
 * Published averages for isolated vowels give shorter vocal tracts. */
const float PROFILE_MALE_F0_HZ = 121.0f, PROFILE_FEMALE_F0_HZ = 197.0f;
const float PROFILE_MALE_TRACT_CM = 17.2f, PROFILE_FEMALE_TRACT_CM = 15.9f;
const float PROFILE_MALE_SCORE = -4.6f, PROFILE_FEMALE_SCORE = 7.0f;

/* One score a second, more or less. */
static const unsigned MIN_SCORES = 8;

static Cue place(float value, float male, float female)
{
    const float position = (value - male) / (female - male);
    const Zone zone = position < PROFILE_AMBIGUOUS_FROM ? ZONE_MASCULINE
                      : position > PROFILE_AMBIGUOUS_TO ? ZONE_FEMININE
                                                        : ZONE_AMBIGUOUS;
    return (Cue){value, position, zone};
}

Cue profile_pitch(float f0_hz)
{
    return place(f0_hz, PROFILE_MALE_F0_HZ, PROFILE_FEMALE_F0_HZ);
}

Cue profile_resonance(float tract_cm)
{
    return place(tract_cm, PROFILE_MALE_TRACT_CM, PROFILE_FEMALE_TRACT_CM);
}

Cue profile_model(float score)
{
    return place(score, PROFILE_MALE_SCORE, PROFILE_FEMALE_SCORE);
}

Profile profile_compute(const Session *session)
{
    return (Profile){
        .ready = session->tract_cm.total >= SESSION_COMPARABLE_LENGTH,
        .pitch = profile_pitch(histogram_median(&session->f0)),
        .resonance = profile_resonance(histogram_median(&session->tract_cm)),
        .model_ready = session->model_score.total >= MIN_SCORES,
        .model = profile_model(histogram_median(&session->model_score)),
    };
}

const char *zone_name(Zone zone)
{
    static const char *const names[] = {[ZONE_MASCULINE] = "masculine",
                                        [ZONE_AMBIGUOUS] = "ambiguous",
                                        [ZONE_FEMININE] = "feminine"};
    return names[zone];
}
