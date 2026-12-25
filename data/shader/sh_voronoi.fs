#version 330

in vec2 fragTexCoord;

// site positions, sorted by grid cell, and their colors with how lit they are as alpha, both laid out row by row
uniform sampler2D site_data;
uniform sampler2D site_color;
// each grid cell's first site, its site count and how many rings out the nearest occupied cell is
uniform sampler2D cell_data;
uniform int site_tex_width;
uniform int grid_width;
uniform int grid_height;
uniform vec2 grid_origin;
uniform float cell_size;
uniform vec3 bg_color;
uniform float render_bound;
// how far the sites have moved since they were laid out
uniform float scroll_shift;
// the window in pixels, which the sites span from 0 to 1
uniform vec2 screen_size;

out vec4 finalColor;

// this pixel, and the nearest and second nearest site found so far, as squared distances
vec2 st;
float min_d2;
float next_d2;
int min_index;
int next_index;
vec2 min_site;
vec2 next_site;

ivec2 site_texel(int index) {
    return ivec2(index % site_tex_width, index / site_tex_width);
}

// tests a cell's sites, unless it is off the grid or too far away to hold either of the nearest two
void visit(ivec2 cell) {
    if (cell.x < 0 || cell.y < 0 || cell.x >= grid_width || cell.y >= grid_height) {
      return;
    }
    vec2 low = grid_origin + vec2(cell) * cell_size;
    vec2 gap = max(max(low - st, st - (low + cell_size)), 0.0f);
    if (dot(gap, gap) >= next_d2) {
      return;
    }
    vec2 span = texelFetch(cell_data, cell, 0).xy;
    int first = int(span.x);
    int last = first + int(span.y);
    for (int i = first; i < last; i++) {
        vec2 site = texelFetch(site_data, site_texel(i), 0).xy;
        vec2 delta = st - site;
        float d2 = dot(delta, delta);
        if (d2 < min_d2) {
          next_d2 = min_d2;
          next_index = min_index;
          next_site = min_site;
          min_d2 = d2;
          min_index = i;
          min_site = site;
        }
        else if (d2 < next_d2) {
          next_d2 = d2;
          next_index = i;
          next_site = site;
        }
    }
}

void main() {
    st = fragTexCoord;

    if (st.y <= render_bound) {
      discard;
    }

    // flip normals
    st.y = 1.0f-st.y;
    st.x -= scroll_shift;

    min_d2 = 100.0f;
    next_d2 = 100.0f;
    min_index = -1;
    next_index = -1;
    min_site = st;
    next_site = st;

    vec2 cell_pos = (st - grid_origin) / cell_size;
    ivec2 cell = clamp(ivec2(floor(cell_pos)), ivec2(0), ivec2(grid_width - 1, grid_height - 1));
    // how far the pixel is from the edge of its own cell, the least distance to any cell outside it
    vec2 in_cell = cell_pos - vec2(cell);
    float edge = max(0.0f, min(min(in_cell.x, 1.0f - in_cell.x), min(in_cell.y, 1.0f - in_cell.y)));
    edge *= cell_size;

    // search rings of cells outwards, from the first one with a site in it, until no unvisited site can beat
    // the second nearest
    int max_ring = max(grid_width, grid_height);
    for (int ring = int(texelFetch(cell_data, cell, 0).z); ring <= max_ring; ring++) {
        if (ring == 0) {
          visit(cell);
        }
        else {
          // the ring is walked from the middle of its sides to the corners, so once a step's cells are past the
          // second nearest, the rest of the ring is too
          float side = float(ring - 1) * cell_size + edge;
          for (int t = 0; t <= ring; t++) {
              float along = t > 0 ? float(t - 1) * cell_size + edge : 0.0f;
              if (side * side + along * along >= next_d2) {
                break;
              }
              visit(cell + ivec2(ring, t));
              visit(cell + ivec2(-ring, t));
              if (t > 0) {
                visit(cell + ivec2(ring, -t));
                visit(cell + ivec2(-ring, -t));
              }
              if (t < ring) {
                visit(cell + ivec2(t, ring));
                visit(cell + ivec2(t, -ring));
                if (t > 0) {
                  visit(cell + ivec2(-t, ring));
                  visit(cell + ivec2(-t, -ring));
                }
              }
          }
        }
        float reach = float(ring) * cell_size + edge;
        if (next_d2 <= reach * reach) {
          break;
        }
    }

    float min_dist = sqrt(min_d2);
    float min_dist_next = sqrt(next_d2);
    // kept finite on the site itself, so the smoothing below stays defined around it
    float ratio = min(min_dist_next / max(min_dist, 1e-6f), 1000.0f);

    vec4 site_col = min_index < 0 ? vec4(bg_color, 0.0f) : texelFetch(site_color, site_texel(min_index), 0);
    vec4 next_col = next_index < 0 ? site_col : texelFetch(site_color, site_texel(next_index), 0);
    vec3 color = site_col.rgb;
    float level = site_col.a;

    float sepRatio = 1.03;

    const float addSep = 0.07f;
    float addRatio = 1.0-clamp(min_dist*100, 0.0f, 1.0f);
    sepRatio += addSep*addRatio;

    // edges are smoothed from exact distances rather than screen derivatives, which change with how the 2x2
    // pixel blocks fall on the cells and made thin borders flicker as the notes scroll
    vec2 to_min = (st - min_site) / max(min_dist, 1e-6f);
    vec2 to_next = (st - next_site) / max(min_dist_next, 1e-6f);
    // how fast ratio - sepRatio grows per pixel, sepRatio itself rising towards the site
    vec2 grow = (to_next - ratio * to_min) / max(min_dist, 1e-6f);
    if (min_dist < 0.01f) {
      grow += addSep * 100.0f * to_min;
    }
    float band_px = (ratio - sepRatio) / max(length(grow / screen_size), 1e-6f);
    // distance to the border between the two cells, a straight line halfway between their sites
    float gap_px = length((next_site - min_site) / screen_size);
    float border_px = next_index < 0 ? 1e6f : (next_d2 - min_d2) / max(2.0f * gap_px, 1e-12f);

    // both sites are equally near on the cell border, so the two colors meet halfway there
    float shared = 0.5f * (1.0f - smoothstep(0.0f, 1.0f, border_px));
    color = mix(color, next_col.rgb, shared);
    level = mix(level, next_col.a, shared);

    // cells are tinted around their note, and lit ones all over
    float site_px = length((st - min_site) * screen_size);
    float tint = 0.05f + 0.22f * exp(-site_px / 70.0f);
    tint += level * (0.14f + 0.4f * exp(-site_px / 160.0f));

    // the separator is like colored glass, clearer away from the border
    float inside = clamp((sepRatio - ratio) / (sepRatio - 1.0f), 0.0f, 1.0f);
    float glass = mix(mix(0.3f, 0.6f, level), mix(0.66f, 0.95f, level), inside * inside);
    tint = max(tint, glass * smoothstep(-0.5f, 0.5f, -band_px));

    // never thinner than a pixel, so narrow borders stay solid lines instead of fading out
    float line = 1.0f - smoothstep(0.35f, 1.1f, border_px);
    tint = max(tint, mix(0.75f, 1.0f, level) * line);

    // far from any note, cells fade into the background
    tint *= 1.0f - 0.85f * smoothstep(0.0f, 0.65f, min_dist);
    finalColor = vec4(mix(bg_color, color, tint), 1.0f);
}
