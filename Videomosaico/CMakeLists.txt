cmake_minimum_required(VERSION 3.21)
project(Videomosaico LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Widgets)

# Hay que tener OpenCV_DIR apuntando a la instalacion de OpenCV
find_package(OpenCV 4 REQUIRED COMPONENTS core imgproc imgcodecs videoio flann stitching)
message(STATUS "OpenCV ${OpenCV_VERSION} en ${OpenCV_DIR}")

qt_standard_project_setup()

qt_add_executable(Videomosaico
    WIN32 MACOSX_BUNDLE
    main.cpp
    mainwindow.cpp
    mainwindow.h
    mainwindow.ui
)

target_link_libraries(Videomosaico
    PRIVATE
        Qt::Core
        Qt::Widgets
        ${OpenCV_LIBS}
)

# Prueba de OpenCV (fase 0)
add_executable(opencv_smoke tests/opencv_smoke.cpp)
target_link_libraries(opencv_smoke PRIVATE ${OpenCV_LIBS})

# Copiamos las dll de opencv al lado del exe (ffmpeg y mingw a mano)
# Las de Qt no, si no Qt no encuentra sus plugins
if(WIN32)
    get_target_property(_opencv_core_dll opencv_core IMPORTED_LOCATION_RELEASE)
    get_filename_component(_opencv_bin_dir "${_opencv_core_dll}" DIRECTORY)
    file(GLOB _extra_dlls "${_opencv_bin_dir}/opencv_videoio_ffmpeg*.dll")
    if(MINGW)
        get_filename_component(_mingw_bin_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
        file(GLOB _mingw_dlls
            "${_mingw_bin_dir}/libstdc++-6.dll"
            "${_mingw_bin_dir}/libgcc_s_seh-1.dll"
            "${_mingw_bin_dir}/libwinpthread-1.dll")
        list(APPEND _extra_dlls ${_mingw_dlls})
    endif()

    foreach(_target Videomosaico opencv_smoke)
        add_custom_command(TARGET ${_target} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "$<FILTER:$<TARGET_RUNTIME_DLLS:${_target}>,EXCLUDE,/Qt6[^/]*\\.dll$>"
                ${_extra_dlls}
                $<TARGET_FILE_DIR:${_target}>
            COMMAND_EXPAND_LISTS
        )
    endforeach()
endif()

install(TARGETS Videomosaico
    BUNDLE  DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
)

qt_generate_deploy_app_script(
    TARGET Videomosaico
    OUTPUT_SCRIPT deploy_script
    NO_UNSUPPORTED_PLATFORM_ERROR
)
install(SCRIPT ${deploy_script})
