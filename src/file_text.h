#pragma once

#include <string>
#include <vector>

#include "../dpd/midifile/MidiFile.h"

using std::string;
using std::vector;

struct part_text {
  string name;
  // of its notes, or the one the file names if it sets none
  string instruments;
  int instrument_count = 0;  // of those that programs name
};

struct text_line {
  // FF 01 to FF 07 in a MIDI file, where 3 is the title
  int type = 0;
  double seconds = 0;
  string text;
};

// what a MIDI file says about itself
struct file_text {
  vector<part_text> parts;
  vector<text_line> lines;
};

// parts has the index of each one's track in the file
file_text read_file_text(const smf::MidiFile& midifile, const vector<int>& parts);
