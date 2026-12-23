#include "track_split.h"

#include <algorithm>
#include <limits>

#include "controller.h"
#include "define.h"
#include "hands.h"

vector<int> find_hand_tracks(const vector<note>& notes, int first) {
  constexpr double chord_gap = 0.06 * UNIT_TPS;  // notes struck closer than this belong to one chord
  constexpr double lookback_time = 8.0 * UNIT_TPS;
  constexpr int lookback_limit = 512;
  constexpr double quarter = 0.6 * UNIT_TPS;  // at a pace common to all input

  const int count = notes.size();
  if (first >= count) {
    return {};
  }
  int from = first;
  while (from > 0 && first - from < lookback_limit && notes[first].x - notes[from - 1].x < lookback_time) {
    --from;
  }

  vector<hand_note> played;
  vector<int> places;
  double begin = std::numeric_limits<double>::lowest();
  for (int i = from; i < count; ++i) {
    const note& n = notes[i];
    if (n.is_drum) {
      continue;
    }
    begin = n.x - begin < chord_gap ? begin : n.x;
    const double end = n.isOn ? std::numeric_limits<double>::max() : (n.x + n.duration) / quarter;
    const int hand = i >= first ? -1 : (n.track == 0 ? 1 : 0);
    played.push_back({begin / quarter, end, std::clamp(n.y, 0, 127), hand});
    places.push_back(i);
  }

  const int hand_range =
      ctr.option.get(OPTION::SET_HAND_RANGE) ? ctr.option.get(OPTION::HAND_RANGE) : MAX_HAND_RANGE;
  const vector<char> hands = find_hands(played, hand_range);
  vector<int> tracks(count - first, 0);
  for (unsigned int i = 0; i < places.size(); ++i) {
    if (places[i] >= first) {
      tracks[places[i] - first] = hands[i] == 0 ? 1 : 0;
    }
  }
  return tracks;
}
