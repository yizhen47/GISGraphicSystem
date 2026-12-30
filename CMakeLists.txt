cmake_minimum_required(VERSION 3.21)
project(GISGraphicSystem VERSION 1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
find_package(Qt6 6.8 REQUIRED COMPONENTS Quick QuickControls2 Widgets Svg)
qt_standard_project_setup(REQUIRES 6.5)

qt_add_executable(GISGraphicSystem WIN32 main.cpp)
# QSkin 是纯 QML 库，保留原始 qmldir 和主题目录，一同编入三端资源。
set(QML_IMPORT_PATH "${CMAKE_CURRENT_SOURCE_DIR}/vendor" CACHE STRING "QML import path")
file(GLOB_RECURSE ui_resources CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/vendor/*")
qt_add_resources(GISGraphicSystem ui PREFIX "/qt/qml" BASE "${CMAKE_CURRENT_SOURCE_DIR}/vendor" FILES ${ui_resources})
qt_add_qml_module(GISGraphicSystem
    IMPORT_PATH "${CMAKE_CURRENT_SOURCE_DIR}/vendor"
    URI GISGraphicSystem
    VERSION 1.0
    SOURCES GISFeature.h GISFeature.cpp GISDocument.h GISDocument.cpp GISLayerModel.h GISLayerModel.cpp GISFile.cpp GISGeoJson.cpp GISView.h GISView.cpp GISEditTools.cpp GISStyle.cpp
        PhotoRaster.h PhotoRaster.cpp PhotoSession.h PhotoSession.cpp PhotoProject.cpp PhotoFit.h PhotoFit.cpp
    QML_FILES AppMenubar.qml PhotoSurvey.qml PhotoPage.qml PhotoPane.qml Main.qml FeatureEditor.qml MapFeedback.qml LayerStyle.qml AttributeTable.qml
)
target_link_libraries(GISGraphicSystem PRIVATE Qt6::Quick Qt6::QuickControls2 Qt6::Widgets Qt6::Svg)
if(MSVC)
    target_compile_options(GISGraphicSystem PRIVATE /utf-8)
endif()
if(EMSCRIPTEN)
    qt_add_resources(GISGraphicSystem fonts PREFIX "/" FILES NotoSansSC.ttf OFL.txt)
endif()

if(WIN32)
    find_package(Qt6 REQUIRED COMPONENTS Network)
    target_sources(GISGraphicSystem PRIVATE PhotoScene.cpp)
    qt_add_resources(GISGraphicSystem scene PREFIX "/" FILES PhotoScene.html)
    target_link_libraries(GISGraphicSystem PRIVATE Qt6::Network)
endif()
