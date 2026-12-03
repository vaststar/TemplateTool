#pragma once

#if defined(ACCOUNT_VIEW_MODEL_IMPL_STATIC) && defined(ACCOUNT_VIEW_MODEL_IMPL_SHARED)
#  error "ACCOUNT_VIEW_MODEL_IMPL_STATIC and ACCOUNT_VIEW_MODEL_IMPL_SHARED cannot be defined together"
#endif

#if defined(_WIN32)
#  if defined(ACCOUNT_VIEW_MODEL_IMPL_STATIC)
#    define ACCOUNT_VIEW_MODEL_IMPL_API
#  elif defined(ACCOUNT_VIEW_MODEL_IMPL_SHARED)
#    define ACCOUNT_VIEW_MODEL_IMPL_API __declspec(dllexport)
#  else
#    define ACCOUNT_VIEW_MODEL_IMPL_API __declspec(dllimport)
#  endif
#else
#  if defined(ACCOUNT_VIEW_MODEL_IMPL_STATIC)
#    define ACCOUNT_VIEW_MODEL_IMPL_API
#  else
#    define ACCOUNT_VIEW_MODEL_IMPL_API __attribute__((visibility("default")))
#  endif
#endif
