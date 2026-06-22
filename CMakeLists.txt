cmake_minimum_required(VERSION 3.16)
project(cursor-status-bar LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Gui Core)

add_executable(cursor-status-bar src/tray.cpp)
target_link_libraries(cursor-status-bar PRIVATE Qt6::Widgets Qt6::Gui Qt6::Core)

install(TARGETS cursor-status-bar RUNTIME DESTINATION bin)
