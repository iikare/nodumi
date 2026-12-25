#pragma once

#include "box.h"
#include "scene.h"
#include "view.h"

// modes that join the notes of each track
// these return the note under the pointer, or -1; mouse is a position in the view

int draw_lines(const note_scene& scene, const roll_view& view, const time_axis& axis, const point& mouse);
// pause_offset is the song time playback last started or stopped at
int draw_pulses(const note_scene& scene, const roll_view& view, const time_axis& axis, const point& mouse,
                double pause_offset);
int draw_loops(const note_scene& scene, const roll_view& view, const time_axis& axis, const point& mouse);
