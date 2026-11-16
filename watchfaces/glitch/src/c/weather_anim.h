#pragma once

#include <pebble.h>

// Weather icon indices 0..WEATHER_ICON_COUNT-1, in the order weather.js's
// ICON_* constants and main.c's weather_resource_ids array use (see the
// WEATHER_ICON_INDEX_* defines in weather_anim.c).
#define WEATHER_ICON_COUNT 8

// How many timer firings icon_index's animation lasts, and how long to wait
// between them. main.c's weather animation timer uses these to step
// s_weather_anim_step from 0 up to the step count, then back to -1 (rest).
int16_t weather_anim_step_count(int icon_index);
uint16_t weather_anim_interval_ms(int icon_index);

// Rewrites image's command points/colors for the given step of icon_index's
// animation (-1 = at rest). image must be the GDrawCommandImage loaded for
// icon_index. ink is the stroke color, background the fill color used to
// occlude overlapping shapes -- the same colors retint_icons applies.
void weather_anim_apply_pose(GDrawCommandImage *image, int icon_index, int step,
                             GColor ink, GColor background);
