/* miniz_export.h — заглушка visibility-макросов (см. CMake генерацию upstream). */
#ifndef MINIZ_EXPORT_H
#define MINIZ_EXPORT_H

#if defined _WIN32 || defined __CYGWIN__
#  ifdef __GNUC__
#    define MINIZ_EXPORT __attribute__ ((dllexport))
#    define MINIZ_NO_EXPORT
#  else
#    define MINIZ_EXPORT __declspec(dllexport)
#    define MINIZ_NO_EXPORT
#  endif
#else
#  if __GNUC__ >= 4 || defined(__clang__)
#    define MINIZ_EXPORT __attribute__ ((visibility ("default")))
#    define MINIZ_NO_EXPORT __attribute__ ((visibility ("hidden")))
#  else
#    define MINIZ_EXPORT
#    define MINIZ_NO_EXPORT
#  endif
#endif

#ifndef MINIZ_IMPORT
#  define MINIZ_IMPORT
#endif

#endif /* MINIZ_EXPORT_H */
