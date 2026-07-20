#include <pebble.h>

#define WEATHER_ICON_SIZE 24
#define WEATHER_ICON_COUNT 8
#define STEPS_ICON_SIZE 24
#define SAFE_AREA_MARGIN 6
#define NO_TEMP_READING INT32_MIN
#define NO_STEPS_READING INT32_MIN
#define BADGE_PADDING 5
#define BRACKET_LEG 6
#define TIME_ROW_HEIGHT 120

// Calibrated per-platform Y offsets for the 120px-tall time row frames (see
// CLAUDE.md's "Classic SDK gotchas" — Visitor TT1 at 112px renders its
// glyph well below a box's top edge, an empirically-measured font-metrics
// quirk, not a bug). Re-measure via a screenshot pixel-scan if the font,
// row height, or row count changes.
#if defined(PBL_ROUND)
#define TIME_ROW1_TOP 11
#define TIME_ROW2_TOP 82
#define DATE_ROW_TOP 17
#else
#define TIME_ROW1_TOP -7
#define TIME_ROW2_TOP 67
#define DATE_ROW_TOP 1
#endif

static Window *s_main_window;
static Layer *s_canvas_layer;
static GFont s_time_font;
static GFont s_date_font;
static GFont s_small_font;
static GBitmap *s_weather_icons_bitmap;
static GBitmap *s_weather_icon_bitmap;
static GBitmap *s_steps_icon_bitmap;

static bool s_weather_visible = true;
static bool s_steps_visible = true;
static bool s_use_fahrenheit = false;
static int32_t s_weather_temp = NO_TEMP_READING;
static int s_weather_icon_index = 0;
static int32_t s_steps_count = NO_STEPS_READING;

static const char *MONTH_ABBR[] = {
  "JAN", "FEB", "MAR", "APR", "MAY", "JUN",
  "JUL", "AUG", "SEP", "OCT", "NOV", "DEC",
};

// ============================================================================
// Round-safe area math — ported from the pre-migration Alloy roundSafeArea.js
// ============================================================================

typedef struct {
  int16_t center_x;
  int16_t center_y;
  int16_t safe_radius;
} SafeArea;

static SafeArea safe_area_for(GRect bounds) {
  int16_t half_min = (bounds.size.w < bounds.size.h ? bounds.size.w : bounds.size.h) / 2;
  SafeArea area = {
    .center_x = bounds.size.w / 2,
    .center_y = bounds.size.h / 2,
    .safe_radius = half_min - SAFE_AREA_MARGIN,
  };
  return area;
}

// ============================================================================
// Drawing helpers
// ============================================================================

static void draw_corner_brackets(GContext *ctx, GRect box) {
  graphics_context_set_stroke_color(ctx, GColorWhite);
  graphics_context_set_stroke_width(ctx, 1);

  int16_t x0 = box.origin.x, y0 = box.origin.y;
  int16_t x1 = box.origin.x + box.size.w, y1 = box.origin.y + box.size.h;

  // Top-left
  graphics_draw_line(ctx, GPoint(x0, y0), GPoint(x0 + BRACKET_LEG, y0));
  graphics_draw_line(ctx, GPoint(x0, y0), GPoint(x0, y0 + BRACKET_LEG));
  // Top-right
  graphics_draw_line(ctx, GPoint(x1, y0), GPoint(x1 - BRACKET_LEG, y0));
  graphics_draw_line(ctx, GPoint(x1, y0), GPoint(x1, y0 + BRACKET_LEG));
  // Bottom-left
  graphics_draw_line(ctx, GPoint(x0, y1), GPoint(x0 + BRACKET_LEG, y1));
  graphics_draw_line(ctx, GPoint(x0, y1), GPoint(x0, y1 - BRACKET_LEG));
  // Bottom-right
  graphics_draw_line(ctx, GPoint(x1, y1), GPoint(x1 - BRACKET_LEG, y1));
  graphics_draw_line(ctx, GPoint(x1, y1), GPoint(x1, y1 - BRACKET_LEG));
}

static void draw_date(GContext *ctx, GRect bounds) {
  time_t now = time(NULL);
  struct tm *t = localtime(&now);

  static char buf[16];
  snprintf(buf, sizeof(buf), "%s %02d", MONTH_ABBR[t->tm_mon], t->tm_mday);

  graphics_context_set_text_color(ctx, GColorWhite);
  GRect frame = GRect(0, DATE_ROW_TOP, bounds.size.w, 34);
  graphics_draw_text(ctx, buf, s_date_font, frame, GTextOverflowModeFill,
                      GTextAlignmentCenter, NULL);
}

static void draw_time(GContext *ctx, GRect bounds) {
  time_t now = time(NULL);
  struct tm *t = localtime(&now);

  static char hours[4];
  static char minutes[4];
  strftime(hours, sizeof(hours), "%H", t);
  strftime(minutes, sizeof(minutes), "%M", t);

  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, hours, s_time_font,
                      GRect(0, TIME_ROW1_TOP, bounds.size.w, TIME_ROW_HEIGHT),
                      GTextOverflowModeFill, GTextAlignmentCenter, NULL);
  graphics_draw_text(ctx, minutes, s_time_font,
                      GRect(0, TIME_ROW2_TOP, bounds.size.w, TIME_ROW_HEIGHT),
                      GTextOverflowModeFill, GTextAlignmentCenter, NULL);
}

// Right-side narrow badge: weather icon above temperature, framed by corner
// brackets. Centered in the gap between the time block's (measured) right
// edge and the safe circle's right edge, at the screen's true vertical
// center — where the inscribed circle is at its widest.
static void draw_weather_badge(GContext *ctx, GRect bounds, SafeArea area) {
  if (!s_weather_visible) return;

  GSize widest_digits = graphics_text_layout_get_content_size(
      "88", s_time_font, GRect(0, 0, bounds.size.w, TIME_ROW_HEIGHT),
      GTextOverflowModeFill, GTextAlignmentCenter);
  int16_t time_block_right_edge = area.center_x + widest_digits.w / 2;
  int16_t safe_right_edge = area.center_x + area.safe_radius;
  int16_t column_center_x = (time_block_right_edge + safe_right_edge) / 2;

  static char temp_buf[16];
  if (s_weather_temp == NO_TEMP_READING) {
    snprintf(temp_buf, sizeof(temp_buf), "..");
  } else {
    snprintf(temp_buf, sizeof(temp_buf), "%d%s%s", (int)s_weather_temp, "\xc2\xb0",
             s_use_fahrenheit ? "F" : "C");
  }
  GSize temp_size = graphics_text_layout_get_content_size(
      temp_buf, s_small_font, GRect(0, 0, bounds.size.w, 30),
      GTextOverflowModeFill, GTextAlignmentCenter);

  int16_t content_width = WEATHER_ICON_SIZE > temp_size.w ? WEATHER_ICON_SIZE : temp_size.w;
  int16_t content_height = WEATHER_ICON_SIZE + 2 + temp_size.h;
  int16_t content_top = area.center_y - content_height / 2;

  if (s_weather_icon_bitmap) {
    gbitmap_destroy(s_weather_icon_bitmap);
  }
  s_weather_icon_bitmap = gbitmap_create_as_sub_bitmap(
      s_weather_icons_bitmap,
      GRect(s_weather_icon_index * WEATHER_ICON_SIZE, 0, WEATHER_ICON_SIZE, WEATHER_ICON_SIZE));
  graphics_context_set_compositing_mode(ctx, GCompOpSet);
  graphics_draw_bitmap_in_rect(
      ctx, s_weather_icon_bitmap,
      GRect(column_center_x - WEATHER_ICON_SIZE / 2, content_top, WEATHER_ICON_SIZE, WEATHER_ICON_SIZE));

  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(
      ctx, temp_buf, s_small_font,
      GRect(column_center_x - content_width / 2 - 10, content_top + WEATHER_ICON_SIZE + 2, content_width + 20, temp_size.h + 6),
      GTextOverflowModeFill, GTextAlignmentCenter, NULL);

  GRect badge_box = GRect(
      column_center_x - content_width / 2 - BADGE_PADDING,
      content_top - BADGE_PADDING,
      content_width + 2 * BADGE_PADDING,
      content_height + 2 * BADGE_PADDING);
  draw_corner_brackets(ctx, badge_box);
}

// Bottom wide row: steps icon + today's step count from health_service,
// side by side as one centered unit. Falls back to a placeholder if health
// data isn't accessible (no permission granted, or unsupported).
static void draw_steps_row(GContext *ctx, GRect bounds, SafeArea area) {
  if (!s_steps_visible) return;

  static char value[24];
  if (s_steps_count == NO_STEPS_READING) {
    snprintf(value, sizeof(value), "-- steps");
  } else {
    snprintf(value, sizeof(value), "%d steps", (int)s_steps_count);
  }
  GSize text_size = graphics_text_layout_get_content_size(
      value, s_small_font, GRect(0, 0, bounds.size.w, 30),
      GTextOverflowModeFill, GTextAlignmentLeft);

  int16_t gap = 6;
  int16_t total_width = STEPS_ICON_SIZE + gap + text_size.w;
  int16_t row_bottom_margin = 14;
  int16_t row_top = bounds.size.h - row_bottom_margin - STEPS_ICON_SIZE;
  int16_t start_x = area.center_x - total_width / 2;

  graphics_context_set_compositing_mode(ctx, GCompOpSet);
  graphics_draw_bitmap_in_rect(ctx, s_steps_icon_bitmap,
                               GRect(start_x, row_top, STEPS_ICON_SIZE, STEPS_ICON_SIZE));

  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(
      ctx, value, s_small_font,
      GRect(start_x + STEPS_ICON_SIZE + gap, row_top - 2, text_size.w + 10, STEPS_ICON_SIZE + 4),
      GTextOverflowModeFill, GTextAlignmentLeft, NULL);
}

static void canvas_update_proc(Layer *layer, GContext *ctx) {
  GRect bounds = layer_get_bounds(layer);
  SafeArea area = safe_area_for(bounds);

  graphics_context_set_fill_color(ctx, GColorBlack);
  graphics_fill_rect(ctx, bounds, 0, GCornerNone);

  draw_date(ctx, bounds);
  draw_time(ctx, bounds);
  draw_weather_badge(ctx, bounds, area);
  draw_steps_row(ctx, bounds, area);
  // Left narrow slot intentionally left empty — reserved for a future
  // complication (e.g. battery).
}

// ============================================================================
// AppMessage / settings
// ============================================================================

static void request_weather_update() {
  DictionaryIterator *iter;
  if (app_message_outbox_begin(&iter) != APP_MSG_OK) return;
  dict_write_uint8(iter, MESSAGE_KEY_requestWeatherUpdate, s_use_fahrenheit ? 1 : 0);
  app_message_outbox_send();
}

static void inbox_received_callback(DictionaryIterator *iterator, void *context) {
  Tuple *weather_visible_tuple = dict_find(iterator, MESSAGE_KEY_showWeather);
  if (weather_visible_tuple) {
    s_weather_visible = weather_visible_tuple->value->int32 != 0;
  }

  Tuple *steps_visible_tuple = dict_find(iterator, MESSAGE_KEY_showSteps);
  if (steps_visible_tuple) {
    s_steps_visible = steps_visible_tuple->value->int32 != 0;
  }

  Tuple *use_fahrenheit_tuple = dict_find(iterator, MESSAGE_KEY_weatherUseFahrenheit);
  if (use_fahrenheit_tuple) {
    s_use_fahrenheit = use_fahrenheit_tuple->value->int32 != 0;
  }

  Tuple *temp_tuple = dict_find(iterator, MESSAGE_KEY_weatherTemp);
  if (temp_tuple) {
    s_weather_temp = temp_tuple->value->int32;
  }

  Tuple *icon_tuple = dict_find(iterator, MESSAGE_KEY_weatherIconIndex);
  if (icon_tuple) {
    int index = icon_tuple->value->int32;
    if (index >= 0 && index < WEATHER_ICON_COUNT) {
      s_weather_icon_index = index;
    }
  }

  // showHeartRate is accepted but has no visual slot — settings-only for now.

  layer_mark_dirty(s_canvas_layer);
}

static void inbox_dropped_callback(AppMessageResult reason, void *context) {
  APP_LOG(APP_LOG_LEVEL_ERROR, "AppMessage dropped: %d", reason);
}

static void outbox_failed_callback(DictionaryIterator *iterator, AppMessageResult reason, void *context) {
  APP_LOG(APP_LOG_LEVEL_ERROR, "AppMessage outbox failed: %d", reason);
}

// ============================================================================
// Health
// ============================================================================

static void update_steps_data() {
  time_t start = time_start_of_today();
  time_t end = time(NULL);
  HealthServiceAccessibilityMask mask =
      health_service_metric_accessible(HealthMetricStepCount, start, end);
  if (mask & HealthServiceAccessibilityMaskAvailable) {
    s_steps_count = health_service_sum_today(HealthMetricStepCount);
  } else {
    s_steps_count = NO_STEPS_READING;
  }
}

static void health_handler(HealthEventType event, void *context) {
  update_steps_data();
  layer_mark_dirty(s_canvas_layer);
}

// ============================================================================
// Time handling
// ============================================================================

static void tick_handler(struct tm *tick_time, TimeUnits units_changed) {
  update_steps_data();
  layer_mark_dirty(s_canvas_layer);
  if (tick_time->tm_min == 0) {
    request_weather_update();
  }
}

// ============================================================================
// Window lifecycle
// ============================================================================

static void main_window_load(Window *window) {
  Layer *window_layer = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(window_layer);

  s_time_font = fonts_load_custom_font(resource_get_handle(RESOURCE_ID_FONT_VISITOR_TT1_112));
  s_date_font = fonts_load_custom_font(resource_get_handle(RESOURCE_ID_FONT_VISITOR_TT1_32));
  s_small_font = fonts_load_custom_font(resource_get_handle(RESOURCE_ID_FONT_VISITOR_TT1_24));

  s_weather_icons_bitmap = gbitmap_create_with_resource(RESOURCE_ID_IMAGE_WEATHER_ICONS);
  s_steps_icon_bitmap = gbitmap_create_with_resource(RESOURCE_ID_IMAGE_STEPS_ICON);

  s_canvas_layer = layer_create(bounds);
  layer_set_update_proc(s_canvas_layer, canvas_update_proc);
  layer_add_child(window_layer, s_canvas_layer);
}

static void main_window_unload(Window *window) {
  layer_destroy(s_canvas_layer);
  if (s_weather_icon_bitmap) {
    gbitmap_destroy(s_weather_icon_bitmap);
  }
  gbitmap_destroy(s_weather_icons_bitmap);
  gbitmap_destroy(s_steps_icon_bitmap);
  fonts_unload_custom_font(s_time_font);
  fonts_unload_custom_font(s_date_font);
  fonts_unload_custom_font(s_small_font);
}

static void init() {
  s_main_window = window_create();
  window_set_background_color(s_main_window, GColorBlack);
  window_set_window_handlers(s_main_window, (WindowHandlers) {
    .load = main_window_load,
    .unload = main_window_unload,
  });
  window_stack_push(s_main_window, true);

  tick_timer_service_subscribe(MINUTE_UNIT, tick_handler);

  app_message_register_inbox_received(inbox_received_callback);
  app_message_register_inbox_dropped(inbox_dropped_callback);
  app_message_register_outbox_failed(outbox_failed_callback);
  app_message_open(128, 128);

  request_weather_update();

  health_service_events_subscribe(health_handler, NULL);
  update_steps_data();
}

static void deinit() {
  health_service_events_unsubscribe();
  window_destroy(s_main_window);
}

int main(void) {
  init();
  app_event_loop();
  deinit();
}
