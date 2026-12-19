// @file main.c
// @brief Main logic for Round Timer
//
// Contains the higher level logic code for the touch driven round timer.
//
// @author rmt/src, Eric D. Phillips
// @date August 27, 2015
// @bugs No known bugs

#include "main.h"
#include "countdown_timer.h"
#include "drawing.h"
#include "utility.h"
#include <pebble.h>
#include <string.h>

// Main constants
#define TAP_MOVE_SLOP 12
#define TAP_MAX_DURATION_MS 600
#define SWIPE_MIN_DISTANCE 30
#define TIMER_MAX 8
#define TIMER_LIST_PERSIST_KEY 0x54494D31
#define REFRESH_DELAY_MS 1000
#define REFRESH_ALIGNMENT_MS 5
#define ALARM_VIBRATION_MS 20000
#define DELETE_CONFIRM_MS 3000
#define MIN_TIMER_MS 1000
#define BUTTON_HOLD_REPEAT_MS 100
#define REPEATING_CLICK_THRESHOLD 10

// Vibration sequence
static const uint32_t vibe_sequence[] = {150, 200, 300};
static const VibePattern vibe_pattern = {
    .durations = vibe_sequence,
    .num_segments = ARRAY_LENGTH(vibe_sequence),
};

// Main data structure
static struct {
  Window *window;                     //< The base window for the application
  Layer *layer;                       //< The base layer on which everything will be drawn
  Screen screen;                      //< The screen currently being displayed
  Screen updown_repeat_screen;        //< The screen where the current up/down press started
  bool updown_repeat_allowed;         //< Whether held up/down repeats should keep acting
  AppTimer *app_timer;                //< The AppTimer to keep the screen refreshing
  AppTimer *delete_confirm_timer;     //< Timer that clears the delete confirmation
  EditField edit_field;               //< The time field currently being entered
  uint8_t edit_value[EditFieldCount]; //< The committed values of the time fields
  int8_t pending_digit;               //< The digit waiting for a second digit, or -1
  Screen edit_return_screen;          //< The screen to return to after editing
  CountdownTimer *edit_timer;         //< The timer being edited, or NULL for a new one
  CountdownTimer *detail_timer;       //< The timer shown in the detail screen
  CountdownTimer *timers[TIMER_MAX];  //< All timers
  uint8_t timer_count;                //< The number of timers
  bool timers_dirty;                  //< Whether timers differ from persisted data
  uint8_t list_selected;              //< The selected list item, 0 is the add item
  bool alarm_active;                  //< Whether a timer is currently sounding
  int64_t alarm_start_ms;             //< The time the current alarm started
  bool delete_confirm;                //< Whether delete is waiting for a second tap
  bool touch_tracking;                //< Whether a touch gesture is being tracked
  bool touch_moved;                   //< Whether the tracked touch moved beyond the tap slop
  GPoint touch_start_point;           //< The touch position where the gesture started
  uint16_t touch_start_ms;            //< The millisecond counter when the touch gesture started
  time_t touch_start_sec;             //< The monotonic second when the touch gesture started
  ActionBarLayer *action_bar;         //< The right side action bar on the detail screen
  GBitmap *edit_icon;                 //< Action bar edit icon
  GBitmap *play_icon;                 //< Action bar play icon
  GBitmap *pause_icon;                //< Action bar pause icon
  GBitmap *delete_icon;               //< Action bar delete icon
  bool action_bar_visible;            //< Whether the action bar is currently shown
  GBitmap *action_bar_middle_icon;    //< The icon currently in the middle slot
} main_data;

// Function declarations
static void prv_app_timer_callback(void *data);
static void prv_click_config_provider(void *ctx);
static void prv_sync_action_bar(void);
static void prv_refresh(void);
static void prv_tick_refresh(void);
static void prv_dedupe_timer_list(void);

//////////////////////////////////////////////////////////////////////////////////////////////////
// Private Functions
//

// Show or hide the right side action bar and update its icons
static void prv_sync_action_bar(void) {
  if (!main_data.action_bar) {
    return;
  }
  Layer *layer = action_bar_layer_get_layer(main_data.action_bar);
  bool detail = main_data.screen == ScreenDetail && main_data.detail_timer != NULL;
  if (!detail) {
    if (main_data.action_bar_visible) {
      layer_set_hidden(layer, true);
      main_data.action_bar_visible = false;
    }
    return;
  }

  CountdownTimer *timer = main_data.detail_timer;
  GBitmap *middle = countdown_timer_get_paused(timer) ? main_data.play_icon : main_data.pause_icon;
  bool was_visible = main_data.action_bar_visible;
  if (!was_visible) {
    action_bar_layer_set_icon(main_data.action_bar, BUTTON_ID_UP, main_data.edit_icon);
    action_bar_layer_set_icon(main_data.action_bar, BUTTON_ID_DOWN, main_data.delete_icon);
  }
  if (!was_visible || middle != main_data.action_bar_middle_icon) {
    action_bar_layer_set_icon(main_data.action_bar, BUTTON_ID_SELECT, middle);
    main_data.action_bar_middle_icon = middle;
  }
  if (!was_visible) {
    layer_set_hidden(layer, false);
    main_data.action_bar_visible = true;
  }
}

// Sync the action bar and redraw the main layer
static void prv_refresh(void) {
  prv_sync_action_bar();
  drawing_update();
}

// Sync the action bar and redraw only the parts that change on a countdown tick
static void prv_tick_refresh(void) {
  prv_sync_action_bar();
  drawing_update_tick();
}

// Add one app glance slice
static void prv_add_glance_slice(AppGlanceReloadSession *session, const char *text,
                                 time_t expiration_time) {
  const AppGlanceSlice slice = {
      .layout.subtitle_template_string = text,
      .expiration_time = expiration_time,
  };
  AppGlanceResult result = app_glance_add_slice(session, slice);
  if (result != APP_GLANCE_RESULT_SUCCESS) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Failed to add app glance slice: %d", result);
  }
}

// Show a running last-viewed timer under the app name in the launcher
static void prv_update_app_glance(AppGlanceReloadSession *session, size_t limit, void *context) {
  if (limit < 1) {
    return;
  }
  CountdownTimer *timer =
      countdown_timer_list_get_last_updated_timer(main_data.timers, main_data.timer_count);
  // only running timers appear as the launcher subtitle
  if (!timer || countdown_timer_get_paused(timer)) {
    return;
  }
  time_t expiration_time = time(NULL) + countdown_timer_get_current_time(timer) / MSEC_IN_SEC;
  char buff[48];
  snprintf(buff, sizeof(buff), "{time_until(%ld)|format('%%fT')}", (long)expiration_time);
  prv_add_glance_slice(session, buff, expiration_time);
}

// Get the maximum value of an edit field
static uint8_t prv_field_max(EditField field) { return field == EditFieldHr ? 99 : 59; }

// Clamp the list selection to a valid item
static void prv_clamp_list_selected(void) {
  if (main_data.timer_count == 0) {
    main_data.list_selected = 0;
  } else if (main_data.list_selected > main_data.timer_count) {
    main_data.list_selected = main_data.timer_count;
  }
}

// Check whether any timer is running
static bool prv_any_running(void) {
  for (uint8_t ii = 0; ii < main_data.timer_count; ii++) {
    if (!countdown_timer_get_paused(main_data.timers[ii])) {
      return true;
    }
  }
  return false;
}

// Check whether a visible list row belongs to a running timer
static bool prv_list_visible_running(void) {
  uint8_t selected = main_data.list_selected;
  uint8_t count = main_data.timer_count;
  if (selected >= 2 && !countdown_timer_get_paused(main_data.timers[selected - 2])) {
    return true;
  }
  if (selected > 0 && selected <= count &&
      !countdown_timer_get_paused(main_data.timers[selected - 1])) {
    return true;
  }
  if (selected < count && !countdown_timer_get_paused(main_data.timers[selected])) {
    return true;
  }
  return false;
}

// Cancel the refresh timer
static void prv_cancel_app_timer(void) {
  if (main_data.app_timer) {
    app_timer_cancel(main_data.app_timer);
    main_data.app_timer = NULL;
  }
}

// Ensure a refresh timer is running when something needs updating
static void prv_ensure_app_timer(void) {
  if (main_data.app_timer) {
    return;
  }
  if (!prv_any_running() && !main_data.alarm_active) {
    return;
  }
  main_data.app_timer = app_timer_register(REFRESH_DELAY_MS, prv_app_timer_callback, NULL);
}

// Save the timer list to persistent storage
static void prv_save_timers(void) {
  countdown_timer_list_save(main_data.timers, main_data.timer_count, TIMER_LIST_PERSIST_KEY);
  main_data.timers_dirty = false;
}

// Stop a sounding alarm
static bool prv_stop_alarm(void) {
  if (!main_data.alarm_active) {
    return false;
  }
  main_data.alarm_active = false;
  main_data.alarm_start_ms = 0;
  vibes_cancel();
  prv_refresh();
  return true;
}

// Clear the delete confirmation
static void prv_cancel_delete_confirm(void) {
  if (main_data.delete_confirm_timer) {
    app_timer_cancel(main_data.delete_confirm_timer);
    main_data.delete_confirm_timer = NULL;
  }
  if (main_data.delete_confirm) {
    main_data.delete_confirm = false;
    prv_refresh();
  }
}

// Delete confirmation timeout
static void prv_delete_confirm_callback(void *data) {
  main_data.delete_confirm_timer = NULL;
  main_data.delete_confirm = false;
  prv_refresh();
}

// Get the timer index by pointer
static int16_t prv_timer_index(CountdownTimer *timer) {
  return countdown_timer_list_get_timer_index(main_data.timers, main_data.timer_count, timer);
}

// Load the edit values from a timer's duration
static void prv_load_edit_values(CountdownTimer *timer) {
  int64_t duration = timer ? countdown_timer_get_duration(timer) : 0;
  uint16_t hr = duration / MSEC_IN_HR;
  uint16_t min = duration % MSEC_IN_HR / MSEC_IN_MIN;
  uint16_t sec = duration % MSEC_IN_MIN / MSEC_IN_SEC;
  main_data.edit_value[EditFieldHr] = hr > 99 ? 99 : hr;
  main_data.edit_value[EditFieldMin] = min > 59 ? 59 : min;
  main_data.edit_value[EditFieldSec] = sec > 59 ? 59 : sec;
  main_data.pending_digit = -1;
  main_data.edit_field = EditFieldMin;
}

// Open the edit screen for a new timer or an existing timer
static void prv_open_edit(CountdownTimer *timer, Screen return_screen) {
  main_data.edit_timer = timer;
  main_data.edit_return_screen = return_screen;
  prv_load_edit_values(timer);
  prv_cancel_delete_confirm();
  main_data.screen = ScreenEdit;
  prv_refresh();
}

// Open the detail screen for a timer
static void prv_open_detail(CountdownTimer *timer) {
  if (!timer) {
    return;
  }
  main_data.detail_timer = timer;
  countdown_timer_mark_viewed(timer);
  main_data.timers_dirty = true;
  int16_t index = prv_timer_index(timer);
  if (index >= 0) {
    main_data.list_selected = index + 1;
  }
  prv_cancel_delete_confirm();
  main_data.screen = ScreenDetail;
  prv_refresh();
}

// Start sounding an alarm for an expired timer
static void prv_start_alarm(CountdownTimer *timer) {
  if (!timer) {
    return;
  }
  prv_open_detail(timer);
  main_data.alarm_active = true;
  main_data.alarm_start_ms = countdown_timer_get_epoch_ms();
  vibes_cancel();
  vibes_enqueue_custom_pattern(vibe_pattern);
  prv_refresh();
}

// Start or pause the timer shown in the detail screen
static void prv_toggle_detail_timer(void) {
  CountdownTimer *timer = main_data.detail_timer;
  if (!timer) {
    return;
  }
  if (countdown_timer_get_paused(timer)) {
    if (countdown_timer_get_current_time(timer) <= 0) {
      countdown_timer_update(timer, countdown_timer_get_duration(timer), false);
    }
    countdown_timer_start(timer);
  } else {
    countdown_timer_stop(timer);
  }
  prv_save_timers();
  prv_ensure_app_timer();
  prv_refresh();
}

// Restart the timer shown in the detail screen
static void prv_restart_detail_timer(void) {
  CountdownTimer *timer = main_data.detail_timer;
  if (!timer) {
    return;
  }
  prv_stop_alarm();
  countdown_timer_update(timer, countdown_timer_get_duration(timer), false);
  countdown_timer_start(timer);
  prv_save_timers();
  prv_ensure_app_timer();
  prv_refresh();
}

// Delete the timer shown in the detail screen
static void prv_delete_detail_timer(void) {
  CountdownTimer *timer = main_data.detail_timer;
  if (!timer) {
    return;
  }
  int16_t index = prv_timer_index(timer);
  if (index < 0) {
    return;
  }
  prv_stop_alarm();
  countdown_timer_destroy(timer);
  countdown_timer_list_remove(main_data.timers, &main_data.timer_count, index);
  if (main_data.edit_timer == timer) {
    main_data.edit_timer = NULL;
  }
  main_data.detail_timer = NULL;
  main_data.list_selected = main_data.timer_count > 0 ? index + 1 : 0;
  prv_clamp_list_selected();
  main_data.screen = ScreenList;
  prv_dedupe_timer_list();
  prv_cancel_delete_confirm();
  prv_save_timers();
  prv_refresh();
}

// Handle the delete button, asking for confirmation on the first press
static void prv_delete_pressed(void) {
  if (!main_data.delete_confirm) {
    main_data.delete_confirm = true;
    if (main_data.delete_confirm_timer) {
      app_timer_cancel(main_data.delete_confirm_timer);
    }
    main_data.delete_confirm_timer =
        app_timer_register(DELETE_CONFIRM_MS, prv_delete_confirm_callback, NULL);
    prv_refresh();
    return;
  }
  prv_cancel_delete_confirm();
  prv_delete_detail_timer();
}

// Move the list selection
static void prv_list_move(int8_t delta) {
  int16_t item_count = main_data.timer_count + 1;
  int16_t selected = ((int16_t)main_data.list_selected + delta) % item_count;
  if (selected < 0) {
    selected += item_count;
  }
  if (selected != main_data.list_selected) {
    main_data.list_selected = selected;
    prv_refresh();
  }
}

// Activate the selected list item
static void prv_list_activate(void) {
  if (main_data.list_selected == 0) {
    prv_open_edit(NULL, ScreenList);
    return;
  }
  CountdownTimer *timer = main_data.timers[main_data.list_selected - 1];
  if (timer) {
    prv_open_detail(timer);
  }
}

// Remove one timer from the list, clearing any pointers to it
static void prv_remove_timer_at(uint8_t index) {
  main_data.timers_dirty = true;
  CountdownTimer *timer = main_data.timers[index];
  if (timer == main_data.detail_timer) {
    if (main_data.alarm_active) {
      prv_stop_alarm();
    }
    main_data.detail_timer = NULL;
  }
  if (timer == main_data.edit_timer) {
    main_data.edit_timer = NULL;
  }
  countdown_timer_destroy(timer);
  countdown_timer_list_remove(main_data.timers, &main_data.timer_count, index);
}

// Remove stopped or paused timers with the same duration, keeping the one being set
static void prv_remove_duplicate_timers(int64_t duration, CountdownTimer *keep) {
  int16_t index = 0;
  while (index < main_data.timer_count) {
    CountdownTimer *timer = main_data.timers[index];
    if (timer != keep && countdown_timer_get_duration(timer) == duration &&
        countdown_timer_get_paused(timer)) {
      prv_remove_timer_at((uint8_t)index);
    } else {
      index++;
    }
  }
  prv_clamp_list_selected();
}

// Remove older stopped duplicates whenever the timer list is shown
static void prv_dedupe_timer_list(void) {
  CountdownTimer *selected = NULL;
  if (main_data.list_selected > 0 && main_data.list_selected <= main_data.timer_count) {
    selected = main_data.timers[main_data.list_selected - 1];
  }

  for (int16_t i = 0; i < main_data.timer_count; i++) {
    int64_t duration = countdown_timer_get_duration(main_data.timers[i]);
    int16_t j = i + 1;
    while (j < main_data.timer_count) {
      CountdownTimer *timer = main_data.timers[j];
      if (countdown_timer_get_duration(timer) == duration && countdown_timer_get_paused(timer)) {
        prv_remove_timer_at((uint8_t)j);
      } else {
        j++;
      }
    }
  }

  if (selected) {
    int16_t index = prv_timer_index(selected);
    if (index >= 0) {
      main_data.list_selected = index + 1;
    } else {
      prv_clamp_list_selected();
    }
  } else {
    prv_clamp_list_selected();
  }
}

// Commit the time currently being edited
static void prv_commit_edit(void) {
  uint32_t duration_sec = (uint32_t)main_data.edit_value[EditFieldHr] * SEC_IN_MIN * MIN_IN_HR +
                          (uint32_t)main_data.edit_value[EditFieldMin] * SEC_IN_MIN +
                          main_data.edit_value[EditFieldSec];
  int64_t duration = (int64_t)duration_sec * MSEC_IN_SEC;
  if (duration < MIN_TIMER_MS) {
    return;
  }

  CountdownTimer *timer = main_data.edit_timer;
  if (timer && prv_timer_index(timer) < 0) {
    timer = NULL;
  }
  // keep the newly set timer and remove any timer with the same duration
  prv_remove_duplicate_timers(duration, timer);
  if (timer == NULL) {
    timer = countdown_timer_create(duration);
    if (!timer) {
      return;
    }
    countdown_timer_list_add(main_data.timers, TIMER_MAX, &main_data.timer_count, timer);
    countdown_timer_start(timer);
  } else {
    countdown_timer_update(timer, duration, true);
    countdown_timer_start(timer);
  }

  int16_t index = prv_timer_index(timer);
  if (index >= 0) {
    main_data.list_selected = index + 1;
  }
  main_data.detail_timer = timer;
  main_data.edit_timer = NULL;
  prv_stop_alarm();
  main_data.screen = ScreenDetail;
  prv_cancel_delete_confirm();
  prv_save_timers();
  prv_ensure_app_timer();
  prv_refresh();
}

// Commit a pending single digit into the active field
static void prv_commit_pending_digit(void) {
  if (main_data.pending_digit >= 0) {
    main_data.edit_value[main_data.edit_field] = (uint8_t)main_data.pending_digit;
    main_data.pending_digit = -1;
  }
}

// Focus a time field tapped by the user
static void prv_focus_edit_field(EditField field) {
  if (field >= EditFieldCount || field == main_data.edit_field) {
    return;
  }
  prv_commit_pending_digit();
  main_data.edit_field = field;
  prv_refresh();
}

// Start the timer from the START button, regardless of the focused field
static void prv_start_edit(void) {
  prv_commit_pending_digit();
  prv_commit_edit();
  prv_refresh();
}

// Move to the next field, or commit the time after the seconds field
static void prv_advance_field(void) {
  if (main_data.edit_field < EditFieldSec) {
    main_data.edit_field++;
    main_data.pending_digit = -1;
    prv_refresh();
  } else {
    prv_commit_edit();
  }
}

// Commit the field currently being edited and advance
static void prv_commit_field(void) {
  prv_commit_pending_digit();
  prv_advance_field();
}

// Handle a digit tap on the dial
static void prv_digit_tap(uint8_t digit) {
  if (main_data.pending_digit >= 0) {
    // second digit completes the field
    uint16_t value = main_data.pending_digit * 10 + digit;
    uint8_t max = prv_field_max(main_data.edit_field);
    main_data.edit_value[main_data.edit_field] = value > max ? max : value;
    main_data.pending_digit = -1;
    prv_advance_field();
  } else if (digit == 0) {
    // zero commits the field immediately and moves on
    main_data.edit_value[main_data.edit_field] = 0;
    prv_advance_field();
  } else {
    // first digit, wait for the second
    main_data.pending_digit = digit;
    prv_refresh();
  }
}

// Increment or decrement the field currently being edited
static void prv_adjust_edit_field(int8_t delta, int8_t steps) {
  uint8_t max = prv_field_max(main_data.edit_field);
  int16_t value;
  if (main_data.pending_digit >= 0) {
    value = main_data.pending_digit;
    main_data.pending_digit = -1;
  } else {
    value = main_data.edit_value[main_data.edit_field];
  }
  int16_t range = max + 1;
  value = (value + (int16_t)delta * steps) % range;
  if (value < 0) {
    value += range;
  }
  main_data.edit_value[main_data.edit_field] = (uint8_t)value;
  prv_refresh();
}

// Get the number of steps for a click, accelerating while the button is held
static int8_t prv_click_steps(ClickRecognizerRef recognizer) {
  if (click_recognizer_is_repeating(recognizer) &&
      click_number_of_clicks_counted(recognizer) > REPEATING_CLICK_THRESHOLD) {
    return 2;
  }
  return 1;
}

// Handle a tap on the screen
static void prv_handle_tap(GPoint point) {
  if (prv_stop_alarm()) {
    return;
  }
  int8_t hit = drawing_hit_test(point);
  if (main_data.delete_confirm && hit != DRAWING_HIT_DELETE) {
    prv_cancel_delete_confirm();
  }
  switch (main_data.screen) {
  case ScreenList:
    if (hit == DRAWING_HIT_LIST_PREV) {
      prv_list_move(-1);
    } else if (hit == DRAWING_HIT_LIST_NEXT) {
      prv_list_move(1);
    } else if (hit == DRAWING_HIT_LIST_CURRENT) {
      prv_list_activate();
    }
    break;
  case ScreenDetail:
    if (hit == DRAWING_HIT_CENTER || hit == DRAWING_HIT_PLAYPAUSE) {
      prv_toggle_detail_timer();
    } else if (hit == DRAWING_HIT_EDIT) {
      prv_open_edit(main_data.detail_timer, ScreenDetail);
    } else if (hit == DRAWING_HIT_DELETE) {
      prv_delete_pressed();
    }
    break;
  case ScreenEdit:
    if (hit >= 0) {
      prv_digit_tap((uint8_t)hit);
    } else if (hit == DRAWING_HIT_START) {
      prv_start_edit();
    } else if (hit == DRAWING_HIT_NEXT) {
      prv_commit_field();
    } else if (hit == DRAWING_HIT_FIELD_HR) {
      prv_focus_edit_field(EditFieldHr);
    } else if (hit == DRAWING_HIT_FIELD_MIN) {
      prv_focus_edit_field(EditFieldMin);
    } else if (hit == DRAWING_HIT_FIELD_SEC) {
      prv_focus_edit_field(EditFieldSec);
    }
    break;
  }
}

// Handle raw touch events
static void prv_touch_handler(const TouchEvent *event, void *context) {
  switch (event->type) {
  case TouchEvent_Touchdown:
    main_data.touch_tracking = true;
    main_data.touch_moved = false;
    main_data.touch_start_point = GPoint(event->x, event->y);
    main_data.touch_start_ms = time_ms(NULL, NULL);
    main_data.touch_start_sec = time(NULL);
    break;
  case TouchEvent_PositionUpdate:
    if (main_data.touch_tracking) {
      int16_t dx = event->x - main_data.touch_start_point.x;
      int16_t dy = event->y - main_data.touch_start_point.y;
      if (abs(dx) > TAP_MOVE_SLOP || abs(dy) > TAP_MOVE_SLOP) {
        main_data.touch_moved = true;
      }
    }
    break;
  case TouchEvent_Liftoff: {
    int16_t dx = event->x - main_data.touch_start_point.x;
    int16_t dy = event->y - main_data.touch_start_point.y;
    // time_ms() adds a free-running millisecond counter to the seconds register, and the
    // two are not synchronised, so use the counter alone for sub-second timing. time()
    // only moves forwards; use it to catch gestures that spanned more than one second.
    uint16_t end_ms = time_ms(NULL, NULL);
    uint16_t duration_ms = (uint16_t)(end_ms + 1000 - main_data.touch_start_ms) % 1000;
    bool too_long = time(NULL) - main_data.touch_start_sec > 1;
    if (main_data.screen == ScreenList && abs(dy) >= SWIPE_MIN_DISTANCE && abs(dy) > abs(dx)) {
      prv_list_move(dy < 0 ? 1 : -1);
    } else if (main_data.touch_tracking && !main_data.touch_moved && !too_long &&
               duration_ms <= TAP_MAX_DURATION_MS) {
      prv_handle_tap(GPoint(event->x, event->y));
    }
    main_data.touch_tracking = false;
    break;
  }
  }
}

//////////////////////////////////////////////////////////////////////////////////////////////////
// Callbacks
//

// Get the screen currently being displayed
Screen main_get_screen(void) { return main_data.screen; }

// Get the field currently being entered
EditField main_get_edit_field(void) { return main_data.edit_field; }

// Get the committed value of an edit field
uint8_t main_get_edit_value(EditField field) { return main_data.edit_value[field]; }

// Get the digit waiting for a second digit
int8_t main_get_edit_pending_digit(void) { return main_data.pending_digit; }

// Get the number of timers in the list
uint8_t main_get_timer_count(void) { return main_data.timer_count; }

// Get the timer at an index in the timer list
CountdownTimer *main_get_timer(uint8_t index) {
  return index < main_data.timer_count ? main_data.timers[index] : NULL;
}

// Get the currently selected list item
uint8_t main_get_list_selected(void) { return main_data.list_selected; }

// Get the timer shown in the detail screen
CountdownTimer *main_get_detail_timer(void) { return main_data.detail_timer; }

// Check whether an alarm is currently active
bool main_get_alarm_active(void) { return main_data.alarm_active; }

// Check whether the delete button is waiting for confirmation
bool main_get_delete_confirm(void) { return main_data.delete_confirm; }

// Background layer update procedure
static void prv_layer_update_proc_handler(Layer *layer, GContext *ctx) {
  // render the timer's visuals
  drawing_render(layer, ctx);
}

// Back click handler
static void prv_back_click_handler(ClickRecognizerRef recognizer, void *ctx) {
  if (prv_stop_alarm()) {
    return;
  }
  if (main_data.screen == ScreenEdit) {
    // step back through minutes and hours before leaving the editor
    if (main_data.edit_field > EditFieldHr) {
      main_data.edit_field--;
      main_data.pending_digit = -1;
      prv_refresh();
      return;
    }
    main_data.edit_timer = NULL;
    main_data.screen = main_data.edit_return_screen;
    if (main_data.screen == ScreenDetail && !main_data.detail_timer) {
      main_data.screen = ScreenList;
    }
    if (main_data.screen == ScreenList) {
      prv_dedupe_timer_list();
    }
    prv_cancel_delete_confirm();
    prv_refresh();
    return;
  }
  if (main_data.screen == ScreenDetail) {
    main_data.screen = ScreenList;
    prv_dedupe_timer_list();
    prv_cancel_delete_confirm();
    prv_refresh();
    return;
  }
  window_stack_pop(true);
}

// Select click handler
static void prv_select_click_handler(ClickRecognizerRef recognizer, void *ctx) {
  if (prv_stop_alarm()) {
    return;
  }
  if (main_data.delete_confirm) {
    prv_cancel_delete_confirm();
  }
  switch (main_data.screen) {
  case ScreenList:
    prv_list_activate();
    break;
  case ScreenDetail:
    prv_toggle_detail_timer();
    break;
  case ScreenEdit:
    prv_commit_field();
    break;
  }
}

// Select long click handler
static void prv_select_long_click_handler(ClickRecognizerRef recognizer, void *ctx) {
  if (prv_stop_alarm()) {
    return;
  }
  if (main_data.screen == ScreenEdit) {
    memset(main_data.edit_value, 0, sizeof(main_data.edit_value));
    main_data.edit_field = EditFieldMin;
    main_data.pending_digit = -1;
    prv_refresh();
  } else if (main_data.screen == ScreenDetail) {
    prv_restart_detail_timer();
  }
}

// Check whether a held up/down repeat should act on the current screen
static bool prv_updown_repeat_ok(ClickRecognizerRef recognizer) {
  if (click_recognizer_is_repeating(recognizer)) {
    return main_data.updown_repeat_allowed && main_data.updown_repeat_screen == main_data.screen;
  }
  main_data.updown_repeat_screen = main_data.screen;
  main_data.updown_repeat_allowed = false;
  return true;
}

// Up click handler
static void prv_up_click_handler(ClickRecognizerRef recognizer, void *ctx) {
  if (!prv_updown_repeat_ok(recognizer)) {
    return;
  }
  if (prv_stop_alarm()) {
    return;
  }
  if (main_data.screen == ScreenEdit) {
    main_data.updown_repeat_allowed = true;
    prv_adjust_edit_field(1, prv_click_steps(recognizer));
  } else if (main_data.screen == ScreenList) {
    main_data.updown_repeat_allowed = true;
    prv_list_move(-prv_click_steps(recognizer));
  } else if (main_data.screen == ScreenDetail) {
    prv_open_edit(main_data.detail_timer, ScreenDetail);
  }
}

// Down click handler
static void prv_down_click_handler(ClickRecognizerRef recognizer, void *ctx) {
  if (!prv_updown_repeat_ok(recognizer)) {
    return;
  }
  if (prv_stop_alarm()) {
    return;
  }
  if (main_data.screen == ScreenEdit) {
    main_data.updown_repeat_allowed = true;
    prv_adjust_edit_field(-1, prv_click_steps(recognizer));
  } else if (main_data.screen == ScreenList) {
    main_data.updown_repeat_allowed = true;
    prv_list_move(prv_click_steps(recognizer));
  } else if (main_data.screen == ScreenDetail) {
    prv_delete_pressed();
  }
}

// Click configuration provider
static void prv_click_config_provider(void *ctx) {
  window_single_click_subscribe(BUTTON_ID_BACK, prv_back_click_handler);
  window_single_click_subscribe(BUTTON_ID_SELECT, prv_select_click_handler);
  window_long_click_subscribe(BUTTON_ID_SELECT, BUTTON_HOLD_RESET_MS, prv_select_long_click_handler,
                              NULL);
  window_single_repeating_click_subscribe(BUTTON_ID_UP, BUTTON_HOLD_REPEAT_MS,
                                          prv_up_click_handler);
  window_single_repeating_click_subscribe(BUTTON_ID_DOWN, BUTTON_HOLD_REPEAT_MS,
                                          prv_down_click_handler);
}

// TickTimerService callback
static void prv_tick_timer_service_callback(struct tm *tick_time, TimeUnits units_changed) {
  // the clock line only changes once a minute, and only on the detail screen
  if (main_data.screen == ScreenDetail && main_data.detail_timer &&
      countdown_timer_get_paused(main_data.detail_timer)) {
    prv_refresh();
  }
}

// AppTimer callback
static void prv_app_timer_callback(void *data) {
  main_data.app_timer = NULL;
  bool need_refresh = false;
  bool full_refresh = false;
  int64_t now_ms = countdown_timer_get_epoch_ms();

  // check for timers that just ended
  CountdownTimer *expired =
      countdown_timer_check_ended_at(main_data.timers, main_data.timer_count, now_ms);
  if (expired) {
    prv_start_alarm(expired);
    prv_save_timers();
    need_refresh = true;
    full_refresh = true;
  }

  // continue the alarm vibration for a fixed amount of time
  if (main_data.alarm_active) {
    int64_t elapsed = now_ms - main_data.alarm_start_ms;
    if (elapsed >= ALARM_VIBRATION_MS) {
      main_data.alarm_active = false;
      vibes_cancel();
      need_refresh = true;
      full_refresh = true;
    } else if (elapsed >= REFRESH_DELAY_MS / 2) {
      vibes_enqueue_custom_pattern(vibe_pattern);
    }
  }

  // only redraw when the visible screen actually contains a changing countdown
  if (!need_refresh) {
    if (main_data.screen == ScreenList) {
      need_refresh = prv_list_visible_running();
    } else if (main_data.screen == ScreenDetail && main_data.detail_timer) {
      need_refresh = !countdown_timer_get_paused(main_data.detail_timer);
    }
  }
  if (need_refresh) {
    if (full_refresh) {
      prv_refresh();
    } else {
      prv_tick_refresh();
    }
  }

  // schedule the next update on the next whole-second boundary
  if (prv_any_running() || main_data.alarm_active) {
    uint32_t delay = REFRESH_DELAY_MS;
    if (!main_data.alarm_active) {
      CountdownTimer *next = NULL;
      if (main_data.screen == ScreenDetail && main_data.detail_timer &&
          !countdown_timer_get_paused(main_data.detail_timer)) {
        next = main_data.detail_timer;
      } else {
        next = countdown_timer_list_get_closest_timer(main_data.timers, main_data.timer_count);
      }
      if (next) {
        int64_t remaining = countdown_timer_get_current_time_at(next, now_ms);
        uint32_t sub_second = (uint32_t)(remaining % MSEC_IN_SEC);
        delay = (sub_second == 0) ? REFRESH_DELAY_MS : sub_second;
        delay += REFRESH_ALIGNMENT_MS;
      }
    }
    main_data.app_timer = app_timer_register(delay, prv_app_timer_callback, NULL);
  }
}

//////////////////////////////////////////////////////////////////////////////////////////////////
// Loading and Unloading
//

// Initialize the program
static void prv_initialize(void) {
  // cancel any existing wakeup events
  wakeup_cancel_all();

  // load the timers
  main_data.timer_count = 0;
  main_data.timers_dirty = false;
  if (persist_exists(TIMER_LIST_PERSIST_KEY)) {
    countdown_timer_list_load(main_data.timers, TIMER_MAX, &main_data.timer_count,
                              TIMER_LIST_PERSIST_KEY);
  }
  main_data.screen = ScreenList;
  main_data.updown_repeat_screen = ScreenList;
  main_data.updown_repeat_allowed = false;
  main_data.edit_timer = NULL;
  main_data.detail_timer = NULL;
  main_data.edit_return_screen = ScreenList;
  main_data.list_selected = main_data.timer_count > 0 ? 1 : 0;
  main_data.pending_digit = -1;
  main_data.edit_field = EditFieldMin;
  main_data.alarm_active = false;
  main_data.delete_confirm = false;
  memset(main_data.edit_value, 0, sizeof(main_data.edit_value));

  // initialize window
  main_data.window = window_create();
  ASSERT(main_data.window);
  window_set_background_color(main_data.window, GColorClear);
  // take over the touch screen instead of letting it drive button navigation
  app_touch_navigation_enable(false);
  window_set_touch_bridge_disabled(main_data.window, true);
  Layer *window_root = window_get_root_layer(main_data.window);
  GRect window_bounds = layer_get_bounds(window_root);
  window_stack_push(main_data.window, true);
  // initialize main layer
  main_data.layer = layer_create(window_bounds);
  ASSERT(main_data.layer);
  layer_set_update_proc(main_data.layer, prv_layer_update_proc_handler);
  layer_add_child(window_root, main_data.layer);

  // initialize drawing and touch input
  drawing_initialize(main_data.layer);

  // create the right side action bar using the same icons as Pebble's Timer app
  main_data.edit_icon = gbitmap_create_with_resource(RESOURCE_ID_ACTION_ICON_EDIT);
  main_data.play_icon = gbitmap_create_with_resource(RESOURCE_ID_ACTION_ICON_PLAY);
  main_data.pause_icon = gbitmap_create_with_resource(RESOURCE_ID_ACTION_ICON_PAUSE);
  main_data.delete_icon = gbitmap_create_with_resource(RESOURCE_ID_ACTION_ICON_DELETE);
  main_data.action_bar = action_bar_layer_create();
  ASSERT(main_data.action_bar);
  action_bar_layer_set_background_color(main_data.action_bar, GColorOxfordBlue);
  action_bar_layer_add_to_window(main_data.action_bar, main_data.window);
  action_bar_layer_set_context(main_data.action_bar, NULL);
  action_bar_layer_set_click_config_provider(main_data.action_bar, prv_click_config_provider);
  layer_set_hidden(action_bar_layer_get_layer(main_data.action_bar), true);
  main_data.action_bar_visible = false;
  main_data.action_bar_middle_icon = NULL;

  touch_service_subscribe(prv_touch_handler, NULL);
  tick_timer_service_subscribe(MINUTE_UNIT, prv_tick_timer_service_callback);

  // open the dial straight away when there are no timers
  if (main_data.timer_count == 0) {
    prv_open_edit(NULL, ScreenList);
  }

  // a wakeup may have opened the app just as a timer ended
  CountdownTimer *expired = countdown_timer_check_ended(main_data.timers, main_data.timer_count);
  if (expired) {
    prv_start_alarm(expired);
    prv_save_timers();
  }

  // remove stopped duplicates left over from the previous session
  if (main_data.screen == ScreenList) {
    prv_dedupe_timer_list();
  }

  // start refreshing if anything is running
  prv_ensure_app_timer();
  prv_refresh();
}

// Terminate the program
static void prv_terminate(void) {
  // unsubscribe from services
  touch_service_unsubscribe();
  tick_timer_service_unsubscribe();
  prv_cancel_app_timer();
  if (main_data.delete_confirm_timer) {
    app_timer_cancel(main_data.delete_confirm_timer);
  }

  // persist the timer list only if something changed since the last save
  if (main_data.timers_dirty) {
    prv_save_timers();
  }

  // update the launcher subtitle with the last viewed timer
  app_glance_reload(prv_update_app_glance, NULL);

  // schedule a wakeup for the next timer to end
  CountdownTimer *closest =
      countdown_timer_list_get_closest_timer(main_data.timers, main_data.timer_count);
  if (closest) {
    time_t wakeup_time = time(NULL) + countdown_timer_get_current_time(closest) / MSEC_IN_SEC + 1;
    wakeup_schedule(wakeup_time, 0, true);
  }

  // destroy
  countdown_timer_list_destroy_all(main_data.timers, &main_data.timer_count);
  if (main_data.action_bar) {
    action_bar_layer_remove_from_window(main_data.action_bar);
    action_bar_layer_destroy(main_data.action_bar);
  }
  if (main_data.edit_icon) {
    gbitmap_destroy(main_data.edit_icon);
  }
  if (main_data.play_icon) {
    gbitmap_destroy(main_data.play_icon);
  }
  if (main_data.pause_icon) {
    gbitmap_destroy(main_data.pause_icon);
  }
  if (main_data.delete_icon) {
    gbitmap_destroy(main_data.delete_icon);
  }
  drawing_terminate();
  layer_destroy(main_data.layer);
  window_destroy(main_data.window);
}

// Entry point
int main(void) {
  prv_initialize();
  app_event_loop();
  prv_terminate();
}
