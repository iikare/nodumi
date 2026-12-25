#include "ball.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "define.h"
#include "draw.h"
#include "lerp.h"
#include "wrap.h"

using std::vector;

int draw_balls(const note_scene& scene, const roll_view& view, const time_axis& axis, const point& mouse) {
  // of a ball once it is played
  constexpr float least_size = 0.32f;
  constexpr float played_fill = 0.35f;
  constexpr double margin = 72;
  const double length = view.get_length();

  struct ball {
    int note;
    vec2 start;
    vec2 at;
    float full_radius;
    float radius;
    float held;  // 1 while sounding, then down to 0
  };
  vector<ball> balls;
  int hovered = -1;
  for (const auto& [first, last] :
       scene.find_notes(axis.find_time(-margin), axis.find_time(length + margin))) {
    for (int i = first; i < last; i++) {
      const note& n = scene.notes[i];
      const double width = n.duration * axis.zoom;
      const float full_radius = 1 + 2 * std::log2(1 + width);
      const vec2 start = {static_cast<float>(axis.find_place(n.x)),
                          static_cast<float>(view.find_row(n.y) + view.get_row_size() / 2)};
      if (start.x + width + full_radius < 0 || start.x - full_radius > length) {
        continue;
      }
      // waits at its start, follows the now line, and is left at its end
      const bool sounding = scene.is_sounding(i);
      const double played =
          n.isOn ? 0 : std::clamp((scene.offset - n.x) / std::max(n.duration, 1e-3), 0.0, 1.0);
      const float x = sounding ? axis.now : n.x > scene.offset ? start.x : start.x + width;
      const float radius = full_radius * std::lerp(1.0f, least_size, static_cast<float>(played));
      const double released = scene.offset - n.x - n.duration;
      const float held = sounding ? 1 : x > axis.now ? 0 : 1 - smooth_step(released / note_scene::fade_time);
      balls.push_back({i, start, {x, start.y}, full_radius, radius, held});

      const bool on_trail = sounding && mouse.x > start.x && mouse.x < x && std::abs(mouse.y - start.y) < 4;
      if (on_trail || std::hypot(mouse.x - x, mouse.y - start.y) < std::max(4.0f, radius)) {
        hovered = i;
      }
    }
  }

  vector<node> nodes;
  for (const ball& b : balls) {
    if (b.held > 0) {
      continue;
    }
    const bool played = b.at.x < axis.now;
    nodes.push_back({b.at, b.radius, scene.get_color(b.note, b.note != hovered), played ? played_fill : 0,
                     255 * axis.find_focus(b.at.x, length)});
  }
  draw_nodes(nodes);

  nodes.clear();
  for (const ball& b : balls) {
    if (b.held <= 0) {
      continue;
    }
    // the trail outlasts its note, and fades with it
    const colorRGB& col = scene.get_color(b.note, b.note != hovered);
    const float light = scene.find_light(b.note);
    const float left = b.radius / b.full_radius;
    ctr.gfx.set_light(light);
    draw_gradient_strip({{b.start, 1.5f, col, 30 * b.held}, {b.at, 1.3f * b.radius, col, 170 * b.held}});
    ctr.gfx.set_light(0);
    draw_halo(b.at, b.radius, col, 0.7f * scene.find_level(b.note), light);
    draw_discs({{b.start, 2 + 0.25f * b.radius, col, 200 * left * b.held}}, 1.5f);
    nodes.push_back({b.at, b.radius, col, std::lerp(played_fill, 1.0f, b.held),
                     255 * std::lerp(axis.find_focus(b.at.x, length), 1.0f, b.held)});
    if (scene.is_sounding(b.note)) {
      const vec2 at = view.to_window(b.at.x, b.at.y);
      ctr.particle.add_emitter(b.note, {at.x, at.y, 0, 0, col, scene.get_color(b.note, b.note == hovered)});
    }
  }
  draw_nodes(nodes);
  return hovered;
}
