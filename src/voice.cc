#include "voice.h"

#include <algorithm>
#include <cmath>

#include "sheetcomp.h"

using std::max;
using std::min;
using std::vector;

namespace {

// costs count quarter notes of written length lost
constexpr float split_cost = 1.25f;    // for a second voice at all
constexpr float cross_cost = 1.0f;     // for a note on the wrong side of the other voice
constexpr float inside_cost = 0.3f;    // for one between notes of the other voice
constexpr float hop_cost = 0.5f;       // for a line going on in the other voice
constexpr float gap_cost = 0.25f;      // for a rest inside a voice
constexpr float step_cost = 0.02f;     // for each step between notes of a voice
constexpr float mixed_cost = 0.5f;     // for lengths sharing a stem
constexpr float most_lost = 3.0f;      // for one note
constexpr float passing_share = 0.4f;  // of what a note loses when the next one outlasts it
constexpr float legato_share = 0.1f;   // when it only runs into the next one
constexpr float tied_share = 2.0f;     // when it is tied over the barline
constexpr float tied_least = 2.0f;     // and at least
constexpr int beam_width = 32;

struct group_range {
  int first = 0;
  int last = 0;

  bool empty() const { return first == last; }
  bool operator==(const group_range&) const = default;
};

struct voice_state {
  float cost;
  int from;               // state at the onset before
  group_range voices[2];  // what each voice played last
  int cut;                // groups at this onset from here on are in the lower voice
};

class voice_splitter {
 public:
  explicit voice_splitter(vector<voice_group*>& _groups) : groups(_groups) {}

  bool split();

 private:
  // what the last notes of a voice lose to its next ones
  float find_lost(const group_range& before, const group_range& after) const;
  float find_jump(const group_range& before, const group_range& after) const;
  // for lengths starting together in one voice
  float find_mixed(const group_range& range) const;
  float find_one_voice_cost() const;
  float find_step(const voice_state& state, const group_range (&now)[2]) const;
  int find_end(const group_range& range) const;

  vector<voice_group*>& groups;
  vector<group_range> onsets;
};

float voice_splitter::find_lost(const group_range& before, const group_range& after) const {
  if (before.empty() || after.empty()) {
    return 0;
  }
  const int begin = groups[after.first]->begin;
  int shortest = groups[after.first]->end;
  for (int i = after.first; i < after.last; ++i) {
    shortest = min(shortest, groups[i]->end);
  }
  float cost = 0;
  for (int i = before.first; i < before.last; ++i) {
    const int over = max(0, groups[i]->end - begin);
    const float lost = min(most_lost, static_cast<float>(over) / note_units[NOTE_QUARTER]);
    const bool legato = over <= legato_units;
    const bool passing = groups[i]->end < shortest - legato_units;
    if (groups[i]->tied) {
      cost += legato ? lost * tied_share : max(tied_least, lost * tied_share);
    }
    else {
      cost += lost * (legato ? legato_share : passing ? passing_share : 1.0f);
    }
  }
  return cost;
}

float voice_splitter::find_jump(const group_range& before, const group_range& after) const {
  const auto find_middle = [&](const group_range& range) {
    return (groups[range.first]->pitch + groups[range.last - 1]->pitch) / 2;
  };
  return std::abs(find_middle(after) - find_middle(before)) * step_cost;
}

float voice_splitter::find_mixed(const group_range& range) const {
  float cost = 0;
  for (int i = range.first + 1; i < range.last; ++i) {
    const voice_group& above = *groups[i - 1];
    const voice_group& below = *groups[i];
    const float apart = std::abs(above.end - below.end) / static_cast<float>(note_units[NOTE_QUARTER]);
    cost += min(1.0f, apart) * (above.lo - below.hi > voice_apart ? 2 * mixed_cost : mixed_cost);
  }
  return cost;
}

float voice_splitter::find_one_voice_cost() const {
  float cost = 0;
  for (unsigned int i = 0; i < onsets.size(); ++i) {
    cost += find_mixed(onsets[i]);
    if (i > 0) {
      cost += find_lost(onsets[i - 1], onsets[i]) + find_jump(onsets[i - 1], onsets[i]);
    }
  }
  return cost;
}

int voice_splitter::find_end(const group_range& range) const {
  int end = 0;
  for (int i = range.first; i < range.last; ++i) {
    end = max(end, groups[i]->end);
  }
  return end;
}

float voice_splitter::find_step(const voice_state& state, const group_range (&now)[2]) const {
  float cost = 0;
  for (int v = 0; v < 2; ++v) {
    if (now[v].empty()) {
      continue;
    }
    const group_range& own = state.voices[v];
    const group_range& other = state.voices[1 - v];
    const voice_group& top = *groups[now[v].first];
    const voice_group& bottom = *groups[now[v].last - 1];
    cost += find_mixed(now[v]) + find_lost(own, now[v]);

    const int own_end = find_end(own);
    const int other_end = find_end(other);
    if (!own.empty()) {
      cost += find_jump(own, now[v]);
      cost += top.begin - own_end >= rest_min_units ? gap_cost : 0;
    }
    // the other voice has stopped, and began its last notes after this one did; when both stop together, the
    // upper voice goes on for free
    const bool stopped = now[1 - v].empty() && !other.empty() && other_end <= top.begin + legato_units;
    if (stopped && (own.empty() || groups[other.first]->begin > groups[own.first]->begin)) {
      const bool together = own_end == top.begin && groups[other.first]->begin < own_end;
      cost += v == 0 && together ? 0 : hop_cost;
    }
    if (now[1 - v].empty() && other_end > top.begin + legato_units) {
      for (int i = other.first; i < other.last; ++i) {
        const voice_group& held = *groups[i];
        const bool crossed = v == 0 ? bottom.pitch < held.pitch : top.pitch > held.pitch;
        const bool inside = v == 0 ? bottom.lo < held.hi : top.hi > held.lo;
        if (held.end > top.begin + legato_units) {
          cost += crossed ? cross_cost : inside ? inside_cost : 0;
        }
      }
    }
  }
  return cost;
}

bool voice_splitter::split() {
  std::sort(groups.begin(), groups.end(), [](const voice_group* a, const voice_group* b) {
    return a->begin != b->begin   ? a->begin < b->begin
           : a->pitch != b->pitch ? a->pitch > b->pitch
                                  : a->end < b->end;
  });
  const int count = groups.size();
  for (int i = 0; i < count; ++i) {
    if (i == 0 || groups[i]->begin != groups[i - 1]->begin) {
      onsets.push_back({i, i});
    }
    onsets.back().last = i + 1;
  }
  const float one = find_one_voice_cost();
  if (one <= split_cost) {
    return false;
  }

  // the cheapest ways to have come to each onset, told apart by what both voices played last
  vector<vector<voice_state>> states(onsets.size() + 1);
  states[0].push_back({split_cost, -1, {}, 0});
  for (unsigned int o = 0; o < onsets.size(); ++o) {
    const group_range& onset = onsets[o];
    vector<voice_state>& next = states[o + 1];
    for (unsigned int s = 0; s < states[o].size(); ++s) {
      const voice_state& state = states[o][s];
      for (int cut = onset.first; cut <= onset.last; ++cut) {
        const group_range now[2] = {{onset.first, cut}, {cut, onset.last}};
        voice_state step = {state.cost + find_step(state, now), static_cast<int>(s), {}, cut};
        for (int v = 0; v < 2; ++v) {
          step.voices[v] = now[v].empty() ? state.voices[v] : now[v];
        }
        auto same = std::ranges::find_if(next, [&](const voice_state& n) {
          return n.voices[0] == step.voices[0] && n.voices[1] == step.voices[1];
        });
        if (same == next.end()) {
          next.push_back(step);
        }
        else if (step.cost < same->cost) {
          *same = step;
        }
      }
    }
    if (next.size() > beam_width) {
      std::ranges::nth_element(next, next.begin() + beam_width, {}, &voice_state::cost);
      next.resize(beam_width);
    }
  }

  int s = std::ranges::min_element(states.back(), {}, &voice_state::cost) - states.back().begin();
  if (states.back()[s].cost >= one) {
    return false;
  }
  bool used[2] = {false, false};
  for (int o = static_cast<int>(onsets.size()) - 1; o >= 0; --o) {
    const voice_state& state = states[o + 1][s];
    for (int i = onsets[o].first; i < onsets[o].last; ++i) {
      groups[i]->voice = i < state.cut ? 0 : 1;
      used[groups[i]->voice] = true;
    }
    s = state.from;
  }
  return used[0] && used[1];
}

}  // namespace

bool split_voices(vector<voice_group*>& groups) { return voice_splitter(groups).split(); }

bool split_tracks(vector<voice_group*>& groups) {
  double pitch[2] = {0, 0};
  int count[2] = {0, 0};
  const int track = groups.empty() ? 0 : groups.front()->track;
  for (voice_group* g : groups) {
    g->voice = g->track == track ? 0 : 1;
    pitch[g->voice] += g->pitch * g->count;
    count[g->voice] += g->count;
  }
  if (count[0] == 0 || count[1] == 0) {
    return false;
  }
  if (pitch[0] / count[0] < pitch[1] / count[1]) {
    for (voice_group* g : groups) {
      g->voice = 1 - g->voice;
    }
  }
  return true;
}
