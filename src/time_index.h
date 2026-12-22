#pragma once

#include <algorithm>
#include <utility>
#include <vector>

using std::pair;
using std::vector;

// finds items near a span of time without visiting the rest
class time_index {
 public:
  // items can be in several runs, such as one per track, each in order of start time
  template <class T, class S, class E>
  void build(const vector<T>& items, S start, E end) {
    clear();
    starts.reserve(items.size());
    last_ends.reserve(items.size());
    for (const T& item : items) {
      const double item_start = start(item);
      const double item_end = end(item);
      const bool new_run = starts.empty() || item_start < starts.back();
      if (new_run) {
        runs.push_back(starts.size());
      }
      starts.push_back(item_start);
      last_ends.push_back(new_run ? item_end : std::max(last_ends.back(), item_end));
    }
  }

  void clear() {
    runs.clear();
    starts.clear();
    last_ends.clear();
  }

  // half open index ranges in item order, which can include some items that ended before the span
  vector<pair<int, int>> find(double left, double right) const {
    vector<pair<int, int>> found;
    for (unsigned int i = 0; i < runs.size(); i++) {
      const auto run_start = starts.begin() + runs[i];
      const auto run_end = i + 1 < runs.size() ? starts.begin() + runs[i + 1] : starts.end();
      const int last = std::upper_bound(run_start, run_end, right) - starts.begin();
      const int first =
          std::lower_bound(last_ends.begin() + runs[i], last_ends.begin() + last, left) - last_ends.begin();
      if (first < last) {
        found.push_back({first, last});
      }
    }
    return found;
  }

 private:
  vector<int> runs;
  vector<double> starts;
  // latest end so far within a run
  vector<double> last_ends;
};
