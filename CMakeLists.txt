cmake_minimum_required(VERSION 3.21)
project(WeatherDiary VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 6.2 REQUIRED COMPONENTS Widgets Network)

qt_add_executable(WeatherDiary
    main.cpp
    mainwindow.cpp
    mainwindow.h
    weatherclient.cpp
    weatherclient.h
    weatherdata.cpp
    weatherdata.h
)
target_link_libraries(WeatherDiary PRIVATE Qt6::Widgets Qt6::Network)

