// Minimal generated configuration matching OIDN 2.3.0 (CPU, RT filter).
#pragma once

#define OIDN_VERSION_MAJOR 2
#define OIDN_VERSION_MINOR 3
#define OIDN_VERSION_PATCH 0
#define OIDN_VERSION 20300
#define OIDN_VERSION_STRING "2.3.0"

#if defined(__cplusplus)
  #define OIDN_API_EXTERN_C extern "C"
#else
  #define OIDN_API_EXTERN_C
#endif

#define OIDN_API_IMPORT OIDN_API_EXTERN_C
#define OIDN_API_EXPORT OIDN_API_EXTERN_C __attribute__((visibility("default")))
#define OIDN_API OIDN_API_IMPORT

#define OIDN_DEPRECATED(msg) __attribute__((deprecated(msg)))
#define OIDN_DEVICE_CPU
#define OIDN_FILTER_RT

#define OIDN_API_NAMESPACE_BEGIN
#define OIDN_API_NAMESPACE_END
#define OIDN_API_NAMESPACE_USING
#define OIDN_NAMESPACE oidn
#define OIDN_NAMESPACE_C oidn
#define OIDN_NAMESPACE_BEGIN namespace oidn {
#define OIDN_NAMESPACE_END }
#define OIDN_NAMESPACE_USING using namespace oidn;
