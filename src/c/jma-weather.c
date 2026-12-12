#include <pebble.h>

// JMA Weather Toyama - watchface (Flint / Pebble 2 Duo, 144x168)
// Shows the official JMA forecast for Toyama (eastern area):
// time, date, today's weather icon + max temp, precipitation probability
// for the current and next 6-hour blocks, and tomorrow's outlook.

static Window *s_window;
static TextLayer *s_time_layer;
static TextLayer *s_date_layer;
static TextLayer *s_temp_layer;
static TextLayer *s_range_layer;
static TextLayer *s_pop_layer;
static Layer *s_tomorrow_layer;
static TextLayer *s_tmrpop_layer;
static TextLayer *s_popnum_layer;
static int s_popnum_y = 97;
static int s_tmrpop_y = 131;
static int s_dx = 0;
static int s_w = 144;
static TextLayer *s_loc_layer;
static Layer *s_icon_layer;
static char s_loc[28] = "";
static char s_loc_jp[24] = "";
static char s_area[44] = "";
static char s_area_jp[44] = "";
static int s_lang = 0; // 0 = English, 1 = Japanese
static int s_invert = 0; // 0 = black on white, 1 = white on black
static GColor fg_color(void) { return s_invert ? GColorWhite : GColorBlack; }
static GColor bg_color(void) { return s_invert ? GColorBlack : GColorWhite; }
static GFont s_font_jp14;
static GFont s_font_jp18;
static GFont s_font_jp16;
static GFont s_font_num16;
static GFont s_font_num20;

static int s_code_today = -1;
static int s_code_tomorrow = -1;
static int s_max_today = -999;
static int s_min_today = -999;
static int s_min_tomorrow = -999;
static int s_max_tomorrow = -999;
static int s_pop_now = -1;
static char s_blockstr[24] = "";
static char s_blockstr_tmr[24] = "";
static int s_pop_next = -1;
static int s_pop_tomorrow = -1;
static int s_cur_temp = -999;
static int s_cat2_tomorrow = -1; // secondary weather category of a combined forecast
static int s_cat2_today = -1;

enum {
  PERSIST_CODE_TODAY = 1,
  PERSIST_CODE_TOMORROW,
  PERSIST_MAX_TODAY,
  PERSIST_MIN_TOMORROW,
  PERSIST_MAX_TOMORROW,
  PERSIST_POP_NOW,
  PERSIST_POP_NEXT,
  PERSIST_LOCSTR,
  PERSIST_MIN_TODAY,
  PERSIST_LANG,
  PERSIST_LOC_JP,
  PERSIST_AREA,
  PERSIST_AREA_JP,
  PERSIST_INVERT,
  PERSIST_POP_TOMORROW,
  PERSIST_CUR_TEMP,
  PERSIST_CAT2_TOMORROW,
  PERSIST_CAT2_TODAY,
  PERSIST_BLOCKSTR,
  PERSIST_BLOCKSTR_TMR
};

// Weather category from a JMA weather code: 1xx clear, 2xx cloudy,
// 3xx rain, 4xx snow. Codes 340/361/371 are the "snow or rain"
// family and sit in the 3xx range, but their telop leads with snow,
// so show them as snow.
static int weather_category(int code) {
  if (code < 0) return -1;
  if (code == 340 || code == 361 || code == 371) return 4;
  return code / 100;
}

// Umbrella mark for rain (TV weather-mark style). (cx, cy) is the
// canopy centre; r is the canopy radius.
static void draw_umbrella(GContext *ctx, int cx, int cy, int r) {
  graphics_context_set_fill_color(ctx, fg_color());
  graphics_context_set_stroke_color(ctx, fg_color());
  for (int dy = -r; dy <= 0; dy++) {
    int hw = 0;
    while ((hw + 1) * (hw + 1) + dy * dy <= r * r) hw++;
    graphics_fill_rect(ctx, GRect(cx - hw, cy + dy, hw * 2 + 1, 1), 0, GCornerNone);
  }
  graphics_draw_line(ctx, GPoint(cx, cy - r), GPoint(cx, cy - r - 3));
  graphics_draw_line(ctx, GPoint(cx, cy), GPoint(cx, cy + r));
  graphics_draw_line(ctx, GPoint(cx, cy + r),
                     GPoint(cx - r / 3, cy + r));
  graphics_draw_line(ctx, GPoint(cx - r / 3, cy + r),
                     GPoint(cx - r / 3, cy + r * 3 / 4));
}



// Snowflake mark in the style of the JMA weather symbols: six arms
// with two pairs of branches each.
static void draw_snowflake(GContext *ctx, int cx, int cy, int r) {
  graphics_context_set_stroke_color(ctx, fg_color());
  graphics_context_set_stroke_width(ctx, r >= 12 ? 2 : 1);
  int ux[6] = {0, 87, 87, 0, -87, -87};
  int uy[6] = {-100, -50, 50, 100, 50, -50};
  for (int i = 0; i < 6; i++) {
    int ex = cx + ux[i] * r / 100, ey = cy + uy[i] * r / 100;
    graphics_draw_line(ctx, GPoint(cx, cy), GPoint(ex, ey));
    int ts[2] = {52, 78};
    for (int k = 0; k < 2; k++) {
      int bx = cx + ux[i] * r * ts[k] / 10000;
      int by = cy + uy[i] * r * ts[k] / 10000;
      int bl = r * (k == 0 ? 30 : 20) / 100;
      int px = -uy[i], py = ux[i];
      graphics_draw_line(ctx, GPoint(bx, by),
        GPoint(bx + (ux[i] * 82 + px * 57) * bl / 10000,
               by + (uy[i] * 82 + py * 57) * bl / 10000));
      graphics_draw_line(ctx, GPoint(bx, by),
        GPoint(bx + (ux[i] * 82 - px * 57) * bl / 10000,
               by + (uy[i] * 82 - py * 57) * bl / 10000));
    }
  }
  // Small hollow centre like the symbol chart's flake.
  int cr = r / 6 > 1 ? r / 6 : 1;
  graphics_context_set_fill_color(ctx, bg_color());
  graphics_fill_circle(ctx, GPoint(cx, cy), cr);
  graphics_draw_circle(ctx, GPoint(cx, cy), cr);
}

static void draw_cloud_s(GContext *ctx, int cx, int cy, int s) {
  graphics_fill_circle(ctx, GPoint(cx - 12 * s / 10, cy + 2 * s / 10), 9 * s / 10);
  graphics_fill_circle(ctx, GPoint(cx + 1 * s / 10, cy - 3 * s / 10), 12 * s / 10);
  graphics_fill_circle(ctx, GPoint(cx + 13 * s / 10, cy + 2 * s / 10), 9 * s / 10);
  graphics_fill_rect(ctx, GRect(cx - 12 * s / 10, cy + 2 * s / 10,
                                34 * s / 10, 8 * s / 10), 0, GCornerNone);
}

// Scalable weather icon; s is the size in tenths (10 = the size of
// draw_weather_icon). Used for the two-icon "nochi" layout.
static void draw_weather_icon_s(GContext *ctx, int cx, int cy, int cat, int s) {
  graphics_context_set_fill_color(ctx, fg_color());
  graphics_context_set_stroke_color(ctx, fg_color());
  graphics_context_set_stroke_width(ctx, 2);
  switch (cat) {
    case 1: { // sun
      graphics_fill_circle(ctx, GPoint(cx, cy), 10 * s / 10);
      for (int i = 0; i < 8; i++) {
        int dx = 0, dy = 0;
        if (i == 0) { dx = 0; dy = -1; } else if (i == 1) { dx = 1; dy = -1; }
        else if (i == 2) { dx = 1; dy = 0; } else if (i == 3) { dx = 1; dy = 1; }
        else if (i == 4) { dx = 0; dy = 1; } else if (i == 5) { dx = -1; dy = 1; }
        else if (i == 6) { dx = -1; dy = 0; } else { dx = -1; dy = -1; }
        int reach = (dx != 0 && dy != 0) ? 18 * s / 10 : 20 * s / 10;
        graphics_draw_line(ctx,
          GPoint(cx + dx * 14 * s / 10, cy + dy * 14 * s / 10),
          GPoint(cx + dx * reach, cy + dy * reach));
      }
      break;
    }
    case 2: // cloudy
      draw_cloud_s(ctx, cx, cy, 10 * s / 10);
      break;
    case 3: // rain: umbrella
      draw_umbrella(ctx, cx, cy - 3 * s / 10, 18 * s / 10);
      break;
    case 4: // snow: snowman
      draw_snowflake(ctx, cx, cy, 19 * s / 10);
      break;
    default:
      draw_cloud_s(ctx, cx, cy, 10 * s / 10);
      break;
  }
}

// Decode the secondary-weather value sent by the phone side:
// category * 2 + (1 when the change is a "nochi" change).
static int cat2_of(int raw) { return raw > 0 ? raw / 2 : -1; }
static int nochi_of(int raw) { return raw > 0 && (raw % 2) == 1; }

// Small weather icon drawn into an ~18px slot, category 1..4.
static void draw_mini_icon(GContext *ctx, int cx, int cy, int cat) {
  graphics_context_set_fill_color(ctx, fg_color());
  graphics_context_set_stroke_color(ctx, fg_color());
  graphics_context_set_stroke_width(ctx, 1);
  if (cat == 1) { // sun
    graphics_fill_circle(ctx, GPoint(cx, cy), 3);
    for (int i = 0; i < 8; i++) {
      int dx = 0, dy = 0;
      if (i == 0) { dx = 0; dy = -1; } else if (i == 1) { dx = 1; dy = -1; }
      else if (i == 2) { dx = 1; dy = 0; } else if (i == 3) { dx = 1; dy = 1; }
      else if (i == 4) { dx = 0; dy = 1; } else if (i == 5) { dx = -1; dy = 1; }
      else if (i == 6) { dx = -1; dy = 0; } else { dx = -1; dy = -1; }
      int reach = (dx != 0 && dy != 0) ? 6 : 7;
      graphics_draw_line(ctx, GPoint(cx + dx * 4, cy + dy * 4),
                         GPoint(cx + dx * reach, cy + dy * reach));
    }
    return;
  }
  if (cat == 3) { // rain: umbrella
    draw_umbrella(ctx, cx, cy - 1, 6);
    return;
  }
  if (cat == 4) { // snow: snowman
    draw_snowflake(ctx, cx, cy, 7);
    return;
  }
  graphics_fill_circle(ctx, GPoint(cx - 4, cy + 1), 2);
  graphics_fill_circle(ctx, GPoint(cx, cy - 2), 3);
  graphics_fill_circle(ctx, GPoint(cx + 4, cy + 1), 2);
  graphics_fill_rect(ctx, GRect(cx - 4, cy + 1, 9, 3), 0, GCornerNone);
}

// Tiny secondary-weather glyph for the tomorrow line, drawn at the
// lower right of the main mini icon (one combined weather mark).
static void draw_mini_badge(GContext *ctx, int cx, int cy, int cat) {
  graphics_context_set_fill_color(ctx, fg_color());
  graphics_context_set_stroke_color(ctx, fg_color());
  graphics_context_set_stroke_width(ctx, 1);
  switch (cat) {
    case 1: // sun
      graphics_fill_circle(ctx, GPoint(cx, cy), 3);
      graphics_draw_line(ctx, GPoint(cx, cy - 5), GPoint(cx, cy - 4));
      graphics_draw_line(ctx, GPoint(cx, cy + 4), GPoint(cx, cy + 5));
      graphics_draw_line(ctx, GPoint(cx - 5, cy), GPoint(cx - 4, cy));
      graphics_draw_line(ctx, GPoint(cx + 4, cy), GPoint(cx + 5, cy));
      graphics_draw_line(ctx, GPoint(cx - 4, cy - 4), GPoint(cx - 3, cy - 3));
      graphics_draw_line(ctx, GPoint(cx + 3, cy - 3), GPoint(cx + 4, cy - 4));
      graphics_draw_line(ctx, GPoint(cx - 4, cy + 4), GPoint(cx - 3, cy + 3));
      graphics_draw_line(ctx, GPoint(cx + 3, cy + 3), GPoint(cx + 4, cy + 4));
      break;
    case 2: // cloud
      graphics_fill_circle(ctx, GPoint(cx - 4, cy + 1), 2);
      graphics_fill_circle(ctx, GPoint(cx, cy - 2), 3);
      graphics_fill_circle(ctx, GPoint(cx + 4, cy + 1), 2);
      graphics_fill_rect(ctx, GRect(cx - 4, cy + 1, 9, 3), 0, GCornerNone);
      break;
    case 3: // rain: tiny umbrella
      draw_umbrella(ctx, cx, cy - 1, 5);
      break;
    case 4: // snow: tiny snowman
      draw_snowflake(ctx, cx, cy, 5);
      break;
    default:
      break;
  }
}

// Tomorrow line: "TMR " / "明日" + weather icon(s) + temps / POP.
// A small badge at the icon's lower right shows the secondary weather
// of a combined forecast, e.g. cloudy with rain later.
static void tomorrow_update_proc(Layer *layer, GContext *ctx) {
  GRect bounds = layer_get_bounds(layer);
  int w = bounds.size.w;
  graphics_context_set_text_color(ctx, fg_color());

  char prefix[12];
  char suffix[24];
  snprintf(prefix, sizeof(prefix), "%s", s_lang == 1 ? "明日" : "TMR ");
  suffix[0] = '\0';
  int cat = weather_category(s_code_tomorrow);
  if (cat >= 1) {
    if (s_min_tomorrow > -999 && s_max_tomorrow > -999) {
      snprintf(suffix, sizeof(suffix), " %d/%dC", s_min_tomorrow, s_max_tomorrow);
    } else if (s_pop_tomorrow >= 0) {
      snprintf(suffix, sizeof(suffix), " %d%%", s_pop_tomorrow);
    }
  } else {
    snprintf(suffix, sizeof(suffix), " --");
  }
  int cat2 = cat2_of(s_cat2_tomorrow);
  int two = (cat >= 1 && cat2 >= 1 && cat2 != cat);
  int nochi = two && nochi_of(s_cat2_tomorrow);
  int icon_w = (cat >= 1) ? (nochi ? 34 : (two ? 28 : 18)) : 0;

  GFont font = (s_lang == 1) ? s_font_jp14
                             : fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD);
  GFont sfont = s_font_num20;
  GSize psz = graphics_text_layout_get_content_size(
      prefix, font, GRect(0, 0, 300, 26), GTextOverflowModeFill,
      GTextAlignmentLeft);
  GSize ssz = graphics_text_layout_get_content_size(
      suffix, sfont, GRect(0, 0, 300, 26), GTextOverflowModeFill,
      GTextAlignmentLeft);
  int total = psz.w + icon_w + ssz.w;
  // The generated JP font renders slightly wider than its measured size,
  // so keep a bigger safety margin in Japanese.
  int margin = (s_lang == 1) ? 12 : 4;
  if (total > w - margin) {
    font = (s_lang == 1) ? s_font_jp14
                         : fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD);
    sfont = s_font_num16;
    psz = graphics_text_layout_get_content_size(
        prefix, font, GRect(0, 0, 300, 26), GTextOverflowModeFill,
        GTextAlignmentLeft);
    ssz = graphics_text_layout_get_content_size(
        suffix, sfont, GRect(0, 0, 300, 26), GTextOverflowModeFill,
        GTextAlignmentLeft);
    total = psz.w + icon_w + ssz.w;
    // Still too wide with two icons: drop tomorrow's POP, keep the temps.
    if (total > w - margin && two && s_min_tomorrow > -999 &&
        s_max_tomorrow > -999 && s_pop_tomorrow >= 0) {
      snprintf(suffix, sizeof(suffix), " %d/%dC",
               s_min_tomorrow, s_max_tomorrow);
      ssz = graphics_text_layout_get_content_size(
          suffix, sfont, GRect(0, 0, 300, 26), GTextOverflowModeFill,
          GTextAlignmentLeft);
      total = psz.w + icon_w + ssz.w;
    }
  }
  int x = 0;
  int ty = (s_lang == 1) ? 2 : 1;
  // The JP font's glyphs sit higher in their box than the Arial
  // digits beside them; nudge the prefix down 1px in Japanese so
  // the visual centers line up (pixel-measured).
  int pty = ty + ((s_lang == 1) ? 1 : 0);
  graphics_draw_text(ctx, prefix, font, GRect(x, pty, psz.w + 4, 24),
                     GTextOverflowModeFill, GTextAlignmentLeft, NULL);
  x += psz.w;
  if (cat >= 1) {
    if (nochi) {
      draw_mini_icon(ctx, x + 8, 11, cat);
      graphics_context_set_stroke_color(ctx, fg_color());
      graphics_context_set_stroke_width(ctx, 1);
      graphics_draw_line(ctx, GPoint(x + 17, 18), GPoint(x + 20, 8));
      draw_mini_icon(ctx, x + 27, 15, cat2);
      x += 34;
    } else if (two) {
      draw_mini_icon(ctx, x + 9, 13, cat);
      draw_mini_badge(ctx, x + 22, 16, cat2);
      x += 28;
    } else {
      draw_mini_icon(ctx, x + 9, 13, cat);
      x += 18;
    }
  }
  if (suffix[0]) {
    graphics_draw_text(ctx, suffix, sfont, GRect(x, ty - 3, w - x, 24),
                       GTextOverflowModeFill, GTextAlignmentLeft, NULL);
  }
}

static void draw_cloud(GContext *ctx, int cx, int cy) {
  graphics_fill_circle(ctx, GPoint(cx - 12, cy + 2), 9);
  graphics_fill_circle(ctx, GPoint(cx + 1, cy - 3), 12);
  graphics_fill_circle(ctx, GPoint(cx + 13, cy + 2), 9);
  graphics_fill_rect(ctx, GRect(cx - 12, cy + 2, 34, 8), 0, GCornerNone);
}

static void draw_weather_icon(GContext *ctx, int cx, int cy, int cat) {
  switch (cat) {
    case 1: { // sun
      graphics_fill_circle(ctx, GPoint(cx, cy), 10);
      for (int i = 0; i < 8; i++) {
        int dx = 0, dy = 0;
        if (i == 0) { dx = 0; dy = -1; } else if (i == 1) { dx = 1; dy = -1; }
        else if (i == 2) { dx = 1; dy = 0; } else if (i == 3) { dx = 1; dy = 1; }
        else if (i == 4) { dx = 0; dy = 1; } else if (i == 5) { dx = -1; dy = 1; }
        else if (i == 6) { dx = -1; dy = 0; } else { dx = -1; dy = -1; }
        int reach = (dx != 0 && dy != 0) ? 17 : 19;
        graphics_draw_line(ctx,
          GPoint(cx + dx * 13, cy + dy * 13),
          GPoint(cx + dx * reach, cy + dy * reach));
      }
      break;
    }
    case 2: // cloudy
      draw_cloud(ctx, cx, cy);
      break;
    case 3: // rain: umbrella
      draw_umbrella(ctx, cx, cy + 2, 18);
      break;
    case 4: // snow: snowman
      draw_snowflake(ctx, cx, cy, 19);
      break;
    default: // no data yet: plain cloud as a placeholder
      draw_cloud(ctx, cx, cy);
      break;
  }
}

// Small secondary-weather glyph, drawn at the lower right of the main
// icon so a combined forecast (e.g. cloudy with rain later) reads as
// one weather mark, TV-style.
static void draw_badge_icon(GContext *ctx, int cx, int cy, int cat) {
  graphics_context_set_fill_color(ctx, fg_color());
  graphics_context_set_stroke_color(ctx, fg_color());
  graphics_context_set_stroke_width(ctx, 1);
  switch (cat) {
    case 1: // sun
      graphics_fill_circle(ctx, GPoint(cx, cy), 5);
      for (int i = 0; i < 8; i++) {
        int dx = 0, dy = 0;
        if (i == 0) { dx = 0; dy = -1; } else if (i == 1) { dx = 1; dy = -1; }
        else if (i == 2) { dx = 1; dy = 0; } else if (i == 3) { dx = 1; dy = 1; }
        else if (i == 4) { dx = 0; dy = 1; } else if (i == 5) { dx = -1; dy = 1; }
        else if (i == 6) { dx = -1; dy = 0; } else { dx = -1; dy = -1; }
        graphics_draw_line(ctx, GPoint(cx + dx * 8, cy + dy * 8),
                           GPoint(cx + dx * 11, cy + dy * 11));
      }
      break;
    case 2: // cloud
      graphics_fill_circle(ctx, GPoint(cx - 8, cy + 2), 4);
      graphics_fill_circle(ctx, GPoint(cx, cy - 3), 6);
      graphics_fill_circle(ctx, GPoint(cx + 8, cy + 2), 4);
      graphics_fill_rect(ctx, GRect(cx - 8, cy + 2, 17, 5), 0, GCornerNone);
      break;
    case 3: // rain: umbrella
      draw_umbrella(ctx, cx, cy - 1, 11);
      break;
    case 4: // snow: snowflake
      draw_snowflake(ctx, cx, cy, 12);
      break;
    default:
      break;
  }
}

static void icon_update_proc(Layer *layer, GContext *ctx) {
  GRect bounds = layer_get_bounds(layer);
  int cx = bounds.size.w / 2;
  // Icons sit 3px lower than before: at -4 the sun/rain/snow
  // tops nearly touched the date line above (0-1px gap).
  int cy = bounds.size.h / 2 - 4;
  graphics_context_set_fill_color(ctx, fg_color());
  graphics_context_set_stroke_color(ctx, fg_color());
  graphics_context_set_stroke_width(ctx, 2);

  int cat = weather_category(s_code_today);
  int cat2 = cat2_of(s_cat2_today);
  if (cat >= 1 && cat2 >= 1 && cat2 != cat && nochi_of(s_cat2_today)) {
    // "Nochi": two icons separated by a "/" (the classic JMA notation).
    draw_weather_icon_s(ctx, 20, 15, cat, 7);
    draw_weather_icon_s(ctx, 60, 23, cat2, 7);
    graphics_context_set_stroke_color(ctx, fg_color());
    graphics_context_set_stroke_width(ctx, 2);
    graphics_draw_line(ctx, GPoint(37, 27), GPoint(45, 11));
  } else if (cat >= 1 && cat2 >= 1 && cat2 != cat) {
    // "Tokidoki / ichiji": one combined mark with a badge.
    draw_weather_icon(ctx, cx - 15, cy, cat);
    draw_badge_icon(ctx, cx + 21, cy + 11, cat2);
  } else {
    draw_weather_icon(ctx, cx, cy, cat);
  }
}

static void update_weather_display(void) {
  window_set_background_color(s_window, bg_color());
  text_layer_set_text_color(s_time_layer, fg_color());
  text_layer_set_text_color(s_date_layer, fg_color());
  text_layer_set_text_color(s_temp_layer, fg_color());
  text_layer_set_text_color(s_range_layer, fg_color());
  text_layer_set_text_color(s_pop_layer, fg_color());
  text_layer_set_text_color(s_loc_layer, fg_color());
  text_layer_set_text_color(s_tmrpop_layer, fg_color());
  text_layer_set_text_color(s_popnum_layer, fg_color());
  layer_mark_dirty(s_icon_layer);
  layer_mark_dirty(s_tomorrow_layer);
  static char temp_buf[16];
  static char pop_buf[32];

  if (s_cur_temp > -999) {
    snprintf(temp_buf, sizeof(temp_buf), "%dC", s_cur_temp);
  } else if (s_max_today > -999) {
    snprintf(temp_buf, sizeof(temp_buf), "%dC", s_max_today);
  } else {
    snprintf(temp_buf, sizeof(temp_buf), "--C");
  }
  text_layer_set_text(s_temp_layer, temp_buf);

  static char range_buf[16];
  if (s_min_today > -999 && s_max_today > -999) {
    snprintf(range_buf, sizeof(range_buf), "%d/%dC", s_min_today, s_max_today);
  } else if (s_max_today > -999) {
    snprintf(range_buf, sizeof(range_buf), "--/%dC", s_max_today);
  } else {
    snprintf(range_buf, sizeof(range_buf), "--/--C");
  }
  {
    GFont rf = fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD);
    GSize rw = graphics_text_layout_get_content_size(
        range_buf, rf, GRect(0, 0, 300, 20), GTextOverflowModeFill,
        GTextAlignmentLeft);
    text_layer_set_font(s_range_layer,
                        rw.w <= 54 ? rf
                                   : fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD));
  }
  text_layer_set_text(s_range_layer, range_buf);

  // Label at the left of the numbers (JP14, the size of the
  // tomorrow prefix), numbers in the unified 18pt bold.
  int num_x = (s_lang == 1) ? 31 : 38;
  text_layer_set_font(s_pop_layer,
                      s_lang == 1 ? s_font_jp14
                                  : fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD));
  text_layer_set_text(s_pop_layer, s_lang == 1 ? "降水" : "POP");
  {
    // The JP font's glyphs sit higher in their box than the Arial
    // digits beside them; drop the label 4px in Japanese so the
    // visual centers line up.
    GRect lf = layer_get_frame(text_layer_get_layer(s_pop_layer));
    lf.origin.y = s_popnum_y + ((s_lang == 1) ? 4 : 0);
    layer_set_frame(text_layer_get_layer(s_pop_layer), lf);
  }
  const char *num_str;
  static char popnum_buf[32];
  if (s_blockstr[0]) {
    snprintf(popnum_buf, sizeof(popnum_buf), "%s%%", s_blockstr);
    num_str = popnum_buf;
  } else if (s_pop_now >= 0 && s_pop_next >= 0) {
    snprintf(popnum_buf, sizeof(popnum_buf), "%d%%>%d%%", s_pop_now, s_pop_next);
    num_str = popnum_buf;
  } else if (s_pop_now >= 0) {
    snprintf(popnum_buf, sizeof(popnum_buf), "%d%%", s_pop_now);
    num_str = popnum_buf;
  } else {
    num_str = "--%";
  }
  {
    GFont pf = s_font_num20;
    GSize nw = graphics_text_layout_get_content_size(
        num_str, pf, GRect(0, 0, 300, 26), GTextOverflowModeFill,
        GTextAlignmentLeft);
    if (num_x + s_dx + nw.w > s_w - 1) pf = s_font_num16;
    GRect nf = layer_get_frame(text_layer_get_layer(s_popnum_layer));
    nf.origin.y = s_popnum_y;
    nf.origin.x = num_x + s_dx;
    nf.size.w = s_w - s_dx - num_x;
    nf.size.h = 26;
    layer_set_frame(text_layer_get_layer(s_popnum_layer), nf);
    text_layer_set_font(s_popnum_layer, pf);
    text_layer_set_text(s_popnum_layer, num_str);
  }

  static char tmrpop_buf[32];
  if (s_blockstr_tmr[0]) {
    // No label on this line: its head aligns with the tomorrow icons
    // above, i.e. it starts where the prefix label's width ends.
    GFont pfont = (s_lang == 1) ? s_font_jp14
                                : fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD);
    GSize psz2 = graphics_text_layout_get_content_size(
        s_lang == 1 ? "明日" : "TMR ", pfont, GRect(0, 0, 300, 26),
        GTextOverflowModeFill, GTextAlignmentLeft);
    GRect fr = layer_get_frame(text_layer_get_layer(s_tmrpop_layer));
    fr.origin.x = psz2.w + s_dx;
    fr.origin.y = s_tmrpop_y;
    layer_set_frame(text_layer_get_layer(s_tmrpop_layer), fr);
    snprintf(tmrpop_buf, sizeof(tmrpop_buf), "%s%%", s_blockstr_tmr);
    // Big font when it fits at the icon indent, smaller when long.
    GFont tfont = s_font_num20;
    {
      GSize tw = graphics_text_layout_get_content_size(
          tmrpop_buf, tfont, GRect(0, 0, 300, 26), GTextOverflowModeFill,
          GTextAlignmentLeft);
      GRect fr0 = layer_get_frame(text_layer_get_layer(s_tmrpop_layer));
      if (fr0.origin.x + tw.w > s_w - 1) {
        tfont = s_font_num16;
      }
    }
    text_layer_set_font(s_tmrpop_layer, tfont);
    text_layer_set_text(s_tmrpop_layer, tmrpop_buf);
    {
      // If the line would run past the right edge (e.g. all values are
      // 100), shift its head left so nothing is truncated.
      GFont tf = tfont;
      GSize tsz = graphics_text_layout_get_content_size(
          tmrpop_buf, tf, GRect(0, 0, 300, 26), GTextOverflowModeFill,
          GTextAlignmentLeft);
      GRect fr2 = layer_get_frame(text_layer_get_layer(s_tmrpop_layer));
      int maxx = (int)fr2.size.w - tsz.w - 1;
      if (maxx < 0) maxx = 0;
      if (fr2.origin.x > maxx) {
        fr2.origin.x = maxx;
        layer_set_frame(text_layer_get_layer(s_tmrpop_layer), fr2);
      }
    }
  } else {
    text_layer_set_text(s_tmrpop_layer, "");
  }

  if (s_lang == 1) {
    text_layer_set_font(s_loc_layer, s_font_jp14);
    text_layer_set_text(s_loc_layer, s_area_jp[0] ? s_area_jp :
                        (s_loc_jp[0] ? s_loc_jp : "現在地"));
  } else {
    text_layer_set_font(s_loc_layer, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD));
    text_layer_set_text(s_loc_layer, s_area[0] ? s_area :
                        (s_loc[0] ? s_loc : "GPS"));
  }

  layer_mark_dirty(s_icon_layer);
}

static void request_weather(void) {
  DictionaryIterator *iter;
  AppMessageResult result = app_message_outbox_begin(&iter);
  if (result != APP_MSG_OK) return;
  dict_write_int(iter, MESSAGE_KEY_REQUEST, &(int){1}, sizeof(int), true);
  app_message_outbox_send();
}

static void inbox_received_handler(DictionaryIterator *iter, void *context) {
  Tuple *t;
  if ((t = dict_find(iter, MESSAGE_KEY_CODE_TODAY))) s_code_today = t->value->int32;
  if ((t = dict_find(iter, MESSAGE_KEY_CODE_TOMORROW))) s_code_tomorrow = t->value->int32;
  if ((t = dict_find(iter, MESSAGE_KEY_MAX_TODAY))) s_max_today = t->value->int32;
  if ((t = dict_find(iter, MESSAGE_KEY_MIN_TODAY))) s_min_today = t->value->int32;
  if ((t = dict_find(iter, MESSAGE_KEY_MIN_TOMORROW))) s_min_tomorrow = t->value->int32;
  if ((t = dict_find(iter, MESSAGE_KEY_MAX_TOMORROW))) s_max_tomorrow = t->value->int32;
  if ((t = dict_find(iter, MESSAGE_KEY_POP_NOW))) s_pop_now = t->value->int32;
  if ((t = dict_find(iter, MESSAGE_KEY_BLOCKSTR))) snprintf(s_blockstr, sizeof(s_blockstr), "%s", t->value->cstring);
  if ((t = dict_find(iter, MESSAGE_KEY_BLOCKSTR_TMR))) snprintf(s_blockstr_tmr, sizeof(s_blockstr_tmr), "%s", t->value->cstring);
  if ((t = dict_find(iter, MESSAGE_KEY_POP_NEXT))) s_pop_next = t->value->int32;
  if ((t = dict_find(iter, MESSAGE_KEY_POP_TOMORROW))) s_pop_tomorrow = t->value->int32;
  if ((t = dict_find(iter, MESSAGE_KEY_CUR_TEMP))) s_cur_temp = t->value->int32;
  if ((t = dict_find(iter, MESSAGE_KEY_CAT2_TOMORROW))) s_cat2_tomorrow = t->value->int32;
  if ((t = dict_find(iter, MESSAGE_KEY_CAT2_TODAY))) s_cat2_today = t->value->int32;
  if ((t = dict_find(iter, MESSAGE_KEY_LOCSTR))) {
    snprintf(s_loc, sizeof(s_loc), "%s", t->value->cstring);
  }
  if ((t = dict_find(iter, MESSAGE_KEY_LOCSTR_JP))) {
    snprintf(s_loc_jp, sizeof(s_loc_jp), "%s", t->value->cstring);
  }
  if ((t = dict_find(iter, MESSAGE_KEY_LANG))) s_lang = t->value->int32;

  persist_write_int(PERSIST_LANG, s_lang);
  if ((t = dict_find(iter, MESSAGE_KEY_AREASTR))) {
    snprintf(s_area, sizeof(s_area), "%s", t->value->cstring);
  }
  if ((t = dict_find(iter, MESSAGE_KEY_AREASTR_JP))) {
    snprintf(s_area_jp, sizeof(s_area_jp), "%s", t->value->cstring);
  }
  if ((t = dict_find(iter, MESSAGE_KEY_INVERT))) {
    s_invert = t->value->int32;
  }
  persist_write_int(PERSIST_INVERT, s_invert);
  persist_write_string(PERSIST_AREA, s_area);
  persist_write_string(PERSIST_AREA_JP, s_area_jp);
  persist_write_string(PERSIST_LOC_JP, s_loc_jp);
  persist_write_int(PERSIST_MIN_TODAY, s_min_today);
  persist_write_string(PERSIST_LOCSTR, s_loc);
  persist_write_int(PERSIST_CODE_TODAY, s_code_today);
  persist_write_int(PERSIST_CODE_TOMORROW, s_code_tomorrow);
  persist_write_int(PERSIST_MAX_TODAY, s_max_today);
  persist_write_int(PERSIST_MIN_TOMORROW, s_min_tomorrow);
  persist_write_int(PERSIST_MAX_TOMORROW, s_max_tomorrow);
  persist_write_int(PERSIST_POP_NOW, s_pop_now);
  persist_write_string(PERSIST_BLOCKSTR, s_blockstr);
  persist_write_string(PERSIST_BLOCKSTR_TMR, s_blockstr_tmr);
  persist_write_int(PERSIST_POP_NEXT, s_pop_next);
  persist_write_int(PERSIST_POP_TOMORROW, s_pop_tomorrow);
  persist_write_int(PERSIST_CUR_TEMP, s_cur_temp);
  persist_write_int(PERSIST_CAT2_TOMORROW, s_cat2_tomorrow);
  persist_write_int(PERSIST_CAT2_TODAY, s_cat2_today);

  update_weather_display();
}

static void update_time(void) {
  time_t now = time(NULL);
  struct tm *tick_time = localtime(&now);
  static char time_buf[8];
  static char date_buf[16];
  strftime(time_buf, sizeof(time_buf), "%H:%M", tick_time);
  text_layer_set_text(s_time_layer, time_buf);
  if (s_lang == 1) {
    static const char *WDAY_JA[7] = {"日", "月", "火", "水", "木", "金", "土"};
    text_layer_set_font(s_date_layer, s_font_jp18);
    snprintf(date_buf, sizeof(date_buf), "%02d/%02d(%s)",
             tick_time->tm_mon + 1, tick_time->tm_mday, WDAY_JA[tick_time->tm_wday]);
  } else {
    text_layer_set_font(s_date_layer, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD));
    strftime(date_buf, sizeof(date_buf), "%m/%d %a", tick_time);
  }
  text_layer_set_text(s_date_layer, date_buf);
}

static void tick_handler(struct tm *tick_time, TimeUnits units_changed) {
  update_time();
  if (tick_time->tm_min % 30 == 0) {
    request_weather();
  }
}

static void window_load(Window *window) {
  Layer *window_layer = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(window_layer);
  window_set_background_color(window, bg_color());

  int dx = (bounds.size.w - 144) / 2;
  int dy = (bounds.size.h - 168) / 2;
  s_dx = dx;
  s_w = bounds.size.w;
  s_time_layer = text_layer_create(GRect(0, dy / 2 - 7, bounds.size.w, 48));
  text_layer_set_font(s_time_layer, fonts_get_system_font(FONT_KEY_BITHAM_42_BOLD));
  text_layer_set_text_alignment(s_time_layer, GTextAlignmentCenter);
  text_layer_set_background_color(s_time_layer, GColorClear);
  layer_add_child(window_layer, text_layer_get_layer(s_time_layer));

  s_date_layer = text_layer_create(GRect(0, 38 + dy / 2, bounds.size.w, 20));
  text_layer_set_font(s_date_layer, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD));
  text_layer_set_text_alignment(s_date_layer, GTextAlignmentCenter);
  text_layer_set_background_color(s_date_layer, GColorClear);
  layer_add_child(window_layer, text_layer_get_layer(s_date_layer));

  s_icon_layer = layer_create(GRect(2 + dx, 56 + dy, 84, 44));
  layer_set_update_proc(s_icon_layer, icon_update_proc);
  layer_add_child(window_layer, s_icon_layer);

  s_temp_layer = text_layer_create(GRect(88 + dx, 52 + dy, 54, 34));
  text_layer_set_font(s_temp_layer, fonts_get_system_font(FONT_KEY_GOTHIC_28_BOLD));
  text_layer_set_text_alignment(s_temp_layer, GTextAlignmentLeft);
  text_layer_set_background_color(s_temp_layer, GColorClear);
  layer_add_child(window_layer, text_layer_get_layer(s_temp_layer));

  s_range_layer = text_layer_create(GRect(88 + dx, 78 + dy, 54, 20));
  text_layer_set_font(s_range_layer, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD));
  text_layer_set_text_alignment(s_range_layer, GTextAlignmentLeft);
  text_layer_set_background_color(s_range_layer, GColorClear);
  layer_add_child(window_layer, text_layer_get_layer(s_range_layer));

  s_pop_layer = text_layer_create(GRect(dx, 97 + dy, bounds.size.w - dx, 20));
  text_layer_set_font(s_pop_layer, fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD));
  text_layer_set_text_alignment(s_pop_layer, GTextAlignmentLeft);
  text_layer_set_background_color(s_pop_layer, GColorClear);
  layer_add_child(window_layer, text_layer_get_layer(s_pop_layer));

  s_popnum_y = 97 + dy;
  s_popnum_layer = text_layer_create(GRect(31 + dx, s_popnum_y, bounds.size.w - 31 - dx, 22));
  text_layer_set_font(s_popnum_layer, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD));
  text_layer_set_text_alignment(s_popnum_layer, GTextAlignmentLeft);
  text_layer_set_background_color(s_popnum_layer, GColorClear);
  layer_add_child(window_layer, text_layer_get_layer(s_popnum_layer));

  s_tomorrow_layer = layer_create(GRect(dx, 115 + dy, bounds.size.w - dx, 24));
  layer_set_update_proc(s_tomorrow_layer, tomorrow_update_proc);
  layer_add_child(window_layer, s_tomorrow_layer);

  s_tmrpop_y = 131 + dy;
  s_tmrpop_layer = text_layer_create(GRect(0, s_tmrpop_y, bounds.size.w, 26));
  text_layer_set_font(s_tmrpop_layer, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD));
  text_layer_set_text_alignment(s_tmrpop_layer, GTextAlignmentLeft);
  text_layer_set_background_color(s_tmrpop_layer, GColorClear);
  layer_add_child(window_layer, text_layer_get_layer(s_tmrpop_layer));

  s_loc_layer = text_layer_create(GRect(0, 152 + dy, bounds.size.w, 16));
  text_layer_set_font(s_loc_layer, fonts_get_system_font(FONT_KEY_GOTHIC_14_BOLD));
  text_layer_set_text_alignment(s_loc_layer, GTextAlignmentCenter);
  text_layer_set_background_color(s_loc_layer, GColorClear);
  layer_add_child(window_layer, text_layer_get_layer(s_loc_layer));
}

static void window_unload(Window *window) {
  text_layer_destroy(s_time_layer);
  text_layer_destroy(s_date_layer);
  text_layer_destroy(s_temp_layer);
  text_layer_destroy(s_range_layer);
  text_layer_destroy(s_pop_layer);
  text_layer_destroy(s_popnum_layer);
  layer_destroy(s_tomorrow_layer);
  text_layer_destroy(s_tmrpop_layer);
  text_layer_destroy(s_loc_layer);
  layer_destroy(s_icon_layer);
}

static void init(void) {
  s_code_today = persist_exists(PERSIST_CODE_TODAY) ? persist_read_int(PERSIST_CODE_TODAY) : -1;
  s_code_tomorrow = persist_exists(PERSIST_CODE_TOMORROW) ? persist_read_int(PERSIST_CODE_TOMORROW) : -1;
  s_max_today = persist_exists(PERSIST_MAX_TODAY) ? persist_read_int(PERSIST_MAX_TODAY) : -999;
  s_min_today = persist_exists(PERSIST_MIN_TODAY) ? persist_read_int(PERSIST_MIN_TODAY) : -999;
  s_min_tomorrow = persist_exists(PERSIST_MIN_TOMORROW) ? persist_read_int(PERSIST_MIN_TOMORROW) : -999;
  s_max_tomorrow = persist_exists(PERSIST_MAX_TOMORROW) ? persist_read_int(PERSIST_MAX_TOMORROW) : -999;
  s_pop_now = persist_exists(PERSIST_POP_NOW) ? persist_read_int(PERSIST_POP_NOW) : -1;
  if (persist_exists(PERSIST_BLOCKSTR)) persist_read_string(PERSIST_BLOCKSTR, s_blockstr, sizeof(s_blockstr));
  if (persist_exists(PERSIST_BLOCKSTR_TMR)) persist_read_string(PERSIST_BLOCKSTR_TMR, s_blockstr_tmr, sizeof(s_blockstr_tmr));
  s_pop_next = persist_exists(PERSIST_POP_NEXT) ? persist_read_int(PERSIST_POP_NEXT) : -1;
  s_pop_tomorrow = persist_exists(PERSIST_POP_TOMORROW) ? persist_read_int(PERSIST_POP_TOMORROW) : -1;
  s_cur_temp = persist_exists(PERSIST_CUR_TEMP) ? persist_read_int(PERSIST_CUR_TEMP) : -999;
  s_cat2_tomorrow = persist_exists(PERSIST_CAT2_TOMORROW) ? persist_read_int(PERSIST_CAT2_TOMORROW) : -1;
  s_cat2_today = persist_exists(PERSIST_CAT2_TODAY) ? persist_read_int(PERSIST_CAT2_TODAY) : -1;
  if (persist_exists(PERSIST_LOCSTR)) {
    persist_read_string(PERSIST_LOCSTR, s_loc, sizeof(s_loc));
  }
  if (persist_exists(PERSIST_LOC_JP)) {
    persist_read_string(PERSIST_LOC_JP, s_loc_jp, sizeof(s_loc_jp));
  }
  if (persist_exists(PERSIST_AREA)) {
    persist_read_string(PERSIST_AREA, s_area, sizeof(s_area));
  }
  if (persist_exists(PERSIST_AREA_JP)) {
    persist_read_string(PERSIST_AREA_JP, s_area_jp, sizeof(s_area_jp));
  }
  s_lang = persist_exists(PERSIST_LANG) ? persist_read_int(PERSIST_LANG) : 0;
  s_invert = persist_exists(PERSIST_INVERT) ? persist_read_int(PERSIST_INVERT) : 0;



  s_font_jp14 = fonts_load_custom_font(resource_get_handle(RESOURCE_ID_FONT_JP_BOLD_14));
  s_font_jp18 = fonts_load_custom_font(resource_get_handle(RESOURCE_ID_FONT_JP_BOLD_18));
  s_font_jp16 = fonts_load_custom_font(resource_get_handle(RESOURCE_ID_FONT_JP_BOLD_16));
  s_font_num16 = fonts_load_custom_font(resource_get_handle(RESOURCE_ID_FONT_NUM_16));
  s_font_num20 = fonts_load_custom_font(resource_get_handle(RESOURCE_ID_FONT_NUM_20));

  s_window = window_create();
  window_set_window_handlers(s_window, (WindowHandlers) {
    .load = window_load,
    .unload = window_unload
  });
  window_stack_push(s_window, true);

  app_message_register_inbox_received(inbox_received_handler);
  app_message_open(1024, 128);

























  update_time();
  update_weather_display();
  tick_timer_service_subscribe(MINUTE_UNIT, tick_handler);
  request_weather();
}

static void deinit(void) {
  window_destroy(s_window);
  fonts_unload_custom_font(s_font_jp14);
  fonts_unload_custom_font(s_font_jp18);
  fonts_unload_custom_font(s_font_num16);
  fonts_unload_custom_font(s_font_num20);
}

int main(void) {
  init();
  app_event_loop();
  deinit();
}
