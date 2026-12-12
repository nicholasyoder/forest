add_library(sensors_engine STATIC
    sensor/sensors.cpp
    sensor/chip.cpp
    sensor/feature.cpp
    sensor/sensors.h
    sensor/chip.h
    sensor/feature.h
)
set_target_properties(sensors_engine PROPERTIES POSITION_INDEPENDENT_CODE ON)
target_include_directories(sensors_engine PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${SENSORS_INCLUDE_DIR})
target_link_libraries(sensors_engine PUBLIC Qt6::Core PRIVATE ${SENSORS_LIBRARY})

forest_add_panel_applet(sensors
    SOURCES
        sensorwidget.cpp
        sensorbar.cpp
        sensorspopup.cpp
        sensorwidget.h
        sensorbar.h
        sensorspopup.h
        sensorsconfig.h
    LIBS
        colorconfig
        sensors_engine
)

forest_add_applet_settings(sensors
    SOURCES
        sensorssettings.cpp
        sensorssettings.h
        sensorsconfig.h
    LIBS
        sensors_engine
)
