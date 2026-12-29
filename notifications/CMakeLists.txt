# Compile the WinRT bridge for Qt MinGW/MSVC without a PowerShell dependency.
if(NOT WIN32)
    return()
endif()
set(framework "$ENV{SystemRoot}/Microsoft.NET/Framework64/v4.0.30319")
find_program(MASHGHBAN_CSC csc.exe PATHS "${framework}" NO_DEFAULT_PATH REQUIRED)
file(GLOB facades "$ENV{SystemDrive}/Program Files (x86)/Reference Assemblies/Microsoft/Framework/.NETFramework/v*/Facades/System.Runtime.dll")
list(SORT facades COMPARE NATURAL ORDER DESCENDING)
if(NOT facades)
    message(FATAL_ERROR "Install the .NET Framework 4.7.2 or 4.8 Developer Pack to build Windows reminders.")
endif()
list(GET facades 0 facade)
set(helper "${CMAKE_BINARY_DIR}/MashghBan.Reminders.exe")
file(TO_NATIVE_PATH "${helper}" helper_native)
file(TO_NATIVE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/windows-reminders.cs" source_native)
add_custom_command(OUTPUT "${helper}"
    COMMAND "${MASHGHBAN_CSC}" /nologo /target:exe /optimize+ /nowarn:1701
        "/out:${helper_native}"
        "/reference:${framework}/System.Web.Extensions.dll"
        "/reference:$ENV{SystemRoot}/System32/WinMetadata/Windows.UI.winmd"
        "/reference:$ENV{SystemRoot}/System32/WinMetadata/Windows.Data.winmd"
        "/reference:${facade}"
        windows-reminders.cs
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    DEPENDS windows-reminders.cs VERBATIM)
add_custom_target(MashghBanReminderHelper ALL DEPENDS "${helper}")
set(MASHGHBAN_REMINDER_HELPER "${helper}" PARENT_SCOPE)
