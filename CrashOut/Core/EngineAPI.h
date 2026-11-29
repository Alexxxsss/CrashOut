#pragma once

#if defined(_WIN32)

#if defined(CRASHOUT_BUILD_DLL)
#define CRASHOUT_API __declspec(dllexport)
#else
#define CRASHOUT_API __declspec(dllimport)
#endif

#else

#define CRASHOUT_API

#endif