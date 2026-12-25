#pragma once

#include "box.h"
#include "fft.h"
#include "scene.h"

// draws a spectrum along the bottom of an area and returns the note under the pointer, or -1
// the parts of a selected note stand out
int draw_spectrum(const fftController& fft, const note_scene& scene, const rect& area, const point& mouse,
                  int selected);
