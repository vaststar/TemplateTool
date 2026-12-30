#pragma once

// Per-module export macro for UrlUtils.
//   URL_UTILS_SHARED : defined PRIVATE when built as a shared lib -> dllexport; undefined in consumers -> dllimport.
//   URL_UTILS_STATIC : defined PUBLIC when built as a static lib -> empty.
#if defined(URL_UTILS_STATIC) && defined(URL_UTILS_SHARED)
#  error "URL_UTILS_STATIC and URL_UTILS_SHARED cannot be defined together"
#endif

#if defined(_WIN32)
#  pragma warning(disable : 4251)
#  if defined(URL_UTILS_STATIC)
#    define URL_UTILS_API
#  elif defined(URL_UTILS_SHARED)
#    define URL_UTILS_API __declspec(dllexport)
#  else
#    define URL_UTILS_API __declspec(dllimport)
#  endif
#else
#  if defined(URL_UTILS_STATIC)
#    define URL_UTILS_API
#  else
#    define URL_UTILS_API __attribute__((visibility("default")))
#  endif
#endif
