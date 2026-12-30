#include <SDL3/SDL_main.h>

#include <algorithm>
#include <filesystem>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "aghfile.h"
#include "ball.h"
#include "box.h"
#include "build_target.h"
#include "color.h"
#include "controller.h"
#include "data.h"
#include "define.h"
#include "draw.h"
#include "enum.h"
#include "fft.h"
#include "image.h"
#include "lerp.h"
#include "lines.h"
#include "log.h"
#include "menu.h"
#include "menuctr.h"
#include "misc.h"
#include "pedal.h"
#include "piano.h"
#include "scene.h"
#include "script.h"
#include "spectrum.h"
#include "strings.h"
#include "view.h"
#include "wrap.h"

using std::max;
using std::min;
using std::pair;
using std::string;
using std::to_string;
using std::vector;

controller ctr;

int main(int argc, char* argv[]) {
  script_mode script;
  const script_mode::outcome arguments = script.read(argc, argv);
  if (arguments != script_mode::outcome::RUN) {
    return arguments == script_mode::outcome::EXIT ? 0 : 1;
  }

  // no packed executable data can be loaded before this point
  if (!ctr.init(assetSet, script.get_window_size(), script.has_video())) {
    return 1;
  }

  // program-wide variables

  // song time passed per second an arrow key is held
  constexpr double nav_speed = 1.8 * UNIT_TPS;
  constexpr double nav_speed_fast = 18 * UNIT_TPS;
  double pauseOffset = 0;

  view_settings settings;
  settings.now_line_x = ctr.getWidth() / 2.0;
  bool nowMove = false;
  bool colorMove = false;
  bool colorSquare = false;
  bool colorCircle = false;

  const auto find_zoom = [&]() -> double& {
    return settings.display_mode == DISPLAY_VORONOI ? settings.voronoi_zoom : settings.note_zoom;
  };

  int shown_layout = 0;
  bool overview_move = false;

  string FPSText = "";

  enumChecker<hoverType> hoverType;
  ACTION action = ACTION::NONE;

  // color variables
  int selectType = SELECT_NONE;

  bool clearFile = false;
  // file the save dialog was opened for
  string save_source;

  // right click variables
  int clickNote = -1;
  int clickTmp = -1;
  bool clickOn = false;
  bool clickOnTmp = false;

  // screen space conversion functions
  // without smooth edges the scroll moves in whole pixels, so everything shifts together instead of each
  // element rounding alone; paused, whole pixels keep lines sharp
  const auto find_scroll = [&]() {
    const double scroll = ctr.timeOffset * find_zoom();
    const bool moving = ctr.is_playing() || ctr.getLiveState();
    return moving && ctr.option.get(OPTION::SMOOTH_EDGES) ? scroll : round(scroll);
  };
  // of the frame being drawn
  double frame_zoom = 1;
  double frame_left = 0;
  const auto convertSSX = [&](double value) { return frame_left + value * frame_zoom; };

  const auto find_notch = [](bool fine) {
    return fine ? window_controller::fine_notch_scale : window_controller::notch_scale;
  };
  // zoom as shown, in pixels per 1 / ZOOM_TPS seconds
  constexpr double shown_zoom_scale = UNIT_TPS / static_cast<double>(ZOOM_TPS);
  constexpr double min_shown_zoom = 0.00001;
  constexpr double max_shown_zoom = 1.2;
  const auto shown_zoom = [&]() { return find_zoom() * shown_zoom_scale; };

  // inverse of convertSSX
  const auto inverse_ssx = [&](double x) { return (x - frame_left) / frame_zoom; };

  // index ranges of notes that reach between two positions on the screen, up to the newest in live play
  const auto find_notes_between = [&](double left, double right) {
    if (ctr.getLiveState()) {
      return vector<pair<int, int>>{{ctr.getStream().find_first_live(inverse_ssx(left)), ctr.getNoteCount()}};
    }
    return ctr.getStream().find_notes(inverse_ssx(left), inverse_ssx(right));
  };
  // menu variables
  constexpr int tl_spacing = 4;
  vec2 songTimePosition = {6.0f, 26.0f};

  // menu objects
  menu fileMenu(ctr.getSize(), CONTENT_FILE, TYPE_MAIN, ctr.menu.getOffset(), 0);

  menu editMenu(ctr.getSize(), CONTENT_EDIT, TYPE_MAIN, ctr.menu.getOffset(), 0);

  menu viewMenu(ctr.getSize(), CONTENT_VIEW, TYPE_MAIN, ctr.menu.getOffset(), 0);

  menu displayMenu(ctr.getSize(), CONTENT_DISPLAY, TYPE_SUB, viewMenu.getX() + viewMenu.getWidth(),
                   viewMenu.getItemY(VIEW_MENU_DISPLAY_MODE), &viewMenu, 1);

  menu orientationMenu(ctr.getSize(), CONTENT_ORIENTATION, TYPE_SUB, viewMenu.getX() + viewMenu.getWidth(),
                       viewMenu.getItemY(VIEW_MENU_ORIENTATION), &viewMenu, 2);

  menu songMenu(ctr.getSize(), CONTENT_SONG, TYPE_SUB, viewMenu.getX() + viewMenu.getWidth(),
                viewMenu.getItemY(VIEW_MENU_SONG_TIME), &viewMenu, 3);

  menu midiMenu(ctr.getSize(), CONTENT_MIDI, TYPE_MAIN, ctr.menu.getOffset(), 0);

  menu inputMenu(ctr.getSize(), CONTENT_INPUT, TYPE_SUB, midiMenu.getX() + midiMenu.getWidth(),
                 midiMenu.getItemY(MIDI_MENU_INPUT), &midiMenu, 1);

  menu outputMenu(ctr.getSize(), CONTENT_OUTPUT, TYPE_SUB, midiMenu.getX() + midiMenu.getWidth(),
                  midiMenu.getItemY(MIDI_MENU_OUTPUT), &midiMenu, 2);

  menu colorMenu(ctr.getSize(), CONTENT_COLOR, TYPE_MAIN, ctr.menu.getOffset(), 0);

  menu schemeMenu(ctr.getSize(), CONTENT_SCHEME, TYPE_SUB, colorMenu.getX() + colorMenu.getWidth(),
                  colorMenu.getItemY(COLOR_MENU_COLOR_BY), &colorMenu, 1);

  menu infoMenu(ctr.getSize(), CONTENT_INFO, TYPE_MAIN, ctr.menu.getOffset(), 0);

  menu paletteMenu(ctr.getSize(), CONTENT_PALETTE, TYPE_SUB, colorMenu.getX() + colorMenu.getWidth(),
                   colorMenu.getItemY(COLOR_MENU_COLOR_SCHEME), &colorMenu, 2);

  vector<string> rightMenuContents = ctr.generateMenuLabels(CONTENT_RIGHT);
  menu rightMenu(ctr.getSize(), CONTENT_RIGHT, TYPE_RIGHT, -100, -100);

  menu colorSelect(ctr.getSize(), CONTENT_COLORSELECT, TYPE_COLOR, -100, -100, &rightMenu, 1);

  // for when the notes are replaced, as an open menu could still refer to one of them
  const auto reset_click = [&]() {
    clickNote = -1;
    selectType = SELECT_NONE;
    colorMove = false;
    rightMenu.render = false;
    colorSelect.render = false;
  };

  const auto set_menu_labels = [&]() {
    viewMenu.setContentLabel(settings.now_line ? "VIEW_MENU_HIDE_NOW_LINE" : "VIEW_MENU_SHOW_NOW_LINE",
                             VIEW_MENU_NOW_LINE);
    viewMenu.setContentLabel(settings.show_fps ? "VIEW_MENU_HIDE_FPS" : "VIEW_MENU_SHOW_FPS", VIEW_MENU_FPS);
    viewMenu.setContentLabel(settings.show_image ? "VIEW_MENU_HIDE_BACKGROUND" : "VIEW_MENU_SHOW_BACKGROUND",
                             VIEW_MENU_BACKGROUND);
    viewMenu.setContentLabel(
        settings.show_key ? "VIEW_MENU_HIDE_KEY_SIGNATURE" : "VIEW_MENU_SHOW_KEY_SIGNATURE",
        VIEW_MENU_KEY_SIGNATURE);
    viewMenu.setContentLabel(settings.show_tempo ? "VIEW_MENU_HIDE_TEMPO" : "VIEW_MENU_SHOW_TEMPO",
                             VIEW_MENU_TEMPO);
    editMenu.setContentLabel(
        ctr.renderSheet ? "EDIT_MENU_DISABLE_SHEET_MUSIC" : "EDIT_MENU_ENABLE_SHEET_MUSIC",
        EDIT_MENU_SHEET_MUSIC);
    viewMenu.setContentLabel(
        settings.measure_line ? "VIEW_MENU_HIDE_MEASURE_LINE" : "VIEW_MENU_SHOW_MEASURE_LINE",
        VIEW_MENU_MEASURE_LINE);
    viewMenu.setContentLabel(
        settings.measure_number ? "VIEW_MENU_HIDE_MEASURE_NUMBER" : "VIEW_MENU_SHOW_MEASURE_NUMBER",
        VIEW_MENU_MEASURE_NUMBER);
    viewMenu.setContentLabel(
        settings.song_time_type != SONGTIME_NONE ? "VIEW_MENU_HIDE_SONG_TIME" : "VIEW_MENU_SHOW_SONG_TIME",
        VIEW_MENU_SONG_TIME);
    viewMenu.setContentLabel(settings.show_overview ? "VIEW_MENU_HIDE_OVERVIEW" : "VIEW_MENU_SHOW_OVERVIEW",
                             VIEW_MENU_OVERVIEW);
    viewMenu.setContentLabel(settings.show_piano ? "VIEW_MENU_HIDE_PIANO" : "VIEW_MENU_SHOW_PIANO",
                             VIEW_MENU_PIANO);
  };

  ctr.update_bars();
  script.open_files(settings);

  // main program logic
  while (ctr.getProgramState()) {
    ctr.open_file.update();
    ctr.open_image.update();
    ctr.save_file.update();
    ctr.save_video.update();

    if (ctr.open_file.pending() || clearFile) {
      bool file_changed = clearFile;
      if (ctr.open_file.pending()) {
        const fileType loaded = ctr.load(ctr.open_file.getPath(), settings, script.keeps_look());
        file_changed = loaded != FILE_NONE;

        if (loaded == FILE_MKI) {
          set_menu_labels();
        }
        ctr.update_bars();

        ctr.open_file.reset();
      }
      if (clearFile) {
        clearFile = false;
        ctr.clear();
      }
      if (file_changed) {
        ctr.run = false;
        ctr.timeOffset = 0;
        ctr.curMeasure = ctr.findCurrentMeasure(0);
        pauseOffset = 0;
        reset_click();
      }
    }

    if (ctr.save_file.pending()) {
      ctr.save_file.resetPending();
      string save_path = ctr.save_file.getPath();
      // the file could have been closed or replaced while the dialog was open
      if (ctr.getFileType() == FILE_NONE || ctr.getFileFullPath() != save_source) {
        logW(LL_WARN, "file changed since the save dialog was opened, not saved:", save_path);
      }
      else {
        if (getExtension(save_path) != "mki") {
          save_path = ctr.add_extension(save_path, "mki");
        }
        if (!save_path.empty()) {
          ctr.save(save_path, settings);
        }
      }
    }

    // video frames keep the size the window starts with
    if (ctr.save_video.pending() && !ctr.window.is_restoring()) {
      string video_path = ctr.save_video.getPath();
      ctr.save_video.reset();
      if (!any_of(getExtension(video_path), "mp4", "mkv")) {
        video_path = ctr.add_extension(video_path, "mp4");
      }
      if (!video_path.empty() && ctr.start_video(video_path)) {
        pauseOffset = ctr.timeOffset;
      }
    }

    if (ctr.open_image.pending()) {
      ctr.image.start_load(ctr.open_image.getPath());
      ctr.open_image.reset();
    }
    if (script.is_waiting()) {
      script.set_view(settings);
    }
    switch (ctr.image.update()) {
      case IMAGE_LOAD::OPENED:
        settings.show_image = true;
        ctr.undo_image_darken();
        viewMenu.setContentLabel("VIEW_MENU_HIDE_BACKGROUND", VIEW_MENU_BACKGROUND);
        break;
      case IMAGE_LOAD::FAILED:
        ctr.show_error("unable to open " + ctr.image.get_load_path());
        break;
      default:
        break;
    }
    if (script.is_waiting()) {
      action = script.finish(settings);
      pauseOffset = ctr.timeOffset;
      set_menu_labels();
    }

    if (ctr.getLiveState()) {
      ctr.timeOffset = ctr.livePlayOffset;
      ctr.run = false;
    }
    // empty input queue even if not rendering live input
    ctr.input.update();

    // preprocess variables
    clickTmp = -1;
    hoverType.clear();
    ctr.setShaderValue("SH_OVERLAY", "hover", 0);  // linked w/hoverType
    const bool has_glow = ctr.option.get(get_glow_option(settings.display_mode));
    const note_scene scene(settings.color_mode, settings.tonic_offset, has_glow);
    ctr.dialog.follow_mode(settings.display_mode);
    const vector<note>& notes = scene.notes;
    midi& stream = ctr.getStream();
    unsigned int tl_offset = 4;

    // update menu variables
    songTimePosition.y = 26.0f + (ctr.renderSheet ? ctr.barHeight : 0);

    // these two have places of their own for the keys and time
    const bool is_roll = settings.display_mode != DISPLAY_ORBIT && settings.display_mode != DISPLAY_TONNETZ;
    const bool falling = is_roll && settings.orientation == ORIENT_FALLING;
    const bool has_piano = is_roll && settings.show_piano;
    // modes on the roll share their positions, so particles can stay
    const int layout = is_roll ? 2 * falling + has_piano : -settings.display_mode;
    if (layout != shown_layout) {
      ctr.particle.clear();
      shown_layout = layout;
    }
    const bool has_overview =
        settings.show_overview && !ctr.getLiveState() && ctr.getNoteCount() > 0 && ctr.getLastTime() > 0;

    // from the bottom up, the overview, the piano, and the notes
    const int overview_height = has_overview ? overview_strip::height : 0;
    const rect overview_area = {0, ctr.getHeight() - overview_height, ctr.getWidth(), overview_height};
    const int piano_height =
        has_piano && falling ? find_piano_depth(ctr.getWidth(), overview_area.y - ctr.topHeight, false) : 0;
    const int view_bottom = overview_area.y - piano_height;
    const int piano_width =
        has_piano && !falling ? find_piano_depth(view_bottom - ctr.topHeight, ctr.getWidth(), true) : 0;
    // played notes would fall out of view or go behind the piano, so they move the other way
    const bool rising = falling && ctr.getLiveState();
    const bool mirrored = piano_width > 0 && ctr.getLiveState();
    const roll_direction direction = rising     ? roll_direction::UP
                                     : falling  ? roll_direction::DOWN
                                     : mirrored ? roll_direction::RIGHT
                                                : roll_direction::LEFT;
    const roll_view view(ctr.getWidth(), ctr.topHeight, view_bottom, piano_width, ctr.menuHeight, direction);

    // for sizes that look the same at every window size
    const double view_scale =
        min(static_cast<double>(ctr.getWidth()) / W_WIDTH,
            static_cast<double>(ctr.getHeight() - ctr.menuHeight) / (W_HEIGHT - ctr.menuHeight));

    const auto find_now = [&]() -> double {
      if (!falling) {
        return !has_piano ? settings.now_line_x : mirrored ? view.get_length() : piano_width;
      }
      const double up = has_piano ? 0 : round(settings.fall_now * view.get_length());
      return rising ? view.get_length() - up : up;
    };
    const double now_x = find_now();
    frame_zoom = find_zoom();
    frame_left = now_x - find_scroll();

    // the pointer along time and across the keys, far away if it isn't over the notes
    const point no_pointer = {-10000, -10000};
    const bool on_view = view.contains(getMousePosition());
    const point roll_mouse = on_view ? view.from_window(getMousePosition()) : no_pointer;
    const auto on_now_line = [&]() {
      return settings.now_line && is_roll && !has_piano &&
             pointInBox(roll_mouse, {static_cast<int>(now_x - 3), view.get_top(), 6,
                                     view.get_breadth() - view.get_top()});
    };
    // notes within some pixels of the view
    const auto find_near_notes = [&](double margin) {
      return find_notes_between(-margin, view.get_length() + margin);
    };
    const auto add_emitter = [&](int i, double x, double y, double w, double h, const colorRGB& col,
                                 const colorRGB& col_inv) {
      if (direction == roll_direction::LEFT) {
        ctr.particle.add_emitter(i, {x, y, w, h, col, col_inv});
        return;
      }
      const vec2 near = view.to_window(x, y);
      const vec2 far = view.to_window(x + w, y + h);
      ctr.particle.add_emitter(
          i, {min(near.x, far.x), min(near.y, far.y), falling ? h : w, falling ? w : h, col, col_inv});
    };

    // update hover status
    if (ctr.dialog.hover()) {
      hoverType.add(HOVER_DIALOG);
    }

    // main render loop
    ctr.beginFrame();
    clearBackground(ctr.bgColor);

    if (settings.show_image) {
      ctr.image.render();
      if (!hoverType.contains(HOVER_DIALOG) && getMousePosition().y < view_bottom) {
        if (getMousePosition().x > ctr.image.getX() &&
            getMousePosition().x < ctr.image.getX() + ctr.image.getWidth()) {
          if (getMousePosition().y > ctr.image.getY() &&
              getMousePosition().y < ctr.image.getY() + ctr.image.getHeight()) {
            hoverType.add(HOVER_IMAGE);
          }
        }
      }
    }

    switch (settings.display_mode) {
      case DISPLAY_VORONOI: {
        // notes past either edge keep the edge cells from popping
        constexpr double voronoi_margin = 1.0 + voronoiController::spare_screens;
        const double zoom = find_zoom();
        const double scroll = find_scroll();
        const site_view sites = {zoom,
                                 now_x,
                                 scroll,
                                 view.get_length(),
                                 view.get_breadth(),
                                 view.get_top(),
                                 falling,
                                 settings.color_mode,
                                 settings.tonic_offset,
                                 ctr.option.get(OPTION::SCALE_VELOCITY) != 0,
                                 scene.colors_off};
        if (ctr.getLiveState() || !ctr.voronoi.has_view(sites)) {
          const float cH = view.get_row_size();
          const double margin = voronoi_margin * view.get_length();
          const double start_x = now_x - scroll;
          const double round_start_x = now_x - round(ctr.timeOffset * zoom);
          ctr.voronoi.start_view(sites);
          for (const auto& [first, last] : find_near_notes(margin + 1)) {
            for (int i = first; i < last; i++) {
              const double note_x = notes[i].x * zoom;
              const float x = start_x + note_x;
              if (x < -margin || x > view.get_length() + margin) {
                continue;
              }
              const float radius = 1 + log2(max(1.0, notes[i].duration * zoom) + 1);
              ctr.voronoi.add_note(i, x, view.find_row(notes[i].y) + cH / 2, lround(round_start_x + note_x),
                                   radius, scene.get_color(i, false));
            }
          }
          ctr.voronoi.finish_view();
        }
        ctr.voronoi.begin_frame(scroll);
        const float shift = ctr.voronoi.get_shift();

        // hovering a note flips its colors and selects it, as updateClickIndex does in the note loop
        vector<int> hovered;
        if (!hoverType.contains(HOVER_DIALOG) && !ctr.menu.mouseOnMenu()) {
          constexpr double max_reach = 32;
          const float mouse_x = roll_mouse.x;
          const float mouse_y = roll_mouse.y;
          for (const auto& [first, last] : find_notes_between(mouse_x - max_reach, mouse_x + max_reach)) {
            for (int i = first; i < last; i++) {
              const auto* dot = ctr.voronoi.find_dot(i);
              if (dot != nullptr &&
                  getDistance(mouse_x, mouse_y, dot->center.x + shift, dot->center.y) < dot->radius + 2) {
                hovered.push_back(i);
                clickOnTmp = scene.is_sounding(i);
                clickTmp = i;
                hoverType.add(HOVER_NOTE);
                if (!clickOnTmp) {
                  const colorRGB& col = scene.get_color(i, true);
                  ctr.voronoi.set_color(*dot, col, {col, col, 0}, 0, {});
                }
              }
            }
          }
        }

        for (const auto& [first, last] :
             scene.find_notes(scene.offset - note_scene::fade_time, scene.offset)) {
          for (int i = first; i < last; i++) {
            const float level = scene.find_level(i);
            const auto* dot = level > 0 ? ctr.voronoi.find_dot(i) : nullptr;
            if (dot == nullptr) {
              continue;
            }
            const bool on = std::ranges::find(hovered, i) == hovered.end();
            const colorRGB& own = scene.get_color(i, !on);
            const colorRGB& lit = scene.get_color(i, on);
            const float shown = smooth_step(2.5 * level);
            const colorRGB col = colorLERP(own, lit, shown);
            ctr.voronoi.set_color(*dot, col, {own, lit, shown}, scene.find_light(i),
                                  voronoiController::find_size(notes[i], scene.offset));

            // particles only come from notes that start near the screen
            const float x = dot->center.x + shift;
            if (scene.is_sounding(i) && x > -0.2 * view.get_length() && x < 1.2 * view.get_length()) {
              add_emitter(i, x, dot->center.y - dot->radius / 2.0, 0, dot->radius, col,
                          scene.get_color(i, !on));
            }
          }
        }
        view.begin();
        ctr.voronoi.render(falling ? 0 : ctr.barHeight);
        view.end();
      } break;
    }

    if (settings.display_mode == DISPLAY_VORONOI) {
      ctr.gfx.copy_target(ctr.cells_under);
      ctr.setShaderTexture("SH_CONTRAST", "texture1", ctr.cells_under);
      ctr.beginShaderMode("SH_CONTRAST");
    }

    const vec2 number_size = measureTextEx(to_string(stream.measureMap.size() - 1));
    const double measureSpacing = falling ? number_size.y : number_size.x;

    if (is_roll && (settings.measure_line || settings.measure_number)) {
      constexpr int maxMeasureSpacing = 5;
      // the widest number or a hover box can reach the screen from just outside it
      const double measure_left = -measureSpacing - 8;
      const auto& numbered = stream.find_numbered_measures(find_zoom(), measureSpacing + 10);
      for (unsigned int i = stream.find_first_measure(inverse_ssx(measure_left)); i < stream.measureMap.size();
           i++) {
        float measureLineOpacityRatio = 0.5;
        const int measureLineY = view.get_top();
        double measureLineX = convertSSX(stream.measureMap[i].getLocation());
        if (measureLineX >= view.get_length() + 4) {
          break;
        }
        // whole pixels keep the color of lines constant and numbers sharp while notes scroll between pixels
        // lines are often exactly between two pixels at half a pixel per frame, where rounding would flicker
        constexpr double tie_offset = 0.1;
        const int line_column =
            ctr.option.get(OPTION::SMOOTH_EDGES) ? lround(measureLineX - tie_offset) : measureLineX;
        if (settings.display_mode == DISPLAY_VORONOI) {
          const vec2 exact = view.to_window(measureLineX, 0);
          const vec2 drawn = view.to_window(line_column, 0);
          ctr.setShaderValue("SH_CONTRAST", "under_shift", vec2{exact.x - drawn.x, drawn.y - exact.y});
        }
        double line_ratio = 1.0;
        if (i && i + 1 < stream.measureMap.size()) {
          double m_space = convertSSX(stream.measureMap[i + 1].getLocation()) - measureLineX;
          if (m_space < maxMeasureSpacing) {
            line_ratio = clampValue(m_space / maxMeasureSpacing, 0.0, 1.0);
          }
        }

        if (settings.measure_line) {
          if (pointInBox(roll_mouse,
                         {int(measureLineX - 3), measureLineY, 6, view.get_breadth() - measureLineY}) &&
              !hoverType.containsLastFrame(HOVER_MENU) && !hoverType.contains(HOVER_DIALOG, HOVER_MEASURE)) {
            measureLineOpacityRatio = 1;
            hoverType.add(HOVER_MEASURE);
          }
          if (settings.display_mode == DISPLAY_VORONOI) {
            measureLineOpacityRatio = 1;
          }
          if (!settings.now_line || fabs(now_x - measureLineX) > 3) {
            view.begin();
            drawLineEx(line_column, measureLineY, line_column, view.get_breadth(), 1, ctr.bgMeasure,
                       255 * measureLineOpacityRatio * line_ratio);
            view.end();
          }
        }

        if (settings.measure_number) {
          if (std::binary_search(numbered.begin(), numbered.end(), i)) {
            // measure number / song time + key sig collision detection
            vec2 songInfoSize = {0, 0};
            switch (settings.song_time_type) {
              case SONGTIME_ABSOLUTE:
                songInfoSize = measureTextEx(getSongTime(ctr.timeOffset));
                break;
              case SONGTIME_RELATIVE:
                songInfoSize = measureTextEx(getSongPercent(ctr.timeOffset));
                break;
            }
            if (settings.show_key) {
              // approximate actual rendered label width, it is usually good
              // enough
              vec2 keySigSize = measureTextEx(ctr.getKeySigLabel(ctr.timeOffset));
              songInfoSize.x += keySigSize.x;
              songInfoSize.y += keySigSize.y;

              if (settings.song_time_type != SONGTIME_NONE) {
                songInfoSize.x += tl_spacing;
              }
            }
            if (settings.show_tempo && !ctr.getLiveState()) {
              songInfoSize.x += measureTextEx(ctr.getTempoLabel(ctr.timeOffset)).x;
              songInfoSize.x += tl_spacing;
              if (settings.song_time_type != SONGTIME_NONE || settings.show_key) {
                songInfoSize.x += tl_spacing;
              }
            }

            if (falling) {
              // numbers stand on their line, and fade below the labels or at the edges
              const double line_y = view.to_window(line_column, 0).y;
              const double text_y = line_y - number_size.y - 3;
              const bool has_labels = songInfoSize.x > 0 || settings.show_key;
              const double fade_height = 2.0 * number_size.y;
              const double label_bottom = songTimePosition.y + number_size.y;
              const double above = has_labels ? (text_y - label_bottom) / number_size.y
                                              : (line_y - ctr.topHeight) / fade_height;
              const double below = (view_bottom - line_y) / fade_height;
              const double alpha = 255 * clampValue(min(above, below), 0.0, 1.0);
              if (alpha > 0) {
                drawTextEx(to_string(i + 1), 4, text_y, ctr.bgColor2, alpha);
              }
              continue;
            }

            // numbers are on the side that their measure is on, and fade towards the edges
            const string number = to_string(i + 1);
            const double number_x =
                mirrored ? view.to_window(line_column, 0).x - 4 - measureTextEx(number).x : line_column + 4;
            const double place = (mirrored ? number_x - 4 : measureLineX) - piano_width;
            const double room = ctr.getWidth() - piano_width;
            double fadeWidth = 2.0 * measureSpacing;
            int measureLineTextAlpha = 255 * clampValue(min(fadeWidth, room - place) / fadeWidth, 0.0, 1.0);

            if (((settings.show_tempo && !ctr.getLiveState()) || settings.show_key ||
                 settings.song_time_type != SONGTIME_NONE) &&
                place + 4 < songInfoSize.x + fadeWidth / 2.0) {
              measureLineTextAlpha =
                  max(0.0, min(255.0, 255.0 * (1 - (songInfoSize.x + fadeWidth / 2.0 - place - 4) / 10)));
            }
            else if (place < fadeWidth) {
              measureLineTextAlpha = 255 * max(0.0, (min(fadeWidth, place + measureSpacing)) / fadeWidth);
            }

            int measureTextY = ctr.menuHeight + 4 + (ctr.renderSheet ? ctr.barHeight : 0);
            drawTextEx(number, number_x, measureTextY, ctr.bgColor2, measureLineTextAlpha);
          }
        }
      }
    }

    if (is_roll && ctr.option.get(OPTION::SHOW_PEDAL)) {
      const time_axis axis = {frame_left, frame_zoom, now_x};
      view.begin();
      draw_pedal_strip(stream.pedal_depths, view, axis);
      view.end();
      draw_pedal_depth(find_pedal_depth(stream.pedal_depths, ctr.timeOffset), view, axis);
    }

    if (settings.display_mode == DISPLAY_VORONOI) {
      ctr.endShaderMode();
    }

    if (settings.now_line && is_roll && !has_piano) {
      if (on_now_line() && !ctr.menu.mouseOnMenu() && !hoverType.contains(HOVER_DIALOG)) {
        ctr.setShaderValue("SH_OVERLAY", "hover", 1);
        hoverType.add(HOVER_NOW);
      }
      const bool blend_line = ctr.option.get(OPTION::NOW_LINE_USE_OVERLAY);
      if (blend_line) {
        // the row or column of pixels in the middle of the line
        if (falling) {
          const int row = view.to_window(now_x, 0).y;
          ctr.gfx.copy_row(ctr.now_row_under, rising ? row : row - 1);
        }
        else {
          ctr.gfx.copy_column(ctr.now_line_under, ceil(now_x - 0.5));
        }
      }
      ctr.setShaderTexture("SH_OVERLAY", "texture1", falling ? ctr.now_row_under : ctr.now_line_under);
      ctr.setShaderValue("SH_OVERLAY", "line_dir", falling ? vec2{1, 0} : vec2{0, 1});
      // texture1 covers the whole window, and starts at the bottom right
      const double breadth = falling ? ctr.getWidth() : ctr.getHeight();
      const vec2 span = {static_cast<float>(1 - view.get_top() / breadth),
                         static_cast<float>(1 - view.get_breadth() / breadth)};
      ctr.setShaderValue("SH_OVERLAY", "line_span", span);
      const float softness = 1.2 * view_scale;
      const float line_width = blend_line ? 2 * std::ceil(3 * softness) + 1 : 1;
      ctr.setShaderValue("SH_OVERLAY", "softness", softness);
      ctr.setShaderValue("SH_OVERLAY", "area_width", line_width);
      ctr.setShaderValue("SH_OVERLAY", "by_cell", static_cast<int>(settings.display_mode == DISPLAY_VORONOI));
      ctr.beginShaderMode("SH_OVERLAY");
      ctr.setShaderValue("SH_OVERLAY", "line_color", ctr.bgNow);
      view.begin();
      draw_shader_rect(now_x - (line_width - 1) / 2, view.get_top(), line_width,
                       view.get_breadth() - view.get_top());
      view.end();
      ctr.endShaderMode();
    }

    // drawn behind the notes, from emitters they added last frame
    if (ctr.option.get(OPTION::PARTICLE)) {
      const bool moving = ctr.is_playing() || ctr.getLiveState();
      // notes end at piano keys unless they rise from them
      const bool drifts = moving && is_roll && (!has_piano || rising || mirrored);
      const float drift = drifts ? find_zoom() * UNIT_TPS : 0;
      const vec2 scroll = rising     ? vec2{0, -drift}
                          : falling  ? vec2{0, drift}
                          : mirrored ? vec2{drift, 0}
                                     : vec2{-drift, 0};
      ctr.particle.update(moving, scroll,
                          settings.display_mode == DISPLAY_VORONOI ? ctr.get_cell_color() : ctr.bgColor);
      ctr.particle.render();
    }

    const bool shadow = ctr.option.get(OPTION::SHADOW) && settings.display_mode != DISPLAY_VORONOI;
    // voronoi dots smooth their own edges
    const bool smooth_edges =
        ctr.option.get(OPTION::SMOOTH_EDGES) && settings.display_mode != DISPLAY_VORONOI;
    ctr.note_layer.smooth = smooth_edges && ctr.note_layer.sample_id != 0;
    const bool use_fxaa = smooth_edges && !ctr.note_layer.smooth;
    const bool use_layer = shadow || smooth_edges || has_glow;
    if (use_layer) {
      ctr.pushTextureMode("FB_NOTES", &ctr.note_layer);
      clearBackground();
    }

    vector<pair<int, int>> note_ranges;
    switch (settings.display_mode) {
      case DISPLAY_BALL:
      case DISPLAY_LINE:
      case DISPLAY_LOOP:
      case DISPLAY_PULSE:
      case DISPLAY_STRINGS:
      case DISPLAY_ORBIT:
      case DISPLAY_TONNETZ:
      case DISPLAY_VORONOI:
        // these draw everything in one pass
        note_ranges = {{0, min(1, ctr.getNoteCount())}};
        break;
      default: {
        note_ranges = find_near_notes(1);
      }
    }

    // sides can fall inside a pixel, while the top and bottom stay sharp
    const auto draw_bar = [&](float x, float y, float w, float h, const colorRGB& col) {
      if (!ctr.note_layer.smooth) {
        drawRectangle(floor(x), y, ceil(w), h, col);
        return;
      }
      // casts are faster than round()
      const int top = y + 0.5f;
      const int bottom = y + h + 0.5f;
      drawRectangle(x, top, max(w, 1.0f), bottom - top, col);
    };

    const auto select_note = [&](int i) {
      if (i != -1) {
        clickTmp = i;
        clickOnTmp = scene.is_sounding(i);
        hoverType.add(HOVER_NOTE);
      }
    };
    const bool can_hover = on_view && getMousePosition().y >= ctr.topHeight &&
                           !hoverType.contains(HOVER_DIALOG) && !ctr.menu.mouseOnMenu();
    const time_axis axis = {frame_left, frame_zoom, now_x};
    const point view_mouse = can_hover ? roll_mouse : no_pointer;

    // note rendering
    view.begin();
    for (const auto& [first, last] : note_ranges) {
      for (int i = first; i < last; i++) {
        bool noteOn = false;

        const auto updateClickIndex = [&](int clickIndex = -1) {
          if (!hoverType.contains(HOVER_DIALOG) && !ctr.menu.mouseOnMenu()) {
            clickOnTmp = noteOn;
            noteOn = !noteOn;
            clickTmp = clickIndex == -1 ? i : clickIndex;
            hoverType.add(HOVER_NOTE);
          }
        };

        float cX = convertSSX(notes[i].x);
        float cY = view.find_row(notes[i].y);
        float cW = notes[i].duration * find_zoom() < 1 ? 1 : notes[i].duration * find_zoom();
        float cH = view.get_row_size();

        switch (settings.display_mode) {
          case DISPLAY_BAR:
          case DISPLAY_FFT: {
            ctr.gfx.set_light(scene.find_light(i));
            if (cX + cW < 0 || cX > view.get_length()) {
              break;
            }

            int colorID = scene.find_color(i);
            if (notes[i].isOn ||
                (ctr.timeOffset >= notes[i].x && ctr.timeOffset < notes[i].x + notes[i].duration)) {
              noteOn = true;
            }

            if (pointInBox(roll_mouse, (rect){int(cX), int(cY), int(cW), int(cH)}) &&
                !ctr.menu.mouseOnMenu()) {
              updateClickIndex();
            }

            const auto& cSet = noteOn ? scene.colors_on : scene.colors_off;
            const auto& cSetInv = !noteOn ? scene.colors_on : scene.colors_off;
            const auto& col = cSet[colorID];
            const auto& col_inv = cSetInv[colorID];

            if (scene.is_sounding(i)) {
              add_emitter(i, now_x, cY, 0, cH, col, col_inv);
            }

            draw_bar(cX, cY, cW, cH, col);
          } break;
          case DISPLAY_BALL:
            select_note(draw_balls(scene, view, axis, view_mouse));
            break;
          case DISPLAY_LINE:
            select_note(draw_lines(scene, view, axis, view_mouse));
            break;
          case DISPLAY_LOOP:
            select_note(draw_loops(scene, view, axis, view_mouse));
            break;
          case DISPLAY_PULSE:
            select_note(draw_pulses(scene, view, axis, view_mouse, pauseOffset));
            break;
          case DISPLAY_STRINGS:
            select_note(
                draw_strings(scene, view, axis, view_mouse, ctr.option.get(OPTION::STRING_RESONANCE)));
            break;
          case DISPLAY_ORBIT: {
            const rect area = {0, ctr.topHeight, ctr.getWidth(), view_bottom - ctr.topHeight};
            const int sides =
                ctr.option.get(OPTION::SET_ORBIT_SIDES) ? ctr.option.get(OPTION::ORBIT_SIDES) : 0;
            const double least_turn =
                ctr.option.get(OPTION::SET_ORBIT_TURN) ? ctr.option.get(OPTION::ORBIT_TURN) / 2.0 : 0;
            select_note(ctr.orbit.render(scene, area, can_hover ? getMousePosition() : no_pointer,
                                         {settings.now_line, settings.measure_number, sides, least_turn}));
          } break;
          case DISPLAY_TONNETZ: {
            const rect area = {0, ctr.topHeight, ctr.getWidth(), view_bottom - ctr.topHeight};
            select_note(ctr.tonnetz.render(scene, area, can_hover ? getMousePosition() : no_pointer,
                                           ctr.option.get(OPTION::TONNETZ_PATH), settings.measure_number));
          } break;
          case DISPLAY_VORONOI:
            // the dots, hovering and particles were all worked out with the cells, the dots just go over the
            // measure lines here
            ctr.voronoi.draw_dots();
            break;
        }
      }
    }
    view.end();
    ctr.gfx.set_light(0);

    // render the spectrum after notes
    if (settings.display_mode == DISPLAY_FFT) {
      const double frame_s = ctr.window.get_frame_time();
      ctr.fft.update(ctr.timeOffset, ctr.is_playing() || ctr.getLiveState(), frame_s);

      const rect area = {piano_width, ctr.topHeight, ctr.getWidth() - piano_width,
                         view_bottom - ctr.topHeight};
      const int hovered =
          draw_spectrum(ctr.fft, scene, area, can_hover ? getMousePosition() : no_pointer, clickTmp);
      if (hovered != -1) {
        clickOnTmp = true;
        clickTmp = hovered;
        hoverType.add(HOVER_NOTE);
      }
    }

    if (use_layer) {
      ctr.popTextureMode();
      ctr.gfx.resolve(ctr.note_layer);

      if (shadow) {
        ctr.beginShaderMode("SH_SHADOW");
        const double shadow_angle = -(ctr.option.get(OPTION::SHADOW_ANGLE) + 90) * M_PI / 180;
        const double shadow_distance = view_scale * ctr.option.get(OPTION::SHADOW_DISTANCE);
        const float shadow_off_x = -shadow_distance * cos(shadow_angle);
        const float shadow_off_y = shadow_distance * sin(shadow_angle);
        draw_target(ctr.note_layer, {shadow_off_x, shadow_off_y});
        ctr.endShaderMode();
      }

      ctr.glow.render(
          ctr.find_glow(settings.display_mode == DISPLAY_VORONOI ? ctr.get_cell_color() : ctr.bgColor));

      ctr.gfx.begin_premultiplied_blend();
      if (use_fxaa) {
        ctr.beginShaderMode("SH_FXAA");
      }
      draw_target(ctr.note_layer, {0, 0});
      if (use_fxaa) {
        ctr.endShaderMode();
      }
      ctr.gfx.end_blend();
    }

    if (!is_roll && ctr.option.get(OPTION::SHOW_PEDAL)) {
      const rect area = {0, ctr.topHeight, ctr.getWidth(), view_bottom - ctr.topHeight};
      draw_pedal_sign(area, find_pedal_depth(stream.pedal_depths, ctr.timeOffset));
    }
    if (has_piano) {
      const rect below = {0, view_bottom, ctr.getWidth(), piano_height};
      const rect beside = {0, ctr.topHeight, piano_width, view_bottom - ctr.topHeight};
      draw_piano(scene, falling ? below : beside, !falling);
    }
    if (has_overview) {
      const bool on_overview = pointInBox(getMousePosition(), overview_area) && !ctr.menu.mouseOnMenu() &&
                               !hoverType.contains(HOVER_DIALOG);
      if (on_overview) {
        hoverType.add(HOVER_OVERVIEW);
      }
      ctr.overview.render(scene, overview_area, on_overview || overview_move ? ctr.getMouseX() : -1);
    }

    // menu bar rendering
    drawRectangle(0, 0, ctr.getWidth(), ctr.menuHeight, ctr.bgMenu);

    // sheet music layout
    if (ctr.renderSheet) {
      // bg
      if (pointInBox(getMousePosition(), {0, ctr.menuHeight, ctr.getWidth(), ctr.barHeight}) &&
          !hoverType.contains(HOVER_DIALOG)) {
        hoverType.add(HOVER_SHEET);
      }

      stream.sheetData.drawSheet();
    }

    // option actions

    songTimePosition.x = piano_width + 6;
    string songTimeContent = "";

    switch (settings.song_time_type) {
      case SONGTIME_RELATIVE:
        songTimeContent = getSongPercent(ctr.timeOffset);
        break;
      case SONGTIME_ABSOLUTE:
        songTimeContent = getSongTime(ctr.timeOffset);
        break;
      case SONGTIME_NONE:
        break;
      default:
        logW(LL_WARN, "invalid song time option:", settings.song_time_type);
        break;
    }

    if (settings.display_mode == DISPLAY_VORONOI) {
      ctr.setShaderTexture("SH_CONTRAST", "texture1", ctr.cells_under);
      ctr.setShaderValue("SH_CONTRAST", "under_shift", vec2{0, 0});
      ctr.beginShaderMode("SH_CONTRAST");
    }
    drawTextEx(songTimeContent, songTimePosition, ctr.bgColor2);
    tl_offset = measureTextEx(songTimeContent).x;

    // draw key signature label
    if (settings.show_key) {
      if (settings.song_time_type != SONGTIME_NONE) {
        tl_offset += tl_spacing;
      }
      string ksl = ctr.getKeySigLabel(ctr.timeOffset);
      int cKSOffset = songTimePosition.x + tl_offset;

      drawNoteLabel(ksl, cKSOffset, songTimePosition.y, 14, 74, ctr.bgColor2);

      tl_offset += measureTextEx(ctr.getKeySigLabel(ctr.timeOffset)).x;
    }

    if (settings.show_tempo && !ctr.getLiveState()) {
      tl_offset += tl_spacing;
      if (settings.song_time_type != SONGTIME_NONE || settings.show_key) {
        tl_offset += tl_spacing;
      }
      drawTextEx(ctr.getTempoLabel(ctr.timeOffset), piano_width + tl_offset, songTimePosition.y,
                 ctr.bgColor2);
    }
    if (settings.display_mode == DISPLAY_VORONOI) {
      ctr.endShaderMode();
    }

    if (!ctr.buffer.empty() && !ctr.video.is_recording()) {
      string keyBuffer = ctr.buffer.read();
      vec2 bufText = measureTextEx(keyBuffer);
      float bufX = min(100.0f, bufText.x);
      ctr.gfx.begin_scissor(ctr.getWidth() - bufX - 4, ctr.getHeight() - bufText.y - 4, bufX + 4,
                            bufText.y + 4);
      drawRectangle(ctr.getWidth() - bufX - 4, ctr.getHeight() - bufText.y - 4, bufX + 4, bufText.y + 4,
                    ctr.bgOpt);
      drawTextEx(keyBuffer, ctr.getWidth() - bufText.x - 2, ctr.getHeight() - bufText.y - 2, ctr.bgSheet);
      ctr.gfx.end_scissor();
    }

    // fullscreen button
    const rect fullscreen_box = {ctr.getWidth() - ctr.menuHeight, 0, ctr.menuHeight, ctr.menuHeight};
    const bool fullscreen_shown = !ctr.video.is_recording();
    const bool on_fullscreen = fullscreen_shown && pointInBox(getMousePosition(), fullscreen_box) &&
                               !ctr.menu.mouseOnMenu();
    if (fullscreen_shown) {
      draw_fullscreen_icon(fullscreen_box, ctr.window.is_fullscreen(), on_fullscreen);
    }

    double rtOffset = ctr.getWidth() - 4 - (fullscreen_shown ? ctr.menuHeight : 0);

    const bool fps_shown = settings.show_fps && !ctr.video.is_recording();
    if (fps_shown) {
      if (ctr.window.get_time() - (int)ctr.window.get_time() < ctr.window.get_frame_time()) {
        FPSText = to_string(ctr.window.get_fps());
      }
      rtOffset -= measureTextEx(FPSText).x;
      drawTextEx(FPSText, rtOffset, 4, ctr.bgDark);
    }

    if (is_roll) {
      const string zoomText = to_string(shown_zoom()) + (fps_shown ? " |" : "");
      rtOffset -= 1 + measureTextEx(zoomText).x;
      drawTextEx(zoomText, rtOffset, 4, ctr.bgDark);
    }

    if (!ctr.getLiveState() && ctr.getFilePath() != "") {
      const string fileText = ctr.getFilePath() + (is_roll || fps_shown ? " |" : "");
      rtOffset -= 1 + measureTextEx(fileText).x;
      drawTextEx(fileText, rtOffset, 4, ctr.bgDark);
    }

    displayMenu.set_selected(settings.display_mode);
    orientationMenu.set_selected(settings.orientation);
    songMenu.set_selected(settings.song_time_type);
    schemeMenu.set_selected(settings.color_mode);
    if (paletteMenu.render) {
      paletteMenu.set_selected(ctr.find_palette());
    }

    // items without an effect on what is shown can't be changed
    viewMenu.set_enabled(VIEW_MENU_ORIENTATION, is_roll);
    viewMenu.set_enabled(VIEW_MENU_PIANO, is_roll);
    viewMenu.set_enabled(VIEW_MENU_MEASURE_LINE, is_roll);
    viewMenu.set_enabled(VIEW_MENU_NOW_LINE, is_roll ? !has_piano : settings.display_mode == DISPLAY_ORBIT);
    viewMenu.set_enabled(VIEW_MENU_TEMPO, !ctr.getLiveState());
    viewMenu.set_enabled(VIEW_MENU_OVERVIEW, !ctr.getLiveState());
    viewMenu.set_enabled(VIEW_MENU_BACKGROUND, ctr.image.exists());
    paletteMenu.set_enabled(PALETTE_MENU_FROM_BACKGROUND, ctr.image.exists());
    ctr.menu.render();
    if (!ctr.video.is_recording()) {
      ctr.dialog.render(scene);
      ctr.warning.render();  // warning about windows stability

      if (ctr.window.is_drag_over()) {
        ctr.dialog.render_drop();
      }
    }

    ctr.endFrame();

    if (ctr.video.is_recording() && isKeyPressed(SDL_SCANCODE_ESCAPE)) {
      ctr.run = false;
      pauseOffset = ctr.timeOffset;
    }

    // key actions
    action = ctr.process(action);

    if (ctr.is_playing() && !any_of(action, ACTION::NAV_PREV_MEASURE, ACTION::NAV_NEXT_MEASURE)) {
      double time_interval = ctr.window.get_frame_time();
      if (ctr.timeOffset + time_interval * UNIT_TPS < ctr.getLastTime()) {
        ctr.timeOffset += time_interval * UNIT_TPS;
      }
      else {
        ctr.timeOffset = ctr.getLastTime();
        ctr.run = false;
        pauseOffset = ctr.timeOffset;
      }
    }

    if (colorMove) {
      if (colorSquare) {
        colorSelect.setSquare();
      }
      if (colorCircle) {
        colorSelect.setAngle();
      }
      const int set_idx = scene.find_color(clickNote);
      switch (selectType) {
        case SELECT_NOTE:
          ctr.findColorSet(settings.color_mode, clickOn)[set_idx] = colorSelect.getColor();
          break;
        case SELECT_BG:
          ctr.bgColor = colorSelect.getColor();
          ctr.bg_picked = true;
          ctr.optimizeBGColor();
          break;
        case SELECT_LINE:
          ctr.bgNow = colorSelect.getColor();
          break;
        case SELECT_MEASURE:
          ctr.bgMeasure = colorSelect.getColor();
          break;
        case SELECT_SHEET:
          ctr.bgSheet = colorSelect.getColor();
          break;
        case SELECT_SHEET_NOTE:
          ctr.bgSheetNote = colorSelect.getColor();
          break;
        case SELECT_IMAGE:
        case SELECT_NONE:
          break;
        default:
          selectType = SELECT_NONE;
          break;
      }
      // a typed color is set once, a dragged one until the button is let go
      colorMove = colorSquare || colorCircle;
    }

    // a long stall doesn't make for a long step
    const double held_time = min(ctr.window.get_frame_time(), 0.1);
    const double step = nav_speed * held_time;
    const bool faster = isKeyDown(SDL_SCANCODE_LSHIFT, SDL_SCANCODE_RSHIFT);
    const double fast_step = nav_speed_fast * held_time * (faster ? 5 : 1);

    switch (action) {
      case ACTION::OPEN:
        ctr.open_file.dialog();
        ctr.menu.hide();
        break;
      case ACTION::OPEN_IMAGE:
        ctr.open_image.dialog();
        ctr.menu.hide();
        break;
      case ACTION::CLOSE:
        clearFile = true;
        break;
      case ACTION::CLOSE_IMAGE:
        ctr.image.unloadData();
        break;
      case ACTION::SAVE:
        if (ctr.getFileType() == FILE_MKI) {
          ctr.save(ctr.getFileFullPath(), settings);
          break;
        }
        [[fallthrough]];
      case ACTION::SAVE_AS:
        if (ctr.getFileType() != FILE_NONE) {
          save_source = ctr.getFileFullPath();
          ctr.save_file.dialog();
        }
        break;
      case ACTION::EXPORT_VIDEO:
        if (!ctr.getLiveState() && ctr.getFileType() != FILE_NONE && !ctr.video.is_active()) {
          ctr.save_video.dialog(std::filesystem::path(ctr.getFilePath()).stem().string() + ".mp4");
        }
        break;
      case ACTION::RELOAD:
        if (ctr.getFileType() != FILE_NONE) {
          ctr.open_file.setPending(ctr.getFileFullPath());
        }
        break;
      case ACTION::EXIT:
        ctr.setCloseFlag();
        break;
      case ACTION::SHEET:
        editMenu.swapLabel("EDIT_MENU_DISABLE_SHEET_MUSIC", "EDIT_MENU_ENABLE_SHEET_MUSIC",
                           EDIT_MENU_SHEET_MUSIC);
        ctr.renderSheet = !ctr.renderSheet;
        ctr.update_bars();
        break;
      case ACTION::FULLSCREEN:
        ctr.window.set_fullscreen(!ctr.window.is_fullscreen());
        break;
      case ACTION::PREFERENCES:
        ctr.dialog.show_mode(settings.display_mode);
        ctr.dialog.clear_invert_status(DIALOG::PREFERENCES);
        // earlier digits would mix with keys meant for the dialog
        ctr.buffer.clear();
        break;
      case ACTION::INFO:
        ctr.dialog.clear_invert_status(DIALOG::INFO);
        break;
      case ACTION::FILE_INFO:
        ctr.dialog.clear_invert_status(DIALOG::FILE);
        ctr.buffer.clear();
        break;
      case ACTION::LIVEPLAY:
        if (midiMenu.isContentLabel("MIDI_MENU_ENABLE_LIVE_PLAY", MIDI_MENU_LIVE_PLAY)) {
          settings.note_zoom *= view_settings::live_zoom;
          settings.voronoi_zoom *= view_settings::live_zoom;
        }
        else if (midiMenu.isContentLabel("MIDI_MENU_DISABLE_LIVE_PLAY", MIDI_MENU_LIVE_PLAY)) {
          settings.note_zoom /= view_settings::live_zoom;
          settings.voronoi_zoom /= view_settings::live_zoom;
        }
        midiMenu.swapLabel("MIDI_MENU_ENABLE_LIVE_PLAY", "MIDI_MENU_DISABLE_LIVE_PLAY", MIDI_MENU_LIVE_PLAY);
        ctr.toggleLivePlay();
        reset_click();
        if (!ctr.getLiveState()) {
          ctr.timeOffset = 0;
        }
        break;
      case ACTION::CHANGE_MODE:
        // from 1 to 9, then 0
        for (unsigned int mode = 0; mode < min(static_cast<unsigned int>(DISPLAY_NONE), 10u); ++mode) {
          if (isKeyDown(SDL_SCANCODE_1 + mode)) {
            settings.display_mode = DISPLAY_BAR + mode;
          }
          else if (ctr.pendingActionValue != -1) {
            settings.display_mode = DISPLAY_BAR + ctr.pendingActionValue;
          }
        }
        break;
      case ACTION::FLIP_DIRECTION:
        if (is_roll) {
          settings.orientation = falling ? ORIENT_HORIZONTAL : ORIENT_FALLING;
        }
        break;
      case ACTION::SET_COLOR: {
        if (colorSelect.render) {
          colorMove = true;
          colorSelect.setColor(ctr.pendingColorValue);
        }
      } break;
      case ACTION::FIT_IMAGE_WIDTH:
        ctr.image.fitWidth();
        break;
      case ACTION::FIT_IMAGE_HEIGHT:
        ctr.image.fitHeight();
        break;
      case ACTION::RESIZE_WINDOW_WIDTH:
        ctr.setWidth(ctr.pendingActionValue);
        break;
      case ACTION::RESIZE_WINDOW_HEIGHT:
        ctr.setHeight(ctr.pendingActionValue);
        break;
      case ACTION::NAV_ZOOM_IMAGE:
        if (ctr.image.exists() && settings.show_image) {
          // defaults to ±1, adjusted depending on default image scale value
          float scaleModifier = 0.02f;
          if (isKeyDown(SDL_SCANCODE_LSHIFT, SDL_SCANCODE_RSHIFT)) {
            scaleModifier = 0.002f;
          }
          ctr.image.changeScale(scaleModifier * ctr.window.get_wheel());
        }
        break;
      case ACTION::NAV_ZOOM_WHEEL: {
        if (!is_roll) {
          break;
        }
        const bool fine = isKeyDown(SDL_SCANCODE_LALT, SDL_SCANCODE_RALT);
        const float wheel = ctr.window.get_wheel();
        // same limits as with the keys
        if (wheel > 0 ? shown_zoom() < max_shown_zoom : shown_zoom() > min_shown_zoom) {
          find_zoom() *= pow(find_notch(fine), wheel);
        }
        break;
      }
      case ACTION::NAV_ZOOM_IN:
        if (is_roll && shown_zoom() > min_shown_zoom) {
          find_zoom() /= find_notch(ctr.pendingActionValue);
        }
        break;
      case ACTION::NAV_ZOOM_OUT:
        if (is_roll && shown_zoom() < max_shown_zoom) {
          find_zoom() *= find_notch(ctr.pendingActionValue);
        }
        break;
      case ACTION::NAV_SET_ZOOM:
        if (is_roll) {
          find_zoom() = std::clamp(ctr.pending_zoom, min_shown_zoom, max_shown_zoom) / shown_zoom_scale;
        }
        break;
      case ACTION::NAV_HOME:
        ctr.timeOffset = 0;
        break;
      case ACTION::NAV_SET_MEASURE:
        if (ctr.pendingActionValue <= ctr.getMeasureCount() && ctr.getMeasureCount() > 0) {
          if (!ctr.getLiveState()) {
            // land on the barline itself, as rounding to a pixel could fall into the measure before or below
            // zero
            ctr.timeOffset = stream.measureMap[max(1, ctr.pendingActionValue) - 1].getLocation();
          }
          break;
        }
        [[fallthrough]];
      case ACTION::NAV_END:
        ctr.timeOffset = ctr.getLastTime();
        pauseOffset = ctr.timeOffset;
        break;
      case ACTION::NAV_PREV:
        if (ctr.timeOffset > step) {
          ctr.timeOffset -= step;
        }
        else if (ctr.timeOffset > 0) {
          ctr.timeOffset = 0;
        }
        break;
      case ACTION::NAV_PREV_FAST:
        if (ctr.timeOffset > fast_step) {
          ctr.timeOffset -= fast_step;
        }
        else if (ctr.timeOffset > 0) {
          ctr.timeOffset = 0;
        }
        break;
      case ACTION::NAV_PREV_MEASURE:
        if (!ctr.getLiveState()) {
          // on a barline, the measure before it is the current one
          int foundMeasure = ctr.findCurrentMeasure(ctr.timeOffset - 0.005 * UNIT_TPS);
          // and shortly after it too in playback, which runs on between two steps
          constexpr double near_barline = UNIT_TPS;
          if (ctr.is_playing() && foundMeasure > 0 &&
              ctr.timeOffset - stream.measureMap[foundMeasure - 1].getLocation() < near_barline) {
            --foundMeasure;
          }
          foundMeasure -= ctr.pendingActionValue <= 0 ? 1 : ctr.pendingActionValue;
          if (foundMeasure > 0) {
            // just before the barline, so the earlier measure is the current one
            ctr.timeOffset = stream.measureMap[foundMeasure].getLocation() - 0.002 * UNIT_TPS;
          }
          else {
            ctr.timeOffset = 0;
          }
        }
        break;
      case ACTION::NAV_NEXT:
        if (ctr.timeOffset + step < ctr.getLastTime()) {
          ctr.timeOffset += step;
        }
        else {
          ctr.timeOffset = ctr.getLastTime();
        }
        break;
      case ACTION::NAV_NEXT_FAST:
        if (ctr.timeOffset + fast_step < ctr.getLastTime()) {
          ctr.timeOffset += fast_step;
        }
        else if (ctr.timeOffset < ctr.getLastTime()) {
          ctr.timeOffset = ctr.getLastTime();
        }
        break;
      case ACTION::NAV_NEXT_MEASURE:
        if (!ctr.getLiveState()) {
          const int count = min(max(1, ctr.pendingActionValue), ctr.getMeasureCount());
          const int next_measure = max(1, ctr.findCurrentMeasure(ctr.timeOffset)) + count - 1;
          if (next_measure < ctr.getMeasureCount()) {
            ctr.timeOffset = stream.measureMap[next_measure].getLocation();
          }
          else {
            ctr.timeOffset = ctr.getLastTime();
          }
        }
        break;
      case ACTION::NAV_SPACE:
        if (ctr.getLastTime() > 0 && !ctr.is_dialog_open()) {
          // at the end, playback starts over
          if (ctr.timeOffset >= ctr.getLastTime()) {
            ctr.timeOffset = 0;
          }
          ctr.run = !ctr.run;
          pauseOffset = ctr.timeOffset;
        }
        break;
      default:
        break;
    }
    action = ACTION::NONE;

    // mouse button handling, where a menu item picked with a key counts as clicked
    const bool picked = ctr.menu.apply_pick();
    if (picked || (ctr.window.is_button_pressed(SDL_BUTTON_LEFT) && !ctr.menu.on_disabled())) {
      if (on_fullscreen && !picked) {
        action = ACTION::FULLSCREEN;
      }
      switch (fileMenu.getActiveElement()) {
        case MENU_INACTIVE:
          fileMenu.render = false;
          break;
        case FILE_MENU_FILE:
          fileMenu.render = !fileMenu.render;
          break;
        default:
          if (!fileMenu.render) {
            break;
          }
          switch (fileMenu.getActiveElement()) {
            case FILE_MENU_OPEN_FILE:
              action = ACTION::OPEN;
              break;
            case FILE_MENU_OPEN_IMAGE:
              action = ACTION::OPEN_IMAGE;
              break;
            case FILE_MENU_SAVE:
              action = ACTION::SAVE;
              break;
            case FILE_MENU_SAVE_AS:
              action = ACTION::SAVE_AS;
              break;
            case FILE_MENU_EXPORT_VIDEO:
              action = ACTION::EXPORT_VIDEO;
              break;
            case FILE_MENU_CLOSE_FILE:
              action = ACTION::CLOSE;
              break;
            case FILE_MENU_CLOSE_IMAGE:
              action = ACTION::CLOSE_IMAGE;
              break;
            case FILE_MENU_RELOAD:
              action = ACTION::RELOAD;
              break;
            case FILE_MENU_EXIT:
              action = ACTION::EXIT;
              break;
          }
          break;
      }
      switch (editMenu.getActiveElement()) {
        case MENU_INACTIVE:
          editMenu.render = false;
          break;
        case EDIT_MENU_EDIT:
          editMenu.render = !editMenu.render;
          break;
        default:
          if (!editMenu.render) {
            break;
          }
          switch (editMenu.getActiveElement()) {
            case EDIT_MENU_SHEET_MUSIC:
              action = ACTION::SHEET;
              break;
            case EDIT_MENU_PREFERENCES:
              action = ACTION::PREFERENCES;
              break;
          }
          break;
      }
      switch (displayMenu.getActiveElement()) {
        case MENU_INACTIVE:
          if (!displayMenu.parentOpen() || displayMenu.parent->isActive()) {
            displayMenu.render = false;
          }
          break;
        default:
          if (!displayMenu.render) {
            break;
          }
          switch (displayMenu.getActiveElement()) {
            case DISPLAY_MENU_DEFAULT:
              settings.display_mode = DISPLAY_BAR;
              break;
            case DISPLAY_MENU_BALL:
              settings.display_mode = DISPLAY_BALL;
              break;
            case DISPLAY_MENU_FFT:
              settings.display_mode = DISPLAY_FFT;
              break;
            case DISPLAY_MENU_LINE:
              settings.display_mode = DISPLAY_LINE;
              break;
            case DISPLAY_MENU_LOOP:
              settings.display_mode = DISPLAY_LOOP;
              break;
            case DISPLAY_MENU_PULSE:
              settings.display_mode = DISPLAY_PULSE;
              break;
            case DISPLAY_MENU_STRINGS:
              settings.display_mode = DISPLAY_STRINGS;
              break;
            case DISPLAY_MENU_ORBIT:
              settings.display_mode = DISPLAY_ORBIT;
              break;
            case DISPLAY_MENU_TONNETZ:
              settings.display_mode = DISPLAY_TONNETZ;
              break;
            case DISPLAY_MENU_VORONOI:
              settings.display_mode = DISPLAY_VORONOI;
              break;
          }
          break;
      }
      switch (orientationMenu.getActiveElement()) {
        case MENU_INACTIVE:
          if (!orientationMenu.parentOpen() || orientationMenu.parent->isActive()) {
            orientationMenu.render = false;
          }
          break;
        default:
          if (!orientationMenu.render) {
            break;
          }
          switch (orientationMenu.getActiveElement()) {
            case ORIENTATION_MENU_HORIZONTAL:
              settings.orientation = ORIENT_HORIZONTAL;
              break;
            case ORIENTATION_MENU_FALLING:
              settings.orientation = ORIENT_FALLING;
              break;
          }
          break;
      }
      switch (songMenu.getActiveElement()) {
        case MENU_INACTIVE:
          if (!songMenu.parentOpen() || songMenu.parent->isActive()) {
            songMenu.render = false;
          }
          break;
        default:
          if (!songMenu.render) {
            break;
          }
          switch (songMenu.getActiveElement()) {
            case SONG_MENU_RELATIVE:
              settings.song_time_type = SONGTIME_RELATIVE;
              viewMenu.setContentLabel("VIEW_MENU_HIDE_SONG_TIME", VIEW_MENU_SONG_TIME);
              break;
            case SONG_MENU_ABSOLUTE:
              settings.song_time_type = SONGTIME_ABSOLUTE;
              viewMenu.setContentLabel("VIEW_MENU_HIDE_SONG_TIME", VIEW_MENU_SONG_TIME);
              break;
          }
          break;
      }
      switch (viewMenu.getActiveElement()) {
        case MENU_INACTIVE:
          if (!viewMenu.childOpen()) {
            viewMenu.render = false;
          }
          break;
        case VIEW_MENU_VIEW:
          viewMenu.render = !viewMenu.render;
          break;
        default:
          if (!viewMenu.render) {
            break;
          }
          switch (viewMenu.getActiveElement()) {
            case VIEW_MENU_DISPLAY_MODE:
              if (viewMenu.childOpen() && displayMenu.render == false) {
                viewMenu.hideChildMenu();
                displayMenu.render = true;
              }
              else {
                displayMenu.render = !displayMenu.render;
              }
              break;
            case VIEW_MENU_ORIENTATION:
              if (viewMenu.childOpen() && orientationMenu.render == false) {
                viewMenu.hideChildMenu();
                orientationMenu.render = true;
              }
              else {
                orientationMenu.render = !orientationMenu.render;
              }
              break;
            case VIEW_MENU_SONG_TIME:
              if (viewMenu.childOpen() && songMenu.render == false) {
                viewMenu.hideChildMenu();
                songMenu.render = true;
              }
              else {
                if (viewMenu.isContentLabel("VIEW_MENU_HIDE_SONG_TIME", VIEW_MENU_SONG_TIME)) {
                  viewMenu.setContentLabel("VIEW_MENU_SHOW_SONG_TIME", VIEW_MENU_SONG_TIME);
                  settings.song_time_type = SONGTIME_NONE;
                }
                else {
                  songMenu.render = !songMenu.render;
                }
              }
              break;
            case VIEW_MENU_KEY_SIGNATURE:
              viewMenu.swapLabel("VIEW_MENU_SHOW_KEY_SIGNATURE", "VIEW_MENU_HIDE_KEY_SIGNATURE",
                                 VIEW_MENU_KEY_SIGNATURE);
              settings.show_key = !settings.show_key;
              break;
            case VIEW_MENU_TEMPO:
              viewMenu.swapLabel("VIEW_MENU_SHOW_TEMPO", "VIEW_MENU_HIDE_TEMPO", VIEW_MENU_TEMPO);
              settings.show_tempo = !settings.show_tempo;
              break;
            case VIEW_MENU_NOW_LINE:
              viewMenu.swapLabel("VIEW_MENU_SHOW_NOW_LINE", "VIEW_MENU_HIDE_NOW_LINE", VIEW_MENU_NOW_LINE);
              settings.now_line = !settings.now_line;
              break;
            case VIEW_MENU_MEASURE_LINE:
              viewMenu.swapLabel("VIEW_MENU_SHOW_MEASURE_LINE", "VIEW_MENU_HIDE_MEASURE_LINE",
                                 VIEW_MENU_MEASURE_LINE);
              settings.measure_line = !settings.measure_line;
              break;
            case VIEW_MENU_MEASURE_NUMBER:
              viewMenu.swapLabel("VIEW_MENU_SHOW_MEASURE_NUMBER", "VIEW_MENU_HIDE_MEASURE_NUMBER",
                                 VIEW_MENU_MEASURE_NUMBER);
              settings.measure_number = !settings.measure_number;
              break;
            case VIEW_MENU_BACKGROUND:
              viewMenu.swapLabel("VIEW_MENU_SHOW_BACKGROUND", "VIEW_MENU_HIDE_BACKGROUND",
                                 VIEW_MENU_BACKGROUND);
              settings.show_image = !settings.show_image;
              break;
            case VIEW_MENU_OVERVIEW:
              viewMenu.swapLabel("VIEW_MENU_SHOW_OVERVIEW", "VIEW_MENU_HIDE_OVERVIEW", VIEW_MENU_OVERVIEW);
              settings.show_overview = !settings.show_overview;
              break;
            case VIEW_MENU_PIANO:
              viewMenu.swapLabel("VIEW_MENU_SHOW_PIANO", "VIEW_MENU_HIDE_PIANO", VIEW_MENU_PIANO);
              settings.show_piano = !settings.show_piano;
              break;
            case VIEW_MENU_FPS:
              viewMenu.swapLabel("VIEW_MENU_SHOW_FPS", "VIEW_MENU_HIDE_FPS", VIEW_MENU_FPS);
              settings.show_fps = !settings.show_fps;
              FPSText = to_string(ctr.window.get_fps());
              break;
          }
          break;
      }
      switch (inputMenu.getActiveElement()) {
        case MENU_INACTIVE:
          if (!inputMenu.parentOpen() || inputMenu.parent->isActive()) {
            inputMenu.render = false;
          }
          break;
        default:
          if (!inputMenu.render) {
            break;
          }
          ctr.input.openPort(inputMenu.getActiveElement());
          inputMenu.set_selected(ctr.input.find_port());
          break;
      }
      switch (outputMenu.getActiveElement()) {
        case MENU_INACTIVE:
          if (!outputMenu.parentOpen() || outputMenu.parent->isActive()) {
            outputMenu.render = false;
          }
          break;
        default:
          if (!outputMenu.render) {
            break;
          }
          ctr.output.openPort(outputMenu.getActiveElement());
          outputMenu.set_selected(ctr.output.find_port());
          break;
      }
      switch (midiMenu.getActiveElement()) {
        case MENU_INACTIVE:
          if (!midiMenu.childOpen()) {
            midiMenu.render = false;
          }
          break;
        case MIDI_MENU_MIDI:
          midiMenu.render = !midiMenu.render;
          break;
        default:
          if (!midiMenu.render) {
            break;
          }
          switch (midiMenu.getActiveElement()) {
            case MIDI_MENU_INPUT:
              inputMenu.update(ctr.input.getPorts());
              inputMenu.set_selected(ctr.input.find_port());
              if (midiMenu.childOpen() && !inputMenu.render) {
                midiMenu.hideChildMenu();
                inputMenu.render = true;
              }
              else {
                inputMenu.render = !inputMenu.render;
              }
              break;
            case MIDI_MENU_OUTPUT:
              outputMenu.update(ctr.output.getPorts());
              outputMenu.set_selected(ctr.output.find_port());
              if (midiMenu.childOpen() && !outputMenu.render) {
                midiMenu.hideChildMenu();
                outputMenu.render = true;
              }
              else {
                outputMenu.render = !outputMenu.render;
              }
              break;
            case MIDI_MENU_LIVE_PLAY:
              action = ACTION::LIVEPLAY;
              break;
          }
          break;
      }
      switch (schemeMenu.getActiveElement()) {
        case MENU_INACTIVE:
          if (!schemeMenu.parentOpen() || schemeMenu.parent->isActive()) {
            schemeMenu.render = false;
          }
          break;
        default:
          if (!schemeMenu.render) {
            break;
          }
          switch (schemeMenu.getActiveElement()) {
            case SCHEME_MENU_PART:
              settings.color_mode = COLOR_PART;
              break;
            case SCHEME_MENU_VELOCITY:
              settings.color_mode = COLOR_VELOCITY;
              break;
            case SCHEME_MENU_TONIC:
              settings.color_mode = COLOR_TONIC;
              break;
          }
          break;
      }
      switch (paletteMenu.getActiveElement()) {
        case MENU_INACTIVE:
          if (!paletteMenu.parentOpen() || paletteMenu.parent->isActive()) {
            paletteMenu.render = false;
          }
          break;
        default:
          if (!paletteMenu.render) {
            break;
          }
          switch (paletteMenu.getActiveElement()) {
            case PALETTE_MENU_DEFAULT:
              ctr.reset_colors();
              ctr.undo_image_darken();
              break;
            case PALETTE_MENU_FROM_BACKGROUND:
              if (ctr.image.exists()) {
                ctr.color_from_image(settings);
              }
              else {
                logW(LL_WARN, "attempt to get color scheme from nonexistent image");
              }
              break;
          }
          break;
      }
      switch (colorMenu.getActiveElement()) {
        case MENU_INACTIVE:
          if (!colorMenu.childOpen()) {
            colorMenu.render = false;
          }
          break;
        case COLOR_MENU_COLOR:
          colorMenu.render = !colorMenu.render;
          break;
        default:
          if (!colorMenu.render) {
            break;
          }
          switch (colorMenu.getActiveElement()) {
            case COLOR_MENU_COLOR_BY:
              if (colorMenu.childOpen() && schemeMenu.render == false) {
                colorMenu.hideChildMenu();
                schemeMenu.render = true;
              }
              else {
                schemeMenu.render = !schemeMenu.render;
              }
              break;
            case COLOR_MENU_COLOR_SCHEME:
              if (colorMenu.childOpen() && paletteMenu.render == false) {
                colorMenu.hideChildMenu();
                paletteMenu.render = true;
              }
              else {
                paletteMenu.render = !paletteMenu.render;
              }
              break;
            case COLOR_MENU_SWAP_COLORS:
              swap(ctr.findColorSet(settings.color_mode, true), ctr.findColorSet(settings.color_mode, false));
              break;
            case COLOR_MENU_CYCLE_COLORS:
              cycleColorScheme(ctr.findColorSet(settings.color_mode, true),
                               ctr.findColorSet(settings.color_mode, false));
              break;
            case COLOR_MENU_INVERT_COLOR_SCHEME:
              invertColorScheme(ctr.bgColor, ctr.bgNow, ctr.findColorSet(settings.color_mode, true),
                                ctr.findColorSet(settings.color_mode, false));
              ctr.optimizeBGColor();
              break;
          }
          break;
      }
      switch (infoMenu.getActiveElement()) {
        case MENU_INACTIVE:
          if (!infoMenu.childOpen()) {
            infoMenu.render = false;
          }
          break;
        case INFO_MENU_INFO:
          infoMenu.render = !infoMenu.render;
          break;
        default:
          if (!infoMenu.render) {
            break;
          }
          switch (infoMenu.getActiveElement()) {
            case INFO_MENU_PROGRAM_INFO:
              action = ACTION::INFO;
              break;
            case INFO_MENU_FILE_INFO:
              action = ACTION::FILE_INFO;
              break;
            case INFO_MENU_HELP:
              infoMenu.render = false;
              SDL_OpenURL(SITE_LINK);
              break;
          }
          break;
      }
      switch (colorSelect.getActiveElement()) {
        case MENU_INACTIVE:
          if (!colorSelect.parentOpen() || colorSelect.parent->isActive()) {
            colorSelect.render = false;
          }
          break;
        default:
          if (!colorSelect.render) {
            break;
          }
          switch (colorSelect.getActiveElement()) {
            case 0:
              colorMove = true;
              if (pointInBox(getMousePosition(), colorSelect.getSquare()) || colorSelect.clickCircle(1)) {
                colorSquare = true;
              }
              else if (colorSelect.clickCircle(0)) {
                colorCircle = true;
              }
              break;
          }
          break;
      }
      switch (rightMenu.getActiveElement()) {
        case MENU_INACTIVE:
          if (!rightMenu.childOpen()) {
            rightMenu.render = false;
          }
          break;
        default:
          if (!rightMenu.render) {
            break;
          }
          if (selectType == SELECT_IMAGE) {
            // stays open for the items that can be combined or repeated
            switch (rightMenu.getActiveElement()) {
              case IMAGE_MENU_FILL:
                ctr.image.fit_window(true);
                break;
              case IMAGE_MENU_FIT:
                ctr.image.fit_window(false);
                break;
              case IMAGE_MENU_FIT_WIDTH:
                action = ACTION::FIT_IMAGE_WIDTH;
                break;
              case IMAGE_MENU_FIT_HEIGHT:
                action = ACTION::FIT_IMAGE_HEIGHT;
                break;
              case IMAGE_MENU_OWN_SIZE:
                ctr.image.show_own_size();
                break;
              case IMAGE_MENU_CENTER:
                ctr.image.align(IMAGE_ALIGN::CENTER);
                break;
              case IMAGE_MENU_TOP:
                ctr.image.align(IMAGE_ALIGN::TOP);
                break;
              case IMAGE_MENU_BOTTOM:
                ctr.image.align(IMAGE_ALIGN::BOTTOM);
                break;
              case IMAGE_MENU_LEFT:
                ctr.image.align(IMAGE_ALIGN::LEFT);
                break;
              case IMAGE_MENU_RIGHT:
                ctr.image.align(IMAGE_ALIGN::RIGHT);
                break;
              case IMAGE_MENU_COLORS:
                ctr.color_from_image(settings);
                break;
              case IMAGE_MENU_REPLACE:
                action = ACTION::OPEN_IMAGE;
                rightMenu.render = false;
                break;
              case IMAGE_MENU_HIDE:
                settings.show_image = false;
                rightMenu.render = false;
                break;
              case IMAGE_MENU_REMOVE:
                ctr.image.unloadData();
                rightMenu.render = false;
                break;
            }
            break;
          }
          switch (rightMenu.getActiveElement()) {
            case 0:
              if (rightMenu.getSize() == 1) {
                if (rightMenu.childOpen() && colorSelect.render == false) {
                  rightMenu.hideChildMenu();
                }
                else {
                  colorSelect.render = !colorSelect.render;
                }
              }
              break;
            case 1:
              if (rightMenu.getSize() == 3) {
                if (rightMenu.childOpen() && colorSelect.render == false) {
                  rightMenu.hideChildMenu();
                }
                else {
                  colorSelect.render = !colorSelect.render;
                }
              }
              break;
            case 2:
              // the clicked note takes the first color
              if (clickNote != -1) {
                settings.tonic_offset =
                    TONIC_COUNT - 1 - (notes[clickNote].y - MIN_NOTE_IDX + 2 * TONIC_COUNT - 1) % TONIC_COUNT;
              }
              break;
          }
          break;
      }
      if (picked) {
        ctr.menu.finish_pick();
      }
      if ((picked || !hoverType.contains(HOVER_DIALOG)) &&
          !any_of(action, ACTION::PREFERENCES, ACTION::FILE_INFO, ACTION::INFO)) {
        ctr.dialog.clear_status();
      }

      if (!picked && hoverType.contains(HOVER_OVERVIEW)) {
        overview_move = true;
      }
      if (!picked &&
          !hoverType.contains(HOVER_NOW, HOVER_NOTE, HOVER_MEASURE, HOVER_MENU, HOVER_SHEET, HOVER_DIALOG) &&
          !hoverType.containsLastFrame(HOVER_MENU, HOVER_MEASURE)) {
        if (hoverType.contains(HOVER_IMAGE)) {
          ctr.image.updateBasePosition();
        }
      }

      if (!picked && ctr.dialog.has_pages()) {
        ctr.dialog.process();
      }
    }
    if (!ctr.menu.mouseOnMenu()) {
      ctr.dialog.scroll(ctr.window.get_wheel());
    }
    if (ctr.window.is_button_released(SDL_BUTTON_LEFT)) {
      colorMove = false;
      colorSquare = false;
      colorCircle = false;

      nowMove = false;
      overview_move = false;
      ctr.image.finalizePosition();

      if (ctr.dialog.get_status(DIALOG::PREFERENCES)) {
        ctr.dialog.end_process();
      }
    }
    if (ctr.window.is_button_down(SDL_BUTTON_LEFT)) {
      ctr.image.updatePosition();

      if (overview_move && has_overview) {
        ctr.timeOffset = ctr.overview.find_time(overview_area, ctr.getMouseX());
        pauseOffset = ctr.timeOffset;
      }

      if (on_now_line() && !hoverType.contains(HOVER_DIALOG) && !colorSelect.render &&
          !ctr.menu.mouseOnMenu() && !ctr.image.movable() && !overview_move) {
        nowMove = true;
      }
      if (nowMove && settings.now_line && is_roll && !has_piano) {
        // provide reset
        const bool reset = isKeyDown(SDL_SCANCODE_LSHIFT);
        if (falling) {
          const double length = max(3, view.get_length());
          const double up = view_bottom - getMousePosition().y;
          settings.fall_now =
              reset ? view_settings::default_fall_now : clampValue(up / length, 1 / length, 1 - 1 / length);
        }
        else {
          settings.now_line_x =
              reset ? ctr.getWidth() / 2.0 : clampValue(getMousePosition().x, 1, ctr.getWidth() - 1);
        }
        nowMove = !reset;
      }
    }
    if (ctr.window.is_button_pressed(SDL_BUTTON_RIGHT)) {
      clickNote = clickTmp;
      clickOn = clickOnTmp;
      ctr.menu.hide();

      if (!ctr.menu.mouseOnMenu()) {
        if (!pointInBox(getMousePosition(), (rect){0, 0, ctr.getWidth(), 20})) {
          if (clickNote != -1) {
            selectType = SELECT_NOTE;
            rightMenuContents = ctr.text.getStringSet("RIGHT_MENU_EMPTY", "RIGHT_MENU_CHANGE_PART_COLOR",
                                                      "RIGHT_MENU_SET_TONIC");
            rightMenu.update(rightMenuContents);
            rightMenu.setContent(ctr.getNoteLabel(clickNote) + " | " + to_string(notes[clickNote].number), 0);

            // set note color for color wheel
            const int set_idx = scene.find_color(clickNote);
            colorSelect.setColor(ctr.findColorSet(settings.color_mode, clickOn)[set_idx]);
          }
          else {
            if (ctr.renderSheet &&
                pointInBox(getMousePosition(), (rect){0, ctr.menuHeight, ctr.getWidth(), ctr.barHeight}) &&
                !hoverType.contains(HOVER_DIALOG)) {
              hoverType.add(HOVER_SHEET);
              const bool on_ink = stream.sheetData.is_on_ink(getMousePosition());
              selectType = on_ink ? SELECT_SHEET_NOTE : SELECT_SHEET;
              if (on_ink) {
                rightMenuContents = ctr.text.getStringSet("RIGHT_MENU_EMPTY", "RIGHT_MENU_CHANGE_NOTE_COLOR");
              }
              else {
                rightMenuContents = ctr.text.getStringSet("RIGHT_MENU_EMPTY", "RIGHT_MENU_CHANGE_COLOR");
              }
              colorSelect.setColor(on_ink ? ctr.bgSheetNote : ctr.bgSheet);
            }
            else if (on_now_line() && !hoverType.contains(HOVER_DIALOG)) {
              hoverType.add(HOVER_LINE);
              selectType = SELECT_LINE;
              rightMenuContents = ctr.text.getStringSet("RIGHT_MENU_EMPTY", "RIGHT_MENU_CHANGE_LINE_COLOR");
              colorSelect.setColor(ctr.bgNow);
            }
            else {
              bool measureSelected = false;
              for (unsigned int i = 0; is_roll && i < stream.measureMap.size(); i++) {
                double measureLineX = convertSSX(stream.measureMap[i].getLocation());
                if (pointInBox(roll_mouse, {static_cast<int>(measureLineX - 3), view.get_top(), 6,
                                            view.get_breadth() - view.get_top()}) &&
                    !ctr.menu.mouseOnMenu() && !hoverType.contains(HOVER_DIALOG)) {
                  measureSelected = true;
                  break;
                }
              }

              if (measureSelected) {
                selectType = SELECT_MEASURE;
                rightMenuContents = ctr.text.getStringSet("RIGHT_MENU_EMPTY", "RIGHT_MENU_CHANGE_LINE_COLOR");
                colorSelect.setColor(ctr.bgMeasure);
              }
              else if (ctr.image.exists() &&
                       (!hoverType.contains(HOVER_NOW, HOVER_NOTE, HOVER_MEASURE, HOVER_MENU, HOVER_SHEET,
                                            HOVER_DIALOG) &&
                        !hoverType.containsLastFrame(HOVER_MENU) && hoverType.contains(HOVER_IMAGE))) {
                selectType = SELECT_IMAGE;
                rightMenuContents = ctr.generateMenuLabels(CONTENT_IMAGE);
                rightMenuContents.insert(rightMenuContents.begin(), "");
              }
              else if (!hoverType.contains(HOVER_DIALOG)) {
                selectType = SELECT_BG;
                rightMenuContents = ctr.text.getStringSet("RIGHT_MENU_EMPTY", "RIGHT_MENU_CHANGE_COLOR");
                colorSelect.setColor(settings.display_mode == DISPLAY_VORONOI ? ctr.get_cell_color()
                                                                              : ctr.bgColor);
              }
              else {
                selectType = SELECT_NONE;
                rightMenuContents = ctr.text.getStringSet("RIGHT_MENU_EMPTY");
              }
            }
            rightMenu.setContent("", 0);

            vector<string> newRight(rightMenuContents.begin() + 1, rightMenuContents.end());
            rightMenu.update(newRight);
          }
          // depends on the size of the menu
          int rightX = 0, rightY = 0, colorX = 0, colorY = 0;
          rightMenu.findMenuLocation(rightX, rightY);
          rightMenu.findColorSelectLocation(colorX, colorY, rightX, rightY);
          colorSelect.setXY(colorX, colorY);
          rightMenu.setXY(rightX, rightY);

          if (!hoverType.contains(HOVER_DIALOG)) {
            ctr.dialog.clear_status();
            rightMenu.render = true;
          }
        }
      }
    }
    if (ctr.menu.mouseOnMenu() || pointInBox(getMousePosition(), {0, 0, ctr.getWidth(), ctr.menuHeight})) {
      hoverType.add(HOVER_MENU);
    }

    SDL_SystemCursor cursor = SDL_SYSTEM_CURSOR_DEFAULT;
    if (settings.now_line &&
        (nowMove || (hoverType.contains(HOVER_NOW) && !colorSelect.render && !ctr.image.movable()))) {
      cursor = falling ? SDL_SYSTEM_CURSOR_NS_RESIZE : SDL_SYSTEM_CURSOR_EW_RESIZE;
    }
    else if (ctr.menu.on_item() || ctr.dialog.on_control() || on_fullscreen ||
             hoverType.contains(HOVER_OVERVIEW)) {
      cursor = SDL_SYSTEM_CURSOR_POINTER;
    }
    ctr.window.set_cursor(cursor);

    ctr.update(settings.now_line_x);
  }

  ctr.unloadData();
  return ctr.has_failed ? 1 : 0;
}
