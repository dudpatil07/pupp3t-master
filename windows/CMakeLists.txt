cmake_minimum_required(VERSION 3.16)
project(FprintMacroPadWin VERSION 0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(NOT WIN32)
    message(FATAL_ERROR "This Windows port must be built on Windows (MSVC, Visual Studio 2022).")
endif()

add_executable(FprintMacroPadWin FprintMacroPadWin.cpp)
target_link_libraries(FprintMacroPadWin PRIVATE Winbio)
