nap_desktop_app(booknotes "" NRC_NONE)

set_target_properties(booknotes PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON C_EXTENSIONS ON)
target_include_directories(booknotes PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(booknotes "${IROH_LIBRARY}" CURL::libcurl SQLite::SQLite3 Threads::Threads ${CMAKE_DL_LIBS})

if(APPLE)
  target_link_libraries(booknotes "-framework CoreFoundation" "-framework CoreServices" "-framework Network" "-framework Security" "-framework SystemConfiguration")
  set(READER_TARGET "$<TARGET_FILE_DIR:booknotes>/../Resources/reader")
else()
  set(READER_TARGET "$<TARGET_FILE_DIR:booknotes>/reader")
endif()

if(WIN32)
  target_link_libraries(booknotes bcrypt crypt32 iphlpapi ncrypt ntdll secur32 userenv ws2_32)
elseif(UNIX AND NOT APPLE)
  target_link_libraries(booknotes m)
endif()

add_custom_command(TARGET booknotes POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/reader" "${READER_TARGET}")
