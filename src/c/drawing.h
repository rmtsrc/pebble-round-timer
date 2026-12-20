//! @file drawing.h
//! @brief Main drawing code
//!
//! Contains all the drawing code for the Round Timer touch interface.
//!
//! @author rmt/src, Eric D. Phillips
//! @date August 29, 2015
//! @bugs No known bugs

#pragma once
#include <pebble.h>

//! Returned by drawing_hit_test when no touch target was hit
#define DRAWING_HIT_NONE -1
//! Returned when the center "next" area was hit while editing
#define DRAWING_HIT_NEXT -2
//! Returned when the start button was hit while editing
#define DRAWING_HIT_START -3
//! Returned when the center of the countdown was hit
#define DRAWING_HIT_CENTER -4
//! Returned when the edit action was hit on the detail screen
#define DRAWING_HIT_EDIT -5
//! Returned when the delete action was hit on the detail screen
#define DRAWING_HIT_DELETE -6
//! Returned when the play / pause action was hit on the detail screen
#define DRAWING_HIT_PLAYPAUSE -10
//! Returned when the previous preview row was hit on the list screen
#define DRAWING_HIT_LIST_PREV -7
//! Returned when the selected row was hit on the list screen
#define DRAWING_HIT_LIST_CURRENT -8
//! Returned when the next preview row was hit on the list screen
#define DRAWING_HIT_LIST_NEXT -9
//! Returned when the hours field was hit while editing
#define DRAWING_HIT_FIELD_HR -11
//! Returned when the minutes field was hit while editing
#define DRAWING_HIT_FIELD_MIN -12
//! Returned when the seconds field was hit while editing
#define DRAWING_HIT_FIELD_SEC -13

//! Test which touch target is at a screen point
//! @param point The point of the screen that was tapped
//! @return 0-9 for a dial digit, or one of the DRAWING_HIT_* values
int8_t drawing_hit_test(GPoint point);

//! Render everything to the screen
//! @param layer The layer being rendered onto
//! @param ctx The layer's drawing context
void drawing_render(Layer *layer, GContext *ctx);

//! Mark the layer dirty to force a full refresh
void drawing_update(void);

//! Mark the layer dirty to update only what changes on a countdown tick
void drawing_update_tick(void);

//! Initialize the singleton drawing data
//! @param layer The layer which the drawing code can force to refresh
void drawing_initialize(Layer *layer);

//! Destroy the singleton drawing data
void drawing_terminate(void);
