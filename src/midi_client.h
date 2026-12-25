#pragma once

#include <memory>

#include "../dpd/rtmidi/RtMidi.h"

// null with no sequencer to connect to; later errors are only logged
std::unique_ptr<RtMidiIn> make_midi_in(const char* name);
std::unique_ptr<RtMidiOut> make_midi_out(const char* name);
