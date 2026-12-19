// @file drawing.c
// @brief Main drawing code
//
// Contains all the drawing code for the Round Timer touch interface.
//
// @author rmt/src, Eric D. Phillips
// @date August 29, 2015
// @bugs No known bugs

#include "drawing.h"
#include "countdown_timer.h"
#include "main.h"
#include "utility.h"
#include <pebble.h>
#include <string.h>

// Screen geometry
#define SCREEN_CENTER 130
#define RING_RADIUS 126
#define RING_THICKNESS 5
#define RING_FRAME_THICKNESS 2
#define DIAL_RADIUS 98
#define DIAL_NODE_RADIUS 22
#define DIAL_HIT_INNER_RADIUS 76

// Text layout
#define TIME_CENTER_Y 116
#define TIME_SLOT_GAP 6
#define FIELD_PILL_PADDING_X 5
#define FIELD_PILL_PADDING_Y 5
#define FIELD_HIT_PADDING_X 4
#define FIELD_HIT_PADDING_Y 6
#define PENDING_CARET_WIDTH 3
#define PENDING_CARET_HEIGHT 16
#define PENDING_CARET_GAP 2
#define EDIT_LABEL_Y 77

// Edit button geometry
#define BUTTON_WIDTH 92
#define BUTTON_HEIGHT 30
#define BUTTON_Y 144

// List geometry
#define LIST_CURRENT_CENTER_Y 130
#define LIST_CURRENT_W 196
#define LIST_CURRENT_H 62
#define LIST_PREVIEW_OFFSET 58
#define LIST_PREVIEW_W 156
#define LIST_PREVIEW_H 44
#define LIST_ROW_RADIUS 18
#define LIST_ICON_X 24
#define LIST_TEXT_LEFT_INSET 44
#define LIST_TEXT_RIGHT_INSET 12
#define LIST_BAR_INSET 18
#define LIST_BAR_HEIGHT 3
#define LIST_BAR_BOTTOM 7

// Detail geometry
#define DETAIL_CENTER_X SCREEN_CENTER
#define DETAIL_HEADER_Y 58
#define DETAIL_TIME_Y 100
#define DETAIL_CLOCK_Y 140
#define DETAIL_FOOTER_Y 182
#define DETAIL_HINT_Y 202
#define DETAIL_TIME_MAX_WIDTH 178

// Cached text measurements
#define TEXT_SIZE_CACHE_SIZE 16
#define TEXT_SIZE_CACHE_MAX_LEN 24
typedef struct {
  GFont font;
  GSize size;
  bool valid;
  char text[TEXT_SIZE_CACHE_MAX_LEN];
} TextSizeCacheEntry;
static TextSizeCacheEntry prv_text_size_cache[TEXT_SIZE_CACHE_SIZE];

// Cached formatted clock times
#define CLOCK_CACHE_SIZE 4
typedef struct {
  time_t when;
  bool is_24h;
  bool valid;
  char text[8];
} ClockCacheEntry;
static ClockCacheEntry prv_clock_cache[CLOCK_CACHE_SIZE];
static uint8_t prv_clock_cache_next;

// Reusable play triangle path
static GPoint prv_play_points[3] = {{-5, -8}, {-5, 8}, {9, 0}};
static GPathInfo prv_play_path_info = {.num_points = 3, .points = prv_play_points};
static GPath *prv_play_path;

// Rendering mode requested for the next layer update
typedef enum { PrvPendingFull, PrvPendingTick, PrvPendingNone } PrvPendingMode;
static PrvPendingMode prv_pending_mode = PrvPendingFull;

// State from the last full detail render, used to patch changing pixels on ticks
static struct {
  bool tracked;
  CountdownTimer *timer;
  int64_t duration;
  bool delete_confirm;
  int32_t ring_angle;
  char countdown[24];
  GFont countdown_font;
  GRect countdown_rect;
  char clock[16];
  GRect clock_rect;
  char footer_time[16];
} prv_detail_state;

// State from the last full list render
static struct {
  bool tracked;
  uint8_t selected;
  uint8_t count;
} prv_list_state;

// Drawing data
static struct {
  Layer *layer;
  GFont field_font;
  GFont number_font;
  GFont label_font;
  GFont button_font;
  GFont time_font;
  GFont detail_time_font;
  GFont detail_time_font_small;
  GFont detail_time_font_smaller;
  GFont clock_font;
  GFont list_preview_font;
  GFont list_preview_time_font;
  GFont footer_time_font;
  GColor accent_color;
  GColor track_color;
  GColor dial_color;
} drawing_data;

//////////////////////////////////////////////////////////////////////////////////////////////////
// Geometry Helpers
//

// Get the center point of a screen
static GPoint prv_screen_center(void) { return GPoint(SCREEN_CENTER, SCREEN_CENTER); }

// Convert an angle and radius to a screen point
static GPoint prv_polar_point(GPoint center, int32_t angle, int16_t radius) {
  return GPoint(center.x + sin_lookup(angle) * radius / TRIG_MAX_RATIO,
                center.y - cos_lookup(angle) * radius / TRIG_MAX_RATIO);
}

// Get the distance squared from the center of the screen
static int32_t prv_center_distance_squared(GPoint point) {
  int32_t dx = point.x - SCREEN_CENTER;
  int32_t dy = point.y - SCREEN_CENTER;
  return dx * dx + dy * dy;
}

// Get the dial angle for a digit
static int32_t prv_digit_angle(uint8_t digit) { return digit * TRIG_MAX_ANGLE / 10; }

// Get the screen point for a dial digit
static GPoint prv_digit_point(uint8_t digit) {
  return prv_polar_point(prv_screen_center(), prv_digit_angle(digit), DIAL_RADIUS);
}

// Get the edit button bounds
static GRect prv_button_bounds(void) {
  return GRect((SCREEN_CENTER - BUTTON_WIDTH / 2), BUTTON_Y, BUTTON_WIDTH, BUTTON_HEIGHT);
}

// Get the list row bounds
static GRect prv_list_current_rect(void) {
  return GRect(SCREEN_CENTER - LIST_CURRENT_W / 2, LIST_CURRENT_CENTER_Y - LIST_CURRENT_H / 2,
               LIST_CURRENT_W, LIST_CURRENT_H);
}

static GRect prv_list_prev_rect(void) {
  return GRect(SCREEN_CENTER - LIST_PREVIEW_W / 2,
               LIST_CURRENT_CENTER_Y - LIST_PREVIEW_OFFSET - LIST_PREVIEW_H / 2, LIST_PREVIEW_W,
               LIST_PREVIEW_H);
}

static GRect prv_list_next_rect(void) {
  return GRect(SCREEN_CENTER - LIST_PREVIEW_W / 2,
               LIST_CURRENT_CENTER_Y + LIST_PREVIEW_OFFSET - LIST_PREVIEW_H / 2, LIST_PREVIEW_W,
               LIST_PREVIEW_H);
}

// Measure a string with a font
static GSize prv_text_size(const char *text, GFont font) {
  size_t length = strlen(text);
  if (length >= TEXT_SIZE_CACHE_MAX_LEN) {
    return graphics_text_layout_get_content_size(text, font, GRect(0, 0, 240, 60),
                                                 GTextOverflowModeFill, GTextAlignmentLeft);
  }
  uint32_t hash = (uint32_t)(uintptr_t)font;
  for (const char *ch = text; *ch; ch++) {
    hash = hash * 33u + (uint8_t)*ch;
  }
  TextSizeCacheEntry *entry = &prv_text_size_cache[hash & (TEXT_SIZE_CACHE_SIZE - 1)];
  if (entry->valid && entry->font == font && strcmp(entry->text, text) == 0) {
    return entry->size;
  }
  GSize size = graphics_text_layout_get_content_size(text, font, GRect(0, 0, 240, 60),
                                                     GTextOverflowModeFill, GTextAlignmentLeft);
  entry->font = font;
  entry->size = size;
  entry->valid = true;
  memcpy(entry->text, text, length + 1);
  return size;
}

// Get the vertical offset that centers a font's visible glyphs inside its layout box
static int8_t prv_text_y_offset(GFont font) {
  if (font == drawing_data.detail_time_font) {
    return -7;
  }
  if (font == drawing_data.detail_time_font_small) {
    return -6;
  }
  if (font == drawing_data.detail_time_font_smaller) {
    return -5;
  }
  if (font == drawing_data.time_font) {
    return -6;
  }
  if (font == drawing_data.clock_font) {
    return -5;
  }
  if (font == drawing_data.list_preview_time_font) {
    return -4;
  }
  if (font == drawing_data.footer_time_font) {
    return -3;
  }
  if (font == drawing_data.field_font || font == drawing_data.number_font) {
    return -5;
  }
  if (font == drawing_data.button_font || font == drawing_data.list_preview_font) {
    return -4;
  }
  if (font == drawing_data.label_font) {
    return -2;
  }
  return 0;
}

// Draw horizontally centered text at a vertical center
static void prv_draw_centered_text(GContext *ctx, const char *text, GFont font, int16_t center_y,
                                   GColor color) {
  GSize size = prv_text_size(text, font);
  int16_t box_width = size.w + 4;
  GRect box = GRect((SCREEN_CENTER - box_width / 2),
                    (center_y - size.h / 2 + prv_text_y_offset(font)), box_width, size.h);
  graphics_context_set_text_color(ctx, color);
  graphics_draw_text(ctx, text, font, box, GTextOverflowModeFill, GTextAlignmentCenter, NULL);
}

// Draw text centered on an arbitrary point
static void prv_draw_point_text(GContext *ctx, const char *text, GFont font, GPoint center,
                                GColor color) {
  GSize size = prv_text_size(text, font);
  int16_t box_width = size.w + 4;
  GRect box = GRect((center.x - box_width / 2), (center.y - size.h / 2 + prv_text_y_offset(font)),
                    box_width, size.h);
  graphics_context_set_text_color(ctx, color);
  graphics_draw_text(ctx, text, font, box, GTextOverflowModeFill, GTextAlignmentCenter, NULL);
}

// Draw text centered inside a rectangle
static void prv_draw_rect_text(GContext *ctx, const char *text, GFont font, GRect rect,
                               GColor color) {
  GSize size = prv_text_size(text, font);
  int16_t box_width = size.w + 4;
  GRect box = GRect(rect.origin.x + (rect.size.w - box_width) / 2,
                    rect.origin.y + (rect.size.h - size.h) / 2 + prv_text_y_offset(font), box_width,
                    size.h);
  graphics_context_set_text_color(ctx, color);
  graphics_draw_text(ctx, text, font, box, GTextOverflowModeFill, GTextAlignmentCenter, NULL);
}

// Get the layout box for text centered in the detail area
static GRect prv_detail_text_rect(const char *text, GFont font, int16_t center_y) {
  GSize size = prv_text_size(text, font);
  int16_t box_width = size.w + 4;
  return GRect((DETAIL_CENTER_X - box_width / 2),
               (center_y - size.h / 2 + prv_text_y_offset(font)), box_width, size.h);
}

// Draw text centered in the detail area, leaving room for the right side action bar
static void prv_draw_detail_text(GContext *ctx, const char *text, GFont font, int16_t center_y,
                                 GColor color) {
  GRect box = prv_detail_text_rect(text, font, center_y);
  graphics_context_set_text_color(ctx, color);
  graphics_draw_text(ctx, text, font, box, GTextOverflowModeFill, GTextAlignmentCenter, NULL);
}

//////////////////////////////////////////////////////////////////////////////////////////////////
// Timer Helpers
//

// Check whether a timer is finished
static bool prv_timer_done(CountdownTimer *timer) {
  return countdown_timer_get_expired(timer) ||
         (countdown_timer_get_paused(timer) && countdown_timer_get_current_time(timer) == 0);
}

// Write a decimal number, padding to at least min_digits
static char *prv_write_uint(char *out, uint16_t value, uint8_t min_digits) {
  char digits[5];
  uint8_t count = 0;
  do {
    digits[count++] = '0' + value % 10;
    value /= 10;
  } while (value);
  while (count < min_digits) {
    digits[count++] = '0';
  }
  while (count) {
    *out++ = digits[--count];
  }
  return out;
}

// Format a duration in milliseconds
static void prv_format_value(char *buff, size_t buff_size, int64_t value) {
  if (buff_size < 12) {
    if (buff_size) {
      buff[0] = '\0';
    }
    return;
  }
  uint16_t hr = value / MSEC_IN_HR;
  uint16_t min = value % MSEC_IN_HR / MSEC_IN_MIN;
  uint16_t sec = value % MSEC_IN_MIN / MSEC_IN_SEC;
  char *out = buff;
  if (hr) {
    out = prv_write_uint(out, hr, 1);
    *out++ = ':';
    out = prv_write_uint(out, min, 2);
    *out++ = ':';
  } else {
    out = prv_write_uint(out, min, 1);
    *out++ = ':';
  }
  out = prv_write_uint(out, sec, 2);
  *out = '\0';
}

//////////////////////////////////////////////////////////////////////////////////////////////////
// Rings
//

// Draw a segment of the outer ring
static void prv_draw_ring(GContext *ctx, int32_t angle_start, int32_t angle_end, uint16_t thickness,
                          GColor color) {
  if (angle_end <= angle_start) {
    return;
  }
  GRect bounds = GRect(SCREEN_CENTER - RING_RADIUS, SCREEN_CENTER - RING_RADIUS, RING_RADIUS * 2,
                       RING_RADIUS * 2);
  graphics_context_set_fill_color(ctx, color);
  graphics_fill_radial(ctx, bounds, GOvalScaleModeFillCircle, thickness, angle_start, angle_end);
}

// Draw the static editing ring, split into one segment per time field
static void prv_draw_edit_ring(GContext *ctx) {
  const int32_t segment = TRIG_MAX_ANGLE / EditFieldCount;
  const int32_t gap = DEG_TO_TRIGANGLE(3);
  EditField active_field = main_get_edit_field();
  for (uint8_t ii = 0; ii < EditFieldCount; ii++) {
    int32_t start = ii * segment + gap / 2;
    int32_t end = (ii + 1) * segment - gap / 2;
    prv_draw_ring(ctx, start, end, RING_THICKNESS,
                  ii == active_field ? drawing_data.accent_color : drawing_data.track_color);
  }
}

// Get the accent arc angle for a detail timer
static int32_t prv_detail_ring_angle(CountdownTimer *timer, bool done, int64_t remaining) {
  int64_t duration = countdown_timer_get_duration(timer);
  int64_t value = done ? 0 : remaining;
  int32_t angle = duration > 0 ? (int32_t)(TRIG_MAX_ANGLE * value / duration) : 0;
  if (angle < 0) {
    angle = 0;
  } else if (angle > TRIG_MAX_ANGLE) {
    angle = TRIG_MAX_ANGLE;
  }
  return angle;
}

// Draw the detail progress ring
static void prv_draw_detail_ring(GContext *ctx, bool done, int64_t remaining) {
  prv_draw_ring(ctx, 0, TRIG_MAX_ANGLE, RING_THICKNESS, drawing_data.track_color);
  CountdownTimer *timer = main_get_detail_timer();
  if (!timer) {
    return;
  }
  if (main_get_alarm_active()) {
    prv_draw_ring(ctx, 0, TRIG_MAX_ANGLE, RING_THICKNESS, drawing_data.accent_color);
    return;
  }
  int32_t angle = prv_detail_ring_angle(timer, done, remaining);
  prv_draw_ring(ctx, 0, angle, RING_THICKNESS, drawing_data.accent_color);
}

//////////////////////////////////////////////////////////////////////////////////////////////////
// Dial
//

// Draw the circular number pad
static void prv_draw_dial(GContext *ctx) {
  char buff[2] = {'\0', '\0'};
  for (uint8_t ii = 0; ii < 10; ii++) {
    GPoint point = prv_digit_point(ii);
    graphics_context_set_fill_color(ctx, drawing_data.dial_color);
    graphics_fill_circle(ctx, point, DIAL_NODE_RADIUS);
    buff[0] = '0' + ii;
    prv_draw_point_text(ctx, buff, drawing_data.number_font, point, GColorWhite);
  }
}

//////////////////////////////////////////////////////////////////////////////////////////////////
// Editing View
//

// Get the text that should be drawn for an edit field
static void prv_edit_field_text(EditField field, char *buff, size_t buff_size) {
  int8_t pending = main_get_edit_pending_digit();
  if (field == main_get_edit_field() && pending >= 0) {
    snprintf(buff, buff_size, "%d", pending);
  } else {
    snprintf(buff, buff_size, "%02d", main_get_edit_value(field));
  }
}

// Draw the time currently being entered
static void prv_draw_edit_time(GContext *ctx) {
  char field_text[EditFieldCount][5];
  for (uint8_t ii = 0; ii < EditFieldCount; ii++) {
    prv_edit_field_text((EditField)ii, field_text[ii], sizeof(field_text[ii]));
  }
  GSize slot_size = prv_text_size("00", drawing_data.field_font);
  GSize colon_size = prv_text_size(":", drawing_data.field_font);
  int16_t total_width = slot_size.w * EditFieldCount + colon_size.w * (EditFieldCount - 1) +
                        TIME_SLOT_GAP * 2 * (EditFieldCount - 1);
  int16_t x = (SCREEN_CENTER - total_width / 2);
  EditField active_field = main_get_edit_field();
  int8_t pending = main_get_edit_pending_digit();
  int8_t text_y_offset = prv_text_y_offset(drawing_data.field_font);

  for (uint8_t ii = 0; ii < EditFieldCount; ii++) {
    GRect slot = GRect(x, TIME_CENTER_Y - slot_size.h / 2, slot_size.w, slot_size.h);
    // draw the selection pill behind the active field
    if (ii == active_field) {
      GRect pill = slot;
      pill.origin.x -= FIELD_PILL_PADDING_X;
      pill.origin.y -= FIELD_PILL_PADDING_Y;
      pill.size.w +=
          FIELD_PILL_PADDING_X * 2 +
          (pending >= 0 ? PENDING_CARET_GAP + PENDING_CARET_WIDTH + FIELD_PILL_PADDING_X : 0);
      pill.size.h += FIELD_PILL_PADDING_Y * 2;
      graphics_context_set_fill_color(ctx, drawing_data.accent_color);
      graphics_fill_rect(ctx, pill, 9, GCornersAll);
    }
    // calculate the position of the text inside the slot
    GSize text_size = prv_text_size(field_text[ii], drawing_data.field_font);
    int16_t text_x = slot.origin.x + (slot.size.w - text_size.w) / 2;
    if (ii == active_field && pending >= 0) {
      int16_t group_width = text_size.w + PENDING_CARET_GAP + PENDING_CARET_WIDTH;
      text_x = slot.origin.x + (slot.size.w - group_width) / 2;
    }
    // draw the field text
    GColor color = (ii == active_field) ? GColorBlack : GColorWhite;
    graphics_context_set_text_color(ctx, color);
    GRect text_bounds = GRect(text_x, slot.origin.y + text_y_offset, text_size.w + 2, text_size.h);
    graphics_draw_text(ctx, field_text[ii], drawing_data.field_font, text_bounds,
                       GTextOverflowModeFill, GTextAlignmentLeft, NULL);
    // draw the caret for a field which is waiting for its second digit
    if (ii == active_field && pending >= 0) {
      GRect caret =
          GRect(text_x + text_size.w + PENDING_CARET_GAP,
                slot.origin.y + text_y_offset + slot.size.h / 2 - PENDING_CARET_HEIGHT / 2,
                PENDING_CARET_WIDTH, PENDING_CARET_HEIGHT);
      graphics_context_set_fill_color(ctx, GColorBlack);
      graphics_fill_rect(ctx, caret, 1, GCornersAll);
    }
    // advance past this slot and draw a colon
    x += slot.size.w + TIME_SLOT_GAP;
    if (ii != EditFieldCount - 1) {
      graphics_context_set_text_color(ctx, GColorWhite);
      GRect colon_bounds = GRect(x, slot.origin.y + text_y_offset, colon_size.w + 2, colon_size.h);
      graphics_draw_text(ctx, ":", drawing_data.field_font, colon_bounds, GTextOverflowModeFill,
                         GTextAlignmentLeft, NULL);
      x += colon_size.w + TIME_SLOT_GAP;
    }
  }
}

// Get the bounds of an edit field slot
static GRect prv_edit_field_rect(EditField field) {
  GSize slot_size = prv_text_size("00", drawing_data.field_font);
  GSize colon_size = prv_text_size(":", drawing_data.field_font);
  int16_t total_width = slot_size.w * EditFieldCount + colon_size.w * (EditFieldCount - 1) +
                        TIME_SLOT_GAP * 2 * (EditFieldCount - 1);
  int16_t x = (SCREEN_CENTER - total_width / 2);
  for (uint8_t ii = 0; ii < field; ii++) {
    x += slot_size.w + TIME_SLOT_GAP + colon_size.w + TIME_SLOT_GAP;
  }
  return GRect(x, TIME_CENTER_Y - slot_size.h / 2, slot_size.w, slot_size.h);
}

// Draw the edit action button
static void prv_draw_action_button(GContext *ctx) {
  GRect button = prv_button_bounds();
  graphics_context_set_fill_color(ctx, drawing_data.accent_color);
  graphics_fill_rect(ctx, button, BUTTON_HEIGHT / 2, GCornersAll);
  prv_draw_centered_text(ctx, "START", drawing_data.button_font, button.origin.y + button.size.h / 2,
                         GColorBlack);
}

// Draw the editing UI
static void prv_render_edit(GContext *ctx) {
  prv_draw_edit_ring(ctx);
  prv_draw_dial(ctx);
  // header label
  const char *labels[] = {"SET HOURS", "SET MINUTES", "SET SECONDS"};
  prv_draw_centered_text(ctx, labels[main_get_edit_field()], drawing_data.label_font, EDIT_LABEL_Y,
                         drawing_data.accent_color);
  // the time being entered
  prv_draw_edit_time(ctx);
  // primary action button
  prv_draw_action_button(ctx);
}

//////////////////////////////////////////////////////////////////////////////////////////////////
// List View
//

// Draw a play, pause or done indicator
static void prv_draw_state_icon(GContext *ctx, GPoint center, CountdownTimer *timer, GColor color) {
  if (prv_timer_done(timer)) {
    graphics_context_set_fill_color(ctx, color);
    graphics_fill_rect(ctx, GRect(center.x - 6, center.y - 6, 12, 12), 2, GCornersAll);
  } else if (countdown_timer_get_paused(timer)) {
    graphics_context_set_fill_color(ctx, color);
    graphics_fill_rect(ctx, GRect(center.x - 6, center.y - 7, 4, 14), 1, GCornersAll);
    graphics_fill_rect(ctx, GRect(center.x + 2, center.y - 7, 4, 14), 1, GCornersAll);
  } else {
    graphics_context_set_fill_color(ctx, color);
    if (prv_play_path) {
      gpath_move_to(prv_play_path, center);
      gpath_draw_filled(ctx, prv_play_path);
    }
  }
}

// Draw one row of the timer list
static void prv_draw_list_row(GContext *ctx, GRect rect, uint8_t item_index, bool selected,
                              int64_t now_ms) {
  GColor background = selected ? drawing_data.accent_color : drawing_data.dial_color;
  GColor foreground = selected ? GColorBlack : GColorWhite;
  GColor icon_color = selected ? GColorBlack : drawing_data.accent_color;
  GColor bar_fill = selected ? GColorBlack : drawing_data.accent_color;

  graphics_context_set_fill_color(ctx, background);
  graphics_fill_rect(ctx, rect, LIST_ROW_RADIUS, GCornersAll);

  if (item_index == 0) {
    // keep the plus the same size and position as the timer state icons
    GPoint icon_center = GPoint(rect.origin.x + LIST_ICON_X, rect.origin.y + rect.size.h / 2 - 2);
    const int16_t arm = 6;
    const int16_t thickness = 3;
    const int16_t half = thickness / 2;
    // Odd arm length and thickness keep both legs the same length on every side.
    graphics_context_set_fill_color(ctx, foreground);
    graphics_fill_rect(ctx,
                       GRect(icon_center.x - arm, icon_center.y - half, arm * 2 + 1, thickness),
                       half, GCornersAll);
    graphics_fill_rect(ctx,
                       GRect(icon_center.x - half, icon_center.y - arm, thickness, arm * 2 + 1),
                       half, GCornersAll);
    GRect label_rect = rect;
    label_rect.origin.x += 44;
    label_rect.size.w -= 54;
    prv_draw_rect_text(ctx, "NEW TIMER", drawing_data.button_font, label_rect, foreground);
    return;
  }

  CountdownTimer *timer = main_get_timer(item_index - 1);
  if (!timer) {
    return;
  }

  // state icon on the left
  prv_draw_state_icon(ctx, GPoint(rect.origin.x + LIST_ICON_X, rect.origin.y + rect.size.h / 2 - 2),
                      timer, icon_color);

  // remaining time, or the original duration once the timer has stopped
  int64_t duration = countdown_timer_get_duration(timer);
  bool paused = countdown_timer_get_paused(timer);
  int64_t remaining = paused ? countdown_timer_get_current_time(timer)
                             : countdown_timer_get_current_time_at(timer, now_ms);
  bool done = countdown_timer_get_expired(timer) || (paused && remaining == 0);
  int64_t display_value = done ? duration : remaining;
  char buff[24];
  prv_format_value(buff, sizeof(buff), display_value);
  GFont font = selected ? drawing_data.time_font : drawing_data.list_preview_time_font;
  GRect text_rect = rect;
  text_rect.origin.x += LIST_TEXT_LEFT_INSET;
  text_rect.size.w -= LIST_TEXT_LEFT_INSET + LIST_TEXT_RIGHT_INSET;
  text_rect.size.h -= 10;
  if (prv_text_size(buff, font).w > text_rect.size.w) {
    font = selected ? drawing_data.field_font : drawing_data.footer_time_font;
  }
  prv_draw_rect_text(ctx, buff, font, text_rect, foreground);

  // progress bar
  int16_t bar_x = rect.origin.x + LIST_BAR_INSET;
  int16_t bar_y = rect.origin.y + rect.size.h - LIST_BAR_BOTTOM;
  int16_t bar_w = rect.size.w - LIST_BAR_INSET * 2;
  graphics_context_set_fill_color(ctx, drawing_data.track_color);
  graphics_fill_rect(ctx, GRect(bar_x, bar_y, bar_w, LIST_BAR_HEIGHT), 1, GCornersAll);
  if (duration > 0 && remaining > 0) {
    int16_t fill = (int16_t)((int64_t)bar_w * remaining / duration);
    if (fill > 0) {
      graphics_context_set_fill_color(ctx, bar_fill);
      graphics_fill_rect(ctx, GRect(bar_x, bar_y, fill, LIST_BAR_HEIGHT), 1, GCornersAll);
    }
  }
}

// Draw the timer list
static void prv_render_list(GContext *ctx) {
  prv_draw_ring(ctx, 0, TRIG_MAX_ANGLE, RING_FRAME_THICKNESS, drawing_data.track_color);
  int64_t now_ms = countdown_timer_get_epoch_ms();
  uint8_t selected = main_get_list_selected();
  uint8_t count = main_get_timer_count();
  if (selected > 0) {
    prv_draw_list_row(ctx, prv_list_prev_rect(), selected - 1, false, now_ms);
  }
  if (selected < count) {
    prv_draw_list_row(ctx, prv_list_next_rect(), selected + 1, false, now_ms);
  }
  prv_draw_list_row(ctx, prv_list_current_rect(), selected, true, now_ms);
}

// Redraw only the visible rows that contain running timers
static bool prv_try_incremental_list(GContext *ctx) {
  uint8_t selected = main_get_list_selected();
  uint8_t count = main_get_timer_count();
  if (!prv_list_state.tracked || selected != prv_list_state.selected ||
      count != prv_list_state.count) {
    return false;
  }
  int64_t now_ms = countdown_timer_get_epoch_ms();
  if (selected >= 2) {
    CountdownTimer *timer = main_get_timer(selected - 2);
    if (timer && !countdown_timer_get_paused(timer)) {
      prv_draw_list_row(ctx, prv_list_prev_rect(), selected - 1, false, now_ms);
    }
  }
  if (selected > 0) {
    CountdownTimer *timer = main_get_timer(selected - 1);
    if (timer && !countdown_timer_get_paused(timer)) {
      prv_draw_list_row(ctx, prv_list_current_rect(), selected, true, now_ms);
    }
  }
  if (selected < count) {
    CountdownTimer *timer = main_get_timer(selected);
    if (timer && !countdown_timer_get_paused(timer)) {
      prv_draw_list_row(ctx, prv_list_next_rect(), selected + 1, false, now_ms);
    }
  }
  return true;
}

//////////////////////////////////////////////////////////////////////////////////////////////////
// Detail View
//

// Format a clock time without AM/PM so it can use the LECO numbers font
static void prv_format_clock_at(time_t when, char *buff, size_t buff_size) {
  bool is_24h = clock_is_24h_style();
  time_t minute = when / 60;
  for (uint8_t ii = 0; ii < CLOCK_CACHE_SIZE; ii++) {
    ClockCacheEntry *entry = &prv_clock_cache[ii];
    if (entry->valid && entry->when == minute && entry->is_24h == is_24h) {
      size_t length = strlen(entry->text);
      if (length >= buff_size) {
        length = buff_size - 1;
      }
      memcpy(buff, entry->text, length);
      buff[length] = '\0';
      return;
    }
  }
  struct tm tm = *localtime(&when);
  strftime(buff, buff_size, is_24h ? "%H:%M" : "%I:%M", &tm);
  // 24h keeps the leading zero; 12h strips it
  if (!is_24h && buff[0] == '0') {
    memmove(buff, buff + 1, strlen(buff));
  }
  ClockCacheEntry *entry = &prv_clock_cache[prv_clock_cache_next];
  prv_clock_cache_next = (prv_clock_cache_next + 1) % CLOCK_CACHE_SIZE;
  entry->when = minute;
  entry->is_24h = is_24h;
  entry->valid = true;
  size_t length = strlen(buff);
  if (length >= sizeof(entry->text)) {
    length = sizeof(entry->text) - 1;
  }
  memcpy(entry->text, buff, length);
  entry->text[length] = '\0';
}

// Draw a short label followed by a LECO time value
static void prv_draw_detail_label_time(GContext *ctx, const char *label, const char *time,
                                       int16_t center_y) {
  GSize label_size = prv_text_size(label, drawing_data.label_font);
  GSize time_size = prv_text_size(time, drawing_data.footer_time_font);
  const int16_t gap = 6;
  int16_t total = label_size.w + gap + time_size.w;
  int16_t x = DETAIL_CENTER_X - total / 2;
  int16_t height = 30;
  GRect label_rect = GRect(x, center_y - height / 2, label_size.w, height);
  GRect time_rect = GRect(x + label_size.w + gap, center_y - height / 2, time_size.w, height);
  prv_draw_rect_text(ctx, label, drawing_data.label_font, label_rect, GColorLightGray);
  prv_draw_rect_text(ctx, time, drawing_data.footer_time_font, time_rect, GColorLightGray);
}

// Pick the largest font that fits the countdown
static GFont prv_detail_countdown_font(const char *text) {
  GFont font = drawing_data.detail_time_font;
  if (prv_text_size(text, font).w > DETAIL_TIME_MAX_WIDTH) {
    font = drawing_data.detail_time_font_small;
  }
  if (prv_text_size(text, font).w > DETAIL_TIME_MAX_WIDTH) {
    font = drawing_data.detail_time_font_smaller;
  }
  return font;
}

// Draw the detail UI from scratch and remember the state for tick updates
static void prv_render_detail_full(GContext *ctx) {
  CountdownTimer *timer = main_get_detail_timer();
  if (!timer) {
    prv_draw_centered_text(ctx, "NO TIMER", drawing_data.label_font, SCREEN_CENTER,
                           GColorLightGray);
    return;
  }
  bool paused = countdown_timer_get_paused(timer);
  int64_t remaining = paused ? countdown_timer_get_current_time(timer)
                             : countdown_timer_get_current_time_at(
                                   timer, countdown_timer_get_epoch_ms());
  bool done = countdown_timer_get_expired(timer) || (paused && remaining == 0);
  bool alarm = main_get_alarm_active();
  bool delete_confirm = main_get_delete_confirm();
  prv_draw_detail_ring(ctx, done, remaining);

  const char *header = done ? "TIME'S UP" : "TIMER";
  prv_draw_detail_text(ctx, header, drawing_data.label_font, DETAIL_HEADER_Y,
                       drawing_data.accent_color);

  char buff[24];
  prv_format_value(buff, sizeof(buff), done ? 0 : remaining);
  GFont countdown_font = prv_detail_countdown_font(buff);
  GRect countdown_rect = prv_detail_text_rect(buff, countdown_font, DETAIL_TIME_Y);
  graphics_context_set_text_color(ctx, GColorWhite);
  graphics_draw_text(ctx, buff, countdown_font, countdown_rect, GTextOverflowModeFill,
                     GTextAlignmentCenter, NULL);

  // current time of day below the countdown
  time_t now = time(NULL);
  char clock_buff[16];
  prv_format_clock_at(now, clock_buff, sizeof(clock_buff));
  GRect clock_rect = prv_detail_text_rect(clock_buff, drawing_data.clock_font, DETAIL_CLOCK_Y);
  graphics_context_set_text_color(ctx, GColorLightGray);
  graphics_draw_text(ctx, clock_buff, drawing_data.clock_font, clock_rect, GTextOverflowModeFill,
                     GTextAlignmentCenter, NULL);

  char footer_time[16] = "";
  if (done) {
    char duration_buff[16];
    prv_format_value(duration_buff, sizeof(duration_buff), countdown_timer_get_duration(timer));
    prv_draw_detail_label_time(ctx, "SET", duration_buff, DETAIL_FOOTER_Y);
  } else if (paused) {
    prv_draw_detail_text(ctx, "PAUSED", drawing_data.label_font, DETAIL_FOOTER_Y, GColorLightGray);
  } else {
    time_t end_time = now + remaining / MSEC_IN_SEC;
    prv_format_clock_at(end_time, footer_time, sizeof(footer_time));
    prv_draw_detail_label_time(ctx, "ENDS", footer_time, DETAIL_FOOTER_Y);
  }

  const char *hint;
  GColor hint_color = drawing_data.track_color;
  if (delete_confirm) {
    hint = "PRESS DELETE AGAIN";
    hint_color = GColorRed;
  } else if (alarm) {
    hint = "TAP TO STOP";
    hint_color = GColorLightGray;
  } else if (done) {
    hint = "TAP TO RESTART";
  } else if (paused) {
    hint = "TAP TO RESUME";
  } else {
    hint = "TAP TO PAUSE";
  }
  prv_draw_detail_text(ctx, hint, drawing_data.label_font, DETAIL_HINT_Y, hint_color);

  prv_detail_state.tracked = false;
  if (!done && !paused && !alarm) {
    prv_detail_state.tracked = true;
    prv_detail_state.timer = timer;
    prv_detail_state.duration = countdown_timer_get_duration(timer);
    prv_detail_state.delete_confirm = delete_confirm;
    prv_detail_state.ring_angle = prv_detail_ring_angle(timer, false, remaining);
    snprintf(prv_detail_state.countdown, sizeof(prv_detail_state.countdown), "%s", buff);
    prv_detail_state.countdown_font = countdown_font;
    prv_detail_state.countdown_rect = countdown_rect;
    snprintf(prv_detail_state.clock, sizeof(prv_detail_state.clock), "%s", clock_buff);
    prv_detail_state.clock_rect = clock_rect;
    snprintf(prv_detail_state.footer_time, sizeof(prv_detail_state.footer_time), "%s",
             footer_time);
  }
}

// Patch only the changing pixels of a running detail screen
static bool prv_try_incremental_detail(GContext *ctx) {
  CountdownTimer *timer = main_get_detail_timer();
  if (!timer || !prv_detail_state.tracked || timer != prv_detail_state.timer) {
    return false;
  }
  if (main_get_alarm_active() || main_get_delete_confirm() != prv_detail_state.delete_confirm) {
    return false;
  }
  if (countdown_timer_get_paused(timer)) {
    return false;
  }
  int64_t duration = countdown_timer_get_duration(timer);
  if (duration != prv_detail_state.duration) {
    return false;
  }
  int64_t remaining = countdown_timer_get_current_time_at(timer, countdown_timer_get_epoch_ms());
  if (countdown_timer_get_expired(timer) || remaining == 0) {
    return false;
  }
  time_t now = time(NULL);
  char footer_time[16];
  prv_format_clock_at(now + remaining / MSEC_IN_SEC, footer_time, sizeof(footer_time));
  if (strcmp(footer_time, prv_detail_state.footer_time) != 0) {
    return false;
  }

  // Move the progress arc edge to the new angle
  int32_t angle = prv_detail_ring_angle(timer, false, remaining);
  if (angle < prv_detail_state.ring_angle) {
    int32_t overlap = DEG_TO_TRIGANGLE(2);
    int32_t track_end = prv_detail_state.ring_angle + overlap;
    if (track_end > TRIG_MAX_ANGLE) {
      track_end = TRIG_MAX_ANGLE;
    }
    prv_draw_ring(ctx, angle, track_end, RING_THICKNESS, drawing_data.track_color);
  } else if (angle > prv_detail_state.ring_angle) {
    prv_draw_ring(ctx, prv_detail_state.ring_angle, angle, RING_THICKNESS,
                  drawing_data.accent_color);
  }
  prv_detail_state.ring_angle = angle;

  // Redraw the countdown only if its text or font changed
  char buff[24];
  prv_format_value(buff, sizeof(buff), remaining);
  GFont countdown_font = prv_detail_countdown_font(buff);
  if (countdown_font != prv_detail_state.countdown_font ||
      strcmp(buff, prv_detail_state.countdown) != 0) {
    GRect rect = prv_detail_text_rect(buff, countdown_font, DETAIL_TIME_Y);
    graphics_context_set_fill_color(ctx, GColorBlack);
    graphics_fill_rect(ctx, prv_detail_state.countdown_rect, 0, GCornerNone);
    graphics_fill_rect(ctx, rect, 0, GCornerNone);
    graphics_context_set_text_color(ctx, GColorWhite);
    graphics_draw_text(ctx, buff, countdown_font, rect, GTextOverflowModeFill,
                       GTextAlignmentCenter, NULL);
    snprintf(prv_detail_state.countdown, sizeof(prv_detail_state.countdown), "%s", buff);
    prv_detail_state.countdown_font = countdown_font;
    prv_detail_state.countdown_rect = rect;
  }

  // Redraw the clock only when its minute changes
  char clock_buff[16];
  prv_format_clock_at(now, clock_buff, sizeof(clock_buff));
  if (strcmp(clock_buff, prv_detail_state.clock) != 0) {
    GRect rect = prv_detail_text_rect(clock_buff, drawing_data.clock_font, DETAIL_CLOCK_Y);
    graphics_context_set_fill_color(ctx, GColorBlack);
    graphics_fill_rect(ctx, prv_detail_state.clock_rect, 0, GCornerNone);
    graphics_fill_rect(ctx, rect, 0, GCornerNone);
    graphics_context_set_text_color(ctx, GColorLightGray);
    graphics_draw_text(ctx, clock_buff, drawing_data.clock_font, rect, GTextOverflowModeFill,
                       GTextAlignmentCenter, NULL);
    snprintf(prv_detail_state.clock, sizeof(prv_detail_state.clock), "%s", clock_buff);
    prv_detail_state.clock_rect = rect;
  }
  return true;
}

//////////////////////////////////////////////////////////////////////////////////////////////////
// API Implementation
//

// Hit test a touch point
int8_t drawing_hit_test(GPoint point) {
  switch (main_get_screen()) {
  case ScreenList: {
    GRect current = prv_list_current_rect();
    if (grect_contains_point(&current, &point)) {
      return DRAWING_HIT_LIST_CURRENT;
    }
    if (main_get_list_selected() > 0) {
      GRect prev = prv_list_prev_rect();
      if (grect_contains_point(&prev, &point)) {
        return DRAWING_HIT_LIST_PREV;
      }
    }
    if (main_get_list_selected() < main_get_timer_count()) {
      GRect next = prv_list_next_rect();
      if (grect_contains_point(&next, &point)) {
        return DRAWING_HIT_LIST_NEXT;
      }
    }
    return DRAWING_HIT_NONE;
  }
  case ScreenDetail: {
    // the action bar occupies the right edge of the screen
    if (point.x >= SCREEN_CENTER * 2 - ACTION_BAR_WIDTH) {
      int16_t third = (SCREEN_CENTER * 2) / 3;
      if (point.y < third) {
        return DRAWING_HIT_EDIT;
      } else if (point.y < third * 2) {
        return DRAWING_HIT_PLAYPAUSE;
      }
      return DRAWING_HIT_DELETE;
    }
    int32_t distance_squared = prv_center_distance_squared(point);
    return distance_squared <= (DIAL_HIT_INNER_RADIUS * DIAL_HIT_INNER_RADIUS) ? DRAWING_HIT_CENTER
                                                                               : DRAWING_HIT_NONE;
  }
  case ScreenEdit: {
    int32_t distance_squared = prv_center_distance_squared(point);
    // the action button sits inside the center region
    GRect button = prv_button_bounds();
    if (grect_contains_point(&button, &point)) {
      return DRAWING_HIT_START;
    }
    // tapping a time field moves focus to it
    for (uint8_t ii = 0; ii < EditFieldCount; ii++) {
      GRect field = prv_edit_field_rect((EditField)ii);
      field.origin.x -= FIELD_HIT_PADDING_X;
      field.origin.y -= FIELD_HIT_PADDING_Y;
      field.size.w += FIELD_HIT_PADDING_X * 2;
      field.size.h += FIELD_HIT_PADDING_Y * 2;
      if (grect_contains_point(&field, &point)) {
        switch ((EditField)ii) {
        case EditFieldHr:
          return DRAWING_HIT_FIELD_HR;
        case EditFieldMin:
          return DRAWING_HIT_FIELD_MIN;
        case EditFieldSec:
          return DRAWING_HIT_FIELD_SEC;
        default:
          break;
        }
      }
    }
    // the center region advances to the next field
    if (distance_squared <= (DIAL_HIT_INNER_RADIUS * DIAL_HIT_INNER_RADIUS)) {
      return DRAWING_HIT_NEXT;
    }
    // find the closest dial digit
    uint8_t nearest = 0;
    int32_t nearest_distance_squared = 0x7FFFFFFF;
    for (uint8_t ii = 0; ii < 10; ii++) {
      GPoint digit_point = prv_digit_point(ii);
      int32_t dx = point.x - digit_point.x;
      int32_t dy = point.y - digit_point.y;
      int32_t digit_distance_squared = dx * dx + dy * dy;
      if (digit_distance_squared < nearest_distance_squared) {
        nearest = ii;
        nearest_distance_squared = digit_distance_squared;
      }
    }
    int32_t hit_radius = DIAL_NODE_RADIUS + 12;
    if (nearest_distance_squared <= hit_radius * hit_radius) {
      return nearest;
    }
    return DRAWING_HIT_NONE;
  }
  }
  return DRAWING_HIT_NONE;
}

// Render everything to the screen
void drawing_render(Layer *layer, GContext *ctx) {
  PrvPendingMode mode = prv_pending_mode;
  prv_pending_mode = PrvPendingNone;
  bool tick = (mode == PrvPendingTick);
  Screen screen = main_get_screen();
  if (screen == ScreenList && tick && prv_try_incremental_list(ctx)) {
    return;
  }
  if (screen == ScreenDetail && tick && prv_try_incremental_detail(ctx)) {
    return;
  }

  // Full redraw: the window is transparent, so paint the black background here
  GRect bounds = layer_get_bounds(layer);
  graphics_context_set_fill_color(ctx, GColorBlack);
  graphics_fill_rect(ctx, bounds, 0, GCornerNone);
  prv_detail_state.tracked = false;
  prv_list_state.tracked = false;
  switch (screen) {
  case ScreenList:
    prv_list_state.tracked = true;
    prv_list_state.selected = main_get_list_selected();
    prv_list_state.count = main_get_timer_count();
    prv_render_list(ctx);
    break;
  case ScreenDetail:
    prv_render_detail_full(ctx);
    break;
  case ScreenEdit:
    prv_render_edit(ctx);
    break;
  }
}

// Mark the layer dirty to force a full refresh
void drawing_update(void) {
  prv_pending_mode = PrvPendingFull;
  if (drawing_data.layer) {
    layer_mark_dirty(drawing_data.layer);
  }
}

// Mark the layer dirty to update only what changes on a countdown tick
void drawing_update_tick(void) {
  if (prv_pending_mode != PrvPendingFull) {
    prv_pending_mode = PrvPendingTick;
  }
  if (drawing_data.layer) {
    layer_mark_dirty(drawing_data.layer);
  }
}

// Initialize the singleton drawing data
void drawing_initialize(Layer *layer) {
  drawing_data.layer = layer;
  prv_play_path = gpath_create(&prv_play_path_info);
  drawing_data.field_font = fonts_get_system_font(FONT_KEY_LECO_26_BOLD_NUMBERS_AM_PM);
  drawing_data.number_font = fonts_get_system_font(FONT_KEY_LECO_36_BOLD_NUMBERS);
  drawing_data.label_font = fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD);
  drawing_data.button_font = fonts_get_system_font(FONT_KEY_GOTHIC_18_BOLD);
  drawing_data.time_font = fonts_get_system_font(FONT_KEY_LECO_42_NUMBERS);
  drawing_data.detail_time_font = fonts_get_system_font(FONT_KEY_LECO_42_NUMBERS);
  drawing_data.detail_time_font_small = fonts_get_system_font(FONT_KEY_LECO_36_BOLD_NUMBERS);
  drawing_data.detail_time_font_smaller = fonts_get_system_font(FONT_KEY_LECO_32_BOLD_NUMBERS);
  drawing_data.clock_font = fonts_get_system_font(FONT_KEY_LECO_32_BOLD_NUMBERS);
  drawing_data.list_preview_font = fonts_get_system_font(FONT_KEY_GOTHIC_24_BOLD);
  drawing_data.list_preview_time_font = fonts_get_system_font(FONT_KEY_LECO_26_BOLD_NUMBERS_AM_PM);
  drawing_data.footer_time_font = fonts_get_system_font(FONT_KEY_LECO_20_BOLD_NUMBERS);
  drawing_data.accent_color = GColorPictonBlue;
  drawing_data.track_color = GColorDarkGray;
  drawing_data.dial_color = GColorOxfordBlue;
}

// Destroy the singleton drawing data
void drawing_terminate(void) {
  if (prv_play_path) {
    gpath_destroy(prv_play_path);
    prv_play_path = NULL;
  }
}
