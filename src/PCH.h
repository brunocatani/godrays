#pragma once

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define NOMMNOSOUND
#define UNICODE
#define _UNICODE

#include <F4SE/F4SE.h>
#include <REL/Relocation.h>

#include <Windows.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string_view>
#include <utility>

#include <spdlog/spdlog.h>
