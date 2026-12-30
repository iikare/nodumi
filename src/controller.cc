#include "controller.h"

#include <stdlib.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iterator>

#include "build_target.h"
#include "define.h"
#include "gl.h"
#include "lerp.h"
#include "log.h"
#include "menuctr.h"
#include "palette.h"
#include "voronoi.h"
#include "wrap.h"

using std::make_pair;

controller::controller() {
  file = midi();
  image = imageController();
  menu = menuController();
  programState = true;
  livePlayState = false;
  livePlayOffset = 0;
  notes = &file.notes;

  optimizeBGColor();

  getColorScheme(KEY_COUNT, setVelocityOn, setVelocityOff);
  getColorScheme(TONIC_COUNT, setTonicOn, setTonicOff);
  getColorScheme(1, setTrackOn, setTrackOff);
  getColorScheme(live_track_count, other_track_on, other_track_off);
}

namespace {
const string window_title = string(W_NAME) + " " + string(W_VER);

}  // namespace

bool controller::init(vector<asset>& assetSet, const point& size, bool hidden) {
  if (!window.init(window_title, size.x, size.y, hidden) || !gfx.init()) {
    window.close();
    return false;
  }
  atlas.init();

  initData(assetSet);

  text.init();

  dialog.init();

  fileOutput.init(&output);

  updateFrameBuffer();

  vec3 startCol = {1.0f, 0.0f, 0.0f};
  setShaderValue("SH_SQUARE", "blend_color", startCol);

  setShaderValue("SH_LEVEL", "use_bw", 0);
  setShaderValue("SH_LEVEL", "use_rgb", 0);
  setShaderValue("SH_LEVEL", "thr_bw", 1.0f);
  setShaderValue("SH_LEVEL", "thr_r", 1.0f);
  setShaderValue("SH_LEVEL", "thr_g", 1.0f);
  setShaderValue("SH_LEVEL", "thr_b", 1.0f);
  setShaderValue("SH_LEVEL", "use_levels", 0);
  option.reset_levels();

  updateResolution();
  particle.init();

  // a resize before the first frame scales the now line from this width
  lastWidth = getWidth();

  warning.init();
  return true;
}

void controller::initData(const vector<asset>& assetSet) {
  const char* default_vs = "";
  for (const auto& item : assetSet) {
    if (item.assetType == ASSET::SHADER && item.assetName == DEFAULT_SHADER) {
      default_vs = item.dataVS;
    }
  }

  for (const auto& item : assetSet) {
    switch (item.assetType) {
      using enum ASSET;
      case FONT:
        fontMap.insert(make_pair(item.assetName, make_pair(item, map<int, font_face>())));
        break;
      case IMAGE: {
        auto it = imageMap.find(item.assetName);
        if (it == imageMap.end()) {
          // asset not already loaded, so we should load it
          image_data tmpImg;
          if (!decode_image(item.data, item.dataLen, tmpImg)) {
            break;
          }

          if (item.assetName == "ICON") {
            window.set_icon(tmpImg.width, tmpImg.height, tmpImg.pixels.get());
          }

          // add to image map for future reference
          imageMap.insert(
              make_pair(item.assetName, gfx.load_texture(tmpImg.width, tmpImg.height, tmpImg.pixels.get())));
        }
      } break;

      case SHADER: {
        auto it = shaderMap.find(item.assetName);

        if (it == shaderMap.end()) {
          // asset not already loaded, so we should load it

          if (item.dataCS[0] != '\0' && !gl_has_compute()) {
            break;
          }
          shaderData tmpShaderData(item, default_vs);

          // add to shader map for future reference
          shaderMap.insert(make_pair(item.assetName, tmpShaderData));
        }
      } break;
      case MODEL:
        modelMap.insert(make_pair(item.assetName, make_pair(item.data, item.dataLen)));
        break;
      default:
        // these items aren't statically loaded
        break;
    }
  }
  gfx.set_default_shader(&getShaderData(DEFAULT_SHADER).get_program());
}

font_face& controller::getFont(const string& id, int size) {
  // find if a font with this id exists
  auto fit = fontMap.find(id);
  if (fit == fontMap.end()) {
    logW(LL_CRIT, "invalid font id -", id);
    fit = fontMap.begin();
  }

  // if this font exists, find map of font size to font pointer
  auto it = fit->second.second.find(size);
  if (it == fit->second.second.end()) {
    // if end is reached, this font combination doesn't exist and needs to be
    // created

    it = fit->second.second.insert(make_pair(size, font_face(fit->second.first.data, size))).first;
  }

  return it->second;
}

texture& controller::getImage(const string& imageIdentifier) {
  auto it = imageMap.find(imageIdentifier);
  if (it == imageMap.end()) {
    logW(LL_CRIT, "attempt to load unloaded image w/ identifier: " + imageIdentifier);
  }
  return it->second;
}

pair<unsigned char*, unsigned int>& controller::getModel(const string& modelIdentifier) {
  auto it = modelMap.find(modelIdentifier);
  if (it == modelMap.end()) {
    logW(LL_CRIT, "attempt to load unloaded model w/ identifier: " + modelIdentifier);
    // a missing model reads as empty, which the classifier checks for
    static pair<unsigned char*, unsigned int> missing = {nullptr, 0};
    return missing;
  }
  return it->second;
}

void controller::updateResolution() {
  setShaderValue("SH_FXAA", "u_resolution",
                 vec2{static_cast<float>(getWidth()), static_cast<float>(getHeight())});
  setShaderValue("SH_OVERLAY", "u_resolution",
                 vec2{static_cast<float>(getWidth()), static_cast<float>(getHeight())});

  gfx.unload_texture(now_line_under);
  now_line_under = gfx.load_texture(1, getHeight(), nullptr);
  gfx.unload_texture(now_row_under);
  now_row_under = gfx.load_texture(getWidth(), 1, nullptr);
  gfx.unload_texture(cells_under);
  cells_under = gfx.load_texture(getWidth(), getHeight(), nullptr);
}

shaderData& controller::getShaderData(const string& shaderIdentifier) {
  auto it = shaderMap.find(shaderIdentifier);
  if (it == shaderMap.end()) {
    logW(LL_CRIT, "attempt to load unloaded shader w/ identifier: " + shaderIdentifier);
  }
  return it->second;
}

void controller::unloadData() {
  video.close();
  particle.unload();
  atlas.unload();
  for (auto& image : imageMap) {
    gfx.unload_texture(image.second);
  }
  for (auto& shaderData : shaderMap) {
    shaderData.second.unloadData();
  }
  image.unloadData();

  voronoi.unloadData();
  glow.unload();
  overview.unload();
  gfx.unload_target(note_layer);
  gfx.unload_target(sheet_layer);
  gfx.unload_target(framebuffer);
  gfx.unload_texture(now_line_under);
  gfx.unload_texture(now_row_under);
  gfx.unload_texture(cells_under);
  gfx.unload();

  window.close();
}

int controller::count_measure_steps(bool left) {
  constexpr double hold_delay = 0.15;
  // measures per second
  constexpr double start_speed = 40;
  constexpr double min_top_speed = 120;
  // seconds held until top speed
  constexpr double ramp_time = 1;
  // seconds to cross a long song at top speed
  constexpr double cross_time = 4;

  if (measure_hold < 0 || left != measure_hold_left ||
      isKeyPressed(left ? SDL_SCANCODE_LEFT : SDL_SCANCODE_RIGHT)) {
    measure_hold = 0;
    measure_hold_left = left;
    measure_carry = 0;
    return 1;
  }

  // a long stall doesn't make for a long step
  const double elapsed = std::min(window.get_frame_time(), 0.1);
  measure_hold += elapsed;
  if (measure_hold < hold_delay) {
    return 0;
  }
  const double top_speed = std::max(min_top_speed, getMeasureCount() / cross_time);
  const double ramp = std::min((measure_hold - hold_delay) / ramp_time, 1.0);
  const double speed = start_speed + (top_speed - start_speed) * ramp;
  measure_carry += speed * elapsed;
  const int steps = static_cast<int>(measure_carry);
  measure_carry -= steps;
  return steps;
}

ACTION
controller::process(ACTION action) {
  // if needed, clear buffer first
  pendingActionValue = -1;
  if (isKeyPressed(SDL_SCANCODE_ESCAPE)) {
    buffer.clear();
    dialog.close();
    menu.hide();
  }

  // do not overwrite pending event
  if (action != ACTION::NONE) {
    return action;
  }

  if (menu.process_keys()) {
    // earlier digits would mix with keys meant for the menu
    buffer.clear();
    return ACTION::NONE;
  }

  // process key buffer
  auto buf_action = buffer.process();
  if (buf_action != ACTION::NONE) {
    if (buf_action == ACTION::NAV_SET_MEASURE || buf_action == ACTION::NAV_PREV_MEASURE ||
        buf_action == ACTION::NAV_NEXT_MEASURE || buf_action == ACTION::CHANGE_MODE) {
      pendingActionValue = buffer.get_pending();
    }
    return buf_action;
  }

  // setup so that the last key in sequence
  // must be pressed last to prevent repeat inputs
  if (isKeyDown(SDL_SCANCODE_LCTRL, SDL_SCANCODE_RCTRL)) {
    // open [file, image]
    if (isKeyPressed(SDL_SCANCODE_O)) {
      if (isKeyDown(SDL_SCANCODE_LSHIFT, SDL_SCANCODE_RSHIFT)) {
        return ACTION::OPEN_IMAGE;
      }
      return ACTION::OPEN;
    }
    // close [file, image]
    if (isKeyPressed(SDL_SCANCODE_W)) {
      if (isKeyDown(SDL_SCANCODE_LSHIFT, SDL_SCANCODE_RSHIFT)) {
        return ACTION::CLOSE_IMAGE;
      }
      return ACTION::CLOSE;
    }
    // save [save, save as]
    if (isKeyPressed(SDL_SCANCODE_S)) {
      if (isKeyDown(SDL_SCANCODE_LSHIFT, SDL_SCANCODE_RSHIFT)) {
        return ACTION::SAVE_AS;
      }
      return ACTION::SAVE;
    }
    // reload
    if (isKeyPressed(SDL_SCANCODE_R)) {
      return ACTION::RELOAD;
    }
    if (isKeyPressed(SDL_SCANCODE_E)) {
      return ACTION::EXPORT_VIDEO;
    }
    if (isKeyPressed(SDL_SCANCODE_COMMA)) {
      return ACTION::PREFERENCES;
    }
    if (isKeyPressed(SDL_SCANCODE_SPACE)) {
      if (!buffer.entry_in_progress()) {
        return ACTION::LIVEPLAY;
      }
    }
    if (isKeyPressed(SDL_SCANCODE_I)) {
      return ACTION::INFO;
    }
    if (isKeyPressed(SDL_SCANCODE_F)) {
      return ACTION::FILE_INFO;
    }

    if (isKeyPressed(SDL_SCANCODE_1, SDL_SCANCODE_2, SDL_SCANCODE_3, SDL_SCANCODE_4, SDL_SCANCODE_5,
                     SDL_SCANCODE_6, SDL_SCANCODE_7, SDL_SCANCODE_8, SDL_SCANCODE_9, SDL_SCANCODE_0)) {
      return ACTION::CHANGE_MODE;
    }
  }

  const bool wheel_free = window.get_wheel() != 0 && !dialog.hover() && !menu.mouseOnMenu();
  if ((isKeyDown(SDL_SCANCODE_LCTRL, SDL_SCANCODE_RCTRL, SDL_SCANCODE_LSHIFT, SDL_SCANCODE_RSHIFT)) &&
      wheel_free) {
    return ACTION::NAV_ZOOM_IMAGE;
  }
  if ((!isKeyDown(SDL_SCANCODE_LCTRL, SDL_SCANCODE_RCTRL, SDL_SCANCODE_LSHIFT, SDL_SCANCODE_RSHIFT)) &&
      ((isKeyPressed(SDL_SCANCODE_DOWN, SDL_SCANCODE_UP) && !dialog.is_shown()) || wheel_free)) {
    if (wheel_free) {
      return ACTION::NAV_ZOOM_WHEEL;
    }
    pendingActionValue = isKeyDown(SDL_SCANCODE_LALT, SDL_SCANCODE_RALT);
    if (isKeyPressed(SDL_SCANCODE_DOWN)) {
      return ACTION::NAV_ZOOM_IN;
    }
    else {
      return ACTION::NAV_ZOOM_OUT;
    }
  }

  const bool left = isKeyDown(SDL_SCANCODE_LEFT);
  if ((left || isKeyDown(SDL_SCANCODE_RIGHT)) && !dialog.is_shown()) {
    if (isKeyDown(SDL_SCANCODE_LCTRL, SDL_SCANCODE_RCTRL)) {
      measure_hold = -1;
      return left ? ACTION::NAV_PREV_FAST : ACTION::NAV_NEXT_FAST;
    }
    if (!isKeyDown(SDL_SCANCODE_LSHIFT, SDL_SCANCODE_RSHIFT)) {
      measure_hold = -1;
      return left ? ACTION::NAV_PREV : ACTION::NAV_NEXT;
    }
    const int measures = count_measure_steps(left);
    if (measures > 0) {
      pendingActionValue = measures;
      return left ? ACTION::NAV_PREV_MEASURE : ACTION::NAV_NEXT_MEASURE;
    }
  }
  else {
    measure_hold = -1;
  }

  if (isKeyPressed(SDL_SCANCODE_SPACE)) {
    if (!buffer.entry_in_progress()) {
      return ACTION::NAV_SPACE;
    }
  }

  if (isKeyDown(SDL_SCANCODE_HOME)) {
    return ACTION::NAV_HOME;
  }
  if (isKeyDown(SDL_SCANCODE_END)) {
    return ACTION::NAV_END;
  }
  if (isKeyPressed(SDL_SCANCODE_TAB)) {
    return ACTION::PREFERENCES;
  }
  if (isKeyPressed(SDL_SCANCODE_F11)) {
    return ACTION::FULLSCREEN;
  }

  return ACTION::NONE;
}

void controller::beginFrame() { pushTextureMode("FB_BASE", &framebuffer); }

void controller::endFrame() {
  popTextureMode();
  gfx.present(framebuffer, getWidth(), getHeight() - window.get_hidden_rows());
  window.end_frame();
}

void controller::updateFrameBuffer() {
  gfx.unload_target(framebuffer);
  framebuffer = gfx.load_target(getWidth(), getHeight());
  gfx.unload_target(note_layer);
  note_layer = gfx.load_smooth_target(getWidth(), getHeight());
  gfx.unload_target(sheet_layer);
  sheet_layer = gfx.load_target(getWidth(), 2 * menuHeight + sheetHeight);
  getStream().sheetData.drop_page();
  glow.update();
}

void controller::pushTextureMode(string rtex_id, render_target* rtex_ptr) {
  // stores the current render texture, ends the current mode, and then begins the next render texture mode
  // only ends the current mode if the stack size is NOT zero

  if (!renderStack.empty()) {
    if (rtex_id == renderStack.top().first) {
      (renderStack.top().second.second)++;
      return;
    }
  }

  renderStack.emplace(make_pair(rtex_id, make_pair(rtex_ptr, 1)));

  gfx.begin_target(*renderStack.top().second.first);
}

void controller::popTextureMode() {
  // restores the previous render texture, only if stack size is non-zero

  if (renderStack.empty()) {
    return;
  }

  if (renderStack.top().second.second > 1) {
    renderStack.top().second.second--;
    return;
  }

  renderStack.pop();

  // if this was the last item popped off the stack, do nothing

  if (!renderStack.empty()) {
    gfx.begin_target(*renderStack.top().second.first);
  }
}

void controller::update(double& nowLineX) {
  if (!programState) {
    return;
  }

  update_video();

  if (!livePlayState && is_playing() && !video.is_recording() && output.isPortOpen()) {
    fileOutput.allow();
  }
  else {
    fileOutput.disallow();
  }
  // always update to prevent notes playing at once
  if (timeOffset < ctr.getLastTime()) {
    fileOutput.updateOffset(timeOffset);
  }

  menu.updateMouse();
  menu.updateRenderStatus();
  updateKeyState();
  updateDimension(nowLineX);
  curMeasure = findCurrentMeasure(timeOffset);

  if (is_playing()) {
    runTime += window.get_frame_time();
    pauseTime = 0;
  }
  else {
    runTime = 0;
    pauseTime += window.get_frame_time();
  }

  // a minimized window reports no width, so the last real one is kept
  if (lastWidth != getWidth() && getWidth() > 0) {
    lastWidth = getWidth();
  }

  constexpr double layout_s = 0.002;
  if (!livePlayState && !file.sheetData.is_laid_out(file)) {
    file.sheetData.lay_out_some(file, layout_s);
  }

  updateDroppedFiles();
  update_idle();
}

void controller::update_idle() {
  // hovering and the last effects of a pause need some more frames
  constexpr double settle_s = 1;
  const bool bars_shown = fft.take_shown();
  const bool effects = bars_shown || (option.get(OPTION::PARTICLE) && particle.has_particles());
  window.set_idle(!run && !livePlayState && !video.is_recording() && !image.is_loading() &&
                  file.sheetData.is_laid_out(file) && option.get(OPTION::LIMIT_FPS) && !effects &&
                  pauseTime > settle_s && window.get_time_since_input() > settle_s);
}

bool controller::start_video(const string& path, const video_range& range) {
  image.finish_load();

  // in fullscreen, the menu bar moves off the screen so the video has the size of the display
  const bool hide_bar = window.is_fullscreen();
  // frames are read from the bottom up, which leaves out the menu bar
  const int video_height = hide_bar ? getHeight() : getHeight() - menuHeight;
  if (livePlayState || getFileType() == FILE_NONE || getLastTime() <= range.start ||
      !video.start(path, getWidth(), video_height, range.fps, option.get(OPTION::GPU_ENCODER))) {
    return false;
  }
  if (hide_bar) {
    window.set_hidden_rows(menuHeight);
    resize_view();
  }
  menu.hide();
  dialog.clear_status();
  buffer.clear();
  window.lock_input(true);
  window.limit_fps(false);

  recorded = range;
  recorded.end = std::min(range.end, getLastTime());
  shown_percent = 0;
  timeOffset = recorded.start;
  curMeasure = findCurrentMeasure(timeOffset);
  reset_views();
  particle.clear();
  run = true;
  window.set_fixed_step(1.0 / range.fps);
  return true;
}

void controller::reset_views() {
  fft.reset();
  voronoi.reset();
  orbit.reset();
  tonnetz.reset();
  overview.reset();
  info.reset();
}

void controller::update_video() {
  if (video.is_recording()) {
    video.add_frame(framebuffer);
    // half a frame evens out rounding
    const double rest = recorded.end - timeOffset;
    const bool complete = rest < 0.5 * window.get_frame_time() * UNIT_TPS;
    if (!run || complete || video.has_failed()) {
      video.finish();
    }
    if (!video.is_recording()) {
      stop_video();
      if (unattended) {
        video.close();
        has_failed = video.has_failed();
        setCloseFlag();
      }
    }
    else {
      show_video_progress();
    }
  }
  video.update();
}

void controller::show_video_progress() {
  const int percent = 100 * (timeOffset - recorded.start) / (recorded.end - recorded.start);
  if (percent == shown_percent) {
    return;
  }
  constexpr int log_step = 10;
  if (unattended && percent / log_step != shown_percent / log_step) {
    logW(LL_INFO, "export video:", to_string(percent) + "%");
  }
  shown_percent = percent;
  window.set_title(window_title + " -- exporting video, " + to_string(percent) + "% (Esc to stop)");
}

void controller::stop_video() {
  run = false;
  if (window.get_hidden_rows() != 0) {
    window.set_hidden_rows(0);
    resize_view();
  }
  window.lock_input(false);
  window.set_fixed_step(0);
  window.limit_fps(option.get(OPTION::LIMIT_FPS));
  window.set_title(window_title);
}

void controller::updateKeyState() {
  if (window.should_close()) {
    setCloseFlag();
  }
}

void controller::resize_view() {
  updateResolution();
  updateFrameBuffer();
  image.follow_window();
}

void controller::updateDimension(double& nowLineX) {
  if (window.is_resized()) {
    resize_view();

    // keep the now line at the same fraction of the width, if both widths are known
    if (lastWidth > 0 && getWidth() > 0) {
      nowLineX = getWidth() * nowLineX / lastWidth;
    }

    if (livePlayState) {
      ctr.input.noteStream.sheetData.findSheetPages();
      sheet_stale = true;
    }
    else {
      file.sheetData.findSheetPages();
    }
  }
}

void controller::updateFiles(const string& path) {
  string ext = getExtension(path);
  if (isValidExtension(ext, PATH_DATA)) {
    if (!open_file.pending()) {
      open_file.setPending(path);
    }
  }
  else if (isValidExtension(ext, PATH_IMAGE)) {
    if (!open_image.pending()) {
      open_image.setPending(path);
    }
  }
  else {
    logW(LL_WARN, "invalid path:", path);
  }
}

void controller::updateDroppedFiles() {
  const vector<string> files = window.take_dropped();
  constexpr unsigned int dropLimit = 2;

  if (files.size() > dropLimit) {
    logW(LL_WARN, "excess files dropped - max:", dropLimit);
  }
  for (unsigned int idx = 0; idx < files.size() && idx < dropLimit; ++idx) {
    updateFiles(files[idx]);
  }
}

void controller::toggleLivePlay() {
  // each mode keeps its own track colors
  swap(setTrackOn, other_track_on);
  swap(setTrackOff, other_track_off);
  if (!livePlayState) {  // since not set yet
    livePlayOffset = 0;
    notes = &input.noteStream.notes;

    //// warmup classifier model if needed
    input.initClassifier();
    input.resumeInput();
  }
  else {
    // when turning off live input, revert to previously loaded file info
    // also, disable and clear the live input event queue
    input.resetInput();
    notes = &file.notes;
  }
  reset_views();
  livePlayState = !livePlayState;
  // both draw to the same layer
  getStream().sheetData.drop_page();
  if (!livePlayState && sheet_stale) {
    rebuild_sheet();
  }
}

int controller::count_track_colors() {
  return livePlayState ? live_track_count : std::max(1, file.getTrackCount());
}

void controller::reset_track_colors() {
  getColorScheme(count_track_colors(), setTrackOn, setTrackOff, getStream().trackHeightMap);
}

void controller::reset_colors() {
  getColorScheme(KEY_COUNT, setVelocityOn, setVelocityOff);
  getColorScheme(TONIC_COUNT, setTonicOn, setTonicOff);
  reset_track_colors();
}

vector<colorRGB> controller::join_color_sets() const {
  vector<colorRGB> joined;
  for (const auto* colors :
       {&setTrackOn, &setTrackOff, &setTonicOn, &setTonicOff, &setVelocityOn, &setVelocityOff}) {
    joined.insert(joined.end(), colors->begin(), colors->end());
  }
  return joined;
}

bool controller::has_default_tracks() {
  vector<colorRGB> on;
  vector<colorRGB> off;
  getColorScheme(count_track_colors(), on, off, getStream().trackHeightMap);
  return on == setTrackOn && off == setTrackOff;
}

int controller::find_palette() {
  if (image.exists() && join_color_sets() == image_colors) {
    return PALETTE_MENU_FROM_BACKGROUND;
  }
  bool is_default = has_default_tracks();
  vector<colorRGB> on;
  vector<colorRGB> off;
  getColorScheme(TONIC_COUNT, on, off);
  is_default = is_default && on == setTonicOn && off == setTonicOff;
  getColorScheme(KEY_COUNT, on, off);
  is_default = is_default && on == setVelocityOn && off == setVelocityOff;
  return is_default ? PALETTE_MENU_DEFAULT : -1;
}

void controller::color_from_image(const view_settings& settings, unsigned int seed) {
  if (!image.exists()) {
    return;
  }
  const bool has_cells = settings.display_mode == DISPLAY_VORONOI;
  const bool image_shown = settings.show_image && !has_cells;
  const colorRGB paper = has_cells ? get_cell_color() : bgColor;

  // levels set by hand stay as they are
  const bool has_levels = option.get(OPTION::USE_LEVELS) || option.get(OPTION::USE_LEVEL_CONTROL);
  if (has_levels) {
    undo_image_darken();
  }
  const bool darkened = option.get(OPTION::SET_DARKEN_IMAGE);
  const bool own_level = darkened && option.get(OPTION::DARKEN_IMAGE) != image_darken;
  const bool can_darken = image_shown && !own_level && !has_levels;

  vector<colorRGB> colors = image.get_colors();
  std::ranges::transform(colors, colors.begin(), [&](const colorRGB& col) { return apply_levels(col); });
  vector<palette_background> background = {{paper, false}};
  if (image_shown) {
    background =
        image.find_background(colors, paper, own_level ? option.get(OPTION::DARKEN_IMAGE) / 255.0 : 1);
  }
  stretch_levels(colors);
  image_palette palette(colors, background, can_darken ? 0.7 : 1, has_levels, count_track_colors(), seed);

  vector<colorRGB> track_on;
  vector<colorRGB> track_off;
  palette.make_colors(count_track_colors(), track_on, track_off);
  order_colors(track_on, getStream().trackHeightMap);
  order_colors(track_off, getStream().trackHeightMap);

  vector<colorRGB> tonic_on;
  vector<colorRGB> tonic_off;
  palette.make_colors(TONIC_COUNT, tonic_on, tonic_off);

  // from the softest to the loudest
  vector<colorRGB> end_on;
  vector<colorRGB> end_off;
  palette.make_colors(2, end_on, end_off);
  vector<colorRGB> velocity_on;
  vector<colorRGB> velocity_off;
  for (int i = 0; i < KEY_COUNT; i++) {
    const double ratio = static_cast<double>(i) / (KEY_COUNT - 1);
    velocity_on.push_back(colorLERP(end_on[0], end_on[1], ratio));
    velocity_off.push_back(colorLERP(end_off[0], end_off[1], ratio));
  }

  // the audio thread must not see a color set change size
  criticalSection(true);
  setTrackOn = track_on;
  setTrackOff = track_off;
  setTonicOn = tonic_on;
  setTonicOff = tonic_off;
  setVelocityOn = velocity_on;
  setVelocityOff = velocity_off;
  criticalSection(false);
  image_colors = join_color_sets();

  if (!can_darken) {
    return;
  }
  undo_image_darken();
  if (palette.get_brightness() < 1) {
    image_darken = lround(255 * palette.get_brightness());
    option.set(OPTION::DARKEN_IMAGE, image_darken);
    option.set(OPTION::SET_DARKEN_IMAGE, true);
  }
}

colorRGB controller::apply_levels(colorRGB col) {
  if (option.get(OPTION::USE_LEVELS)) {
    const double black = option.get(OPTION::LEVEL_BLACK);
    const double range = max(option.get(OPTION::LEVEL_WHITE) - black, 1.0);
    const double power = 100.0 / option.get(OPTION::LEVEL_GAMMA);
    const double out_black = option.get(OPTION::LEVEL_OUT_BLACK);
    const double out_range = option.get(OPTION::LEVEL_OUT_WHITE) - out_black;
    const auto apply = [&](double value) {
      const double ratio = std::clamp((value - black) / range, 0.0, 1.0);
      return max(out_black + out_range * std::pow(ratio, power), 0.0);
    };
    col = {apply(col.r), apply(col.g), apply(col.b)};
  }
  const colorRGB level = get_channel_levels();
  return {col.r * level.r, col.g * level.g, col.b * level.b};
}

void controller::stretch_levels(vector<colorRGB>& colors) {
  int darkest = 0;
  int brightest = 255;
  if (option.get(OPTION::USE_LEVELS)) {
    // the other way around for an inverted image
    std::tie(darkest, brightest) =
        std::minmax({max(option.get(OPTION::LEVEL_OUT_BLACK), 0), option.get(OPTION::LEVEL_OUT_WHITE)});
  }
  const colorRGB level = get_channel_levels();
  const double top = max({level.r, level.g, level.b, 1 / 255.0});
  const double scale = 255 / (max(brightest - darkest, 1) * top);
  for (colorRGB& col : colors) {
    col = {(col.r - darkest * level.r) * scale, (col.g - darkest * level.g) * scale,
           (col.b - darkest * level.b) * scale};
  }
}

colorRGB controller::get_channel_levels() {
  if (!option.get(OPTION::USE_LEVEL_CONTROL)) {
    return {1, 1, 1};
  }
  return {option.get(OPTION::LEVEL_CONTROL_R) / 255.0, option.get(OPTION::LEVEL_CONTROL_G) / 255.0,
          option.get(OPTION::LEVEL_CONTROL_B) / 255.0};
}

void controller::undo_image_darken() {
  if (option.get(OPTION::SET_DARKEN_IMAGE) && option.get(OPTION::DARKEN_IMAGE) == image_darken) {
    option.load(OPTION::SET_DARKEN_IMAGE, false);
    option.load(OPTION::DARKEN_IMAGE, 255);
  }
  image_darken = -1;
}

void controller::fill_track_colors() {
  const unsigned int count = count_track_colors();
  if (setTrackOn.size() >= count && setTrackOff.size() >= count) {
    return;
  }
  const vector<colorRGB> kept_on = setTrackOn;
  const vector<colorRGB> kept_off = setTrackOff;
  reset_track_colors();
  std::copy_n(kept_on.begin(), std::min(kept_on.size(), setTrackOn.size()), setTrackOn.begin());
  std::copy_n(kept_off.begin(), std::min(kept_off.size(), setTrackOff.size()), setTrackOff.begin());
}

void controller::divide_tracks() {
  if (file.has_single_track()) {
    reload_file();
  }
}

void controller::reload_file() {
  MidiFile midifile;
  if (file.measureMap.empty() || !read_midi(midiData, midifile)) {
    return;
  }
  const bool live = leave_live_view();
  file.load(midifile);
  fill_track_colors();
  return_to_live_view(live);
  reset_views();
  particle.clear();
}

bool controller::leave_live_view() {
  const bool live = livePlayState;
  if (live) {
    livePlayState = false;
    swap(setTrackOn, other_track_on);
    swap(setTrackOff, other_track_off);
  }
  return live;
}

void controller::return_to_live_view(bool live) {
  if (live) {
    livePlayState = true;
    swap(setTrackOn, other_track_on);
    swap(setTrackOff, other_track_off);
  }
  // whatever was loaded in between used the latest options
  sheet_stale = false;
}

void controller::show_error(const string& message) {
  if (unattended) {
    logW(LL_CRIT, message);
    has_failed = true;
    setCloseFlag();
    return;
  }
  logW(LL_WARN, message);
  // the message holds up the main loop
  run = false;
  fileOutput.disallow();
  window.show_error(message);
}

string controller::add_extension(const string& path, const string& extension) {
  const string full_path = path + "." + extension;
  std::error_code error;
  if (!std::filesystem::exists(full_path, error)) {
    return full_path;
  }
  // the dialog only asked about the path without the extension
  run = false;
  fileOutput.disallow();
  if (window.ask(full_path + " already exists.", "Replace")) {
    return full_path;
  }
  logW(LL_INFO, "kept", full_path);
  return "";
}

void controller::criticalSection(bool enter) {
  // if something blocks main thread for too long
  // this function notifies other threads that
  // the main thread is currently unresponsive
  // enter: true  -> prepare to enter blocking section
  // enter: false -> exit blocking section, return to normal
  if (enter) {
    run = false;
    if (getLiveState()) {
      input.pauseInput();
    }
    else {
      fileOutput.disallow(true);
    }
  }
  else {
    if (getLiveState()) {
      input.resumeInput();
    }
    else {
      fileOutput.allow();
    }
  }
}

void controller::optimizeBGColor() {
  bgColor2 = option.get(OPTION::DYNAMIC_LABEL) ? maximizeDeltaE(bgColor) : bgLight;
}

double controller::find_glow(const colorRGB& background) const {
  // light can't be added to a light background
  return std::clamp(1 - 1.6 * get_brightness(background), 0.0, image.exists() ? 0.6 : 1.0);
}

colorRGB controller::get_cell_color() const { return bgColor == bgDark && !bg_picked ? bgColor2 : bgColor; }

vector<colorRGB>& controller::findColorSet(int colorMode, bool on) {
  switch (colorMode) {
    case COLOR_PART:
      return (on ? setTrackOn : setTrackOff);
      break;
    case COLOR_VELOCITY:
      return (on ? setVelocityOn : setVelocityOff);
      break;
    case COLOR_TONIC:
      return (on ? setTonicOn : setTonicOff);
      break;
    default:
      return setTrackOn;
  }
}

vector<string> controller::generateMenuLabels(const menuContentType& contentType) {
  switch (contentType) {
    case CONTENT_FILE:
      return text.getStringSet("FILE_MENU_FILE", "FILE_MENU_OPEN_FILE", "FILE_MENU_OPEN_IMAGE",
                               "FILE_MENU_SAVE", "FILE_MENU_SAVE_AS", "FILE_MENU_EXPORT_VIDEO",
                               "FILE_MENU_CLOSE_FILE", "FILE_MENU_CLOSE_IMAGE", "FILE_MENU_RELOAD",
                               "FILE_MENU_EXIT");
    case CONTENT_EDIT:
      return text.getStringSet("EDIT_MENU_EDIT", "EDIT_MENU_DISABLE_SHEET_MUSIC", "EDIT_MENU_PREFERENCES");
    case CONTENT_VIEW:
      return text.getStringSet(
          "VIEW_MENU_VIEW", "VIEW_MENU_DISPLAY_MODE", "VIEW_MENU_ORIENTATION", "VIEW_MENU_HIDE_SONG_TIME",
          "VIEW_MENU_SHOW_KEY_SIGNATURE", "VIEW_MENU_SHOW_TEMPO", "VIEW_MENU_HIDE_NOW_LINE",
          "VIEW_MENU_HIDE_MEASURE_LINE", "VIEW_MENU_HIDE_MEASURE_NUMBER", "VIEW_MENU_HIDE_BACKGROUND",
          "VIEW_MENU_SHOW_OVERVIEW", "VIEW_MENU_SHOW_PIANO", "VIEW_MENU_HIDE_FPS");
    case CONTENT_DISPLAY:
      return text.getStringSet("DISPLAY_MENU_DEFAULT", "DISPLAY_MENU_BALL", "DISPLAY_MENU_FFT",
                               "DISPLAY_MENU_LINE", "DISPLAY_MENU_LOOP", "DISPLAY_MENU_PULSE",
                               "DISPLAY_MENU_STRINGS", "DISPLAY_MENU_ORBIT", "DISPLAY_MENU_TONNETZ",
                               "DISPLAY_MENU_VORONOI");
    case CONTENT_ORIENTATION:
      return text.getStringSet("ORIENTATION_MENU_HORIZONTAL", "ORIENTATION_MENU_FALLING");
    case CONTENT_SONG:
      return text.getStringSet("SONG_MENU_RELATIVE", "SONG_MENU_ABSOLUTE");
    case CONTENT_MIDI:
      return text.getStringSet("MIDI_MENU_MIDI", "MIDI_MENU_INPUT", "MIDI_MENU_OUTPUT",
                               "MIDI_MENU_ENABLE_LIVE_PLAY");
    case CONTENT_INPUT:
      return {""};
    case CONTENT_OUTPUT:
      return {""};
    case CONTENT_COLOR:
      return text.getStringSet("COLOR_MENU_COLOR", "COLOR_MENU_COLOR_BY", "COLOR_MENU_COLOR_SCHEME",
                               "COLOR_MENU_SWAP_COLORS", "COLOR_MENU_CYCLE_COLORS",
                               "COLOR_MENU_INVERT_COLOR_SCHEME");
    case CONTENT_SCHEME:
      return text.getStringSet("SCHEME_MENU_PART", "SCHEME_MENU_VELOCITY", "SCHEME_MENU_TONIC");
    case CONTENT_INFO:
      return text.getStringSet("INFO_MENU_INFO", "INFO_MENU_PROGRAM_INFO", "INFO_MENU_FILE_INFO",
                               "INFO_MENU_HELP");
    case CONTENT_PALETTE:
      return text.getStringSet("PALETTE_MENU_DEFAULT", "PALETTE_MENU_FROM_BACKGROUND");
    case CONTENT_RIGHT:
      return text.getStringSet("RIGHT_MENU_INFO", "RIGHT_MENU_CHANGE_PART_COLOR", "RIGHT_MENU_SET_TONIC");
    case CONTENT_IMAGE:
      return text.getStringSet("IMAGE_MENU_FILL", "IMAGE_MENU_FIT", "IMAGE_MENU_FIT_WIDTH",
                               "IMAGE_MENU_FIT_HEIGHT", "IMAGE_MENU_OWN_SIZE", "IMAGE_MENU_CENTER",
                               "IMAGE_MENU_TOP", "IMAGE_MENU_BOTTOM", "IMAGE_MENU_LEFT", "IMAGE_MENU_RIGHT",
                               "IMAGE_MENU_COLORS", "IMAGE_MENU_REPLACE", "IMAGE_MENU_HIDE",
                               "IMAGE_MENU_REMOVE");
    case CONTENT_COLORSELECT:
      return text.getStringSet("COLORSELECT_COLOR_SELECT");
    default:
      logW(LL_WARN, "invalid menu label type -", contentType);
      return {};
  }
}

fileType controller::getFileType() const {
  if (getLiveState()) {
    return FILE_NONE;
  }
  return fType;
}
string controller::getFilePath() const {
  if (getLiveState()) {
    return "";
  }
  return fPath.substr(fPath.find_last_of("/\\") + 1);
}
string controller::getFileFullPath() const {
  if (getLiveState()) {
    return "";
  }
  return fPath;
}

midi& controller::getStream() {
  if (livePlayState) {
    return input.noteStream;
  }
  return file;
}

vector<note>& controller::getNotes() {
  if (livePlayState) {
    return input.noteStream.notes;
  }
  return file.notes;
}

int controller::getTrackCount() {
  if (livePlayState) {
    return option.get(OPTION::TRACK_DIVISION_LIVE) ? 2 : 1;
  }
  return file.getTrackCount();
}

int controller::getNoteCount() {
  if (livePlayState) {
    return input.getNoteCount();
  }
  return file.getNoteCount();
}

double controller::getLastTime() {
  if (livePlayState) {
    return 0;
  }
  return file.getLastTime();
}

int controller::getTempo(double offset) const {
  if (livePlayState) {
    return input.find_tempo();
  }
  else {
    return file.getTempo(offset);
  }
}

int controller::getCurrentMeasure() const { return curMeasure; }

int controller::findCurrentMeasure(double pos) const {
  if (livePlayState) {
    return ctr.input.noteStream.findMeasure(pos);
  }
  else {
    return file.findMeasure(pos);
  }
}

int controller::getMeasureCount() const {
  if (livePlayState) {
    return ctr.input.noteStream.measureMap.size();
  }
  else {
    return file.measureMap.size();
  }
}

string controller::getNoteLabel(int index) {
  const note& n = getNotes()[index];
  const bool is_flat = !find_key_sig(n.x).isSharp();
  return getNoteInfo(n.track, n.y - MIN_NOTE_IDX, is_flat);
}

string controller::getTempoLabel(double offset) const {
  if (livePlayState) {
    if (ctr.input.noteStream.measureMap.size() == 0) {
      return "";
    }
  }
  else {
    if (file.measureMap.size() == 0) {
      return "";
    }
  }

  return to_string(getTempo(offset)) + " BPM";
}

string controller::getKeySigLabel(double offset) const {
  if (!livePlayState && file.measureMap.empty()) {
    return "";
  }
  return find_key_sig(offset).getLabel();
}

keySig controller::find_key_sig(double offset) const {
  if (livePlayState) {
    return keySig(input.findKeySig(), false, 0);
  }
  if (file.measureMap.empty()) {
    return keySig(KEYSIG_C, false, 0);
  }
  // the start of the song counts as the first measure
  return file.measureMap[std::max(1, findCurrentMeasure(offset)) - 1].currentKey;
}

void controller::rebuild_sheet() {
  // live measures pick up a new grid as they are rebuilt, while a file is laid out again at once or after live play
  sheet_stale = livePlayState;
  if (livePlayState || file.measureMap.empty()) {
    return;
  }
  file.sheetData.reset();
  file.sheetData.link_ties(file);
  file.sheetData.findSheetPages();
}

void controller::clear() {
  midiData.clear();
  file.clear();
  runTime = 0;
  pauseTime = 0;
  bgColor = colorRGB(0, 0, 0);
  bg_picked = false;
  optimizeBGColor();
  fType = FILE_NONE;
  fPath = "";
  fileOutput.disallow(true);
  reset_views();
  particle.clear();
}

void controller::update_bars() {
  barHeight = renderSheet ? menuHeight + sheetHeight : menuHeight;
  topHeight = renderSheet ? barHeight + menuHeight : menuHeight;
  image.follow_bars();
}

void controller::setCloseFlag() {
  programState = false;
  fileOutput.terminate();
}
