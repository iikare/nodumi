#pragma once

#include <vector>

#include "color.h"

using std::pair;
using std::vector;

void invertColorScheme(colorRGB& bg, colorRGB& line, vector<colorRGB>& on, vector<colorRGB>& off);

void cycleColorScheme(vector<colorRGB>& on, vector<colorRGB>& off);

void getColorScheme(int n, vector<colorRGB>& colorVecA, vector<colorRGB>& colorVecB,
                    const vector<pair<int, double>>& weight = {});

// gives each track the color of its rank, where order lists tracks by rank
void order_colors(vector<colorRGB>& colors, const vector<pair<int, double>>& order);

// n colors in a loop around the hues of some others, each close to the next
vector<colorRGB> make_color_loop(int n, const vector<colorRGB>& around, bool on_dark);

// n soft colors in a loop around all hues, with pale yellows and rich blues, which stay clean when darkened
vector<colorRGB> make_soft_loop(int n, bool is_lit, bool on_dark);

// n colors in a loop that starts at the first of some others and passes near the rest
vector<colorRGB> join_colors(int n, const vector<colorRGB>& colors, bool on_dark);
