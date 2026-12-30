#pragma once

#if defined(REMOTE_ENDPOINT_SERVICE_IMPL_STATIC) && defined(REMOTE_ENDPOINT_SERVICE_IMPL_SHARED)
#  error "REMOTE_ENDPOINT_SERVICE_IMPL_STATIC and REMOTE_ENDPOINT_SERVICE_IMPL_SHARED cannot be defined together"
#endif

#if defined(REMOTE_ENDPOINT_SERVICE_IMPL_STATIC)
#  define REMOTE_ENDPOINT_SERVICE_IMPL_API
#elif defined(_WIN32)
#  if defined(REMOTE_ENDPOINT_SERVICE_IMPL_SHARED)
#    define REMOTE_ENDPOINT_SERVICE_IMPL_API __declspec(dllexport)
#  else
#    define REMOTE_ENDPOINT_SERVICE_IMPL_API __declspec(dllimport)
#  endif
#else
#  define REMOTE_ENDPOINT_SERVICE_IMPL_API __attribute__((visibility("default")))
#endif
