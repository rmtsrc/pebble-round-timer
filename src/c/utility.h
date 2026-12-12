//! @file utility.h
//! @brief Shared time constants and an assertion helper.
//!
//! @author rmt/src, Eric D. Phillips
//! @date August 29, 2015
//! @bugs No known bugs

#pragma once
#include <pebble.h>

//! Time span conversions
#define MSEC_IN_HR 3600000
#define MSEC_IN_MIN 60000
#define MSEC_IN_SEC 1000
#define SEC_IN_MIN 60
#define MIN_IN_HR 60

//! Standard assertion definition
#ifdef NDEBUG
#define ASSERT(expression) ((void)0)
#else
#define ASSERT(expression)                                                                         \
  if (!(expression)) {                                                                             \
    APP_LOG(APP_LOG_LEVEL_ERROR, "Assertion failed: %s (%s:%d)", #expression, __FILE__, __LINE__); \
    void (*exit)(void) = NULL;                                                                     \
    exit();                                                                                        \
  }
#endif
