#include <pebble.h>

#define WEATHER_ICON_SIZE 24
#define WEATHER_ICON_COUNT 8
#define WEATHER_FONT_HEIGHT 24
#define SAFE_AREA_MARGIN 6
#define NO_TEMP_READING INT32_MIN

static Window *s_main_window;
static TextLayer *s_hours_layer;
static TextLayer *s_minutes_layer;
static TextLayer *s_date_layer;
static TextLayer *s_weather_temp_layer;
static BitmapLayer *s_weather_icon_layer;
static GFont s_time_font;
static GFont s_date_font;
static GFont s_weather_font;
static GBitmap *s_weather_icons_bitmap;
static GBitmap *s_weather_icon_bitmap;

static bool s_weather_visible = true;
static bool s_use_fahrenheit = false;
static int32_t s_weather_temp = NO_TEMP_READING;
static int s_weather_icon_index = 0;

static const char *MONTH_ABBR[] = {
  "JAN", "FEB", "MAR", "APR", "MAY", "JUN",
  "JUL", "AUG", "SEP", "OCT", "NOV", "DEC",
};

static void request_weather_update() {
  DictionaryIterator *iter;
  if (app_message_outbox_begin(&iter) != APP_MSG_OK) return;
  dict_write_uint8(iter, MESSAGE_KEY_requestWeatherUpdate, s_use_fahrenheit ? 1 : 0);
  app_message_outbox_send();
}

static void update_weather_layers() {
  if (!s_weather_visible) {
    layer_set_hidden(bitmap_layer_get_layer(s_weather_icon_layer), true);
    layer_set_hidden(text_layer_get_layer(s_weather_temp_layer), true);
    return;
  }
  layer_set_hidden(bitmap_layer_get_layer(s_weather_icon_layer), false);
  layer_set_hidden(text_layer_get_layer(s_weather_temp_layer), false);

  if (s_weather_icon_bitmap) {
    gbitmap_destroy(s_weather_icon_bitmap);
  }
  s_weather_icon_bitmap = gbitmap_create_as_sub_bitmap(
      s_weather_icons_bitmap,
      GRect(s_weather_icon_index * WEATHER_ICON_SIZE, 0, WEATHER_ICON_SIZE, WEATHER_ICON_SIZE));
  bitmap_layer_set_bitmap(s_weather_icon_layer, s_weather_icon_bitmap);

  static char s_temp_buffer[16];
  if (s_weather_temp == NO_TEMP_READING) {
    snprintf(s_temp_buffer, sizeof(s_temp_buffer), "Loading" "\xe2\x80\xa6");
  } else {
    snprintf(s_temp_buffer, sizeof(s_temp_buffer), "%d%s%s", (int)s_weather_temp,
             "\xc2\xb0", s_use_fahrenheit ? "F" : "C");
  }
  text_layer_set_text(s_weather_temp_layer, s_temp_buffer);
}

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
  if (tick_time->tm_min == 0) {
    request_weather_update();
  }
}

static void inbox_received_callback(DictionaryIterator *iterator, void *context) {
  Tuple *weather_visible_tuple = dict_find(iterator, MESSAGE_KEY_showWeather);
  if (weather_visible_tuple) {
    s_weather_visible = weather_visible_tuple->value->int32 != 0;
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

  // showSteps/showHeartRate are accepted but currently inert — no
  // steps/heart-rate module exists yet (tracked separately in issue #2).

  update_weather_layers();
}

static void inbox_dropped_callback(AppMessageResult reason, void *context) {
  APP_LOG(APP_LOG_LEVEL_ERROR, "AppMessage dropped: %d", reason);
}

static void outbox_failed_callback(DictionaryIterator *iterator, AppMessageResult reason, void *context) {
  APP_LOG(APP_LOG_LEVEL_ERROR, "AppMessage outbox failed: %d", reason);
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
  s_weather_font = fonts_load_custom_font(resource_get_handle(RESOURCE_ID_FONT_VISITOR_TT1_24));

  // Stacked HH / MM rows, tightly centered around the screen's true
  // vertical center — mirrors the two-row layout the original Alloy
  // timeModule.js used. These Y offsets were re-measured via screenshot
  // pixel-bbox against the pre-migration Alloy screenshot: at this
  // 120px-tall frame height, the Visitor TT1 112px font renders its glyph
  // ~56px below the frame's top edge (a fixed rendering-metrics offset,
  // confirmed identical on both platforms), so the frame top has to sit
  // well above where the digit itself should start.
  s_hours_layer = create_centered_text_layer(
      GRect(0, PBL_IF_ROUND_ELSE(10, -9), bounds.size.w, 120), s_time_font);
  s_minutes_layer = create_centered_text_layer(
      GRect(0, PBL_IF_ROUND_ELSE(81, 65), bounds.size.w, 120), s_time_font);
  s_date_layer = create_centered_text_layer(
      GRect(0, PBL_IF_ROUND_ELSE(17, 1), bounds.size.w, 34), s_date_font);

  // Weather column: centered in the gap between the time block's right
  // edge and the round-safe area's right edge. The time block's width is
  // computed once from a worst-case ("88") digit pair rather than the
  // current digits — a static, conservative stand-in for the original
  // Alloy version's per-frame getTextWidth measurement, erring toward
  // more gap rather than overlap.
  GSize widest_digits_size = graphics_text_layout_get_content_size(
      "88", s_time_font, GRect(0, 0, bounds.size.w, 120), GTextOverflowModeWordWrap, GTextAlignmentCenter);
  int16_t center_x = bounds.size.w / 2;
  int16_t center_y = bounds.size.h / 2;
  int16_t safe_radius = (bounds.size.w < bounds.size.h ? bounds.size.w : bounds.size.h) / 2 - SAFE_AREA_MARGIN;
  int16_t time_block_right_edge = center_x + widest_digits_size.w / 2;
  int16_t safe_right_edge = center_x + safe_radius;
  int16_t weather_column_center_x = (time_block_right_edge + safe_right_edge) / 2;

  int16_t weather_block_height = WEATHER_ICON_SIZE + 4 + WEATHER_FONT_HEIGHT;
  int16_t weather_icon_y = center_y - weather_block_height / 2;
  int16_t weather_text_y = weather_icon_y + WEATHER_ICON_SIZE + 4;

  s_weather_icons_bitmap = gbitmap_create_with_resource(RESOURCE_ID_IMAGE_WEATHER_ICONS);
  s_weather_icon_layer = bitmap_layer_create(
      GRect(weather_column_center_x - WEATHER_ICON_SIZE / 2, weather_icon_y, WEATHER_ICON_SIZE, WEATHER_ICON_SIZE));
  bitmap_layer_set_compositing_mode(s_weather_icon_layer, GCompOpSet);

  int16_t weather_text_width = safe_radius * 2;
  s_weather_temp_layer = create_centered_text_layer(
      GRect(weather_column_center_x - weather_text_width / 2, weather_text_y, weather_text_width, 30), s_weather_font);

  layer_add_child(window_layer, text_layer_get_layer(s_date_layer));
  layer_add_child(window_layer, text_layer_get_layer(s_hours_layer));
  layer_add_child(window_layer, text_layer_get_layer(s_minutes_layer));
  layer_add_child(window_layer, bitmap_layer_get_layer(s_weather_icon_layer));
  layer_add_child(window_layer, text_layer_get_layer(s_weather_temp_layer));

  update_weather_layers();
}

static void main_window_unload(Window *window) {
  text_layer_destroy(s_hours_layer);
  text_layer_destroy(s_minutes_layer);
  text_layer_destroy(s_date_layer);
  text_layer_destroy(s_weather_temp_layer);
  bitmap_layer_destroy(s_weather_icon_layer);
  if (s_weather_icon_bitmap) {
    gbitmap_destroy(s_weather_icon_bitmap);
  }
  gbitmap_destroy(s_weather_icons_bitmap);
  fonts_unload_custom_font(s_time_font);
  fonts_unload_custom_font(s_date_font);
  fonts_unload_custom_font(s_weather_font);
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

  app_message_register_inbox_received(inbox_received_callback);
  app_message_register_inbox_dropped(inbox_dropped_callback);
  app_message_register_outbox_failed(outbox_failed_callback);
  app_message_open(128, 128);

  request_weather_update();
}

static void deinit() {
  window_destroy(s_main_window);
}

int main(void) {
  init();
  app_event_loop();
  deinit();
}
