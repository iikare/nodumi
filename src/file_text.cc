#include "file_text.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <utility>

using smf::MidiEvent;
using smf::MidiEventList;
using smf::MidiFile;
using std::array;

namespace {

constexpr int meta_copyright = 2;
constexpr int meta_name = 3;
constexpr int meta_instrument = 4;
constexpr int meta_lyric = 5;
constexpr int meta_cue = 7;

constexpr int channel_count = 16;
constexpr int drum_channel = 9;
constexpr int no_program = -1;

// General MIDI
constexpr const char* program_names[] = {
    "Acoustic Grand Piano",
    "Bright Acoustic Piano",
    "Electric Grand Piano",
    "Honky-tonk Piano",
    "Electric Piano 1",
    "Electric Piano 2",
    "Harpsichord",
    "Clavinet",
    "Celesta",
    "Glockenspiel",
    "Music Box",
    "Vibraphone",
    "Marimba",
    "Xylophone",
    "Tubular Bells",
    "Dulcimer",
    "Drawbar Organ",
    "Percussive Organ",
    "Rock Organ",
    "Church Organ",
    "Reed Organ",
    "Accordion",
    "Harmonica",
    "Tango Accordion",
    "Acoustic Guitar (nylon)",
    "Acoustic Guitar (steel)",
    "Electric Guitar (jazz)",
    "Electric Guitar (clean)",
    "Electric Guitar (muted)",
    "Overdriven Guitar",
    "Distortion Guitar",
    "Guitar Harmonics",
    "Acoustic Bass",
    "Electric Bass (finger)",
    "Electric Bass (pick)",
    "Fretless Bass",
    "Slap Bass 1",
    "Slap Bass 2",
    "Synth Bass 1",
    "Synth Bass 2",
    "Violin",
    "Viola",
    "Cello",
    "Contrabass",
    "Tremolo Strings",
    "Pizzicato Strings",
    "Orchestral Harp",
    "Timpani",
    "String Ensemble 1",
    "String Ensemble 2",
    "Synth Strings 1",
    "Synth Strings 2",
    "Choir Aahs",
    "Voice Oohs",
    "Synth Voice",
    "Orchestra Hit",
    "Trumpet",
    "Trombone",
    "Tuba",
    "Muted Trumpet",
    "French Horn",
    "Brass Section",
    "Synth Brass 1",
    "Synth Brass 2",
    "Soprano Sax",
    "Alto Sax",
    "Tenor Sax",
    "Baritone Sax",
    "Oboe",
    "English Horn",
    "Bassoon",
    "Clarinet",
    "Piccolo",
    "Flute",
    "Recorder",
    "Pan Flute",
    "Blown Bottle",
    "Shakuhachi",
    "Whistle",
    "Ocarina",
    "Square Lead",
    "Sawtooth Lead",
    "Calliope Lead",
    "Chiff Lead",
    "Charang Lead",
    "Voice Lead",
    "Fifths Lead",
    "Bass and Lead",
    "New Age Pad",
    "Warm Pad",
    "Polysynth Pad",
    "Choir Pad",
    "Bowed Pad",
    "Metallic Pad",
    "Halo Pad",
    "Sweep Pad",
    "Rain Effect",
    "Soundtrack Effect",
    "Crystal Effect",
    "Atmosphere Effect",
    "Brightness Effect",
    "Goblins Effect",
    "Echoes Effect",
    "Sci-fi Effect",
    "Sitar",
    "Banjo",
    "Shamisen",
    "Koto",
    "Kalimba",
    "Bagpipe",
    "Fiddle",
    "Shanai",
    "Tinkle Bell",
    "Agogo",
    "Steel Drums",
    "Woodblock",
    "Taiko Drum",
    "Melodic Tom",
    "Synth Drum",
    "Reverse Cymbal",
    "Guitar Fret Noise",
    "Breath Noise",
    "Seashore",
    "Bird Tweet",
    "Telephone Ring",
    "Helicopter",
    "Applause",
    "Gunshot",
};
static_assert(std::size(program_names) == 128);

bool is_utf8(const string& bytes) {
  const char* at = bytes.data();
  size_t left = bytes.size();
  while (left > 0) {
    const Uint32 codepoint = SDL_StepUTF8(&at, &left);
    if (codepoint == SDL_INVALID_UNICODE_CODEPOINT) {
      return false;
    }
    if (codepoint == 0) {
      // it stops at a null byte
      at = &bytes[bytes.size() - left] + 1;
      left--;
    }
  }
  return true;
}

// the text of a meta event as UTF-8, where other bytes are read as Latin-1
string read_text(const MidiEvent& event) {
  // reading the content of an event is not const in the library
  const string bytes = MidiEvent(event).getMetaContent();
  const bool encoded = is_utf8(bytes);
  string text;
  for (size_t i = 0; i < bytes.size(); i++) {
    const unsigned char byte = bytes[i];
    if (byte == '\n' && i > 0 && bytes[i - 1] == '\r') {
      continue;
    }
    const bool is_control = byte < 0x20 || byte == 0x7F || (!encoded && byte >= 0x80 && byte < 0xA0);
    if (is_control) {
      text += byte == '\r' || byte == '\n' ? '\n' : ' ';
    }
    else if (encoded || byte < 0x80) {
      text += bytes[i];
    }
    else {
      text += static_cast<char>(0xC0 | byte >> 6);
      text += static_cast<char>(0x80 | (byte & 0x3F));
    }
  }
  return text;
}

string trim(const string& text) {
  constexpr const char* space = " \n";
  const size_t first = text.find_first_not_of(space);
  return first == string::npos ? "" : text.substr(first, text.find_last_not_of(space) - first + 1);
}

string find_name(const MidiEventList& events, int type) {
  for (int i = 0; i < events.size(); i++) {
    if (events[i].getMetaType() == type) {
      const string name = trim(read_text(events[i]));
      if (!name.empty()) {
        return name;
      }
    }
  }
  return "";
}

// the first program of each channel in any track
array<int, channel_count> find_programs(const MidiFile& midifile) {
  array<int, channel_count> programs;
  programs.fill(no_program);
  for (int track = 0; track < midifile.getTrackCount(); track++) {
    const MidiEventList& events = midifile[track];
    for (int i = 0; i < events.size(); i++) {
      if (events[i].isPatchChange() && programs[events[i].getChannel()] == no_program) {
        programs[events[i].getChannel()] = events[i].getP1();
      }
    }
  }
  return programs;
}

vector<string> list_instruments(const MidiEventList& events, array<int, channel_count> programs) {
  vector<string> names;
  for (int i = 0; i < events.size(); i++) {
    const MidiEvent& event = events[i];
    if (event.isPatchChange()) {
      programs[event.getChannel()] = event.getP1();
    }
    if (!event.isNoteOn()) {
      continue;
    }
    const int program = programs[event.getChannel()];
    const bool is_drum = event.getChannel() == drum_channel;
    if (!is_drum && program == no_program) {
      continue;
    }
    const string name = is_drum ? "Drums" : program_names[program & 0x7F];
    if (std::ranges::find(names, name) == names.end()) {
      names.push_back(name);
    }
  }
  return names;
}

}  // namespace

file_text read_file_text(const MidiFile& midifile, const vector<int>& parts) {
  file_text result;
  const array<int, channel_count> programs = find_programs(midifile);
  for (const int track : parts) {
    const vector<string> names = list_instruments(midifile[track], programs);
    string instruments;
    for (const string& name : names) {
      instruments += (instruments.empty() ? "" : ", ") + name;
    }
    if (instruments.empty()) {
      instruments = find_name(midifile[track], meta_instrument);
    }
    result.parts.push_back({find_name(midifile[track], meta_name), instruments, static_cast<int>(names.size())});
  }

  // lyrics come in syllables
  string lyrics;
  double lyrics_start = 0;
  for (int track = 0; track < midifile.getTrackCount(); track++) {
    // the name of a file's only track is that of the song
    const bool is_part = parts.size() > 1 && std::ranges::find(parts, track) != parts.end();
    const MidiEventList& events = midifile[track];
    for (int i = 0; i < events.size(); i++) {
      const int type = events[i].getMetaType();
      if (type < 1 || type > meta_cue || type == meta_instrument || (type == meta_name && is_part)) {
        continue;
      }
      const string text = read_text(events[i]);
      if (type == meta_lyric) {
        lyrics_start = lyrics.empty() ? events[i].seconds : lyrics_start;
        lyrics += text;
      }
      else if (!trim(text).empty()) {
        // only the first track names the song
        result.lines.push_back({type == meta_name && track > 0 ? 1 : type, events[i].seconds, trim(text)});
      }
    }
  }
  if (!trim(lyrics).empty()) {
    result.lines.push_back({meta_lyric, lyrics_start, trim(lyrics)});
  }
  // title, copyright, and then the rest as it comes
  const auto get_rank = [](const text_line& line) {
    return line.type == meta_name ? 0 : line.type == meta_copyright ? 1 : line.type == meta_lyric ? 3 : 2;
  };
  std::ranges::stable_sort(result.lines, [&](const text_line& a, const text_line& b) {
    return std::pair(get_rank(a), a.seconds) < std::pair(get_rank(b), b.seconds);
  });
  return result;
}
