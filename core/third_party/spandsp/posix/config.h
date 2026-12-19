/*
 * SpanDSP 的配置头（Linux 与其他 POSIX 系统）：系统头文件齐全，只声明用到的数学函数。
 * 与 msvc/config.h 的作用相同；Ember 自己写的文件，不属于 spandsp 上游。
 */

#if !defined(_EMBER_POSIX_CONFIG_H_)
#define _EMBER_POSIX_CONFIG_H_

#define HAVE_SINF
#define HAVE_COSF
#define HAVE_TANF
#define HAVE_ASINF
#define HAVE_ACOSF
#define HAVE_ATANF
#define HAVE_ATAN2F
#define HAVE_CEILF
#define HAVE_FLOORF
#define HAVE_POWF
#define HAVE_EXPF
#define HAVE_LOGF
#define HAVE_LOG10F
#define HAVE_MATH_H
#define HAVE_TGMATH_H
#define HAVE_LONG_DOUBLE
#define HAVE_STDINT_H
#define HAVE_INTTYPES_H
#define HAVE_STDBOOL_H
#define HAVE_UNISTD_H
#define HAVE_SYS_TIME_H

#define PACKAGE "spandsp"
#define VERSION "0.0.6"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#endif
