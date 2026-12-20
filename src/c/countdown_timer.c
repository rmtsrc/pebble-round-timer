/*******************************************************************************
 * FILENAME :        countdown_timer.c
 *
 * DESCRIPTION :
 *      Timer creation, destruction, modification, etc.
 *
 * PUBLIC FUNCTIONS :
 *      CountdownTimer  *countdown_timer_create(int64_t duration);
 *      void            countdown_timer_destroy(CountdownTimer
 *                          *countdown_timer);
 *      void            countdown_timer_start(CountdownTimer *countdown_timer);
 *      void            countdown_timer_stop(CountdownTimer *countdown_timer);
 *      void            countdown_timer_update(CountdownTimer *countdown_timer,
 *                          int64_t duration, bool update_duration);
 *      CountdownTimer  *countdown_timer_check_ended(CountdownTimer
 *                          **timer_array, uint8_t timer_array_count);
 *      void            countdown_timer_list_add(CountdownTimer **timer_array,
 *                          uint8_t timer_array_max, uint8_t *timer_array_count,
 *                          CountdownTimer *countdown_timer);
 *      void            countdown_timer_list_remove(CountdownTimer
 *                          **timer_array, uint8_t *timer_array_count,
 *                          uint8_t timer_index);
 *      int16_t         countdown_timer_list_get_timer_index(CountdownTimer
 *                          **timer_array, uint8_t timer_array_count,
 *                          CountdownTimer *countdown_timer);
 *      CountdownTimer  *countdown_timer_list_get_closest_timer(CountdownTimer
 *                          **timer_array, uint8_t timer_array_count);
 *      CountdownTimer  *countdown_timer_list_get_last_updated_timer(
 *                          CountdownTimer **timer_array,
 *                          uint8_t timer_array_count);
 *      void            countdown_timer_list_destroy_all(CountdownTimer
 *                          **timer_array, uint8_t *timer_array_count);
 *      void            countdown_timer_list_save(CountdownTimer **timer_array,
 *                          uint8_t timer_array_count, uint32_t key);
 *      void            countdown_timer_list_load(CountdownTimer **timer_array,
 *                          uint8_t timer_array_max, uint8_t *timer_array_count,
 *                          uint32_t key);
 *      bool            countdown_timer_get_paused(CountdownTimer
 *                          *countdown_timer);
 *      int64_t         countdown_timer_get_current_time(CountdownTimer
 *                          *countdown_timer);
 *      int64_t         countdown_timer_get_duration(CountdownTimer
 *                          *countdown_timer);
 *      bool            countdown_timer_get_expired(CountdownTimer
 *                          *countdown_timer);
 *      void            countdown_timer_mark_viewed(CountdownTimer
 *                          *countdown_timer);
 *      int64_t         countdown_timer_get_epoch_ms(void);
 *
 * NOTES :      The actual timer structure definition is not exposed to
 *              prevent direct modification of the structure.
 *
 * AUTHOR :     rmt/src, Eric Phillips        START DATE :    07/09/15
 *
 */

#include "countdown_timer.h"
#include <pebble.h>

#define COUNTDOWN_TIMER_EXPIRED ((int64_t)-9223372036854775807LL - 1)

/*
 * the structure of a CountdownTimer
 */

struct CountdownTimer {
  int64_t start_ms;    //< epoch of start time in milliseconds
  int64_t duration_ms; //< total duration in milliseconds
  int32_t id;          //< reserved for persistence layout compatibility
  char buff[16];       //< reserved for persistence layout compatibility
  bool paused;         //< current state
  time_t last_update;
} __attribute__((__packed__));

/*
 * gets the current epoch time in ms
 */

int64_t countdown_timer_get_epoch_ms(void) {
  // The emulated RTC derives time_ms()'s milliseconds from a free-running counter that
  // is not synchronised with the seconds register, so time_ms() can jump backwards by up
  // to a second once per second. time(NULL) only reads the seconds register and advances
  // monotonically; countdowns are displayed to the second anyway.
  return (int64_t)time(NULL) * 1000;
}

/*
 * creates a CountdownTimer and sets its values to defaults
 */

CountdownTimer *countdown_timer_create(int64_t duration) {
  CountdownTimer *countdown_timer = (CountdownTimer *)malloc(sizeof(CountdownTimer));
  if (countdown_timer != NULL) {
    (*countdown_timer) = (CountdownTimer){
        .duration_ms = duration,
        .paused = true,
    };
    return countdown_timer;
  }
  // error handling
  APP_LOG(APP_LOG_LEVEL_ERROR, "Failed to create CountdownTimer");
  return NULL;
}

/*
 * destroys a CountdownTimer freeing its memory
 */

void countdown_timer_destroy(CountdownTimer *countdown_timer) {
  free(countdown_timer);
  countdown_timer = NULL;
}

/*
 * starts a CountdownTimer
 *
 * the "start" time is kept up to date by adding the current
 * epoch when starting, and subtracting it when stopping
 */

void countdown_timer_start(CountdownTimer *countdown_timer) {
  if (countdown_timer->paused) {
    if (countdown_timer->start_ms == COUNTDOWN_TIMER_EXPIRED) {
      return;
    }
    int64_t now = countdown_timer_get_epoch_ms();
    countdown_timer->start_ms += now;
    countdown_timer->paused = false;
    countdown_timer->last_update = time(NULL);
  }
}

/*
 * stops a CountdownTimer
 *
 * the "start" time is kept up to date by adding the current
 * epoch when starting, and subtracting it when stopping
 */

void countdown_timer_stop(CountdownTimer *countdown_timer) {
  if (!countdown_timer->paused) {
    countdown_timer->start_ms -= countdown_timer_get_epoch_ms();
    countdown_timer->paused = true;
    countdown_timer->last_update = time(NULL);
  }
}

/*
 * update the current time of a CountdownTimer
 *
 * also modifies the start time as necessary to reflect the change
 * and if the duration is less than the update, changes the duration
 */

void countdown_timer_update(CountdownTimer *countdown_timer, int64_t duration,
                            bool update_duration) {
  if (countdown_timer->duration_ms < duration || update_duration) {
    countdown_timer->duration_ms = duration;
  }
  int64_t now = countdown_timer_get_epoch_ms();
  countdown_timer->start_ms =
      ((countdown_timer->paused) ? 0 : now) + duration - countdown_timer->duration_ms;
  countdown_timer->last_update = time(NULL);
}

/*
 * finds the first expired CountdownTimer
 *
 * checks through all timers and returns a pointer to the first CountdownTimer
 * ended also resets those timers that have ended
 */

CountdownTimer *countdown_timer_check_ended_at(CountdownTimer **timer_array,
                                               uint8_t timer_array_count, int64_t now_ms) {
  // get current time
  CountdownTimer *return_timer = NULL;
  int64_t now = now_ms;
  // loop over timers
  for (uint8_t ii = 0; ii < timer_array_count; ii++) {
    // check if expired and not paused
    if (!timer_array[ii]->paused &&
        timer_array[ii]->start_ms + timer_array[ii]->duration_ms <= now) {
      timer_array[ii]->start_ms = COUNTDOWN_TIMER_EXPIRED;
      timer_array[ii]->paused = true;
      if (return_timer == NULL) {
        return_timer = timer_array[ii];
      }
    }
  }
  return return_timer;
}

CountdownTimer *countdown_timer_check_ended(CountdownTimer **timer_array,
                                            uint8_t timer_array_count) {
  return countdown_timer_check_ended_at(timer_array, timer_array_count,
                                        countdown_timer_get_epoch_ms());
}

/*
 * adds a new CountdownTimer to an array of them
 *
 * indexes CountdownTimer count as well, and pops oldest CountdownTimer if full
 */

void countdown_timer_list_add(CountdownTimer **timer_array, uint8_t timer_array_max,
                              uint8_t *timer_array_count, CountdownTimer *countdown_timer) {
  if ((*timer_array_count) == timer_array_max) {
    countdown_timer_destroy(timer_array[timer_array_max - 1]);
  } else {
    (*timer_array_count)++;
  }
  memmove(&timer_array[1], &timer_array[0], sizeof(CountdownTimer *) * (timer_array_max - 1));
  timer_array[0] = countdown_timer;
}

/*
 * removes a CountdownTimer
 *
 * removes a CountdownTimer pointer from an array of pointers
 * also decreases array size by one and moves memory to fill empty place
 */

void countdown_timer_list_remove(CountdownTimer **timer_array, uint8_t *timer_array_count,
                                 uint8_t timer_index) {
  // check inputs
  if (timer_array == NULL || (*timer_array_count) == 0) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Attempted to remove CountdownTimer from NULL or empty array");
    return;
  }
  // remove the timer
  if (timer_index < (*timer_array_count)) {
    memmove(&timer_array[timer_index], &timer_array[timer_index + 1],
            sizeof(CountdownTimer *) * ((*timer_array_count) - timer_index - 1));
    (*timer_array_count)--;
  }
}

/*
 * gets CountdownTimer index by pointer
 *
 * loops through an array of CountdownTimer pointers looking for a specific one
 * and returns the index of that pointer
 */

int16_t countdown_timer_list_get_timer_index(CountdownTimer **timer_array,
                                             uint8_t timer_array_count,
                                             CountdownTimer *countdown_timer) {
  // check inputs
  if (timer_array == NULL || timer_array_count == 0) {
    APP_LOG(APP_LOG_LEVEL_ERROR, "Attempted to find CountdownTimer in NULL or empty array");
    return -1;
  }
  // find timer
  for (uint8_t ii = 0; ii < timer_array_count; ii++) {
    if (timer_array[ii] == countdown_timer) {
      return ii;
    }
  }
  // if it failed to find the pointer
  return -1;
}

/*
 * gets the nearest to expired CountdownTimer
 *
 * finds the CountdownTimer with the least time left and returns a pointer to it
 */

CountdownTimer *countdown_timer_list_get_closest_timer(CountdownTimer **timer_array,
                                                       uint8_t timer_array_count) {
  CountdownTimer *countdown_timer = NULL;
  for (uint8_t ii = 0; ii < timer_array_count; ii++) {
    if (countdown_timer_get_paused(timer_array[ii])) {
      continue;
    }
    if (countdown_timer == NULL || countdown_timer_get_current_time(timer_array[ii]) <
                                       countdown_timer_get_current_time(countdown_timer)) {
      countdown_timer = timer_array[ii];
    }
  }
  return countdown_timer;
}

/*
 * gets the last updated CountdownTimer
 *
 * finds the CountdownTimer which was updated the most recently
 */

CountdownTimer *countdown_timer_list_get_last_updated_timer(CountdownTimer **timer_array,
                                                            uint8_t timer_array_count) {
  CountdownTimer *countdown_timer = NULL;
  for (uint8_t ii = 0; ii < timer_array_count; ii++) {
    if (countdown_timer == NULL || timer_array[ii]->last_update > countdown_timer->last_update) {
      countdown_timer = timer_array[ii];
    }
  }
  return countdown_timer;
}

/*
 * destroys all CountdownTimers in an array
 *
 * iterates over all timers and calls countdown_timer_destroy,
 * which checks for NULL pointers automatically
 */

void countdown_timer_list_destroy_all(CountdownTimer **timer_array, uint8_t *timer_array_count) {
  for (uint8_t ii = 0; ii < (*timer_array_count); ii++) {
    countdown_timer_destroy(timer_array[ii]);
  }
  (*timer_array_count) = 0;
}

/*
 * saves all the timers to persistent storage
 */

void countdown_timer_list_save(CountdownTimer **timer_array, uint8_t timer_array_count,
                               uint32_t key) {
  persist_write_int(key++, timer_array_count);
  for (uint8_t ii = 0; ii < timer_array_count; ii++) {
    persist_write_data(key++, timer_array[ii], sizeof(CountdownTimer));
  }
}

/*
 * loads all timers from persistent storage
 */

void countdown_timer_list_load(CountdownTimer **timer_array, uint8_t timer_array_max,
                               uint8_t *timer_array_count, uint32_t key) {
  (*timer_array_count) = 0;
  int32_t stored_count = persist_read_int(key++);
  // Reject a corrupt or foreign-format count (e.g. data left behind by a
  // different/older build that reuses this UUID). Loading more than the array
  // can hold would overflow timer_array.
  if (stored_count < 0 || stored_count > timer_array_max) {
    APP_LOG(APP_LOG_LEVEL_WARNING, "Ignoring persisted timers: bad count %d", (int)stored_count);
    return;
  }
  for (int32_t ii = 0; ii < stored_count; ii++, key++) {
    // Reject blobs that weren't written by this exact CountdownTimer layout.
    // A size mismatch means the persisted data came from a different struct
    // (an older app or the Rebble-store build) and would otherwise be read as
    // garbage, producing the nonsense "IP-like" timer values.
    if (!persist_exists(key) || persist_get_size(key) != (int)sizeof(CountdownTimer)) {
      APP_LOG(APP_LOG_LEVEL_WARNING, "Ignoring persisted timers: incompatible blob size");
      countdown_timer_list_destroy_all(timer_array, timer_array_count);
      return;
    }
    CountdownTimer *timer = (CountdownTimer *)malloc(sizeof(CountdownTimer));
    if (!timer) {
      APP_LOG(APP_LOG_LEVEL_ERROR, "Failed to allocate memory while loading timers!");
      return;
    }
    persist_read_data(key, timer, sizeof(CountdownTimer));
    // Reject blobs whose contents are nonsensical even though the size matched
    // (e.g. same-sized foreign data). A zero/negative duration would later
    // divide by zero when drawing the menu progress bar, and the expired
    // sentinel must only ever appear on a paused timer.
    bool valid_duration = timer->duration_ms > 0;
    bool valid_expired = timer->start_ms != COUNTDOWN_TIMER_EXPIRED || timer->paused;
    if (!valid_duration || !valid_expired) {
      APP_LOG(APP_LOG_LEVEL_WARNING, "Ignoring persisted timers: invalid timer contents");
      free(timer);
      countdown_timer_list_destroy_all(timer_array, timer_array_count);
      return;
    }
    timer_array[(*timer_array_count)++] = timer;
  }
}

/*
 * gets whether a CountdownTimer is paused or not
 */

bool countdown_timer_get_paused(CountdownTimer *countdown_timer) { return countdown_timer->paused; }

/*
 * gets the current remaining time of the CountdownTimer in milliseconds
 */

int64_t countdown_timer_get_current_time_at(CountdownTimer *countdown_timer, int64_t now_ms) {
  if (countdown_timer->start_ms == COUNTDOWN_TIMER_EXPIRED) {
    return 0;
  }

  int64_t current_time = countdown_timer->duration_ms;
  if (countdown_timer->paused) {
    current_time += countdown_timer->start_ms;
  } else {
    current_time -= now_ms - countdown_timer->start_ms;
  }

  if (current_time < 0) {
    current_time = 0;
  } else if (current_time > countdown_timer->duration_ms) {
    current_time = countdown_timer->duration_ms;
  }
  return current_time;
}

int64_t countdown_timer_get_current_time(CountdownTimer *countdown_timer) {
  if (countdown_timer->start_ms == COUNTDOWN_TIMER_EXPIRED) {
    return 0;
  }
  if (countdown_timer->paused) {
    return countdown_timer_get_current_time_at(countdown_timer, 0);
  }
  return countdown_timer_get_current_time_at(countdown_timer, countdown_timer_get_epoch_ms());
}

/*
 * gets the total duration of the CountdownTimer
 */

int64_t countdown_timer_get_duration(CountdownTimer *countdown_timer) {
  return countdown_timer->duration_ms;
}

/*
 * gets whether the CountdownTimer has finished
 */

bool countdown_timer_get_expired(CountdownTimer *countdown_timer) {
  return countdown_timer->start_ms == COUNTDOWN_TIMER_EXPIRED;
}

/*
 * records that the timer was just viewed, so the app glance can show it
 */

void countdown_timer_mark_viewed(CountdownTimer *countdown_timer) {
  countdown_timer->last_update = time(NULL);
}
