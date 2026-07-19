#include <pebble.h>

static Window *s_main_window;
static TextLayer *s_hours_layer;
static TextLayer *s_minutes_layer;
static TextLayer *s_date_layer;
static GFont s_time_font;
static GFont s_date_font;

static const char *MONTH_ABBR[] = {
  "JAN", "FEB", "MAR", "APR", "MAY", "JUN",
  "JUL", "AUG", "SEP", "OCT", "NOV", "DEC",
};

static void update_time() {
  time_t temp = time(NULL);
  struct tm *tick_time = localtime(&temp);

  static char s_hours_buffer[4];
  static char s_minutes_buffer[4];
  strftime(s_hours_buffer, sizeof(s_hours_buffer), "%H", tick_time);
  strftime(s_minutes_buffer, sizeof(s_minutes_buffer), "%M", tick_time);
  text_layer_set_text(s_hours_layer, s_hours_buffer);
  text_layer_set_text(s_minutes_layer, s_minutes_buffer);

  static char s_date_buffer[16];
  snprintf(s_date_buffer, sizeof(s_date_buffer), "%s %02d",
           MONTH_ABBR[tick_time->tm_mon], tick_time->tm_mday);
  text_layer_set_text(s_date_layer, s_date_buffer);
}

static void tick_handler(struct tm *tick_time, TimeUnits units_changed) {
  update_time();
}

static TextLayer *create_centered_text_layer(GRect frame, GFont font) {
  TextLayer *layer = text_layer_create(frame);
  text_layer_set_background_color(layer, GColorClear);
  text_layer_set_text_color(layer, GColorWhite);
  text_layer_set_font(layer, font);
  text_layer_set_text_alignment(layer, GTextAlignmentCenter);
  return layer;
}

static void main_window_load(Window *window) {
  Layer *window_layer = window_get_root_layer(window);
  GRect bounds = layer_get_bounds(window_layer);

  s_time_font = fonts_load_custom_font(resource_get_handle(RESOURCE_ID_FONT_VISITOR_TT1_112));
  s_date_font = fonts_load_custom_font(resource_get_handle(RESOURCE_ID_FONT_VISITOR_TT1_32));

  // Stacked HH / MM rows, roughly centered vertically — mirrors the
  // two-row layout the original Alloy timeModule.js used, now with the
  // real Visitor TT1 pixel font instead of a system font.
  s_hours_layer = create_centered_text_layer(
      GRect(0, PBL_IF_ROUND_ELSE(38, 32), bounds.size.w, 120), s_time_font);
  s_minutes_layer = create_centered_text_layer(
      GRect(0, PBL_IF_ROUND_ELSE(122, 116), bounds.size.w, 120), s_time_font);
  s_date_layer = create_centered_text_layer(
      GRect(0, PBL_IF_ROUND_ELSE(10, 4), bounds.size.w, 34), s_date_font);

  layer_add_child(window_layer, text_layer_get_layer(s_date_layer));
  layer_add_child(window_layer, text_layer_get_layer(s_hours_layer));
  layer_add_child(window_layer, text_layer_get_layer(s_minutes_layer));
}

static void main_window_unload(Window *window) {
  text_layer_destroy(s_hours_layer);
  text_layer_destroy(s_minutes_layer);
  text_layer_destroy(s_date_layer);
  fonts_unload_custom_font(s_time_font);
  fonts_unload_custom_font(s_date_font);
}

static void init() {
  s_main_window = window_create();
  window_set_background_color(s_main_window, GColorBlack);
  window_set_window_handlers(s_main_window, (WindowHandlers) {
    .load = main_window_load,
    .unload = main_window_unload,
  });
  window_stack_push(s_main_window, true);

  update_time();
  tick_timer_service_subscribe(MINUTE_UNIT, tick_handler);
}

static void deinit() {
  window_destroy(s_main_window);
}

int main(void) {
  init();
  app_event_loop();
  deinit();
}
