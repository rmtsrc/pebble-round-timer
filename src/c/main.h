//! @file main.h
//! @brief Main logic for Round Timer
//!
//! Contains the higher level logic code and the state shared with the drawing code.
//!
//! @author rmt/src, Eric D. Phillips
//! @date August 27, 2015
//! @bugs No known bugs

#pragma once
#include "countdown_timer.h"
#include <pebble.h>

#define BUTTON_HOLD_RESET_MS 750

// The screen currently being displayed
typedef enum { ScreenList, ScreenDetail, ScreenEdit } Screen;

// The field currently being entered through the touch dial
typedef enum { EditFieldHr, EditFieldMin, EditFieldSec, EditFieldCount } EditField;

//! Get the screen currently being displayed
//! @return The current Screen
Screen main_get_screen(void);

//! Get the field currently being entered
//! @return The current EditField
EditField main_get_edit_field(void);

//! Get the committed value of an edit field
//! @param field The field to query
//! @return The committed value of the field
uint8_t main_get_edit_value(EditField field);

//! Get the digit of the field currently awaiting its second digit
//! @return The pending digit, or -1 when no digit is pending
int8_t main_get_edit_pending_digit(void);

//! Get the number of timers in the list
//! @return The number of timers
uint8_t main_get_timer_count(void);

//! Get the timer at an index in the timer list
//! @param index The zero based timer index
//! @return The timer, or NULL if the index is out of range
CountdownTimer *main_get_timer(uint8_t index);

//! Get the currently selected list item
//! @return The item index, where 0 is the add-timer item and 1+ are timers
uint8_t main_get_list_selected(void);

//! Get the timer shown in the detail screen
//! @return The detail timer, or NULL
CountdownTimer *main_get_detail_timer(void);

//! Check whether an alarm is currently active
//! @return True while a timer is sounding
bool main_get_alarm_active(void);

//! Check whether the detail delete button is waiting for confirmation
//! @return True when a second tap will delete the timer
bool main_get_delete_confirm(void);
