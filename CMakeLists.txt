cmake_minimum_required(VERSION 3.16)

project(AssignmentManager VERSION 0.1 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Qt6 REQUIRED COMPONENTS Quick LinguistTools Network)

qt_standard_project_setup(REQUIRES 6.8
    I18N_SOURCE_LANGUAGE en
    I18N_TRANSLATED_LANGUAGES fa)

qt_add_translations(appAssignmentManager
    RESOURCE_PREFIX /qt/qml/AssignmentManager/i18n
    TS_FILE_BASE qml
    TS_FILE_DIR i18n
)

qt_standard_project_setup(REQUIRES 6.8)

qt_add_executable(appAssignmentManager
    main.cpp
)

set_source_files_properties(Constants.qml
    PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(appAssignmentManager
    URI AssignmentManager
    QML_FILES
        Main.qml
        Constants.qml
        MainScreen.ui.qml
        NavBar.qml
        AssignmentsPage.ui.qml
        SettingsPage.ui.qml
        AssignmentCard.ui.qml
        ThemeButton.ui.qml
        LanguageButton.ui.qml
        AddAssignmentPage.ui.qml
        GlassButton.ui.qml
        GlassTextField.ui.qml
        GlassDatePicker.ui.qml
        GlassTimePicker.ui.qml
        TimeWheel.ui.qml
        AuroraBackground.qml
        GlassToast.ui.qml
        DynamicMetricBadge.qml
    SOURCES assignmentmanager.h assignmentmanager.cpp
        notificationplan.h notificationplan.cpp notificationmanager.h notificationmanager.cpp
        windowsnotificationregistration.h windowsnotificationregistration.cpp
    RESOURCES
        fonts/Vazirmatn-Regular.ttf
        fonts/Vazirmatn-Bold.ttf
        fonts/Vazirmatn-Light.ttf
        fonts/SF-Pro-Text-Regular.otf
        fonts/SF-Pro-Text-Semibold.otf
        icons/warning.svg
        icons/flame.svg
        icons/clock.svg
        icons/pin.svg
        icons/hourglass.svg
        icons/book.svg
        icons/graduation.svg
        icons/assignments.svg
        icons/settings.svg
)

# Qt for iOS sets MACOSX_BUNDLE_GUI_IDENTIFIER automatically since Qt 6.1.
# If you are developing for iOS or macOS you should consider setting an
# explicit, fixed bundle identifier manually though.
set_target_properties(appAssignmentManager PROPERTIES
#    MACOSX_BUNDLE_GUI_IDENTIFIER com.example.appAssignmentManager
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
    MACOSX_BUNDLE TRUE
    WIN32_EXECUTABLE TRUE
    QT_ANDROID_PACKAGE_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/android"
)

target_link_libraries(appAssignmentManager
    PRIVATE Qt6::Quick Qt6::Network
)

qt_add_resources(appAssignmentManager notification_resources
    PREFIX "/" FILES notifications/messages.json)
if(WIN32)
    add_subdirectory(notifications)
    add_dependencies(appAssignmentManager MashghBanReminderHelper)
    add_custom_command(TARGET appAssignmentManager POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${MASHGHBAN_REMINDER_HELPER}" "$<TARGET_FILE_DIR:appAssignmentManager>/MashghBan.Reminders.exe")
    install(PROGRAMS "${MASHGHBAN_REMINDER_HELPER}" DESTINATION bin)
    target_link_libraries(appAssignmentManager PRIVATE ole32 shell32 propsys uuid)
endif()

include(GNUInstallDirs)
install(TARGETS appAssignmentManager
    BUNDLE DESTINATION .
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

if(EMSCRIPTEN)
    foreach(asset notifications-config.js web-notifications.js service-worker.js manifest.webmanifest)
        configure_file(${CMAKE_CURRENT_SOURCE_DIR}/${asset} ${CMAKE_CURRENT_BINARY_DIR}/${asset} COPYONLY)
    endforeach()
    target_link_options(appAssignmentManager PRIVATE
        -lidbfs.js
        --pre-js ${CMAKE_CURRENT_SOURCE_DIR}/idbfs_mount.js
    )

# Automatically copy index.html and icons to the build output directory
add_custom_command(TARGET appAssignmentManager POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_CURRENT_SOURCE_DIR}/index.html
        $<TARGET_FILE_DIR:appAssignmentManager>/index.html
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${CMAKE_CURRENT_SOURCE_DIR}/index.html
        $<TARGET_FILE_DIR:appAssignmentManager>/appAssignmentManager.html
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        ${CMAKE_CURRENT_SOURCE_DIR}/icons
        $<TARGET_FILE_DIR:appAssignmentManager>/icons
)
endif()
