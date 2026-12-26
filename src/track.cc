#include "track.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "define.h"

using std::pair;

void trackController::reset() {
  note_idx.clear();
  chord_of.clear();
  rank_of.clear();
  size_of.clear();
  pace_of.clear();
  next.clear();
  previous.clear();
  lines.clear();
  noteCount = 0;
  noteSum = 0;
}

void trackController::insert(unsigned int n) {
  noteCount++;
  noteSum += n_vec->at(n).y;
  // a live note that changes hands can be older than the newest note of its new track
  if (note_idx.empty() || note_idx.back() < n) {
    note_idx.push_back(n);
  }
  else {
    note_idx.insert(std::upper_bound(note_idx.begin(), note_idx.end(), n), n);
  }
}

void trackController::remove(unsigned int n) {
  // live notes only change hands shortly after they arrive, so they sit near the end
  for (auto it = note_idx.rbegin(); it != note_idx.rend(); ++it) {
    if (*it == n) {
      note_idx.erase(std::next(it).base());
      noteCount--;
      noteSum -= n_vec->at(n).y;
      return;
    }
  }
}

double trackController::build_lines(double from) {
  const auto get_x = [&](unsigned int idx) { return n_vec->at(idx).x; };
  const int changed = std::ranges::lower_bound(note_idx, from, {}, get_x) - note_idx.begin();
  // a note can still join the chord before it
  int first = changed;
  if (changed > 0) {
    const int last_chord = chord_of[changed - 1];
    while (first > 0 && chord_of[first - 1] == last_chord) {
      first--;
    }
  }
  find_chords(first);
  const int count = note_idx.size();
  previous.resize(first);
  previous.resize(count, -1);
  next.resize(first);
  next.resize(count, -1);
  int oldest = std::max(0, first - most_back);
  for (int i = oldest; i < first; i++) {
    if (next[i] >= first) {
      next[i] = -1;
    }
  }
  for (int i = first; i < count; i++) {
    link_note(i, first);
  }
  link_leaps(first);

  // lines that start at the same time are built together
  while (oldest > 0 && oldest < count && get_x(note_idx[oldest - 1]) == get_x(note_idx[oldest])) {
    oldest--;
  }
  const double lines_from = oldest < count ? std::min(from, get_x(note_idx[oldest])) : from;
  while (!lines.empty() && lines.back().x_l >= lines_from) {
    lines.pop_back();
  }
  add_lines(oldest);
  return lines_from;
}

void trackController::find_chords(int first) {
  // seconds between the notes of a chord, and of a rolled one
  constexpr double chord_step = 0.035 * UNIT_TPS;
  constexpr double roll_step = 0.11 * UNIT_TPS;
  constexpr int least_rolled = 3;
  const int count = note_idx.size();
  chord_of.resize(first);
  chord_of.resize(count, 0);
  rank_of.resize(count);
  size_of.resize(count);
  pace_of.resize(count);
  int chord = first == 0 ? 0 : chord_of[first - 1] + 1;
  for (int i = first; i < count; chord++) {
    int last = i + 1;
    while (last < count && get_note(last).x - get_note(last - 1).x <= chord_step &&
           get_note(last).x < find_end(last - 1)) {
      last++;
    }

    // rolled chords go one way and are held for longer than they take to play
    int roll_last = i + 1;
    double earliest_end = find_end(i);
    while (roll_last < count) {
      const note& n = get_note(roll_last);
      const int step = n.y - get_note(roll_last - 1).y;
      const int first_step = get_note(i + 1).y - get_note(i).y;
      const double end = std::min(earliest_end, find_end(roll_last));
      if (n.x - get_note(roll_last - 1).x > roll_step || step == 0 || (step > 0) != (first_step > 0) ||
          end - n.x < 2 * (n.x - get_note(i).x)) {
        break;
      }
      earliest_end = end;
      roll_last++;
    }
    if (roll_last - i >= least_rolled) {
      last = std::max(last, roll_last);
    }
    const double pace = find_pace(i);
    for (int j = i; j < last; j++) {
      chord_of[j] = chord;
      pace_of[j] = pace;
      size_of[j] = last - i;
      rank_of[j] = 0;
      for (int k = i; k < last; k++) {
        rank_of[j] += get_note(k).y < get_note(j).y;
      }
    }
    i = last;
  }
}

double trackController::find_pace(int first) const {
  constexpr double usual_pace = 0.5 * UNIT_TPS;
  constexpr double share = 0.25;
  if (first == 0) {
    return usual_pace;
  }
  int before = first - 1;
  while (before > 0 && chord_of[before - 1] == chord_of[first - 1]) {
    before--;
  }
  const double pace = pace_of[before];
  return std::lerp(pace, std::min(get_note(first).x - get_note(before).x, 2 * pace), share);
}

bool trackController::can_link(int a, int b) const {
  constexpr int widest_leap = 32;
  if (chord_of[a] >= chord_of[b] || std::abs(get_note(a).y - get_note(b).y) > widest_leap) {
    return false;
  }
  // detached notes belong together as long as nothing is left out between them
  constexpr double least_silence = 0.12 * UNIT_TPS;
  constexpr double most_silence = 1.2 * UNIT_TPS;
  const bool is_next = chord_of[b] == chord_of[a] + 1;
  const double longest = is_next ? std::clamp(1.2 * pace_of[a], least_silence, most_silence) : least_silence;
  return find_silence(a, b) <= std::max(get_note(a).duration, longest);
}

double trackController::find_silence(int a, int b) const {
  return std::max(0.0, get_note(b).x - find_end(a));
}

double trackController::find_cost(int a, int b) const {
  const note& from = get_note(a);
  const note& to = get_note(b);
  // several steps are better than a leap, for chords to move together
  const int leap = std::abs(from.y - to.y);
  double leap_cost = leap + 0.02 * leap * leap;
  if (chord_of[b] == chord_of[a] + 1 && size_of[a] > 1 && size_of[a] == size_of[b] &&
      rank_of[a] == rank_of[b]) {
    leap_cost /= 2;
  }
  // short notes have some more time
  constexpr double least_length = 0.12 * UNIT_TPS;
  constexpr double gap_cost = 5;
  constexpr double most_gap_cost = 8;
  const double gap = gap_cost * find_silence(a, b) / std::max(from.duration, least_length);
  constexpr double skip_cost = 3.5;
  constexpr double most_skip_cost = 10;
  const int skipped = chord_of[b] - chord_of[a] - 1;
  // held notes are a voice of their own next to moving ones, unless they are let go together
  constexpr double overlap_cost = 25;
  double outlasts = 0;
  if (find_end(a) > to.x) {
    outlasts = std::clamp((find_end(a) - find_end(b)) / std::max(to.duration, 1.0), 0.0, 1.0);
  }
  return leap_cost + std::min(most_gap_cost, gap) + std::min(most_skip_cost, skip_cost * skipped) +
         overlap_cost * outlasts;
}

bool trackController::is_crossing(int a, int b) const {
  const note& from = get_note(a);
  const note& to = get_note(b);
  const auto find_y = [&](int start, int end, double x) {
    const note& left = get_note(start);
    const note& right = get_note(end);
    return left.y + (right.y - left.y) * (x - left.x) / std::max(right.x - left.x, 1.0);
  };
  for (int c = b - 1; c >= std::max(0, a - most_back); c--) {
    const int d = next[c];
    if (d == -1 || c == a) {
      continue;
    }
    const double begin = std::max(from.x, get_note(c).x);
    const double end = std::min(to.x, get_note(d).x);
    if (begin < end &&
        (find_y(a, b, begin) - find_y(c, d, begin)) * (find_y(a, b, end) - find_y(c, d, end)) < 0) {
      return true;
    }
  }
  return false;
}

void trackController::link_note(int added, int first) {
  // cheapest way to give each note a different one before it, where earlier choices can change
  constexpr double alone_cost = 22;
  constexpr double tolerance = 1e-6;
  constexpr int most_steps = 64;
  struct step {
    int b;
    double cost;
    int taken_from;  // place of the step whose note takes the one before this
    int taken;
  };
  vector<step> steps = {{added, 0, -1, -1}};
  double best_cost = alone_cost;
  int best_step = 0;
  int best_free = -1;
  for (unsigned int i = 0; i < steps.size() && i < most_steps; i++) {
    const step current = steps[i];
    // replaced by a cheaper way to the same note
    if (std::any_of(steps.begin() + i + 1, steps.end(), [&](const step& s) { return s.b == current.b; })) {
      continue;
    }
    if (current.cost + alone_cost < best_cost - tolerance) {
      best_cost = current.cost + alone_cost;
      best_step = i;
      best_free = -1;
    }
    for (int a = current.b - 1; a >= std::max(0, current.b - most_back); a--) {
      if (a == previous[current.b] || !can_link(a, current.b)) {
        continue;
      }
      const double cost = find_cost(a, current.b);
      if (cost >= alone_cost) {
        continue;
      }
      if (next[a] == -1) {
        if (current.cost + cost < best_cost - tolerance) {
          best_cost = current.cost + cost;
          best_step = i;
          best_free = a;
        }
        continue;
      }
      const int b = next[a];
      if (b < first) {
        continue;
      }
      const double freed = current.cost + cost - find_cost(a, b);
      bool is_known =
          std::ranges::any_of(steps, [&](const step& s) { return s.b == b && s.cost <= freed + tolerance; });
      for (int j = i; j != -1 && !is_known; j = steps[j].taken_from) {
        is_known = steps[j].b == b;
      }
      if (!is_known) {
        steps.push_back({b, freed, static_cast<int>(i), a});
      }
    }
  }

  int given = best_free;
  for (int i = best_step; i != -1; i = steps[i].taken_from) {
    previous[steps[i].b] = given;
    if (given != -1) {
      next[given] = steps[i].b;
    }
    given = steps[i].taken;
  }
}

void trackController::link_leaps(int first) {
  constexpr double most_cost = 60;
  struct leap {
    int a;
    int b;
    double cost;
  };
  vector<leap> leaps;
  const int count = note_idx.size();
  for (int b = first; b < count; b++) {
    if (previous[b] != -1) {
      continue;
    }
    for (int a = b - 1; a >= std::max(0, b - most_back); a--) {
      if (next[a] == -1 && can_link(a, b)) {
        const double cost = find_cost(a, b);
        if (cost < most_cost) {
          leaps.push_back({a, b, cost});
        }
      }
    }
  }
  std::ranges::stable_sort(leaps, {}, &leap::cost);
  for (const leap& l : leaps) {
    if (next[l.a] == -1 && previous[l.b] == -1 && !is_crossing(l.a, l.b)) {
      next[l.a] = l.b;
      previous[l.b] = l.a;
    }
  }
}

int trackController::find_neighbor(int i, const vector<int>& links) const {
  constexpr double most_ratio = 2;
  const int count = note_idx.size();
  const note& own = get_note(i);
  int nearest = -1;
  const auto visit = [&](int j) {
    const note& n = get_note(j);
    const double ratio = n.duration / std::max(own.duration, 1.0);
    if (links[j] == -1 || ratio > most_ratio || ratio < 1 / most_ratio ||
        (nearest != -1 && std::abs(n.y - own.y) >= std::abs(get_note(nearest).y - own.y))) {
      return;
    }
    nearest = j;
  };
  for (int j = i - 1; j >= 0 && chord_of[j] == chord_of[i]; j--) {
    visit(j);
  }
  for (int j = i + 1; j < count && chord_of[j] == chord_of[i]; j++) {
    visit(j);
  }
  return nearest;
}

void trackController::add_lines(int first) {
  const int count = note_idx.size();
  // chords of different sizes share the ends of lines
  vector<pair<int, int>> links;
  for (int i = first; i < count; i++) {
    if (next[i] != -1) {
      links.push_back({i, next[i]});
    }
    else if (const int neighbor = find_neighbor(i, next);
             neighbor != -1 && can_link(i, next[neighbor]) && !get_note(i).isOn) {
      links.push_back({i, next[neighbor]});
    }
    else {
      links.push_back({i, -1});
    }
    if (previous[i] == -1) {
      const int neighbor = find_neighbor(i, previous);
      if (neighbor != -1 && previous[neighbor] >= first && can_link(previous[neighbor], i)) {
        links.push_back({previous[neighbor], i});
      }
    }
  }
  std::ranges::stable_sort(links, {}, &pair<int, int>::first);

  for (const auto& [a, b] : links) {
    const note& from = get_note(a);
    if (b == -1) {
      lines.push_back({note_idx[a], from.x, from.y, from.x + from.duration, from.y, from.isOn});
      continue;
    }
    const note& to = get_note(b);
    lines.push_back({note_idx[a], from.x, from.y, to.x, to.y, false, static_cast<int>(note_idx[b])});
  }
}
