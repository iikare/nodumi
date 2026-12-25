#pragma once

#include "box.h"
#include "scene.h"
#include "view.h"

// returns the note under the pointer, or -1; mouse is a position in the view
int draw_strings(const note_scene& scene, const roll_view& view, const time_axis& axis, const point& mouse,
                 bool resonance);
