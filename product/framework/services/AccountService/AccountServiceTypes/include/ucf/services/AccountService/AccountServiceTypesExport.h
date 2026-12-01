#pragma once

#if defined(ACCOUNT_SERVICE_TYPES_STATIC) && defined(ACCOUNT_SERVICE_TYPES_SHARED)
#  error "ACCOUNT_SERVICE_TYPES_STATIC and ACCOUNT_SERVICE_TYPES_SHARED cannot be defined together"
#endif

#if defined(ACCOUNT_SERVICE_TYPES_STATIC)
#  define ACCOUNT_SERVICE_TYPES_API
#elif defined(_WIN32)
#  if defined(ACCOUNT_SERVICE_TYPES_SHARED)
#    define ACCOUNT_SERVICE_TYPES_API __declspec(dllexport)
#  else
#    define ACCOUNT_SERVICE_TYPES_API __declspec(dllimport)
#  endif
#else
#  define ACCOUNT_SERVICE_TYPES_API __attribute__((visibility("default")))
#endif
