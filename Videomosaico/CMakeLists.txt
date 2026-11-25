cmake_minimum_required(VERSION 3.21)
project(Videomosaico LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Widgets)

# Hay que tener OpenCV_DIR apuntando a la instalacion de OpenCV
find_package(OpenCV 4 REQUIRED COMPONENTS core imgproc imgcodecs videoio flann stitching)
message(STATUS "OpenCV ${OpenCV_VERSION} en ${OpenCV_DIR}")

qt_standard_project_setup()

# Nucleo (solo OpenCV, sin Qt)
add_library(videomosaico_core STATIC
    src/core/Tile.h
    src/core/ImageIO.h src/core/ImageIO.cpp
    src/core/TileExtractor.h src/core/TileExtractor.cpp
    src/core/TileDescriptor.h src/core/TileDescriptor.cpp
    src/core/TileLibrary.h src/core/TileLibrary.cpp
    src/core/LibraryCache.h src/core/LibraryCache.cpp
    src/core/TileIndex.h src/core/TileIndex.cpp
    src/core/MosaicBuilder.h src/core/MosaicBuilder.cpp
    src/core/Camera.h src/core/Camera.cpp
    src/core/VideoMosaic.h src/core/VideoMosaic.cpp
    src/core/Filters.h src/core/Filters.cpp src/core/FilterCatalog.cpp
)
target_include_directories(videomosaico_core PUBLIC src)
target_link_libraries(videomosaico_core PUBLIC ${OpenCV_LIBS})

qt_add_executable(Videomosaico
    WIN32 MACOSX_BUNDLE
    main.cpp
    mainwindow.cpp
    mainwindow.h
    mainwindow.ui
    src/ui/Worker.h src/ui/Worker.cpp
    src/ui/ImageView.h src/ui/ImageView.cpp
    src/ui/CamaraDialog.h src/ui/CamaraDialog.cpp src/ui/CamaraDialog.ui
    src/ui/PanelFiltros.h src/ui/PanelFiltros.cpp
    src/ui/FilterDialog.h src/ui/FilterDialog.cpp
    src/ui/HistogramPanel.h src/ui/HistogramPanel.cpp
)

target_link_libraries(Videomosaico
    PRIVATE
        Qt::Core
        Qt::Widgets
        videomosaico_core
)

# Prueba de OpenCV
add_executable(opencv_smoke tests/opencv_smoke.cpp)
target_link_libraries(opencv_smoke PRIVATE ${OpenCV_LIBS})

# Pruebas del nucleo
add_executable(core_test tests/core_test.cpp)
target_link_libraries(core_test PRIVATE videomosaico_core)

add_executable(filter_test tests/filter_test.cpp)
target_link_libraries(filter_test PRIVATE videomosaico_core)

get_target_property(_gui_sources Videomosaico SOURCES)
list(REMOVE_ITEM _gui_sources main.cpp)
qt_add_executable(ui_filter_test tests/ui_filter_test.cpp ${_gui_sources})
target_include_directories(ui_filter_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(ui_filter_test PRIVATE Qt::Widgets videomosaico_core)

# Copiamos las dll de opencv al lado del exe (ffmpeg y mingw a mano)
# Las de Qt no, sino Qt no encuentra sus plugins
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

    foreach(_target Videomosaico opencv_smoke core_test filter_test ui_filter_test)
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

# el script de Qt (windeployqt) no copia las dll de opencv ni su ffmpeg
if(WIN32)
    install(FILES
        "$<FILTER:$<TARGET_RUNTIME_DLLS:Videomosaico>,EXCLUDE,/Qt6[^/]*\\.dll$>"
        ${_extra_dlls}
        DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()

qt_generate_deploy_app_script(
    TARGET Videomosaico
    OUTPUT_SCRIPT deploy_script
    NO_UNSUPPORTED_PLATFORM_ERROR
)
install(SCRIPT ${deploy_script})
